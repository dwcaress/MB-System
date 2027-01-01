#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbbackangle command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
SWATH_FILES = ((21, 'TN136HS.309.snipped.mb21'), (24, 'TN136HS.309.snipped.mb24'),
               (26, 'TN136HS.309.snipped.mb26'), (51, 'tahoe_98_134.0.em1000.mb51'),
               (54, 'TN136HS.309.snipped.mb54'), (171, 'TN136HS.309.snipped.mb171'))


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

  def testMemoryOfSlopes(self):
    # The seafloor slopes of a ping are one value more than it has beams. With these settings
    # glibc stops a program that wrote outside its memory; other systems ignore them.
    env = dict(os.environ, LD_PRELOAD='libc_malloc_debug.so.0', MALLOC_CHECK_='3')
    for file_format, name in SWATH_FILES:
      with tempfile.TemporaryDirectory() as tmpdir:
        shutil.copy(os.path.join(TESTDATA, 'mb%d' % file_format, name), tmpdir)
        cmd = [os.path.abspath(self.cmd), '-F%d' % file_format, '-I', name, '-A1', '-Q', '-N87/86', '-R50']
        result = subprocess.run(cmd, cwd=tmpdir, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(0, result.returncode, (name, result.stdout.decode(errors='replace')))
        self.assertTrue(os.path.exists(os.path.join(tmpdir, name + '_tot.aga')), name)


if __name__ == '__main__':
  unittest.main()
