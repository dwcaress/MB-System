// See README file for copying and redistribution conditions.

// Tests of the GSAB fit and the beam pattern tables of mb_process.c
// (mb_pr_gsab, mb_pr_fit_gsab, mb_pr_bspattern_*) on synthetic data.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "mbio/mb_define.h"
#include "mbio/mb_process.h"
#include "mbio/mb_status.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace {

TEST(MbProcessBsPatternTest, GsabValue) {
  // A only: the near-specular Gaussian at its centre and one width out
  const double gsab[MB_PR_GSAB_NPAR] = {0.01, 5.0, 0.0, 2.0, 0.0, 20.0};
  EXPECT_NEAR(-20.0, mb_pr_gsab(gsab, 0.0), 1e-9);
  EXPECT_NEAR(-20.0 + 10.0 * log10(exp(-0.5)), mb_pr_gsab(gsab, 5.0), 1e-9);
  // C cos^D only: Lambert's law
  const double lambert[MB_PR_GSAB_NPAR] = {0.0, 5.0, 0.001, 2.0, 0.0, 20.0};
  EXPECT_NEAR(-30.0 + 20.0 * log10(cos(M_PI / 3.0)), mb_pr_gsab(lambert, 60.0), 1e-9);
}

TEST(MbProcessBsPatternTest, FitRecoversCurve) {
  const double truth[MB_PR_GSAB_NPAR] = {0.02, 4.0, 0.0008, 2.5, 0.002, 18.0};
  std::vector<double> angle, level, weight;
  for (double theta = 0.25; theta < 70.0; theta += 0.5) {
    angle.push_back(theta);
    level.push_back(mb_pr_gsab(truth, theta));
    weight.push_back(100.0);
  }
  double gsab[MB_PR_GSAB_NPAR];
  double rms = -1.0;
  int error = MB_ERROR_NO_ERROR;
  ASSERT_EQ(MB_SUCCESS, mb_pr_fit_gsab(0, static_cast<int>(angle.size()), angle.data(), level.data(), weight.data(),
                                       gsab, &rms, &error));
  EXPECT_EQ(MB_ERROR_NO_ERROR, error);
  EXPECT_LT(rms, 0.05);
  for (size_t i = 0; i < angle.size(); i++)
    EXPECT_NEAR(level[i], mb_pr_gsab(gsab, angle[i]), 0.2) << "angle " << angle[i];
  // the specular Gaussian (A, B) is the narrower one
  EXPECT_LE(gsab[1], gsab[5]);
}

TEST(MbProcessBsPatternTest, FitOrdersGaussians) {
  // Lamarche et al. (2011) Table 5 area 1 style values, A, C, E in dB
  const double truth[MB_PR_GSAB_NPAR] = {pow(10.0, -12.9 / 10.0), 4.8, pow(10.0, -17.4 / 10.0), 2.5,
                                         pow(10.0, -16.6 / 10.0), 16.6};
  std::vector<double> angle, level, weight;
  for (double theta = 0.25; theta < 70.0; theta += 0.5) {
    angle.push_back(theta);
    level.push_back(mb_pr_gsab(truth, theta));
    weight.push_back(100.0);
  }
  double gsab[MB_PR_GSAB_NPAR];
  double rms;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_fit_gsab(0, static_cast<int>(angle.size()), angle.data(), level.data(), weight.data(),
                                       gsab, &rms, &error));
  EXPECT_LT(rms, 0.05);
  EXPECT_LE(gsab[1], gsab[5]);
  EXPECT_GT(10.0 * log10(gsab[0]), 10.0 * log10(gsab[4]) - 10.0);  // the specular term stays the peak
}

TEST(MbProcessBsPatternTest, FitFourParameterForm) {
  // a curve of the four-parameter form (no transitory term) fits within 0.2 dB
  // and keeps the specular term the narrower or only Gaussian
  const double truth[MB_PR_GSAB_NPAR] = {pow(10.0, -15.0 / 10.0), 6.0, pow(10.0, -30.0 / 10.0), 2.0,
                                         MB_PR_GSAB_LEVEL_MIN, 20.0};
  std::vector<double> angle, level, weight;
  for (double theta = 0.25; theta < 70.0; theta += 0.5) {
    angle.push_back(theta);
    level.push_back(mb_pr_gsab(truth, theta));
    weight.push_back(100.0);
  }
  double gsab[MB_PR_GSAB_NPAR];
  double rms;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_fit_gsab(0, static_cast<int>(angle.size()), angle.data(), level.data(), weight.data(),
                                       gsab, &rms, &error));
  EXPECT_LT(rms, 0.05);
  EXPECT_LE(gsab[1], gsab[5]);
  for (int i = 0; i < MB_PR_GSAB_NPAR; i++)
    EXPECT_TRUE(std::isfinite(gsab[i]) && (i == 3 || gsab[i] > 0.0)) << "parameter " << i;
  for (size_t i = 0; i < angle.size(); i++)
    EXPECT_NEAR(level[i], mb_pr_gsab(gsab, angle[i]), 0.2) << "angle " << angle[i];
}

TEST(MbProcessBsPatternTest, FitNeedsData) {
  const double angle[3] = {1.0, 20.0, 40.0};
  const double level[3] = {-20.0, -25.0, -30.0};
  const double weight[3] = {1.0, 1.0, 1.0};
  double gsab[MB_PR_GSAB_NPAR];
  double rms;
  int error = MB_ERROR_NO_ERROR;
  EXPECT_EQ(MB_FAILURE, mb_pr_fit_gsab(0, 3, angle, level, weight, gsab, &rms, &error));
  EXPECT_EQ(MB_ERROR_NOT_ENOUGH_DATA, error);
}

// a table with two transmit sectors: sector 0 (port, beam angles -60..-1)
// with residual +1 dB, sector 1 (starboard, 0..60) with a ramp of 0.05 dB/degree
struct Pattern {
  mb_pr_bspattern_struct table;
  Pattern(int key_mode, double dangle, int min_count) {
    int error;
    mb_pr_bspattern_init(0, &table, key_mode, dangle, min_count, &error);
    for (int repeat = 0; repeat < 10; repeat++)
      for (int a = -60; a <= 60; a++) {
        const int sector = a < 0 ? 0 : 1;
        const double residual = sector == 0 ? 1.0 : 0.05 * a;
        mb_pr_bspattern_add(0, &table, sector, sector == 0 ? 12034.0 : 12960.0, 0.00251, a, residual, &error);
      }
    mb_pr_bspattern_finish(0, &table, &error);
  }
  ~Pattern() {
    int error;
    mb_pr_bspattern_free(0, &table, &error);
  }
};

TEST(MbProcessBsPatternTest, TableKeysAndOffset) {
  Pattern p(MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 5);
  ASSERT_EQ(2, p.table.nkeys);
  EXPECT_EQ(0, p.table.key[0].sector);
  EXPECT_DOUBLE_EQ(12000.0, p.table.key[0].frequency);  // rounded to 100 Hz
  EXPECT_NEAR(0.0025, p.table.key[0].pulse_length, 1e-12);  // rounded to 0.1 ms
  EXPECT_DOUBLE_EQ(13000.0, p.table.key[1].frequency);
  // the mean residual over all beams is removed
  const double mean = (60 * 1.0 + 0.05 * (60 * 61 / 2)) / 121.0;
  EXPECT_NEAR(mean, p.table.offset, 1e-9);
  double residual;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &p.table, 0, 12010.0, 0.0025, -30.0, &residual, &error));
  EXPECT_NEAR(1.0 - mean, residual, 1e-9);
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &p.table, 1, 12990.0, 0.0025, 20.5, &residual, &error));
  EXPECT_NEAR(0.05 * 20.5 - mean, residual, 1e-9);  // interpolated between bins
  // unknown key, angle outside the table
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_get(0, &p.table, 2, 12000.0, 0.0025, 10.0, &residual, &error));
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_get(0, &p.table, 1, 13000.0, 0.0025, 75.0, &residual, &error));
  // too few beams per bin: nothing usable
  Pattern sparse(MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 11);
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_get(0, &sparse.table, 1, 13000.0, 0.0025, 10.0, &residual, &error));
}

TEST(MbProcessBsPatternTest, AngleKeyAndRoundTrip) {
  Pattern p(MB_PR_BSPATTERN_KEY_ANGLE, 2.0, 5);
  ASSERT_EQ(1, p.table.nkeys);
  EXPECT_EQ(-1, p.table.key[0].sector);
  const std::string file = testing::TempDir() + "mb_process_bs_pattern_test.bsp";
  const double gsab[MB_PR_GSAB_NPAR] = {pow(10.0, -12.9 / 10.0), 4.8, pow(10.0, -17.4 / 10.0), 2.5,
                                        pow(10.0, -16.6 / 10.0), 16.6};
  for (int i = 0; i < MB_PR_GSAB_NPAR; i++)
    p.table.gsab[i] = gsab[i];
  EXPECT_EQ(MB_PR_BSPATTERN_SONARCAL_UNKNOWN, p.table.sonar_calibration);
  p.table.sonar_calibration = MB_PR_BSPATTERN_SONARCAL_APPLIED;
  EXPECT_DOUBLE_EQ(0.0, p.table.incidence_min);
  EXPECT_DOUBLE_EQ(90.0, p.table.incidence_max);
  p.table.incidence_min = 3.5;
  p.table.incidence_max = 53.5;
  EXPECT_DOUBLE_EQ(-1.0, p.table.half_rms);
  EXPECT_DOUBLE_EQ(-1.0, mb_pr_bspattern_change(&p.table));
  p.table.half_rms = 1.25;
  p.table.parity_rms = 0.75;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_write(0, file.c_str(), "test", &p.table, &error));
  {
    // A, C and E are written in dB, as Lamarche et al. (2011) give them
    FILE *fp = fopen(file.c_str(), "r");
    ASSERT_NE(nullptr, fp);
    char line[256];
    std::string gsab_line;
    while (fgets(line, sizeof(line), fp) != nullptr)
      if (strncmp(line, "# gsab:", 7) == 0)
        gsab_line = line;
    fclose(fp);
    EXPECT_EQ("# gsab: -12.9000 4.8000 -17.4000 2.5000 -16.6000 16.6000\n", gsab_line);
  }
  mb_pr_bspattern_struct read;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_read(0, file.c_str(), &read, &error));
  remove(file.c_str());
  EXPECT_EQ(MB_PR_BSPATTERN_KEY_ANGLE, read.key_mode);
  EXPECT_EQ(MB_PR_BSPATTERN_SONARCAL_APPLIED, read.sonar_calibration);
  EXPECT_DOUBLE_EQ(3.5, read.incidence_min);
  EXPECT_DOUBLE_EQ(53.5, read.incidence_max);
  EXPECT_DOUBLE_EQ(MB_PR_BSPATTERN_OUTLIER_LIMIT, read.outlier_limit);
  EXPECT_DOUBLE_EQ(1.25, read.half_rms);
  EXPECT_DOUBLE_EQ(0.75, read.parity_rms);
  EXPECT_DOUBLE_EQ(1.0, mb_pr_bspattern_change(&read));
  for (int i = 0; i < MB_PR_GSAB_NPAR; i++)
    EXPECT_NEAR(gsab[i], read.gsab[i], 1e-6 * gsab[i]) << "parameter " << i;
  EXPECT_DOUBLE_EQ(2.0, read.dangle);
  ASSERT_EQ(1, read.nkeys);
  for (double a = -59.0; a <= 59.0; a += 0.7) {
    double expected, got;
    ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &p.table, 5, 1.0, 1.0, a, &expected, &error));
    ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &read, 0, 2.0, 2.0, a, &got, &error));
    EXPECT_NEAR(expected, got, 1e-3) << "angle " << a;
  }
  mb_pr_bspattern_free(0, &read, &error);
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_read(0, file.c_str(), &read, &error));
  EXPECT_EQ(MB_ERROR_OPEN_FAIL, error);
}

TEST(MbProcessBsPatternTest, ApplyBeamsAndPixels) {
  Pattern p(MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 5);
  const int nbeams = 3;
  const char beamflag[nbeams] = {MB_FLAG_NONE, MB_FLAG_NULL, MB_FLAG_NONE};
  const double acrosstrack[nbeams] = {-100.0, 0.0, 100.0};
  double amp[nbeams] = {-30.0, -30.0, -30.0};
  const int sector[nbeams] = {0, 1, 1};
  const double frequency[nbeams] = {12000.0, 13000.0, 13000.0};
  const double pulse[nbeams] = {0.0025, 0.0025, 0.0025};
  const double rx_angle[nbeams] = {-40.0, 0.0, 40.0};
  const int npixels = 3;
  double ss[npixels] = {-25.0, MB_SIDESCAN_NULL, -25.0};
  const double ssacrosstrack[npixels] = {-90.0, 0.0, 95.0};
  int namp, nss, nfallback, error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_apply(0, &p.table, nbeams, beamflag, acrosstrack, amp, sector, frequency, pulse,
                                              rx_angle, npixels, ss, ssacrosstrack, &namp, &nss, &nfallback, &error));
  const double mean = p.table.offset;
  EXPECT_EQ(2, namp);
  EXPECT_EQ(2, nss);
  EXPECT_EQ(0, nfallback);
  EXPECT_NEAR(-30.0 - (1.0 - mean), amp[0], 1e-9);
  EXPECT_DOUBLE_EQ(-30.0, amp[1]);  // null beam unchanged
  EXPECT_NEAR(-30.0 - (2.0 - mean), amp[2], 1e-9);
  EXPECT_NEAR(-25.0 - (1.0 - mean), ss[0], 1e-9);
  EXPECT_DOUBLE_EQ(MB_SIDESCAN_NULL, ss[1]);
  EXPECT_NEAR(-25.0 - (2.0 - mean), ss[2], 1e-9);
}

// a beam whose key is not in the table uses the key of its transmit sector with the
// nearest pulse length, then the nearest frequency; a sector without keys gets none
TEST(MbProcessBsPatternTest, FallbackKey) {
  int error;
  mb_pr_bspattern_struct table;
  mb_pr_bspattern_init(0, &table, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 5, &error);
  for (int repeat = 0; repeat < 10; repeat++)
    for (int a = -30; a <= 30; a++) {
      mb_pr_bspattern_add(0, &table, 0, 270000.0, 0.0003, a, 1.0, &error);
      mb_pr_bspattern_add(0, &table, 0, 300000.0, 0.0006, a, 3.0, &error);
      mb_pr_bspattern_add(0, &table, 0, 400000.0, 0.0003, a, 5.0, &error);
    }
  mb_pr_bspattern_finish(0, &table, &error);
  ASSERT_EQ(3, table.nkeys);
  const double offset = table.offset;
  double residual;
  // 0.1 ms: nearest pulse 0.3 ms (two keys), of these the nearest frequency 270 kHz
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &table, 0, 260000.0, 0.0001, 10.0, &residual, &error));
  EXPECT_NEAR(1.0 - offset, residual, 1e-9);
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &table, 0, 390000.0, 0.0001, 10.0, &residual, &error));
  EXPECT_NEAR(5.0 - offset, residual, 1e-9);
  // 0.7 ms: nearest pulse 0.6 ms
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_get(0, &table, 0, 270000.0, 0.0007, 10.0, &residual, &error));
  EXPECT_NEAR(3.0 - offset, residual, 1e-9);
  // no key for sector 1
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_get(0, &table, 1, 270000.0, 0.0003, 10.0, &residual, &error));
  // counted by mb_pr_bspattern_apply
  const char beamflag[2] = {MB_FLAG_NONE, MB_FLAG_NONE};
  const double acrosstrack[2] = {-10.0, 10.0};
  double amp[2] = {-30.0, -30.0};
  const int sector[2] = {0, 0};
  const double frequency[2] = {270000.0, 260000.0};
  const double pulse[2] = {0.0003, 0.0001};
  const double rx_angle[2] = {-10.0, 10.0};
  int namp, nss, nfallback;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_apply(0, &table, 2, beamflag, acrosstrack, amp, sector, frequency, pulse,
                                              rx_angle, 0, nullptr, nullptr, &namp, &nss, &nfallback, &error));
  EXPECT_EQ(2, namp);
  EXPECT_EQ(1, nfallback);
  mb_pr_bspattern_free(0, &table, &error);
}

TEST(MbProcessBsPatternTest, IncidenceRange) {
  // 0.5-degree bins as on the EM124 test lines: well sampled up to 53.5 degrees,
  // then the sparse swath edge
  int count[120] = {0};
  for (int i = 0; i < 107; i++)
    count[i] = 5000 + 20 * i;
  const int edge[6] = {500, 115, 97, 83, 85, 72};
  for (int i = 0; i < 6; i++)
    count[107 + i] = edge[i];
  double amin, amax;
  int error;
  // the median of the 113 bins with at least 50 beams is 5000 + 20 * 50 = 6000,
  // so bins need 600 beams: the 500-beam bin (53.5 to 54 degrees) ends the range
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_incidence_range(0, 120, 0.5, count, 50, 0.1, &amin, &amax, &error));
  EXPECT_DOUBLE_EQ(0.0, amin);
  EXPECT_DOUBLE_EQ(53.5, amax);
  // with a lower fraction it is kept
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_incidence_range(0, 120, 0.5, count, 50, 0.05, &amin, &amax, &error));
  EXPECT_DOUBLE_EQ(54.0, amax);
  // sparse bins near nadir (no beams in the first two) start the range later
  count[0] = 0;
  count[1] = 0;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_incidence_range(0, 120, 0.5, count, 50, 0.1, &amin, &amax, &error));
  EXPECT_DOUBLE_EQ(1.0, amin);
  // no data
  int none[10] = {0};
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_incidence_range(0, 10, 0.5, none, 50, 0.1, &amin, &amax, &error));
  EXPECT_EQ(MB_ERROR_NOT_ENOUGH_DATA, error);
}

TEST(MbProcessBsPatternTest, OutlierLimit) {
  // one bin as at the EM124 swath edge: normal beams 2 dB below the curve, mixed
  // with weak edge soundings 25 dB below it
  mb_pr_bspattern_struct table;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_init(0, &table, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 50, &error));
  EXPECT_DOUBLE_EQ(MB_PR_BSPATTERN_OUTLIER_LIMIT, table.outlier_limit);
  for (int j = 0; j < 100; j++)
    ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_add(0, &table, 2, 12000.0, 0.01, 54.0, -2.0, &error));
  for (int j = 0; j < 80; j++)
    ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_add(0, &table, 2, 12000.0, 0.01, 54.0, -25.0, &error));
  // a key made only of outliers is not created
  for (int j = 0; j < 80; j++)
    ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_add(0, &table, 3, 12000.0, 0.01, 54.0, 30.0, &error));
  EXPECT_EQ(160, table.noutliers);
  ASSERT_EQ(1, table.nkeys);
  EXPECT_EQ(100, table.key[0].count[144]);
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_finish(0, &table, &error));
  EXPECT_NEAR(-2.0, table.offset, 1e-12);
  // without a limit the edge soundings pull the bin down
  mb_pr_bspattern_struct all;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_init(0, &all, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 50, &error));
  all.outlier_limit = 0.0;
  for (int j = 0; j < 100; j++)
    mb_pr_bspattern_add(0, &all, 2, 12000.0, 0.01, 54.0, -2.0, &error);
  for (int j = 0; j < 80; j++)
    mb_pr_bspattern_add(0, &all, 2, 12000.0, 0.01, 54.0, -25.0, &error);
  EXPECT_EQ(0, all.noutliers);
  EXPECT_EQ(180, all.key[0].count[144]);
  mb_pr_bspattern_free(0, &table, &error);
  mb_pr_bspattern_free(0, &all, &error);
}

TEST(MbProcessBsPatternTest, CompareTables) {
  // two tables over the same keys: b is a shifted by 3 dB, plus +-1 dB alternating
  // in one key; a third key exists only in b
  mb_pr_bspattern_struct a, b;
  int error;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_init(0, &a, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 1, &error));
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_init(0, &b, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 1, &error));
  for (int sector = 1; sector <= 2; sector++)
    for (int j = 0; j < 10; j++) {
      const double angle = -20.0 + 4.0 * j + sector;
      const double residual = 0.3 * j - sector;
      mb_pr_bspattern_add(0, &a, sector, 12000.0, 0.01, angle, residual, &error);
      const double extra = sector == 2 ? (j % 2 == 0 ? 1.0 : -1.0) : 0.0;
      mb_pr_bspattern_add(0, &b, sector, 12000.0, 0.01, angle, residual + 3.0 + extra, &error);
    }
  mb_pr_bspattern_add(0, &b, 3, 12000.0, 0.01, 10.0, 5.0, &error);
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_finish(0, &a, &error));
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_finish(0, &b, &error));
  int nbins;
  double rms;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_compare(0, &a, &a, &nbins, &rms, &error));
  EXPECT_EQ(20, nbins);
  EXPECT_NEAR(0.0, rms, 1e-12);
  // the constant shift is removed; the alternating part of 10 of 20 bins remains
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_compare(0, &a, &b, &nbins, &rms, &error));
  EXPECT_EQ(20, nbins);
  EXPECT_NEAR(sqrt(0.5), rms, 1e-9);
  // no common bins
  mb_pr_bspattern_struct c;
  ASSERT_EQ(MB_SUCCESS, mb_pr_bspattern_init(0, &c, MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 1, &error));
  mb_pr_bspattern_add(0, &c, 7, 12000.0, 0.01, 10.0, 1.0, &error);
  mb_pr_bspattern_finish(0, &c, &error);
  EXPECT_EQ(MB_FAILURE, mb_pr_bspattern_compare(0, &a, &c, &nbins, &rms, &error));
  EXPECT_EQ(MB_ERROR_NOT_ENOUGH_DATA, error);
  EXPECT_EQ(0, nbins);
  // the change beyond the noise
  a.half_rms = 1.3;
  a.parity_rms = 0.5;
  EXPECT_NEAR(1.2, mb_pr_bspattern_change(&a), 1e-12);
  a.half_rms = 0.4;
  EXPECT_DOUBLE_EQ(0.0, mb_pr_bspattern_change(&a));
  mb_pr_bspattern_free(0, &a, &error);
  mb_pr_bspattern_free(0, &b, &error);
  mb_pr_bspattern_free(0, &c, &error);
}

TEST(MbProcessBsPatternTest, StateCheck) {
  Pattern p(MB_PR_BSPATTERN_KEY_SECTOR, 1.0, 5);
  const int sonar = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RX_SENSITIVITY | MB_RADIO_RANGE_LOSS;

  // a table that does not record the reference data's calibration (made
  // before it was recorded) is applied to any ping not yet corrected
  p.table.sonar_calibration = MB_PR_BSPATTERN_SONARCAL_UNKNOWN;
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar));
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_CALIBRATION));
  EXPECT_EQ(0, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_BEAM_PATTERN));

  // reference data without the sonar's calibration
  p.table.sonar_calibration = MB_PR_BSPATTERN_SONARCAL_NONE;
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar));
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_AREA_TRUE));
  EXPECT_EQ(0, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_CALIBRATION));
  EXPECT_EQ(0, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_BEAM_PATTERN));

  // reference data with it
  p.table.sonar_calibration = MB_PR_BSPATTERN_SONARCAL_APPLIED;
  EXPECT_EQ(0, mb_pr_bspattern_state_ok(&p.table, sonar));
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_CALIBRATION));
  EXPECT_EQ(0, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_CALIBRATION | MB_RADIO_BEAM_PATTERN));

  // a level state the format does not record cannot be checked
  EXPECT_EQ(1, mb_pr_bspattern_state_ok(&p.table, sonar | MB_RADIO_UNKNOWN));

  // the new bit lies above the 8 bits of the older states
  EXPECT_EQ(0, MB_RADIO_BEAM_PATTERN & 0xff);
}

}  // namespace
