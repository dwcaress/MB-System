/*--------------------------------------------------------------------
 *    The MB-system:  wcd_data.cc  1/11/2026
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

#include "wcd_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <regex>
#include <set>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_status.h"
#include "mbsys_simradek.h"
#include "wcd_segy.h"

namespace wcd {

namespace {

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr int SVP_ALLOC = 10000;  // mb_extract_svp() has no array size argument

/* Sequential reading of one file with mb_get_all(); output arrays registered with
   MBIO so that they grow with the beam counts */
class MbioReader {
 public:
  ~MbioReader() { close(); }

  bool open(const std::string &path, int format, std::string *message) {
    std::vector<char> file(path.begin(), path.end());
    file.push_back('\0');
    double bounds[4] = {-360.0, 360.0, -90.0, 90.0};
    int btime_i[7] = {1962, 2, 21, 10, 30, 0, 0};
    int etime_i[7] = {2062, 2, 21, 10, 30, 0, 0};
    double btime_d, etime_d;
    int beams_bath, beams_amp, pixels_ss;
    int error = MB_ERROR_NO_ERROR;
    if (mb_read_init(0, file.data(), format, 1, 0, bounds, btime_i, etime_i, 0.0, 1.0e6, &mbio_, &btime_d, &etime_d,
                     &beams_bath, &beams_amp, &pixels_ss, &error) != MB_SUCCESS) {
      mbio_ = nullptr;
      if (message != nullptr)
        *message = "cannot open " + path + ": " + error_message(error);
      return false;
    }
    const int types[14] = {MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_AMPLITUDE,
                           MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_SIDESCAN,
                           MB_MEM_TYPE_SIDESCAN,   MB_MEM_TYPE_SIDESCAN,   MB_MEM_TYPE_BATHYMETRY,
                           MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_BATHYMETRY,
                           MB_MEM_TYPE_BATHYMETRY, MB_MEM_TYPE_BATHYMETRY};
    void **handles[14] = {(void **)&beamflag, (void **)&bath, (void **)&amp, (void **)&bathacrosstrack,
                          (void **)&bathalongtrack, (void **)&ss, (void **)&ssacrosstrack, (void **)&ssalongtrack,
                          (void **)&ttimes_, (void **)&angles_, (void **)&angles_forward_, (void **)&angles_null_,
                          (void **)&heave_, (void **)&alongtrack_offset_};
    for (int i = 0; i < 14; i++) {
      const size_t size = i == 0 ? sizeof(char) : sizeof(double);
      if (mb_register_array(0, mbio_, types[i], size, handles[i], &error) != MB_SUCCESS) {
        if (message != nullptr)
          *message = "cannot allocate arrays for " + path + ": " + error_message(error);
        close();
        return false;
      }
    }
    return true;
  }

  void close() {
    if (mbio_ != nullptr) {
      int error = MB_ERROR_NO_ERROR;
      mb_close(0, &mbio_, &error);
      mbio_ = nullptr;
    }
  }

  /* next record: false at end of file or on a fatal error (message set) */
  bool next(std::string *message) {
    error = MB_ERROR_NO_ERROR;
    status = mb_get_all(0, mbio_, &store, &kind, time_i, &time_d, &navlon, &navlat, &speed, &heading, &distance,
                        &altitude, &sensordepth, &nbath, &namp, &nss, beamflag, bath, amp, bathacrosstrack,
                        bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, &error);
    if (error == MB_ERROR_EOF)
      return false;
    if (error > MB_ERROR_NO_ERROR) {
      if (message != nullptr)
        *message = "read error: " + error_message(error);
      return false;
    }
    return true;
  }

  bool ok() const { return status == MB_SUCCESS; }
  void *mbio() const { return mbio_; }

  /* heave (m, positive up) of the current survey record, 0 if unknown */
  double heave() {
    int nav_kind, nav_time_i[7], err = MB_ERROR_NO_ERROR;
    double nav_time_d, lon, lat, nav_speed, nav_heading, draft, roll, pitch, h = 0.0;
    if (mb_extract_nav(0, mbio_, store, &nav_kind, nav_time_i, &nav_time_d, &lon, &lat, &nav_speed, &nav_heading,
                       &draft, &roll, &pitch, &h, &err) != MB_SUCCESS || !std::isfinite(h))
      return 0.0;
    return h;
  }

  unsigned int ping_number() {
    unsigned int ping = 0;
    int err = MB_ERROR_NO_ERROR;
    mb_pingnumber(0, mbio_, &ping, &err);
    return ping;
  }

  bool extract_svp(Svp &svp) {
    svp.depth.assign(SVP_ALLOC, 0.0);
    svp.velocity.assign(SVP_ALLOC, 0.0);
    int nsvp = 0, svp_kind, err = MB_ERROR_NO_ERROR;
    if (mb_extract_svp(0, mbio_, store, &svp_kind, &nsvp, svp.depth.data(), svp.velocity.data(), &err) !=
            MB_SUCCESS || nsvp <= 0 || nsvp > SVP_ALLOC)
      return false;
    svp.depth.resize(nsvp);
    svp.velocity.resize(nsvp);
    svp.time_d = time_d;
    return true;
  }

  /* water column of the current record into ping (geometry) and amplitudes (dB) */
  bool extract_wc(WcPing &ping, std::vector<float> &amplitude, int &nsamples_alloc) {
    int wc_kind, nbeams = 0, nsamples_max = 0, err = MB_ERROR_NO_ERROR;
    if (mb_extract_wcdimensions(0, mbio_, store, &wc_kind, &nbeams, &nsamples_max, &err) != MB_SUCCESS)
      return false;
    ping.swath.resize(nbeams);
    ping.angle_across.resize(nbeams);
    ping.angle_along.resize(nbeams);
    ping.sample_interval.resize(nbeams);
    ping.soundspeed.resize(nbeams);
    ping.start_sample.resize(nbeams);
    ping.nsamples.resize(nbeams);
    ping.detect_sample.resize(nbeams);
    nsamples_alloc = std::max(nsamples_max, 1);
    amplitude.resize((size_t)nbeams * nsamples_alloc);
    int wc_time_i[7];
    if (mb_extract_wc(0, mbio_, store, nbeams, nsamples_alloc, &wc_kind, wc_time_i, &ping.time_d, &nbeams,
                      &nsamples_max, ping.swath.data(), ping.angle_across.data(), ping.angle_along.data(),
                      ping.sample_interval.data(), ping.soundspeed.data(), ping.start_sample.data(),
                      ping.nsamples.data(), ping.detect_sample.data(), amplitude.data(), &err) != MB_SUCCESS)
      return false;
    return true;
  }

  std::vector<int> detects() {
    std::vector<int> det(std::max(nbath, 1), MB_DETECT_UNKNOWN);
    int dkind, nb = 0, err = MB_ERROR_NO_ERROR;
    if (mb_detects(0, mbio_, store, &dkind, &nb, det.data(), &err) != MB_SUCCESS)
      nb = 0;
    det.resize(std::max(0, std::min(nb, nbath)));
    det.resize(nbath, MB_DETECT_UNKNOWN);
    return det;
  }

  /* two-way travel times (s) and beam angles across track (deg from vertical, positive
     starboard: from the takeoff angle and azimuth) of the soundings of the current ping, NaN
     where MBIO gives none */
  void ttimes(std::vector<double> &t, std::vector<double> &angle) {
    int tkind, nb = 0, err = MB_ERROR_NO_ERROR;
    double draft, ssv;
    if (mb_ttimes(0, mbio_, store, &tkind, &nb, ttimes_, angles_, angles_forward_, angles_null_, heave_,
                  alongtrack_offset_, &draft, &ssv, &err) != MB_SUCCESS)
      nb = 0;
    nb = std::max(0, std::min(nb, nbath));
    t.assign(ttimes_, ttimes_ + nb);
    t.resize(nbath, NaN);
    angle.assign(nbath, NaN);
    for (int k = 0; k < nb; k++)
      angle[k] = RTD * std::asin(std::sin(DTR * angles_[k]) * std::cos(DTR * angles_forward_[k]));
  }

  static std::string error_message(int error) {
    char *msg = nullptr;
    mb_error(0, error, &msg);
    return msg != nullptr ? std::string(msg) : "MBIO error " + std::to_string(error);
  }

  void *mbio_ = nullptr;
  void *store = nullptr;
  int kind = MB_DATA_NONE, status = MB_FAILURE, error = MB_ERROR_NO_ERROR;
  int time_i[7];
  double time_d = 0.0, navlon = 0.0, navlat = 0.0, speed = 0.0, heading = 0.0, distance = 0.0, altitude = 0.0,
         sensordepth = 0.0;
  int nbath = 0, namp = 0, nss = 0;
  char *beamflag = nullptr;
  double *bath = nullptr, *amp = nullptr, *bathacrosstrack = nullptr, *bathalongtrack = nullptr;
  double *ss = nullptr, *ssacrosstrack = nullptr, *ssalongtrack = nullptr;
  char comment[MB_COMMENT_MAXLINE];

 private:
  double *ttimes_ = nullptr, *angles_ = nullptr, *angles_forward_ = nullptr, *angles_null_ = nullptr;
  double *heave_ = nullptr, *alongtrack_offset_ = nullptr;
};

/* seconds since 1970 of a UTC calendar date (no timegm() on all platforms) */
double epoch_seconds(int year, int month, int day, int hour, int minute, int second) {
  const int y = year - (month <= 2 ? 1 : 0);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const double days = (double)era * 146097 + doe - 719468;
  return days * 86400.0 + hour * 3600.0 + minute * 60.0 + second;
}

/* line number and time from a Kongsberg file name nnnn_YYYYMMDD_HHMMSS... */
bool name_time(const std::string &path, std::string &line, double &time_d) {
  static const std::regex pattern("^(\\d{4})_(\\d{4})(\\d{2})(\\d{2})_(\\d{2})(\\d{2})(\\d{2})");
  std::smatch m;
  const std::string name = std::filesystem::path(path).filename().string();
  if (!std::regex_search(name, m, pattern))
    return false;
  line = m[1];
  time_d = epoch_seconds(std::stoi(m[2]), std::stoi(m[3]), std::stoi(m[4]), std::stoi(m[5]), std::stoi(m[6]),
                         std::stoi(m[7]));
  return true;
}

/* time from an R2Sonic file name YYYYMMDD_HHMMSS... */
bool r2sonic_name_time(const std::string &path, double &time_d) {
  static const std::regex pattern("^(\\d{4})(\\d{2})(\\d{2})_(\\d{2})(\\d{2})(\\d{2})");
  std::smatch m;
  const std::string name = std::filesystem::path(path).filename().string();
  if (!std::regex_search(name, m, pattern))
    return false;
  time_d = epoch_seconds(std::stoi(m[1]), std::stoi(m[2]), std::stoi(m[3]), std::stoi(m[4]), std::stoi(m[5]),
                         std::stoi(m[6]));
  return true;
}

/* an R2Sonic water column file: its first packet is a WCD0 packet */
bool is_r2sonic_wc(const std::string &path) {
  FILE *fp = std::fopen(path.c_str(), "rb");
  if (fp == nullptr)
    return false;
  char name[4] = {0, 0, 0, 0};
  const bool ok = std::fread(name, 1, 4, fp) == 4 && std::memcmp(name, "WCD0", 4) == 0;
  std::fclose(fp);
  return ok;
}

std::string lower_extension(const std::string &path) {
  std::string ext = std::filesystem::path(path).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return ext;
}

/* linear interpolation of y(t) at time; false outside [t0, tn] */
bool interp(const std::vector<double> &t, const std::vector<double> &y, double time, double &value, size_t &k) {
  if (t.size() < 2 || time < t.front() || time > t.back())
    return false;
  k = (size_t)(std::upper_bound(t.begin(), t.end(), time) - t.begin());
  k = std::min(std::max(k, (size_t)1), t.size() - 1);
  const double dt = t[k] - t[k - 1];
  const double f = dt > 0.0 ? (time - t[k - 1]) / dt : 0.0;
  value = y[k - 1] + f * (y[k] - y[k - 1]);
  return true;
}

/* the sub-bottom traces of a file that MBIO extracts as SEG-Y traces (mb_extract_segy(): EdgeTech
   Jstar *.jsf, Reson 7k *.s7k) into wc and survey; false (message set) if it has none */
bool load_sub_bottom_mbio(const std::string &path, int format, const SegyOptions &options, SingleBeamValue value,
                          WaterColumnFile &wc, SurveyPings &survey, const Progress &progress, std::string *message) {
  SubBottomBuilder builder(path, format, options, value, wc, survey);
  MbioReader reader;
  if (!builder.init(message) || !reader.open(path, format, message))
    return false;
  std::error_code ec;
  const double file_size = (double)std::max<std::uintmax_t>(std::filesystem::file_size(path, ec), 1);
  std::vector<float> samples;
  size_t bytes = 0;
  while (reader.next(message)) {
    if (reader.kind != MB_DATA_SUBBOTTOM_MCS && reader.kind != MB_DATA_SUBBOTTOM_CNTRBEAM &&
        reader.kind != MB_DATA_SUBBOTTOM_SUBBOTTOM)
      continue;
    mb_segytraceheader_struct header;
    int kind = reader.kind, error = MB_ERROR_NO_ERROR;
    if (mb_extract_segytraceheader(0, reader.mbio(), reader.store, &kind, &header, &error) != MB_SUCCESS ||
        header.nsamps == 0)
      continue;
    /* the envelope where MBIO makes it from the data (analytic or envelope data), else the trace;
       analytic samples take two values each */
    samples.assign(2 * (size_t)header.nsamps, 0.0f);
    int sampleformat =
        wc.value == SingleBeamValue::Envelope ? MB_SEGY_SAMPLEFORMAT_ENVELOPE : MB_SEGY_SAMPLEFORMAT_TRACE;
    if (mb_extract_segy(0, reader.mbio(), reader.store, &sampleformat, &kind, &header, samples.data(), &error) !=
        MB_SUCCESS)
      continue;
    const bool hilbert = wc.value == SingleBeamValue::Envelope && sampleformat != MB_SEGY_SAMPLEFORMAT_ENVELOPE;
    builder.add(header, samples.data(), header.nsamps, hilbert, 0.0);
    bytes += 4 * (size_t)header.nsamps;
    if (progress && (wc.pings.size() & 63) == 0)
      progress((int)wc.pings.size(), std::min(1.0, bytes / file_size));
  }
  if (message != nullptr && !wc.pings.empty())
    message->clear();
  return builder.finish(message);
}

}  // namespace

/*--------------------------------------------------------------------*/
int WcPing::nsamples_max() const {
  int n = 0;
  for (const int ns : nsamples)
    n = std::max(n, ns);
  return n;
}

/*--------------------------------------------------------------------*/
int get_format(const std::string &path) {
  if (lower_extension(path) == ".kmwcd")
    return MBF_KEMKMALL;  // not recognised by mb_get_format() on purpose (datalists)
  if (lower_extension(path) == ".wcd")
    return MBF_EM710RAW;  // the same
  if (lower_extension(path) == ".seg")
    return MBF_SEGYSEGY;  // a SEG-Y suffix (Kongsberg TOPAS) that mb_get_format() does not know
  if (lower_extension(path) == ".wc" && is_r2sonic_wc(path))
    return MBF_R2SONICR;  // R2Sonic water column; not recognised by mb_get_format() (as *.kmwcd)
  std::vector<char> file(path.begin(), path.end());
  file.push_back('\0');
  std::vector<char> root(MB_PATH_MAXLINE, '\0');
  int format = 0, error = MB_ERROR_NO_ERROR;
  mb_get_format(0, file.data(), root.data(), &format, &error);
  return format;
}

/*--------------------------------------------------------------------*/
bool is_datalist(const std::string &path, int format) {
  if (format == MBF_DATALIST)
    return true;
  return format == 0 && get_format(path) == MBF_DATALIST;
}

/*--------------------------------------------------------------------*/
bool read_datalist(const std::string &path, std::vector<std::pair<std::string, int>> &files, std::string *message) {
  files.clear();
  std::vector<char> name(path.begin(), path.end());
  name.resize(std::max(name.size() + 1, (size_t)MB_PATH_MAXLINE), '\0');
  void *datalist = nullptr;
  int error = MB_ERROR_NO_ERROR;
  if (mb_datalist_open(0, &datalist, name.data(), MB_DATALIST_LOOK_NO, &error) != MB_SUCCESS) {
    if (message != nullptr)
      *message = "cannot open the datalist";
    return false;
  }
  std::set<std::string> seen;
  auto key = [](const std::string &file) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(file, ec);
    return ec ? file : canonical.string();
  };
  std::vector<char> file(MB_PATH_MAXLINE, '\0'), dpath(MB_PATH_MAXLINE, '\0');
  int format = 0;
  double weight = 0.0;
  while (mb_datalist_read(0, datalist, file.data(), dpath.data(), &format, &weight, &error) == MB_SUCCESS) {
    const std::string entry(file.data());
    if (entry.empty() || seen.count(key(entry)) != 0)
      continue;
    seen.insert(key(entry));
    const std::string other = find_companion(entry);
    if (!other.empty())
      seen.insert(key(other));
    files.emplace_back(entry, format);
  }
  mb_datalist_close(0, &datalist, &error);
  if (files.empty() && message != nullptr)
    *message = "no files in the datalist";
  return true;
}

/*--------------------------------------------------------------------*/
/* the survey file of an R2Sonic *.wc file: in the same directory, the *.mb272, *.bath or *.r2sc file
   whose name time is the latest at or before that of the *.wc file (a survey file is logged for longer
   than a water column file), at most a day earlier; of files with the same time a *.mb272 is preferred
   (one processed by mbprocess, *p.mb272, first), then *.bath, then *.r2sc */
static std::string find_r2sonic_survey(const std::string &path) {
  double time_d;
  if (!r2sonic_name_time(path, time_d))
    return std::string();
  const std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(path)).parent_path();
  std::string best;
  double best_time = 0.0;
  int best_rank = 0;
  std::error_code ec;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    const std::string cand = entry.path().string();
    const std::string ext = lower_extension(cand);
    const std::string stem = entry.path().stem().string();
    int rank = 0;
    if (ext == ".mb272")
      rank = (!stem.empty() && stem.back() == 'p') ? 4 : 3;
    else if (ext == ".bath")
      rank = 2;
    else if (ext == ".r2sc")
      rank = 1;
    double cand_time;
    if (rank == 0 || !r2sonic_name_time(cand, cand_time) || cand_time > time_d || time_d - cand_time > 86400.0)
      continue;
    if (best.empty() || cand_time > best_time || (cand_time == best_time && rank > best_rank)) {
      best = cand;
      best_time = cand_time;
      best_rank = rank;
    }
  }
  return best;
}

std::string find_companion(const std::string &path, double max_offset_s) {
  if (lower_extension(path) == ".wc")
    return find_r2sonic_survey(path);
  std::string line;
  double time_d;
  if (!name_time(path, line, time_d))
    return std::string();
  const std::string ext = lower_extension(path);
  const std::string other = ext == ".kmall" ? ".kmwcd" : ext == ".kmwcd" ? ".kmall" : ext == ".all" ? ".wcd" : ".all";
  std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(path)).parent_path();
  std::string best;
  double best_dt = max_offset_s;
  std::error_code ec;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    const std::string cand = entry.path().string();
    std::string cand_line;
    double cand_time;
    if (lower_extension(cand) == other && name_time(cand, cand_line, cand_time) && cand_line == line &&
        std::fabs(cand_time - time_d) <= best_dt) {
      best = cand;
      best_dt = std::fabs(cand_time - time_d);
    }
  }
  return best;
}

/*--------------------------------------------------------------------*/
bool WaterColumnFile::load(const std::string &file, int fmt, const Progress &progress, std::string *message,
                           SingleBeamValue sbes_value) {
  path = file;
  format = fmt != 0 ? fmt : get_format(file);
  pings.clear();
  amp.clear();
  nav = NavSeries();
  svps.clear();
  single_beam = format == MBF_SIMEKRAW;
  sub_bottom = false;
  sound_speed = 0.0;
  /* the sub-bottom values (SEG-Y files) are not those of single beam echosounders */
  value = is_sub_bottom_value(sbes_value) ? SingleBeamValue::Sv : sbes_value;
  channels.clear();
  channel_frequency.clear();
  channel_fm_pings.clear();
  if (format == 0) {
    if (message != nullptr)
      *message = "unknown format: " + file;
    return false;
  }
  std::error_code ec;
  const double file_size = (double)std::max<std::uintmax_t>(std::filesystem::file_size(file, ec), 1);

  MbioReader reader;
  if (!reader.open(file, format, message))
    return false;
  if (single_beam) {
    int err = MB_ERROR_NO_ERROR;
    const int values[5] = {MBSYS_SIMRADEK_VALUE_SV, MBSYS_SIMRADEK_VALUE_PR, MBSYS_SIMRADEK_VALUE_TS,
                           MBSYS_SIMRADEK_VALUE_ALONG, MBSYS_SIMRADEK_VALUE_ATHWART};
    mbsys_simradek_set_value(0, reader.mbio(), values[(int)value], &err);
  }
  std::vector<char> channel_ids;
  std::vector<double> frequencies;
  std::vector<int> pulse_forms;
  std::vector<float> amplitude;
  int nsamples_alloc = 0;
  size_t samples_read = 0;
  amp.reserve((size_t)file_size);  // no more samples than bytes; untouched memory costs nothing
  while (reader.next(message)) {
    /* mb_get_all() reports water column records of some formats as "not a data record" */
    if (!reader.ok() && reader.kind != MB_DATA_WATER_COLUMN)
      continue;
    if (reader.kind == MB_DATA_NAV && (reader.navlon != 0.0 || reader.navlat != 0.0)) {
      nav.time_d.push_back(reader.time_d);
      nav.lon.push_back(reader.navlon);
      nav.lat.push_back(reader.navlat);
      continue;
    }
    if (reader.kind == MB_DATA_VELOCITY_PROFILE) {
      Svp svp;
      if (reader.extract_svp(svp))
        svps.push_back(svp);
      continue;
    }
    if (reader.kind != MB_DATA_WATER_COLUMN && reader.kind != MB_DATA_DATA)
      continue;
    WcPing ping;
    if (!reader.extract_wc(ping, amplitude, nsamples_alloc))
      continue;
    ping.ping_number = reader.ping_number();
    ping.amp_offset = amp.size();
    if (single_beam) {
      /* the channels of the file, and the FM pings of each */
      channel_ids.assign((size_t)MBSYS_SIMRADEK_MAXCHANNELS * MBSYS_SIMRADEK_CHANNELID_LENGTH, '\0');
      frequencies.assign(MBSYS_SIMRADEK_MAXCHANNELS, 0.0);
      pulse_forms.assign(MBSYS_SIMRADEK_MAXCHANNELS, MBSYS_SIMRADEK_PULSE_CW);
      int nchannels = 0, err = MB_ERROR_NO_ERROR;
      if (mbsys_simradek_channels(0, reader.mbio(), reader.store, MBSYS_SIMRADEK_MAXCHANNELS, &nchannels,
                                  channel_ids.data(), frequencies.data(), pulse_forms.data(), &err) == MB_SUCCESS) {
        nchannels = std::min(nchannels, (int)MBSYS_SIMRADEK_MAXCHANNELS);
        if (channels.empty()) {
          for (int c = 0; c < nchannels; c++) {
            channels.emplace_back(&channel_ids[(size_t)c * MBSYS_SIMRADEK_CHANNELID_LENGTH]);
            channel_frequency.push_back(frequencies[c]);
          }
          channel_fm_pings.assign(channels.size(), 0);
        }
        for (int c = 0; c < nchannels && c < ping.nbeams() && c < (int)channels.size(); c++)
          if (ping.nsamples[c] > 0 && pulse_forms[c] == MBSYS_SIMRADEK_PULSE_FM)
            channel_fm_pings[c]++;
      }
    }
    for (int i = 0; i < ping.nbeams(); i++) {
      const float *a = &amplitude[(size_t)i * nsamples_alloc];
      for (int k = 0; k < ping.nsamples[i]; k++) {
        const double v = std::round(10.0 * a[k]);
        amp.push_back((int16_t)std::max(-32768.0, std::min(32767.0, v)));
      }
      samples_read += ping.nsamples[i];
      range_max_m = std::max(range_max_m, 0.5 * (ping.start_sample[i] + ping.nsamples[i]) *
                                              ping.sample_interval[i] * ping.soundspeed[i]);
    }
    pings.push_back(std::move(ping));
    if (progress)
      progress((int)pings.size(), std::min(1.0, samples_read / file_size));
  }

  /* amplitude range and fill value from a histogram of the stored values; in *.all and
     *.wcd data the lowest value is a valid level, weak samples clipped to it */
  has_fill = false;
  if (!amp.empty()) {
    std::vector<size_t> counts(65536, 0);
    for (const int16_t v : amp)
      counts[(size_t)(v + 32768)]++;
    std::vector<int> present;
    for (int v = 0; v < 65536; v++)
      if (counts[v] > 0)
        present.push_back(v);
    size_t first = 0;
    if (format == MBF_KEMKMALL && present.size() > 1 && counts[present[0]] > 0.001 * amp.size() &&
        counts[present[1]] < 0.01 * counts[present[0]]) {
      has_fill = true;
      fill_value = 0.1 * (present[0] - 32768);
      first = 1;
    }
    amp_min = 0.1 * (present[first] - 32768);
    amp_max = 0.1 * (present.back() - 32768);
  }
  display_min = amp_min;
  display_max = amp_max;
  if (single_beam && !amp.empty()) {
    if (value == SingleBeamValue::Sv || value == SingleBeamValue::Ts) {
      /* a usual echogram range, as far as the data reach into it (else all of them) */
      display_min = std::max(value == SingleBeamValue::Sv ? -80.0 : -70.0, amp_min);
      display_max = std::min(value == SingleBeamValue::Sv ? -30.0 : -20.0, amp_max);
      if (display_max - display_min < 10.0) {
        display_min = amp_min;
        display_max = amp_max;
      }
    }
    else if (is_angle(value)) {
      /* symmetric about 0 over the 99 % level of the angles' size */
      std::vector<int16_t> size(amp.size());
      for (size_t k = 0; k < amp.size(); k++)
        size[k] = (int16_t)std::abs((int)amp[k]);
      const size_t q = std::min(size.size() - 1, size.size() * 99 / 100);
      std::nth_element(size.begin(), size.begin() + q, size.end());
      display_max = std::max(0.1 * size[q], 0.1);
      display_min = -display_max;
    }
    else {
      /* received power spans the noise and the transmit pulse: the 5 % and 99.9 % levels */
      std::vector<int16_t> sorted(amp);
      const size_t lo = sorted.size() / 20, hi = std::min(sorted.size() - 1, sorted.size() * 999 / 1000);
      std::nth_element(sorted.begin(), sorted.begin() + lo, sorted.end());
      display_min = 0.1 * sorted[lo];
      std::nth_element(sorted.begin(), sorted.begin() + hi, sorted.end());
      display_max = std::max(0.1 * sorted[hi], display_min);
    }
  }
  return !pings.empty() || message == nullptr || message->empty();
}

bool is_angle(SingleBeamValue value) { return value == SingleBeamValue::Along || value == SingleBeamValue::Athwart; }

std::string value_label(SingleBeamValue value) {
  switch (value) {
  case SingleBeamValue::Pr:
    return "Pr (dB re 1 W)";
  case SingleBeamValue::Ts:
    return "TS (dB re 1 m^2)";
  case SingleBeamValue::Along:
    return "alongship angle (deg)";
  case SingleBeamValue::Athwart:
    return "athwartship angle (deg)";
  case SingleBeamValue::Envelope:
    return "envelope (dB re 1 sample unit)";
  case SingleBeamValue::Amplitude:
    return "amplitude (dB re 1 sample unit)";
  default:
    return "Sv (dB re 1 m^-1)";
  }
}

const char *value_unit(SingleBeamValue value) { return is_angle(value) ? "deg" : "dB"; }

std::string WaterColumnFile::channel_label(size_t channel) const {
  if (channel >= channels.size())
    return "channel " + std::to_string(channel);
  char text[64];
  const double f = channel_frequency[channel];
  if (f >= 1000.0)
    snprintf(text, sizeof(text), "%g kHz ", f / 1000.0);
  else
    text[0] = '\0';
  std::string label = std::string(text) + channels[channel];
  if (channel < channel_fm_pings.size() && channel_fm_pings[channel] > 0)
    label += " (FM)";
  return label;
}

/*--------------------------------------------------------------------*/
std::vector<int> WaterColumnFile::swaths(size_t i) const {
  std::vector<int> s(pings[i].swath);
  std::sort(s.begin(), s.end());
  s.erase(std::unique(s.begin(), s.end()), s.end());
  return s;
}

/*--------------------------------------------------------------------*/
void clip_slant_range(const WcPing &p, const std::vector<int> &beams, int nsamples_max, double range_min,
                      double range_max, std::vector<float> &amplitudes) {
  if (!(range_min > 0.0) && !(range_max < std::numeric_limits<double>::infinity()))
    return;
  for (size_t r = 0; r < beams.size(); r++) {
    float *a = &amplitudes[r * (size_t)nsamples_max];
    for (int k = 0; k < nsamples_max; k++) {
      const double range = sample_range(p, beams[r], k);
      if (range < range_min || range > range_max)
        a[k] = std::numeric_limits<float>::quiet_NaN();
    }
  }
}

/*--------------------------------------------------------------------*/
void WaterColumnFile::amplitudes(size_t i, int s, std::vector<int> &beams, int &nsamples_max,
                                 std::vector<float> &out) const {
  const WcPing &p = pings[i];
  beams.clear();
  nsamples_max = 0;
  for (int b = 0; b < p.nbeams(); b++) {
    if (p.swath[b] == s) {
      beams.push_back(b);
      nsamples_max = std::max(nsamples_max, p.nsamples[b]);
    }
  }
  out.assign(beams.size() * (size_t)nsamples_max, std::numeric_limits<float>::quiet_NaN());
  size_t offset = p.amp_offset;
  size_t row = 0;
  for (int b = 0; b < p.nbeams(); b++) {
    if (p.swath[b] == s) {
      float *o = &out[row * nsamples_max];
      for (int k = 0; k < p.nsamples[b]; k++)
        o[k] = 0.1f * amp[offset + k];
      row++;
    }
    offset += p.nsamples[b];
  }
}

/*--------------------------------------------------------------------*/
bool load_survey(const std::string &path, int format, SurveyPings &survey, std::string *message,
                 bool travel_times) {
  survey = SurveyPings();
  if (format == 0)
    format = get_format(path);
  MbioReader reader;
  if (format == 0 || !reader.open(path, format, message))
    return false;
  survey.format = format;
  while (reader.next(message)) {
    if (!reader.ok())
      continue;
    if (reader.kind == MB_DATA_VELOCITY_PROFILE) {
      Svp svp;
      if (reader.extract_svp(svp))
        survey.svps.push_back(svp);
    }
    else if (reader.kind == MB_DATA_NAV && (reader.navlon != 0.0 || reader.navlat != 0.0)) {
      survey.nav.time_d.push_back(reader.time_d);
      survey.nav.lon.push_back(reader.navlon);
      survey.nav.lat.push_back(reader.navlat);
    }
    else if (reader.kind == MB_DATA_DATA) {
      survey.time_d.push_back(reader.time_d);
      survey.navlon.push_back(reader.navlon);
      survey.navlat.push_back(reader.navlat);
      survey.speed.push_back(reader.speed);
      survey.heading.push_back(reader.heading);
      survey.sensordepth.push_back(reader.sensordepth);
      if (format == MBF_SIMEKRAW)
        survey.heave.push_back(reader.heave());
      survey.ping_number.push_back(reader.ping_number());
      survey.beamflag.emplace_back(reader.beamflag, reader.beamflag + reader.nbath);
      survey.bath.emplace_back(reader.bath, reader.bath + reader.nbath);
      survey.bathacrosstrack.emplace_back(reader.bathacrosstrack, reader.bathacrosstrack + reader.nbath);
      survey.detects.push_back(reader.detects());
      if (travel_times) {
        survey.ttimes.emplace_back();
        survey.beam_angles.emplace_back();
        reader.ttimes(survey.ttimes.back(), survey.beam_angles.back());
      }
    }
  }
  return true;
}

/*--------------------------------------------------------------------*/
bool Line::load(const std::string &path, const Progress &progress, std::string *message, int format,
                bool travel_times, SingleBeamValue value) {
  /* SEG-Y and PARASOUND PS3 files (sub-bottom profiler data): their traces and positions */
  const bool ps3 = format == 0 && is_ps3_file(path);
  if (ps3 || is_segy_format(format != 0 ? format : get_format(path))) {
    kmall = kmwcd = path;
    has_wc = (ps3 ? load_ps3(path, segy, value, wc, survey, progress, message)
                  : load_segy(path, segy, value, wc, survey, progress, message)) &&
             wc.size() > 0;
    has_survey = has_wc && survey.size() > 0;
    match_.assign(has_wc ? wc.size() : 0, -1);
    for (size_t i = 0; i < match_.size() && i < survey.size(); i++)
      match_[i] = (int)i;
    make_drafts();
    return has_wc;
  }
  /* EdgeTech Jstar files: their sub-bottom traces */
  const int file_format = format != 0 ? format : get_format(path);
  if (file_format == MBF_EDGJSTAR || file_format == MBF_EDGJSTR2) {
    kmall = kmwcd = path;
    has_wc = load_sub_bottom_mbio(path, file_format, segy, value, wc, survey, progress, message) && wc.size() > 0;
    has_survey = has_wc && survey.size() > 0;
    match_.assign(has_wc ? wc.size() : 0, -1);
    for (size_t i = 0; i < match_.size() && i < survey.size(); i++)
      match_[i] = (int)i;
    make_drafts();
    return has_wc;
  }
  const std::string ext = lower_extension(path);
  const bool is_kmwcd = ext == ".kmwcd" || ext == ".wcd" || ext == ".wc";
  const bool is_kmall = ext == ".kmall" || ext == ".all";
  kmwcd = is_kmwcd ? path : (is_kmall ? find_companion(path) : path);
  if (ext == ".all" && kmwcd.empty())
    kmwcd = path;  // a *.all without a *.wcd may hold the water column itself
  /* other files, such as Reson 7k *.s7k files, hold the survey and the water column */
  kmall = is_kmall ? path : (is_kmwcd ? find_companion(path) : path);
  /* a file that opens but holds no survey pings (empty or not of this format) has no survey */
  has_survey = !kmall.empty() && load_survey(kmall, kmall == path ? format : 0, survey, message, travel_times)
               && survey.size() > 0;
  has_wc = !kmwcd.empty() && wc.load(kmwcd, kmwcd == path ? format : 0, progress, message, value) && wc.size() > 0;

  match_.assign(has_wc ? wc.size() : 0, -1);
  if (has_wc && has_survey) {
    std::multimap<unsigned int, int> by_ping;
    for (size_t j = 0; j < survey.size(); j++)
      by_ping.emplace(survey.ping_number[j], (int)j);
    for (size_t i = 0; i < wc.size(); i++) {
      auto range = by_ping.equal_range(wc.pings[i].ping_number);
      for (auto it = range.first; it != range.second; ++it) {
        if (std::fabs(survey.time_d[it->second] - wc.pings[i].time_d) <= 1.0) {
          match_[i] = it->second;
          break;
        }
      }
    }
  }
  /* a Reson 7k file without water column records: its sub-bottom traces, where it has them */
  if (!has_wc && file_format == MBF_RESON7KR) {
    WaterColumnFile sbp_wc;
    SurveyPings sbp_survey;
    std::string sbp_message;
    if (load_sub_bottom_mbio(path, file_format, segy, value, sbp_wc, sbp_survey, progress, &sbp_message)) {
      wc = std::move(sbp_wc);
      survey = std::move(sbp_survey);
      has_wc = has_survey = true;
      match_.assign(wc.size(), -1);
      for (size_t i = 0; i < match_.size() && i < survey.size(); i++)
        match_[i] = (int)i;
      if (message != nullptr)
        message->clear();
    }
  }
  /* transducer depths by time, for water column pings without a survey ping */
  make_drafts();
  if (!has_wc && !has_survey && message != nullptr && message->empty())
    *message = "no water column or survey data in " + path;
  return has_wc || has_survey;
}

/*--------------------------------------------------------------------*/
int Line::survey_index(size_t i) const { return i < match_.size() ? match_[i] : -1; }

int Line::matched() const {
  return (int)std::count_if(match_.begin(), match_.end(), [](int j) { return j >= 0; });
}

double Line::default_depth_min() const {
  /* sub-bottom data: from a little above the shallowest first sample, as their traces start late */
  if (wc.sub_bottom && !wc.pings.empty()) {
    double top = std::numeric_limits<double>::max(), bottom = 0.0;
    for (size_t i = 0; i < wc.size(); i++) {
      const WcPing &p = wc.pings[i];
      double draft = 0.0;
      this->draft(i, draft);
      const double meters = 0.5 * p.sample_interval[0] * p.soundspeed[0];
      top = std::min(top, draft + meters * p.start_sample[0]);
      bottom = std::max(bottom, draft + meters * (p.start_sample[0] + p.nsamples[0]));
    }
    return std::max(0.0, top - 0.02 * (bottom - top));
  }
  if (!has_survey || survey.sensordepth.empty())
    return 0.0;
  const double draft_min = *std::min_element(survey.sensordepth.begin(), survey.sensordepth.end());
  if (!(draft_min > wc.range_max_m))
    return 0.0;
  return draft_min - 0.1 * wc.range_max_m;
}

/*--------------------------------------------------------------------*/
void Line::nav_at(double time_d, double &lon, double &lat, double &sog_kn, double &cog) const {
  lon = lat = sog_kn = cog = NaN;
  NavSeries pings_nav;
  if (has_survey) {
    /* no position before the first position record */
    for (size_t j = 0; j < survey.size(); j++) {
      if (survey.navlon[j] != 0.0 || survey.navlat[j] != 0.0) {
        pings_nav.time_d.push_back(survey.time_d[j]);
        pings_nav.lon.push_back(survey.navlon[j]);
        pings_nav.lat.push_back(survey.navlat[j]);
      }
    }
  }
  const NavSeries *sources[3] = {has_survey ? &survey.nav : nullptr, has_survey ? &pings_nav : nullptr,
                                 has_wc ? &wc.nav : nullptr};
  for (const NavSeries *s : sources) {
    size_t k;
    if (s == nullptr || !interp(s->time_d, s->lon, time_d, lon, k))
      continue;
    interp(s->time_d, s->lat, time_d, lat, k);
    const size_t k0 = k >= 5 ? k - 5 : 0;
    const size_t k1 = std::min(k + 5, s->size() - 1);
    const double dt = s->time_d[k1] - s->time_d[k0];
    if (dt > 0.0) {
      const double dn = (s->lat[k1] - s->lat[k0]) * 111320.0;
      const double de = (s->lon[k1] - s->lon[k0]) * 111320.0 * std::cos(lat * DTR);
      sog_kn = std::hypot(dn, de) / dt * 1.9438445;
      cog = std::fmod(std::atan2(de, dn) * RTD + 360.0, 360.0);
    }
    return;
  }
}

/*--------------------------------------------------------------------*/
double Line::heading_at(double time_d) const {
  if (!has_survey || survey.size() == 0)
    return NaN;
  const std::vector<double> &t = survey.time_d;
  if (time_d < t.front() - 10.0 || time_d > t.back() + 10.0)
    return NaN;
  if (survey.size() == 1 || time_d <= t.front())
    return survey.heading.front();
  if (time_d >= t.back())
    return survey.heading.back();
  const size_t k = (size_t)(std::upper_bound(t.begin(), t.end(), time_d) - t.begin());
  const double h0 = survey.heading[k - 1];
  double dh = survey.heading[k] - h0;
  dh -= 360.0 * std::round(dh / 360.0);
  const double f = (t[k] > t[k - 1]) ? (time_d - t[k - 1]) / (t[k] - t[k - 1]) : 0.0;
  return std::fmod(h0 + f * dh + 360.0, 360.0);
}

/*--------------------------------------------------------------------*/
const Svp *Line::svp(double time_d) const {
  const std::vector<Svp> *sources[2] = {has_survey ? &survey.svps : nullptr, has_wc ? &wc.svps : nullptr};
  for (const std::vector<Svp> *s : sources) {
    if (s == nullptr || s->empty())
      continue;
    const Svp *best = &s->front();
    for (const Svp &p : *s)
      if (p.time_d <= time_d || p.time_d <= 0.0)
        best = &p;
    return best;
  }
  return nullptr;
}

/*--------------------------------------------------------------------*/
double Line::survey_draft(int j) const {
  /* the sensor depth of single beam data includes the heave (positive up) */
  if (!apply_heave_ && wc.single_beam && j < (int)survey.heave.size())
    return survey.sensordepth[j] + survey.heave[j];
  return survey.sensordepth[j];
}

void Line::make_drafts() {
  drafts_.clear();
  for (size_t j = 0; has_survey && j < survey.size(); j++)
    if (std::isfinite(survey.time_d[j]) && std::isfinite(survey.sensordepth[j]))
      drafts_.emplace_back(survey.time_d[j], survey_draft((int)j));
  std::stable_sort(drafts_.begin(), drafts_.end(),
                   [](const std::pair<double, double> &a, const std::pair<double, double> &b) {
                     return a.first < b.first;
                   });
}

void Line::setHeave(bool apply) {
  if (apply == apply_heave_)
    return;
  apply_heave_ = apply;
  make_drafts();
}

bool Line::draft(size_t i, double &sensordepth, bool *interpolated) const {
  if (interpolated != nullptr)
    *interpolated = false;
  const int j = survey_index(i);
  if (j >= 0) {
    sensordepth = survey_draft(j);
    return true;
  }
  if (drafts_.empty() || i >= wc.size())
    return false;
  const double t = wc.pings[i].time_d;
  const auto after = std::lower_bound(drafts_.begin(), drafts_.end(), t,
                                      [](const std::pair<double, double> &a, double v) { return a.first < v; });
  if (after == drafts_.begin()) {
    sensordepth = after->second;
  }
  else if (after == drafts_.end()) {
    sensordepth = drafts_.back().second;
  }
  else {
    const std::pair<double, double> &a = *(after - 1);
    const double dt = after->first - a.first;
    sensordepth = dt > 0.0 ? a.second + (after->second - a.second) * (t - a.first) / dt : after->second;
  }
  if (interpolated != nullptr)
    *interpolated = true;
  return true;
}

}  // namespace wcd
