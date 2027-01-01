#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbcopy command line app."""

import math
import os
import shutil
import struct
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

  def runProgram(self, directory, program, *options):
    """Runs a program of the same build in a directory; returns the lines it prints and its messages."""
    program = os.path.join(os.path.dirname(os.path.abspath(self.cmd)), program)
    result = subprocess.run([program] + list(options), stdout=subprocess.PIPE, stderr=subprocess.PIPE, cwd=directory,
                            timeout=60, check=True)
    return result.stdout.decode('latin-1').splitlines(), result.stderr.decode('latin-1')

  def soundings(self, directory, file, mb_format, values='zDEF'):
    """Ping, beam and values (depth, acrosstrack and alongtrack distance, flag) of all beams, one line for each."""
    return self.runProgram(directory, 'mblist', '-F%d' % mb_format, '-I' + file, '-MA', '-U3', '-ON#' + values)[0]

  def positions(self, directory, file, mb_format):
    """Longitude and latitude of all pings."""
    lines = self.runProgram(directory, 'mblist', '-F%d' % mb_format, '-I' + file, '-U3', '-OXY')[0]
    return [tuple(float(value) for value in line.split()) for line in lines]

  def testMergeFileReplacesAllSoundings(self):
    # --merge-file puts the bathymetry of a processed file into the raw file: every sounding
    # of the output must be the one of the processed file, the rest that of the raw file.
    # All files are real. When a file is opened, these formats give another number of beams
    # than the pings have: 151 (formats 42 and 43), none (71) and 254 (121).
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
    for name, mb_format, soundings in (('TN136HS.309.snipped.mb42', 42, 2 * 59),
                                       ('TN136HS.309.snipped.mb43', 43, 2 * 59),
                                       ('TN136HS.309.snipped.mb71', 71, 2 * 59),
                                       ('0156_20170314_153843_EX1703_MB-EM302.snipped.mb121', 121, 2 * 432),
                                       ('0107_20211101_081015_EX2107_MB_EM304.snipped.mb121', 121, 800)):
      with self.subTest(file=name), tempfile.TemporaryDirectory() as tmp:
        shutil.copy(os.path.join(testdata, 'mb%d' % mb_format, name), os.path.join(tmp, 'raw'))

        # processing: the five outer beams of each side flagged, a roll bias of one degree
        self.runProgram(tmp, 'mbclean', '-F%d' % mb_format, '-Iraw', '-X5')
        self.runProgram(tmp, 'mbset', '-F%d' % mb_format, '-Iraw', '-PROLLBIAS:1.0', '-PROLLBIASMODE:1')
        self.runProgram(tmp, 'mbprocess', '-F%d' % mb_format, '-Iraw', '-Oprocessed')
        self.runProgram(tmp, 'mbcopy', '-F%d/%d/%d' % (mb_format, mb_format, mb_format), '-Iraw', '-Mprocessed',
                        '-Omerged')

        raw, processed, merged = [self.soundings(tmp, file, mb_format) for file in ('raw', 'processed', 'merged')]
        self.assertEqual(soundings, len(raw))
        self.assertNotEqual(raw, processed)
        if mb_format == 71:
          # this format rounds the values again, with a scale factor for each ping
          self.assertEqual(len(processed), len(merged))
          for line, expected in zip(merged, processed):
            for value, expected_value in zip(line.split(), expected.split()):
              if value != expected_value:
                self.assertAlmostEqual(float(expected_value), float(value), delta=0.02)
        else:
          self.assertEqual(processed, merged)

        # the amplitudes stay
        self.assertEqual(self.soundings(tmp, 'raw', mb_format, 'B'), self.soundings(tmp, 'merged', mb_format, 'B'))

  def testMergeFileWithOtherBeams(self):
    # A ping with another number of beams in the merge file cannot be merged. It is left out,
    # and the program says so, in copies within a format, to format 71 and to other formats.
    # The merge file here is a copy of the same line in a Sea Beam format, which has room for
    # 19 of the 59 beams.
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
    with tempfile.TemporaryDirectory() as tmp:
      for mb_format in (42, 71):
        shutil.copy(os.path.join(testdata, 'mb%d' % mb_format, 'TN136HS.309.snipped.mb%d' % mb_format),
                    os.path.join(tmp, 'raw%d' % mb_format))
      self.runProgram(tmp, 'mbcopy', '-F71/11', '-Iraw71', '-Oother', '-N')
      self.assertEqual(2 * 19, len(self.soundings(tmp, 'other', 11)))
      for iformat, oformat in ((71, 71), (42, 71), (42, 24)):
        with self.subTest(input_format=iformat, output_format=oformat):
          messages = self.runProgram(tmp, 'mbcopy', '-F%d/%d/11' % (iformat, oformat), '-Iraw%d' % iformat, '-Mother',
                                     '-Omerged%d' % oformat, '-N')[1]
          self.assertIn('Warning: 2 pings were left out, because they have another number of beams in the merge file:',
                        messages)
          self.assertEqual([], self.soundings(tmp, 'merged%d' % oformat, oformat))

  def testMergeFileWithTwoHeads(self):
    # The pings of the two heads of a sonar can have the same time, and each has a partner of
    # its own in the merge file. Here the second ping of a real file gets the time of the first
    # one plus 1 ms, as in the files of an EM 2040 with two heads.
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb71/TN136HS.309.snipped.mb71')
    with open(source, 'rb') as f:
      line = f.read()
    second = struct.pack('>d', 1004918509.0)
    self.assertEqual(1, line.count(second))
    with tempfile.TemporaryDirectory() as tmp:
      with open(os.path.join(tmp, 'raw'), 'wb') as f:
        f.write(line.replace(second, struct.pack('>d', 1004918504.001)))
      raw = self.soundings(tmp, 'raw', 71, 'M')
      self.assertEqual({'1004918504.000000', '1004918504.001000'}, {row.split()[2] for row in raw})

      self.runProgram(tmp, 'mbclean', '-F71', '-Iraw', '-X5')
      self.runProgram(tmp, 'mbprocess', '-F71', '-Iraw', '-Oprocessed')
      self.runProgram(tmp, 'mbcopy', '-F71/71/71', '-Iraw', '-Mprocessed', '-Omerged')
      processed, merged = [[[float(value) for value in row.split()] for row in self.soundings(tmp, file, 71)]
                           for file in ('processed', 'merged')]
      self.assertEqual(2 * 59, len(merged))
      for row, expected in zip(merged, processed):
        for value, expected_value in zip(row, expected):
          if not math.isnan(expected_value):
            self.assertAlmostEqual(expected_value, value, delta=0.02)

  def testCommentsInCopiesToOtherFormats(self):
    # The comments of the input file are passed on, wherever they stand. The real file begins
    # with comments of an earlier mbcopy; two copies of it in a row also have them between the pings.
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb71/TN136HS.309.snipped.mb71')
    with open(source, 'rb') as f:
      line = f.read()
    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(source, os.path.join(tmp, 'line'))
      self.runProgram(tmp, 'mbcopy', '-F71', '-Iline', '-Opings', '-N')
      with open(os.path.join(tmp, 'pings'), 'rb') as f:
        pings = f.read()
      for name, data, comments in (('before', line, 1), ('between', pings + line, 1), ('both', line + line, 2)):
        with open(os.path.join(tmp, name), 'wb') as f:
          f.write(data)
        times = self.runProgram(tmp, 'mblist', '-F71', '-I' + name, '-U3', '-OM')[0]
        for oformat in (11, 24, 171):
          with self.subTest(comments=name, output_format=oformat):
            self.runProgram(tmp, 'mbcopy', '-F71/%d' % oformat, '-I' + name, '-Ocopy')
            self.assertEqual(times, self.runProgram(tmp, 'mblist', '-F%d' % oformat, '-Icopy', '-U3', '-OM')[0])
            info = self.runProgram(tmp, 'mbinfo', '-F%d' % oformat, '-Icopy', '-C')[0]
            # the comments of the input and those of the copy itself
            self.assertEqual(comments + 1, sum('Control Parameters:' in row for row in info))

  def testCopiesKeepPositions(self):
    # Positions that are written and read again. Formats 81 and 82 lost the longitude on reading, format 164
    # had the longitude in place of the latitude, and format 160 positions 100 times too large.
    # The input is a real line, each copy is copied once more within its format.
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata/mb71/TN136HS.309.snipped.mb71')
    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(source, os.path.join(tmp, 'line'))
      expected = self.positions(tmp, 'line', 71)
      self.assertEqual(2, len(expected))
      self.assertAlmostEqual(-124.5016, expected[0][0], places=4)
      self.assertAlmostEqual(40.8385, expected[0][1], places=4)
      for mb_format in (81, 82, 160, 164):
        self.runProgram(tmp, 'mbcopy', '-F71/%d' % mb_format, '-Iline', '-Ocopy%d' % mb_format, '-N')
        self.runProgram(tmp, 'mbcopy', '-F%d' % mb_format, '-Icopy%d' % mb_format, '-Oagain%d' % mb_format,
                        '-N')
        for name in ('copy', 'again'):
          with self.subTest(file=name, format=mb_format):
            copied = self.positions(tmp, '%s%d' % (name, mb_format), mb_format)
            self.assertEqual(len(expected), len(copied))
            for position, original in zip(copied, expected):
              self.assertAlmostEqual(original[0], position[0], delta=1.0e-5)
              self.assertAlmostEqual(original[1], position[1], delta=1.0e-5)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
