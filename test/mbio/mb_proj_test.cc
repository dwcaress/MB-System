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

// mb_proj_init() with known and unknown coordinate reference systems, and a
// projection there and back.

#include <string>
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

}  // namespace
