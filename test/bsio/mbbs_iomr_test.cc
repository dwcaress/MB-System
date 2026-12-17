#include <cmath>
#include <cstring>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

TEST(MbbsIomrTest, Mr1V1SideRejectsEncodeAndDecodesFullAndTruncated) {
  PingSide ps{};
  std::vector<char> buf(128, 0);
  unsigned long bc = 999;

  mbbs_test::XdrGuard xg;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mr1_xdrsidev1(&ps, &xg.xdr, &bc), 0);
  EXPECT_EQ(bc, 0UL);

  // Encode an MR1 v1 side manually.
  PingSide src{};
  src.ps_xmitpwr = 55.0f;  // MR1 v1 ignores stored trans[0..1] and sets NaN.
  src.ps_gain = 12.0f;     // MR1 v1 ignores stored gain and sets NaN.
  src.ps_pulse = 0.0f;     // 0 -> replaced with NaN.
  src.ps_btycount = 7;
  src.ps_btypad = 99;
  src.ps_ssxoffset = 3.5f;
  src.ps_sscount = 15;
  src.ps_sspad = 88;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(mbbs_test::EncodePingSideForVersion(&xg.xdr, MR1_VERSION_1_0, src));
  const unsigned int full_len = xdr_getpos(&xg.xdr);
  ASSERT_EQ(full_len, 28U);

  // Reset bs_ionaninit so mr1_xdrsidev1 initializes bs_ionanf/bs_ionand directly.
  bs_ionaninit = 0;
  PingSide dst{};
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mr1_xdrsidev1(&dst, &xg.xdr, &bc), 1);
  EXPECT_EQ(bc, 28UL);
  EXPECT_NE(mbbs_isnanf(dst.ps_xmitpwr), 0);
  EXPECT_NE(mbbs_isnanf(dst.ps_gain), 0);
  EXPECT_NE(mbbs_isnanf(dst.ps_pulse), 0);
  EXPECT_EQ(dst.ps_btycount, 7);
  EXPECT_EQ(dst.ps_btypad, 0);
  EXPECT_FLOAT_EQ(dst.ps_ssxoffset, 3.5f);
  EXPECT_EQ(dst.ps_sscount, 15);
  EXPECT_EQ(dst.ps_sspad, 0);

  // Non-zero ps_pulse is preserved.
  src.ps_pulse = 2.5f;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(mbbs_test::EncodePingSideForVersion(&xg.xdr, MR1_VERSION_1_0, src));
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mr1_xdrsidev1(&dst, &xg.xdr, &bc), 1);
  EXPECT_FLOAT_EQ(dst.ps_pulse, 2.5f);

  // Truncation sweep covers every xdr_* failure check in mr1_xdrsidev1.
  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    PingSide tmp{};
    xg.CreateMem(buf.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mr1_xdrsidev1(&tmp, &xg.xdr, &bc), 0) << "trunc=" << trunc;
  }
}

TEST(MbbsIomrTest, Mr1V1PingHdrRejectsEncodeAndDecodesFullAndTruncated) {
  Ping p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 2, 2, 2, 2, 3, 4, 5, 6);
  p.png_sides[ACP_PORT].ps_pulse = 0.0f;
  p.png_sides[ACP_STBD].ps_pulse = 1.25f;

  std::vector<char> unused(256, 0);
  mbbs_test::XdrGuard xg;
  xg.CreateMem(unused.data(), static_cast<unsigned int>(unused.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_mr1_xdrpnghdrv1(&p, &xg.xdr), 0);

  std::vector<char> encoded = mbbs_test::EncodePingHeaderForVersion(MR1_VERSION_1_0, p);
  ASSERT_FALSE(encoded.empty());
  const unsigned int full_len = static_cast<unsigned int>(encoded.size());

  // Reset bs_ionaninit so mbbs_mr1_xdrpnghdrv1 initializes NaNs.
  bs_ionaninit = 0;
  Ping out{};
  xg.CreateMem(encoded.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mbbs_mr1_xdrpnghdrv1(&out, &xg.xdr), 1);
  EXPECT_EQ(bs_iobytecnt, full_len);
  EXPECT_EQ(out.png_flags, static_cast<unsigned int>(PNG_BTYSSFLAGSABSENT));
  EXPECT_EQ(out.png_tm.tv_sec, p.png_tm.tv_sec);
  EXPECT_EQ(out.png_tm.tv_usec, p.png_tm.tv_usec);
  EXPECT_NE(mbbs_isnanf(out.png_period), 0);
  EXPECT_NE(mbbs_isnand(out.png_slon), 0);
  EXPECT_NE(mbbs_isnand(out.png_slat), 0);
  EXPECT_DOUBLE_EQ(out.png_tlon, p.png_tlon);
  EXPECT_DOUBLE_EQ(out.png_tlat, p.png_tlat);
  EXPECT_FLOAT_EQ(out.png_tcourse, p.png_tcourse);
  EXPECT_EQ(out.png_compass.sns_nsamps, 0);
  EXPECT_EQ(out.png_snspad, 0);
  EXPECT_EQ(out.png_ssyoffsetmode, PNG_SSYOM_UNKNOWN);
  EXPECT_NE(mbbs_isnanf(out.png_cond), 0);
  EXPECT_FLOAT_EQ(out.png_sides[ACP_PORT].ps_bdrange, out.png_alt);
  EXPECT_FLOAT_EQ(out.png_sides[ACP_STBD].ps_pulse, 1.25f);
  EXPECT_NE(mbbs_isnanf(out.png_sides[ACP_STBD].ps_ssyoffset), 0);

  // Truncation sweep covers every xdr_* failure return in mbbs_mr1_xdrpnghdrv1.
  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    Ping tmp{};
    xg.CreateMem(encoded.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mbbs_mr1_xdrpnghdrv1(&tmp, &xg.xdr), 0) << "trunc=" << trunc;
  }

  // BUG(BUGS.md): MR1 v1 decode accepts negative btycount/sscount without validating.
  Ping neg = p;
  neg.png_sides[ACP_PORT].ps_btycount = -5;
  std::vector<char> neg_enc = mbbs_test::EncodePingHeaderForVersion(MR1_VERSION_1_0, neg);
  xg.CreateMem(neg_enc.data(), static_cast<unsigned int>(neg_enc.size()), XDR_DECODE);
  EXPECT_EQ(mbbs_mr1_xdrpnghdrv1(&out, &xg.xdr), 1);
  EXPECT_EQ(out.png_sides[ACP_PORT].ps_btycount, -5);
}

TEST(MbbsIomrTest, Mr1V2SideRejectsEncodeAndDecodesFullAndTruncated) {
  PingSide ps{};
  std::vector<char> buf(128, 0);
  unsigned long bc = 999;

  mbbs_test::XdrGuard xg;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  EXPECT_EQ(mr1_xdrsidev2(&ps, &xg.xdr, &bc), 0);
  EXPECT_EQ(bc, 0UL);

  PingSide src = {0.9f, 11.0f, 0.4f, 120.0f, 8, 5, 4.0f, 20, 6, 1.0f, 0.5f};
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);
  ASSERT_TRUE(mbbs_test::EncodePingSideForVersion(&xg.xdr, MR1_VERSION_2_0, src));
  const unsigned int full_len = xdr_getpos(&xg.xdr);
  ASSERT_EQ(full_len, 28U);

  PingSide dst{};
  xg.CreateMem(buf.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mr1_xdrsidev2(&dst, &xg.xdr, &bc), 1);
  EXPECT_EQ(bc, 28UL);
  EXPECT_FLOAT_EQ(dst.ps_xmitpwr, 0.9f);
  EXPECT_FLOAT_EQ(dst.ps_gain, 11.0f);
  EXPECT_FLOAT_EQ(dst.ps_pulse, 0.4f);
  EXPECT_FLOAT_EQ(dst.ps_bdrange, 120.0f);
  EXPECT_EQ(dst.ps_btycount, 8);
  EXPECT_EQ(dst.ps_btypad, 0);
  EXPECT_FLOAT_EQ(dst.ps_ssxoffset, 4.0f);
  EXPECT_EQ(dst.ps_sscount, 20);
  EXPECT_EQ(dst.ps_sspad, 0);

  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    PingSide tmp{};
    xg.CreateMem(buf.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mr1_xdrsidev2(&tmp, &xg.xdr, &bc), 0) << "trunc=" << trunc;
  }
}

TEST(MbbsIomrTest, Mr1V2PingHdrRejectsEncodeAndDecodesFullAndTruncated) {
  Ping p = mbbs_test::MakeSamplePing(PNG_XYZ | PNG_ABI, 2, 3, 4, 5, 6, 7, 8, 9);

  std::vector<char> unused(512, 0);
  mbbs_test::XdrGuard xg;
  xg.CreateMem(unused.data(), static_cast<unsigned int>(unused.size()), XDR_ENCODE);
  EXPECT_EQ(mbbs_mr1_xdrpnghdrv2(&p, &xg.xdr), 0);

  std::vector<char> encoded = mbbs_test::EncodePingHeaderForVersion(MR1_VERSION_2_0, p);
  ASSERT_FALSE(encoded.empty());
  const unsigned int full_len = static_cast<unsigned int>(encoded.size());

  bs_ionaninit = 0;
  Ping out{};
  xg.CreateMem(encoded.data(), full_len, XDR_DECODE);
  ASSERT_EQ(mbbs_mr1_xdrpnghdrv2(&out, &xg.xdr), 1);
  EXPECT_EQ(bs_iobytecnt, full_len);
  EXPECT_EQ(out.png_flags, static_cast<unsigned int>(PNG_BTYSSFLAGSABSENT));
  EXPECT_DOUBLE_EQ(out.png_slon, p.png_slon);
  EXPECT_DOUBLE_EQ(out.png_tlon, p.png_tlon);
  EXPECT_EQ(out.png_compass.sns_nsamps, 2);
  EXPECT_EQ(out.png_depth.sns_nsamps, 3);
  EXPECT_EQ(out.png_pitch.sns_nsamps, 4);
  EXPECT_EQ(out.png_roll.sns_nsamps, 5);
  EXPECT_EQ(out.png_snspad, 0);
  EXPECT_EQ(out.png_ssyoffsetmode, PNG_SSYOM_UNKNOWN);
  EXPECT_FLOAT_EQ(out.png_sndvel, p.png_sndvel);
  EXPECT_NE(mbbs_isnanf(out.png_cond), 0);
  EXPECT_NE(mbbs_isnanf(out.png_magx), 0);
  EXPECT_NE(mbbs_isnanf(out.png_magy), 0);
  EXPECT_NE(mbbs_isnanf(out.png_magz), 0);
  EXPECT_FLOAT_EQ(out.png_sides[ACP_PORT].ps_ssndrmask, 0.0f);
  EXPECT_NE(mbbs_isnanf(out.png_sides[ACP_PORT].ps_ssyoffset), 0);
  EXPECT_FLOAT_EQ(out.png_sides[ACP_STBD].ps_ssndrmask, 0.0f);
  EXPECT_NE(mbbs_isnanf(out.png_sides[ACP_STBD].ps_ssyoffset), 0);

  for (unsigned int trunc = 0; trunc < full_len; trunc += 4) {
    Ping tmp{};
    xg.CreateMem(encoded.data(), trunc, XDR_DECODE);
    EXPECT_EQ(mbbs_mr1_xdrpnghdrv2(&tmp, &xg.xdr), 0) << "trunc=" << trunc;
  }

  // BUG(BUGS.md): MR1 v2 decode accepts negative sensor/sample counts without validating.
  Ping neg = p;
  neg.png_compass.sns_nsamps = -3;
  std::vector<char> neg_enc = mbbs_test::EncodePingHeaderForVersion(MR1_VERSION_2_0, neg);
  xg.CreateMem(neg_enc.data(), static_cast<unsigned int>(neg_enc.size()), XDR_DECODE);
  EXPECT_EQ(mbbs_mr1_xdrpnghdrv2(&out, &xg.xdr), 1);
  EXPECT_EQ(out.png_compass.sns_nsamps, -3);
}

}  // namespace
