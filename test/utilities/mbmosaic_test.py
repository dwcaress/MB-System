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

  def testBathymetryOnlyFile(self):
    # the beam angle, slope and priority arrays hold one value per bathymetry
    # beam, also for a file without amplitudes (format 71 from mbcube_synthetic)
    synthetic = os.path.abspath('mbcube_synthetic')
    if not os.path.exists(synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmpdir:
      subprocess.check_output([synthetic, os.path.join(tmpdir, 'flat.mb71'), 'flat', '100', '0'])
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write('flat.mb71 71\n')
      for datatype in ('3', '5', '6', '7'):
        for average in ([], ['--priority-range=1']):
          cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=' + datatype,
                 '--grid-spacing=5/5/meters!', '--grid-format=4', '--output=flat'] + average
          result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmpdir)
          self.assertEqual(0, result.returncode, ' '.join(cmd[1:]))

  def testSlopeAverage(self):
    # grazing angle and slope mosaics with a priority range compute the
    # bathymetry slopes again in the second (averaging) pass
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      for datatype in ('6', '7'):
        root = 'slope' + datatype
        cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=' + datatype, '--priority-range=1',
               '--grid-spacing=5/5/meters!', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
               '--grid-format=4', '--output=' + root]
        result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmpdir)
        self.assertEqual(0, result.returncode, datatype)
        with open(os.path.join(tmpdir, root + '.asc')) as asc:
          lines = asc.read().split('\n')
        nodata = float([line.split()[1] for line in lines[:6] if line.lower().startswith('nodata_value')][0])
        values = [float(v) for line in lines[6:] for v in line.split()]
        self.assertGreater(len([v for v in values if v != nodata]), 20, datatype)

  def testOutputDatalist(self):
    # the output datalist lists each contributing file once, with its prefix,
    # also when it is written in the second (averaging) pass
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      for root, average in (('single', []), ('average', ['--priority-range=1'])):
        cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--grid-spacing=5/5/meters!',
               '--bounds=-120.0121/-120.0108/39.2139/39.2155', '--grid-format=4', '--output=' + root] + average
        subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmpdir)
        with open(os.path.join(tmpdir, root + '.mb-1')) as datalist:
          entries = [line.split()[:2] for line in datalist if line.strip()]
        self.assertEqual([['R:' + swath, '51']], entries, root)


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


if __name__ == '__main__':
  unittest.main()
