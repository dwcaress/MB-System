/*--------------------------------------------------------------------
 *    The MB-system:  wcd_data.h  1/11/2026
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
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * Data layer of mbwcdview (no Qt): reads water column and survey data through
 * MBIO, keeps all water column pings of a file in memory and pairs a Kongsberg
 * *.kmall or *.all (navigation, attitude, bathymetry) with its *.kmwcd or *.wcd
 * (water column), or an R2Sonic *.wc (water column) with its *.mb272, *.bath or *.r2sc.
 * Other files, such as Reson 7k *.s7k files, hold both.
 *
 * Conventions as in MBIO: time_d seconds since 1970, depths positive down,
 * acrosstrack positive to starboard, angles in degrees.
 */

#ifndef MBWCDVIEW_WCD_DATA_H
#define MBWCDVIEW_WCD_DATA_H

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace wcd {

/* Geometry of one water column ping (all receive fans), as given by mb_extract_wc() */
struct WcPing {
  double time_d = 0.0;
  unsigned int ping_number = 0;
  std::vector<int> swath;              // swath index along track per beam (0 = aftmost)
  std::vector<double> angle_across;    // deg from vertical, positive starboard
  std::vector<double> angle_along;     // deg, positive forward
  std::vector<double> sample_interval; // s
  std::vector<double> soundspeed;      // m/s at the transducer
  std::vector<int> start_sample;       // sample number of the first amplitude
  std::vector<int> nsamples;           // amplitudes per beam
  std::vector<double> detect_sample;   // two-way bottom range in samples, 0 = none
  size_t amp_offset = 0;               // first amplitude of the ping in WaterColumnFile::amp
  int nbeams() const { return (int)swath.size(); }
  int nsamples_max() const;
};

/* Sound velocity profile */
struct Svp {
  double time_d = 0.0;
  std::vector<double> depth;
  std::vector<double> velocity;
};

/* Positions with times (position records or ping positions) */
struct NavSeries {
  std::vector<double> time_d, lon, lat;
  size_t size() const { return time_d.size(); }
};

using Progress = std::function<void(int npings, double fraction)>;

/* how SEG-Y files are read (sub-bottom profiler data) */
struct SegyOptions {
  /* the units of the trace coordinates: "auto" (those of the trace headers), "arcsec", "degrees",
     "dms", or a projected coordinate system for X/Y, as mb_proj_init() takes it (UTM31N, EPSG:32631) */
  std::string coordinates = "auto";
  bool scalar_set = false;   // coord_scalar replaces the coordinate scalar of the trace headers
  int coord_scalar = 1;
  double source_depth = -1.0;  // m; >= 0 replaces the source depth of the trace headers
  /* the water depth of the trace headers is below the source (as Atlas PARASOUND and Kongsberg TOPAS
     SEG-Y exports write it) rather than below the surface */
  bool water_depth_below_source = false;
  /* a navigation file whose positions, interpolated in time, replace those of the traces: lines of
     ISO 8601 time (2026-05-30T04:06:00.93Z, R2R navigation), lon, lat; of year month day hour minute
     second, epoch seconds, lon, lat (MB-System navigation); or of epoch seconds, lon, lat */
  std::string nav_file;
  double sound_speed = 0.0;  // m/s; 0 = from the file where it gives one, else 1500
  /* the coordinates option: false (message set) if not one of the names above */
  bool valid(std::string *message) const;
};

/* the water column value of single beam echosounder files (format 177): volume backscattering
   strength Sv (dB re 1 m^-1), received power Pr (dB re 1 W), target strength TS (dB re 1 m^2), or
   the split-beam alongship or athwartship angle (deg); of sub-bottom profiler traces (SEG-Y): the
   envelope or the amplitude (dB re 1 unit of the samples) */
enum class SingleBeamValue { Sv = 0, Pr = 1, Ts = 2, Along = 3, Athwart = 4, Envelope = 5, Amplitude = 6 };
bool is_angle(SingleBeamValue value);
bool is_sub_bottom_value(SingleBeamValue value);  // Envelope or Amplitude
std::string value_label(SingleBeamValue value);  // e.g. "Sv (dB re 1 m^-1)"
const char *value_unit(SingleBeamValue value);    // "dB" or "deg"

/* All water column pings of one file. Amplitudes are kept as int16 in 0.1 dB
   (exact for data in 0.5 dB steps) without padding. */
class WaterColumnFile {
 public:
  bool load(const std::string &path, int format, const Progress &progress, std::string *message,
            SingleBeamValue value = SingleBeamValue::Sv);

  std::string path;
  int format = 0;
  std::vector<WcPing> pings;
  std::vector<int16_t> amp;     // 0.1 dB, beam by beam, ping by ping
  bool has_fill = false;        // lowest value is a fill value (e.g. Kongsberg -128 raw)
  double fill_value = 0.0;      // dB
  double amp_min = 0.0, amp_max = 0.0;  // dB, without the fill value
  double range_max_m = 0.0;     // longest slant range of any sample (straight rays)
  NavSeries nav;                // the file's own position records
  std::vector<Svp> svps;
  double display_min = 0.0, display_max = 0.0;  // dB, default colour range (amp_min .. amp_max but for single beam data)

  /* single beam echosounder data (format 177): one beam per channel (frequency), beam number =
     channel index in every ping; no fans */
  bool single_beam = false;
  SingleBeamValue value = SingleBeamValue::Sv;
  std::vector<std::string> channels;       // channel ids
  std::vector<double> channel_frequency;   // Hz
  std::vector<int> channel_fm_pings;       // FM (broadband) pings of each channel
  /* sub-bottom profiler traces (SEG-Y, format 160): single beam data with one channel, the trace;
     the values are Envelope or Amplitude */
  bool sub_bottom = false;
  double sound_speed = 0.0;                // m/s used for the sample depths (sub-bottom data)
  std::string sub_bottom_source;           // "SEG-Y", "PARASOUND PS3" or "MBIO format <id>"
  std::string channel_label(size_t channel) const;  // "38 kHz WBT 739406-1 38-7"

  size_t size() const { return pings.size(); }
  std::vector<int> swaths(size_t i) const;
  /* amplitudes (dB) of the beams of ping i in swath s as rows of nsamples_max values;
     values beyond a beam's samples are NaN; beams lists the ping's beam indexes */
  void amplitudes(size_t i, int s, std::vector<int> &beams, int &nsamples_max, std::vector<float> &out) const;
};

/* one-way slant range (m) of sample k of beam b: its travel time times the sound speed at the transducer, the
   same on every beam of a ping (the range of the samples, straight or ray traced) */
inline double sample_range(const WcPing &p, int b, int k) {
  return 0.5 * p.soundspeed[b] * (p.start_sample[b] + k) * p.sample_interval[b];
}

/* the amplitudes of WaterColumnFile::amplitudes() outside the slant range window [range_min, range_max]
   set to NaN (nothing drawn or exported) */
void clip_slant_range(const WcPing &p, const std::vector<int> &beams, int nsamples_max, double range_min,
                      double range_max, std::vector<float> &amplitudes);

/* The survey pings of a *.kmall, *.all or other survey file */
struct SurveyPings {
  int format = 0;            // MBIO format of the file
  std::vector<double> time_d, navlon, navlat, speed, heading, sensordepth;
  std::vector<double> heave;  // m, positive up; single beam data (format 177) only, else empty
  std::vector<unsigned int> ping_number;
  std::vector<std::vector<char>> beamflag;
  std::vector<std::vector<double>> bath, bathacrosstrack;
  std::vector<std::vector<int>> detects;
  /* only on request (load_survey travel_times): two-way travel time (s) and beam angle across track
     (deg from vertical, positive starboard) of each sounding as mb_ttimes() gives them, NaN if unknown */
  std::vector<std::vector<double>> ttimes, beam_angles;
  NavSeries nav;             // position records
  std::vector<Svp> svps;
  size_t size() const { return time_d.size(); }
};

/* travel_times: also the two-way travel times and beam angles of the soundings (mb_ttimes) */
bool load_survey(const std::string &path, int format, SurveyPings &survey, std::string *message,
                 bool travel_times = false);

/* MBIO format of a file name (0 if unknown); *.kmwcd gives 261, *.wcd 58, *.seg 160, an R2Sonic *.wc 271; PARASOUND
   *.ps3 files, which MBIO does not read, give 0 and are read by name */
int get_format(const std::string &path);

/* The *.kmwcd of a *.kmall, the *.wcd of a *.all or the reverse: same line number,
   nearest file name time; the survey file (*.mb272, *.bath, *.r2sc) of an R2Sonic *.wc:
   the latest name time at or before the *.wc's, within a day */
std::string find_companion(const std::string &path, double max_offset_s = 600.0);

/* a datalist: format MBF_DATALIST (-1) given, or a name MBIO takes for one (*.mb-1) */
bool is_datalist(const std::string &path, int format = 0);

/* the files of a datalist with their formats (mb_datalist_read(), datalists it names
   included); the other file of a line (find_companion()) listed later counts as the same
   line and is left out; false if the datalist cannot be opened */
bool read_datalist(const std::string &path, std::vector<std::pair<std::string, int>> &files, std::string *message);

/* A *.kmall and its *.kmwcd or a *.all and its *.wcd, either may be missing; kmall and
   kmwcd name the survey and water column files of either kind. Any other file, such as
   a Reson 7k *.s7k, is both */
class Line {
 public:
  /* path: either file of a line; format 0 = from the file name (applies to path only);
     travel_times: also the two-way travel times and beam angles of the soundings */
  bool load(const std::string &path, const Progress &progress, std::string *message, int format = 0,
            bool travel_times = false, SingleBeamValue value = SingleBeamValue::Sv);

  std::string kmall, kmwcd;
  bool has_wc = false, has_survey = false;
  SegyOptions segy;  // for SEG-Y files, set before load()
  WaterColumnFile wc;
  SurveyPings survey;

  int survey_index(size_t i) const;      // matching survey ping of water column ping i, or -1
  int matched() const;
  /* top of the default depth window: the surface, or for a sonar deeper than its longest
     slant range (on a vehicle) a tenth of that range above its shallowest depth, so that its
     swath fills the view; for sub-bottom data a fiftieth of the depth span of the traces above
     their shallowest first sample */
  double default_depth_min() const;
  /* lon, lat, speed over ground (knots), course over ground (deg); NaN if unavailable */
  void nav_at(double time_d, double &lon, double &lat, double &sog_kn, double &cog) const;
  double heading_at(double time_d) const;  // NaN if unavailable
  const Svp *svp(double time_d) const;     // nullptr if none
  /* transducer depth of water column ping i: that of its survey ping, else interpolated in
     time between the survey pings around it, beyond them the nearest one (*interpolated set);
     false without survey pings */
  bool draft(size_t i, double &sensordepth, bool *interpolated = nullptr) const;
  /* single beam data: the transducer depths with the heave (the default, as the echosounder
     compensates its bottom depths) or without it; no effect on other data */
  void setHeave(bool apply);
  bool heave() const { return apply_heave_; }

 private:
  std::vector<int> match_;
  std::vector<std::pair<double, double>> drafts_;  // (time, transducer depth) of the survey pings, by time
  bool apply_heave_ = true;
  double survey_draft(int j) const;  // transducer depth of survey ping j, heave as chosen
  void make_drafts();
};

}  // namespace wcd

#endif
