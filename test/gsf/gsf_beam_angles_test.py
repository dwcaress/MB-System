#!/usr/bin/env python3

"""Test of the beam angles that MBIO reads from GSF (format 121) files.

GSF files give the side of a beam in different ways (gsf_beam_angles_synthetic.cc).
Raytracing them with mbprocess (SVPFILE) through the sound speed they were made
with has to return the soundings of the file, on the side they were on. The
angles refer to the sound speed the sonar used, which mbprocess corrects for.
"""

import math
import os
import shutil
import subprocess
import tempfile
import unittest

PINGS = 4
BEAMS = 11


class GsfBeamAnglesTest(unittest.TestCase):

  def setUp(self):
    self.writer = os.path.abspath('gsf_beam_angles_synthetic')
    utilities = os.path.abspath('../../src/utilities')
    self.mblist = os.path.join(utilities, 'mblist')
    self.mbset = os.path.join(utilities, 'mbset')
    self.mbprocess = os.path.join(utilities, 'mbprocess')
    for program in (self.writer, self.mblist, self.mbset, self.mbprocess):
      if not os.path.exists(program) and not os.path.exists(program + '.exe'):
        self.skipTest('%s not built' % program)
    self.dir = tempfile.mkdtemp()
    self.addCleanup(shutil.rmtree, self.dir)

  def soundings(self, path):
    """[[acrosstrack distance, depth (m)]] of all beams."""
    output = subprocess.check_output([self.mblist, '-F121', '-I' + path, '-MA', '-ODz'],
                                     stderr=subprocess.DEVNULL, cwd=self.dir).decode()
    return [[float(value) for value in line.split()] for line in output.splitlines()]

  def check(self, convention, *options, depth=20.0):
    path = os.path.join(self.dir, 'in.gsf')
    subprocess.check_call([self.writer, path, convention, *options])
    with open(os.path.join(self.dir, 'svp.txt'), 'w') as f:
      f.write('0.0 1500.0\n100.0 1500.0\n')
    for command in ([self.mbset, '-F121', '-Iin.gsf', '-PSVPFILE:svp.txt', '-POUTFILE:out.gsf'],
                    [self.mbprocess, '-F121', '-Iin.gsf']):
      subprocess.check_output(command, stderr=subprocess.STDOUT, cwd=self.dir)
    rows = self.soundings(os.path.join(self.dir, 'out.gsf'))
    self.assertEqual(PINGS * BEAMS, len(rows))
    for row, (across, bottom) in enumerate(rows):
      angle = 10.0 * (row % BEAMS - BEAMS // 2)
      self.assertAlmostEqual(depth * math.tan(math.radians(angle)), across, delta=0.03,
                             msg='ping %d beam %d' % (row // BEAMS, row % BEAMS))
      self.assertAlmostEqual(depth, bottom, delta=0.03,
                             msg='ping %d beam %d' % (row // BEAMS, row % BEAMS))

  def testStandard(self):
    self.check('standard')

  def testNegativePort(self):
    self.check('negativeport')

  def testPositivePort(self):
    self.check('positiveport')

  def testSonarOffsetInShallowWater(self):
    # starboard beams with negative acrosstrack distances stay to starboard
    for convention in ('standard', 'negativeport', 'positiveport'):
      with self.subTest(convention):
        self.check(convention, 'shallow', depth=2.0)


if __name__ == '__main__':
  unittest.main()
