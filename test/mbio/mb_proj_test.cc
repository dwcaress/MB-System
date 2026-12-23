/*--------------------------------------------------------------------
 *    The MB-system:  mb_proj_test.cc  11/29/2026
 *
 *    Copyright (c) 2026 by
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/

// mb_proj_init() with known and unknown coordinate reference systems, a
// projection there and back, and copies of a projection for several threads.

#include <cmath>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mbio/mb_define.h"
#include "mbio/mb_status.h"

namespace {

int Init(const std::string &name, void **projection, int *error) {
  std::vector<char> crs(name.begin(), name.end());
  crs.push_back('\0');
  *projection = nullptr;
  *error = MB_ERROR_NO_ERROR;
  return mb_proj_init(0, crs.data(), projection, error);
}

TEST(MbProjTest, UtmAndEpsgNames) {
  for (const std::string name : {"UTM31N", "EPSG:32631", "epsg:32631"}) {
    void *projection;
    int error;
    ASSERT_EQ(Init(name, &projection, &error), MB_SUCCESS) << name;
    ASSERT_NE(projection, nullptr) << name;
    double easting, northing, lon, lat;
    EXPECT_EQ(mb_proj_forward(0, projection, 0.901526, 38.655686, &easting, &northing, &error), MB_SUCCESS);
    EXPECT_NEAR(easting, 317403.0, 1.0) << name;
    EXPECT_NEAR(northing, 4280658.0, 1.0) << name;
    EXPECT_EQ(mb_proj_inverse(0, projection, easting, northing, &lon, &lat, &error), MB_SUCCESS);
    EXPECT_NEAR(lon, 0.901526, 1e-9) << name;
    EXPECT_NEAR(lat, 38.655686, 1e-9) << name;
    mb_proj_free(0, &projection, &error);
  }
}

TEST(MbProjTest, UnknownNamesFailWithoutCrashing) {
  // unknown to PROJ, a UTM name without a valid zone, a bad local transverse
  // mercator definition, and an EPSG code that does not exist
  for (const std::string name : {"bogus", "UTM99X", "UTM", "LTMx", "EPSG:999999"}) {
    void *projection;
    int error;
    EXPECT_EQ(Init(name, &projection, &error), MB_FAILURE) << name;
    EXPECT_EQ(projection, nullptr) << name;
    EXPECT_EQ(error, MB_ERROR_BAD_PROJECTION) << name;
  }
}

// Copies of a projection, each used in a thread of its own at the same time,
// give the bits that the projection gives, also between points without a result.
TEST(MbProjTest, CopiesForThreads) {
  constexpr int kCopies = 4;
  constexpr int kPoints = 20000;
  const auto positions = [](void *projection) {
    std::vector<double> values(4 * kPoints, 0.0);
    int error;
    for (int i = 0; i < kPoints; i++) {
      double *v = &values[4 * i];
      // every 50th latitude lies beyond the pole
      const double lat = i % 50 == 49 ? 95.0 : 36.0 + 0.0001 * i;
      mb_proj_forward(0, projection, 2.0 + 0.0001 * i, lat, &v[0], &v[1], &error);
      mb_proj_inverse(0, projection, 400000.0 + 10.0 * i, 4100000.0 + 7.0 * i, &v[2], &v[3], &error);
    }
    return values;
  };
  for (const std::string name : {"UTM31N", "EPSG:32631", "LTM3.00000/37.00000"}) {
    SCOPED_TRACE(name);
    void *projection;
    int error;
    ASSERT_EQ(Init(name, &projection, &error), MB_SUCCESS);
    const std::vector<double> expected = positions(projection);
    EXPECT_FALSE(std::isfinite(expected[4 * 49]));
    EXPECT_TRUE(std::isfinite(expected[4 * 50]));

    void *contexts[kCopies];
    void *copies[kCopies];
    ASSERT_EQ(mb_proj_copy(0, projection, kCopies, contexts, copies, &error), MB_SUCCESS);
    EXPECT_EQ(error, MB_ERROR_NO_ERROR);
    std::vector<double> results[kCopies];
    std::vector<std::thread> threads;
    for (int i = 0; i < kCopies; i++)
      threads.emplace_back([&results, &copies, &positions, i] { results[i] = positions(copies[i]); });
    for (std::thread &thread : threads)
      thread.join();
    for (const std::vector<double> &result : results)
      EXPECT_EQ(std::memcmp(result.data(), expected.data(), sizeof(double) * expected.size()), 0);

    // the copies go without the projection they were made from
    EXPECT_EQ(mb_proj_copy_free(0, kCopies, contexts, copies, &error), MB_SUCCESS);
    for (int i = 0; i < kCopies; i++) {
      EXPECT_EQ(contexts[i], nullptr);
      EXPECT_EQ(copies[i], nullptr);
    }
    const std::vector<double> again = positions(projection);
    EXPECT_EQ(std::memcmp(again.data(), expected.data(), sizeof(double) * expected.size()), 0);
    mb_proj_free(0, &projection, &error);
  }
}

TEST(MbProjTest, NoProjectionHasNoCopies) {
  int something = 0;
  void *contexts[2] = {&something, &something};
  void *copies[2] = {&something, &something};
  int error = MB_ERROR_BAD_PROJECTION;
  EXPECT_EQ(mb_proj_copy(0, nullptr, 2, contexts, copies, &error), MB_SUCCESS);
  EXPECT_EQ(error, MB_ERROR_NO_ERROR);
  for (int i = 0; i < 2; i++) {
    EXPECT_EQ(contexts[i], nullptr);
    EXPECT_EQ(copies[i], nullptr);
  }
  EXPECT_EQ(mb_proj_copy_free(0, 2, contexts, copies, &error), MB_SUCCESS);
}

}  // namespace
