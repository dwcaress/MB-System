#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests of the place of the seabed image samples of Kongsberg sonars (formats 56 to 59).

Every beam has a series of samples and the number of the sample at its sounding, the
center sample. The EM3002 and the sonars of formats 58 and 59 count the samples from 1,
the older sonars from 0. Here mbprocess makes the sidescan anew with pixels so small
that single samples can be told apart: the pixel at a sounding must hold the value of
the center sample.

The EM122 file (RV Meteor) and the EM120 file (RV Nathaniel B. Palmer) are cut out of
lines in 5,000 m and 2,900 m of water. The EM3002 line is synthetic.
"""

import os
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import em3002_backscatter_test as em3002

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
EM122 = os.path.join(TESTDATA, 'mb58', '0008_20111219_210356_METEOR_EM122.snipped.all')
EM120 = os.path.join(TESTDATA, 'mb56', 'nbp1403-filtered-em120.mb56')


def read_samples(path, format_id):
  """{beam: (center sample, samples in dB)} of every ping."""
  with open(path, 'rb') as f:
    data = f.read()
  pings = []
  counter = None
  i = 0
  while i + 8 < len(data):
    order = next(o for o in '<>' if struct.unpack_from(o + 'I', data, i)[0] < 100000)
    size = struct.unpack_from(order + 'I', data, i)[0]
    body = data[i + 4:i + 4 + size]
    i += 4 + size
    if chr(body[1]) != ('Y' if format_id == 58 else 'S'):
      continue
    first_beam = 0
    if struct.unpack_from(order + 'H', body, 12)[0] == counter:  # second head
      first_beam = em3002.NBEAMS
    else:
      pings.append({})
    counter = struct.unpack_from(order + 'H', body, 12)[0]
    nbeams = struct.unpack_from(order + 'H', body, 30)[0] if format_id == 58 else body[31]
    k = 32 + 6 * nbeams
    for n in range(nbeams):
      beam, _, count, center = struct.unpack_from(order + 'BbHH', body, 32 + 6 * n)
      if format_id == 58:
        beam = n
        values = [0.1 * v for v in struct.unpack_from('%s%dh' % (order, count), body, k)]
        k += 2 * count
      else:
        values = [0.5 * v for v in struct.unpack_from('%db' % count, body, k)]
        k += count
      pings[-1][first_beam + beam] = (center, values)
  return pings


class KongsbergSidescanTest(unittest.TestCase):

  def setUp(self):
    self.tmpdir = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmpdir.cleanup)
    self.utilities = os.path.abspath('../../src/utilities')

  def run_program(self, *args):
    return subprocess.run([os.path.join(self.utilities, args[0])] + list(args[1:]), cwd=self.tmpdir.name, check=True,
                          capture_output=True, text=True).stdout

  def check_soundings(self, path, format_id, pixel_size, count_from, nsoundings):
    """The pixels at the soundings near the nadir hold the center samples, counted from count_from."""
    edited = '-F%d' % (format_id + 1)  # the format that stores the sidescan
    self.run_program('mbcopy', '-F%d/%d' % (format_id, format_id + 1), '-I', path, '-O', 'line.all')
    self.run_program('mbset', edited, '-I', 'line.all', '-PSSRECALCMODE:1', '-PSSPIXELSIZE:%g' % pixel_size,
                     '-POUTFILE:sidescan.all')
    self.run_program('mbprocess', edited, '-I', 'line.all')
    soundings, sidescan = ([line.split() for line in
                            self.run_program('mblist', edited, '-I', 'sidescan.all', *options).splitlines()]
                           for options in (('-MA', '-ON#D'), ('-NA', '-ONdb')))
    pings = read_samples(path, format_id)
    numbers = sorted({row[0] for row in soundings}, key=int)
    self.assertEqual(len(numbers), len(pings))
    found = []
    for number, ping in zip(numbers, pings):
      pixels = {int(round(float(row[1]) / pixel_size)): float(row[2]) for row in sidescan if row[0] == number}
      for row in soundings:
        pixel = int(float(row[2]) / pixel_size)
        if row[0] == number and int(row[1]) in ping and abs(pixel) < 500:
          center, values = ping[int(row[1])]
          # or the pixel beside it, if the sounding lies at the edge of a pixel
          found.append(any(abs(pixels.get(k, 999) - values[center - count_from]) < 0.06
                           for k in (pixel - 1, pixel, pixel + 1)))
    self.assertEqual(len(found), nsoundings)
    # the others hold the mean of samples of two beams
    self.assertGreater(found.count(True), 0.85 * nsoundings)

  def testEm122(self):
    self.check_soundings(EM122, 58, 1.0, 1, 44)

  def testEm120(self):
    self.check_soundings(EM120, 56, 1.0, 0, 81)

  def testEm3002(self):
    path = os.path.join(self.tmpdir.name, 'em3002.mb56')
    em3002.write_line(path, step=1.0)
    self.check_soundings(path, 56, 0.01, 1, 180)

  def testEm1002(self):
    path = os.path.join(self.tmpdir.name, 'em1002.mb56')
    em3002.write_line(path, nheads=1, model=em3002.EM1002, step=1.0)
    self.check_soundings(path, 56, 0.01, 0, 90)


if __name__ == '__main__':
  unittest.main()
