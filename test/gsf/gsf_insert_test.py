#!/usr/bin/env python3

"""Test of mb_insert() with pings of GSF (format 121) files, and of the sonar type.

A GSF ping keeps each quantity of its beams in a table of its own, and all tables
have one value for each beam. A program can replace the soundings of a ping
(depths, positions and flags), but it cannot add beams to it: the other tables
would have no values for them. Such soundings are refused, and the ping stays as
it was. The files are small parts of public NOAA files: pings of an EM302 (NOAA
Ship Okeanos Explorer, cruise EX1703), of an EM304 (cruise EX2107) and of a
Reson 8101 (survey boat AHI, survey AHI-03-06). gsf_insert.cc hands over the beams.
"""

import os
import subprocess
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121')
EM302 = '0156_20170314_153843_EX1703_MB-EM302.snipped.mb121'
EM304 = '0107_20211101_081015_EX2107_MB_EM304.snipped.mb121'
RESON_8101 = 'ahmba03214.d05.snipped.mb121'
BEAMS = {EM302: 432, EM304: 800, RESON_8101: 101}  # beams in each ping
INSERTED = '1 0'       # MB_SUCCESS and MB_ERROR_NO_ERROR
NOT_INSERTED = '0 -17'  # MB_FAILURE and MB_ERROR_DATA_NOT_INSERTED
MULTIBEAM = '2'        # MB_TOPOGRAPHY_TYPE_MULTIBEAM


class GsfInsertTest(unittest.TestCase):

  def setUp(self):
    self.program = os.path.abspath('gsf_insert')
    if not os.path.exists(self.program) and not os.path.exists(self.program + '.exe'):
      self.skipTest('%s not built' % self.program)

  def insert(self, name, beams, *options):
    """Puts beams into the first ping of a file: what gsf_insert prints, as {name: value}."""
    output = subprocess.check_output([self.program, os.path.join(TESTDATA, name), str(beams), *options],
                                     timeout=60).decode()
    return dict(line.split(' ', 1) for line in output.splitlines())

  def testBeamsOfThePing(self):
    for name, beams in BEAMS.items():
      with self.subTest(file=name):
        result = self.insert(name, beams)
        self.assertEqual(INSERTED, result['insert'])
        self.assertNotEqual(result['before'], result['after'])
        self.assertEqual('%d %.3f' % (beams, sum(1000.0 + i for i in range(beams))), result['after'])

  def testMoreBeamsThanThePingHas(self):
    for name, beams in BEAMS.items():
      for more in (beams + 1, 254, 2 * beams):
        if more > beams:
          with self.subTest(file=name, beams=more):
            result = self.insert(name, more)
            self.assertEqual(NOT_INSERTED, result['insert'])
            self.assertEqual(result['before'], result['after'])

  def testPingWithoutTables(self):
    result = self.insert(EM302, 10, 'empty')
    self.assertEqual(NOT_INSERTED, result['insert'])
    self.assertEqual('0 0.000', result['after'])

  def testSonarType(self):
    # the EM304 file has the sensor id 156, for all Kongsberg sonars that record KMALL files
    for name in BEAMS:
      with self.subTest(file=name):
        self.assertEqual(MULTIBEAM, self.insert(name, BEAMS[name])['type'])


if __name__ == '__main__':
  unittest.main()
