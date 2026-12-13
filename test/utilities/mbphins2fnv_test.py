#!/usr/bin/env python3

"""Tests for mbphins2fnv command line app.

The input files are synthetic PHINS binary frames written by the test.
"""

import math
import os
import struct
import subprocess
import tempfile
import unittest


def crc16_x25(data):
  crc = 0xffff
  for byte in data:
    crc ^= byte
    for _ in range(8):
      crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
  return crc ^ 0xffff


def bcd(value):
  return ((value // 10) << 4) | (value % 10)


def frame(seconds_of_day, heading=90.0, roll=2.0, pitch=-3.0, lat=59.5,
          lon=-5.25, altitude=-50.0, speed_north=3.0, speed_west=-4.0,
          heave=0.25, bad_crc=False):
  """One 84-byte frame; angles in degrees with the PHINS signs."""
  hh = int(seconds_of_day // 3600)
  mm = int(seconds_of_day % 3600 // 60)
  ss = int(seconds_of_day % 60)
  usec = int(round((seconds_of_day - math.floor(seconds_of_day)) * 1e6))
  body = bytes([0, 0, bcd(hh), bcd(mm), bcd(ss), bcd(usec // 10000),
                bcd(usec // 100 % 100), bcd(usec % 100)])
  body += struct.pack('>II', 5, 0x00300321)
  body += struct.pack('>3f', math.radians(heading), math.radians(roll),
                      math.radians(pitch))
  body += struct.pack('>2i', int(round(lat / 90.0 * 2**31)),
                      int(round(lon / 180.0 * 2**31)))
  body += struct.pack('>5f', altitude, speed_north, speed_west, 0.0, heave)
  body += struct.pack('>6f', 0.5, 0.5, 0.2, 0.01, 0.01, 0.01)
  crc = crc16_x25(body)
  if bad_crc:
    crc ^= 0x0101
  return b'$' + body + struct.pack('<H', crc) + b'#'


class Mbphins2fnvTest(unittest.TestCase):

  def setUp(self):
    self.cmd = os.path.abspath('../../src/utilities/mbphins2fnv')
    self.tmpdir = tempfile.TemporaryDirectory()

  def tearDown(self):
    self.tmpdir.cleanup()

  def convert(self, name, data, extra=()):
    path = os.path.join(self.tmpdir.name, name)
    with open(path, 'wb') as f:
      f.write(data)
    result = subprocess.run([self.cmd, '--input=' + path] + list(extra),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    records = []
    if os.path.exists(path + '.fnv'):
      with open(path + '.fnv') as f:
        records = [line.split('\t') for line in f if not line.startswith('#')]
    return result.returncode, result.stdout.decode(), records

  def testHelp(self):
    output = subprocess.run([self.cmd, '-H'], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT).stdout.decode()
    self.assertIn('Program mbphins2fnv', output)
    self.assertIn('usage:', output)
    self.assertIn('--date=yyyymmdd', output)

  def testNoInput(self):
    result = subprocess.run([self.cmd], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    self.assertNotEqual(0, result.returncode)
    self.assertIn('No input file', result.stdout.decode())

  def testValuesAndSigns(self):
    status, _, records = self.convert('20231008_101620.ph',
                                      frame(36970.95) + frame(36970.96))
    self.assertEqual(0, status)
    self.assertEqual(2, len(records))
    r = records[0]
    self.assertEqual('2023 10 08 10 16 10.950000', r[0])
    self.assertAlmostEqual(1696760170.95, float(r[1]), places=5)
    self.assertAlmostEqual(-5.25, float(r[2]), places=7)   # longitude
    self.assertAlmostEqual(59.5, float(r[3]), places=7)    # latitude
    self.assertAlmostEqual(90.0, float(r[4]), places=3)    # heading
    self.assertAlmostEqual(18.0, float(r[5]), places=3)    # 5 m/s in km/h
    self.assertAlmostEqual(50.0, float(r[6]), places=3)    # sensordepth
    self.assertAlmostEqual(-2.0, float(r[7]), places=3)    # roll negated
    self.assertAlmostEqual(3.0, float(r[8]), places=3)     # pitch negated
    self.assertAlmostEqual(0.25, float(r[9]), places=3)    # heave

  def testDateOption(self):
    _, _, records = self.convert('navigation.ph', frame(60.0),
                                 ['--date=2024/03/01'])
    self.assertEqual('2024 03 01 00 01 00.000000', records[0][0])

  def testNoDate(self):
    status, output, _ = self.convert('navigation.ph', frame(60.0))
    self.assertNotEqual(0, status)
    self.assertIn('--date', output)

  def testOrderSpikeDuplicateAndDamage(self):
    t0 = 1000.0
    data = frame(t0) + frame(t0 + 0.010)
    data += frame(t0 + 0.0195)            # logged before the next stamp
    data += frame(t0 + 0.019)             # out of order by 0.5 ms
    data += frame(t0 + 0.150)             # spike: wrong stamp, dropped
    data += frame(t0 + 0.030)
    data += b'\x00\x24\x23garbage'        # stray bytes, skipped
    data += frame(t0 + 0.040, bad_crc=True)  # damaged frame, dropped
    data += frame(t0 + 0.050) + frame(t0 + 0.050)  # duplicate, dropped
    data += frame(t0 + 0.060)
    status, output, records = self.convert('20200101_000000.ph', data, ['-V'])
    self.assertEqual(0, status)
    times = [round(float(r[1]) % 86400 - t0, 4) for r in records]
    self.assertEqual([0.0, 0.01, 0.019, 0.0195, 0.03, 0.05, 0.06], times)
    self.assertIn('1 frames dropped: time stamp more than 0.020 s later',
                  output)
    self.assertIn('1 frames dropped: same time stamp', output)
    self.assertIn('bytes outside valid frames skipped', output)

  def testMidnight(self):
    data = frame(86399.98) + frame(86399.99) + frame(0.0) + frame(0.01)
    _, _, records = self.convert('20231231_235959.ph', data)
    self.assertEqual(['2023 12 31 23 59 59.980000',
                      '2023 12 31 23 59 59.990000',
                      '2024 01 01 00 00 00.000000',
                      '2024 01 01 00 00 00.010000'], [r[0] for r in records])

  def testFileStartedBeforeMidnight(self):
    # file named just after midnight, first frame from the day before
    _, _, records = self.convert('20240101_000005.ph', frame(86395.0))
    self.assertEqual('2023 12 31 23 59 55.000000', records[0][0])


if __name__ == '__main__':
  unittest.main()
