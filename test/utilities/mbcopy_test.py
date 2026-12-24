#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbcopy command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MbcopyTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbcopy'

  def testNoArgs(self):
    cmd = [self.cmd]
    raised = False
    try:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertEqual(3, e.returncode)
      self.assertIn(b'MBIO Error returned from function <mb_format>', e.output)
      self.assertIn(b'initialization failed', e.output)

    self.assertTrue(raised)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('copies an input swath sonar data file to an output', output)
    self.assertIn('-Qsleep_factor', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('copies an input swath sonar data file to an output', output)
    self.assertIn('-Qsleep_factor', output)
    self.assertIn('dbg2', output)
    self.assertIn('lonflip', output)
    self.assertIn('fbtversion:', output)

  def testTooManyStripModes(self):
    cmd = [self.cmd, '-n', '-n', '-n']
    try:
      output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
      self.assertFalse(output)  # Should always fail if it gets here.
    except subprocess.CalledProcessError as e:
      self.assertEqual(9, e.returncode)
      output = e.output.decode()
      self.assertIn('Gave -n more than twice.', output)

  def testCommentsAreCopiedWhole(self):
    # The drivers of these formats used to cut each comment off after 7 characters,
    # on reading and in format 231 on writing too. The input is a real EM120 file.
    # Format 231 (lidar) cannot take its pings, so a time window leaves them out.
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb56/nbp1403-filtered-em120.mb56')
    mbcopy = os.path.abspath(self.cmd)
    mbinfo = os.path.join(os.path.dirname(mbcopy), 'mbinfo')
    note = ' '.join(['comment'] * 16)  # 127 characters, the most that format 71 can store
    no_pings = ['-B2030/1/1/0/0/0', '-E2031/1/1/0/0/0']
    for mb_format, options in ((32, []), (33, []), (71, []), (167, []), (231, no_pings)):
      with self.subTest(format=mb_format), tempfile.TemporaryDirectory() as tmp:
        shutil.copy(source, os.path.join(tmp, 'line.mb56'))
        with open(os.path.join(tmp, 'notes.txt'), 'w') as notes:
          notes.write(note + '\n')
        copy = 'copy.mb%d' % mb_format
        subprocess.check_output([mbcopy, '-F56/%d' % mb_format, '-Iline.mb56', '-O' + copy, '-Cnotes.txt'] + options,
                                stderr=subprocess.STDOUT, cwd=tmp, timeout=60)
        output = subprocess.check_output([mbinfo, '-C', '-F%d' % mb_format, '-I' + copy],
                                         stderr=subprocess.STDOUT, cwd=tmp, timeout=60).decode('latin-1')
        comments = output.split('Comments in file')[1].split('Data Totals:')[0].splitlines()
        for comment in (note,
                        'Control Parameters:',
                        '  Input file:         line.mb56',
                        '  Input MBIO format:  56',
                        '  Output file:        ' + copy,
                        '  Output MBIO format: %d' % mb_format,
                        '  Longitude bounds:   -360.000000 360.000000'):
          self.assertIn('  ' + comment, comments)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
