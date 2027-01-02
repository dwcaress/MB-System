#!/usr/bin/env python3

"""Test of the angle correction of mbprocess with seafloor slopes in a ping
with two neighboring beams at the same distance across the track.

The input is one ping of a real file: EM304 data of the NOAA Ship Okeanos
Explorer, cruise EX2107 (public domain, NOAA NCEI), in 1,900 m of water. The good
beams 710 and 712 both lie 2207.55 m to starboard. The correction tables hold one
dB per degree, so that the corrected values tell the angle mbprocess has used.
"""

import os
import shutil
import subprocess
import tempfile
import unittest

INPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121',
                     '0107_20211101_081015_EX2107_MB_EM304.ping30.snipped.mb121')
LEVEL = 100  # dB, as a table value of zero means "no value"


class GsfSlopesTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.tmpdir = tempfile.TemporaryDirectory()
    cls.addClassCleanup(cls.tmpdir.cleanup)
    shutil.copy(INPUT, os.path.join(cls.tmpdir.name, 'line.mb121'))
    with open(os.path.join(cls.tmpdir.name, 'angles.txt'), 'w') as f:
      f.write('# table: 0\n# nping: 1\n# time:  2021/11/01 08:10:15.000000    1635754215.000000\n# nangles: 161\n')
      f.writelines('%d %d 1\n' % (angle, LEVEL + angle) for angle in range(-80, 81))
    options = ['-P%sCORR%s' % (data, option) for data in ('AMP', 'SS')
               for option in ('FILE:angles.txt', 'TYPE:0', 'SYMMETRY:0', 'ANGLE:0', 'SLOPE:1')]
    cls.run_program('mbset', '-F121', '-Iline.mb121', *options)
    cls.run_program('mbprocess', '-F121', '-Iline.mb121', '-P')

  @classmethod
  def run_program(cls, program, *options):
    return subprocess.check_output([os.path.abspath(os.path.join('../../src/utilities', program))] + list(options),
                                   cwd=cls.tmpdir.name, stderr=subprocess.STDOUT).decode()

  def angles(self, *options):
    """Number, distance across the track and angle in the correction of all good beams or samples."""
    before, after = ([line.split() for line in self.run_program('mblist', '-F121', '-I' + name, *options).splitlines()]
                     for name in ('line.mb121', 'linep.mb121'))
    self.assertEqual([row[:2] for row in before], [row[:2] for row in after])
    return [(int(a[0]), float(a[1]), float(a[2]) - float(b[2])) for a, b in zip(before, after)]

  def testBeams(self):
    angles = self.angles('-MA', '-O#DB')
    self.assertEqual(len(angles), 789)
    self.assertEqual([beam for beam, distance, _ in angles if distance == 2207.55], [710, 712])
    # the seafloor slopes by 5 degrees here: the two beams lie between the others
    for beam, distance, angle in angles:
      if 707 <= beam <= 714:
        self.assertTrue(43 <= angle <= 46, (beam, distance, angle))

  def testSidescan(self):
    angles = [a for a in self.angles('-NA', '-O#db') if 2195 < a[1] < 2212]
    self.assertGreater(len(angles), 10)
    for sample, distance, angle in angles:
      self.assertTrue(43 <= angle <= 46, (sample, distance, angle))


if __name__ == '__main__':
  unittest.main()
