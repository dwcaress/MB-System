#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

#if defined(__linux__) && defined(__GLIBC__) && !MBBS_HAS_ASAN && !MBBS_HAS_MSAN

#include <dlfcn.h>
#include <sys/shm.h>

namespace {

thread_local int g_fail_calloc_on = 0;
thread_local int g_fail_putenv_on = 0;
thread_local int g_fail_mktime_on = 0;
thread_local int g_fail_shmat_on = 0;

struct FaultResetGuard {
  ~FaultResetGuard() {
    g_fail_calloc_on = 0;
    g_fail_putenv_on = 0;
    g_fail_mktime_on = 0;
    g_fail_shmat_on = 0;
  }
};

}  // namespace

extern "C" {

void *__libc_calloc(size_t nmemb, size_t size);

__attribute__((visibility("default"))) void *calloc(size_t nmemb, size_t size) {
  if (g_fail_calloc_on > 0 && --g_fail_calloc_on == 0) {
    return nullptr;
  }
  return __libc_calloc(nmemb, size);
}

__attribute__((visibility("default"))) int putenv(char *string) {
  if (g_fail_putenv_on > 0 && --g_fail_putenv_on == 0) {
    return -1;
  }
  static auto real_fn = reinterpret_cast<int (*)(char *)>(dlsym(RTLD_NEXT, "putenv"));
  return real_fn(string);
}

__attribute__((visibility("default"))) time_t mktime(struct tm *tm) {
  if (g_fail_mktime_on > 0 && --g_fail_mktime_on == 0) {
    return static_cast<time_t>(-1);
  }
  static auto real_fn = reinterpret_cast<time_t (*)(struct tm *)>(dlsym(RTLD_NEXT, "mktime"));
  return real_fn(tm);
}

__attribute__((visibility("default"))) void *shmat(int shmid, const void *shmaddr, int shmflg) {
  if (g_fail_shmat_on > 0 && --g_fail_shmat_on == 0) {
    return reinterpret_cast<void *>(-1);
  }
  static auto real_fn =
      reinterpret_cast<void *(*)(int, const void *, int)>(dlsym(RTLD_NEXT, "shmat"));
  return real_fn(shmid, shmaddr, shmflg);
}

}  // extern "C"

namespace {

class MbbsFaultInjectTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const char *tz = std::getenv("TZ");
    if (tz != nullptr) {
      had_tz_ = true;
      saved_tz_ = tz;
    }
  }
  void TearDown() override {
    g_fail_calloc_on = 0;
    g_fail_putenv_on = 0;
    g_fail_mktime_on = 0;
    g_fail_shmat_on = 0;
    mbbs_memmaxalloc(0);
    if (had_tz_) {
      setenv("TZ", saved_tz_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
    tzset();
  }
  bool had_tz_ = false;
  std::string saved_tz_;
};

TEST_F(MbbsFaultInjectTest, TmTimezoneAndMktimeFailures) {
  FaultResetGuard guard;
  double dtm = 0.0;

  // 1. TZ="PST8PDT": 1st calloc fails (tm_oldtzval) -> BS_MEMALLOC.
  setenv("TZ", "PST8PDT", 1);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_setgmttz(), BS_MEMALLOC);

  // 2. TZ="PST8PDT": 2nd calloc fails (tm_newtzval) -> BS_MEMALLOC.
  g_fail_calloc_on = 2;
  EXPECT_EQ(mbbs_setgmttz(), BS_MEMALLOC);

  // 3. TZ="PST8PDT": putenv fails -> BS_FAILURE.
  g_fail_putenv_on = 1;
  EXPECT_EQ(mbbs_setgmttz(), BS_FAILURE);

  // 4. TZ unset: calloc fails -> BS_MEMALLOC.
  unsetenv("TZ");
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_setgmttz(), BS_MEMALLOC);

  // 5. TZ unset: putenv fails -> BS_FAILURE.
  g_fail_putenv_on = 1;
  EXPECT_EQ(mbbs_setgmttz(), BS_FAILURE);

  // 6. mbbs_rsttz when tm_clrtzval == 1 and calloc fails.
  unsetenv("TZ");
  ASSERT_EQ(mbbs_setgmttz(), BS_SUCCESS);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_rsttz(99), 99);

  // 7. mbbs_tmparse propagates mbbs_setgmttz error.
  unsetenv("TZ");
  char ts[] = "2020/01/02 03:04:05";
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_tmparse(ts, TM_CALENDAR, &dtm), BS_MEMALLOC);

  // 8. mktime == (time_t)-1 at every partial return path in mbbs_tmparse.
  setenv("TZ", "GMT", 1);
  const char *partials[] = {"2020", "2020/05", "2020/05/06", "2020/05/06 12",
                            "2020/05/06 12:34"};
  for (const char *pstr : partials) {
    std::string copy(pstr);
    g_fail_mktime_on = 1;
    EXPECT_EQ(mbbs_tmparsegmttz(copy.data(), TM_CALENDAR, &dtm), BS_FAILURE) << pstr;
  }
}

TEST_F(MbbsFaultInjectTest, MiscAllocFailures) {
  FaultResetGuard guard;

  // mbbs_pngrealloc -> MEM_CALLOC -> BS_MEMALLOC.
  Ping p = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 0, 0, 0, 2, 4, 2, 4);
  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_pngrealloc(&p, &buf, &bufsz), BS_MEMALLOC);
  EXPECT_EQ(buf, nullptr);

  // mbbs_appendstr -> BS_MEMALLOC.
  char *s = nullptr;
  char add[] = "hello";
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_appendstr(&s, add), BS_MEMALLOC);

  // mbbs_appendlog -> BS_MEMALLOC.
  BSFile bsf{};
  char a0[] = "cmd";
  char *av[] = {a0, nullptr};
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_appendlog(&bsf, av), BS_MEMALLOC);

  // mbbs_replacestr -> BS_MEMALLOC.
  char rep[] = "replacement";
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_replacestr(&s, rep), BS_MEMALLOC);
}

TEST_F(MbbsFaultInjectTest, IoAllocAndShmatFailures) {
  FaultResetGuard guard;
  mbbs_test::XdrGuard xis, xos;
  std::vector<char> out_buf(4096, 0);

  // Note: ssflagbufsz in mbbs_io.c starts at 0 and grows monotonically, so use strictly
  // larger ps_sscount values across seekpng, seekpngdata, and copypng, and supply the
  // preceding sidescan float payload in the XDR stream.
  Ping p1 = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 100, 0, 0);
  std::vector<char> h1 = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, p1);
  std::vector<char> stream1(h1.size() + 100U * 4U, 0);
  std::memcpy(stream1.data(), h1.data(), h1.size());
  xis.CreateMem(stream1.data(), static_cast<unsigned int>(stream1.size()), XDR_DECODE);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_seekpng(1, &xis.xdr, BS_VERSION_1_4), BS_MEMALLOC);

  Ping p2 = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 200, 0, 0);
  std::vector<char> stream2(200U * 4U, 0);
  xis.CreateMem(stream2.data(), static_cast<unsigned int>(stream2.size()), XDR_DECODE);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_seekpngdata(&p2, &xis.xdr), BS_MEMALLOC);

  Ping p3 = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 300, 0, 0);
  std::vector<char> h3 = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, p3);
  std::vector<char> stream3(h3.size() + 300U * 4U, 0);
  std::memcpy(stream3.data(), h3.data(), h3.size());
  xis.CreateMem(stream3.data(), static_cast<unsigned int>(stream3.size()), XDR_DECODE);
  xos.CreateMem(out_buf.data(), static_cast<unsigned int>(out_buf.size()), XDR_ENCODE);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_4), BS_MEMALLOC);

  // mbbs_xdrstring decode calloc == NULL.
  char txt[] = "hello";
  char *tp = txt;
  unsigned long bc = 0;
  std::vector<char> str_buf(64, 0);
  xis.CreateMem(str_buf.data(), static_cast<unsigned int>(str_buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_xdrstring(&xis.xdr, &tp, &bc), 1);
  char *out_str = nullptr;
  xis.CreateMem(str_buf.data(), static_cast<unsigned int>(str_buf.size()), XDR_DECODE);
  g_fail_calloc_on = 1;
  EXPECT_EQ(mbbs_xdrstring(&xis.xdr, &out_str, &bc), 0);
  EXPECT_EQ(out_str, nullptr);

  // mbbs_memallocsh shmat failure -> MEM_SHMATT (and cleans up shmid internally).
  // BUG(BUGS.md): mbbs_memallocsh leaves *buf == (MemType *)-1 instead of resetting to NULL.
  MemType *shm_buf = nullptr;
  int shmid = MEM_SHMNULLID;
  unsigned int shmsz = 0;
  g_fail_shmat_on = 1;
  EXPECT_EQ(mbbs_memallocsh(&shm_buf, &shmid, &shmsz, 4, sizeof(int)), MEM_SHMATT);
  EXPECT_EQ(shmid, MEM_SHMNULLID);
  EXPECT_EQ(shm_buf, reinterpret_cast<MemType *>(-1));
}

}  // namespace

#else

TEST(MbbsFaultInjectTest, SkippedUnderSanitizerOrNonGlibc) {
  GTEST_SKIP() << "Symbol interposition fault injection requires non-sanitizer Linux/glibc.";
}

#endif
