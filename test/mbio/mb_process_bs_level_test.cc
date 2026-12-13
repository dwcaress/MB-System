// See README file for copying and redistribution conditions.

// Tests of the backscatter level reduction of mb_process.c (mb_pr_get_bs_levels)
// on a synthetic ping over a flat seafloor, against the closed formulas.

#include <algorithm>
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

constexpr double kDegToRad = M_PI / 180.0;
constexpr double kAltitude = 100.0;
constexpr double kAbsorption = 40.0;  // dB/km
constexpr double kPulse = 0.0005;     // s
constexpr double kSoundspeed = 1500.0;
constexpr double kBeamwidth = 1.0;    // degrees, along and across

// expected backscattering strength of a value with the sonar gain tvg at acrosstrack x
// over a flat seafloor kAltitude below the sonar
double Expected(double value, double tvg, double x, bool lambert) {
  const double range = sqrt(x * x + kAltitude * kAltitude);
  const double incidence = atan(x / kAltitude);
  const double area_beam = kDegToRad * kDegToRad * range * range / cos(incidence);
  const double area_pulse = fabs(sin(incidence)) > 0.0
                                ? kSoundspeed * kPulse * kDegToRad * range / (2.0 * fabs(sin(incidence)))
                                : area_beam;
  double level = value - tvg + 40.0 * log10(range) + 2.0 * kAbsorption * range / 1000.0 -
                 10.0 * log10(std::min(area_beam, area_pulse));
  if (lambert)
    level += 20.0 * log10(kAltitude / range);
  return level;
}

// Lambert's law flattening of the sonar at acrosstrack x, 20 log10(R / RI): it raises oblique values
double Flattening(double x) {
  return 20.0 * log10(sqrt(x * x + kAltitude * kAltitude) / kAltitude);
}

struct Ping {
  static constexpr int kBeams = 5;
  char beamflag[kBeams] = {MB_FLAG_NONE, MB_FLAG_NONE, MB_FLAG_NONE, MB_FLAG_NONE, MB_FLAG_NULL};
  double acrosstrack[kBeams] = {-150.0, -50.0, 0.0, 80.0, 120.0};
  double alongtrack[kBeams] = {0.0, 0.0, 0.0, 0.0, 0.0};
  double amp[kBeams] = {-20.0, -18.0, -15.0, -19.0, -20.0};
  double tvg[kBeams] = {60.0, 55.0, 50.0, 57.0, 58.0};
  double absorption[kBeams] = {kAbsorption, kAbsorption, kAbsorption, kAbsorption, kAbsorption};
  double pulse[kBeams] = {kPulse, kPulse, kPulse, kPulse, kPulse};
  double rx_angle[kBeams] = {0.0, 0.0, 0.0, 0.0, 0.0};
  double ss_mean[kBeams] = {-21.0, -19.0, -16.0, -20.0, -21.0};
  const double *absorption_use = nullptr;  // absorption from a CTD cast (BSLEVELABSORPTION 1)
  static constexpr int kPixels = 3;
  double ss[kPixels] = {-22.0, MB_SIDESCAN_NULL, -23.0};
  double ssacrosstrack[kPixels] = {-145.0, 0.0, 78.0};
  double ssalongtrack[kPixels] = {0.0, 0.0, 0.0};
  double bs_normal = NAN;  // Kongsberg normal incidence correction: off unless set
  double bs_oblique = NAN;
  double crossover = NAN;
  double range_normal = NAN;
  struct mb_pr_bs_geometry_struct geometry;

  Ping() {
    memset(&geometry, 0, sizeof(geometry));
    geometry.slope_mode = MBP_AMPCORR_IGNORESLOPE;
    geometry.sensordepth = 0.0;
    geometry.altitude = kAltitude;  // no swath profile: flat seafloor at the altitude
  }

  int Reduce(bool lambert, int amp_state, int ss_state, int *amp_state_new, int *ss_state_new, int *namp,
             int *nss) {
    int error = MB_ERROR_NO_ERROR;
    return mb_pr_get_bs_levels(0, &geometry, kBeamwidth, kBeamwidth, kSoundspeed, lambert, bs_normal, bs_oblique,
                               crossover, range_normal, amp_state, ss_state,
                               kBeams, beamflag, acrosstrack, alongtrack, amp, tvg, absorption, absorption_use, pulse, rx_angle,
                               ss_mean, kPixels, ss, ssacrosstrack, ssalongtrack, amp_state_new, ss_state_new, namp,
                               nss, &error);
  }
};

constexpr int kKongsbergFlattened = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RX_SENSITIVITY | MB_RADIO_RANGE_LOSS |
                                    MB_RADIO_AREA_FLAT | MB_RADIO_ANGLE_MODEL;
constexpr int kKongsbergRangeOnly = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RX_SENSITIVITY | MB_RADIO_RANGE_LOSS;
constexpr int kReduced = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RX_SENSITIVITY | MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_TRUE;

// Kongsberg kmall with lambertsLawApplied 1: the amplitude carries the gain TVG_dB, which
// holds Lambert's law (and the normal incidence correction), so removing the gain removes
// the model and it is not removed again
TEST(MbPrGetBsLevels, GainInAmplitude) {
  Ping ping;
  int amp_state, ss_state, namp, nss;
  EXPECT_EQ(MB_SUCCESS, ping.Reduce(true, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss));
  EXPECT_EQ(4, namp);  // the null beam is left alone
  EXPECT_EQ(2, nss);   // the null pixel is left alone
  EXPECT_EQ(kReduced, amp_state);
  EXPECT_EQ(kReduced, ss_state);
  const Ping original;
  for (int i = 0; i < 4; i++)
    EXPECT_NEAR(Expected(original.amp[i], original.tvg[i], original.acrosstrack[i], false), ping.amp[i], 1e-9) << i;
  EXPECT_DOUBLE_EQ(original.amp[4], ping.amp[4]);
  // pixels take the gain of the beam nearest across track
  EXPECT_NEAR(Expected(original.ss[0], original.tvg[0], original.ssacrosstrack[0], false), ping.ss[0], 1e-9);
  EXPECT_DOUBLE_EQ(MB_SIDESCAN_NULL, ping.ss[1]);
  EXPECT_NEAR(Expected(original.ss[2], original.tvg[3], original.ssacrosstrack[2], false), ping.ss[2], 1e-9);
}

// lambertsLawApplied 1 with Lambert's law kept: the flattening removed with the gain is put
// back, as values without it in the gain (lambertsLawApplied 0) keep theirs
TEST(MbPrGetBsLevels, LambertKept) {
  Ping ping;
  int amp_state, ss_state, namp, nss;
  ping.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
  const Ping original;
  for (int i = 0; i < 4; i++)
    EXPECT_NEAR(Expected(original.amp[i], original.tvg[i], original.acrosstrack[i], false) +
                    Flattening(original.acrosstrack[i]),
                ping.amp[i], 1e-9)
        << i;
  EXPECT_NEAR(Expected(original.ss[0], original.tvg[0], original.ssacrosstrack[0], false) +
                  Flattening(original.ssacrosstrack[0]),
              ping.ss[0], 1e-9);
  // lambertsLawApplied 0 kept: amplitude from the flattened sidescan mean, left flattened
  Ping zero;
  zero.Reduce(false, kKongsbergRangeOnly, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
  for (int i = 0; i < 4; i++)
    EXPECT_NEAR(Expected(original.ss_mean[i], original.tvg[i], original.acrosstrack[i], false), zero.amp[i], 1e-9)
        << i;
}

// Kongsberg's normal incidence correction (BSN to BSO within the crossover angle) is
// added back with Lambert's law: (BSN - BSO) (1 - sqrt((Rf - Rn) / (Rc - Rn))) for Rf < Rc,
// Rf the range over a flat seafloor at Rn. Values whose gain holds the model
// (lambertsLawApplied 1) lose it with the gain; with Lambert's law kept both terms are put back.
TEST(MbPrGetBsLevels, NormalIncidenceRestored) {
  const double bsn = -20.0;
  const double bso = -26.0;
  const double crossover = 10.0;
  for (const double range_normal : {static_cast<double>(NAN), 99.0}) {
    Ping ping;
    ping.acrosstrack[1] = -10.0;  // inside the crossover angle
    ping.bs_normal = bsn;
    ping.bs_oblique = bso;
    ping.crossover = crossover;
    ping.range_normal = range_normal;
    const Ping original = ping;
    int amp_state, ss_state, namp, nss;
    ping.Reduce(true, kKongsbergRangeOnly, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    EXPECT_EQ(4, namp);
    const double rn = std::isfinite(range_normal) ? range_normal : kAltitude;
    const double rc = rn / cos(crossover * kDegToRad);
    for (int i = 0; i < 4; i++) {
      const double x = original.acrosstrack[i];
      const double range_flat = sqrt(x * x + rn * rn);
      const double hump = range_flat < rc ? (bsn - bso) * (1.0 - sqrt((range_flat - rn) / (rc - rn))) : 0.0;
      EXPECT_NEAR(Expected(original.ss_mean[i], original.tvg[i], x, true) + hump, ping.amp[i], 1e-9) << i;
    }
    // nadir gets the full BSN - BSO, beams beyond the crossover angle nothing
    EXPECT_NEAR(Expected(original.ss_mean[2], original.tvg[2], 0.0, true) + (bsn - bso), ping.amp[2], 1e-9);
    EXPECT_NEAR(Expected(original.ss_mean[3], original.tvg[3], 80.0, true), ping.amp[3], 1e-9);

    // not without Lambert's law removal
    Ping kept = original;
    kept.Reduce(false, kKongsbergRangeOnly, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    EXPECT_NEAR(Expected(original.ss_mean[2], original.tvg[2], 0.0, false), kept.amp[2], 1e-9);

    // the model in the gain (lambertsLawApplied 1): nothing added when it is removed,
    // and Lambert's law and the normal incidence correction put back when it is kept
    Ping in_gain = original;
    in_gain.Reduce(true, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    Ping in_gain_kept = original;
    in_gain_kept.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    for (int i = 0; i < 4; i++) {
      const double x = original.acrosstrack[i];
      const double range_flat = sqrt(x * x + rn * rn);
      const double hump = range_flat < rc ? (bsn - bso) * (1.0 - sqrt((range_flat - rn) / (rc - rn))) : 0.0;
      EXPECT_NEAR(Expected(original.amp[i], original.tvg[i], x, false), in_gain.amp[i], 1e-9) << i;
      EXPECT_NEAR(Expected(original.amp[i], original.tvg[i], x, false) + Flattening(x) - hump, in_gain_kept.amp[i],
                  1e-9)
          << i;
    }
  }
}

TEST(MbPrGetBsLevels, AmplitudeFromSidescanMean) {
  // amplitude without the gain (Kongsberg lambertsLawApplied 0): taken from the beam's sidescan mean
  Ping ping;
  int amp_state, ss_state, namp, nss;
  ping.Reduce(true, kKongsbergRangeOnly, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
  EXPECT_EQ(4, namp);
  EXPECT_EQ(kReduced, amp_state);
  const Ping original;
  for (int i = 0; i < 4; i++)
    EXPECT_NEAR(Expected(original.ss_mean[i], original.tvg[i], original.acrosstrack[i], true), ping.amp[i], 1e-9) << i;
  // the flattened sidescan of such pings loses Lambert's law, which their gain does not hold
  EXPECT_NEAR(Expected(original.ss[0], original.tvg[0], original.ssacrosstrack[0], true), ping.ss[0], 1e-9);
}

TEST(MbPrGetBsLevels, NotReducedTwiceOrWithoutGain) {
  Ping ping;
  int amp_state, ss_state, namp, nss;
  ping.Reduce(true, kReduced, kReduced, &amp_state, &ss_state, &namp, &nss);
  EXPECT_EQ(0, namp);
  EXPECT_EQ(0, nss);
  EXPECT_EQ(kReduced, amp_state);
  const Ping original;
  for (int i = 0; i < Ping::kBeams; i++)
    EXPECT_DOUBLE_EQ(original.amp[i], ping.amp[i]);
  // a raw level without a recorded gain cannot be reduced
  ping.Reduce(true, 0, 0, &amp_state, &ss_state, &namp, &nss);
  EXPECT_EQ(0, namp);
  EXPECT_EQ(0, nss);
  EXPECT_EQ(0, amp_state);
}

// Kongsberg .all: no gain recorded, the flat seafloor law at the range to normal
// incidence Rn is used (40 log R + 2 alpha R - 10 log A_flat, A_flat for acos(Rn / R))
TEST(MbPrGetBsLevels, FlatSeafloorGainWithoutRecordedGain) {
  for (const double range_normal : {kAltitude, 90.0}) {
    Ping ping;
    for (int i = 0; i < Ping::kBeams; i++)
      ping.tvg[i] = NAN;
    ping.range_normal = range_normal;
    const Ping original = ping;
    int amp_state, ss_state, namp, nss;
    ping.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    EXPECT_EQ(4, namp);
    EXPECT_EQ(2, nss);
    EXPECT_EQ(kReduced, amp_state);
    for (int i = 0; i < 4; i++) {
      const double x = original.acrosstrack[i];
      const double range = sqrt(x * x + kAltitude * kAltitude);
      const double incidence = acos(std::min(range_normal / range, 1.0));
      const double area_beam = kDegToRad * kDegToRad * range * range / cos(incidence);
      const double area_pulse = fabs(sin(incidence)) > 0.0
                                    ? kSoundspeed * kPulse * kDegToRad * range / (2.0 * fabs(sin(incidence)))
                                    : area_beam;
      const double tvg = 40.0 * log10(range) + 2.0 * kAbsorption * range / 1000.0 -
                         10.0 * log10(std::min(area_beam, area_pulse));
      EXPECT_NEAR(Expected(original.amp[i], tvg, x, false), ping.amp[i], 1e-9) << i;
      // with the flat seafloor at the swath depth only the range terms cancel
      if (range_normal == kAltitude)
        EXPECT_NEAR(original.amp[i], ping.amp[i], 1e-9) << i;
    }
  }
  // without the range to normal incidence nothing is reduced
  Ping ping;
  for (int i = 0; i < Ping::kBeams; i++)
    ping.tvg[i] = NAN;
  int amp_state, ss_state, namp, nss;
  ping.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
  EXPECT_EQ(0, namp);
  EXPECT_EQ(0, nss);
  EXPECT_EQ(kKongsbergFlattened, amp_state);
}

// BSLEVELABSORPTION 1: the range loss takes the absorption of the CTD cast where it is
// finite, so the level changes by 2 (alpha_ctd - alpha_logged) R / 1000; the logged
// absorption still rebuilds the gain of a format that records none
TEST(MbPrGetBsLevels, AbsorptionFromCtd) {
  constexpr double kDelta = 12.0;  // dB/km
  for (const bool recorded_gain : {true, false}) {
    Ping logged;
    if (!recorded_gain) {
      for (int i = 0; i < Ping::kBeams; i++)
        logged.tvg[i] = NAN;
      logged.range_normal = kAltitude;
    }
    Ping ctd = logged;
    const double use[Ping::kBeams] = {kAbsorption + kDelta, kAbsorption + kDelta, NAN, kAbsorption + kDelta,
                                      kAbsorption + kDelta};
    ctd.absorption_use = use;
    int amp_state, ss_state, namp, nss;
    logged.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    ctd.Reduce(false, kKongsbergFlattened, kKongsbergFlattened, &amp_state, &ss_state, &namp, &nss);
    EXPECT_EQ(4, namp);
    for (int i = 0; i < 4; i++) {
      const double x = logged.acrosstrack[i];
      const double range = sqrt(x * x + kAltitude * kAltitude);
      const double change = std::isfinite(use[i]) ? 2.0 * kDelta * range / 1000.0 : 0.0;
      EXPECT_NEAR(logged.amp[i] + change, ctd.amp[i], 1e-9) << i << " recorded gain " << recorded_gain;
    }
    // sidescan pixel 0 takes the absorption of beam 0, the nearest across track
    const double x = logged.ssacrosstrack[0];
    EXPECT_NEAR(logged.ss[0] + 2.0 * kDelta * sqrt(x * x + kAltitude * kAltitude) / 1000.0, ctd.ss[0], 1e-9);
  }
}

// CTD cast: read in any depth order with comments, depth-mean absorption equal to the
// mean of mb_absorption() over the depth interval, deepest sample held below the cast
TEST(MbPrCtd, ReadAndAbsorption) {
  const std::string file = testing::TempDir() + "mb_process_ctd_test.ctd";
  FILE *fp = fopen(file.c_str(), "w");
  ASSERT_NE(nullptr, fp);
  fprintf(fp, "# depth temperature salinity\n500 6.0 34.9\n\n0 20.0 35.5\n  # down to 500 m\n100 12.0 35.2\n");
  fclose(fp);
  int error = MB_ERROR_NO_ERROR;
  struct mb_pr_ctd_struct ctd;
  ASSERT_EQ(MB_SUCCESS, mb_pr_ctd_read(0, file.c_str(), &ctd, &error));
  ASSERT_EQ(3, ctd.nsamples);
  EXPECT_DOUBLE_EQ(0.0, ctd.depth[0]);
  EXPECT_DOUBLE_EQ(100.0, ctd.depth[1]);
  EXPECT_DOUBLE_EQ(500.0, ctd.depth[2]);

  auto alpha = [](double f_hz, double z) {
    // the cast, linear in depth, the deepest sample held below it
    double t, s;
    if (z <= 100.0) {
      t = 20.0 + (12.0 - 20.0) * z / 100.0;
      s = 35.5 + (35.2 - 35.5) * z / 100.0;
    }
    else if (z <= 500.0) {
      t = 12.0 + (6.0 - 12.0) * (z - 100.0) / 400.0;
      s = 35.2 + (34.9 - 35.2) * (z - 100.0) / 400.0;
    }
    else {
      t = 6.0;
      s = 34.9;
    }
    double a;
    int e = MB_ERROR_NO_ERROR;
    mb_absorption(0, 0.001 * f_hz, t, s, z, 8.0, 0.0, &a, &e);
    return a;
  };
  for (const double f : {30000.0, 200000.0}) {
    for (const auto &interval : std::vector<std::pair<double, double>>{{5.0, 300.0}, {50.0, 800.0}, {0.0, 40.0}}) {
      double sum = 0.0;
      const int n = 20000;
      for (int k = 0; k < n; k++)
        sum += alpha(f, interval.first + (k + 0.5) * (interval.second - interval.first) / n);
      double mean;
      ASSERT_EQ(MB_SUCCESS, mb_pr_ctd_absorption(0, &ctd, f, interval.first, interval.second, &mean, &error));
      EXPECT_NEAR(sum / n, mean, 1e-3 * mean) << f << " " << interval.first << "-" << interval.second;
    }
    double at;
    ASSERT_EQ(MB_SUCCESS, mb_pr_ctd_absorption(0, &ctd, f, 250.0, 250.0, &at, &error));
    EXPECT_NEAR(alpha(f, 250.0), at, 1e-9);
  }
  EXPECT_EQ(2, ctd.ntables);

  // beams: only those with a logged absorption, a frequency and a depth below the sonar
  const double bath[4] = {300.0, 300.0, 2.0, 300.0};
  const double frequency[4] = {200000.0, NAN, 200000.0, 200000.0};
  const double logged[4] = {50.0, 50.0, 50.0, NAN};
  double use[4];
  int nreplaced;
  mb_pr_ctd_absorption_beams(0, &ctd, 5.0, 4, bath, frequency, logged, use, &nreplaced, &error);
  EXPECT_EQ(1, nreplaced);
  double expected;
  mb_pr_ctd_absorption(0, &ctd, 200000.0, 5.0, 300.0, &expected, &error);
  EXPECT_DOUBLE_EQ(expected, use[0]);
  EXPECT_TRUE(std::isnan(use[1]));
  EXPECT_TRUE(std::isnan(use[2]));
  EXPECT_TRUE(std::isnan(use[3]));
  mb_pr_ctd_free(0, &ctd, &error);
  EXPECT_EQ(0, ctd.nsamples);

  // a malformed line and a missing file are errors
  fp = fopen(file.c_str(), "w");
  ASSERT_NE(nullptr, fp);
  fprintf(fp, "0 20.0 35.5\n100 twelve 35.2\n");
  fclose(fp);
  EXPECT_EQ(MB_FAILURE, mb_pr_ctd_read(0, file.c_str(), &ctd, &error));
  EXPECT_EQ(MB_ERROR_BAD_FORMAT, error);
  std::remove(file.c_str());
  EXPECT_EQ(MB_FAILURE, mb_pr_ctd_read(0, file.c_str(), &ctd, &error));
  EXPECT_EQ(MB_ERROR_OPEN_FAIL, error);
}

}  // namespace

// Parameter file keywords of the angle-correction reference interval
// (AMPCORRREFERENCE, SSCORRREFERENCE): not written when unset, read back when set,
// and removed again by mb_pr_update_corrreference() with max not above min.
TEST(MbPrParameterFile, CorrReferenceInterval) {
  const std::string swath = testing::TempDir() + "mb_process_reference_test.mb261";
  const std::string par = swath + ".par";
  std::remove(par.c_str());
  std::vector<char> name(swath.begin(), swath.end());
  name.push_back('\0');
  int error = MB_ERROR_NO_ERROR;
  struct mb_process_struct process;
  mb_pr_readpar(0, name.data(), false, &process, &error);
  EXPECT_DOUBLE_EQ(0.0, process.mbp_ampcorr_refmin);
  EXPECT_DOUBLE_EQ(0.0, process.mbp_ampcorr_refmax);
  ASSERT_EQ(MB_SUCCESS, mb_pr_writepar(0, name.data(), &process, &error));
  auto par_has = [&par](const char *keyword) {
    FILE *fp = fopen(par.c_str(), "r");
    if (fp == nullptr)
      return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), fp) != nullptr)
      if (strncmp(line, keyword, strlen(keyword)) == 0)
        found = true;
    fclose(fp);
    return found;
  };
  EXPECT_FALSE(par_has("AMPCORRREFERENCE"));
  EXPECT_FALSE(par_has("SSCORRREFERENCE"));

  ASSERT_EQ(MB_SUCCESS, mb_pr_update_corrreference(0, name.data(), true, false, 30.0, 50.0, &error));
  EXPECT_TRUE(par_has("AMPCORRREFERENCE"));
  EXPECT_FALSE(par_has("SSCORRREFERENCE"));
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, name.data(), false, &process, &error));
  EXPECT_DOUBLE_EQ(30.0, process.mbp_ampcorr_refmin);
  EXPECT_DOUBLE_EQ(50.0, process.mbp_ampcorr_refmax);
  EXPECT_DOUBLE_EQ(0.0, process.mbp_sscorr_refmax);
  EXPECT_DOUBLE_EQ(30.0, process.mbp_ampcorr_angle);

  ASSERT_EQ(MB_SUCCESS, mb_pr_update_corrreference(0, name.data(), true, true, 25.0, 45.0, &error));
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, name.data(), false, &process, &error));
  EXPECT_DOUBLE_EQ(25.0, process.mbp_sscorr_refmin);
  EXPECT_DOUBLE_EQ(45.0, process.mbp_sscorr_refmax);

  ASSERT_EQ(MB_SUCCESS, mb_pr_update_corrreference(0, name.data(), true, true, 0.0, 0.0, &error));
  EXPECT_FALSE(par_has("AMPCORRREFERENCE"));
  EXPECT_FALSE(par_has("SSCORRREFERENCE"));
  std::remove(par.c_str());
}

// Parameter file keywords BSLEVELABSORPTION and BSLEVELABSORPTIONFILE: written with the
// level reduction when set and read back
TEST(MbPrParameterFile, BsLevelAbsorption) {
  const std::string swath = testing::TempDir() + "mb_process_absorption_test.mb261";
  const std::string par = swath + ".par";
  std::remove(par.c_str());
  std::vector<char> name(swath.begin(), swath.end());
  name.push_back('\0');
  int error = MB_ERROR_NO_ERROR;
  struct mb_process_struct process;
  mb_pr_readpar(0, name.data(), false, &process, &error);
  EXPECT_EQ(MBP_BSLEVEL_OFF, process.mbp_bslevel_absorption);
  EXPECT_STREQ("", process.mbp_bslevel_absorptionfile);
  process.mbp_bslevel_mode = MBP_BSLEVEL_ON;
  process.mbp_bslevel_absorption = MBP_BSLEVEL_ON;
  // the struct holds the full path (mb_pr_readpar and mbset make it so); the parameter
  // file holds it relative to the swath file
  const std::string cast = testing::TempDir() + "cast.ctd";
  snprintf(process.mbp_bslevel_absorptionfile, sizeof(process.mbp_bslevel_absorptionfile), "%s", cast.c_str());
  ASSERT_EQ(MB_SUCCESS, mb_pr_writepar(0, name.data(), &process, &error));
  struct mb_process_struct back;
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, name.data(), false, &back, &error));
  EXPECT_EQ(MBP_BSLEVEL_ON, back.mbp_bslevel_absorption);
  char shortest[MB_PATH_MAXLINE];
  snprintf(shortest, sizeof(shortest), "%s", cast.c_str());
  mb_get_shortest_path(0, shortest, &error);
  EXPECT_STREQ(shortest, back.mbp_bslevel_absorptionfile);
  std::remove(par.c_str());
}
