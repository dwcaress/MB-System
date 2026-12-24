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

  def soundings(self, name):
    """[[acrosstrack distance, alongtrack distance, depth (m)]] of all beams."""
    output = subprocess.check_output([self.mblist, '-F121', '-I' + name, '-MA', '-ODEz'],
                                     stderr=subprocess.DEVNULL, cwd=self.dir).decode()
    rows = [[float(value) for value in line.split()] for line in output.splitlines()]
    self.assertEqual(PINGS * BEAMS, len(rows))
    return rows

  def recalculate(self, convention, *options):
    """Writes a file and returns its soundings as mbprocess recalculates them."""
    subprocess.check_call([self.writer, os.path.join(self.dir, 'in.gsf'), convention, *options])
    with open(os.path.join(self.dir, 'svp.txt'), 'w') as f:
      f.write('0.0 1500.0\n100.0 1500.0\n')
    for command in ([self.mbset, '-F121', '-Iin.gsf', '-PSVPFILE:svp.txt', '-POUTFILE:out.gsf'],
                    [self.mbprocess, '-F121', '-Iin.gsf']):
      subprocess.check_output(command, stderr=subprocess.STDOUT, cwd=self.dir)
    return self.soundings('out.gsf')

  def check(self, convention, *options, depth=20.0):
    for row, (across, along, bottom) in enumerate(self.recalculate(convention, *options)):
      angle = 10.0 * (row % BEAMS - BEAMS // 2)
      self.assertAlmostEqual(depth * math.tan(math.radians(angle)), across, delta=0.03,
                             msg='ping %d beam %d' % (row // BEAMS, row % BEAMS))
      self.assertAlmostEqual(0.0, along, delta=0.03,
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

  def testSoundSpeedOfOtherSonars(self):
    # one sonar for each kind of record in which GSF files store the sound speed at the sonar
    sonars = {'EM12': 103, 'ELAC Bottomchart MkII': 117, 'EM3002': 129, 'EM3002 (raw)': 145,
              'EM710': 133, 'KMALL': 156, 'Reson 8125': 125, 'SeaBat 7125': 138,
              'SeaBat T-Series': 155, 'GeoSwath Plus': 136, 'Klein 5410 BSS': 137, 'Delta T': 150}
    for name, sonar_id in sonars.items():
      with self.subTest(name):
        self.check('standard', str(sonar_id))

  def testRollingShip(self):
    # the ship rolls and turns on between the ping and its echoes
    self.check('positiveport', 'rolling')

  def testTiltedSonar(self):
    # pitch, steering of the transmit beam and angular offsets of the sonar
    recalculated = self.recalculate('positiveport', 'tilted')
    stored = self.soundings('in.gsf')
    self.assertGreater(max(abs(along) for _, along, _ in stored), 5.0)
    for row in range(PINGS * BEAMS):
      for name, expected, value in zip(('across', 'along', 'depth'), stored[row], recalculated[row]):
        self.assertAlmostEqual(expected, value, delta=0.03,
                               msg='ping %d beam %d %s' % (row // BEAMS, row % BEAMS, name))


if __name__ == '__main__':
  unittest.main()
