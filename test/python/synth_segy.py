#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  synth_segy.py  29/11/2026
#
#    Copyright (c) 2026 by
#    Christian dos Santos Ferreira
#      MARUM
#      University of Bremen
#      Bremen Germany
#    David W. Caress (caress@mbari.org)
#      Monterey Bay Aquarium Research Institute
#      Moss Landing, California, USA
#    Dale N. Chayes
#      Center for Coastal and Ocean Mapping
#      University of New Hampshire
#      Durham, New Hampshire, USA
#
#    See README.md file for copying and redistribution conditions.
#--------------------------------------------------------------------
"""Synthetic sub-bottom profiler SEG-Y files (format 160) for the tests: signed traces of a
seafloor echo and a weaker reflector below it (cosine-modulated Gaussian pulses), written as
SEG-Y rev 1 big-endian IBM floating point or little-endian IEEE floating point, with the
positions in seconds of arc, decimal degrees or projected UTM coordinates. Values are
deterministic, so that the tests can recompute them."""

import math
import struct

NTRACES = 12
NSAMPS = 2000
DT_US = 50                 # sample interval (us)
DELAY_MS = 100             # delay recording time (ms)
SOURCE_DEPTH = 4.0         # m (elevation scalar -100)
SOUND_SPEED = 1500.0
T0 = (2024, 152, 10, 20, 30)  # year, day of year, hour, minute, second of the first trace
TRACE_DT = 2               # s between traces
LON0, LAT0 = 8.25, 54.5    # first position (degrees)
DLAT = 1.0e-4              # per trace (northward, about 11 m; decimal degrees with scalar -10000 hold it)
UTM_ZONE = 32              # the projected positions: UTM zone 32 north (EPSG:32632)
FREQUENCY = 3500.0         # Hz, pulse carrier
SIGMA = 0.0004             # s, pulse width (Gaussian standard deviation)
REFLECTOR_BELOW = 6.0      # m below the seafloor
REFLECTOR_RATIO = 0.1      # amplitude of the reflector against the seafloor echo


def water_depth(trace):
  """Depth (m below the surface) of the seafloor under a trace: a gentle slope."""
  return 120.0 + 0.5 * trace


def position(trace):
  return LON0, LAT0 + DLAT * trace


def echo_time(trace, depth):
  """Two-way time (s) from the source at SOURCE_DEPTH to a depth."""
  return 2.0 * (depth - SOURCE_DEPTH) / SOUND_SPEED


def samples(trace):
  """The signed samples of a trace."""
  out = []
  for k in range(NSAMPS):
    t = 0.001 * DELAY_MS + k * DT_US * 1.0e-6
    v = 0.0
    for depth, a in ((water_depth(trace), 1000.0), (water_depth(trace) + REFLECTOR_BELOW, 1000.0 * REFLECTOR_RATIO)):
      tau = t - echo_time(trace, depth)
      v += a * math.exp(-0.5 * (tau / SIGMA) ** 2) * math.cos(2.0 * math.pi * FREQUENCY * tau)
    out.append(v + 0.01 * math.sin(0.37 * k + trace))  # a little noise, so that no sample is zero
  return out


def ibm(value):
  """IBM System/360 single precision word of a float."""
  if value == 0.0:
    return 0
  sign = 0x80000000 if value < 0.0 else 0
  value = abs(value)
  exponent = 64
  while value >= 1.0:
    value /= 16.0
    exponent += 1
  while value < 1.0 / 16.0:
    value *= 16.0
    exponent -= 1
  fraction = int(round(value * (1 << 24)))
  if fraction >= 1 << 24:
    fraction >>= 4
    exponent += 1
  return sign | (exponent << 24) | fraction


def ibm_value(word):
  """The float of an IBM word, as a reader decodes it."""
  fraction = word & 0xffffff
  exponent = ((word >> 24) & 0x7f) - 64
  value = fraction * 16.0 ** exponent / float(1 << 24)
  return -value if word & 0x80000000 else value


def utm(lon, lat):
  """UTM zone 32 north easting and northing (m) of a position, WGS84 (Krueger series to 4th order)."""
  a, f = 6378137.0, 1.0 / 298.257223563
  k0, lon0 = 0.9996, math.radians(6.0 * UTM_ZONE - 183.0)
  n = f / (2.0 - f)
  big_a = a / (1.0 + n) * (1.0 + n * n / 4.0 + n ** 4 / 64.0)
  alpha = [n / 2.0 - 2.0 * n * n / 3.0 + 5.0 * n ** 3 / 16.0, 13.0 * n * n / 48.0 - 3.0 * n ** 3 / 5.0,
           61.0 * n ** 3 / 240.0]
  phi, lam = math.radians(lat), math.radians(lon) - lon0
  e = math.sqrt(f * (2.0 - f))
  t = math.sinh(math.atanh(math.sin(phi)) - e * math.atanh(e * math.sin(phi)))
  xi, eta = math.atan2(t, math.cos(lam)), math.atanh(math.sin(lam) / math.sqrt(1.0 + t * t))
  x, y = eta, xi
  for j, al in enumerate(alpha, start=1):
    x += al * math.cos(2 * j * xi) * math.sinh(2 * j * eta)
    y += al * math.sin(2 * j * xi) * math.cosh(2 * j * eta)
  return 500000.0 + k0 * big_a * x, k0 * big_a * y


def write(path, little=False, sample_format=1, coordinates="arcsec", claimed_units=None, trace_dt=TRACE_DT,
          water_depth_below_source=False, source_depth=True, positions=True):
  """A SEG-Y file of NTRACES traces. sample_format 1 (IBM float) or 5 (IEEE float); coordinates
  "arcsec" (units 2, scalar -100), "degrees" (units 3, scalar -10000) or "utm" (units 1, scalar
  -100, UTM zone 32 north); claimed_units replaces the coordinate units written (a vendor error); trace_dt
  the seconds between the traces' times (0: all the same); water_depth_below_source writes the water depth
  below the source (as PARASOUND and TOPAS exports do); source_depth False writes none; positions False
  writes zero coordinates (as Knudsen SEG-Y files)."""
  e = "<" if little else ">"
  text = bytearray(b" " * 3200)
  text[0:30] = b"C 1 SYNTHETIC SUB-BOTTOM LINE "
  fh = bytearray(400)
  struct.pack_into(e + "hhhhhh", fh, 12, 1, 0, DT_US, DT_US, NSAMPS, NSAMPS)
  struct.pack_into(e + "h", fh, 24, sample_format)
  struct.pack_into(e + "h", fh, 54, 1)          # metres
  struct.pack_into(e + "H", fh, 300, 0x0100)    # rev 1
  struct.pack_into(e + "h", fh, 302, 1)         # fixed length traces
  out = bytearray(text + fh)
  for t in range(NTRACES):
    lon, lat = position(t)
    if coordinates == "arcsec":
      units, scalar, x, y = 2, -100, round(lon * 360000.0), round(lat * 360000.0)
    elif coordinates == "degrees":
      units, scalar, x, y = 3, -10000, round(lon * 10000.0), round(lat * 10000.0)
    else:
      easting, northing = utm(lon, lat)
      units, scalar, x, y = 1, -100, round(easting * 100.0), round(northing * 100.0)
    th = bytearray(240)
    struct.pack_into(e + "iiii", th, 0, t + 1, t + 1, 500 + t, 1)
    struct.pack_into(e + "i", th, 48, round(SOURCE_DEPTH * 100.0) if source_depth else 0)
    wd = water_depth(t) - (SOURCE_DEPTH if water_depth_below_source else 0.0)
    struct.pack_into(e + "i", th, 60, round(wd * 100.0))
    struct.pack_into(e + "hh", th, 68, -100, scalar)
    struct.pack_into(e + "iiii", th, 72, *((x, y, x, y) if positions else (0, 0, 0, 0)))
    struct.pack_into(e + "h", th, 88, units if claimed_units is None else claimed_units)
    struct.pack_into(e + "h", th, 108, DELAY_MS)
    struct.pack_into(e + "HH", th, 114, NSAMPS, DT_US)
    year, day, hour, minute, second = T0
    second += t * trace_dt
    struct.pack_into(e + "hhhhh", th, 156, year, day, hour, minute + second // 60, second % 60)
    out += th
    for v in samples(t):
      if sample_format == 1:
        out += struct.pack(e + "I", ibm(v))
      else:
        out += struct.pack(e + "f", v)
  with open(path, "wb") as f:
    f.write(out)
  return path


def stored(trace, sample_format=1):
  """The samples of a trace as a reader gets them from the file (IBM rounding, or float32)."""
  if sample_format == 1:
    return [ibm_value(ibm(v)) for v in samples(trace)]
  return [struct.unpack("f", struct.pack("f", v))[0] for v in samples(trace)]


PS3_GAIN = (1, 8, 64, 256)  # factors of the gain steps 0-3 of PS3 samples
PS3_SCALE = 10.0 / 1024.0  # a PS3 mantissa step at gain step 0, in the units of the SEG-Y export


def ps3_word(value):
  """A PS3 sample word: gain step k (bits 15-13, the smallest whose mantissa fits), sign (bit 12), 12 bit
  mantissa m, worth (sign ? -1 : 1) * m * PS3_GAIN[k] * PS3_SCALE."""
  for k, g in enumerate(PS3_GAIN):
    m = round(abs(value) / (g * PS3_SCALE))
    if m <= 0xFFF:
      return k << 13 | (0x1000 if value < 0 and m > 0 else 0) | m
  return 3 << 13 | (0x1000 if value < 0 else 0) | 0xFFF


def ps3_value(word):
  """The value of a PS3 sample word with a gain step of 0 to 3."""
  v = (word & 0xFFF) * PS3_GAIN[word >> 13] * PS3_SCALE
  return -v if word & 0x1000 else v


def ps3_samples(trace, carrier, scale):
  """The samples written to a PS3 file: scale times the signed samples (carrier) or their magnitudes."""
  return [scale * (v if carrier else abs(v)) for v in samples(trace)]


def write_ps3(path, carrier=False, scale=4.0, unknown_steps=0):
  """An Atlas PARASOUND *.ps3 file of the traces: SEG-Y trace headers without the file headers, little-endian,
  each followed by 16 bit sample words, big-endian (ps3_word: gain steps 0 to 3 with scale 4), of scale times
  the samples (carrier) or their magnitudes, with no source depth, positions in seconds of arc (units 0, scalar
  -10); unknown_steps of the first trace's first samples get gain step 5, whose factor is not known."""
  out = bytearray()
  for t in range(NTRACES):
    lon, lat = position(t)
    th = bytearray(240)
    struct.pack_into("<ii", th, 0, t + 1, 1)
    struct.pack_into("<ii", th, 60, round(water_depth(t) * 10.0), round(water_depth(t) * 9.0))  # not used
    struct.pack_into("<hh", th, 68, -10, -10)
    struct.pack_into("<iiii", th, 72, round(lon * 36000.0), round(lat * 36000.0), round(lon * 36000.0),
                     round(lat * 36000.0))
    struct.pack_into("<h", th, 108, DELAY_MS)
    struct.pack_into("<HH", th, 114, NSAMPS, DT_US)
    year, day, hour, minute, second = T0
    second += t * TRACE_DT
    struct.pack_into("<hhhhh", th, 156, year, day, hour, minute + second // 60, second % 60)
    out += th
    for k, v in enumerate(ps3_samples(t, carrier, scale)):
      out += struct.pack(">H", 5 << 13 | 7 if t == 0 and k < unknown_steps else ps3_word(v))
  with open(path, "wb") as f:
    f.write(out)
  return path


def ps3_stored(trace, carrier=False, scale=4.0):
  """The samples of a trace as the PS3 file holds them (gain steps 0 to 3)."""
  return [ps3_value(ps3_word(v)) for v in ps3_samples(trace, carrier, scale)]


def trace_time(trace):
  """Seconds since 1970 of a trace (T0 and TRACE_DT)."""
  import calendar
  year, day, hour, minute, second = T0
  return calendar.timegm((year, 1, 1, 0, 0, 0)) + (day - 1) * 86400 + hour * 3600 + minute * 60 + second + trace * TRACE_DT


def write_nav(path, kind):
  """A navigation file of the line's positions, one fix every TRACE_DT / 2 seconds (off the traces' times) from
  before the first trace to
  after the last: kind "r2r" (ISO 8601 time, lon, lat, quality ..., tab separated, // comments), "mbsystem" (year
  month day hour minute second epoch-seconds lon lat heading speed) or "epoch" (epoch-seconds lon lat)."""
  import time as _time
  lines = ["// Datetime [UTC], Longitude [deg], Latitude [deg]"] if kind == "r2r" else []
  for k in range(-2, 2 * NTRACES + 2):
    t = trace_time(0) + 0.5 * TRACE_DT * (k + 0.3)  # between the traces' times, so that positions are interpolated
    lon, lat = LON0, LAT0 + DLAT * 0.5 * (k + 0.3)
    g = _time.gmtime(t)
    if kind == "r2r":
      lines.append("%04d-%02d-%02dT%02d:%02d:%05.2fZ\t%.8f\t%.8f\t2\t12\t0.7\t1.5" % (
          g.tm_year, g.tm_mon, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec + t % 1, lon, lat))
    elif kind == "mbsystem":
      lines.append("%04d %02d %02d %02d %02d %09.6f %.6f %.9f %.9f 0.0 0.0" % (
          g.tm_year, g.tm_mon, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec + t % 1, t, lon, lat))
    else:
      lines.append("%.3f %.9f %.9f" % (t, lon, lat))
  with open(path, "w") as f:
    f.write("\n".join(lines) + "\n")
  return path
