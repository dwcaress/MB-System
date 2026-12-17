#include <cstring>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

std::vector<char> BuildTempBsFileImage(unsigned int bsf_flags, int version_hdr, int ping_version,
                                       unsigned int png_flags, long *out_ping_offset) {
  char fn[] = "src.mr1";
  char lg[] = "hdrlog;";
  BSFile bsf{};
  bsf.bsf_version = version_hdr;
  bsf.bsf_count = 1;
  bsf.bsf_flags = bsf_flags;
  bsf.bsf_inst = BS_INST_MR1;
  bsf.bsf_srcformat = BS_SFMT_MR1;
  bsf.bsf_srcfilenm = fn;
  bsf.bsf_log = lg;

  std::vector<char> hdr = mbbs_test::EncodeBSFileHeaderForVersion(version_hdr, bsf);
  *out_ping_offset = static_cast<long>(hdr.size());

  Ping p = mbbs_test::MakeSamplePing(png_flags, 0, 0, 0, 0, 0, 0, 0, 0);
  std::vector<char> phdr = mbbs_test::EncodePingHeaderForVersion(ping_version, p);
  hdr.insert(hdr.end(), phdr.begin(), phdr.end());
  return hdr;
}

TEST(MbbsWrhdrfieldsTest, FileFlagsSetAndClearBits) {
  long phoffset = 0;
  std::vector<char> img = BuildTempBsFileImage(BS_SSSLANTRNG, BS_VERSION_1_4, BS_VERSION_1_4,
                                               PNG_CLEAR, &phoffset);
  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  ASSERT_NE(fp.get(), nullptr);
  ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
  std::fflush(fp.get());

  // Set BS_MSCNAVEDIT (0x4) -> 0x1 | 0x4 = 0x5.
  ASSERT_EQ(mbbs_wrfflagssetbits(fp.get(), BS_MSCNAVEDIT), BS_SUCCESS);
  EXPECT_EQ(bs_iobytecnt, 12UL);

  std::rewind(fp.get());
  BSFile bsf{};
  mbbs_test::XdrGuard xg;
  xg.CreateStdio(fp.get(), XDR_DECODE);
  ASSERT_EQ(mbbs_rdbsfhdr(&bsf, &xg.xdr), BS_SUCCESS);
  EXPECT_EQ(bsf.bsf_flags, static_cast<unsigned int>(BS_SSSLANTRNG | BS_MSCNAVEDIT));
  mbbs_freebsfmem(&bsf);
  xg.Destroy();

  // Clear BS_SSSLANTRNG (0x1) -> 0x4.
  ASSERT_EQ(mbbs_wrfflagsclrbits(fp.get(), BS_SSSLANTRNG), BS_SUCCESS);
  EXPECT_EQ(bs_iobytecnt, 12UL);

  std::rewind(fp.get());
  xg.CreateStdio(fp.get(), XDR_DECODE);
  ASSERT_EQ(mbbs_rdbsfhdr(&bsf, &xg.xdr), BS_SUCCESS);
  EXPECT_EQ(bsf.bsf_flags, static_cast<unsigned int>(BS_MSCNAVEDIT));
  mbbs_freebsfmem(&bsf);

  // Obsolete versions without bsf_flags return BS_BADDATA.
  for (int old_ver : {MR1_VERSION_1_0, MR1_VERSION_2_0, BS_VERSION_1_0, BS_VERSION_1_1,
                      BS_VERSION_1_2}) {
    long unused = 0;
    std::vector<char> old_img = BuildTempBsFileImage(BS_CLEAR, old_ver, old_ver, PNG_CLEAR, &unused);
    mbbs_test::FilePtr old_fp = mbbs_test::MakeTempFile();
    ASSERT_EQ(std::fwrite(old_img.data(), 1, old_img.size(), old_fp.get()), old_img.size());
    std::fflush(old_fp.get());
    EXPECT_EQ(mbbs_wrfflagssetbits(old_fp.get(), BS_SSSLANTRNG), BS_BADDATA);
    EXPECT_EQ(mbbs_wrfflagsclrbits(old_fp.get(), BS_SSSLANTRNG), BS_BADDATA);
  }

  // BUG(BUGS.md): mbbs_wrfflagssetbits / clrbits default branch allows unknown versions (e.g., 9999).
  long bogus_off = 0;
  std::vector<char> bogus_img = BuildTempBsFileImage(BS_CLEAR, 9999, BS_VERSION_1_4, PNG_CLEAR, &bogus_off);
  mbbs_test::FilePtr bogus_fp = mbbs_test::MakeTempFile();
  ASSERT_EQ(std::fwrite(bogus_img.data(), 1, bogus_img.size(), bogus_fp.get()), bogus_img.size());
  std::fflush(bogus_fp.get());
  EXPECT_EQ(mbbs_wrfflagssetbits(bogus_fp.get(), BS_SSSLANTRNG), BS_SUCCESS);
}

TEST(MbbsWrhdrfieldsTest, PingFlagsAndNavigationRewritesAllVersions) {
  // Test BS_VERSION_1_0..1_4 for wrpflags, wrpflagssetbits, wrpflagsclrbits, wrsllc, wrtllc, wrtll.
  for (int ver : {BS_VERSION_1_0, BS_VERSION_1_1, BS_VERSION_1_2, BS_VERSION_1_3, BS_VERSION_1_4}) {
    long phoffset = 0;
    std::vector<char> img = BuildTempBsFileImage(BS_CLEAR, ver, ver, PNG_XYZ, &phoffset);
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
    std::fflush(fp.get());

    EXPECT_EQ(mbbs_wrpflags(ver, fp.get(), phoffset, PNG_XYZ | PNG_HIDE), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 4UL);
    EXPECT_EQ(mbbs_wrpflagssetbits(ver, fp.get(), phoffset, PNG_MSCHIDE), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 4UL);
    EXPECT_EQ(mbbs_wrpflagsclrbits(ver, fp.get(), phoffset, PNG_HIDE), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 4UL);

    EXPECT_EQ(mbbs_wrsllc(ver, fp.get(), phoffset, -120.5, 36.25, 180.5f), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 20UL);
    EXPECT_EQ(mbbs_wrtllc(ver, fp.get(), phoffset, -121.25, 36.75, 182.25f), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 20UL);
    EXPECT_EQ(mbbs_wrtll(ver, fp.get(), phoffset, -122.0, 37.0), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, 16UL);

    ASSERT_EQ(std::fseek(fp.get(), phoffset, SEEK_SET), 0);
    Ping out{};
    mbbs_test::XdrGuard xg;
    xg.CreateStdio(fp.get(), XDR_DECODE);
    ASSERT_EQ(mbbs_rdpnghdr(&out, &xg.xdr, ver), BS_SUCCESS);
    EXPECT_EQ(out.png_flags, static_cast<unsigned int>(PNG_XYZ | PNG_MSCHIDE));
    EXPECT_DOUBLE_EQ(out.png_slon, -120.5);
    EXPECT_DOUBLE_EQ(out.png_slat, 36.25);
    EXPECT_FLOAT_EQ(out.png_scourse, 180.5f);
    EXPECT_DOUBLE_EQ(out.png_tlon, -122.0);
    EXPECT_DOUBLE_EQ(out.png_tlat, 37.0);
    EXPECT_FLOAT_EQ(out.png_tcourse, 182.25f);
  }

  // Test MR1_VERSION_2_0 offsets (+12 for sllc, +40 for tllc/tll) and ping flag rejections.
  {
    long phoffset = 0;
    std::vector<char> img = BuildTempBsFileImage(BS_CLEAR, MR1_VERSION_2_0, MR1_VERSION_2_0,
                                                 PNG_CLEAR, &phoffset);
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
    std::fflush(fp.get());

    EXPECT_EQ(mbbs_wrpflags(MR1_VERSION_2_0, fp.get(), phoffset, PNG_XYZ), BS_BADDATA);
    EXPECT_EQ(mbbs_wrpflagssetbits(MR1_VERSION_2_0, fp.get(), phoffset, PNG_XYZ), BS_BADDATA);
    EXPECT_EQ(mbbs_wrpflagsclrbits(MR1_VERSION_2_0, fp.get(), phoffset, PNG_XYZ), BS_BADDATA);

    EXPECT_EQ(mbbs_wrsllc(MR1_VERSION_2_0, fp.get(), phoffset, -10.5, 20.5, 45.0f), BS_SUCCESS);
    EXPECT_EQ(mbbs_wrtllc(MR1_VERSION_2_0, fp.get(), phoffset, -11.5, 21.5, 46.0f), BS_SUCCESS);
    EXPECT_EQ(mbbs_wrtll(MR1_VERSION_2_0, fp.get(), phoffset, -12.5, 22.5), BS_SUCCESS);

    ASSERT_EQ(std::fseek(fp.get(), phoffset, SEEK_SET), 0);
    Ping out{};
    mbbs_test::XdrGuard xg;
    xg.CreateStdio(fp.get(), XDR_DECODE);
    ASSERT_EQ(mbbs_rdpnghdr(&out, &xg.xdr, MR1_VERSION_2_0), BS_SUCCESS);
    EXPECT_DOUBLE_EQ(out.png_slon, -10.5);
    EXPECT_DOUBLE_EQ(out.png_slat, 20.5);
    EXPECT_FLOAT_EQ(out.png_scourse, 45.0f);
    EXPECT_DOUBLE_EQ(out.png_tlon, -12.5);
    EXPECT_DOUBLE_EQ(out.png_tlat, 22.5);
    EXPECT_FLOAT_EQ(out.png_tcourse, 46.0f);
  }

  // Rejected versions (MR1_VERSION_1_0 and unknown 9999).
  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  for (int bad : {MR1_VERSION_1_0, 9999}) {
    EXPECT_EQ(mbbs_wrpflags(bad, fp.get(), 0, 0), BS_BADDATA);
    EXPECT_EQ(mbbs_wrpflagssetbits(bad, fp.get(), 0, 0), BS_BADDATA);
    EXPECT_EQ(mbbs_wrpflagsclrbits(bad, fp.get(), 0, 0), BS_BADDATA);
    EXPECT_EQ(mbbs_wrsllc(bad, fp.get(), 0, 0.0, 0.0, 0.0f), BS_BADDATA);
    EXPECT_EQ(mbbs_wrtllc(bad, fp.get(), 0, 0.0, 0.0, 0.0f), BS_BADDATA);
    EXPECT_EQ(mbbs_wrtll(bad, fp.get(), 0, 0.0, 0.0), BS_BADDATA);
  }

  // Negative phoffset triggers BS_FSEEK cleanly on real FILE*.
  EXPECT_EQ(mbbs_wrpflags(BS_VERSION_1_4, fp.get(), -1L, 0), BS_FSEEK);
}

#if defined(__linux__) && defined(__GLIBC__)
TEST(MbbsWrhdrfieldsTest, CookieFileSeekReadWriteFailurePaths) {
  long phoffset = 0;
  std::vector<char> img = BuildTempBsFileImage(BS_SSSLANTRNG, BS_VERSION_1_4, BS_VERSION_1_4,
                                               PNG_XYZ, &phoffset);

  // 1. Seek #1 failures for all 8 functions.
  auto test_seek1 = [&](auto fn) {
    mbbs_test::CookieFile cf(img);
    cf.fail_seek_on_call = 1;
    FILE *fp = cf.Open();
    ASSERT_NE(fp, nullptr);
    EXPECT_EQ(fn(fp), BS_FSEEK);
  };
  test_seek1([](FILE *f) { return mbbs_wrfflagssetbits(f, 1); });
  test_seek1([](FILE *f) { return mbbs_wrfflagsclrbits(f, 1); });
  test_seek1([&](FILE *f) { return mbbs_wrpflags(BS_VERSION_1_4, f, phoffset, 1); });
  test_seek1([&](FILE *f) { return mbbs_wrpflagssetbits(BS_VERSION_1_4, f, phoffset, 1); });
  test_seek1([&](FILE *f) { return mbbs_wrpflagsclrbits(BS_VERSION_1_4, f, phoffset, 1); });
  test_seek1([&](FILE *f) { return mbbs_wrsllc(BS_VERSION_1_4, f, phoffset, 1.0, 2.0, 3.0f); });
  test_seek1([&](FILE *f) { return mbbs_wrtllc(BS_VERSION_1_4, f, phoffset, 1.0, 2.0, 3.0f); });
  test_seek1([&](FILE *f) { return mbbs_wrtll(BS_VERSION_1_4, f, phoffset, 1.0, 2.0); });

  // 2. Seek #2 failures for the 4 read-modify-write functions.
  auto test_seek2 = [&](auto fn) {
    mbbs_test::CookieFile cf(img);
    cf.fail_seek_on_call = 2;
    FILE *fp = cf.Open();
    ASSERT_NE(fp, nullptr);
    EXPECT_EQ(fn(fp), BS_FSEEK);
  };
  test_seek2([](FILE *f) { return mbbs_wrfflagssetbits(f, 1); });
  test_seek2([](FILE *f) { return mbbs_wrfflagsclrbits(f, 1); });
  test_seek2([&](FILE *f) { return mbbs_wrpflagssetbits(BS_VERSION_1_4, f, phoffset, 1); });
  test_seek2([&](FILE *f) { return mbbs_wrpflagsclrbits(BS_VERSION_1_4, f, phoffset, 1); });

  // 3. Read failures at byte limits 0, 4, 8 for wrfflags*, and 0 for wrpflags*bits.
  for (size_t limit : {0UL, 4UL, 8UL}) {
    mbbs_test::CookieFile cf1(img);
    cf1.max_read_bytes = limit;
    FILE *f1 = cf1.Open();
    EXPECT_EQ(mbbs_wrfflagssetbits(f1, 1), BS_READ);

    mbbs_test::CookieFile cf2(img);
    cf2.max_read_bytes = limit;
    FILE *f2 = cf2.Open();
    EXPECT_EQ(mbbs_wrfflagsclrbits(f2, 1), BS_READ);
  }
  {
    std::vector<char> short_img(img.begin(), img.begin() + phoffset);
    mbbs_test::CookieFile cf1(short_img);
    FILE *f1 = cf1.Open();
    EXPECT_EQ(mbbs_wrpflagssetbits(BS_VERSION_1_4, f1, phoffset, 1), BS_READ);

    mbbs_test::CookieFile cf2(short_img);
    FILE *f2 = cf2.Open();
    EXPECT_EQ(mbbs_wrpflagsclrbits(BS_VERSION_1_4, f2, phoffset, 1), BS_READ);
  }

  // 4. Write failures covering every xdr_* write error return in all 8 functions.
  auto test_write_fail = [&](size_t allow_bytes, auto fn) {
    mbbs_test::CookieFile cf(img);
    cf.fail_write_after_bytes = allow_bytes;
    FILE *fp = cf.Open();
    ASSERT_NE(fp, nullptr);
    EXPECT_EQ(fn(fp), BS_WRITE);
  };
  test_write_fail(0, [](FILE *f) { return mbbs_wrfflagssetbits(f, 1); });
  test_write_fail(0, [](FILE *f) { return mbbs_wrfflagsclrbits(f, 1); });
  test_write_fail(0, [&](FILE *f) { return mbbs_wrpflags(BS_VERSION_1_4, f, phoffset, 1); });
  test_write_fail(0, [&](FILE *f) { return mbbs_wrpflagssetbits(BS_VERSION_1_4, f, phoffset, 1); });
  test_write_fail(0, [&](FILE *f) { return mbbs_wrpflagsclrbits(BS_VERSION_1_4, f, phoffset, 1); });

  for (size_t allow : {0UL, 8UL, 16UL}) {
    test_write_fail(allow, [&](FILE *f) { return mbbs_wrsllc(BS_VERSION_1_4, f, phoffset, 1.0, 2.0, 3.0f); });
    test_write_fail(allow, [&](FILE *f) { return mbbs_wrtllc(BS_VERSION_1_4, f, phoffset, 1.0, 2.0, 3.0f); });
  }
  for (size_t allow : {0UL, 8UL}) {
    test_write_fail(allow, [&](FILE *f) { return mbbs_wrtll(BS_VERSION_1_4, f, phoffset, 1.0, 2.0); });
  }
}
#endif

}  // namespace
