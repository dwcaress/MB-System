#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  synth_jsf.py  29/11/2026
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
"""Synthetic EdgeTech *.jsf files (MBIO format 132) of sub-bottom profiler pings for the tests:
sonar data messages (type 80, subsystem 0) as EdgeTech's JSF Data File Description (rev 1.20)
and MBIO's mbr_edgjstar.c lay them out: a 16 byte message header, the 240 byte trace header and
the samples, little-endian, each ping followed by NMEA messages (type 2002) with GGA and VTG sentences,
which MBIO does not parse (they returned the ping before them again). The samples are an envelope (data format 0, unsigned 16 bit) or
analytic I and Q pairs (format 1), scaled by 2^-weightingFactor; the scene is a seafloor echo
below a towed or vehicle-mounted sonar. Values are deterministic, so that the tests can recompute
them."""

import math
import struct

NPINGS = 8
NSAMPS = 1500
SAMPLE_INTERVAL_NS = 46875     # 21.333 kHz, not a whole number of microseconds
SOUND_SPEED = 1500.0           # MBIO's sound speed for these files
SONAR_DEPTH = 12.5             # m below the surface
ALTITUDE0 = 30.0               # m above the seafloor, first ping
DALTITUDE = 0.25               # m per ping
WEIGHTING = 3                  # samples are value * 2^WEIGHTING
YEAR, DAY = 2025, 200
T0_MS = (14 * 3600 + 5 * 60 + 7) * 1000 + 250  # milliseconds today of the first ping
PING_DT_MS = 500
LON0, LAT0 = -70.6, 41.5       # first position (degrees)
DLON = 2.0e-5                  # per ping
HEADING = 92.5                 # degrees
SIGMA = 4.0                    # samples, echo width


def altitude(ping):
  return ALTITUDE0 + DALTITUDE * ping


def echo_sample(ping):
  """Fractional sample of the seafloor echo (two-way time from the sonar)."""
  return 2.0 * altitude(ping) / SOUND_SPEED / (SAMPLE_INTERVAL_NS * 1e-9)


def envelope(ping, k):
  """The envelope of sample k (in the units after the weighting is taken off)."""
  return 2.0 + 3000.0 * math.exp(-0.5 * ((k - echo_sample(ping)) / SIGMA) ** 2) + 0.5 * math.sin(0.3 * k + ping)


def position(ping):
  return LON0 + DLON * ping, LAT0


def write(path, data_format=0):
  """NPINGS sub-bottom pings; data_format 0 (envelope) or 1 (analytic: I = envelope cos, Q = envelope sin)."""
  out = bytearray()
  for p in range(NPINGS):
    lon, lat = position(p)
    h = bytearray(240)
    ms = T0_MS + p * PING_DT_MS
    struct.pack_into("<i", h, 0, 0)                       # ping time (protocol 8 on), not used
    struct.pack_into("<II", h, 4, 0, 1000 + p)             # start depth (samples), ping number
    struct.pack_into("<h", h, 28, 1)                       # trace id code
    struct.pack_into("<h", h, 34, data_format)
    struct.pack_into("<ii", h, 80, round(lon * 600000.0), round(lat * 600000.0))  # minutes of arc * 10000
    struct.pack_into("<h", h, 88, 2)                       # coordinate units: lat/lon
    struct.pack_into("<HI", h, 114, NSAMPS, SAMPLE_INTERVAL_NS)
    struct.pack_into("<i", h, 136, round(SONAR_DEPTH * 1000.0))
    struct.pack_into("<i", h, 144, round(altitude(p) * 1000.0))
    struct.pack_into("<f", h, 148, SOUND_SPEED)
    second = ms // 1000
    struct.pack_into("<hhhhhhh", h, 156, YEAR, DAY, second // 3600, (second // 60) % 60, second % 60, 3, WEIGHTING)
    struct.pack_into("<h", h, 172, round(HEADING * 100.0))
    struct.pack_into("<I", h, 200, ms)
    samples = bytearray()
    for k in range(NSAMPS):
      v = envelope(p, k) * 2 ** WEIGHTING
      if data_format == 0:
        samples += struct.pack("<H", min(65535, round(v)))
      else:
        phase = 0.7 * k
        samples += struct.pack("<hh", round(v * math.cos(phase) / 4.0), round(v * math.sin(phase) / 4.0))
    message = struct.pack("<HBBHBBBBHI", 0x1601, 10, 0, 80, 0, 0, 0, 0, 0, len(h) + len(samples))
    out += message + h + samples
    for sentence in (b"$GPGGA,140508.00,4130.0000,N,07036.0000,W,1,10,0.9,2.0,M,-33.0,M,,*6B",
                     b"$GPVTG,92.5,T,,M,6.4,N,11.9,K,A*2C"):
      body = struct.pack("<iii", ms // 1000, ms % 1000, 0) + sentence
      out += struct.pack("<HBBHBBBBHI", 0x1601, 10, 0, 2002, 0, 100, 0, 0, 0, len(body)) + body
  with open(path, "wb") as f:
    f.write(out)
  return path


def stored_envelope(ping, k, data_format=0):
  """The envelope MBIO gives for sample k: the stored integers without the weighting."""
  v = envelope(ping, k) * 2 ** WEIGHTING
  if data_format == 0:
    return min(65535, round(v)) / 2 ** WEIGHTING
  phase = 0.7 * k
  i, q = round(v * math.cos(phase) / 4.0), round(v * math.sin(phase) / 4.0)
  return math.sqrt(i * i + q * q) / 2 ** WEIGHTING
