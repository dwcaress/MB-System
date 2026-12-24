// Writes a small synthetic GSF file (format 121, MBF_GSFGENMB) for the test of
// the beam angles that MBIO reads from GSF files (gsf_beam_angles_test.py).
//
// Usage: gsf_beam_angles_synthetic output_file standard|negativeport|positiveport [shallow|tilted|rolling|sonar_id]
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
// With "tilted" (positiveport only) the sonar has angular offsets, which stand in the
// processing parameters of the file, the pings have a pitch as well, and the transmit
// beam is steered forward. The beams are at +/-50 degrees relative to the sonar, and the
// soundings are where they hit the seafloor.
// With "rolling" (positiveport only) the ship rolls and turns on between the ping and its
// echoes, by up to 0.6 degrees each. The pings log the roll at the time of the ping, the
// angles are relative to the sonar at the time of the echo, and the attitude records of the
// file hold the roll and heading every 5 ms. They end before the last ping, for which the
// ship is steady. The heading passes north while the echoes of the second ping arrive.
// With a sonar_id (standard only) the pings are of another sonar, one of the subrecord ids
// of gsf.h in log_sound_speed(). The second ping logs no sound speed (0).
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

// with "tilted", in degrees (no steering aft: on ARM processors the GSF library writes
// negative steering angles as 0)
const double kPitch[kPings] = {0.0, -4.0, 3.0, -2.0};
const double kSteering[kPings] = {3.0, 4.0, 0.0, 5.0};
const double kOffsetRoll = -1.5;
const double kOffsetPitch = 2.5;
const double kOffsetHeading = -13.0;

// with "rolling": roll and heading of the ship (degrees) at a time in seconds after the first
// ping
const double kRollingEnd = 2.5;  // the ship is steady from here on
const double kSampleInterval = 0.005;
const int kSamplesPerRecord = 10;
double rolling(double time) {
  return time < kRollingEnd ? 7.0 * sin(2.0 * kPi * time / 3.0 + 0.4) : kRoll[kPings - 1];
}
double turning(double time) {
  return fmod(360.0 + 15.0 * (fmin(time, kRollingEnd) - 1.03), 360.0);
}

void fail(const char *what) {
  fprintf(stderr, "gsf_beam_angles_synthetic: %s failed: %s\n", what, gsfStringError());
  exit(EXIT_FAILURE);
}

// Turns a vector (x forward, y to starboard, z down) by a roll (starboard down), a
// pitch (bow up) and a heading (to starboard), in degrees.
void turn(double roll, double pitch, double heading, double v[3]) {
  const double r = roll * kPi / 180.0;
  const double p = pitch * kPi / 180.0;
  const double h = heading * kPi / 180.0;
  const double y = v[1] * cos(r) - v[2] * sin(r);
  const double z = v[1] * sin(r) + v[2] * cos(r);
  const double x = v[0] * cos(p) + z * sin(p);
  v[2] = z * cos(p) - v[0] * sin(p);
  v[0] = x * cos(h) - y * sin(h);
  v[1] = x * sin(h) + y * cos(h);
}

// Logs the sound speed at the sonar in the record of the given sonar. Returns false for
// sonars that this program does not know.
bool log_sound_speed(int sonar_id, double sound_speed, gsfSensorSpecific *sensor) {
  switch (sonar_id) {
    case GSF_SWATH_BATHY_SUBRECORD_EM12_SPECIFIC:
      sensor->gsfEM12Specific.sound_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_ELAC_MKII_SPECIFIC:
      sensor->gsfElacMkIISpecific.sound_vel = static_cast<int>(std::lround(10.0 * sound_speed));
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_EM3002_SPECIFIC:
      sensor->gsfEM3Specific.surface_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_EM3002_RAW_SPECIFIC:
      sensor->gsfEM3RawSpecific.surface_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_EM710_SPECIFIC:
      sensor->gsfEM4Specific.surface_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC:
      sensor->gsfKMALLSpecific.soundSpeedAtTxDepth_mPerSec = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_RESON_8125_SPECIFIC:
      sensor->gsfReson8100Specific.surface_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_RESON_7125_SPECIFIC:
      sensor->gsfReson7100Specific.sound_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_RESON_TSERIES_SPECIFIC:
      sensor->gsfResonTSeriesSpecific.sound_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC:
      sensor->gsfGeoSwathPlusSpecific.surface_velocity = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_KLEIN_5410_BSS_SPECIFIC:
      sensor->gsfKlein5410BssSpecific.sound_speed = sound_speed;
      return true;
    case GSF_SWATH_BATHY_SUBRECORD_DELTA_T_SPECIFIC:
      sensor->gsfDeltaTSpecific.sound_velocity = sound_speed;
      return true;
    default:
      return false;
  }
}

}  // namespace

int main(int argc, char **argv) {
  const char *convention = argc > 2 ? argv[2] : "";
  const char *option = argc > 3 ? argv[3] : "";
  const bool standard = strcmp(convention, "standard") == 0;
  const bool positiveport = strcmp(convention, "positiveport") == 0;
  const bool shallow = strcmp(option, "shallow") == 0;
  const bool tilted = strcmp(option, "tilted") == 0 && positiveport;
  const bool rolls = strcmp(option, "rolling") == 0 && positiveport;
  const int sonar_id = standard ? atoi(option) : 0;
  gsfSensorSpecific sensor;
  const bool other_sonar = log_sound_speed(sonar_id, kSonarSoundSpeed, &sensor);
  if (argc < 3 || argc > 4 || (argc == 4 && !shallow && !tilted && !rolls && !other_sonar) ||
      (!standard && !positiveport && strcmp(convention, "negativeport") != 0)) {
    fprintf(stderr,
            "usage: gsf_beam_angles_synthetic output_file standard|negativeport|positiveport "
            "[shallow|tilted|rolling|sonar_id]\n");
    return EXIT_FAILURE;
  }
  const double bottom = shallow ? 2.0 : 20.0;
  const double offset = shallow ? -2.0 : 0.0;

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

  if (tilted) {
    gsfMBParams params;
    gsfInitializeMBParams(&params);
    params.applied.transducer_roll_offset[0] = kOffsetRoll;
    params.applied.transducer_pitch_offset[0] = kOffsetPitch;
    params.applied.transducer_heading_offset[0] = kOffsetHeading;
    if (gsfPutMBParams(&params, &record, handle, 1) != 0)
      fail("gsfPutMBParams");
    gsfDataID id;
    memset(&id, 0, sizeof(id));
    id.recordID = GSF_RECORD_PROCESSING_PARAMETERS;
    if (gsfWrite(handle, &id, &record) < 0)
      fail("gsfWrite");
  }

  if (rolls) {
    // all before the first ping, as in files written by Qimera
    struct timespec times[kSamplesPerRecord];
    double roll[kSamplesPerRecord];
    double heading[kSamplesPerRecord];
    double zero[kSamplesPerRecord] = {0.0};
    gsfRecords motion;
    memset(&motion, 0, sizeof(motion));
    motion.attitude.num_measurements = kSamplesPerRecord;
    motion.attitude.attitude_time = times;
    motion.attitude.roll = roll;
    motion.attitude.pitch = zero;
    motion.attitude.heave = zero;
    motion.attitude.heading = heading;
    gsfDataID id;
    memset(&id, 0, sizeof(id));
    id.recordID = GSF_RECORD_ATTITUDE;
    const int records = static_cast<int>(kRollingEnd / (kSampleInterval * kSamplesPerRecord) + 0.5);
    for (int k = 0; k < records; k++) {
      for (int j = 0; j < kSamplesPerRecord; j++) {
        const double time = kSampleInterval * (k * kSamplesPerRecord + j);
        times[j].tv_sec = 1700000000 + static_cast<int>(time + 1.0e-6);
        times[j].tv_nsec = std::lround((time - static_cast<int>(time + 1.0e-6)) * 1000.0) * 1000000;
        roll[j] = rolling(time);
        heading[j] = turning(time);
      }
      if (gsfWrite(handle, &id, &motion) < 0)
        fail("gsfWrite");
    }
  }

  for (int p = 0; p < kPings; p++) {
    ping->ping_time.tv_sec = 1700000000 + p;
    ping->latitude = 44.6 + 1.0e-5 * p;
    ping->longitude = -63.6;
    ping->roll = rolls ? rolling(p) : kRoll[p];
    ping->heading = rolls ? turning(p) : 0.0;
    ping->pitch = tilted ? kPitch[p] : 0.0;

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

      if (rolls) {
        // the angle to the receive array as it is turned at the time of the echo
        const double echo = p + travel_time[k];
        double array[3] = {0.0, 1.0, 0.0};
        turn(rolling(echo), 0.0, turning(echo) - turning(p), array);
        const double beam[3] = {0.0, sin(sonar_angle * kPi / 180.0), cos(sonar_angle * kPi / 180.0)};
        beam_angle[k] = -asin(beam[1] * array[1] + beam[2] * array[2]) * 180.0 / kPi;
      }

      if (tilted) {
        // from the sonar to the ship, then to the level seafloor, and refracted by the water
        double beam[3] = {sin(kSteering[p] * kPi / 180.0), sin(angle * kPi / 180.0), 0.0};
        beam[2] = sqrt(1.0 - beam[0] * beam[0] - beam[1] * beam[1]);
        turn(kOffsetRoll, kOffsetPitch, kOffsetHeading, beam);
        turn(kRoll[p], kPitch[p], 0.0, beam);
        const double x = beam[0] * kSoundSpeed / kSonarSoundSpeed;
        const double y = beam[1] * kSoundSpeed / kSonarSoundSpeed;
        const double z = sqrt(1.0 - x * x - y * y);
        beam_angle[k] = -angle;
        along[k] = bottom * x / z;
        across[k] = bottom * y / z;
        travel_time[k] = 2.0 * bottom / z / kSoundSpeed;
      }
    }

    ping->sensor_id = GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC;
    t_gsfR2SonicSpecific *r2s = &ping->sensor_data.gsfR2SonicSpecific;
    snprintf(reinterpret_cast<char *>(r2s->model_number), sizeof(r2s->model_number), "2024");
    r2s->dg_time = ping->ping_time;
    r2s->ping_number = p + 1;
    r2s->sound_speed = kSonarSoundSpeed;
    r2s->frequency = 200000.0;
    r2s->tx_steering_vert = tilted ? kSteering[p] : 0.0;
    r2s->num_beams = kBeams;
    if (other_sonar) {
      ping->sensor_id = sonar_id;
      memset(&ping->sensor_data, 0, sizeof(ping->sensor_data));
      log_sound_speed(sonar_id, p == 1 ? 0.0 : kSonarSoundSpeed, &ping->sensor_data);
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
