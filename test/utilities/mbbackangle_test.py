#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbbackangle command line app."""

import os
import subprocess
import unittest


class MbbackangleTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbbackangle'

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
    print("\nOutput from mbbackangle -h\n--------------------------")
    print(output)
    self.assertIn('Version', output)
    self.assertIn('reads a swath sonar data file', output)
    self.assertIn('tables containing the average amplitude', output)
    self.assertIn('--response=file {-Ofile}', output)
    self.assertIn('--average=db|linear {-Mdb|linear}', output)
    self.assertIn('--reference-interval=min/max {-Emin/max}', output)
    self.assertIn('--response-only', output)
    self.assertIn('--remove-lambert', output)

  def testRemoveLambertNeedsResponseOnly(self):
    raised = False
    try:
      subprocess.check_output([self.cmd, '--remove-lambert'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertIn(b'--remove-lambert is allowed only with --response-only', e.output)
    self.assertTrue(raised)

  def testResponseOnlyNeedsResponse(self):
    raised = False
    try:
      subprocess.check_output([self.cmd, '--response-only'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertIn(b'--response-only needs --response=file', e.output)
    self.assertTrue(raised)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    print("\nOutput from mbbackangle -h -V -V\n--------------------------------")
    print(output)
    self.assertIn('Version', output)
    self.assertIn('reads a swath sonar data file', output)
    self.assertIn('tables containing the average amplitude', output)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
