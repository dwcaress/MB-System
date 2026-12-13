#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbprocess command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MbprocessTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbprocess'

  def testNoArgs(self):
    cmd = [self.cmd]
    raised = False
    try:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(2, e.returncode)
      self.assertIn(b'Program <mbprocess> requires an input data', e.output)
      self.assertIn(b'specified with the -I option.', e.output)
      self.assertIn(b'The default input file is "datalist.mb-1".', e.output)
    self.assertTrue(raised)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('processing swath sonar bathymetry', output)
    self.assertIn('mbedit edit save files', output)
    self.assertIn('usage:', output)
    self.assertIn('-S', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('processing swath sonar bathymetry', output)
    self.assertIn('mbedit edit save files', output)
    self.assertIn('usage:', output)
    self.assertIn('-S', output)
    # No dbg2 info.

  def testThemeCorrectionFileMissing(self):
    # A theme correction file (AMPCORRTHEMEFILE) that cannot be read stops mbprocess
    # before any file is processed, rather than correcting without the themes.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    mbset = os.path.join(os.path.dirname(cmd), 'mbset')
    with tempfile.TemporaryDirectory() as tmp:
      swath = os.path.join(tmp, os.path.basename(src))
      shutil.copy(src, swath)
      subprocess.check_output([mbset, '-I' + swath, '-F58', '-PAMPCORRFILE:table.aga',
                               '-PAMPCORRTHEMEFILE:missing.btc'], stderr=subprocess.STDOUT, cwd=tmp)
      result = subprocess.run([cmd, '-I' + swath, '-F58'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              cwd=tmp)
      self.assertNotEqual(0, result.returncode)
      self.assertIn('Unable to open theme correction file', result.stdout.decode('utf-8', 'replace'))
      self.assertEqual([], [f for f in os.listdir(tmp) if f.startswith('0008') and f.endswith('p.mb58')])
      self.assertFalse(os.path.exists(swath + '.lck'))

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
