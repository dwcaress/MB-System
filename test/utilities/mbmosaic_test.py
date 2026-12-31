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
    if not os.path.exists(synthetic) and not os.path.exists(synthetic + '.exe'):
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

  def testFootprintNearVertical(self):
    # a beam's footprint is half the transmit beam width long either side of the
    # beam at its slant range, also near vertical incidence; footprints that
    # shrank to a few meters near nadir left empty cells between set cells in
    # the inner swath (two Kongsberg EM122 pings in about 5000 m depth)
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb58')
    swath = '0008_20111219_210356_METEOR_EM122.snipped.all'

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 58\n')
      for spacing in ('10', '25'):
        root = 'amp' + spacing
        cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3',
               '--grid-spacing=' + spacing + '/' + spacing + '/meters!', '--grid-format=4', '--output=' + root]
        subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmpdir)
        with open(os.path.join(tmpdir, root + '.asc')) as asc:
          lines = asc.read().split('\n')
        nodata = float([line.split()[1] for line in lines[:6] if line.lower().startswith('nodata_value')][0])
        rows = [[float(v) != nodata for v in line.split()] for line in lines[6:] if line.strip()]
        self.assertGreater(sum(sum(row) for row in rows), 4000, spacing)
        # empty cells whose four neighbours are all set
        pinholes = [(j, i) for j in range(1, len(rows) - 1) for i in range(1, len(rows[j]) - 1)
                    if not rows[j][i] and rows[j - 1][i] and rows[j + 1][i] and rows[j][i - 1] and rows[j][i + 1]]
        self.assertEqual([], pinholes, spacing)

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

  def testGridSpacingUnits(self):
    # -E takes one value for both directions, the units after either value (also
    # without a slash) and the unit names in any case; a projected grid (-J)
    # converts every unit to meters. mbmosaic used to ignore -E with one value,
    # read the units by their first letter ("minutes" as meters, "ARCSEC" as
    # degrees) and use the values of a projected grid as meters whatever their
    # units
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--data-type=3', '--priority-range=1',
           '--bounds=-120.0121/-120.0108/39.2139/39.2155', '--grid-format=1']

    def grid(tmpdir, options):
      # the grid without the two header lines that name the user and the time
      output = subprocess.check_output(cmd + options + ['--output=grid'], stderr=subprocess.STDOUT,
                                       cwd=tmpdir).decode()
      with open(os.path.join(tmpdir, 'grid.asc')) as asc:
        return asc.read().split('\n')[2:], output

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      # geographic grids
      meters, _ = grid(tmpdir, ['--grid-spacing=10/10/meters'])
      self.assertEqual(meters[0].split(), ['12', '19'])
      for option in ('--grid-spacing=10', '--grid-spacing=10/m', '--grid-spacing=10m', '--grid-spacing=10/10m',
                     '--grid-spacing=0.01/0.01/KM', '--grid-spacing=0.01/0.01km', '--grid-spacing=10/10/Metres'):
        self.assertEqual(grid(tmpdir, [option])[0], meters, option)
      arcsec, _ = grid(tmpdir, ['--grid-spacing=0.3/0.3/arcsec'])
      self.assertNotEqual(arcsec[0], meters[0])
      for option in ('--grid-spacing=0.3/arcsec', '--grid-spacing=0.3/0.3/ARCSEC', '--grid-spacing=0.3/0.3/sec',
                     '--grid-spacing=0.005/0.005/minutes'):
        self.assertEqual(grid(tmpdir, [option])[0], arcsec, option)

      # an unknown word is read as before, by its first letter, with a warning
      unknown, output = grid(tmpdir, ['--grid-spacing=10/10/metric'])
      self.assertEqual(unknown, meters)
      self.assertIn('units "metric" (-E) are not known; read as meters', output)

      # projected grids: every unit is converted to meters, angles at the central
      # latitude; 0.36 arcsec are about 8.6 m east-west and 11.1 m north-south
      projected = ['--projection=UTM10N']
      meters, _ = grid(tmpdir, projected + ['--grid-spacing=10/10/meters'])
      for option in ('--grid-spacing=10', '--grid-spacing=0.01/0.01/km', '--grid-spacing=0.01/km',
                     '--grid-spacing=0.01/0.01km',
                     '--grid-spacing=32.808398950131235/32.808398950131235/feet'):
        self.assertEqual(grid(tmpdir, projected + [option])[0], meters, option)
      _, output = grid(tmpdir, projected + ['--grid-spacing=0.36/0.36/arcsec'])
      lines = output.split('\n')
      spacing = [line.split() for line in lines if line.startswith('Specified E') or line.startswith('Specified N')]
      self.assertEqual([s[-1] for s in spacing], ['meters', 'meters'])
      self.assertAlmostEqual(float(spacing[0][-2]), 8.6, delta=0.1)
      self.assertAlmostEqual(float(spacing[1][-2]), 11.1, delta=0.1)

      # an argument that cannot be read stops mbmosaic (it used to be ignored)
      for option in ('--grid-spacing=abc', '--grid-spacing=10m/20m'):
        result = subprocess.run(cmd + [option, '--output=refused'], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, cwd=tmpdir)
        self.assertEqual(result.returncode, 9, option)
        self.assertIn('Invalid grid spacing option: ' + option, result.stdout.decode())

  def testProjectionInFeet(self):
    # a projection in feet (EPSG:2226, California zone 2 in US survey feet) gives the
    # mosaics of the same projection in meters (EPSG:26942) with the bounds and the
    # cell spacing in feet; mbmosaic used to take the feet as meters, so that
    # -E1/1/meters made cells of 1 foot
    foot = 1200.0 / 3937.0
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--grid-format=1']
    lonlat = ['--bounds=-120.0119/-120.0110/39.2140/39.2154']

    def mosaic(tmpdir, epsg, options):
      # the bounds, cell spacing and values of the mosaic
      output = subprocess.check_output(cmd + ['--projection=EPSG:' + epsg, '--output=grid'] + options,
                                       stderr=subprocess.STDOUT, cwd=tmpdir).decode()
      with open(os.path.join(tmpdir, 'grid.asc')) as asc:
        lines = asc.read().split('\n')
      nx, ny = (int(v) for v in lines[2].split())
      bounds = [float(v) for v in lines[3].split()]
      values = [float(v) for line in lines[4:] for v in line.split()]
      spacing = [(bounds[1] - bounds[0]) / (nx - 1), (bounds[3] - bounds[2]) / (ny - 1)]
      return bounds, spacing, values, output

    with tempfile.TemporaryDirectory() as tmpdir:
      shutil.copy(os.path.join(testdata, swath), tmpdir)
      with open(os.path.join(tmpdir, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      for datatype in ('3', '4'):
        options = lonlat + ['--data-type=' + datatype, '--grid-spacing=1/1/meters!']
        bounds, spacing, meters, _ = mosaic(tmpdir, '26942', options)
        bounds_ft, spacing_ft, feet, output = mosaic(tmpdir, '2226', options)
        self.assertIn('Projection units: US survey feet', output)
        for i in range(4):
          self.assertAlmostEqual(bounds_ft[i] * foot, bounds[i], delta=0.001)
        for i in range(2):
          self.assertAlmostEqual(spacing[i], 1.0, delta=0.0001)
          self.assertAlmostEqual(spacing_ft[i], 1.0 / foot, delta=0.0001)
        self.assertGreater(sum(1 for v in meters if v < 99990.0), 40)
        self.assertEqual(len(feet), len(meters))
        for m, ft in zip(meters, feet):
          self.assertAlmostEqual(m, ft, delta=0.01)

      # feet are the feet of the projection
      _, spacing, _, _ = mosaic(tmpdir, '2226', lonlat + ['--data-type=4', '--grid-spacing=3/3/feet!'])
      self.assertAlmostEqual(spacing[0], 3.0, delta=1.0e-6)

      # LTM in lower case is the same projection; with an origin it used to be refused
      upper = mosaic(tmpdir, '2226', lonlat + ['--data-type=4', '--grid-spacing=1', '--projection=LTM-120.01/39.21'])
      lower = mosaic(tmpdir, '2226', lonlat + ['--data-type=4', '--grid-spacing=1', '--projection=ltm-120.01/39.21'])
      self.assertEqual(lower[:3], upper[:3])

      # an unknown projection is an error; the exit status used to be 0
      result = subprocess.run(cmd + lonlat + ['--projection=EPSG:99999', '--grid-spacing=1', '--output=refused'],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmpdir)
      self.assertEqual(result.returncode, 12)
      self.assertIn('not found in database', result.stdout.decode())

      # WGS84 given with -J is the same as no -J
      options = lonlat + ['--data-type=4', '--grid-spacing=1']
      subprocess.check_output(cmd + options + ['--output=geographic'], stderr=subprocess.STDOUT, cwd=tmpdir)
      with open(os.path.join(tmpdir, 'geographic.asc')) as asc:
        geographic = asc.read().split('\n')[2:]
      mosaic(tmpdir, '4326', options)
      with open(os.path.join(tmpdir, 'grid.asc')) as asc:
        self.assertEqual(asc.read().split('\n')[2:], geographic)

      # in another datum (EPSG:4267, NAD27) the bounds are in that datum, and the mosaic
      # has the values of the WGS84 mosaic of the same area. The shift was calculated with
      # cs2cs from PROJ: 89 m east and 10 m north
      for datatype in ('3', '4'):
        options = ['--data-type=' + datatype, '--grid-spacing=1']
        _, _, values, _ = mosaic(tmpdir, '4326', lonlat + options)
        _, _, values27, output = mosaic(tmpdir, '4267', options +
                                        ['--bounds=-120.0108694135/-120.0099693971/39.2140881540/39.2154881571'])
        self.assertIn('Grid projection: EPSG:4267', output)
        self.assertGreater(sum(1 for v in values if v < 99990.0), 40)
        self.assertEqual(len(values), len(values27))
        for v, v27 in zip(values, values27):
          self.assertAlmostEqual(v, v27, delta=0.01)

      # an area outside the area of use of the datum is an error (EPSG:4230, European Datum 1950)
      result = subprocess.run(cmd + lonlat + ['--projection=EPSG:4230', '--grid-spacing=1', '--output=refused'],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmpdir)
      self.assertNotEqual(result.returncode, 0)
      self.assertIn('not inside the area of use', result.stdout.decode())


if __name__ == '__main__':
  unittest.main()
