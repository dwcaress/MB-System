#!/usr/bin/env python3

"""Tests for the R2Sonic formats 271 (MBF_R2SONICR) and 272 (MBF_R2SONICP).

The input files are synthetic R2Sonic BTH0 packets and MB-System MBS0, MBP0
and MBC0 packets written by the test (layouts in src/mbio/mbsys_r2sonic.h).
"""

import math
import os
import struct
import subprocess
import tempfile
import unittest

PING_TIME = 1696760170  # 2023-10-08 10:16:10 UTC
SOUND_SPEED = 1500.0
ANGLE_FIRST = -0.5
ANGLE_LAST = 0.5


def packet(name, body, stream_id=0):
  return struct.pack('>4sII', name, 12 + len(body), stream_id) + body


def section(name, body):
  return struct.pack('>2sH', name, 4 + len(body)) + body


def bth0(ping, ttimes, qualities, intensities, a2=False, nanoseconds=500000000):
  """BTH0 packet with H0, R0, A0 (or A2 only), I1 and Q0 sections."""
  points = len(ttimes)
  h0 = struct.pack('>12s12sIII', b'2026', b'101108', PING_TIME + ping, nanoseconds, ping)
  h0 += struct.pack('>9f', 0.4, SOUND_SPEED, 400000.0, 215.0, 4.0e-5,
                    math.radians(1.0), math.radians(0.5), 0.0, 0.0)
  h0 += struct.pack('>I7fIHH', 0, 30000.0, 43827.2, 250.0, 15.0, 21.0, 96.0, 0.0, 1, 0, points)
  scale = 1.0e-5
  r0 = struct.pack('>f', scale) + b''.join(struct.pack('>H', int(round(t / scale))) for t in ttimes)
  if points % 2:
    r0 += b'\0\0'
  if a2:
    angles = section(b'A2', struct.pack('>8f', ANGLE_FIRST, 0.01, 0, 0, 0, 0, 0, 0) + b'\0\0' * points)
  else:
    angles = section(b'A0', struct.pack('>8f', ANGLE_FIRST, ANGLE_LAST, -0.05, 0, 0, 0, 0, 0))
  i1 = struct.pack('>f', 1.0) + b''.join(struct.pack('>H', i) for i in intensities)
  if points % 2:
    i1 += b'\0\0'
  nibbles = list(qualities) + [0] * (8 * ((points + 7) // 8) - points)
  q0 = bytes((nibbles[i] << 4) | nibbles[i + 1] for i in range(0, len(nibbles), 2))
  body = section(b'H0', h0) + section(b'R0', r0) + angles + section(b'I1', i1) + section(b'Q0', q0)
  return packet(b'BTH0', body)


def mbs0(samples):
  body = struct.pack('>I', len(samples))
  for s in samples:
    body += struct.pack('>3d6f', *s)
  return packet(b'MBS0', body)


def mbp0(ping, time_d, lon, lat, beams):
  body = struct.pack('>Iddd7fI', ping, time_d, lon, lat, 5.0, 45.0, 10.0, 1.0, 2.0, 0.1, 1480.0, len(beams))
  for flag, depth, across, along in beams:
    body += struct.pack('>B3f', flag, depth, across, along)
  return packet(b'MBP0', body)


def mbc0(text):
  data = text.encode() + b'\0'
  data += b'\0' * (-len(data) % 4)
  return packet(b'MBC0', data)


# five beams: good magnitude detect, good phase detect, failed test, no
# detection, good magnitude detect
TTIMES = [0.2, 0.2, 0.2, 0.0, 0.2]
QUALITIES = [0x7, 0xB, 0x4, 0x0, 0x7]
INTENSITIES = [1000, 100, 10, 0, 1]


class R2SonicFormatTest(unittest.TestCase):

  def setUp(self):
    self.bin = os.path.abspath('../../src/utilities')
    self.tmpdir = tempfile.TemporaryDirectory()

  def tearDown(self):
    self.tmpdir.cleanup()

  def write(self, name, data):
    path = os.path.join(self.tmpdir.name, name)
    with open(path, 'wb') as f:
      f.write(data)
    return path

  def run_cmd(self, program, *args):
    result = subprocess.run([os.path.join(self.bin, program)] + list(args), stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, cwd=self.tmpdir.name)
    return result.returncode, result.stdout.decode(), result.stderr.decode()

  def beams(self, path, fmt):
    """Per beam (all beams): number, depth, acrosstrack, alongtrack, amplitude, flag."""
    _, out, _ = self.run_cmd('mblist', '-F%d' % fmt, '-I' + path, '-MA', '-Q', '-O#zDEBF', '-G,')
    rows = []
    for line in out.splitlines():
      fields = line.split(',')
      # mblist prints the beam flag as a signed char
      rows.append([int(fields[0])] + [float(f) for f in fields[1:5]] + [int(float(fields[5])) & 0xff])
    return rows

  def navigation(self, path, fmt, kind):
    """Longitude and latitude of the records of one kind."""
    _, out, _ = self.run_cmd('mbnavlist', '-F%d' % fmt, '-I' + path, '-K%d' % kind, '-OXY')
    return [[float(f) for f in line.split()] for line in out.splitlines()]

  def testFormatInfo(self):
    _, out, _ = self.run_cmd('mbformat', '-F271')
    self.assertIn('MBF_R2SONICR', out)
    _, out, _ = self.run_cmd('mbformat', '-F272')
    self.assertIn('MBF_R2SONICP', out)

  def testSuffixNeedsBth0(self):
    data = bth0(1, TTIMES, QUALITIES, INTENSITIES)
    for name in ('a.bath', 'a.r2sc'):
      path = self.write(name, data)
      _, out, _ = self.run_cmd('mbformat', '-I' + path, '-L')
      self.assertEqual(out.strip(), '271')
    path = self.write('b.bath', b'XXXX' + data)
    _, out, _ = self.run_cmd('mbformat', '-I' + path, '-L')
    self.assertNotEqual(out.strip(), '271')

  def testRawGeometryAndFlags(self):
    # a WCD0 packet, garbage and an A2-only ping are skipped
    data = (packet(b'WCD0', b'\1' * 40) + b'junk' + bth0(1, TTIMES, QUALITIES, INTENSITIES) +
            bth0(2, TTIMES, QUALITIES, INTENSITIES, a2=True) + bth0(3, TTIMES, QUALITIES, INTENSITIES))
    path = self.write('raw.bath', data)
    rows = self.beams(path, 271)
    self.assertEqual(len(rows), 10)
    range_m = 0.5 * SOUND_SPEED * 0.2
    for i, row in enumerate(rows[:5]):
      angle = ANGLE_FIRST + i * (ANGLE_LAST - ANGLE_FIRST) / 4
      if TTIMES[i] > 0.0:
        self.assertAlmostEqual(row[1], range_m * math.cos(angle), places=3)
        self.assertAlmostEqual(row[2], range_m * math.sin(angle), places=3)
      self.assertEqual(row[3], 0.0)  # alongtrack
    self.assertAlmostEqual(rows[0][4], 60.0, places=3)  # 20 log10(1000)
    self.assertEqual([row[5] for row in rows[:5]], [0, 0, 129, 1, 0])
    self.assertEqual(self.navigation(path, 271, 1), [[0.0, 0.0], [0.0, 0.0]])
    _, out, _ = self.run_cmd('mbinfo', '-F271', '-I' + path)
    self.assertIn('Number of Records:                           2', out)
    self.assertIn('Number of Good Beams:           6', out)
    self.assertIn('Number of Zero Beams:           2', out)
    self.assertIn('Number of Flagged Beams:        2', out)

  def testRawIsReadOnly(self):
    path = self.write('raw.bath', bth0(1, TTIMES, QUALITIES, INTENSITIES))
    self.run_cmd('mbcopy', '-F271/271', '-I' + path, '-Oout.bath')
    out = os.path.join(self.tmpdir.name, 'out.bath')
    self.assertTrue(not os.path.exists(out) or os.path.getsize(out) == 0)

  def testProcessedPacketsAndRoundTrip(self):
    samples = [(PING_TIME + 0.5 + 0.01 * k, 6.0 + 1e-6 * k, 59.0, 5.0, 45.0, 10.0, 1.0, 2.0, 0.1)
               for k in range(300)]
    processed = [(0, 110.0, -40.0, 0.5), (0, 111.0, -20.0, 0.5), (0x85, 112.0, 0.0, 0.5),
                 (1, 0.0, 0.0, 0.0), (0, 113.0, 40.0, 0.5)]
    data = (mbc0('synthetic comment') + mbs0(samples[:256]) + mbs0(samples[256:]) +
            mbp0(1, PING_TIME + 1.5, 6.25, 59.5, processed) + bth0(1, TTIMES, QUALITIES, INTENSITIES) +
            mbp0(2, PING_TIME + 2.5, 6.5, 59.75, processed) + bth0(2, TTIMES, QUALITIES, INTENSITIES))
    path = self.write('proc.mb272', data)

    # processed bathymetry, flags and navigation from the MBP0 packets
    rows = self.beams(path, 272)
    self.assertEqual(len(rows), 10)
    for row, beam in zip(rows[:5], processed):
      if beam[0] != 1:
        self.assertAlmostEqual(row[1], beam[1], places=3)
        self.assertAlmostEqual(row[2], beam[2], places=3)
      self.assertAlmostEqual(row[3], beam[3], places=3)
      self.assertEqual(row[5], beam[0])
    nav = self.navigation(path, 272, 1)
    self.assertEqual(len(nav), 2)
    self.assertAlmostEqual(nav[0][0], 6.25, places=6)
    self.assertAlmostEqual(nav[1][1], 59.75, places=6)

    # every sample of the MBS0 packets is read as asynchronous navigation
    nav = self.navigation(path, 272, 29)
    self.assertEqual(len(nav), 300)
    self.assertAlmostEqual(nav[0][0], 6.0, places=6)
    self.assertAlmostEqual(nav[299][0], 6.000299, places=6)

    # format 271 reads the vendor packets of a processed file
    rows = self.beams(path, 271)
    self.assertEqual(len(rows), 10)
    self.assertEqual(self.navigation(path, 271, 1)[0], [0.0, 0.0])

    # copying keeps every packet; mbcopy adds its own comments
    code, _, _ = self.run_cmd('mbcopy', '-F272/272', '-I' + path, '-Ocopy.mb272')
    self.assertEqual(code, 0)
    with open(os.path.join(self.tmpdir.name, 'copy.mb272'), 'rb') as f:
      copy = f.read()

    def packets(buf, skip_comments):
      out, off = [], 0
      while off + 12 <= len(buf):
        size = struct.unpack('>I', buf[off + 4:off + 8])[0]
        if not (skip_comments and buf[off:off + 4] == b'MBC0'):
          out.append(buf[off:off + size])
        off += size
      return out

    self.assertEqual(packets(copy, True), packets(data, True))
    self.assertIn(b'synthetic comment', copy)

  def testPreprocessMergesNavigation(self):
    self.write('pre.bath', bth0(1, TTIMES, QUALITIES, INTENSITIES) + bth0(2, TTIMES, QUALITIES, INTENSITIES))
    lines = []
    for k in range(5):
      t = PING_TIME + k
      lines.append('2023 10 08 10 16 %9.6f\t%.6f\t%.10f\t%.10f\t90.0\t3.6\t2.0\t0.0\t0.0\t0.0\n' %
                   (10 + k, t, 6.0 + 0.001 * k, 59.0, ))
    self.write('nav.fnv', ''.join(lines).encode())
    args = ['--input=pre.bath', '--format=271']
    for series in ('nav', 'sensordepth', 'heading', 'attitude'):
      args += ['--%s-file=nav.fnv' % series, '--%s-file-format=9' % series]
    code, _, err = self.run_cmd('mbpreprocess', *args)
    self.assertEqual(code, 0, err)
    path = os.path.join(self.tmpdir.name, 'pre.mb272')
    nav = self.navigation(path, 272, 1)
    self.assertEqual(len(nav), 2)
    self.assertAlmostEqual(nav[0][0], 6.0015, places=6)
    self.assertAlmostEqual(nav[1][0], 6.0025, places=6)
    rows = self.beams(path, 272)
    self.assertAlmostEqual(rows[2][1], 150.0 + 2.0, places=3)

  def merge_series(self, roll, pitch, platform=None):
    """Preprocess two pings of format 271 with a 10 Hz fnv series; returns the output path."""
    self.write('att.bath', bth0(1, TTIMES, QUALITIES, INTENSITIES) + bth0(2, TTIMES, QUALITIES, INTENSITIES))
    lines = []
    for k in range(41):
      t = PING_TIME + 0.05 + 0.1 * k
      lines.append('2023 10 08 10 16 %9.6f\t%.6f\t%.10f\t%.10f\t90.0\t3.6\t2.0\t%.1f\t%.1f\t0.0\n' %
                   (10.05 + 0.1 * k, t, 6.0 + 0.0001 * k, 59.0, roll, pitch))
    self.write('att.fnv', ''.join(lines).encode())
    args = ['--input=att.bath', '--format=271']
    for series in ('nav', 'sensordepth', 'heading', 'attitude'):
      args += ['--%s-file=att.fnv' % series, '--%s-file-format=9' % series]
    if platform is not None:
      args += ['--platform-file=' + platform, '--platform-target-sensor=1']
    code, _, err = self.run_cmd('mbpreprocess', *args)
    self.assertEqual(code, 0, err)
    return os.path.join(self.tmpdir.name, 'att.mb272')

  def assertRotatedBeams(self, rows, roll, pitch):
    # MB-System signs: starboard up roll turns the beams to starboard,
    # bow up pitch turns them forward
    range_m = 0.5 * SOUND_SPEED * 0.2
    r = math.radians(roll)
    p = math.radians(pitch)
    for i, row in enumerate(rows[:5]):
      if TTIMES[i] > 0.0:
        angle = ANGLE_FIRST + i * (ANGLE_LAST - ANGLE_FIRST) / 4 + r
        self.assertAlmostEqual(row[1], 2.0 + range_m * math.cos(angle) * math.cos(p), places=2)
        self.assertAlmostEqual(row[2], range_m * math.sin(angle), places=2)
        self.assertAlmostEqual(row[3], range_m * math.cos(angle) * math.sin(p), places=2)

  def testPreprocessAttitude(self):
    path = self.merge_series(10.0, 5.0)
    self.assertRotatedBeams(self.beams(path, 272), 10.0, 5.0)

  def testPreprocessKeepsSamplesOnce(self):
    # samples in the second before the first ping (time 1.5 s) and between the pings
    path = self.merge_series(0.0, 0.0)
    times = self.navigation(path, 272, 29)
    self.assertEqual(len(times), 20)
    rows = self.beams(path, 272)

    # preprocessing the output again uses its own samples and keeps each once
    os.rename(path, os.path.join(self.tmpdir.name, 'again.mb272'))
    code, _, err = self.run_cmd('mbpreprocess', '--input=again.mb272', '--format=272')
    self.assertEqual(code, 0, err)
    again = os.path.join(self.tmpdir.name, 'againr.mb272')
    self.assertEqual(self.navigation(again, 272, 29), times)
    for row, row_again in zip(rows, self.beams(again, 272)):
      self.assertAlmostEqual(row[1], row_again[1], places=3)
      self.assertAlmostEqual(row[2], row_again[2], places=3)

  def testPreprocessPlatformAngularOffset(self):
    # a roll offset of 2 degrees between the attitude sensor and the sonar,
    # applied once
    code, _, err = self.run_cmd(
        'mbmakeplatform', '--output=r2.plf', '--platform-type-auv', '--add-sensor-ins',
        '--sensor-capability-position', '--sensor-capability-heading', '--sensor-capability-rollpitch',
        '--sensor-offsets=0/0/0/0/0/0', '--sensor-source-position', '--sensor-source-depth',
        '--sensor-source-heading', '--sensor-source-rollpitch', '--sensor-source-heave', '--end-sensor',
        '--add-sensor-sonar-multibeam', '--sensor-capability-topography-multibeam',
        '--sensor-offsets=0/0/0/0/2.0/0', '--sensor-source-bathymetry', '--end-sensor')
    self.assertEqual(code, 0, err)
    path = self.merge_series(8.0, 0.0, platform='r2.plf')
    self.assertRotatedBeams(self.beams(path, 272), 10.0, 0.0)

  def testMbp0OfAnotherPingIsIgnored(self):
    processed = [(0, 110.0, -40.0, 0.5)] * 5
    data = mbp0(7, PING_TIME + 1.5, 6.25, 59.5, processed) + bth0(1, TTIMES, QUALITIES, INTENSITIES)
    rows = self.beams(self.write('other.mb272', data), 272)
    self.assertEqual(len(rows), 5)
    self.assertEqual(self.navigation(os.path.join(self.tmpdir.name, 'other.mb272'), 272, 1)[0], [0.0, 0.0])
    self.assertAlmostEqual(rows[0][1], 150.0 * math.cos(ANGLE_FIRST), places=3)


if __name__ == '__main__':
  unittest.main()
