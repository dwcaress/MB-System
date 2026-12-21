#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbmosaic command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MbmosaicTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbmosaic'
    # mbmosaic runs mbinfo and mblist by name (mb_check_info.c): use the built
    # programs, not an installed MB-System
    path = os.environ.get('PATH', '')
    self.addCleanup(os.environ.__setitem__, 'PATH', path)
    os.environ['PATH'] = os.path.abspath('../../src/utilities') + os.pathsep + path

  def testNoArgs(self):
    cmd = [self.cmd]
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Unable to open data list file:', output)
    self.assertIn('datalist.mb-1', output)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('utility used to mosaic amplitude', output)
    self.assertIn('usage:', output)
    self.assertIn('-Zbathdef', output)
    self.assertIn('--average=db|linear {-Kdb|linear}', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('utility used to mosaic amplitude', output)
    self.assertIn('usage:', output)
    self.assertIn('-Zbathdef', output)
    self.assertIn('dbg2', output)
    self.assertIn('lonflip', output)
    self.assertIn('topogridfile:', output)
    self.assertIn('average_linear:', output)

  def testAverageLinear(self):
    # --average=linear gives each cell the mean of the linear intensities, in dB.
    # With the same weights that mean is never below the mean of the dB values,
    # and it is above it wherever a cell holds different values.
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'

    def grid(tmpdir, root, average):
      cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--priority-range=1',
             '--grid-spacing=5/5/meters!', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
             '--grid-format=4', '--output=' + root]
      if average:
        cmd.append('--average=' + average)
      subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmpdir)
      with open(os.path.join(tmpdir, root + '.asc')) as asc:
        lines = asc.read().split('\n')
      nodata = float([line.split()[1] for line in lines[:6] if line.lower().startswith('nodata_value')][0])
      return [float(v) for line in lines[6:] for v in line.split()], nodata

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      default, nodata = grid(tmpdir, 'default', None)
      db, _ = grid(tmpdir, 'db', 'db')
      linear, _ = grid(tmpdir, 'linear', 'linear')
      self.assertEqual(default, db)
      self.assertEqual(len(db), len(linear))
      cells = [(d, l) for d, l in zip(db, linear) if d != nodata and l != nodata]
      self.assertGreater(len(cells), 20)
      for d, l in cells:
        self.assertGreaterEqual(l, d - 1e-3)
      self.assertGreater(sum(1 for d, l in cells if l > d + 0.01), len(cells) // 2)


  def testBackscatterInfo(self):
    # an amplitude mosaic is described in <grid file>.bsinfo: one section per
    # contributing file with its level state and parameter file settings
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--priority-range=1',
           '--grid-spacing=5/5/meters!', '--bounds=-120.0121/-120.0108/39.2139/39.2155', '--grid-format=4']

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      subprocess.check_output(cmd + ['--output=plain'], stderr=subprocess.STDOUT, cwd=tmpdir)
      with open(os.path.join(tmpdir, 'plain.asc.bsinfo')) as info:
        text = info.read()
      self.assertIn('data: beam amplitude', text)
      self.assertIn('averaging db', text)
      self.assertIn('file: ' + swath, text)
      self.assertIn('level state: 0x080 (unknown)', text)
      self.assertIn('parameter file: none', text)
      self.assertIn('processing level: unknown', text)
      self.assertIn('grid title: Amplitude Grid', text)
      self.assertIn('summary: 1 files', text)
      self.assertNotIn('MIXED', text)

      with open(os.path.join(tmpdir, swath + '.par'), 'w') as par:
        par.write('AMPCORRMODE 1\nAMPCORRFILE missing.aga\nAMPCORRREFERENCE 20/60\n')
      subprocess.check_output(cmd + ['--output=par', '--average=linear'], stderr=subprocess.STDOUT, cwd=tmpdir)
      with open(os.path.join(tmpdir, 'par.asc.bsinfo')) as info:
        text = info.read()
      self.assertIn('averaging linear', text)
      self.assertIn('AMPCORRMODE 1', text)
      self.assertIn('AMPCORRREFERENCE 20/60', text)
      self.assertIn('table averaging: table not found', text)
      self.assertIn('processing level: unknown, angle table applied', text)


  def testGridDimensions(self):
    # a grid needs at least 2 x 2 cells and at most as many cells as an int can
    # index; other grids are refused with status 12 (MB_ERROR_BAD_PARAMETER)
    # before the grid arrays are allocated
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--priority-range=1',
           '--bounds=-120.0121/-120.0108/39.2139/39.2155', '--grid-format=4']

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      # a cell size in degrees given without units is in meters: 6e-05 m cells,
      # about 1.9 million x 3 million of them; counts like this or 65536 x 65537
      # overflowed an int, and mbmosaic crashed or ended with status 0 and no
      # grid; 1 x 1 cells made a grid with an infinite cell size
      for option in ('--grid-spacing=0.00006/0.00006', '--grid-dimensions=65536/65537',
                     '--grid-dimensions=1/1'):
        result = subprocess.run(cmd + [option, '--output=refused'], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, cwd=tmpdir)
        output = result.stdout.decode()
        self.assertEqual(result.returncode, 12, option)
        self.assertIn('Grid dimensions not usable', output)
        if option.startswith('--grid-spacing'):
          self.assertIn('-E values without units are in meters', output)
      self.assertFalse(os.path.exists(os.path.join(tmpdir, 'refused.asc')))

      # with its units the same cell size makes a grid from the data
      subprocess.check_output(cmd + ['--grid-spacing=0.00006/0.00006/degrees', '--output=degrees'],
                              stderr=subprocess.STDOUT, cwd=tmpdir)
      with open(os.path.join(tmpdir, 'degrees.asc')) as asc:
        lines = asc.read().split('\n')
      header = {line.split()[0].lower(): line.split()[1] for line in lines[:6]}
      self.assertEqual(header['ncols'], '23')
      self.assertEqual(header['nrows'], '28')
      nodata = float(header['nodata_value'])
      cells = [float(v) for line in lines[6:] for v in line.split()]
      self.assertEqual(len(cells), 23 * 28)
      self.assertGreater(sum(1 for v in cells if v != nodata), 20)

  def testSplineInterpolation(self):
    # spline interpolation (-C) takes every cell set from the data as a point, fills
    # empty cells within clip cells of the data (mode 2) and leaves the cells set
    # from the data as they are
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--priority-range=1',
           '--bounds=-120.0121/-120.0108/39.2139/39.2155', '--grid-spacing=0.00006/0.00006/degrees',
           '--grid-format=4']

    def cells(tmpdir, root):
      with open(os.path.join(tmpdir, root + '.asc')) as asc:
        lines = asc.read().split('\n')
      header = {line.split()[0].lower(): line.split()[1] for line in lines[:6]}
      return [float(v) for line in lines[6:] for v in line.split()], float(header['nodata_value'])

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      subprocess.check_output(cmd + ['--output=plain'], stderr=subprocess.STDOUT, cwd=tmpdir)
      output = subprocess.check_output(cmd + ['--spline-interpolation=3/2', '--verbose', '--output=clip'],
                                       stderr=subprocess.STDOUT, cwd=tmpdir).decode()
      plain, nodata = cells(tmpdir, 'plain')
      clip, _ = cells(tmpdir, 'clip')
      nset = sum(1 for v in plain if v != nodata)
      self.assertGreater(nset, 20)
      self.assertIn('spline interpolation with %d data points' % nset, output)
      self.assertEqual(len(clip), len(plain))
      self.assertGreater(sum(1 for v in clip if v != nodata), 2 * nset)
      for p, c in zip(plain, clip):
        if p != nodata:
          self.assertEqual(p, c)

  def testSplineInterpolationNoValues(self):
    # spline interpolation (-C) uses only cells with values below 99999, the value
    # that marks cells without data; MB-System reads the amplitudes of the format 42
    # test file as infinite, so no cell has such a value: mbmosaic then skips the
    # interpolation and writes the grid it writes without -C (it used to crash)
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb42')
    swath = 'TN136HS.309.snipped.mb42'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--grid-format=4']

    def cells(tmpdir, root):
      with open(os.path.join(tmpdir, root + '.asc')) as asc:
        lines = asc.read().split('\n')
      header = {line.split()[0].lower(): line.split()[1] for line in lines[:6]}
      return [float(v) for line in lines[6:] for v in line.split()], float(header['nodata_value'])

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 42\n')
      subprocess.check_output(cmd + ['--output=plain'], stderr=subprocess.STDOUT, cwd=tmpdir)
      plain, nodata = cells(tmpdir, 'plain')
      nset = sum(1 for v in plain if v != nodata)
      if nset == 0 or any(v < nodata for v in plain):
        self.skipTest('the format 42 test file no longer gives only cells without a value below 99999')
      result = subprocess.run(cmd + ['--spline-interpolation=3', '--output=clip'], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, cwd=tmpdir)
      self.assertEqual(result.returncode, 0)
      self.assertIn('Spline interpolation (-C) skipped: no cell has a value below 99999', result.stdout.decode())
      clip, _ = cells(tmpdir, 'clip')
      self.assertEqual(clip, plain)


if __name__ == '__main__':
  unittest.main()
