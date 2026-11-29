/*--------------------------------------------------------------------
 *    The MB-system:  wcd_segy.cc  11/29/2026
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

#include "wcd_segy.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <tuple>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_segy.h"
#include "mb_status.h"

namespace wcd {

namespace {

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr double DEFAULT_SOUND_SPEED = 1500.0;  // m/s
constexpr double FLOOR = 1.0e-30;               // smallest sample size in the dB values (-600 dB)

/* in-place radix-2 FFT of a power-of-two length; inverse without the 1/n */
void fft(std::vector<std::complex<double>> &a, bool inverse) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
      std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double angle = 2.0 * M_PI / (double)len * (inverse ? 1.0 : -1.0);
    const std::complex<double> wlen(std::cos(angle), std::sin(angle));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (size_t k = 0; k < len / 2; k++) {
        const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wlen;
      }
    }
  }
}

/* scale of a SEG-Y scalar: a multiplier if positive, a divisor if negative, 1 if zero */
double scalar_factor(int scalar) {
  if (scalar > 0)
    return (double)scalar;
  if (scalar < 0)
    return 1.0 / (double)(-scalar);
  return 1.0;
}

/* the sound speed MB-System (mbextractsegy) and SIOSEIS write in bytes 220-223, where bytes 192-195
   hold the sample interval in seconds as that layout has it; other writers use these bytes otherwise */
double file_sound_speed(const mb_segytraceheader_struct &h) {
  const double dt = 1.0e-6 * h.si_micros;
  if (h.si_micros > 0 && std::fabs(h.si_secs - dt) < 1.0e-6 && h.soundspeed >= 1300.0 &&
      h.soundspeed <= 1700.0)
    return h.soundspeed;
  return 0.0;
}

/* the position of a trace with the options: lon, lat (NaN if none) */
void trace_position(const mb_segytraceheader_struct &header, const SegyOptions &options, void *projection,
                    double &lon, double &lat) {
  mb_segytraceheader_struct h = header;
  if (options.scalar_set)
    h.coord_scalar = (short)options.coord_scalar;
  if (options.coordinates == "arcsec")
    h.coord_units = 2;
  else if (options.coordinates == "degrees")
    h.coord_units = 3;
  else if (options.coordinates == "dms")
    h.coord_units = 4;
  else if (projection != nullptr)
    h.coord_units = 1;
  int type = MB_SEGY_COORDINATES_NONE, error = MB_ERROR_NO_ERROR;
  double x = 0.0, y = 0.0;
  mb_segy_get_position(0, &h, &type, &x, &y, &error);
  lon = lat = NaN;
  if (type == MB_SEGY_COORDINATES_GEOGRAPHIC) {
    lon = x;
    lat = y;
  }
  else if (type == MB_SEGY_COORDINATES_PROJECTED && projection != nullptr) {
    double plon = NaN, plat = NaN;
    if (mb_proj_inverse(0, projection, x, y, &plon, &plat, &error) == MB_SUCCESS && std::isfinite(plon) &&
        std::isfinite(plat) && std::fabs(plat) <= 90.0) {
      lon = plon;
      lat = plat;
    }
  }
  if (std::isfinite(lon)) {
    if (lon > 180.0)
      lon -= 360.0;
    else if (lon < -180.0)
      lon += 360.0;
  }
}

}  // namespace

/*--------------------------------------------------------------------*/
bool is_segy_format(int format) { return format == MBF_SEGYSEGY; }

bool is_sub_bottom_value(SingleBeamValue value) {
  return value == SingleBeamValue::Envelope || value == SingleBeamValue::Amplitude;
}

bool SegyOptions::valid(std::string *message) const {
  if (coordinates == "auto" || coordinates == "arcsec" || coordinates == "degrees" || coordinates == "dms")
    return true;
  std::vector<char> crs(coordinates.begin(), coordinates.end());
  crs.push_back('\0');
  void *projection = nullptr;
  int error = MB_ERROR_NO_ERROR;
  if (coordinates.empty() || mb_proj_init(0, crs.data(), &projection, &error) != MB_SUCCESS ||
      projection == nullptr) {
    if (message != nullptr)
      *message = "unknown coordinate units or projection: " + coordinates;
    return false;
  }
  mb_proj_free(0, &projection, &error);
  return true;
}

/*--------------------------------------------------------------------*/
void hilbert_envelope(const std::vector<float> &trace, std::vector<float> &envelope) {
  const size_t n = trace.size();
  envelope.assign(n, 0.0f);
  if (n == 0)
    return;
  size_t nfft = 1;
  while (nfft < n)
    nfft <<= 1;
  std::vector<std::complex<double>> a(nfft, std::complex<double>(0.0, 0.0));
  for (size_t i = 0; i < n; i++)
    a[i] = std::complex<double>(trace[i], 0.0);
  fft(a, false);
  /* the analytic signal: positive frequencies doubled, negative ones removed */
  for (size_t k = 1; k < nfft / 2; k++)
    a[k] *= 2.0;
  for (size_t k = nfft / 2 + 1; k < nfft; k++)
    a[k] = 0.0;
  fft(a, true);
  for (size_t i = 0; i < n; i++)
    envelope[i] = (float)(std::abs(a[i]) / (double)nfft);
}

/*--------------------------------------------------------------------*/
SubBottomBuilder::SubBottomBuilder(const std::string &path, int format, const SegyOptions &options,
                                   SingleBeamValue value, WaterColumnFile &wc, SurveyPings &survey)
    : options_(options), wc_(wc), survey_(survey) {
  survey_ = SurveyPings();
  survey_.format = format;
  wc_ = WaterColumnFile();
  wc_.path = path;
  wc_.format = format;
  wc_.single_beam = wc_.sub_bottom = true;
  wc_.value = is_sub_bottom_value(value) ? value : SingleBeamValue::Envelope;
  wc_.channels = {is_segy_format(format) ? "SEG-Y traces" : "sub-bottom traces"};
  wc_.sub_bottom_source = is_segy_format(format) ? "SEG-Y" : "MBIO format " + std::to_string(format);
  wc_.channel_frequency = {0.0};
  wc_.channel_fm_pings = {0};
}

SubBottomBuilder::~SubBottomBuilder() {
  if (projection_ != nullptr) {
    int error = MB_ERROR_NO_ERROR;
    mb_proj_free(0, &projection_, &error);
  }
}

bool SubBottomBuilder::init(std::string *message) {
  if (!options_.valid(message))
    return false;
  if (!options_.nav_file.empty() && !read_nav_file(options_.nav_file, nav_file_, message))
    return false;
  if (options_.coordinates != "auto" && options_.coordinates != "arcsec" && options_.coordinates != "degrees" &&
      options_.coordinates != "dms") {
    std::vector<char> crs(options_.coordinates.begin(), options_.coordinates.end());
    crs.push_back('\0');
    int error = MB_ERROR_NO_ERROR;
    mb_proj_init(0, crs.data(), &projection_, &error);
  }
  return true;
}

void SubBottomBuilder::add(const mb_segytraceheader_struct &h, const float *samples, int nsamples, bool hilbert,
                           double fallback_dt) {
  /* the sample interval in whole microseconds, or in seconds where the MB-System layout of bytes 192-195
     has it (mb_extract_segy() of EdgeTech files: intervals such as 46.875 us) */
  double dt = h.si_micros > 0 ? 1.0e-6 * h.si_micros : fallback_dt;
  if (h.si_micros > 0 && h.si_secs > 0.0f && std::fabs(h.si_secs - dt) < 1.0e-6)
    dt = h.si_secs;
  if (!(dt > 0.0) || nsamples <= 0)
    return;
  double c = options_.sound_speed > 0.0 ? options_.sound_speed : file_sound_speed(h);
  if (!(c > 0.0))
    c = DEFAULT_SOUND_SPEED;
  wc_.sound_speed = c;
  const unsigned int number = (unsigned int)(wc_.pings.size() + 1);

  const double elev = scalar_factor(h.elev_scalar);
  const double source_depth = options_.source_depth >= 0.0 ? options_.source_depth : elev * (double)h.src_depth;
  const double water_depth =
      h.src_wbd != 0 ? elev * (double)h.src_wbd + (options_.water_depth_below_source ? source_depth : 0.0) : 0.0;
  const double delay = 0.001 * (double)h.delay_mils;

  int time_j[5] = {h.year, h.day_of_yr, 60 * h.hour + h.min, h.sec, 1000 * h.mils};
  int time_i[7];
  double time_d = 0.0;
  mb_get_itime(0, time_j, time_i);
  mb_get_time(0, time_i, &time_d);
  double lon, lat;
  trace_position(h, options_, projection_, lon, lat);

  WcPing ping;
  ping.time_d = time_d;
  ping.ping_number = number;
  ping.swath = {0};
  ping.angle_across = {0.0};
  ping.angle_along = {0.0};
  ping.sample_interval = {dt};
  ping.soundspeed = {c};
  ping.start_sample = {(int)std::lround(delay / dt)};
  ping.nsamples = {nsamples};
  ping.detect_sample = {water_depth > source_depth ? 2.0 * (water_depth - source_depth) / (c * dt) : 0.0};
  ping.amp_offset = wc_.amp.size();

  const float *values = samples;
  if (hilbert) {
    trace_.assign(samples, samples + nsamples);
    hilbert_envelope(trace_, envelope_);
    values = envelope_.data();
  }
  for (int k = 0; k < nsamples; k++) {
    const double db = 20.0 * std::log10(std::max((double)std::fabs(values[k]), FLOOR));
    wc_.amp.push_back((int16_t)std::max(-32768.0, std::min(32767.0, std::round(10.0 * db))));
  }
  wc_.range_max_m = std::max(wc_.range_max_m, 0.5 * (ping.start_sample[0] + ping.nsamples[0]) * dt * c);
  wc_.pings.push_back(std::move(ping));

  survey_.time_d.push_back(time_d);
  survey_.navlon.push_back(std::isfinite(lon) ? lon : 0.0);
  survey_.navlat.push_back(std::isfinite(lat) ? lat : 0.0);
  survey_.speed.push_back(0.0);
  survey_.heading.push_back(NaN);
  survey_.sensordepth.push_back(source_depth);
  survey_.ping_number.push_back(number);
  survey_.beamflag.push_back({(char)(water_depth > 0.0 ? MB_FLAG_NONE : MB_FLAG_NULL)});
  survey_.bath.push_back({water_depth > 0.0 ? water_depth : 0.0});
  survey_.bathacrosstrack.push_back({0.0});
  survey_.detects.push_back({MB_DETECT_UNKNOWN});
}

bool SubBottomBuilder::finish(std::string *message) {
  /* the times of the traces strictly increasing, as the positions are found by time: traces that
     share a time (trace headers give whole seconds, or none) are spread evenly up to the next
     time, or one second apart after the last one; each trace then keeps its own position */
  const size_t n = wc_.pings.size();
  for (size_t i = 0; i < n;) {
    size_t j = i + 1;
    while (j < n && wc_.pings[j].time_d == wc_.pings[i].time_d)
      j++;
    const double t0 = wc_.pings[i].time_d;
    const double t1 = j < n && wc_.pings[j].time_d > t0 ? wc_.pings[j].time_d : t0 + (double)(j - i);
    for (size_t k = i + 1; k < j; k++)
      wc_.pings[k].time_d = t0 + (t1 - t0) * (double)(k - i) / (double)(j - i);
    i = j;
  }
  /* the positions of a navigation file, where it covers the trace's time, else none */
  if (nav_file_.size() > 0) {
    const std::vector<double> &t = nav_file_.time_d;
    for (size_t i = 0; i < n; i++) {
      const double time = wc_.pings[i].time_d;
      survey_.navlon[i] = survey_.navlat[i] = 0.0;
      if (!(time >= t.front() && time <= t.back()))
        continue;
      size_t k = (size_t)(std::upper_bound(t.begin(), t.end(), time) - t.begin());
      k = std::min(std::max(k, (size_t)1), t.size() - 1);
      const double dt = t[k] - t[k - 1];
      const double f = dt > 0.0 ? (time - t[k - 1]) / dt : 0.0;
      double dlon = nav_file_.lon[k] - nav_file_.lon[k - 1];
      dlon -= 360.0 * std::round(dlon / 360.0);  // across the antimeridian
      double lon = nav_file_.lon[k - 1] + f * dlon;
      if (lon > 180.0)
        lon -= 360.0;
      else if (lon < -180.0)
        lon += 360.0;
      survey_.navlon[i] = lon;
      survey_.navlat[i] = nav_file_.lat[k - 1] + f * (nav_file_.lat[k] - nav_file_.lat[k - 1]);
    }
  }
  wc_.nav = NavSeries();
  for (size_t i = 0; i < n; i++) {
    survey_.time_d[i] = wc_.pings[i].time_d;
    if (survey_.navlon[i] != 0.0 || survey_.navlat[i] != 0.0) {
      wc_.nav.time_d.push_back(survey_.time_d[i]);
      wc_.nav.lon.push_back(survey_.navlon[i]);
      wc_.nav.lat.push_back(survey_.navlat[i]);
    }
  }
  survey_.nav = wc_.nav;
  /* value range, and the colour range of the 5 % and 99.9 % levels */
  if (!wc_.amp.empty()) {
    std::vector<int16_t> sorted(wc_.amp);
    std::sort(sorted.begin(), sorted.end());
    wc_.amp_min = 0.1 * sorted.front();
    wc_.amp_max = 0.1 * sorted.back();
    wc_.display_min = 0.1 * sorted[sorted.size() / 20];
    wc_.display_max =
        std::max(0.1 * sorted[std::min(sorted.size() - 1, sorted.size() * 999 / 1000)], wc_.display_min);
  }
  if (wc_.pings.empty() && message != nullptr && message->empty())
    *message = "no sub-bottom traces in " + wc_.path;
  return !wc_.pings.empty();
}

/*--------------------------------------------------------------------*/
bool read_nav_file(const std::string &path, NavSeries &nav, std::string *message) {
  nav = NavSeries();
  FILE *fp = std::fopen(path.c_str(), "r");
  if (fp == nullptr) {
    if (message != nullptr)
      *message = "cannot open the navigation file " + path;
    return false;
  }
  std::vector<std::tuple<double, double, double>> fixes;
  char line[1024];
  while (std::fgets(line, sizeof(line), fp) != nullptr) {
    if (line[0] == '#' || (line[0] == '/' && line[1] == '/'))
      continue;
    for (char *c = line; *c != '\0'; c++)
      if (*c == ',' || *c == '\t' || *c == ';')
        *c = ' ';
    double time_d = NaN, lon = NaN, lat = NaN;
    int year, month, day, hour, minute, used = 0;
    double second;
    double v[9];
    if (std::sscanf(line, "%4d-%2d-%2dT%2d:%2d:%lf%*[Z ]%lf %lf", &year, &month, &day, &hour, &minute, &second, &lon,
                    &lat) == 8 ||
        std::sscanf(line, "%4d-%2d-%2dT%2d:%2d:%lf %lf %lf", &year, &month, &day, &hour, &minute, &second, &lon,
                    &lat) == 8) {
      /* ISO 8601 time (R2R navigation) */
      int time_i[7] = {year, month, day, hour, minute, (int)std::floor(second),
                       (int)std::lround(1.0e6 * (second - std::floor(second)))};
      if (time_i[6] >= 1000000) {
        time_i[5]++;
        time_i[6] -= 1000000;
      }
      mb_get_time(0, time_i, &time_d);
    }
    else if ((used = std::sscanf(line, "%lf %lf %lf %lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5],
                                 &v[6], &v[7], &v[8])) == 9 && v[0] >= 1930.0 && v[0] <= 3000.0 && v[1] >= 1.0 &&
             v[1] <= 12.0) {
      /* MB-System navigation: year month day hour minute second epoch-seconds lon lat ... */
      time_d = v[6];
      lon = v[7];
      lat = v[8];
    }
    else if (used >= 3) {
      /* epoch seconds, lon, lat */
      time_d = v[0];
      lon = v[1];
      lat = v[2];
    }
    if (std::isfinite(time_d) && std::isfinite(lon) && std::isfinite(lat) && std::fabs(lat) <= 90.0 &&
        std::fabs(lon) <= 360.0)
      fixes.emplace_back(time_d, lon, lat);
  }
  std::fclose(fp);
  std::stable_sort(fixes.begin(), fixes.end(),
                   [](const std::tuple<double, double, double> &a, const std::tuple<double, double, double> &b) {
                     return std::get<0>(a) < std::get<0>(b);
                   });
  for (const auto &f : fixes) {
    if (!nav.time_d.empty() && std::get<0>(f) <= nav.time_d.back())
      continue;  // one position per time
    nav.time_d.push_back(std::get<0>(f));
    nav.lon.push_back(std::get<1>(f));
    nav.lat.push_back(std::get<2>(f));
  }
  if (nav.size() < 2) {
    if (message != nullptr)
      *message = "no positions in the navigation file " + path;
    return false;
  }
  return true;
}

/*--------------------------------------------------------------------*/
bool is_ps3_file(const std::string &path) {
  std::string ext = std::filesystem::path(path).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return ext == ".ps3";
}

namespace {

/* little-endian integers of a PS3 trace header */
int32_t le32(const unsigned char *p) {
  return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}
int16_t le16(const unsigned char *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }

/* the SEG-Y fields of a PS3 trace header that the curtain uses (as Atlas PARASOUND files from RV Maria S.
   Merian in PANGAEA hold them) */
void ps3_header(const unsigned char *b, mb_segytraceheader_struct &h) {
  std::memset(&h, 0, sizeof(h));
  h.seq_num = le32(b);
  h.shot_num = le32(b + 8);
  h.src_depth = le32(b + 48);
  /* the two water depths of bytes 60-67 are left out: they jump from trace to trace and agree
     neither with each other nor with the SEG-Y export of the same line */
  h.elev_scalar = le16(b + 68);
  h.coord_scalar = le16(b + 70);
  h.src_long = le32(b + 72);
  h.src_lat = le32(b + 76);
  h.grp_long = le32(b + 80);
  h.grp_lat = le32(b + 84);
  h.coord_units = le16(b + 88);
  h.laga = le16(b + 104);
  h.lagb = le16(b + 106);
  h.delay_mils = le16(b + 108);
  h.nsamps = (unsigned short)le16(b + 114);
  h.si_micros = (unsigned short)le16(b + 116);
  h.year = le16(b + 156);
  h.day_of_yr = le16(b + 158);
  h.hour = le16(b + 160);
  h.min = le16(b + 162);
  h.sec = le16(b + 164);
  h.mils = le16(b + 166);
}

/* a PS3 sample: a compressed 16 bit word, big-endian, of a gain step k (bits 15-13), a sign (bit 12) and a
   12 bit mantissa m, worth (sign ? -1 : 1) * m * g[k] * 10/1024, the value the SEG-Y export (PS32SGY) of the
   same line gives. The format is not documented; this was found against the PS3 and SEG-Y files of two
   PARASOUND P70 lines (MSM98 envelope, MSM125 carrier: every sample within half a mantissa step), in which
   only steps 0 to 3 occur. Steps 4 to 7 give NaN. */
float ps3_sample(unsigned word) {
  static const double gain[4] = {1.0, 8.0, 64.0, 256.0};
  const unsigned step = (word >> 13) & 7u;
  if (step > 3)
    return std::numeric_limits<float>::quiet_NaN();
  const double v = (double)(word & 0xfffu) * gain[step] * (10.0 / 1024.0);
  return (float)((word & 0x1000u) != 0 ? -v : v);
}

}  // namespace

bool load_ps3(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
              SurveyPings &survey, const Progress &progress, std::string *message) {
  SubBottomBuilder builder(path, 0, options, value, wc, survey);
  if (!builder.init(message))
    return false;
  wc.channels = {"PS3 traces"};
  wc.sub_bottom_source = "PARASOUND PS3";
  FILE *fp = std::fopen(path.c_str(), "rb");
  if (fp == nullptr) {
    if (message != nullptr)
      *message = "cannot open " + path;
    return false;
  }
  std::error_code ec;
  const double file_size = (double)std::max<std::uintmax_t>(std::filesystem::file_size(path, ec), 1);
  /* the file is read twice: first to find whether any sample is negative (a carrier, whose envelope is
     then taken as for SEG-Y) and how many samples have a gain step without a known factor, then for the
     values; a trace cut short at the end of the file is left out */
  std::vector<unsigned char> raw;
  std::vector<float> samples;
  unsigned char b[MB_SEGY_TRACEHEADER_LENGTH];
  bool signed_samples = false;
  size_t unknown_steps = 0;
  for (int pass = 0; pass < 2; pass++) {
    std::rewind(fp);
    double bytes_read = 0.0;
    for (size_t t = 0; std::fread(b, 1, sizeof(b), fp) == sizeof(b); t++) {
      mb_segytraceheader_struct h;
      ps3_header(b, h);
      raw.resize(2 * (size_t)h.nsamps);
      if (std::fread(raw.data(), 1, raw.size(), fp) != raw.size())
        break;
      if (pass == 0) {
        for (size_t k = 0; k < raw.size(); k += 2) {
          const float v = ps3_sample((unsigned)(raw[k] << 8 | raw[k + 1]));  // big-endian (unlike the headers)
          if (std::isnan(v))
            unknown_steps++;
          else if (v < 0.0f)
            signed_samples = true;
        }
        continue;
      }
      bytes_read += sizeof(b) + raw.size();
      samples.resize(h.nsamps);
      for (size_t k = 0; k < samples.size(); k++) {
        const float v = ps3_sample((unsigned)(raw[2 * k] << 8 | raw[2 * k + 1]));
        samples[k] = std::isnan(v) ? 0.0f : v;
      }
      builder.add(h, samples.data(), h.nsamps, wc.value == SingleBeamValue::Envelope && signed_samples, 0.0);
      if (progress && (t & 63) == 0)
        progress((int)wc.pings.size(), std::min(1.0, bytes_read / file_size));
    }
  }
  if (unknown_steps > 0)
    std::fprintf(stderr,
                 "mbwcdview: %s: %zu samples with a PS3 gain step of 4 to 7, whose factor is not known, "
                 "were set to zero\n",
                 path.c_str(), unknown_steps);
  std::fclose(fp);
  return builder.finish(message);
}

/*--------------------------------------------------------------------*/
bool load_segy(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
               SurveyPings &survey, const Progress &progress, std::string *message) {
  SubBottomBuilder builder(path, MBF_SEGYSEGY, options, value, wc, survey);
  if (!builder.init(message))
    return false;

  std::vector<char> file(path.begin(), path.end());
  file.push_back('\0');
  std::error_code ec;
  const double file_size = (double)std::max<std::uintmax_t>(std::filesystem::file_size(path, ec), 1);

  /* the file is read twice: first to find whether its samples are an envelope already (none
     negative), then for the values, so that no more than one trace is held as read */
  bool signed_samples = false;
  size_t ntraces = 0;
  for (int pass = 0; pass < 2; pass++) {
    void *segyio = nullptr;
    mb_segyasciiheader_struct asciiheader;
    mb_segyfileheader_struct fileheader;
    int error = MB_ERROR_NO_ERROR;
    if (mb_segy_read_init(0, file.data(), &segyio, &asciiheader, &fileheader, &error) != MB_SUCCESS) {
      if (message != nullptr)
        *message = "cannot open the SEG-Y file " + path;
      if (segyio != nullptr)
        mb_segy_close(0, &segyio, &error);
      return false;
    }
    if (pass == 1)
      wc.amp.reserve((size_t)file_size / 2);
    double bytes_read = 3600.0;
    for (size_t t = 0;; t++) {
      mb_segytraceheader_struct h;
      float *samples = nullptr;
      error = MB_ERROR_NO_ERROR;
      if (mb_segy_read_trace(0, segyio, &h, &samples, &error) != MB_SUCCESS)
        break;
      bytes_read += 240.0 + 4.0 * h.nsamps;
      if (pass == 0) {
        ntraces++;
        for (int k = 0; k < h.nsamps && !signed_samples; k++)
          if (samples[k] < 0.0f)
            signed_samples = true;
        if (progress && (ntraces & 63) == 0)
          progress(0, 0.3 * std::min(1.0, bytes_read / file_size));
        continue;
      }
      builder.add(h, samples, h.nsamps, wc.value == SingleBeamValue::Envelope && signed_samples,
                  1.0e-6 * fileheader.sample_interval);
      if (progress && (t & 63) == 0)
        progress((int)wc.pings.size(), 0.3 + 0.7 * std::min(1.0, bytes_read / file_size));
    }
    mb_segy_close(0, &segyio, &error);
  }
  return builder.finish(message);
}

}  // namespace wcd
