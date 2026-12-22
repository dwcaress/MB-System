// Writes a small synthetic GSF file (format 121, MBF_GSFGENMB) of R2Sonic
// multifrequency survey pings, for the tests of the GSF sonar settings in
// mblist and of the frequency range option of mbcopy (r2sonic_gsf_test.py).
//
// Usage: r2sonic_gsf_synthetic output_file [mixed|snippetrate]
//
// Nine pings cycle through 100, 200 and 400 kHz, as R2Sonic MultiMode logs
// them, each with 11 beams over +/-50 degrees on a flat 20 m seafloor. The
// R2Sonic 2024 subrecord of each ping carries settings that depend on the
// frequency:
//   frequency (kHz)        100     200     400
//   tx_power (dB re 1 uPa) 191     194     197
//   rx_gain                  2       4       6
//   tx_pulse_width (us)     60      45      30
//   rx_absorption (dB/km)   30      50     100
//   rx_spreading            20      25      30
//   rx_sample_rate (Hz)  50000   60000   70000
//   sound_speed (m/s)     1480.5 for all
//   tx_beamwidth_vert (deg) 2.0     1.0     0.5
// Beam 3 of every ping is flagged by hand (MB-System beam flag 0x05, as MBIO
// keeps it in the GSF beam flags) and the amplitude of beam k is 10 * k + f,
// where f is the frequency in units of 100 kHz, stored as a linear magnitude
// (amplitude scale multiplier 1) as in R2Sonic files written by Qimera. Travel
// times and beam angles follow the flat seafloor at a sound speed of 1480.5 m/s.
// Each beam has a snippet of 5 16-bit samples, detection at sample 2, with the
// linear magnitude 100 * (k + 1) + 10 * j + f for sample j of beam k, except
// sample 4 of beam 0, which is 0 (no value).
// With "mixed" the last ping carries no sensor specific subrecord. With
// "snippetrate" the snippets log their own sample rate of 8550 Hz, as in the files
// of the R2Sonic 2026; without it they log none.
//
// See README.md file for copying and redistribution conditions.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "gsf.h"

namespace {

const int kPings = 9;
const int kBeams = 11;
const double kDepth = 20.0;
const double kPi = 3.14159265358979323846;
const int kSamples = 5;

void fail(const char *what) {
  fprintf(stderr, "r2sonic_gsf_synthetic: %s failed: %s\n", what, gsfStringError());
  exit(EXIT_FAILURE);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2 || argc > 3 ||
      (argc == 3 && strcmp(argv[2], "mixed") != 0 && strcmp(argv[2], "snippetrate") != 0)) {
    fprintf(stderr, "usage: r2sonic_gsf_synthetic output_file [mixed|snippetrate]\n");
    return EXIT_FAILURE;
  }
  const bool mixed = argc == 3 && strcmp(argv[2], "mixed") == 0;
  const bool snippetrate = argc == 3 && !mixed;

  remove(argv[1]);
  int handle;
  if (gsfOpen(argv[1], GSF_CREATE, &handle) != 0)
    fail("gsfOpen");

  double depth[kBeams];
  double across[kBeams];
  double along[kBeams];
  double amplitude[kBeams];
  double travel_time[kBeams];
  double beam_angle[kBeams];
  unsigned char flags[kBeams];
  unsigned int samples[kBeams][kSamples];
  gsfTimeSeriesIntensity series[kBeams];
  gsfBRBIntensity brb;
  memset(series, 0, sizeof(series));
  memset(&brb, 0, sizeof(brb));
  brb.bits_per_sample = 16;
  brb.time_series = series;
  if (snippetrate)
    brb.sensor_imagery.gsfR2SonicImagerySpecific.rx_sample_rate = 8550.0;
  for (int k = 0; k < kBeams; k++) {
    series[k].sample_count = kSamples;
    series[k].detect_sample = 2;
    series[k].samples = samples[k];
  }

  gsfRecords record;
  memset(&record, 0, sizeof(record));
  gsfSwathBathyPing *ping = &record.mb_ping;
  ping->number_beams = kBeams;
  ping->center_beam = kBeams / 2;
  ping->depth = depth;
  ping->across_track = across;
  ping->along_track = along;
  ping->mr_amplitude = amplitude;
  ping->travel_time = travel_time;
  ping->beam_angle = beam_angle;
  ping->beam_flags = flags;
  ping->brb_inten = &brb;
  if (gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_DEPTH_ARRAY, GSF_FIELD_SIZE_DEFAULT, 0.01, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ARRAY, GSF_FIELD_SIZE_DEFAULT, 0.01, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ARRAY, GSF_FIELD_SIZE_DEFAULT, 0.01, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY, GSF_FIELD_SIZE_DEFAULT, 1.0, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_TRAVEL_TIME_ARRAY, GSF_FIELD_SIZE_DEFAULT, 1.0e-6, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_ARRAY, GSF_FIELD_SIZE_DEFAULT, 0.01, 0) != 0 ||
      gsfLoadScaleFactor(&ping->scaleFactors, GSF_SWATH_BATHY_SUBRECORD_BEAM_FLAGS_ARRAY, GSF_FIELD_SIZE_DEFAULT, 1.0, 0) != 0)
    fail("gsfLoadScaleFactor");

  for (int p = 0; p < kPings; p++) {
    const int f = (p % 3 == 0) ? 1 : (p % 3 == 1 ? 2 : 4);  // 100, 200, 400 kHz

    ping->ping_time.tv_sec = 1700000000 + p;
    ping->ping_time.tv_nsec = 0;
    ping->latitude = 44.6 + 1.0e-5 * p;
    ping->longitude = -63.6;
    ping->heading = 0.0;
    ping->ping_flags = 0;

    for (int k = 0; k < kBeams; k++) {
      depth[k] = kDepth;
      across[k] = 2.0 * kDepth * (k - kBeams / 2) / (kBeams - 1);
      along[k] = 0.0;
      amplitude[k] = 10.0 * k + f;
      travel_time[k] = 2.0 * sqrt(depth[k] * depth[k] + across[k] * across[k]) / 1480.5;
      beam_angle[k] = atan2(across[k], depth[k]) * 180.0 / kPi;
      flags[k] = (k == 3) ? 0x05 : 0;  // MB-System flag: flagged by hand
      for (int j = 0; j < kSamples; j++)
        samples[k][j] = (k == 0 && j == 4) ? 0 : static_cast<unsigned int>(100 * (k + 1) + 10 * j + f);
    }

    memset(&ping->sensor_data, 0, sizeof(ping->sensor_data));
    if (mixed && p == kPings - 1) {
      ping->sensor_id = 0;
    }
    else {
      ping->sensor_id = GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC;
      t_gsfR2SonicSpecific *r2s = &ping->sensor_data.gsfR2SonicSpecific;
      snprintf(reinterpret_cast<char *>(r2s->model_number), sizeof(r2s->model_number), "2024");
      snprintf(reinterpret_cast<char *>(r2s->serial_number), sizeof(r2s->serial_number), "100000");
      r2s->dg_time = ping->ping_time;
      r2s->ping_number = p + 1;
      r2s->ping_period = 1.0;
      r2s->sound_speed = 1480.5;
      r2s->frequency = 100000.0 * f;
      r2s->tx_power = (f == 1) ? 191.0 : (f == 2 ? 194.0 : 197.0);
      r2s->tx_pulse_width = (f == 1) ? 60.0e-6 : (f == 2 ? 45.0e-6 : 30.0e-6);
      r2s->tx_beamwidth_vert = 2.0 / f;
      r2s->tx_beamwidth_horiz = 1.0 / f;
      r2s->rx_bandwidth = 10000.0;
      r2s->rx_sample_rate = (f == 1) ? 50000.0 : (f == 2 ? 60000.0 : 70000.0);
      r2s->rx_range = 50.0;
      r2s->rx_gain = (f == 1) ? 2.0 : (f == 2 ? 4.0 : 6.0);
      r2s->rx_spreading = (f == 1) ? 20.0 : (f == 2 ? 25.0 : 30.0);
      r2s->rx_absorption = (f == 1) ? 30.0 : (f == 2 ? 50.0 : 100.0);
      r2s->num_beams = kBeams;
    }

    gsfDataID id;
    memset(&id, 0, sizeof(id));
    id.recordID = GSF_RECORD_SWATH_BATHYMETRY_PING;
    if (gsfWrite(handle, &id, &record) < 0)
      fail("gsfWrite");
  }

  if (gsfClose(handle) != 0)
    fail("gsfClose");
  return EXIT_SUCCESS;
}
