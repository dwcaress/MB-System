// Writes a small synthetic GSF file (format 121, MBF_GSFGENMB) for the test of
// the beam angles that MBIO reads from GSF files (gsf_beam_angles_test.py).
//
// Usage: gsf_beam_angles_synthetic output_file standard|negativeport|positiveport [shallow]
//
// Four pings with 11 beams over +/-50 degrees on a flat 20 m seafloor, at a sound
// speed of 1500 m/s. The travel times and soundings are the same in all files, the
// angles follow one of three conventions:
//   standard      GSF specification: angle from the vertical, never negative, and
//                 azimuth counterclockwise from starboard (0 starboard, 180 port)
//   negativeport  all azimuths 0, angle negative to port
//   positiveport  all azimuths 0, angle positive to port and relative to the sonar:
//                 the angle to port from the vertical is the logged angle plus the
//                 roll of the ping, as in R2Sonic files written by Qimera
// The sonar is an R2Sonic 2024, with a roll of 0, 3, -3 and 6 degrees. It used a sound
// speed of 1480 m/s for its beams, which the pings log and all angles refer to.
// With "shallow" the seafloor is at 2 m and the acrosstrack distances are measured
// from a point 2 m to starboard of the sonar, so that the inner starboard beams have
// negative distances.
//
// See README.md file for copying and redistribution conditions.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsf.h"

namespace {

const int kPings = 4;
const int kBeams = 11;
const double kSoundSpeed = 1500.0;
const double kSonarSoundSpeed = 1480.0;
const double kRoll[kPings] = {0.0, 3.0, -3.0, 6.0};
const double kPi = 3.14159265358979323846;

void fail(const char *what) {
  fprintf(stderr, "gsf_beam_angles_synthetic: %s failed: %s\n", what, gsfStringError());
  exit(EXIT_FAILURE);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 3 || argc > 4 || (argc == 4 && strcmp(argv[3], "shallow") != 0) || (strcmp(argv[2], "standard") != 0 && strcmp(argv[2], "negativeport") != 0 &&
                    strcmp(argv[2], "positiveport") != 0)) {
    fprintf(stderr, "usage: gsf_beam_angles_synthetic output_file standard|negativeport|positiveport [shallow]\n");
    return EXIT_FAILURE;
  }
  const bool standard = strcmp(argv[2], "standard") == 0;
  const bool positiveport = strcmp(argv[2], "positiveport") == 0;
  const double bottom = argc == 4 ? 2.0 : 20.0;
  const double offset = argc == 4 ? -2.0 : 0.0;

  remove(argv[1]);
  int handle;
  if (gsfOpen(argv[1], GSF_CREATE, &handle) != 0)
    fail("gsfOpen");

  double depth[kBeams];
  double across[kBeams];
  double along[kBeams];
  double travel_time[kBeams];
  double beam_angle[kBeams];
  double beam_angle_forward[kBeams];
  unsigned char flags[kBeams];

  gsfRecords record;
  memset(&record, 0, sizeof(record));
  gsfSwathBathyPing *ping = &record.mb_ping;
  ping->number_beams = kBeams;
  ping->center_beam = kBeams / 2;
  ping->depth = depth;
  ping->across_track = across;
  ping->along_track = along;
  ping->travel_time = travel_time;
  ping->beam_angle = beam_angle;
  ping->beam_angle_forward = beam_angle_forward;
  ping->beam_flags = flags;
  const struct {
    int id;
    double precision;
  } scales[] = {{GSF_SWATH_BATHY_SUBRECORD_DEPTH_ARRAY, 0.001},
                {GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ARRAY, 0.01},
                {GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ARRAY, 0.01},
                {GSF_SWATH_BATHY_SUBRECORD_TRAVEL_TIME_ARRAY, 1.0e-6},
                {GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_ARRAY, 0.01},
                {GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_FORWARD_ARRAY, 0.01},
                {GSF_SWATH_BATHY_SUBRECORD_BEAM_FLAGS_ARRAY, 1.0}};
  for (const auto &scale : scales) {
    if (gsfLoadScaleFactor(&ping->scaleFactors, scale.id, GSF_FIELD_SIZE_DEFAULT, scale.precision, 0) != 0)
      fail("gsfLoadScaleFactor");
  }

  for (int p = 0; p < kPings; p++) {
    ping->ping_time.tv_sec = 1700000000 + p;
    ping->latitude = 44.6 + 1.0e-5 * p;
    ping->longitude = -63.6;
    ping->roll = kRoll[p];

    for (int k = 0; k < kBeams; k++) {
      const double angle = 10.0 * (k - kBeams / 2);  // from the vertical, positive to starboard
      depth[k] = bottom;
      across[k] = bottom * tan(angle * kPi / 180.0) + offset;
      along[k] = 0.0;
      travel_time[k] = 2.0 * bottom / cos(angle * kPi / 180.0) / kSoundSpeed;
      // the angle at the sonar, before refraction to the sound speed of the water
      const double sonar_angle = asin(sin(angle * kPi / 180.0) * kSonarSoundSpeed / kSoundSpeed) * 180.0 / kPi;
      beam_angle[k] = standard ? fabs(sonar_angle) : (positiveport ? -sonar_angle - kRoll[p] : sonar_angle);
      beam_angle_forward[k] = (standard && angle < 0.0) ? 180.0 : 0.0;
      flags[k] = 0;
    }

    ping->sensor_id = GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC;
    t_gsfR2SonicSpecific *r2s = &ping->sensor_data.gsfR2SonicSpecific;
    snprintf(reinterpret_cast<char *>(r2s->model_number), sizeof(r2s->model_number), "2024");
    r2s->dg_time = ping->ping_time;
    r2s->ping_number = p + 1;
    r2s->sound_speed = kSonarSoundSpeed;
    r2s->frequency = 200000.0;
    r2s->num_beams = kBeams;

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
