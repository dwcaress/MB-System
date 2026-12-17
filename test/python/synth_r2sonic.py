#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  synth_r2sonic.py  8/12/2026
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
"""Synthetic R2Sonic files (format 271): a water column *.wc file of WCD0 packets and
*.bath files of BTH0 packets (layouts in src/mbio/mbsys_r2sonic.h)."""

import math
import os
import struct

PING0 = 100
TIME0 = 1696760170  # 2023-10-08 10:16:10 UTC
NANOSECONDS = 500000000
PERIOD = 0.4  # s between pings
SOUND_SPEED = 1500.0
SAMPLE_RATE = 10000.0
NBEAMS = 4
TOTAL_SAMPLES = 6
ANGLES = [-0.6, -0.2, 0.2, 0.6]  # rad, relative to the receive array
ROLL_INFO = -0.05  # A1 more info[0]: the roll, rad, positive port up
WC_NAME = "20231008_101625.wc"
BATH_NAME = "20231008_101620.bath"  # the survey file of WC_NAME
LATER_BATH_NAME = "20231008_101630.bath"  # starts after WC_NAME: not its survey file


def ping_time(ping):
  return TIME0 + (ping - PING0) * PERIOD + 1.0e-9 * NANOSECONDS


def magnitude(ping, beam, sample):
  return 100 * (beam + 1) * (sample + 1) + (ping - PING0)


def packet(name, body):
  return struct.pack(">4sII", name, 12 + len(body), 0) + body


def section(name, body):
  return struct.pack(">2sH", name, 4 + len(body)) + body


def h0(ping, beams):
  seconds = TIME0 + int(math.floor((ping - PING0) * PERIOD))
  nanoseconds = int(round((ping_time(ping) - seconds) * 1.0e9))
  body = struct.pack(">12s12sIII", b"2026", b"101108", seconds, nanoseconds, ping)
  body += struct.pack(">9f", PERIOD, SOUND_SPEED, 400000.0, 215.0, 4.0e-5, math.radians(1.0), math.radians(0.5),
                      0.0, 0.0)
  body += struct.pack(">I7fIHH", 0, 30000.0, SAMPLE_RATE, 250.0, 15.0, 21.0, 96.0, 0.0, 1, 0, beams)
  return section(b"H0", body)


def a1(beams=NBEAMS):
  return section(b"A1", struct.pack(">6f", ROLL_INFO, 0.045, 0, 0, 0, 0) +
                 struct.pack(">%df" % beams, *ANGLES[:beams]))


def m_section(ping, first_beam, beams, first_sample, samples, phase=True):
  """An M2 (magnitude and phase) or M1 (magnitude) section, values beam by beam."""
  body = struct.pack(">IfIIHHHHII", ping, 0.0, TOTAL_SAMPLES, first_sample, samples, NBEAMS, first_beam, beams, 0, 0)
  for b in range(first_beam, first_beam + beams):
    for k in range(first_sample, first_sample + samples):
      body += struct.pack(">Hh" if phase else ">H", *((magnitude(ping, b, k), -7) if phase else (magnitude(ping, b, k),)))
  if len(body) % 4:
    body += b"\0" * (4 - len(body) % 4)
  return section(b"M2" if phase else b"M1", body)


def wcd0(*sections):
  return packet(b"WCD0", b"".join(sections))


def bth0(ping, ttime=0.1):
  """BTH0 packet with H0, R0, A0, I1 and Q0 sections; all beams detected at ttime."""
  scale = 1.0e-5
  r0 = struct.pack(">f", scale) + b"".join(struct.pack(">H", int(round(ttime / scale))) for _ in range(NBEAMS))
  a0 = struct.pack(">8f", ANGLES[0], ANGLES[-1], ROLL_INFO, 0, 0, 0, 0, 0)
  i1 = struct.pack(">f", 1.0) + struct.pack(">%dH" % NBEAMS, *([1000] * NBEAMS))
  q0 = bytes([0x77] * (NBEAMS // 2)) + b"\0" * ((-(NBEAMS // 2)) % 4)
  body = h0(ping, NBEAMS) + section(b"R0", r0) + section(b"A0", a0) + section(b"I1", i1) + section(b"Q0", q0)
  return packet(b"BTH0", body)


# what the water column file holds
SKIPPED_FRAGMENT_PING = PING0 - 1  # M2 sections of a ping begun in an earlier file
MISSING = (2, 0)  # (first beam, first sample) of the missing section of ping PING0
NSAMPLES_LAST = 2  # samples of the last ping, cut by the end of the file


def write_wc(directory, name=WC_NAME):
  """Water column file: a fragment of an earlier ping, ping PING0 in M2 sections (one section
  missing) followed by its BTH0 packet, and ping PING0 + 1 in M1 sections, cut by the end of the
  file."""
  data = wcd0(m_section(SKIPPED_FRAGMENT_PING, 0, NBEAMS, 3, 3))
  data += wcd0(h0(PING0, NBEAMS), a1())
  for first_beam in (0, 2):
    for first_sample in (0, 3):
      if (first_beam, first_sample) != MISSING:
        data += wcd0(m_section(PING0, first_beam, 2, first_sample, 3))
  data += bth0(PING0)
  data += wcd0(h0(PING0 + 1, NBEAMS), a1(), m_section(PING0 + 1, 0, NBEAMS, 0, NSAMPLES_LAST, phase=False))
  path = os.path.join(directory, name)
  with open(path, "wb") as f:
    f.write(data)
  return path


def write_bath(directory, name, pings):
  path = os.path.join(directory, name)
  with open(path, "wb") as f:
    f.write(b"".join(bth0(p) for p in pings))
  return path
