#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mblist command line app."""

import math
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

  def listEm122(self, *args):
    # two pings (18440 and 18441) of an EM122, the seafloor rises from 5140 m at port to 4480 m at starboard
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    output = subprocess.check_output([self.cmd, '-I' + src] + list(args)).decode()
    return [[float(value) for value in line.split()] for line in output.splitlines()]

  def testSlopesAndGrazingAngles(self):
    # Slope (a) and grazing angles (G, g) of beams and pixels against values calculated from the listed
    # soundings: rejected beams interpolated, depths averaged over 11 beams, slopes between neighbouring beams.
    # The slope was 0 everywhere, and the angles of the pixels were calculated with the depth 0.
    def interpolate(x, xs, ys):
      k = next(k for k in range(len(xs) - 1) if xs[k] <= x <= xs[k + 1])
      return ys[k] + (x - xs[k]) / (xs[k + 1] - xs[k]) * (ys[k + 1] - ys[k])

    def angle(tangent):
      return math.degrees(math.atan(tangent))

    all_beams = self.listEm122('-MA', '-Q', '-ONFDzcaGg')
    all_pixels = self.listEm122('-NA', '-ONdGg')
    num_beams = num_pixels = 0
    for ping in (18440, 18441):
      beams = [row[1:] for row in all_beams if row[0] == ping]
      sonar = beams[0][3]
      good = [k for k, beam in enumerate(beams) if beam[0] % 2 == 0]
      x = [interpolate(k, good, [beams[i][1] for i in good]) for k in range(good[0], good[-1] + 1)]
      z = [interpolate(k, good, [beams[i][2] for i in good]) for k in range(good[0], good[-1] + 1)]
      near = [z[max(k - 5, 0):k + 6] for k in range(len(z))]
      z = [sum(depths) / len(depths) for depths in near]
      slope = [(z[k + 1] - z[k]) / (x[k + 1] - x[k]) for k in range(len(x) - 1)]
      x_slope = [(x[k + 1] + x[k]) / 2 for k in range(len(x) - 1)]
      for k in good:
        _, distance, depth, _, a, G, g = beams[k]
        self.assertAlmostEqual(angle(distance / (depth - sonar)), G, delta=0.002)
        self.assertAlmostEqual(G + a, g, delta=0.002)
        if x_slope[0] < distance < x_slope[-1]:
          self.assertAlmostEqual(angle(interpolate(distance, x_slope, slope)), a, delta=0.02)
          num_beams += 1
      for _, distance, G, g in (row for row in all_pixels if row[0] == ping):
        if x_slope[0] < distance < x_slope[-1]:
          self.assertAlmostEqual(angle(distance / (interpolate(distance, x, z) - sonar)), G, delta=0.02)
          self.assertAlmostEqual(angle(interpolate(distance, x_slope, slope)), g - G, delta=0.02)
          num_pixels += 1
        elif not 1.05 * x[0] < distance < 1.05 * x[-1]:
          # outside the outermost good beams: their depth, slope 0
          self.assertAlmostEqual(angle(distance / (z[0 if distance < 0 else -1] - sonar)), G, delta=0.02)
          self.assertEqual(G, g)
      # positive slopes dip toward starboard, here the seafloor rises
      self.assertLess(sum(beams[k][4] for k in good) / len(good), -1)
    self.assertGreater(num_beams, 700)
    self.assertGreater(num_pixels, 3000)

  def testSlopesKeepOtherColumns(self):
    # With a slope in the list, course and speed made good (h, s) became heading and speed, and no pixel
    # was listed after the beams of a ping.
    self.assertEqual(self.listEm122('-ONhs'), [row[:3] for row in self.listEm122('-ONhsag')])
    self.assertEqual(len(self.listEm122('-MA', '-NA', '-ONDG')), len(self.listEm122('-MA', '-NA', '-ONDg')))

  def testGrazingAnglesWithoutGoodBeams(self):
    # If all beams of a ping are rejected, the angles of its pixels come from the sonar altitude.
    tools = os.path.abspath(os.path.dirname(self.cmd))
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(src, os.path.join(tmp, 'line.mb58'))
      for cmd in (['mbpreprocess', '--format=58', '--input=line.mb58'], ['mbclean', '-F59', '-Iline.mb59', '-B1/2'],
                  ['mbprocess', '-F59', '-Iline.mb59'], ['mblist', '-F59', '-Ilinep.mb59', '-MA', '-ONDz'],
                  ['mblist', '-F59', '-Ilinep.mb59', '-NA', '-OdCGg']):
        output = subprocess.check_output([os.path.join(tools, cmd[0])] + cmd[1:], cwd=tmp, stderr=subprocess.DEVNULL,
                                         env=dict(os.environ, PATH=tools + os.pathsep + os.environ['PATH'])).decode()
        if '-ONDz' in cmd:
          self.assertEqual('', output)
    lines = output.splitlines()
    self.assertEqual(2 * 2048, len(lines))
    for line in lines:
      distance, altitude, G, g = [float(value) for value in line.split()]
      self.assertAlmostEqual(math.degrees(math.atan(distance / altitude)), G, delta=0.002)
      self.assertEqual(G, g)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
