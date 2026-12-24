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

EM122 = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')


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

  def soundings(self, swath, env=None):
    """Depth, acrosstrack distance, alongtrack distance and sonar depth of every good beam."""
    mblist = os.path.join(os.path.dirname(os.path.abspath(self.cmd)), 'mblist')
    listing = subprocess.check_output([mblist, '-I' + swath, '-F58', '-MA', '-OzDEc'], env=env)
    return [[float(value) for value in line.split()] for line in listing.decode().splitlines()]

  def raytrace(self, options):
    """Soundings of a real EM122 file recalculated by raytracing with these mbset options."""
    bindir = os.path.dirname(os.path.abspath(self.cmd))
    # mbprocess runs mbinfo and mblist by name: use the built programs, not an installed MB-System
    env = dict(os.environ, PATH=bindir + os.pathsep + os.environ.get('PATH', ''))
    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(EM122, os.path.join(tmp, 'in.mb58'))
      with open(os.path.join(tmp, 'svp.txt'), 'w') as f:
        f.write('0 1456\n2 1470\n6 1480\n100 1500\n6000 1550\n')  # slow water at the surface
      with open(os.path.join(tmp, 'tide.txt'), 'w') as f:
        f.write('0 3\n4000000000 3\n')
      for cmd in (['mbset', '-PSVPFILE:svp.txt', '-POUTFILE:out.mb58'] + options, ['mbprocess']):
        subprocess.check_output([os.path.join(bindir, cmd[0]), '-Iin.mb58', '-F58'] + cmd[1:],
                                stderr=subprocess.STDOUT, cwd=tmp, env=env)
      return self.soundings(os.path.join(tmp, 'out.mb58'), env)

  def testTideWithRaytracing(self):
    # The tide lifts the sonar and the sea surface together, so the sonar stays at the same
    # depth in the sound velocity profile. With a tide of 3 m all depths are 3 m smaller than
    # without a tide and the distances are the same, also for a sonar only 2 m deep.
    original = self.soundings(EM122)
    for options in (['-PANGLEMODE:0'], ['-PANGLEMODE:1'], ['-PANGLEMODE:0', '-PDRAFT:2']):
      with self.subTest(options=options):
        without = self.raytrace(options)
        self.assertEqual(len(original), len(without))
        self.assertGreater(abs(original[0][0] - without[0][0]), 10)  # was recalculated
        tide = self.raytrace(options + ['-PTIDEFILE:tide.txt', '-PTIDEFORMAT:1'])
        self.assertEqual(len(original), len(tide))
        for a, b in zip(without, tide):
          for expected, value in zip((a[0] - 3, a[1], a[2], a[3] - 3), b):
            self.assertAlmostEqual(expected, value, delta=0.01)

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
