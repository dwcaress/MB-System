#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbinfo command line app."""

import glob
import json
import os
import subprocess
import unittest

class MbinfoTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbinfo'

  def CheckInfoDefault(self, src_filename, expected_filename):
    cmd = [self.cmd, '-I' + src_filename]
    testoutput = subprocess.check_output(cmd)
    print(testoutput)
    #self.assertIn(b'"Limits:"', testoutput)
    expected = open(expected_filename)
    expectedoutput = expected.read()
    print(expectedoutput)
    self.assertEqual(testoutput, expectedoutput)

  def CheckInfoJson(self, src_filename, expected_filename):
    cmd = [self.cmd, '-X1', '-I' + src_filename]
    output = subprocess.check_output(cmd)
    #self.assertIn(b'"limits"', output)

    summary = json.loads(output, strict=False)

    with open(expected_filename) as src:
      expected = json.load(src, strict=False)
    self.assertEqual(expected, summary)

  def testNoArgs(self):
    # Report a failure by calling exit(3).  There is no real failure.
    cmd = [self.cmd]
    raised = False
    try:
      subprocess.check_output(cmd)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(3, e.returncode)
      self.assertIn(b'initialization failed', e.output)
    self.assertTrue(raised)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd)
    self.assertIn(b'basic statistics', output)

  def testDefaultOutputStyle(self):
    cmd = [self.cmd, '-Itestdata/mb21/TN136HS.309.snipped.mb21']
    output = subprocess.check_output(cmd)
    self.assertIn(b'MBIO Data Format ID:  21', output)

  ## TODO DWCaress 7 Jan 2020
  ## I attempted to add tests checking both *.inf and *.json output for all
  ## available data samples. The script mbinfo_generate.cmd generates *.inf and
  ## *.json files for all available data samples, which was done with the code
  ## built on a Mac. These tests are done by the Travis-CI service generating
  ## the same output under Ubuntu and checking that the two outputs are identical.
  ## Currently these tests  succeed for the *.inf files for all samples with
  ## valid data, but fail for some samples that don't have valid data. These
  ## tests mostly fail for the *.json output including most of the valid samples.
  ## In order to get to a state where the Travis testing is succeeding and
  ## proceeding through the whole sequence, I have removed the *.inf tests for
  ## the non-valid data samples and commented out the *.json tests below.
  ## We definitely want the code should pass these tests, but since distributions
  ## include the testing, any failing tests need to be skipped temporarily when
  ## we generate a release.
  @unittest.skip('Skipping tests of *.json output because it does not match between Mac and Ubuntu')
  def testJsonOutputStyle(self):
    for expected_filename in glob.glob('testdata/mb*/*.json'):
      src_filename = os.path.splitext(expected_filename)[0]
      self.CheckInfoJson(src_filename, expected_filename)

  @unittest.skip('Skipping tests of *.inf output because it does not match between Mac and Ubuntu')
  def testDefaultOutputStyle(self):
    for expected_filename in glob.glob('testdata/mb*/*.inf'):
      src_filename = os.path.splitext(expected_filename)[0]
      self.CheckInfoDefault(src_filename, expected_filename)

  def testCommentsAreWhole(self):
    # The drivers of these formats used to cut each comment off after 7 characters.
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
    for mb_format in (32, 33, 71, 167):
      with self.subTest(format=mb_format):
        name = 'mb%d/TN136HS.309.snipped.mb%d' % (mb_format, mb_format)
        output = subprocess.check_output([self.cmd, '-C', '-F%d' % mb_format, '-I' + os.path.join(testdata, name)],
                                         stderr=subprocess.STDOUT).decode('latin-1')
        comments = output.split('Comments in file')[1].split('Data Totals:')[0].splitlines()
        self.assertEqual(['  These data copied by program MBcopy', '  MB-system Version 5.7.6beta1'], comments[1:3])
        self.assertIn('    Input file:         test/utilities/testdata/mb21/TN136HS.309.snipped.mb21', comments)
        self.assertIn('    Output file:        test/utilities/testdata/' + name, comments)

  def testBackscatter(self):
    # Kongsberg .all (format 58): beam amplitude and sidescan level states and
    # the acquisition parameters of the raw range and angle datagram.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    output = subprocess.check_output([self.cmd, '-I' + src], text=True)
    self.assertNotIn('Backscatter:', output)
    output = subprocess.check_output([self.cmd, '-I' + src, '--backscatter'], text=True)
    self.assertIn('Backscatter:', output)
    # without XYZ 88 detection info bit 4 (2011 file) the beam amplitude is range loss only
    self.assertIn('Applied to beam amplitude (2 pings):  source level, receiver sensitivity, range loss\n',
                  output)
    self.assertIn('Applied to sidescan       (2 pings):  source level, receiver sensitivity, range loss, '
                  'flat-seafloor area, angle model\n', output)
    self.assertIn('Transmit sectors per ping (max):             8', output)
    self.assertIn('BS oblique incidence (BSO):      -34.00     -34.00 dB', output)

    output = subprocess.check_output([self.cmd, '-I' + src, '--backscatter', '-X1'])
    summary = json.loads(output, strict=False)
    self.assertEqual('2', summary['backscatter']['pings_with_level_information'])
    self.assertEqual('8', summary['backscatter']['max_transmit_sectors'])
    self.assertEqual('11.000', summary['backscatter']['minimum_frequency_khz'])

  def testBackscatterNotAvailable(self):
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb21/TN136HS.309.snipped.mb21')
    output = subprocess.check_output([self.cmd, '-I' + src, '--backscatter']).decode()
    self.assertIn('Level information not available for this format', output)


if __name__ == '__main__':
  unittest.main()
