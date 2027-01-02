#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests of the backscatter level state and level reduction of EM3002 data (formats 56 and 57).

A synthetic line over a flat seafloor (Kongsberg EM datagram format 850-160692: I, P, D, f and S
datagrams) with one or two sonar heads. The heads have their own sampling rate, frequency and
absorption, and every beam's seabed image samples hold one known level. Over a flat seafloor the
sonar's flat-seafloor gain is right, so level reduction must return the seabed image level, plus
the sonar's angle model where that is removed.
"""

import math
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

EM3002 = 3020
EM1002 = 1002
DATE = 20260102
DEPTH = 20.0       # m below the sonar heads
SOUNDSPEED = 1500.0
BSN, BSO, CROSSOVER = -10, -20, 10.0
PULSE = 150        # us
NBEAMS = 60        # per head
NPINGS = 6
MISSING = 20       # beam without a sounding, in the first head
# serial number, sampling rate (Hz), frequency (Hz), absorption (dB/km), tilt (deg, positive to starboard)
HEADS = ((478, 13956.0, 293000, 72.0, -35.0), (480, 14621.0, 307000, 74.0, 35.0))


def datagram(kind, model, ping, serial, msec, body):
  data = struct.pack('<BBHIIHH', 2, ord(kind), model, DATE, msec, ping, serial) + body
  if len(data) % 2 == 0:  # the spare byte that gives the datagram an even length
    data += b'\0'
  return struct.pack('<I', len(data) + 3) + data + struct.pack('<BH', 3, sum(data[1:]) & 0xFFFF)


def beam_angle(head, beam):
  """Angle from the vertical, positive to starboard."""
  return HEADS[head][4] - 40.0 + 80.0 * beam / (NBEAMS - 1)


def level(head, beam):
  return -30.0 + 0.5 * ((beam + 7 * head) % 25)


def angle_model(angle):
  """Lambert's law flattening and normal incidence correction of the sonar, to be added back."""
  c = math.cos(math.radians(angle))
  ratio = (1.0 / c - 1.0) / (1.0 / math.cos(math.radians(CROSSOVER)) - 1.0)
  normal = (BSN - BSO) * (1.0 - math.sqrt(ratio)) if ratio < 1.0 else 0.0
  return 20.0 * math.log10(c) + normal


def write_line(path, nheads=2, model=EM3002, incomplete=None, broken=None, count=65000, step=0.0):
  """Format 56 file.

  incomplete: index of a ping whose last head lacks its seabed image datagram
  broken: index of a ping whose first head has an impossible beam count in its f datagram
  step: difference between neighboring seabed image samples of a beam (dB)
  """
  out = datagram('I', model, 1, HEADS[0][0], 0,
                 struct.pack('<H', HEADS[1][0] if nheads == 2 else 0) + b'WLZ=0.00,S1Z=0.00,S2Z=0.00,')
  for p in range(-1, NPINGS + 1):
    msec = 3600000 + 1000 * p
    out += datagram('P', model, p + 2, HEADS[0][0], msec,
                    struct.pack('<iiHHHHBB', int(53.0 * 2e7) + 100 * p, int(-5.0 * 1e7), 0, 200, 0, 0, 1, 0))
    if not 0 <= p < NPINGS:
      continue
    for h in range(nheads):
      serial, rate, freq, absorption, _ = HEADS[h]
      beams = [b for b in range(NBEAMS) if (h, b) != (0, MISSING)]
      depth = struct.pack('<HHHBBBBH', 0, int(10 * SOUNDSPEED), 100, NBEAMS, len(beams), 1, 1, int(rate))
      nraw = count if p == broken and h == 0 else len(beams)
      raw = struct.pack('<HHIiHHHH', 1, nraw, int(100 * rate), 0, int(10 * SOUNDSPEED), NBEAMS, 0, 0)
      raw += struct.pack('<hHIIIHBB', 0, 0, PULSE, 0, freq, 667, 0, 0)
      image = struct.pack('<HHHHHbbHBB', int(100 * absorption), PULSE, int(round(2 * DEPTH * rate / SOUNDSPEED)),
                          0, 0, BSN, BSO, 15, int(10 * CROSSOVER), len(beams))
      samples = b''
      for b in beams:
        a = beam_angle(h, b)
        x = DEPTH * math.tan(math.radians(a))
        r = DEPTH / math.cos(math.radians(a))
        depth += struct.pack('<hhhhHHBBbB', int(round(100 * DEPTH)), int(round(100 * x)), 0,
                             int(round(100 * (90 - abs(a)))), 9000 if x > 0 else 27000,
                             int(round(4 * r * rate / SOUNDSPEED)) & 0xFFFF, 10, 10, int(2 * level(h, b)), b + 1)
        raw += struct.pack('<hHBBBBhH', int(round(-100 * (a - HEADS[h][4]))),
                           int(round(8 * r * rate / SOUNDSPEED)) & 0xFFFF, 0, 0, 10, 10, b, 0)
        n = 3 + b % 2
        image += struct.pack('<BbHH', b, 1, n, 1)
        samples += struct.pack('<%db' % n, *[int(2 * (level(h, b) + step * k)) for k in range(n)])
      out += datagram('D', model, p + 1, serial, msec, depth + b'\0')
      out += datagram('f', model, p + 1, serial, msec, raw)
      if not (p == incomplete and h == nheads - 1):
        out += datagram('S', model, p + 1, serial, msec, image + samples)
  with open(path, 'wb') as f:
    f.write(out)


def write_table(path):
  """Beam pattern table: 3 dB at every angle of both heads."""
  with open(path, 'w') as f:
    f.write('# key_mode: 0\n# dangle: 1.000000\n# min_count: 1\n# bslevel: 1 0 1\n# nkeys: 2\n')
    for h in range(2):
      f.write('# key: %d %.1f %.6f\n' % (h, HEADS[h][2], 1e-6 * PULSE))
      for angle in range(-50, 51):
        f.write('%.3f 3.0 100\n' % angle)


class Em3002BackscatterTest(unittest.TestCase):

  def setUp(self):
    self.tmp = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmp.cleanup)
    self.bin = os.path.abspath('../../src/utilities')

  def path(self, name):
    return os.path.join(self.tmp.name, name)

  def run_program(self, *args):
    return subprocess.run([os.path.join(self.bin, args[0])] + list(args[1:]), cwd=self.tmp.name, check=True,
                          capture_output=True, text=True).stdout

  def radiometry(self, name, fmt):
    """mblist -D6 rows per ping: lists of 22 values per beam."""
    rows = [[float(v) for v in line.split('\t')]
            for line in self.run_program('mblist', '-I', self.path(name), '-F%d' % fmt, '-D6').splitlines()]
    pings = []
    for row in rows:
      if row[1] == 0:
        pings.append([])
      pings[-1].append(row)
    return pings

  def sidescan(self, name):
    """Ping, acrosstrack distance and value of the sidescan pixels."""
    return [[float(v) for v in line.split()]
            for line in self.run_program('mblist', '-I', name, '-F57', '-NA', '-ONDb').splitlines()]

  def process(self, name, *parameters):
    self.run_program('mbset', '-F57', '-I', name, *['-P' + p for p in parameters])
    self.run_program('mbprocess', '-F57', '-I', name)

  def check_values(self, pings, nheads):
    self.assertEqual(len(pings), NPINGS)
    for ping in pings:
      self.assertEqual(len(ping), nheads * NBEAMS)
      for row in ping:
        h, b = divmod(int(row[1]), NBEAMS)
        _, _, freq, absorption, tilt = HEADS[h]
        # source level, receiver sensitivity, range loss; the sidescan also flat area and angle model
        self.assertEqual((row[5], row[6]), (7, 31))
        self.assertEqual((row[14], row[15], row[16]), (BSN, BSO, CROSSOVER))
        self.assertAlmostEqual(row[18], DEPTH, delta=0.06)  # one range sample is 5 cm
        self.assertEqual(row[21], SOUNDSPEED)
        for i in (11, 12, 13, 17):  # source level, receiver sensitivity, gain, calibration offset
          self.assertTrue(math.isnan(row[i]))
        if (h, b) == (0, MISSING):
          self.assertEqual(row[7], -1)
          for i in (8, 9, 10, 19, 20):
            self.assertTrue(math.isnan(row[i]))
          continue
        self.assertEqual((row[7], row[8], row[9], row[10]), (h, freq, 1e-6 * PULSE, absorption))
        self.assertAlmostEqual(row[19], level(h, b), places=2)
        self.assertAlmostEqual(row[20], tilt - beam_angle(h, b), delta=0.011)

  def testTwoHeads(self):
    write_line(self.path('line.mb56'))
    self.check_values(self.radiometry('line.mb56', 56), 2)
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    self.check_values(self.radiometry('line.mb57', 57), 2)
    info = self.run_program('mbinfo', '-F57', '-I', 'line.mb57', '--backscatter')
    self.assertIn('Applied to sidescan       (%d pings):  source level, receiver sensitivity, range loss, '
                  'flat-seafloor area, angle model\n' % NPINGS, info)
    self.assertIn('Transmit sectors per ping (max):             2', info)

  def testOneHead(self):
    write_line(self.path('line.mb56'), nheads=1)
    self.check_values(self.radiometry('line.mb56', 56), 1)

  def testLevelReduction(self):
    for lambert in (0, 1):
      name = 'line%d.mb57' % lambert
      write_line(self.path('line.mb56'))
      self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', name)
      self.process(name, 'BSLEVELMODE:1', 'BSLEVELLAMBERT:%d' % lambert)
      processed = 'line%dp.mb57' % lambert
      pings = self.radiometry(processed, 57)
      self.assertEqual(len(pings), NPINGS)
      for ping in pings:
        for row in ping:
          self.assertEqual((row[5], row[6]), (71, 71))  # true-seafloor area in place of the flat one
          h, b = divmod(int(row[1]), NBEAMS)
          if (h, b) != (0, MISSING):
            expected = level(h, b) + lambert * angle_model(beam_angle(h, b))
            # 0.25 dB: amplitudes are stored in steps of 0.5 dB; near nadir the angle model is steep
            self.assertAlmostEqual(row[4], expected, delta=0.35 if abs(beam_angle(h, b)) > 12 else 1.0)

      before = self.sidescan(name)
      after = self.sidescan(processed)
      self.assertEqual(len(after), len(before))
      self.assertGreater(len(after), 100 * NPINGS)
      for old, new in zip(before, after):
        self.assertEqual(new[:2], old[:2])
        angle = math.degrees(math.atan2(abs(new[1]), DEPTH))
        self.assertAlmostEqual(new[2] - old[2], lambert * angle_model(angle), delta=0.05 if angle > 12 else 0.5)

      # the recorded state keeps a second run from reducing the values again (the sidescan
      # would be, as it is reduced in place; beam amplitudes come from the seabed image samples)
      self.process(processed, 'BSLEVELMODE:1', 'BSLEVELLAMBERT:%d' % lambert)
      again = self.radiometry('line%dpp.mb57' % lambert, 57)
      self.assertEqual([[row[4:7] for row in ping] for ping in again], [[row[4:7] for row in ping] for ping in pings])
      self.assertEqual(self.sidescan('line%dpp.mb57' % lambert), after)

  def testSidescanRecalculatedAfterReduction(self):
    """Sidescan made anew from the seabed image samples is reduced, whatever was done to the one before."""
    write_line(self.path('line.mb56'))
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    write_table(self.path('table.bsp'))
    levels = ('BSLEVELMODE:1', 'BSLEVELLAMBERT:1')
    for state, parameters in ((71, levels), (327, levels + ('BSPATTERNMODE:1', 'BSPATTERNFILE:table.bsp'))):
      once, twice = 'once%d' % state, 'twice%d' % state
      for name in (once, twice):
        shutil.copy(self.path('line.mb57'), self.path(name + '.mb57'))
      self.process(once + '.mb57', 'SSRECALCMODE:1', *parameters)
      self.process(twice + '.mb57', *parameters)
      self.process(twice + 'p.mb57', 'SSRECALCMODE:1', *parameters)
      expected = self.sidescan(once + 'p.mb57')
      self.assertGreater(len(expected), 100 * NPINGS)
      self.assertEqual(self.sidescan(twice + 'pp.mb57'), expected)
      first, second = ([[row[4:7] for row in ping] for ping in self.radiometry(twice + end, 57)]
                       for end in ('p.mb57', 'pp.mb57'))
      self.assertEqual(second, first)
      self.assertEqual({tuple(row[1:]) for ping in second for row in ping}, {(state, state)})

  def testKongsbergFormatKeepsSpareValues(self):
    """Format 56 output holds no MB-System states: the spare values of the f datagram stay 0."""
    write_line(self.path('line.mb56'))
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    self.process('line.mb57', 'BSLEVELMODE:1')
    self.run_program('mbcopy', '-F57/56', '-I', 'linep.mb57', '-O', 'out.mb56')

    def spares(name):
      with open(self.path(name), 'rb') as f:
        data = f.read()
      found = []
      i = 0
      while i + 8 < len(data):
        order = next(o for o in '<>' if struct.unpack_from(o + 'I', data, i)[0] < 100000)
        size = struct.unpack_from(order + 'I', data, i)[0]
        if data[i + 5] == ord('f'):
          found.append(struct.unpack_from(order + 'HH', data, i + 4 + 32))
        i += 4 + size
      return found

    self.assertEqual(spares('linep.mb57'), [(71, 71)] * (2 * NPINGS))
    self.assertEqual(spares('out.mb56'), [(0, 0)] * (2 * NPINGS))

  def testIncompletePing(self):
    """A ping with a head that lacks its seabed image has no known level and is not reduced."""
    write_line(self.path('line.mb56'), incomplete=2)
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    before = self.radiometry('line.mb57', 57)
    self.assertEqual([ping[0][5:7] for ping in before], [[7, 31] if p != 2 else [128, 128] for p in range(NPINGS)])
    self.process('line.mb57', 'BSLEVELMODE:1', 'BSLEVELLAMBERT:1')
    after = self.radiometry('linep.mb57', 57)
    self.assertEqual([ping[0][5:7] for ping in after], [[71, 71] if p != 2 else [128, 128] for p in range(NPINGS)])
    for p in range(NPINGS):
      same = [row[4] for row in after[p]] == [row[4] for row in before[p]]
      self.assertEqual(same, p == 2)

  def testNoBeamPatternForUnknownLevel(self):
    """A beam pattern table is not subtracted from values of unknown level, in any run."""
    write_line(self.path('line.mb56'), incomplete=2)
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    write_table(self.path('table.bsp'))
    parameters = ('BSLEVELMODE:1', 'BSLEVELLAMBERT:1', 'BSPATTERNMODE:1', 'BSPATTERNFILE:table.bsp')
    before = self.radiometry('line.mb57', 57)
    self.process('line.mb57', *parameters)
    after = self.radiometry('linep.mb57', 57)
    self.assertEqual([ping[0][5:7] for ping in after], [[327, 327] if p != 2 else [128, 128] for p in range(NPINGS)])
    self.assertEqual([row[4] for row in after[2]], [row[4] for row in before[2]])
    beam = NBEAMS // 4
    self.assertAlmostEqual(after[0][beam][4], level(0, beam) + angle_model(beam_angle(0, beam)) - 3.0, delta=0.35)

  def testBeamPatternBeforeReduction(self):
    """Amplitudes taken from the seabed image samples lose an earlier beam pattern correction, and get it again."""
    write_line(self.path('line.mb56'))
    write_table(self.path('table.bsp'))
    levels = ('BSLEVELMODE:1', 'BSLEVELLAMBERT:1')
    pattern = ('BSPATTERNMODE:1', 'BSPATTERNFILE:table.bsp')
    for name in ('once', 'twice', 'level'):
      self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', name + '.mb57')
    self.process('once.mb57', *(levels + pattern))
    for name in ('twice', 'level'):
      self.process(name + '.mb57', *pattern)
    self.process('twicep.mb57', *(levels + pattern))
    self.process('levelp.mb57', *levels)
    once, twice, level_only = (self.radiometry(name, 57) for name in ('oncep.mb57', 'twicepp.mb57', 'levelpp.mb57'))
    self.assertEqual([[row[4:7] for row in ping] for ping in twice], [[row[4:7] for row in ping] for ping in once])
    for a, b in zip(self.sidescan('twicepp.mb57'), self.sidescan('oncep.mb57')):
      self.assertAlmostEqual(a[2], b[2], delta=0.02)
    # without the table in the second run the amplitudes are not marked as corrected with it, the sidescan is
    self.assertEqual({tuple(row[5:7]) for ping in level_only for row in ping}, {(71, 327)})

  def testBrokenRawRangeRecord(self):
    """An f datagram with an impossible beam count leaves the level of its ping unknown."""
    write_line(self.path('line.mb56'), broken=3)
    self.run_program('mbcopy', '-F56/57', '-I', 'line.mb56', '-O', 'line.mb57')
    write_line(self.path('good.mb56'))
    self.run_program('mbcopy', '-F56/57', '-I', 'good.mb56', '-O', 'good.mb57')
    self.assertLess(os.path.getsize(self.path('line.mb57')), os.path.getsize(self.path('good.mb57')))
    for name, fmt in (('line.mb56', 56), ('line.mb57', 57)):
      pings = self.radiometry(name, fmt)
      self.assertEqual([ping[0][5:7] for ping in pings], [[7, 31] if p != 3 else [128, 128] for p in range(NPINGS)])
      for row in pings[3]:
        self.assertEqual(row[7], -1)
        self.assertTrue(math.isnan(row[20]))

  def testOtherSonars(self):
    """The seabed image header can have other definitions for the EM1002, so no level is reported."""
    write_line(self.path('line.mb56'), nheads=1, model=EM1002)
    info = self.run_program('mbinfo', '-F56', '-I', 'line.mb56', '--backscatter')
    self.assertIn('Number of Records:', info)
    self.assertIn('Level information not available for this format', info)


if __name__ == '__main__':
  unittest.main()
