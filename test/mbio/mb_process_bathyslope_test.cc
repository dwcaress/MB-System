// See README file for copying and redistribution conditions.

// Tests of the acrosstrack depth and slope profile functions of mb_process.c
// with neighboring beams at the same acrosstrack distance.

#include <cmath>
#include <vector>

#include "mbio/mb_define.h"
#include "mbio/mb_process.h"
#include "mbio/mb_status.h"
#include <gtest/gtest.h>

namespace {

// Depths and slopes along the profile of a ping, without smoothing.
struct Profile {
  int ndepths = 0;
  int nslopes = 0;
  std::vector<double> depths, depthacrosstrack, slopes, slopeacrosstrack, depthsmooth;

  Profile(std::vector<double> acrosstrack, std::vector<double> depth)
      : depths(depth.size() + 1),
        depthacrosstrack(depth.size() + 1),
        slopes(depth.size() + 1),
        slopeacrosstrack(depth.size() + 1),
        depthsmooth(depth.size() + 1) {
    std::vector<char> beamflag(depth.size(), MB_FLAG_NONE);
    int error;
    EXPECT_EQ(MB_SUCCESS, mb_pr_set_bathyslope(0, 0, static_cast<int>(depth.size()), beamflag.data(), depth.data(),
                                               acrosstrack.data(), &ndepths, depths.data(), depthacrosstrack.data(),
                                               &nslopes, slopes.data(), slopeacrosstrack.data(), depthsmooth.data(),
                                               &error));
    EXPECT_EQ(static_cast<int>(depth.size()), ndepths);
  }

  void Expect(double acrosstrack, double expected_depth, double expected_slope) {
    double depth, slope;
    int error;
    EXPECT_EQ(MB_SUCCESS, mb_pr_get_bathyslope(0, ndepths, depths.data(), depthacrosstrack.data(), nslopes,
                                               slopes.data(), slopeacrosstrack.data(), acrosstrack, &depth, &slope,
                                               &error));
    EXPECT_NEAR(expected_depth, depth, 1.0e-9) << "at " << acrosstrack;
    EXPECT_NEAR(expected_slope, slope, 1.0e-9) << "at " << acrosstrack;
  }
};

TEST(MbPrBathyslope, DistinctDistances) {
  Profile profile({-20.0, -10.0, 0.0, 10.0, 20.0}, {98.0, 99.0, 100.0, 103.0, 106.0});
  EXPECT_EQ(6, profile.nslopes);
  profile.Expect(-10.0, 99.0, 0.1);
  profile.Expect(0.0, 100.0, 0.2);  // halfway between the slopes on both sides
  profile.Expect(10.0, 103.0, 0.3);
}

TEST(MbPrBathyslope, SameDistanceDifferentDepths) {
  // the slope between the two beams at 10 m is not defined: it is that of the
  // seafloor on both sides
  Profile profile({-10.0, 0.0, 10.0, 10.0, 20.0, 30.0}, {99.0, 100.0, 101.0, 101.5, 102.0, 103.0});
  EXPECT_EQ(6, profile.nslopes);
  for (const double slope : profile.slopes)
    EXPECT_TRUE(std::isfinite(slope));
  profile.Expect(5.0, 100.5, 0.1);
  profile.Expect(10.0, 101.0, 0.075);  // 0.1 at 5 m and 0.05 at 15 m
  profile.Expect(15.0, 101.75, 0.05);
}

TEST(MbPrBathyslope, SameDistanceSameDepth) {
  Profile profile({-10.0, 0.0, 10.0, 10.0, 20.0, 30.0}, {99.0, 100.0, 101.0, 101.0, 102.0, 103.0});
  for (const double acrosstrack : {0.0, 5.0, 8.0, 10.0, 12.0, 15.0, 20.0})
    profile.Expect(acrosstrack, 100.0 + 0.1 * acrosstrack, 0.1);
}

TEST(MbPrBathyslope, SameDistanceAtTheEdges) {
  // at the outermost beams the slope goes to zero, as with distinct distances
  Profile profile({-20.0, -20.0, -10.0, 0.0, 10.0, 10.0}, {98.0, 98.0, 99.0, 100.0, 101.0, 101.0});
  EXPECT_EQ(5, profile.nslopes);
  profile.Expect(-20.0, 98.0, 0.0);
  profile.Expect(-15.0, 98.5, 0.1);
  profile.Expect(0.0, 100.0, 0.1);
  profile.Expect(5.0, 100.5, 0.1);
  profile.Expect(10.0, 101.0, 0.0);
}

TEST(MbPrBathyslope, AllAtTheSameDistance) {
  Profile profile({10.0, 10.0, 10.0}, {100.0, 101.0, 102.0});
  for (int i = 0; i < profile.nslopes; i++)
    EXPECT_EQ(0.0, profile.slopes[i]);
}

}  // namespace
