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
#include <filesystem>
#include <limits>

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
  if (h.si_micros > 0 && std::fabs(h.si_secs - dt) <= 1.0e-3 * dt && h.soundspeed >= 1300.0 &&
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
bool load_segy(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
               SurveyPings &survey, const Progress &progress, std::string *message) {
  survey = SurveyPings();
  survey.format = MBF_SEGYSEGY;
  wc = WaterColumnFile();
  wc.path = path;
  wc.format = MBF_SEGYSEGY;
  wc.single_beam = wc.sub_bottom = true;
  wc.value = is_sub_bottom_value(value) ? value : SingleBeamValue::Envelope;
  wc.channels = {"SEG-Y traces"};
  wc.channel_frequency = {0.0};
  wc.channel_fm_pings = {0};

  if (!options.valid(message))
    return false;
  void *projection = nullptr;
  int error = MB_ERROR_NO_ERROR;
  if (options.coordinates != "auto" && options.coordinates != "arcsec" && options.coordinates != "degrees" &&
      options.coordinates != "dms") {
    std::vector<char> crs(options.coordinates.begin(), options.coordinates.end());
    crs.push_back('\0');
    mb_proj_init(0, crs.data(), &projection, &error);
  }

  std::vector<char> file(path.begin(), path.end());
  file.push_back('\0');
  std::error_code ec;
  const double file_size = (double)std::max<std::uintmax_t>(std::filesystem::file_size(path, ec), 1);

  double sound_speed_used = 0.0;

  /* the file is read twice: first to find whether its samples are an envelope already (none
     negative), then for the values, so that no more than one trace is held as read */
  bool signed_samples = false;
  size_t ntraces = 0;
  for (int pass = 0; pass < 2; pass++) {
    void *segyio = nullptr;
    mb_segyasciiheader_struct asciiheader;
    mb_segyfileheader_struct fileheader;
    if (mb_segy_read_init(0, file.data(), &segyio, &asciiheader, &fileheader, &error) != MB_SUCCESS) {
      if (message != nullptr)
        *message = "cannot open the SEG-Y file " + path;
      if (segyio != nullptr)
        mb_segy_close(0, &segyio, &error);
      if (projection != nullptr)
        mb_proj_free(0, &projection, &error);
      return false;
    }
    if (pass == 1)
      wc.amp.reserve((size_t)file_size / 2);
    std::vector<float> envelope;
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
      const std::vector<float> trace(samples, samples + h.nsamps);
      const double dt = 1.0e-6 * (h.si_micros > 0 ? h.si_micros : fileheader.sample_interval);
      if (!(dt > 0.0) || trace.empty())
        continue;
      double c = options.sound_speed > 0.0 ? options.sound_speed : file_sound_speed(h);
      if (!(c > 0.0))
        c = DEFAULT_SOUND_SPEED;
      sound_speed_used = c;

      const double elev = scalar_factor(h.elev_scalar);
      const double source_depth = elev * (double)h.src_depth;
      const double water_depth = elev * (double)h.src_wbd;
      const double delay = 0.001 * (double)h.delay_mils;

      int time_j[5] = {h.year, h.day_of_yr, 60 * h.hour + h.min, h.sec, 1000 * h.mils};
      int time_i[7];
      double time_d = 0.0;
      mb_get_itime(0, time_j, time_i);
      mb_get_time(0, time_i, &time_d);
      double lon, lat;
      trace_position(h, options, projection, lon, lat);

      WcPing ping;
      ping.time_d = time_d;
      ping.ping_number = (unsigned int)(t + 1);
      ping.swath = {0};
      ping.angle_across = {0.0};
      ping.angle_along = {0.0};
      ping.sample_interval = {dt};
      ping.soundspeed = {c};
      ping.start_sample = {(int)std::lround(delay / dt)};
      ping.nsamples = {(int)trace.size()};
      ping.detect_sample = {water_depth > source_depth ? 2.0 * (water_depth - source_depth) / (c * dt) : 0.0};
      ping.amp_offset = wc.amp.size();

      const bool envelope_given = !signed_samples;
      if (wc.value == SingleBeamValue::Envelope && !envelope_given)
        hilbert_envelope(trace, envelope);
      const std::vector<float> &values = wc.value == SingleBeamValue::Envelope && !envelope_given ? envelope : trace;
      for (const float v : values) {
        const double db = 20.0 * std::log10(std::max((double)std::fabs(v), FLOOR));
        wc.amp.push_back((int16_t)std::max(-32768.0, std::min(32767.0, std::round(10.0 * db))));
      }
      wc.range_max_m = std::max(wc.range_max_m, 0.5 * (ping.start_sample[0] + ping.nsamples[0]) * dt * c);
      wc.pings.push_back(std::move(ping));

      if (std::isfinite(lon) && std::isfinite(lat)) {
        wc.nav.time_d.push_back(time_d);
        wc.nav.lon.push_back(lon);
        wc.nav.lat.push_back(lat);
      }
      survey.time_d.push_back(time_d);
      survey.navlon.push_back(std::isfinite(lon) ? lon : 0.0);
      survey.navlat.push_back(std::isfinite(lat) ? lat : 0.0);
      survey.speed.push_back(0.0);
      survey.heading.push_back(NaN);
      survey.sensordepth.push_back(source_depth);
      survey.ping_number.push_back((unsigned int)(t + 1));
      survey.beamflag.push_back({(char)(water_depth > 0.0 ? MB_FLAG_NONE : MB_FLAG_NULL)});
      survey.bath.push_back({water_depth > 0.0 ? water_depth : 0.0});
      survey.bathacrosstrack.push_back({0.0});
      survey.detects.push_back({MB_DETECT_UNKNOWN});
      if (progress && (t & 63) == 0)
        progress((int)wc.pings.size(), 0.3 + 0.7 * std::min(1.0, bytes_read / file_size));
    }
    mb_segy_close(0, &segyio, &error);
  }
  survey.nav = wc.nav;
  wc.sound_speed = sound_speed_used;
  if (projection != nullptr)
    mb_proj_free(0, &projection, &error);

  /* value range, and the colour range of the 5 % and 99.9 % levels */
  if (!wc.amp.empty()) {
    std::vector<int16_t> sorted(wc.amp);
    std::sort(sorted.begin(), sorted.end());
    wc.amp_min = 0.1 * sorted.front();
    wc.amp_max = 0.1 * sorted.back();
    wc.display_min = 0.1 * sorted[sorted.size() / 20];
    wc.display_max = std::max(0.1 * sorted[std::min(sorted.size() - 1, sorted.size() * 999 / 1000)], wc.display_min);
  }
  if (wc.pings.empty() && message != nullptr && message->empty())
    *message = "no traces in " + path;
  return !wc.pings.empty();
}

}  // namespace wcd
