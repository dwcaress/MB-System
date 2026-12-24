#!/usr/bin/env python3

"""Test of the soundings of Kongsberg sonars in GSF (format 121) files.

The files are small parts of public GSF files that Qimera wrote from the data of
the NOAA ship Okeanos Explorer (cruises EX1703 and EX2107): two pings of an EM302
at 2900 m and one ping of an EM304 at 2100 m water depth, the attitude records of
their time (every fifth sample) and the sound speed profile, without the
intensity series.
"""

import os
import shutil
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121')
EM302 = '0156_20170314_153843_EX1703_MB-EM302.snipped.mb121'
EM304 = '0107_20211101_081015_EX2107_MB_EM304.snipped.mb121'


class GsfKongsbergTest(unittest.TestCase):

  def setUp(self):
    utilities = os.path.abspath('../../src/utilities')
    self.mblist = os.path.join(utilities, 'mblist')
    self.mbset = os.path.join(utilities, 'mbset')
    self.mbsvplist = os.path.join(utilities, 'mbsvplist')
    self.mbprocess = os.path.join(utilities, 'mbprocess')
    for program in (self.mblist, self.mbset, self.mbsvplist, self.mbprocess):
      if not os.path.exists(program) and not os.path.exists(program + '.exe'):
        self.skipTest('%s not built' % program)
    self.dir = tempfile.mkdtemp()
    self.addCleanup(shutil.rmtree, self.dir)

  def run_program(self, *command):
    return subprocess.check_output(command, stderr=subprocess.DEVNULL, cwd=self.dir).decode()

  def soundings(self, name):
    """{(ping, beam): (acrosstrack distance, alongtrack distance, depth) (m)} of the good beams."""
    output = self.run_program(self.mblist, '-F121', '-I' + name, '-MA', '-ON#DEz')
    rows = [line.split() for line in output.splitlines()]
    return {(int(row[0]), int(row[1])): [float(value) for value in row[2:]] for row in rows}

  def testSoundSpeedAtTheSonar(self):
    # the beam angles belong to the sound speed that the sonar logged with every ping
    for name, sound_speeds in ((EM302, [1539.1, 1539.1]), (EM304, [1538.5])):
      with self.subTest(name):
        output = self.run_program(self.mbsvplist, '-F121', '-S', '-I' + os.path.join(TESTDATA, name))
        self.assertEqual(sound_speeds, [round(float(line.split()[1]), 1) for line in output.splitlines()])

  def testRecalculatedSoundings(self):
    # The beam angles are relative to the sonar, while the ship rolls by up to 5 degrees
    # and turns by up to 2.5 degrees between a ping and its echoes. With the sound speed
    # profile of the file mbprocess has to return the soundings of the file. Their
    # distances refer to a point on the ship, the recalculated ones to the sonar. Draft
    # and position of the sonar (starboard, forward) are those in the files.
    for name, draft, sonar, beams, tolerances in ((EM302, 2.38, (1.82, 6.15), 723, (13.0, 13.0, 5.0)),
                                                  (EM304, 5.00, (1.81, 6.17), 800, (3.0, 3.0, 1.5))):
      with self.subTest(name):
        shutil.copy(os.path.join(TESTDATA, name), self.dir)
        self.run_program(self.mbsvplist, '-F121', '-O', '-I' + name)
        self.run_program(self.mbset, '-F121', '-I' + name, '-PSVPFILE:' + name + '_000.svp',
                         '-PDRAFT:%.2f' % draft, '-POUTFILE:out_' + name)
        self.run_program(self.mbprocess, '-F121', '-I' + name)
        stored = self.soundings(name)
        recalculated = self.soundings('out_' + name)
        self.assertEqual(beams, len(stored))
        self.assertEqual(stored.keys(), recalculated.keys())
        for beam, expected in stored.items():
          values = zip(expected, recalculated[beam], (*sonar, 0.0), tolerances, ('across', 'along', 'depth'))
          for value, distance, offset, tolerance, quantity in values:
            self.assertAlmostEqual(value, distance + offset, delta=tolerance,
                                   msg='ping %d beam %d %s' % (*beam, quantity))

  def testCompensatedAngles(self):
    # angles that include the roll according to the file stay as they are: straight to the sides
    with open(os.path.join(TESTDATA, EM302), 'rb') as f:
      data = f.read()
    self.assertEqual(1, data.count(b'ROLL_COMPENSATED=NO '))
    with open(os.path.join(self.dir, 'compensated.mb121'), 'wb') as f:
      f.write(data.replace(b'ROLL_COMPENSATED=NO ', b'ROLL_COMPENSATED=YES'))
    azimuths = self.run_program(self.mblist, '-F121', '-Icompensated.mb121', '-MA', '-O,a').split()
    self.assertEqual({0.0, 180.0}, {float(azimuth) for azimuth in azimuths})


if __name__ == '__main__':
  unittest.main()
