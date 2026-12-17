#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

class MbbsIoTest : public ::testing::Test {
 protected:
  void TearDown() override { mbbs_memmaxalloc(0); }
};

TEST_F(MbbsIoTest, FreeBsfMem) {
  EXPECT_EQ(mbbs_freebsfmem(nullptr), BS_BADARG);

  BSFile empty{};
  EXPECT_EQ(mbbs_freebsfmem(&empty), BS_SUCCESS);

  BSFile bsf{};
  char fn[] = "a.bs";
  char lg[] = "log";
  ASSERT_EQ(mbbs_appendstr(&bsf.bsf_srcfilenm, fn), BS_SUCCESS);
  ASSERT_EQ(mbbs_appendstr(&bsf.bsf_log, lg), BS_SUCCESS);
  EXPECT_EQ(mbbs_freebsfmem(&bsf), BS_SUCCESS);
  EXPECT_EQ(bsf.bsf_srcfilenm, nullptr);
  EXPECT_EQ(bsf.bsf_log, nullptr);
}

TEST_F(MbbsIoTest, XdrStringEncodeDecodeAndErrors) {
  std::vector<char> buf(256, 0);
  mbbs_test::XdrGuard xg;
  unsigned long bc = 0;

  // Null string and empty string encode as len=0 (4 bytes), and fail on 0-byte buffer.
  char *s_null = nullptr;
  xg.CreateMem(buf.data(), 0, XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &s_null, &bc), 0);

  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_xdrstring(&xg.xdr, &s_null, &bc), 1);
  EXPECT_EQ(bc, 4UL);

  char empty_arr[] = "";
  char *s_empty = empty_arr;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_xdrstring(&xg.xdr, &s_empty, &bc), 1);
  EXPECT_EQ(bc, 4UL);

  char *decoded = nullptr;
  xg.CreateMem(buf.data(), 4, XDR_DECODE);
  ASSERT_EQ(mbbs_xdrstring(&xg.xdr, &decoded, &bc), 1);
  EXPECT_EQ(bc, 4UL);
  EXPECT_EQ(decoded, nullptr);

  // Strings with lengths 1..8 exercise padding rem == 0..3.
  const char *samples[] = {"a", "ab", "abc", "abcd", "abcde"};
  for (const char *text : samples) {
    std::string copy(text);
    char *p = copy.data();
    xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
    ASSERT_EQ(mbbs_xdrstring(&xg.xdr, &p, &bc), 1);
    const unsigned int used = xdr_getpos(&xg.xdr);
    EXPECT_EQ(bc, used);

    char *out = nullptr;
    xg.CreateMem(buf.data(), used, XDR_DECODE);
    ASSERT_EQ(mbbs_xdrstring(&xg.xdr, &out, &bc), 1);
    ASSERT_NE(out, nullptr);
    EXPECT_STREQ(out, text);
    EXPECT_EQ(bc, used);
    free(out);

    // Encode truncation at 0 bytes and 4 bytes (after length int).
    p = copy.data();
    xg.CreateMem(buf.data(), 0, XDR_ENCODE);
    EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &p, &bc), 0);
    xg.CreateMem(buf.data(), 4, XDR_ENCODE);
    EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &p, &bc), 0);

    // Decode truncation at 0 bytes and 4 bytes.
    xg.CreateMem(buf.data(), 0, XDR_DECODE);
    EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &out, &bc), 0);
    out = nullptr;
    xg.CreateMem(buf.data(), 4, XDR_DECODE);
    EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &out, &bc), 0);
    // BUG(BUGS.md): Failed decode after calloc leaves *out allocated.
    free(out);
  }

  // Negative decoded length returns 0.
  int neg_len = -5;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(xdr_int(&xg.xdr, &neg_len));
  char *out_neg = nullptr;
  xg.CreateMem(buf.data(), 4, XDR_DECODE);
  EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &out_neg, &bc), 0);

  // Mismatched inner xdr_bytes length (ul != len) hits line 1309.
  int outer_len = 8;
  u_int inner_len = 4;
  char payload[] = "abcd";
  char *pp = payload;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(xdr_int(&xg.xdr, &outer_len));
  ASSERT_TRUE(xdr_bytes(&xg.xdr, &pp, &inner_len, 8));
  char *out_mismatch = nullptr;
  xg.CreateMem(buf.data(), xdr_getpos(&xg.xdr), XDR_DECODE);
  EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &out_mismatch, &bc), 0);
  // BUG(BUGS.md): mbbs_xdrstring leaves out_mismatch allocated on mismatch failure.
  free(out_mismatch);

  // XDR_FREE hits default branch and returns 1.
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_FREE);
  EXPECT_EQ(mbbs_xdrstring(&xg.xdr, &s_null, &bc), 1);
}

TEST_F(MbbsIoTest, FileHeaderEncodeDecodeAllVersionsAndTruncations) {
  std::vector<char> buf(4096, 0);
  mbbs_test::XdrGuard xg;

  char fn[] = "survey_file.mb62";
  char lg[] = "created by test;";
  BSFile src{};
  src.bsf_version = BS_VERSION_CURR;
  src.bsf_count = 42;
  src.bsf_flags = BS_SSSLANTRNG | BS_MSCEDGETRIM;
  src.bsf_inst = BS_INST_DSL120A;
  src.bsf_srcformat = BS_SFMT_MR1;
  src.bsf_srcfilenm = fn;
  src.bsf_log = lg;

  // Round-trip encode/decode via mbbs_wrbsfhdr / mbbs_rdbsfhdr.
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrbsfhdr(&src, &xg.xdr), BS_SUCCESS);
  const unsigned int full_len = xdr_getpos(&xg.xdr);
  EXPECT_EQ(bs_iobytecnt, full_len);

  BSFile dst{};
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mbbs_rdbsfhdr(&dst, &xg.xdr), BS_SUCCESS);
  EXPECT_EQ(bs_iobytecnt, full_len);
  EXPECT_EQ(dst.bsf_version, BS_VERSION_CURR);
  EXPECT_EQ(dst.bsf_count, 42);
  EXPECT_EQ(dst.bsf_flags, src.bsf_flags);
  EXPECT_EQ(dst.bsf_inst, BS_INST_DSL120A);
  EXPECT_EQ(dst.bsf_srcformat, BS_SFMT_MR1);
  EXPECT_STREQ(dst.bsf_srcfilenm, fn);
  EXPECT_STREQ(dst.bsf_log, lg);
  EXPECT_EQ(mbbs_freebsfmem(&dst), BS_SUCCESS);

  // Decode all older format versions.
  const int versions[] = {MR1_VERSION_1_0, MR1_VERSION_2_0, BS_VERSION_1_0, BS_VERSION_1_1,
                          BS_VERSION_1_2,  BS_VERSION_1_3,  BS_VERSION_1_4};
  for (int ver : versions) {
    std::vector<char> enc = mbbs_test::EncodeBSFileHeaderForVersion(ver, src);
    ASSERT_FALSE(enc.empty());
    BSFile dec{};
    xg.CreateMem(enc.data(), static_cast<unsigned int>(enc.size()), XDR_DECODE);
    ASSERT_EQ(mbbs_rdbsfhdr(&dec, &xg.xdr), BS_SUCCESS) << "version=" << ver;
    EXPECT_EQ(dec.bsf_version, ver);
    EXPECT_EQ(dec.bsf_count, 42);
    EXPECT_STREQ(dec.bsf_log, lg);
    if (ver == MR1_VERSION_1_0 || ver == MR1_VERSION_2_0) {
      EXPECT_EQ(dec.bsf_inst, BS_INST_UNDEFINED);
      EXPECT_EQ(dec.bsf_srcformat, BS_SFMT_UNDEFINED);
      EXPECT_EQ(dec.bsf_srcfilenm, nullptr);
    }
    mbbs_freebsfmem(&dec);
  }

  // Invalid version on decode returns BS_READ.
  int bad_ver = 9999;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(xdr_int(&xg.xdr, &bad_ver));
  BSFile bad_dec{};
  xg.CreateMem(buf.data(), 4, XDR_DECODE);
  EXPECT_EQ(mbbs_rdbsfhdr(&bad_dec, &xg.xdr), BS_READ);

  // XDR_FREE op returns 0.
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_FREE);
  EXPECT_EQ(mbbs_xdrbsfhdr(&src, &xg.xdr), 0);

  // Exhaustive truncation sweeps on XDR_ENCODE and XDR_DECODE for BS_VERSION_1_4.
  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    xg.CreateMem(buf.data(), trunc, XDR_ENCODE);
    EXPECT_EQ(mbbs_wrbsfhdr(&src, &xg.xdr), BS_WRITE) << "encode trunc=" << trunc;
  }

  std::vector<char> v14 = mbbs_test::EncodeBSFileHeaderForVersion(BS_VERSION_1_4, src);
  for (unsigned int trunc = 0; trunc < v14.size(); trunc += 4) {
    BSFile tmp{};
    xg.CreateMem(v14.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mbbs_rdbsfhdr(&tmp, &xg.xdr), BS_READ) << "decode trunc=" << trunc;
    // Note: if truncation happened after bsf_srcfilenm decoded, tmp.bsf_srcfilenm leaked unless freed.
    mbbs_freebsfmem(&tmp);
  }
}

TEST_F(MbbsIoTest, RdVersionAllVersionsAndErrors) {
  const int versions[] = {MR1_VERSION_1_0, MR1_VERSION_2_0, BS_VERSION_1_0, BS_VERSION_1_1,
                          BS_VERSION_1_2,  BS_VERSION_1_3,  BS_VERSION_1_4};
  for (int ver : versions) {
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    ASSERT_NE(fp.get(), nullptr);
    mbbs_test::XdrGuard xg;
    xg.CreateStdio(fp.get(), XDR_ENCODE);
    int v = ver;
    ASSERT_TRUE(xdr_int(&xg.xdr, &v));
    xg.Destroy();
    std::rewind(fp.get());

    int out = 0;
    EXPECT_EQ(mbbs_rdversion(fp.get(), &out), BS_SUCCESS);
    EXPECT_EQ(out, ver);
    EXPECT_EQ(bs_iobytecnt, 4UL);
  }

  // Invalid version -> BS_BADDATA.
  {
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    mbbs_test::XdrGuard xg;
    xg.CreateStdio(fp.get(), XDR_ENCODE);
    int v = 12345;
    ASSERT_TRUE(xdr_int(&xg.xdr, &v));
    xg.Destroy();
    std::rewind(fp.get());
    int out = 0;
    EXPECT_EQ(mbbs_rdversion(fp.get(), &out), BS_BADDATA);
  }

  // Empty file -> BS_FAILURE.
  {
    mbbs_test::FilePtr fp = mbbs_test::MakeTempFile();
    int out = 0;
    EXPECT_EQ(mbbs_rdversion(fp.get(), &out), BS_FAILURE);
  }
}

TEST_F(MbbsIoTest, PingHeaderAllVersionsValidationAndTruncations) {
  Ping p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI | PNG_BTYSSFLAGSABSENT, 2, 1, 1, 1, 3, 5, 2, 4);
  std::vector<char> buf(4096, 0);
  mbbs_test::XdrGuard xg;

  // Reset bs_ionaninit to exercise initialization inside mbbs_xdrpnghdr.
  bs_ionaninit = 0;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrpnghdr(&p, &xg.xdr), BS_SUCCESS);
  const unsigned int full_len = xdr_getpos(&xg.xdr);
  EXPECT_EQ(bs_iobytecnt, full_len);

  // Decode BS 1.4 via mbbs_rdpnghdr; verify PNG_BTYSSFLAGSABSENT was cleared on write.
  Ping dec{};
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mbbs_rdpnghdr(&dec, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
  EXPECT_EQ(dec.png_flags, static_cast<unsigned int>(PNG_XYZ | PNG_ABI));
  EXPECT_EQ(bs_iobytecnt, full_len);

  // Invalid version on mbbs_rdpnghdr and mbbs_xdrpnghdr.
  EXPECT_EQ(mbbs_rdpnghdr(&dec, &xg.xdr, 9999), BS_BADARG);
  EXPECT_EQ(mbbs_xdrpnghdr(&dec, &xg.xdr, 9999), 0);

  // Obsolete BS 1.0..1.3 reject XDR_ENCODE, allow XDR_DECODE.
  const int bs_versions[] = {BS_VERSION_1_0, BS_VERSION_1_1, BS_VERSION_1_2, BS_VERSION_1_3,
                             BS_VERSION_1_4};
  for (int ver : bs_versions) {
    if (ver != BS_VERSION_1_4) {
      xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
      EXPECT_EQ(mbbs_xdrpnghdr(&p, &xg.xdr, ver), 0);
    }
    std::vector<char> enc = mbbs_test::EncodePingHeaderForVersion(ver, p);
    ASSERT_FALSE(enc.empty());
    for (unsigned int trunc = 0; trunc < enc.size(); trunc += 4) {
      Ping tmp{};
      xg.CreateMem(enc.data(), trunc, XDR_DECODE);
      EXPECT_EQ(mbbs_rdpnghdr(&tmp, &xg.xdr, ver), BS_READ) << "ver=" << ver << " trunc=" << trunc;
    }
    Ping out{};
    xg.CreateMem(enc.data(), static_cast<unsigned int>(enc.size()), XDR_DECODE);
    ASSERT_EQ(mbbs_rdpnghdr(&out, &xg.xdr, ver), BS_SUCCESS);
    if (ver == BS_VERSION_1_0) {
      EXPECT_NE(mbbs_isnanf(out.png_cond), 0);
    }
    if (ver < BS_VERSION_1_2) {
      EXPECT_FLOAT_EQ(out.png_sides[ACP_PORT].ps_ssndrmask, 0.0f);
    }
    if (ver < BS_VERSION_1_4) {
      EXPECT_EQ(out.png_ssyoffsetmode, PNG_SSYOM_UNKNOWN);
      EXPECT_NE(mbbs_isnanf(out.png_sides[ACP_PORT].ps_ssyoffset), 0);
    }
  }

  // MR1 v1 and MR1 v2 via mbbs_rdpnghdr (both valid and failing).
  for (int ver : {MR1_VERSION_1_0, MR1_VERSION_2_0}) {
    std::vector<char> enc = mbbs_test::EncodePingHeaderForVersion(ver, p);
    Ping out{};
    xg.CreateMem(enc.data(), static_cast<unsigned int>(enc.size()), XDR_DECODE);
    EXPECT_EQ(mbbs_rdpnghdr(&out, &xg.xdr, ver), BS_SUCCESS);
    xg.CreateMem(enc.data(), 4, XDR_DECODE);
    EXPECT_EQ(mbbs_rdpnghdr(&out, &xg.xdr, ver), BS_READ);
  }

  // Truncation sweep on XDR_ENCODE for BS_VERSION_1_4.
  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    xg.CreateMem(buf.data(), trunc, XDR_ENCODE);
    EXPECT_EQ(mbbs_wrpnghdr(&p, &xg.xdr), BS_WRITE) << "encode trunc=" << trunc;
  }

  // timeval overflow checks on XDR_ENCODE.
  Ping bad_tv = p;
  bad_tv.png_tm.tv_sec = static_cast<time_t>(INT32_MAX) + 1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_wrpnghdr(&bad_tv, &xg.xdr), BS_WRITE);
  bad_tv.png_tm.tv_sec = static_cast<time_t>(INT32_MIN) - 1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_wrpnghdr(&bad_tv, &xg.xdr), BS_WRITE);
  if (sizeof(p.png_tm.tv_usec) > 4) {
    bad_tv = p;
    bad_tv.png_tm.tv_usec = static_cast<suseconds_t>(INT32_MAX) + 1;
    xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
    EXPECT_EQ(mbbs_wrpnghdr(&bad_tv, &xg.xdr), BS_WRITE);
  }

  // Negative sensor counts and negative side counts rejected on encode/decode.
  Ping bad_cnt = p;
  bad_cnt.png_compass.sns_nsamps = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpnghdr(&bad_cnt, &xg.xdr, BS_VERSION_1_4), 0);
  bad_cnt = p;
  bad_cnt.png_depth.sns_nsamps = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpnghdr(&bad_cnt, &xg.xdr, BS_VERSION_1_4), 0);
  bad_cnt = p;
  bad_cnt.png_pitch.sns_nsamps = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpnghdr(&bad_cnt, &xg.xdr, BS_VERSION_1_4), 0);
  bad_cnt = p;
  bad_cnt.png_roll.sns_nsamps = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpnghdr(&bad_cnt, &xg.xdr, BS_VERSION_1_4), 0);

  PingSide bad_ps = p.png_sides[ACP_PORT];
  bad_ps.ps_btycount = -1;
  unsigned long sidebc = 0;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrside(&bad_ps, &xg.xdr, BS_VERSION_1_4, &sidebc), 0);
  bad_ps = p.png_sides[ACP_PORT];
  bad_ps.ps_sscount = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrside(&bad_ps, &xg.xdr, BS_VERSION_1_4, &sidebc), 0);

  // BUG(BUGS.md): mbbs_xdrside adds ps_ssyoffset (4 bytes) to bs_iobytecnt instead of *bytecnt,
  // returning *bytecnt == 32 instead of 36 on BS_VERSION_1_4.
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_xdrside(&p.png_sides[ACP_PORT], &xg.xdr, BS_VERSION_1_4, &sidebc), 1);
  EXPECT_EQ(sidebc, 32UL);
}

// BUG(BUGS.md): mbbs_xdrpnghdr reads uninitialized Ping fields when x_op == XDR_FREE.
TEST_F(MbbsIoTest, DISABLED_BugRepro_XdrPngHdrFreeUninit) {
  Ping uninit;
  char buf[64]{};
  mbbs_test::XdrGuard xg;
  xg.CreateMem(buf, sizeof(buf), XDR_FREE);
  mbbs_xdrpnghdr(&uninit, &xg.xdr, BS_VERSION_1_4);
}

TEST_F(MbbsIoTest, PingDataAndPdDataRoundTripsErrorsAndTruncations) {
  mbbs_test::XdrGuard xg;
  std::vector<char> buf(8192, 0);

  for (unsigned int flags : {static_cast<unsigned int>(PNG_CLEAR),
                             static_cast<unsigned int>(PNG_XYZ | PNG_ABI)}) {
    Ping p = mbbs_test::MakeSamplePing(flags, 2, 1, 1, 1, 3, 5, 2, 4);
    MemType *mem = mbbs_pngmemalloc(&p);
    ASSERT_NE(mem, nullptr);
    mbbs_test::PopulateSamplePingData(&p, mem);

    // mbbs_wrpngdata / mbbs_rdpngdata round-trip.
    xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
    ASSERT_EQ(mbbs_wrpngdata(&p, mem, &xg.xdr), BS_SUCCESS);
    const unsigned int full_len = xdr_getpos(&xg.xdr);
    EXPECT_EQ(bs_iobytecnt, full_len);

    MemType *mem_dec = mbbs_pngmemalloc(&p);
    ASSERT_NE(mem_dec, nullptr);
    xg.CreateMem(buf.data(), full_len, XDR_DECODE);
    ASSERT_EQ(mbbs_rdpngdata(&p, mem_dec, &xg.xdr), BS_SUCCESS);
    EXPECT_EQ(bs_iobytecnt, full_len);

    PingData pd_src{}, pd_dst{};
    ASSERT_EQ(mbbs_getpngdataptrs(&p, mem, &pd_src), BS_SUCCESS);
    ASSERT_EQ(mbbs_getpngdataptrs(&p, mem_dec, &pd_dst), BS_SUCCESS);
    EXPECT_FLOAT_EQ(pd_dst.pd_bty[ACP_PORT][0], pd_src.pd_bty[ACP_PORT][0]);
    EXPECT_EQ(pd_dst.pd_ssflags[ACP_STBD][3], pd_src.pd_ssflags[ACP_STBD][3]);

    // Exhaustive encode & decode truncation sweeps for wrpngdata/rdpngdata/wrpngpddata/rdpngpddata.
    for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
      xg.CreateMem(buf.data(), trunc, XDR_ENCODE);
      EXPECT_EQ(mbbs_wrpngdata(&p, mem, &xg.xdr), BS_WRITE);
      xg.CreateMem(buf.data(), trunc, XDR_ENCODE);
      EXPECT_EQ(mbbs_wrpngpddata(&p, &pd_src, &xg.xdr), BS_WRITE);

      xg.CreateMem(buf.data(), trunc, XDR_DECODE);
      EXPECT_EQ(mbbs_rdpngdata(&p, mem_dec, &xg.xdr), BS_READ);
      xg.CreateMem(buf.data(), trunc, XDR_DECODE);
      // BUG(BUGS.md): mbbs_rdpngpddata returns BS_WRITE instead of BS_READ on failure.
      EXPECT_EQ(mbbs_rdpngpddata(&p, &pd_dst, &xg.xdr), BS_WRITE);
    }

    // Success paths for wrpngpddata / rdpngpddata.
    xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
    ASSERT_EQ(mbbs_wrpngpddata(&p, &pd_src, &xg.xdr), BS_SUCCESS);
    xg.CreateMem(buf.data(), full_len, XDR_DECODE);
    ASSERT_EQ(mbbs_rdpngpddata(&p, &pd_dst, &xg.xdr), BS_SUCCESS);

    free(mem);
    free(mem_dec);
  }

  // Flagless decode (PNG_BTYSSFLAGSABSENT) fills flags with BTYD_CLEAR / SSD_CLEAR.
  Ping p_noflags = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI | PNG_BTYSSFLAGSABSENT, 1, 1, 1, 1, 2, 5, 2, 4);
  MemType *mem_nf = mbbs_pngmemalloc(&p_noflags);
  ASSERT_NE(mem_nf, nullptr);
  mbbs_test::PopulateSamplePingData(&p_noflags, mem_nf);
  std::vector<char> raw_nf = mbbs_test::EncodePingDataRaw(p_noflags, mem_nf, /*omit_flags=*/true);
  ASSERT_FALSE(raw_nf.empty());

  MemType *mem_nf_dec = mbbs_pngmemalloc(&p_noflags);
  ASSERT_NE(mem_nf_dec, nullptr);
  PingData pd_nf{};
  ASSERT_EQ(mbbs_getpngdataptrs(&p_noflags, mem_nf_dec, &pd_nf), BS_SUCCESS);
  pd_nf.pd_btyflags[ACP_PORT][0] = BTYD_MISC;
  pd_nf.pd_ssflags[ACP_PORT][0] = SSD_MISC;
  xg.CreateMem(raw_nf.data(), static_cast<unsigned int>(raw_nf.size()), XDR_DECODE);
  ASSERT_EQ(mbbs_rdpngdata(&p_noflags, mem_nf_dec, &xg.xdr), BS_SUCCESS);
  EXPECT_EQ(pd_nf.pd_btyflags[ACP_PORT][0], static_cast<unsigned int>(BTYD_CLEAR));
  EXPECT_EQ(pd_nf.pd_ssflags[ACP_PORT][0], static_cast<unsigned char>(SSD_CLEAR));
  free(mem_nf);
  free(mem_nf_dec);

  // mbbs_xdrpngdata rejects invalid Ping via mbbs_getpngdataptrs failure.
  Ping bad_p = mbbs_test::MakeSamplePing(PNG_CLEAR, -1, 0, 0, 0, 0, 0, 0, 0);
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpngdata(&bad_p, buf.data(), &xg.xdr), 0);

  // Every null-pointer check in mbbs_xdrpngpddata.
  Ping full_p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 1, 1, 1, 1);
  MemType *mem_full = mbbs_pngmemalloc(&full_p);
  ASSERT_NE(mem_full, nullptr);
  mbbs_test::PopulateSamplePingData(&full_p, mem_full);
  PingData base_pd{};
  ASSERT_EQ(mbbs_getpngdataptrs(&full_p, mem_full, &base_pd), BS_SUCCESS);

  auto check_null_ptr = [&](auto fn) {
    PingData pd_copy = base_pd;
    fn(&pd_copy);
    xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
    EXPECT_EQ(mbbs_xdrpngpddata(&full_p, &pd_copy, &xg.xdr), 0);
  };
  check_null_ptr([](PingData *d) { d->pd_compass = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_depth = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_pitch = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_roll = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_bty[ACP_PORT] = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_btyflags[ACP_PORT] = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_ss[ACP_PORT] = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_ssflags[ACP_PORT] = nullptr; });
  check_null_ptr([](PingData *d) { d->pd_abi[ACP_PORT] = nullptr; });

  // Negative ps_btycount triggers `if (n < 0) return 0` cleanly without integer overflow UB.
  Ping neg_bty = full_p;
  neg_bty.png_sides[ACP_PORT].ps_btycount = -1;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_xdrpngpddata(&neg_bty, &base_pd, &xg.xdr), 0);

  // Truncation on ABI fields specifically.
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrpngpddata(&full_p, &base_pd, &xg.xdr), BS_SUCCESS);
  const unsigned int full_p_len = xdr_getpos(&xg.xdr);
  for (unsigned int off = 4; off <= 32; off += 4) {
    xg.CreateMem(buf.data(), full_p_len - off, XDR_ENCODE);
    EXPECT_EQ(mbbs_wrpngpddata(&full_p, &base_pd, &xg.xdr), BS_WRITE);
  }

  free(mem_full);
}

TEST_F(MbbsIoTest, RdPingAndWrPing) {
  Ping p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 2, 4, 2, 5);
  MemType *mem = mbbs_pngmemalloc(&p);
  ASSERT_NE(mem, nullptr);
  mbbs_test::PopulateSamplePingData(&p, mem);

  std::vector<char> buf(4096, 0);
  mbbs_test::XdrGuard xg;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrpng(&p, mem, &xg.xdr), BS_SUCCESS);
  const unsigned int full_len = xdr_getpos(&xg.xdr);
  EXPECT_EQ(bs_iobytecnt, full_len);

  // Round-trip read.
  Ping p_out{};
  MemType *mem_out = nullptr;
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mbbs_rdpng(&p_out, &mem_out, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
  ASSERT_NE(mem_out, nullptr);
  EXPECT_EQ(bs_iobytecnt, full_len);
  free(mem_out);

  // Invalid version -> BS_BADARG; truncated header -> BS_READ.
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  EXPECT_EQ(mbbs_rdpng(&p_out, &mem_out, &xg.xdr, 9999), BS_BADARG);
  xg.CreateMem(buf.data(), 4, XDR_DECODE);
  EXPECT_EQ(mbbs_rdpng(&p_out, &mem_out, &xg.xdr, BS_VERSION_1_4), BS_READ);

  // BUG(BUGS.md): mbbs_rdpng checks `mbbs_rdpngdata(...) < 0` instead of `!= BS_SUCCESS`,
  // so truncated ping data after a valid header erroneously returns BS_SUCCESS.
  xg.CreateMem(buf.data(), full_len - 8, XDR_DECODE);
  MemType *partial_mem = nullptr;
  EXPECT_EQ(mbbs_rdpng(&p_out, &partial_mem, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
  free(partial_mem);

  // Huge ping header causes mbbs_pngmemalloc to fail -> BS_MEMALLOC.
  Ping huge_hdr = p;
  huge_hdr.png_sides[ACP_PORT].ps_btycount = 200000000;
  std::vector<char> huge_enc = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, huge_hdr);
  xg.CreateMem(huge_enc.data(), static_cast<unsigned int>(huge_enc.size()), XDR_DECODE);
  MemType *huge_mem = nullptr;
  EXPECT_EQ(mbbs_rdpng(&p_out, &huge_mem, &xg.xdr, BS_VERSION_1_4), BS_MEMALLOC);

  // mbbs_wrpng failure on header and on data.
  xg.CreateMem(buf.data(), 4, XDR_ENCODE);
  EXPECT_EQ(mbbs_wrpng(&p, mem, &xg.xdr), BS_WRITE);
  xg.CreateMem(buf.data(), full_len - 8, XDR_ENCODE);
  EXPECT_EQ(mbbs_wrpng(&p, mem, &xg.xdr), BS_WRITE);

  free(mem);
}

TEST_F(MbbsIoTest, SeekPngAndSeekPngDataAllBranches) {
  std::vector<char> stream(16384, 0);
  mbbs_test::XdrGuard xg;

  // Ping 1: PNG_XYZ | PNG_ABI, sscount = 4 (rem == 0) and 5 (rem > 0).
  Ping p1 = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 2, 1, 1, 1, 2, 4, 2, 5);
  MemType *m1 = mbbs_pngmemalloc(&p1);
  ASSERT_NE(m1, nullptr);
  mbbs_test::PopulateSamplePingData(&p1, m1);

  // Ping 2: without PNG_XYZ / PNG_ABI, sscount = 0.
  Ping p2 = mbbs_test::MakeSamplePing(PNG_CLEAR, 1, 0, 0, 0, 1, 0, 1, 0);
  MemType *m2 = mbbs_pngmemalloc(&p2);
  ASSERT_NE(m2, nullptr);
  mbbs_test::PopulateSamplePingData(&p2, m2);

  xg.CreateMem(stream.data(), static_cast<unsigned int>(stream.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrpng(&p1, m1, &xg.xdr), BS_SUCCESS);
  const unsigned int p1_bytes = xdr_getpos(&xg.xdr);
  ASSERT_EQ(mbbs_wrpng(&p2, m2, &xg.xdr), BS_SUCCESS);
  const unsigned int total_bytes = xdr_getpos(&xg.xdr);

  // Seek 0 pings and invalid version.
  xg.CreateMem(stream.data(), total_bytes, XDR_DECODE);
  EXPECT_EQ(mbbs_seekpng(0, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
  EXPECT_EQ(mbbs_seekpng(1, &xg.xdr, 9999), BS_BADARG);

  // Seek 2 pings across all 7 version branches for switch check; verify final stream pos.
  xg.CreateMem(stream.data(), total_bytes, XDR_DECODE);
  ASSERT_EQ(mbbs_seekpng(2, &xg.xdr, BS_VERSION_1_4), BS_SUCCESS);
  EXPECT_EQ(xdr_getpos(&xg.xdr), total_bytes);
  EXPECT_EQ(bs_iobytecnt, total_bytes);

  // Exhaustive truncation sweep on mbbs_seekpng for ping 1 (hits every BS_READ).
  for (unsigned int trunc = 0; trunc < p1_bytes; trunc += 4) {
    xg.CreateMem(stream.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mbbs_seekpng(1, &xg.xdr, BS_VERSION_1_4), BS_READ) << "seekpng trunc=" << trunc;
  }

  // Test mbbs_seekpngdata standalone and truncation sweep.
  std::vector<char> p1_data = mbbs_test::EncodePingDataRaw(p1, m1, false);
  ASSERT_FALSE(p1_data.empty());
  xg.CreateMem(p1_data.data(), static_cast<unsigned int>(p1_data.size()), XDR_DECODE);
  ASSERT_EQ(mbbs_seekpngdata(&p1, &xg.xdr), BS_SUCCESS);
  EXPECT_EQ(bs_iobytecnt, p1_data.size());

  for (unsigned int trunc = 0; trunc < p1_data.size(); trunc += 4) {
    xg.CreateMem(p1_data.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mbbs_seekpngdata(&p1, &xg.xdr), BS_READ) << "seekpngdata trunc=" << trunc;
  }

  // Seek flagless (PNG_BTYSSFLAGSABSENT) ping from MR1 v1, MR1 v2, BS 1.0, BS 1.1, BS 1.2, BS 1.3.
  for (int ver : {MR1_VERSION_1_0, MR1_VERSION_2_0, BS_VERSION_1_0, BS_VERSION_1_1, BS_VERSION_1_2,
                  BS_VERSION_1_3}) {
    Ping pf = p1;
    pf.png_flags = PNG_BTYSSFLAGSABSENT | PNG_XYZ;
    std::vector<char> hdr = mbbs_test::EncodePingHeaderForVersion(ver, pf);
    std::vector<char> dat = mbbs_test::EncodePingDataRaw(pf, m1, /*omit_flags=*/true);
    std::vector<char> comb = hdr;
    comb.insert(comb.end(), dat.begin(), dat.end());
    xg.CreateMem(comb.data(), static_cast<unsigned int>(comb.size()), XDR_DECODE);
    EXPECT_EQ(mbbs_seekpng(1, &xg.xdr, ver), BS_SUCCESS) << "ver=" << ver;

    xg.CreateMem(dat.data(), static_cast<unsigned int>(dat.size()), XDR_DECODE);
    EXPECT_EQ(mbbs_seekpngdata(&pf, &xg.xdr), BS_SUCCESS);
  }

  // Exercise MEM_OOB -> BS_BADARG in mbbs_seekpng and mbbs_seekpngdata by growing ssflagbufsz.
  // Note: sidescan float samples (n floats) must be present in the stream before ssflagbuf alloc.
  Ping p_bigss = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 2000, 0, 0);
  std::vector<char> hdr_big = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, p_bigss);
  std::vector<char> big_ss_bytes(hdr_big.size() + 2500U * 4U, 0);
  std::memcpy(big_ss_bytes.data(), hdr_big.data(), hdr_big.size());
  mbbs_memmaxalloc(1);
  xg.CreateMem(big_ss_bytes.data(), static_cast<unsigned int>(big_ss_bytes.size()), XDR_DECODE);
  EXPECT_EQ(mbbs_seekpng(1, &xg.xdr, BS_VERSION_1_4), BS_BADARG);
  mbbs_memmaxalloc(0);

  Ping p_bigss2 = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 2500, 0, 0);
  mbbs_memmaxalloc(1);
  xg.CreateMem(big_ss_bytes.data(), static_cast<unsigned int>(big_ss_bytes.size()), XDR_DECODE);
  EXPECT_EQ(mbbs_seekpngdata(&p_bigss2, &xg.xdr), BS_BADARG);
  mbbs_memmaxalloc(0);

  free(m1);
  free(m2);
}

TEST_F(MbbsIoTest, CopyPngRoundTripLegacyAndTruncations) {
  mbbs_test::XdrGuard xis, xos;

  // Ping 1: XYZ + ABI + sidescan rem == 0 (4) and rem > 0 (5).
  Ping p1 = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 1, 1, 1, 1, 2, 4, 2, 5);
  MemType *m1 = mbbs_pngmemalloc(&p1);
  ASSERT_NE(m1, nullptr);
  mbbs_test::PopulateSamplePingData(&p1, m1);

  std::vector<char> in_buf(8192, 0);
  std::vector<char> out_buf(8192, 0);
  xis.CreateMem(in_buf.data(), static_cast<unsigned int>(in_buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_wrpng(&p1, m1, &xis.xdr), BS_SUCCESS);
  const unsigned int in_len = xdr_getpos(&xis.xdr);

  // Normal copy.
  xis.CreateMem(in_buf.data(), in_len, XDR_DECODE);
  xos.CreateMem(out_buf.data(), static_cast<unsigned int>(out_buf.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_4), BS_SUCCESS);
  const unsigned int out_len = xdr_getpos(&xos.xdr);
  EXPECT_EQ(bs_iobytecnt, out_len);

  // Verify copied ping decodes identically.
  Ping p_verify{};
  MemType *m_verify = nullptr;
  xis.CreateMem(out_buf.data(), out_len, XDR_DECODE);
  ASSERT_EQ(mbbs_rdpng(&p_verify, &m_verify, &xis.xdr, BS_VERSION_1_4), BS_SUCCESS);
  free(m_verify);

  // Invalid version -> BS_BADARG.
  xis.CreateMem(in_buf.data(), in_len, XDR_DECODE);
  xos.CreateMem(out_buf.data(), static_cast<unsigned int>(out_buf.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, 9999), BS_BADARG);

  // Exhaustive input truncation sweep -> BS_READ.
  for (unsigned int trunc = 0; trunc < in_len; trunc += 4) {
    xis.CreateMem(in_buf.data(), trunc, XDR_DECODE);
    xos.CreateMem(out_buf.data(), static_cast<unsigned int>(out_buf.size()), XDR_ENCODE);
    EXPECT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_4), BS_READ) << "in trunc=" << trunc;
  }

  // Exhaustive output truncation sweep -> BS_WRITE (and BS_READ bug on xdr_bytes(xdros) failure).
  for (unsigned int trunc = 0; trunc < out_len; trunc += 4) {
    xis.CreateMem(in_buf.data(), in_len, XDR_DECODE);
    xos.CreateMem(out_buf.data(), trunc, XDR_ENCODE);
    int res = mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_4);
    EXPECT_TRUE(res == BS_WRITE || res == BS_READ) << "out trunc=" << trunc << " res=" << res;
  }

  // Legacy flagless (PNG_BTYSSFLAGSABSENT) ping copy populates BTYD_CLEAR / SSD_CLEAR.
  Ping p_old = mbbs_test::MakeSamplePing(PNG_BTYSSFLAGSABSENT | PNG_XYZ, 1, 0, 0, 0, 2, 5, 1, 0);
  std::vector<char> hdr_old = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_0, p_old);
  MemType *m_old = mbbs_pngmemalloc(&p_old);
  ASSERT_NE(m_old, nullptr);
  mbbs_test::PopulateSamplePingData(&p_old, m_old);
  std::vector<char> dat_old = mbbs_test::EncodePingDataRaw(p_old, m_old, /*omit_flags=*/true);
  std::vector<char> stream_old = hdr_old;
  stream_old.insert(stream_old.end(), dat_old.begin(), dat_old.end());

  std::vector<char> out_old(8192, 0);
  xis.CreateMem(stream_old.data(), static_cast<unsigned int>(stream_old.size()), XDR_DECODE);
  xos.CreateMem(out_old.data(), static_cast<unsigned int>(out_old.size()), XDR_ENCODE);
  ASSERT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_0), BS_SUCCESS);

  Ping p_upgraded{};
  MemType *m_upgraded = nullptr;
  xis.CreateMem(out_old.data(), xdr_getpos(&xos.xdr), XDR_DECODE);
  ASSERT_EQ(mbbs_rdpng(&p_upgraded, &m_upgraded, &xis.xdr, BS_VERSION_1_4), BS_SUCCESS);
  EXPECT_EQ(p_upgraded.png_flags & PNG_BTYSSFLAGSABSENT, 0U);
  free(m_old);
  free(m_upgraded);

  // MEM_OOB -> BS_BADARG in mbbs_copypng (stream must supply header + 3000 sidescan floats).
  Ping p_bigss = mbbs_test::MakeSamplePing(PNG_CLEAR, 0, 0, 0, 0, 0, 3000, 0, 0);
  std::vector<char> hdr_big = mbbs_test::EncodePingHeaderForVersion(BS_VERSION_1_4, p_bigss);
  std::vector<char> copypng_in(hdr_big.size() + 3000U * 4U, 0);
  std::memcpy(copypng_in.data(), hdr_big.data(), hdr_big.size());
  std::vector<char> copypng_out(32768, 0);
  mbbs_memmaxalloc(1);
  xis.CreateMem(copypng_in.data(), static_cast<unsigned int>(copypng_in.size()), XDR_DECODE);
  xos.CreateMem(copypng_out.data(), static_cast<unsigned int>(copypng_out.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_copypng(1, &xis.xdr, &xos.xdr, BS_VERSION_1_4), BS_BADARG);
  mbbs_memmaxalloc(0);

  free(m1);
}

}  // namespace
