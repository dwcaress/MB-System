#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbdatalist command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MbdatalistTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbdatalist'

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
    self.assertIn('mbdatalist parses recursive datalist files', output)
    self.assertIn('-Rw/e/s/n', output)
    self.assertIn('-U', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('mbdatalist parses recursive datalist files', output)
    self.assertIn('-Rw/e/s/n', output)
    self.assertIn('-U', output)
    self.assertIn('dbg2', output)
    self.assertIn('lonflip', output)
    self.assertIn('timegap:', output)

  def RunInDirectory(self, files, datalist):
    """Run mbdatalist on a datalist in a directory holding the given files."""
    with tempfile.TemporaryDirectory() as directory:
      for name, contents in files.items():
        path = os.path.join(directory, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as out:
          out.write(contents)
      cmd = [os.path.abspath(self.cmd), '-F-1', '-I', datalist]
      result = subprocess.run(cmd, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, cwd=directory)
      return result.returncode, result.stdout.decode(errors='replace')

  def testRecursiveDatalist(self):
    returncode, output = self.RunInDirectory({
        'top.mb-1': b'sub/datalist.mb-1 -1\n',
        'sub/datalist.mb-1': b'a.mb89 89 2.0\nunknown\nb.mb88\nmissing.mb89\n',
        'sub/a.mb89': b'x',
        'sub/b.mb88': b'x'}, 'top.mb-1')
    self.assertEqual(0, returncode)
    self.assertEqual(['sub/a.mb89 89 2.000000', 'sub/b.mb88 88 1.000000'],
                     output.split('\n')[:2])
    self.assertNotIn('missing', output)

  def testPathsWithBlanks(self):
    # Real files with blanks in their paths, in a datalist and in a datalist that it
    # references, with and without a format: all are listed and their data are read.
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
    files = {'line 58 a.mb58': 'mb58/0008_20111219_210356_METEOR_EM122.snipped.all',
             'leg 2/line 51.mb51': 'mb51/tahoe_98_134.0.em1000.mb51',
             'leg 2/line  3.mb51': 'mb51/tahoe_98_134.0.em1000.mb51'}
    env = dict(os.environ)
    env['PATH'] = os.path.abspath(os.path.dirname(self.cmd)) + os.pathsep + env['PATH']
    with tempfile.TemporaryDirectory() as tmp:
      survey = os.path.join(tmp, 'my survey')
      os.makedirs(os.path.join(survey, 'leg 2'))
      for name, source in files.items():
        shutil.copy(os.path.join(testdata, source), os.path.join(survey, name))
      with open(os.path.join(survey, 'top.mb-1'), 'wb') as datalist:
        datalist.write(b'line 58 a.mb58 58 2.0\nleg 2/my list.mb-1 -1 3.0\n')
      with open(os.path.join(survey, 'leg 2', 'my list.mb-1'), 'wb') as datalist:
        datalist.write(b'line 51.mb51 51  \r\nno such line.mb51 51 1.0\nline  3.mb51\n')

      cmd = [os.path.abspath(self.cmd), '-F-1', '-I', 'my survey/top.mb-1']
      output = subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmp, env=env, text=True)
      self.assertEqual(['my survey/line 58 a.mb58 58 2.000000',
                        'my survey/leg 2/line 51.mb51 51 3.000000',
                        'my survey/leg 2/line  3.mb51 51 3.000000'], output.splitlines()[:3])
      output = subprocess.check_output(cmd + ['-V'], stderr=subprocess.STDOUT, cwd=tmp, env=env, text=True)
      self.assertIn('Datalist entry skipped because it could not be opened!', output)
      self.assertIn('my survey/leg 2/no such line.mb51\n', output)

      # -O makes the ancillary files from the data
      subprocess.check_output(cmd + ['-O'], stderr=subprocess.STDOUT, cwd=tmp, env=env)
      for name in files:
        with open(os.path.join(survey, name + '.inf')) as inf:
          self.assertRegex(inf.read(), r'Number of Records: +[1-9]', name)

  def testBinaryFileIsNoDatalist(self):
    # A swath file in place of a datalist: its bytes were taken for file names.
    returncode, output = self.RunInDirectory(
        {'swath.mb89': b'\x01\x00\x02\x00' + b'a' * 5000}, 'swath.mb89')
    self.assertEqual(2, returncode)
    self.assertIn('swath.mb89 is not a datalist but a binary file', output)
    self.assertIn('Unable to open data list file: swath.mb89', output)

  def testBinaryFileInDatalistIsSkipped(self):
    returncode, output = self.RunInDirectory({
        'top.mb-1': b'swath.mb89 -1\na.mb89 89\n',
        'swath.mb89': b'\x01\x00\x02\x00' + b'a' * 5000,
        'a.mb89': b'x'}, 'top.mb-1')
    self.assertEqual(0, returncode)
    self.assertIn('a.mb89 89 1.000000', output)

  def testLongEntriesAreSkipped(self):
    # With ".par" or the directory added, the paths exceed 1023 characters.
    returncode, output = self.RunInDirectory({
        'top.mb-1': b'b' * 1021 + b'\na.mb89 89\n',
        'a.mb89': b'x'}, 'top.mb-1')
    self.assertEqual(0, returncode)
    self.assertIn('a.mb89 89 1.000000', output)
    returncode, output = self.RunInDirectory({
        'directory/top.mb-1': b'b' * 1021 + b'\na.mb89 89\n',
        'directory/a.mb89': b'x'}, 'directory/top.mb-1')
    self.assertEqual(0, returncode)
    self.assertIn('directory/a.mb89 89 1.000000', output)


if __name__ == '__main__':
  unittest.main()
