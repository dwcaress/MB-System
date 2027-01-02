#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests of the place of the seabed image samples of Kongsberg sonars (formats 56 to 59).

Every beam has a series of samples and the number of the sample at its sounding, the
center sample. The EM3002 and the sonars of formats 58 and 59 count the samples from 1,
the older sonars from 0. Here mbprocess makes the sidescan anew with pixels so small
that single samples can be told apart: the pixel at a sounding must hold the value of
the center sample. The samples between two soundings of formats 58 and 59 must lie where
their travel times put them, and as far ahead of or behind the ship as these soundings.

The EM122 file (RV Meteor) and the EM120 file (RV Nathaniel B. Palmer) are cut out of
lines in 5,000 m and 2,900 m of water. The EM3002 line is synthetic.
"""

import math
import os
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import em3002_backscatter_test as em3002

MISSING = 127  # the level of a sample without a value
TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
EM122 = os.path.join(TESTDATA, 'mb58', '0008_20111219_210356_METEOR_EM122.snipped.all')
EM120 = os.path.join(TESTDATA, 'mb56', 'nbp1403-filtered-em120.mb56')


def read_records(path):
  """(byte order, record without its length) of every record of a Kongsberg file."""
  with open(path, 'rb') as f:
    data = f.read()
  i = 0
  while i + 8 < len(data):
    order = next(o for o in '<>' if struct.unpack_from(o + 'I', data, i)[0] < 100000)
    size = struct.unpack_from(order + 'I', data, i)[0]
    yield order, data[i + 4:i + 4 + size]
    i += 4 + size


def read_samples(path, format_id):
  """{beam: (center sample, samples in dB)} of every ping."""
  pings = []
  counter = None
  for order, body in read_records(path):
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


def write_places(path, output, pings, every):
  """Write a copy of a file of format 58 in which the level of each sample tells its place.

  The level is the distance from the track, 0.1 dB for 4 m. It follows from the travel time of
  the sample and the distances of the soundings at both sides, {beam: distance} of every ping.
  With every = 2 only every second sample is kept and the sample rate is halved: the sample
  rate of an EM712 can be lower than that of its soundings.
  """
  times = {}
  for order, body in read_records(path):
    if chr(body[1]) == 'N':
      nsectors, nbeams = struct.unpack_from(order + 'HH', body, 18)
      times[body[12:16]] = [struct.unpack_from(order + 'f', body, 32 + 24 * nsectors + 16 * n + 8)[0]
                            for n in range(nbeams)]
  pings = iter(pings)
  with open(output, 'wb') as f:
    for order, body in read_records(path):
      if chr(body[1]) == 'Y':
        distance = next(pings)
        time = times[body[12:16]]
        rate = struct.unpack_from(order + 'f', body, 16)[0]
        nbeams = struct.unpack_from(order + 'H', body, 30)[0]
        header = bytearray(body[:32 + 6 * nbeams])
        struct.pack_into(order + 'f', header, 16, rate / every)
        levels = []
        for n in range(nbeams):
          direction, _, count, center = struct.unpack_from(order + 'bBHH', body, 32 + 6 * n)
          numbers = range((center - 1) % every - (center - 1), count - (center - 1), every)  # 0 is the center sample
          struct.pack_into(order + 'HH', header, 34 + 6 * n, len(numbers), (center - 1) // every + 1)
          for number in numbers:
            levels.append(MISSING)
            side = (number > 0) - (number < 0)
            if n in distance and side == 0:
              levels[-1] = round(distance[n] / 4)
            elif n in distance and n + side in distance:
              nsamples = (time[n + side] - time[n]) * rate * direction * side  # up to the next sounding
              if nsamples >= max(3, abs(number)):
                levels[-1] = round((distance[n] + (distance[n + side] - distance[n]) * abs(number) / nsamples) / 4)
        body = bytes(header) + struct.pack('%s%dh' % (order, len(levels)), *levels) + body[-4:]
      f.write(struct.pack(order + 'I', len(body)) + body)


def write_rejected(path, output, rejected):
  """Write a copy of a file of format 58 in which soundings are rejected, the beams of every ping."""
  rejected = iter(rejected)
  with open(output, 'wb') as f:
    for order, body in read_records(path):
      if chr(body[1]) == 'X':
        body = bytearray(body)
        for beam in next(rejected):
          body[53 + 20 * beam] = 128  # flagged out by the real time data cleaning
      f.write(struct.pack(order + 'I', len(body)) + body)


class KongsbergSidescanTest(unittest.TestCase):

  def setUp(self):
    self.tmpdir = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmpdir.cleanup)
    self.utilities = os.path.abspath('../../src/utilities')

  def run_program(self, *args):
    return subprocess.run([os.path.join(self.utilities, args[0])] + list(args[1:]), cwd=self.tmpdir.name, check=True,
                          capture_output=True, text=True).stdout

  def list_pings(self, *args):
    """The numbers that mblist lists, one list of rows for every ping."""
    pings = {}
    for line in self.run_program('mblist', *args).splitlines():
      row = line.split()
      pings.setdefault(int(row[0]), []).append([float(value) for value in row[1:]])
    return [pings[number] for number in sorted(pings)]

  def make_sidescan(self, path, format_id, pixel_size):
    """Make the sidescan anew, and list the soundings (beam, distance) and the pixels (distance, dB)."""
    edited = '-F%d' % (format_id + 1)  # the format that stores the sidescan
    self.run_program('mbcopy', '-F%d/%d' % (format_id, format_id + 1), '-I', path, '-O', 'line.all')
    self.run_program('mbset', edited, '-I', 'line.all', '-PSSRECALCMODE:1', '-PSSPIXELSIZE:%g' % pixel_size,
                     '-POUTFILE:sidescan.all')
    self.run_program('mbprocess', edited, '-I', 'line.all')
    return (self.list_pings(edited, '-I', 'sidescan.all', '-MA', '-ON#D'),
            self.list_pings(edited, '-I', 'sidescan.all', '-NA', '-ONdb'))

  def check_soundings(self, path, format_id, pixel_size, count_from, nsoundings, share=0.85):
    """The pixels at the soundings near the nadir hold the center samples, counted from count_from."""
    soundings, sidescan = self.make_sidescan(path, format_id, pixel_size)
    samples = read_samples(path, format_id)
    self.assertEqual(len(soundings), len(samples))
    found = []
    for ping_soundings, ping_sidescan, ping_samples in zip(soundings, sidescan, samples):
      pixels = {int(round(distance / pixel_size)): level for distance, level in ping_sidescan}
      for beam, distance in ping_soundings:
        pixel = int(distance / pixel_size)
        if beam in ping_samples and abs(pixel) < 500:
          center, values = ping_samples[beam]
          # or the pixel beside it, if the sounding lies at the edge of a pixel
          found.append(any(abs(pixels.get(k, 999) - values[center - count_from]) < 0.06
                           for k in (pixel - 1, pixel, pixel + 1)))
    self.assertEqual(len(found), nsoundings)
    # the others hold the mean of samples of two beams
    self.assertGreater(found.count(True), share * nsoundings)

  def check_places(self, every):
    """The pixels hold the samples that belong there, up to 4 km from the track."""
    pixel_size = 4.0
    soundings = [{int(beam): distance for beam, distance in ping}
                 for ping in self.list_pings('-F58', '-I', EM122, '-MA', '-ON#D')]
    path = os.path.join(self.tmpdir.name, 'places.all')
    write_places(EM122, path, soundings, every)
    # a pixel reaches from its distance outwards
    errors = [abs(distance + math.copysign(0.5 * pixel_size, distance) - 40.0 * level)
              for ping in self.make_sidescan(path, 58, pixel_size)[1] for distance, level in ping]
    self.assertGreater(len(errors), 1400)
    self.assertGreater(sum(error < 1.5 * pixel_size for error in errors), 0.995 * len(errors))

  def testEm122(self):
    self.check_soundings(EM122, 58, 1.0, 1, 44, share=0.95)

  def testEm122Places(self):
    self.check_places(1)

  def testEm122LowerSampleRate(self):
    self.check_places(2)

  def testEm122Rejected(self):
    """Near the nadir, too, no sample reaches the place of the next sounding if that one is rejected."""
    soundings = self.list_pings('-F58', '-I', EM122, '-MA', '-ON#D')
    path = os.path.join(self.tmpdir.name, 'rejected.all')
    for start, end in ((50, math.inf), (-math.inf, -50), (-200, 200)):  # a swath that ends there, or a gap
      rejected = [{int(beam): distance for beam, distance in ping if start < distance < end} for ping in soundings]
      write_rejected(EM122, path, rejected)
      sidescan = self.list_pings('-F58', '-I', path, '-NA', '-ONdb')
      self.assertEqual(len(sidescan), len(rejected))
      for ping_rejected, ping_sidescan in zip(rejected, sidescan):
        first, last = min(ping_rejected.values()), max(ping_rejected.values())
        self.assertEqual([distance for distance, _ in ping_sidescan if first < distance < last], [])

  def testEm122Alongtrack(self):
    """The sidescan lies beside the soundings, here up to 490 m behind the ship."""
    self.make_sidescan(EM122, 58, 8.0)  # line.all is the copy of mbcopy
    for name in ('line.all', 'sidescan.all'):
      soundings = self.list_pings('-F59', '-I', name, '-MA', '-ONDE')
      sidescan = self.list_pings('-F59', '-I', name, '-NA', '-ONdeb')
      self.assertEqual(len(soundings), len(sidescan))
      errors = []
      for ping_soundings, ping_sidescan in zip(soundings, sidescan):
        for distance, alongtrack, _ in ping_sidescan[::10]:
          sounding = min(ping_soundings, key=lambda row: abs(row[0] - distance))
          errors.append(abs(alongtrack - sounding[1]))
      self.assertGreater(len(errors), 250)
      self.assertLess(max(errors), 100.0, name)  # there are steps of 70 m between the sectors
    # passed on by mbprocess without making it anew
    self.run_program('mbset', '-F59', '-I', 'sidescan.all', '-PSSRECALCMODE:0', '-POUTFILE:passed_on.all')
    self.run_program('mbprocess', '-F59', '-I', 'sidescan.all')
    self.assertEqual(self.list_pings('-F59', '-I', 'passed_on.all', '-NA', '-ONdeb'), sidescan)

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
