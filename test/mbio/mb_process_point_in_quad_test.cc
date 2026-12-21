// See README file for copying and redistribution conditions.

// Tests of mb_pr_point_in_quad(): a point is inside a quadrilateral only if it
// lies on the inner side of all four edges, for counterclockwise and clockwise
// corner order alike. A point beyond a corner lies outside two edges and is
// outside the quadrilateral.

#include <cmath>
#include <cstdio>

#include "mbio/mb_define.h"
#include "mbio/mb_process.h"
#include "mbio/mb_status.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace {

constexpr double kDegToRad = M_PI / 180.0;

struct Quad {
  double x[4];
  double y[4];

  bool Inside(double px, double py) {
    int error = MB_ERROR_NO_ERROR;
    return mb_pr_point_in_quad(0, px, py, x, y, &error) != 0;
  }
};

// the unit square, corners in counterclockwise order
Quad Square() { return Quad{{0.0, 1.0, 1.0, 0.0}, {0.0, 0.0, 1.0, 1.0}}; }

TEST(MbPrPointInQuad, Inside) {
  Quad quad = Square();
  EXPECT_TRUE(quad.Inside(0.5, 0.5));
  EXPECT_TRUE(quad.Inside(0.1, 0.9));
  EXPECT_TRUE(quad.Inside(0.99, 0.01));
}

TEST(MbPrPointInQuad, BesideAnEdge) {
  Quad quad = Square();
  EXPECT_FALSE(quad.Inside(0.5, -0.5));
  EXPECT_FALSE(quad.Inside(1.5, 0.5));
  EXPECT_FALSE(quad.Inside(0.5, 1.5));
  EXPECT_FALSE(quad.Inside(-0.5, 0.5));
}

TEST(MbPrPointInQuad, BeyondACorner) {
  // outside two edges: the product of the four cross products is positive here
  Quad quad = Square();
  EXPECT_FALSE(quad.Inside(-0.5, -0.5));
  EXPECT_FALSE(quad.Inside(1.5, -0.5));
  EXPECT_FALSE(quad.Inside(1.5, 1.5));
  EXPECT_FALSE(quad.Inside(-0.5, 1.5));
  EXPECT_FALSE(quad.Inside(1.2, 1.1));
}

TEST(MbPrPointInQuad, OnAnEdgeOrCorner) {
  Quad quad = Square();
  EXPECT_FALSE(quad.Inside(0.5, 0.0));
  EXPECT_FALSE(quad.Inside(1.0, 0.5));
  EXPECT_FALSE(quad.Inside(0.0, 0.0));
}

TEST(MbPrPointInQuad, Clockwise) {
  Quad quad{{0.0, 0.0, 1.0, 1.0}, {0.0, 1.0, 1.0, 0.0}};
  EXPECT_TRUE(quad.Inside(0.5, 0.5));
  EXPECT_FALSE(quad.Inside(1.5, 0.5));
  EXPECT_FALSE(quad.Inside(1.5, 1.5));
  EXPECT_FALSE(quad.Inside(-0.5, -0.5));
}

TEST(MbPrPointInQuad, RotatedFootprint) {
  // a beam footprint: a trapezoid wider at its outer edge, rotated by 30 degrees
  const double u[4] = {10.0, 11.0, 11.0, 10.0};
  const double v[4] = {-0.40, -0.44, 0.44, 0.40};
  const double c = cos(30.0 * kDegToRad);
  const double s = sin(30.0 * kDegToRad);
  Quad quad;
  double xc = 0.0;
  double yc = 0.0;
  for (int i = 0; i < 4; i++) {
    quad.x[i] = c * u[i] - s * v[i];
    quad.y[i] = s * u[i] + c * v[i];
    xc += 0.25 * quad.x[i];
    yc += 0.25 * quad.y[i];
  }
  EXPECT_TRUE(quad.Inside(xc, yc));
  for (int i = 0; i < 4; i++) {
    // just inside and just beyond each corner, along the line from the centre
    EXPECT_TRUE(quad.Inside(xc + 0.9 * (quad.x[i] - xc), yc + 0.9 * (quad.y[i] - yc))) << "corner " << i;
    EXPECT_FALSE(quad.Inside(xc + 1.1 * (quad.x[i] - xc), yc + 1.1 * (quad.y[i] - yc))) << "corner " << i;
  }
}

}  // namespace
