#include <cstdlib>
#include <cstring>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

class MbbsWrsampflagsTest : public ::testing::Test {
 protected:
  void TearDown() override { mbbs_memmaxalloc(0); }
};

std::vector<char> EncodeSinglePingBsFile(int version, const Ping &png, MemType *mem,
                                         bool omit_flags, long *out_phoffset) {
  char fn[] = "src.mr1";
  char lg[] = "log;";
  BSFile bsf{};
  bsf.bsf_version = version;
  bsf.bsf_count = 1;
  bsf.bsf_flags = BS_CLEAR;
  bsf.bsf_inst = BS_INST_MR1;
  bsf.bsf_srcformat = BS_SFMT_MR1;
  bsf.bsf_srcfilenm = fn;
  bsf.bsf_log = lg;

  std::vector<char> img = mbbs_test::EncodeBSFileHeaderForVersion(version, bsf);
  *out_phoffset = static_cast<long>(img.size());
  std::vector<char> phdr = mbbs_test::EncodePingHeaderForVersion(version, png);
  img.insert(img.end(), phdr.begin(), phdr.end());
  std::vector<char> pdat = mbbs_test::EncodePingDataRaw(png, mem, omit_flags);
  img.insert(img.end(), pdat.begin(), pdat.end());
  return img;
}

TEST_F(MbbsWrsampflagsTest, ArgumentAndVersionValidation) {
  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  ASSERT_NE(fp.get(), nullptr);

  EXPECT_EQ(mbbs_setswradius(MR1_VERSION_1_0, fp.get(), 0, ACP_PORT, BS_DTM_BATHYMETRY, 50.0f),
            BS_BADDATA);
  EXPECT_EQ(mbbs_setswradius(MR1_VERSION_2_0, fp.get(), 0, ACP_PORT, BS_DTM_BATHYMETRY, 50.0f),
            BS_BADDATA);
  EXPECT_EQ(mbbs_setswradius(9999, fp.get(), 0, ACP_PORT, BS_DTM_BATHYMETRY, 50.0f), BS_BADDATA);

  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, nullptr, 0, ACP_PORT, BS_DTM_BATHYMETRY, 50.0f),
            BS_BADARG);
  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), 0, ACP_UNKNOWN, BS_DTM_BATHYMETRY, 50.0f),
            BS_BADARG);
  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), 0, ACP_PORT, BS_DTM_COMPASS, 50.0f),
            BS_BADARG);
  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), 0, ACP_PORT, BS_DTM_BATHYMETRY, -1.0f),
            BS_BADARG);
  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), -1L, ACP_PORT, BS_DTM_BATHYMETRY, 10.0f),
            BS_FSEEK);
}

TEST_F(MbbsWrsampflagsTest, EarlyReturnWhenNothingToTrim) {
  // No bathymetry, and sidescan offset + count*incr <= swradius -> !trimbty && !trimss.
  Ping p = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 0, 0, 0, 0, 4, 0, 4);
  p.png_ssincr = 2.0f;
  p.png_sides[ACP_PORT].ps_ssxoffset = 10.0f;  // max dist = 10 + 4*2 = 18
  MemType *mem = mbbs_pngmemalloc(&p);
  ASSERT_NE(mem, nullptr);
  mbbs_test::PopulateSamplePingData(&p, mem);

  long phoffset = 0;
  std::vector<char> img = EncodeSinglePingBsFile(BS_VERSION_1_4, p, mem, false, &phoffset);
  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
  std::fflush(fp.get());

  EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), phoffset, ACP_PORT,
                             BS_DTM_BATHYMETRY | BS_DTM_SIDESCAN, 25.0f),
            BS_SUCCESS);
  free(mem);
}

TEST_F(MbbsWrsampflagsTest, TrimBathymetryAndSidescanBothSides) {
  // Test bsi=2 (PNG_CLEAR) and bsi=3 (PNG_XYZ) on ACP_PORT and ACP_STBD.
  for (unsigned int flags : {static_cast<unsigned int>(PNG_CLEAR),
                             static_cast<unsigned int>(PNG_XYZ)}) {
    // Port/stbd bty across-track x = 10, 20, 30, 40; ss xoffset=10, ssincr=5, sscount=6 ->
    // swradius=25 => sscutoff=15, ssstart=3; swradius=5 => sscutoff=-5 -> clamped to 0, ssstart=0.
    Ping p = mbbs_test::MakeSamplePing(flags, 1, 1, 1, 1, 4, 6, 4, 6);
    p.png_ssincr = 5.0f;
    p.png_sides[ACP_PORT].ps_ssxoffset = 10.0f;
    p.png_sides[ACP_STBD].ps_ssxoffset = 10.0f;
    MemType *mem = mbbs_pngmemalloc(&p);
    ASSERT_NE(mem, nullptr);
    mbbs_test::PopulateSamplePingData(&p, mem);

    long phoffset = 0;
    std::vector<char> img = EncodeSinglePingBsFile(BS_VERSION_1_4, p, mem, false, &phoffset);
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
    std::fflush(fp.get());

    // Port: swradius=25 -> bty beams 2,3 (x=30,40) get BTYD_SWEDGE; ss 3,4,5 get SSD_SWEDGE.
    ASSERT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), phoffset, ACP_PORT,
                               BS_DTM_BATHYMETRY | BS_DTM_SIDESCAN, 25.0f),
              BS_SUCCESS);
    // Starboard: swradius=5 -> sscutoff < 0 clamped to 0, all 4 bty and all 6 ss flagged.
    ASSERT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp.get(), phoffset, ACP_STBD,
                               BS_DTM_BATHYMETRY | BS_DTM_SIDESCAN, 5.0f),
              BS_SUCCESS);

    ASSERT_EQ(std::fseek(fp.get(), phoffset, SEEK_SET), 0);
    Ping rd{};
    MemType *rd_mem = nullptr;
    mbbs_test::XdrGuard xg;
    xg.CreateStdio(fp.get(), XDR_DECODE);
    ASSERT_EQ(mbbs_rdpng(&rd, &rd_mem, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
    PingData pd{};
    ASSERT_EQ(mbbs_getpngdataptrs(&rd, rd_mem, &pd), BS_SUCCESS);

    EXPECT_EQ(pd.pd_btyflags[ACP_PORT][0], static_cast<unsigned int>(BTYD_CLEAR));
    EXPECT_EQ(pd.pd_btyflags[ACP_PORT][1], static_cast<unsigned int>(BTYD_CLEAR));
    EXPECT_EQ(pd.pd_btyflags[ACP_PORT][2], static_cast<unsigned int>(BTYD_SWEDGE));
    EXPECT_EQ(pd.pd_btyflags[ACP_PORT][3], static_cast<unsigned int>(BTYD_SWEDGE));
    EXPECT_EQ(pd.pd_ssflags[ACP_PORT][2], static_cast<unsigned char>(SSD_CLEAR));
    EXPECT_EQ(pd.pd_ssflags[ACP_PORT][3], static_cast<unsigned char>(SSD_SWEDGE));
    EXPECT_EQ(pd.pd_ssflags[ACP_PORT][5], static_cast<unsigned char>(SSD_SWEDGE));

    EXPECT_EQ(pd.pd_btyflags[ACP_STBD][0], static_cast<unsigned int>(BTYD_SWEDGE));
    EXPECT_EQ(pd.pd_ssflags[ACP_STBD][0], static_cast<unsigned char>(SSD_SWEDGE));

    free(rd_mem);
    free(mem);
  }
}

// BUG(BUGS.md): mbbs_setswradius accepts BS_VERSION_1_0..1_3 with PNG_BTYSSFLAGSABSENT
// and rewrites ping data with flags, corrupting subsequent pings in the file.
TEST_F(MbbsWrsampflagsTest, OldVersionFlagsAbsentOverwritesNextPing) {
  Ping p1 = mbbs_test::MakeSamplePing(PNG_BTYSSFLAGSABSENT, 0, 0, 0, 0, 2, 0, 0, 0);
  MemType *m1 = mbbs_pngmemalloc(&p1);
  ASSERT_NE(m1, nullptr);
  mbbs_test::PopulateSamplePingData(&p1, m1);

  long phoffset = 0;
  std::vector<char> img = EncodeSinglePingBsFile(BS_VERSION_1_0, p1, m1, /*omit_flags=*/true, &phoffset);
  std::vector<char> ping2_hdr = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_0, p1);
  const size_t ping2_offset = img.size();
  img.insert(img.end(), ping2_hdr.begin(), ping2_hdr.end());
  const std::vector<char> ping2_orig(img.begin() + static_cast<long>(ping2_offset), img.end());

  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
  std::fflush(fp.get());

  ASSERT_EQ(mbbs_setswradius(BS_VERSION_1_0, fp.get(), phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
            BS_SUCCESS);

  // Verify bytes at ping2_offset were overwritten by the newly added flags.
  std::vector<char> ping2_after(ping2_orig.size(), 0);
  ASSERT_EQ(std::fseek(fp.get(), static_cast<long>(ping2_offset), SEEK_SET), 0);
  ASSERT_EQ(std::fread(ping2_after.data(), 1, ping2_after.size(), fp.get()), ping2_after.size());
  EXPECT_NE(ping2_after, ping2_orig);
  free(m1);
}

// BUG(BUGS.md): png_ssincr == 0.0f produces ssstart = INT_MIN and writes before ssflags[0].
TEST_F(MbbsWrsampflagsTest, DISABLED_BugRepro_SetswradiusZeroIncrUnderflow) {
  Ping p = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 4, 0, 0);
  p.png_ssincr = 0.0f;
  p.png_sides[ACP_PORT].ps_ssxoffset = 0.0f;
  MemType *mem = mbbs_pngmemalloc(&p);
  ASSERT_NE(mem, nullptr);
  mbbs_test::PopulateSamplePingData(&p, mem);
  long phoffset = 0;
  std::vector<char> img = EncodeSinglePingBsFile(BS_VERSION_1_4, p, mem, false, &phoffset);
  mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
  ASSERT_EQ(std::fwrite(img.data(), 1, img.size(), fp.get()), img.size());
  std::fflush(fp.get());
  mbbs_setswradius(BS_VERSION_1_4, fp.get(), phoffset, ACP_PORT, BS_DTM_SIDESCAN, 10.0f);
  free(mem);
}

#if defined(__linux__) && defined(__GLIBC__)
TEST_F(MbbsWrsampflagsTest, CookieFileErrorPaths) {
  Ping p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 4, 8, 2, 2);
  MemType *mem = mbbs_pngmemalloc(&p);
  ASSERT_NE(mem, nullptr);
  mbbs_test::PopulateSamplePingData(&p, mem);
  long phoffset = 0;
  std::vector<char> img = EncodeSinglePingBsFile(BS_VERSION_1_4, p, mem, false, &phoffset);

  // 1. Seek #1 fail -> BS_FSEEK.
  {
    mbbs_test::CookieFile cf(img);
    cf.fail_seek_on_call = 1;
    FILE *fp = cf.Open();
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_FSEEK);
  }

  // 2. Truncated header -> BS_READ.
  {
    std::vector<char> short_hdr(img.begin(), img.begin() + phoffset + 8);
    mbbs_test::CookieFile cf(short_hdr);
    FILE *fp = cf.Open();
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_READ);
  }

  // 3. mbbs_pngrealloc failure (MEM_OOB -> BS_BADARG) using a larger ping than prior bswsf_databufsz.
  {
    Ping big_p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 500, 500, 100, 100);
    std::vector<char> big_phdr = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, big_p);
    mbbs_test::CookieFile cf(big_phdr);
    FILE *fp = cf.Open();
    mbbs_memmaxalloc(1);
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, 0, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_BADARG);
    mbbs_memmaxalloc(0);
  }

  // 4. Truncated ping data -> BS_READ.
  {
    std::vector<char> short_data(img.begin(), img.end() - 8);
    mbbs_test::CookieFile cf(short_data);
    FILE *fp = cf.Open();
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_READ);
  }

  // 5. Seek #2 fail -> BS_FSEEK.
  {
    mbbs_test::CookieFile cf(img);
    cf.fail_seek_on_call = 2;
    FILE *fp = cf.Open();
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_FSEEK);
  }

  // 6. Write fail -> BS_WRITE.
  {
    mbbs_test::CookieFile cf(img);
    cf.fail_write_after_bytes = 0;
    FILE *fp = cf.Open();
    EXPECT_EQ(mbbs_setswradius(BS_VERSION_1_4, fp, phoffset, ACP_PORT, BS_DTM_BATHYMETRY, 5.0f),
              BS_WRITE);
  }

  free(mem);
}
#endif

}  // namespace
