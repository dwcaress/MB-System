#!/usr/bin/env python3

"""Tests of the comments in files of formats 12, 13, 173, 234 and 251.

The MBIO drivers of these formats used to lose or change the text of comments.
The input files are the repository's test files.
"""

import os
import shutil
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
NOTE = ' '.join(['note'] * 19)  # 94 characters, format 13 can store 97


class MbioCommentsTest(unittest.TestCase):

  def setUp(self):
    self.mbcopy = os.path.abspath('../../src/utilities/mbcopy')
    self.mbinfo = os.path.abspath('../../src/utilities/mbinfo')
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    self.dir = tmp.name

  def Run(self, *cmd):
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=self.dir, timeout=60)
    return output.decode('latin-1').replace('\r\n', '\n')

  def Info(self, mb_format, name):
    """Returns the comments that mbinfo reads from a file, and the rest of its output."""
    output = self.Run(self.mbinfo, '-C', '-F%d' % mb_format, '-I' + name)
    self.assertIn('Comments in file', output)
    comments, rest = output.split('Comments in file')[1].split('\n\nData Totals:')
    lines = comments.split('\n')[1:]
    self.assertTrue(all(line.startswith('  ') for line in lines), lines)
    return [line[2:] for line in lines], rest

  def testCommentsFromAnotherFormat(self):
    # A real EM120 file. Formats 234 and 251 cannot take its pings, so a time window leaves them out.
    shutil.copy(os.path.join(TESTDATA, 'mb56/nbp1403-filtered-em120.mb56'), os.path.join(self.dir, 'line.mb56'))
    with open(os.path.join(self.dir, 'notes.txt'), 'w') as notes:
      notes.write(NOTE + '\n')
    for mb_format in (12, 13, 173, 234, 251):
      with self.subTest(format=mb_format):
        copy = 'copy.mb%d' % mb_format
        self.Run(self.mbcopy, '-F56/%d' % mb_format, '-Iline.mb56', '-O' + copy, '-Cnotes.txt',
                 '-B2030/1/1/0/0/0', '-E2031/1/1/0/0/0')
        comments, _ = self.Info(mb_format, copy)
        for comment in (NOTE,
                        'Control Parameters:',
                        '  Input file:         line.mb56',
                        '  Input MBIO format:  56',
                        '  Output file:        ' + copy,
                        '  Output MBIO format: %d' % mb_format,
                        '  Longitude bounds:   -360.000000 360.000000'):
          self.assertIn(comment, comments)

  def testSeaBeamFiles(self):
    # Comments were read with their letters swapped in pairs, in format 12 only 12 of them.
    for mb_format in (12, 13):
      with self.subTest(format=mb_format):
        name = 'mb%d/TN136HS.309.snipped.mb%d' % (mb_format, mb_format)
        comments, rest = self.Info(mb_format, os.path.join(TESTDATA, name))
        self.assertEqual(['These data copied by program MBcopy',
                          'MB-system Version 5.7.6beta1',
                          'Run by user <schwehr> on cpu <sonar.nowhere.google.com> at <Wed Jul 24 10:20:06 2019>',
                          'Control Parameters:',
                          '  Input file:         test/utilities/testdata/mb21/TN136HS.309.snipped.mb21',
                          '  Input MBIO format:  21',
                          '  Output file:        test/utilities/testdata/' + name,
                          '  Output MBIO format: %d' % mb_format], comments[:8])
        # The pings are byte swapped, unlike the comments.
        self.assertIn('Time:  11 05 2001 00:01:44.000000', rest)
        self.assertIn('Lon:  -124.501603333     Lat:    40.838491667     Depth:   462.0000 meters', rest)

  def testMgd77Lines(self):
    # Comments and header lines were filled up with blanks to 1940 characters.
    with open(os.path.join(TESTDATA, 'mb173/NBP0209.snipped.a77'), 'rb') as f:
      pings = f.read().splitlines()
    header = [b'%d%s%02d' % (4 if i == 0 else 0, b' header line'.ljust(77), i + 1) for i in range(24)]
    with open(os.path.join(self.dir, 'line.a77'), 'wb') as f:
      f.write(b'\r\n'.join([b'#' + NOTE.encode(), b'#  indented'] + header + pings) + b'\r\n')
    self.Run(self.mbcopy, '-F173/173', '-Iline.a77', '-Ocopy.a77')
    with open(os.path.join(self.dir, 'copy.a77'), 'rb') as f:
      lines = f.read().split(b'\r\n')
    self.assertEqual(b'', lines.pop())
    self.assertIn(b'#These data copied by program MBcopy', lines)
    first = lines.index(b'#' + NOTE.encode())
    self.assertEqual([b'#  indented'] + header, lines[first + 1:first + 26])
    self.assertEqual(len(pings), len(lines[first + 26:]))
    comments, _ = self.Info(173, 'copy.a77')
    self.assertEqual([NOTE, '  indented'], comments[-2:])

  def testMgd77CommentsOfOlderVersions(self):
    # Older versions (from 5.7.9beta14 on) wrote the comments in this way.
    with open(os.path.join(TESTDATA, 'mb173/NBP0209.snipped.a77'), 'rb') as f:
      pings = f.read()
    with open(os.path.join(self.dir, 'old.a77'), 'wb') as f:
      for comment in ('These data copied by program MBcopy', NOTE):
        f.write(b'#' + comment.encode().rjust(1940) + b'\r\n')
      f.write(pings)
    comments, _ = self.Info(173, 'old.a77')
    self.assertEqual(['These data copied by program MBcopy', NOTE], comments)


if __name__ == '__main__':
  unittest.main()
