#!/usr/bin/env python3

"""Test of the soundings of Kongsberg sonars in GSF (format 121) files.

The files are small parts of public GSF files that Qimera wrote from the data of
the NOAA ship Okeanos Explorer (cruises EX1703 and EX2107): two pings of an EM302
at 2900 m and one ping of an EM304 at 2100 m water depth, the attitude records of
their time (every fifth sample) and the sound speed profile, without the
intensity series.
"""

import os
import subprocess
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121')
EM302 = '0156_20170314_153843_EX1703_MB-EM302.snipped.mb121'
EM304 = '0107_20211101_081015_EX2107_MB_EM304.snipped.mb121'


class GsfKongsbergTest(unittest.TestCase):

  def setUp(self):
    utilities = os.path.abspath('../../src/utilities')
    self.mbsvplist = os.path.join(utilities, 'mbsvplist')
    if not os.path.exists(self.mbsvplist) and not os.path.exists(self.mbsvplist + '.exe'):
      self.skipTest('%s not built' % self.mbsvplist)

  def testSoundSpeedAtTheSonar(self):
    # the beam angles belong to the sound speed that the sonar logged with every ping
    for name, sound_speeds in ((EM302, [1539.1, 1539.1]), (EM304, [1538.5])):
      with self.subTest(name):
        output = subprocess.check_output([self.mbsvplist, '-F121', '-S', '-I' + os.path.join(TESTDATA, name)],
                                         stderr=subprocess.DEVNULL).decode()
        self.assertEqual(sound_speeds, [round(float(line.split()[1]), 1) for line in output.splitlines()])


if __name__ == '__main__':
  unittest.main()
