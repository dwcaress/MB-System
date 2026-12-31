#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mblist command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MblistTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mblist'

  def testNoArgs(self):
    cmd = [self.cmd]
    raised = False
    try:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(2, e.returncode)
      self.assertIn(b'Unable to open data list file:', e.output)
      self.assertIn(b'datalist.mb-1', e.output)
    self.assertTrue(raised)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('prints the specified contents of a swath data', output)
    self.assertIn('usage:', output)
    self.assertIn('-Zsegment', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('prints the specified contents of a swath data', output)
    self.assertIn('usage:', output)
    self.assertIn('-Zsegment', output)
    self.assertIn('dbg2', output)
    self.assertIn('lonflip', output)
    self.assertIn('projection_pars:', output)

  def testInvalidBeamRange(self):
    # An unparsable beam range used to leave the beam range uninitialized,
    # so mblist could loop over a random number of beams for every ping.
    for arg in ('-MC', '-M5', '-MX', '--beam-range=C', '--beam-range=X'):
      raised = False
      try:
        subprocess.check_output([self.cmd, arg], stderr=subprocess.STDOUT)
      except subprocess.CalledProcessError as e:
        raised = True
        self.assertEqual(9, e.returncode, arg)
        self.assertIn(b'Invalid beam range:', e.output, arg)
        self.assertIn(b'usage:', e.output, arg)
      self.assertTrue(raised, arg)

  def testValidBeamRange(self):
    # Valid beam ranges are accepted; mblist then stops because there is
    # no input file.
    for arg in ('-M10/20', '-MA', '-MX20', '--beam-range=10/20'):
      raised = False
      try:
        subprocess.check_output([self.cmd, arg], stderr=subprocess.STDOUT)
      except subprocess.CalledProcessError as e:
        raised = True
        self.assertEqual(2, e.returncode, arg)
        self.assertNotIn(b'Invalid beam range:', e.output, arg)
        self.assertIn(b'Unable to open data list file:', e.output, arg)
      self.assertTrue(raised, arg)

  def testInvalidPixelRange(self):
    # Same as testInvalidBeamRange for the sidescan pixel range.
    for arg in ('-NC', '-N5', '--pixel-range=C'):
      raised = False
      try:
        subprocess.check_output([self.cmd, arg], stderr=subprocess.STDOUT)
      except subprocess.CalledProcessError as e:
        raised = True
        self.assertEqual(9, e.returncode, arg)
        self.assertIn(b'Invalid pixel range:', e.output, arg)
        self.assertIn(b'usage:', e.output, arg)
      self.assertTrue(raised, arg)

  def testValidPixelRange(self):
    for arg in ('-N10/20', '-NA', '--pixel-range=10/20'):
      raised = False
      try:
        subprocess.check_output([self.cmd, arg], stderr=subprocess.STDOUT)
      except subprocess.CalledProcessError as e:
        raised = True
        self.assertEqual(2, e.returncode, arg)
        self.assertNotIn(b'Invalid pixel range:', e.output, arg)
        self.assertIn(b'Unable to open data list file:', e.output, arg)
      self.assertTrue(raised, arg)

  def testDumpModeRadiometry(self):
    # Dump mode 6 prints one line of 22 columns per beam: time, beam, beamflag,
    # acrosstrack, amplitude, amplitude and sidescan level states, sector,
    # frequency, pulse length, absorption, source level, receiver sensitivity,
    # gain, BSN, BSO, crossover angle, calibration offset, range to normal
    # incidence, the mean of the beam's sidescan samples, the beam angle
    # relative to the receive array and the sound speed at the transducer.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    output = subprocess.check_output([self.cmd, '-I' + src, '-D6']).decode()
    lines = output.splitlines()
    self.assertEqual(2 * 432, len(lines))
    for line in lines:
      self.assertEqual(22, len(line.split('\t')))
    first = lines[0].split('\t')
    self.assertEqual('0', first[1])
    # source level, receiver sensitivity, range loss: without XYZ 88 detection info
    # bit 4 (as in this 2011 file) the beam reflectivity's area is not documented
    self.assertEqual('7', first[5])
    self.assertEqual('31', first[6])  # the same and the angle model
    self.assertEqual('nan', first[11])  # source level is not recorded in .all data
    self.assertEqual('-34.00', first[15])

  def testDumpModeRadiometryTextOnly(self):
    raised = False
    try:
      subprocess.check_output([self.cmd, '-D6', '-A'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(9, e.returncode)
      self.assertIn(b'writes text only', e.output)
    self.assertTrue(raised)

  def testDumpModeRadiometryNotAvailable(self):
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb21/TN136HS.309.snipped.mb21')
    raised = False
    try:
      subprocess.check_output([self.cmd, '-I' + src, '-D6'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(14, e.returncode)
      self.assertIn(b'Backscatter radiometry is not available for format 21', e.output)
    self.assertTrue(raised)

  @unittest.skipIf(shutil.which('ncgen') is None, 'needs the ncgen program')
  def testNetcdf(self):
    # -C -A writes a temporary CDL file, has ncgen make the netCDF file from it and
    # deletes the CDL file, also without the rm command, which Windows does not have
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    path = os.pathsep.join(folder for folder in os.environ['PATH'].split(os.pathsep)
                           if shutil.which('rm', path=folder) is None or shutil.which('ncgen', path=folder))
    with tempfile.TemporaryDirectory() as tmp:
      subprocess.check_output([os.path.abspath(self.cmd), '-I' + src, '-MA', '-OXYZ', '-C', '-A', '-Xlist of beams.nc'],
                              stderr=subprocess.STDOUT, cwd=tmp, env=dict(os.environ, PATH=path))
      self.assertEqual(['list of beams.nc'], os.listdir(tmp))
      # three values of 8 or 4 bytes for each beam of the two pings
      self.assertGreater(os.path.getsize(os.path.join(tmp, 'list of beams.nc')), 2 * 432 * 3 * 4)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
