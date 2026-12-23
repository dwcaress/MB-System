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
                              stderr=subprocess.STDOUT, cwd=directory,
                              text=True, errors='replace')
      return result.returncode, result.stdout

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

  def testPrefixAppliesToItsEntryOnly(self):
    # an R:, P: or A: prefix on an entry that is skipped (here: a file that
    # does not exist) must not change which file the next entry resolves to
    files = {'a.mb89': b'x', 'ap.mb89': b'x', 'a.mb89.par': b'OUTFILE ap.mb89\n', 'nav.txt': b'x'}
    for lines, expected in ((b'P:a.mb89 89\n', 'ap.mb89'),
                            (b'P:missing.mb89 89\na.mb89 89\n', 'a.mb89'),
                            (b'A:missing.mb89 89 1.0 nav.txt\na.mb89 89\n', 'a.mb89'),
                            (b'$PROCESSED\nR:a.mb89 89\n', 'a.mb89'),
                            (b'$PROCESSED\nR:missing.mb89 89\na.mb89 89\n', 'ap.mb89')):
      returncode, output = self.RunInDirectory(dict(files, **{'top.mb-1': lines}), 'top.mb-1')
      self.assertEqual(0, returncode)
      self.assertEqual(expected + ' 89 1.000000', output.split('\n')[0], lines)

  def testAltNavAppliesToItsEntryOnly(self):
    # the alternate navigation of a skipped A: entry must not be applied to
    # the next entry; mbinfo reads its datalist with mb_datalist_read3()
    synthetic = os.path.abspath('mbcube_synthetic')
    if not os.path.exists(synthetic) and not os.path.exists(synthetic + '.exe'):
      self.skipTest('mbcube_synthetic not built')
    mbinfo = os.path.join(os.path.dirname(os.path.abspath(self.cmd)), 'mbinfo')
    with tempfile.TemporaryDirectory() as tmpdir:
      subprocess.check_output([synthetic, os.path.join(tmpdir, 'a.mb71'), 'flat', '100', '0'])
      # navigation one degree east of the file's own (its pings start at 1.7e9 s)
      with open(os.path.join(tmpdir, 'nav.txt'), 'w') as nav:
        nav.write('2023 11 14 22 13 10.0 1699999990.0 -123.5 40.8 0 3.6 0 0 0 0 0\n'
                  '2023 11 14 22 25 0.0 1700000700.0 -123.5 40.81 0 3.6 0 0 0 0 0\n')

      def west(lines):
        with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
          datalist.write(lines)
        output = subprocess.check_output([mbinfo, '-Idatalist.mb-1'], stderr=subprocess.STDOUT, cwd=tmpdir).decode()
        return float([line.split()[2] for line in output.splitlines() if line.startswith('Minimum Longitude')][0])

      self.assertLess(west('a.mb71 71\n'), -124.4)
      self.assertGreater(west('A:a.mb71 71 1.0 nav.txt\n'), -123.6)
      self.assertLess(west('A:missing.mb71 71 1.0 nav.txt\na.mb71 71\n'), -124.4)


if __name__ == '__main__':
  unittest.main()
