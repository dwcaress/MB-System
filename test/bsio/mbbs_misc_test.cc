#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

class MbbsMiscTest : public ::testing::Test {
 protected:
  void TearDown() override { mbbs_memmaxalloc(0); }
};

TEST_F(MbbsMiscTest, VisibilityMacros) {
  EXPECT_NE(mbbs_pngvisible(PNG_CLEAR), 0);
  EXPECT_EQ(mbbs_pngvisible(PNG_HIDE), 0);
  EXPECT_EQ(mbbs_pngvisible(PNG_LOWQUALITY), 0);
  EXPECT_NE(mbbs_pngvisible(PNG_MSCHIDE), 0);

  EXPECT_NE(mbbs_pngmscvisible(PNG_CLEAR), 0);
  EXPECT_EQ(mbbs_pngmscvisible(PNG_MSCHIDE), 0);
  EXPECT_EQ(mbbs_pngmscvisible(PNG_HIDE), 0);
  EXPECT_EQ(mbbs_pngmscvisible(PNG_LOWQUALITY), 0);
}

TEST_F(MbbsMiscTest, NanHelpers) {
  const float nf = mbbs_nanf();
  const double nd = mbbs_nand();
  EXPECT_NE(mbbs_isnanf(nf), 0);
  EXPECT_NE(mbbs_isnand(nd), 0);
  EXPECT_EQ(mbbs_isnanf(0.0f), 0);
  EXPECT_EQ(mbbs_isnanf(123.45f), 0);
  EXPECT_EQ(mbbs_isnanf(std::numeric_limits<float>::infinity()), 0);
  EXPECT_EQ(mbbs_isnand(0.0), 0);
  EXPECT_EQ(mbbs_isnand(std::numeric_limits<double>::infinity()), 0);
}

TEST_F(MbbsMiscTest, PngDataBufSzErrorsAndAlignment) {
  unsigned long long sz = 123;
  EXPECT_EQ(mbbs_pngdatabufsz(nullptr, &sz), BS_BADARG);
  Ping p = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 1, 1, 1, 1, 1, 1, 1);
  EXPECT_EQ(mbbs_pngdatabufsz(&p, nullptr), BS_BADARG);

  // Test all 12 negative count fields individually.
  int *neg_fields[] = {
      &p.png_compass.sns_nsamps,
      &p.png_depth.sns_nsamps,
      &p.png_pitch.sns_nsamps,
      &p.png_roll.sns_nsamps,
      &p.png_sides[ACP_PORT].ps_btycount,
      &p.png_sides[ACP_PORT].ps_btypad,
      &p.png_sides[ACP_PORT].ps_sscount,
      &p.png_sides[ACP_PORT].ps_sspad,
      &p.png_sides[ACP_STBD].ps_btycount,
      &p.png_sides[ACP_STBD].ps_btypad,
      &p.png_sides[ACP_STBD].ps_sscount,
      &p.png_sides[ACP_STBD].ps_sspad,
  };
  for (int *field : neg_fields) {
    const int saved = *field;
    *field = -1;
    EXPECT_EQ(mbbs_pngdatabufsz(&p, &sz), BS_BADDATA);
    *field = saved;
  }

  // Case where both port and starboard end at 8-byte aligned offset (k == 0).
  Ping aligned = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 2, 0, 0, 0, 1, 0, 1, 0);
  // Sensor: 2*4=8. Port: 3*4+4=16 -> total 24 (aligned). Stbd: 16 -> total 40 (aligned). ABI: 2*16=32 -> 72.
  EXPECT_EQ(mbbs_pngdatabufsz(&aligned, &sz), BS_SUCCESS);
  EXPECT_EQ(sz, 72ULL);

  // Case where k != 0 for both alignments (unaligned ssflags byte count).
  Ping unaligned = mbbs_test::MakeSamplePing(PNG_ABI, 1, 0, 0, 0, 1, 1, 1, 1);
  // Sensor: 4. Port: 2*4+4+4+1=17 -> 21, pad to 24. Stbd: +17=41, pad to 48. ABI: +32=80.
  EXPECT_EQ(mbbs_pngdatabufsz(&unaligned, &sz), BS_SUCCESS);
  EXPECT_EQ(sz, 80ULL);

  // Huge ping > BS_MAXSIGNEDINT32.
  Ping huge = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 200000000, 0, 0, 0);
  EXPECT_EQ(mbbs_pngdatabufsz(&huge, &sz), BS_HUGEPING);
  EXPECT_GT(sz, static_cast<unsigned long long>(BS_MAXSIGNEDINT32));

  // BUG(BUGS.md): mbbs_pngdatabufsz ignores png_snspad.
  Ping with_snspad = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 0, 0, 0);
  with_snspad.png_snspad = 10;
  EXPECT_EQ(mbbs_pngdatabufsz(&with_snspad, &sz), BS_SUCCESS);
  EXPECT_EQ(sz, 0ULL);
}

TEST_F(MbbsMiscTest, PngMemallocAndRealloc) {
  EXPECT_EQ(mbbs_pngmemalloc(nullptr), nullptr);

  Ping huge = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 200000000, 0, 0, 0);
  EXPECT_EQ(mbbs_pngmemalloc(&huge), nullptr);

  Ping small_p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 2, 3, 2, 3);
  MemType *mem = mbbs_pngmemalloc(&small_p);
  ASSERT_NE(mem, nullptr);
  free(mem);

  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  EXPECT_EQ(mbbs_pngrealloc(nullptr, &buf, &bufsz), BS_BADARG);
  EXPECT_EQ(mbbs_pngrealloc(&huge, &buf, &bufsz), BS_HUGEPING);
  EXPECT_EQ(mbbs_pngrealloc(&small_p, nullptr, &bufsz), BS_BADARG);

  mbbs_memmaxalloc(4);
  EXPECT_EQ(mbbs_pngrealloc(&small_p, &buf, &bufsz), BS_BADARG);
  mbbs_memmaxalloc(0);

  ASSERT_EQ(mbbs_pngrealloc(&small_p, &buf, &bufsz), BS_SUCCESS);
  ASSERT_NE(buf, nullptr);
  const unsigned int first_sz = bufsz;

  // Reuse larger buffer.
  Ping smaller = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 0, 0, 0, 1, 1, 0, 0);
  EXPECT_EQ(mbbs_pngrealloc(&smaller, &buf, &bufsz), BS_SUCCESS);
  EXPECT_EQ(bufsz, first_sz);

  // Grow buffer.
  Ping larger = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 5, 5, 5, 5, 10, 20, 10, 20);
  EXPECT_EQ(mbbs_pngrealloc(&larger, &buf, &bufsz), BS_SUCCESS);
  EXPECT_GT(bufsz, first_sz);
  free(buf);
}

TEST_F(MbbsMiscTest, GetPngDataPtrs) {
  PingData pd{};
  char dummy[16]{};
  EXPECT_EQ(mbbs_getpngdataptrs(nullptr, dummy, &pd), BS_BADARG);

  Ping bad = mbbs_test::MakeSamplePing(PNG_CLEAR, -1, 0, 0, 0, 0, 0, 0, 0);
  EXPECT_EQ(mbbs_getpngdataptrs(&bad, dummy, &pd), BS_BADDATA);

  // Empty ping (ullnbytes == 0) returns BS_SUCCESS early even when data == nullptr.
  Ping empty = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 0, 0, 0);
  EXPECT_EQ(mbbs_getpngdataptrs(&empty, nullptr, &pd), BS_SUCCESS);

  Ping non_empty = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 2, 1, 1, 1, 2, 5, 3, 7);
  non_empty.png_sides[ACP_PORT].ps_btypad = 1;
  non_empty.png_sides[ACP_PORT].ps_sspad = 2;
  non_empty.png_sides[ACP_STBD].ps_btypad = 2;
  non_empty.png_sides[ACP_STBD].ps_sspad = 1;
  EXPECT_EQ(mbbs_getpngdataptrs(&non_empty, nullptr, &pd), BS_BADARG);

  unsigned long long bufsz = 0;
  ASSERT_EQ(mbbs_pngdatabufsz(&non_empty, &bufsz), BS_SUCCESS);
  MemType *mem = mbbs_pngmemalloc(&non_empty);
  ASSERT_NE(mem, nullptr);
  EXPECT_EQ(mbbs_getpngdataptrs(&non_empty, mem, nullptr), BS_BADARG);

  ASSERT_EQ(mbbs_getpngdataptrs(&non_empty, mem, &pd), BS_SUCCESS);
  mbbs_test::PopulateSamplePingData(&non_empty, mem);

  // Verify ABI end fits inside allocated buffer.
  auto *base = static_cast<unsigned char *>(mem);
  auto *abi_end = reinterpret_cast<unsigned char *>(
      pd.pd_abi[ACP_STBD] + non_empty.png_sides[ACP_STBD].ps_btycount +
      non_empty.png_sides[ACP_STBD].ps_btypad);
  EXPECT_EQ(static_cast<unsigned long long>(abi_end - base), bufsz);

  // Without PNG_XYZ / PNG_ABI and already aligned.
  Ping xz_only = mbbs_test::MakeSamplePing(PNG_CLEAR, 2, 0, 0, 0, 1, 0, 1, 0);
  MemType *xz_mem = mbbs_pngmemalloc(&xz_only);
  ASSERT_NE(xz_mem, nullptr);
  ASSERT_EQ(mbbs_getpngdataptrs(&xz_only, xz_mem, &pd), BS_SUCCESS);
  EXPECT_EQ(pd.pd_abi[ACP_PORT], nullptr);
  EXPECT_EQ(pd.pd_abi[ACP_STBD], nullptr);

  free(mem);
  free(xz_mem);
}

// BUG(BUGS.md): mbbs_pngdatabufsz ignores png_snspad while mbbs_getpngdataptrs advances by it.
TEST_F(MbbsMiscTest, DISABLED_BugRepro_SnspadHeapOverflow) {
  Ping p = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 0, 0, 0, 1, 0, 1, 0);
  p.png_snspad = 16;
  MemType *mem = mbbs_pngmemalloc(&p);
  ASSERT_NE(mem, nullptr);
  PingData pd{};
  ASSERT_EQ(mbbs_getpngdataptrs(&p, mem, &pd), BS_SUCCESS);
  pd.pd_bty[ACP_STBD][0] = 42.0f;
  free(mem);
}

TEST_F(MbbsMiscTest, StringAndLogHelpers) {
  char *field = nullptr;
  char empty_s[] = "";
  char s1[] = "hello";
  char s2[] = " world";
  EXPECT_EQ(mbbs_appendstr(nullptr, s1), BS_BADARG);
  EXPECT_EQ(mbbs_appendstr(&field, nullptr), BS_SUCCESS);
  EXPECT_EQ(mbbs_appendstr(&field, empty_s), BS_SUCCESS);
  EXPECT_EQ(field, nullptr);

  EXPECT_EQ(mbbs_appendstr(&field, s1), BS_SUCCESS);
  EXPECT_STREQ(field, "hello");
  EXPECT_EQ(mbbs_appendstr(&field, s2), BS_SUCCESS);
  EXPECT_STREQ(field, "hello world");

  // mbbs_replacestr.
  EXPECT_EQ(mbbs_replacestr(nullptr, s1), BS_BADARG);
  char same_len[] = "HELLO_WORLD";  // 11 chars == strlen("hello world")
  EXPECT_EQ(mbbs_replacestr(&field, same_len), BS_SUCCESS);
  EXPECT_STREQ(field, "HELLO_WORLD");

  char diff_len[] = "abc";
  EXPECT_EQ(mbbs_replacestr(&field, diff_len), BS_SUCCESS);
  EXPECT_STREQ(field, "abc");

  EXPECT_EQ(mbbs_replacestr(&field, empty_s), BS_SUCCESS);
  EXPECT_EQ(field, nullptr);
  EXPECT_EQ(mbbs_replacestr(&field, nullptr), BS_SUCCESS);
  EXPECT_EQ(field, nullptr);

  EXPECT_EQ(mbbs_replacestr(&field, diff_len), BS_SUCCESS);
  EXPECT_STREQ(field, "abc");
  free(field);

  // mbbs_appendlog.
  BSFile bsf{};
  char arg0[] = "prog";
  char arg1[] = "-f";
  char arg_empty[] = "";
  char *av_empty_only[] = {arg_empty, nullptr};
  char *av_null_only[] = {nullptr};
  char *av_real[] = {arg0, arg_empty, arg1, nullptr};

  EXPECT_EQ(mbbs_appendlog(nullptr, av_real), BS_BADARG);
  EXPECT_EQ(mbbs_appendlog(&bsf, nullptr), BS_BADARG);
  EXPECT_EQ(mbbs_appendlog(&bsf, av_null_only), BS_SUCCESS);
  EXPECT_EQ(mbbs_appendlog(&bsf, av_empty_only), BS_SUCCESS);
  EXPECT_EQ(bsf.bsf_log, nullptr);

  EXPECT_EQ(mbbs_appendlog(&bsf, av_real), BS_SUCCESS);
  EXPECT_STREQ(bsf.bsf_log, "prog -f;");

  // Non-empty existing log inserts newline.
  char arg2[] = "step2";
  char *av2[] = {arg2, nullptr};
  EXPECT_EQ(mbbs_appendlog(&bsf, av2), BS_SUCCESS);
  EXPECT_STREQ(bsf.bsf_log, "prog -f;\nstep2;");

  // Existing empty string log.
  free(bsf.bsf_log);
  bsf.bsf_log = static_cast<char *>(std::calloc(1, 1));
  EXPECT_EQ(mbbs_appendlog(&bsf, av2), BS_SUCCESS);
  EXPECT_STREQ(bsf.bsf_log, "step2;");
  mbbs_freebsfmem(&bsf);

  // mbbs_striptail.
  EXPECT_EQ(mbbs_striptail(nullptr, 'a'), BS_BADARG);
  EXPECT_EQ(mbbs_striptail(empty_s, 'a'), BS_BADARG);
  char buf_tail[] = "abc///";
  EXPECT_EQ(mbbs_striptail(buf_tail, '\0'), BS_BADARG);
  EXPECT_EQ(mbbs_striptail(buf_tail, 'z'), BS_SUCCESS);
  EXPECT_STREQ(buf_tail, "abc///");
  EXPECT_EQ(mbbs_striptail(buf_tail, '/'), BS_SUCCESS);
  EXPECT_STREQ(buf_tail, "abc");
  char all_same[] = "xxx";
  EXPECT_EQ(mbbs_striptail(all_same, 'x'), BS_SUCCESS);
  EXPECT_STREQ(all_same, "");
}

TEST_F(MbbsMiscTest, PingMarkHelpers) {
  void *m0 = mbbs_mrkmemalloc(0);
  free(m0);

  void *m_odd = mbbs_mrkmemalloc(5);
  ASSERT_NE(m_odd, nullptr);
  for (int i = 0; i < 5; ++i) {
    EXPECT_EQ(mbbs_mrkget(m_odd, ACP_PORT, i), BS_NULLMARK);
    EXPECT_EQ(mbbs_mrkget(m_odd, ACP_STBD, i), BS_NULLMARK);
  }

  mbbs_mrkset(m_odd, ACP_PORT, 0, BS_LOWMARK);
  mbbs_mrkset(m_odd, ACP_STBD, 0, BS_HIGHMARK);
  mbbs_mrkset(m_odd, ACP_PORT, 1, BS_LOWMARK | BS_HIGHMARK);
  mbbs_mrkset(m_odd, ACP_STBD, 1, BS_LOWMARK);
  mbbs_mrkset(m_odd, ACP_PORT, 4, BS_HIGHMARK);

  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_PORT, 0), BS_LOWMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_STBD, 0), BS_HIGHMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_PORT, 1), BS_LOWMARK | BS_HIGHMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_STBD, 1), BS_LOWMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_PORT, 4), BS_HIGHMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_STBD, 4), BS_NULLMARK);

  // Overwrite mark cleanly.
  mbbs_mrkset(m_odd, ACP_PORT, 1, BS_NULLMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_PORT, 1), BS_NULLMARK);
  EXPECT_EQ(mbbs_mrkget(m_odd, ACP_STBD, 1), BS_LOWMARK);

  free(m_odd);
}

}  // namespace
