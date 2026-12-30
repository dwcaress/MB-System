#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbgrid command line app."""

import os
import re
import shutil
import subprocess
import tempfile
import unittest


def read_ascii_grid(path):
  """Reads an mbgrid -G1 ascii grid, returning the list of values."""
  with open(path) as f:
    lines = f.read().split('\n')
  nx, ny = (int(v) for v in lines[2].split())
  values = [float(v) for line in lines[4:] for v in line.split()]
  assert len(values) == nx * ny
  return values


def depth_errors(path, truth):
  """Absolute errors of the grid nodes that have data, and the node count."""
  values = read_ascii_grid(path)
  errors = sorted(abs(v - truth) for v in values if v < 99990.0)
  return errors, len(values)


def built(program):
  """Whether a program was built. On Windows its file name ends in .exe."""
  return os.path.exists(program) or os.path.exists(program + '.exe')


def path_without_rm(needed):
  """PATH without the folders that hold the rm command, which Windows does not
  have, except the folder of the program needed."""
  return os.pathsep.join(folder for folder in os.environ['PATH'].split(os.pathsep)
                         if shutil.which('rm', path=folder) is None or shutil.which(needed, path=folder))


class MbGridTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbgrid'
    self.synthetic = os.path.abspath('mbcube_synthetic')
    # mbgrid and mbclean run mbinfo, mblist and mbcopy by name (mb_check_info.c):
    # use the built programs, not an installed MB-System
    path = os.environ.get('PATH', '')
    self.addCleanup(os.environ.__setitem__, 'PATH', path)
    os.environ['PATH'] = os.path.abspath('../../src/utilities') + os.pathsep + path

  def testClipWideGrid(self):
    # mb_zgrid tested whether a sounding lies inside the grid with an int product that
    # overflows on grids more than 92680 cells wide or tall: on this 100000 x 5 cell grid
    # it dropped the soundings in columns 31224 to 68777, and -C interpolated no cell
    # near them
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
           '--dimensions=100000/5', '--output-format=1']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      subprocess.check_output(cmd + ['--output=data'], stderr=subprocess.STDOUT, cwd=tmp)
      subprocess.check_output(cmd + ['--clip=200/2', '--output=clip'], stderr=subprocess.STDOUT, cwd=tmp)
      data = read_ascii_grid(os.path.join(tmp, 'data.asc'))
      clip = read_ascii_grid(os.path.join(tmp, 'clip.asc'))

    # the grids are stored column by column, 5 cells per column: columns 32000 to 67999
    middle = range(32000 * 5, 68000 * 5)
    ndata = sum(1 for m in middle if data[m] < 99990.0)
    nset = sum(1 for m in middle if clip[m] < 99990.0)
    self.assertGreater(ndata, 10)
    self.assertGreater(nset, 100 * ndata)

  def testNoArgs(self):
    cmd = [self.cmd]
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    print("\nOutput from mbgrid:\n--------------------------")
    print(output)
    self.assertIn('Unable to open data list file:', output)
    self.assertIn('datalist.mb-1', output)

  def testHelp(self):
    cmd = [self.cmd, '-h']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    print("\nOutput from mbgrid -h:\n--------------------------")
    print(output)
    self.assertIn('Version', output)
    self.assertIn('used to grid bathymetry, amplitude', output)
    self.assertIn('curvature algorithm', output)
    self.assertIn('usage:', output)
    self.assertIn('-Xextend', output)
    self.assertIn('CUBE', output)
    self.assertIn('--cube-order=exclusive|special|1a|1b|2', output)
    self.assertIn('--cube-depth-reference=sonar|surface', output)
    self.assertIn('--cube-model-c=fraction', output)
    self.assertIn('--cube-prediction=median[/factor]|gridfile', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    print("\nOutput from mbgrid -h -V -V:\n--------------------------")
    print(output)
    self.assertIn('Version', output)
    self.assertIn('used to grid bathymetry, amplitude', output)
    self.assertIn('curvature algorithm', output)
    self.assertIn('usage:', output)
    self.assertIn('-Xextend', output)
    self.assertIn('dbg2', output)
    self.assertIn('lonflip', output)
    self.assertIn('minormax_weighted_mean_threshold:', output)

  def testGridDimensions(self):
    # a grid needs at least 2 x 2 cells and at most as many cells as an int can
    # index; other grids are refused with status 12 (MB_ERROR_BAD_PARAMETER)
    # before the grid arrays are allocated
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
           '--output-format=1']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      # a cell size in degrees given without units is in meters: 6e-05 m cells,
      # about 1.9 million x 3 million of them; counts like this or 65536 x 65537
      # overflowed an int, and mbgrid crashed or could not allocate its arrays;
      # 1 x 1 cells made a grid with an infinite cell size
      for option in ('--spacing=0.00006/0.00006', '--dimensions=65536/65537', '--dimensions=1/1'):
        result = subprocess.run(cmd + [option, '--output=refused'], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, cwd=tmp)
        output = result.stdout.decode()
        self.assertEqual(result.returncode, 12, option)
        self.assertIn('Grid dimensions not usable', output)
        if option.startswith('--spacing'):
          self.assertIn('-E values without units are in meters', output)
      self.assertFalse(os.path.exists(os.path.join(tmp, 'refused.asc')))

      # with its units the same cell size makes a 23 x 28 grid from the data
      subprocess.check_output(cmd + ['--spacing=0.00006/0.00006/degrees', '--output=degrees'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      values = read_ascii_grid(os.path.join(tmp, 'degrees.asc'))
      self.assertEqual(len(values), 23 * 28)
      self.assertGreater(sum(1 for v in values if v < 99990.0), 20)

  def testBackgroundGridSize(self):
    # with a background (-K) the background points are held in arrays first allocated
    # for twice as many points as grid cells, which must not be more points than the
    # spline interpolation takes; larger grids are refused with status 12 before the
    # background is read (with 19000 x 19000 cells mbgrid could not allocate the arrays,
    # and above about 716 million cells their size wrapped around)
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      subprocess.check_output(cmd + ['--dimensions=20/20', '--output=background'], stderr=subprocess.STDOUT,
                              cwd=tmp)
      self.assertTrue(os.path.exists(os.path.join(tmp, 'background.grd')))

      result = subprocess.run(cmd + ['--dimensions=19000/19000', '--background-data=background.grd',
                                     '--output-format=1', '--output=refused'],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmp)
      output = result.stdout.decode()
      self.assertEqual(result.returncode, 12)
      self.assertIn('Grid dimensions too large for a background (-K)', output)
      self.assertIn('at most 357913940 cells', output)
      self.assertNotIn('Extracting background', output)
      self.assertFalse(os.path.exists(os.path.join(tmp, 'refused.asc')))

  @unittest.skipIf(shutil.which('gmt') is None, 'needs the gmt program')
  def testBackground(self):
    # a background (-K), resampled by gmt, fills every empty cell by spline
    # interpolation and leaves the cells set from the data as they are;
    # all background points are read, and no temporary file is left, also without the
    # rm command
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      subprocess.check_output(cmd + ['--dimensions=20/20', '--output=background'], stderr=subprocess.STDOUT,
                              cwd=tmp)
      grid = cmd + ['--spacing=0.00006/0.00006/degrees', '--output-format=1']
      subprocess.check_output(grid + ['--output=plain'], stderr=subprocess.STDOUT, cwd=tmp)
      output = subprocess.check_output(grid + ['--background-data=background.grd', '--output=filled'],
                                       stderr=subprocess.STDOUT, cwd=tmp,
                                       env=dict(os.environ, PATH=path_without_rm('gmt'))).decode()
      points = re.search(r'interpolation with (\d+) background points', output)
      self.assertIsNotNone(points, output)
      # 33 points; Windows read only 15 of them as long as it took them for text
      self.assertGreaterEqual(int(points.group(1)), 30)
      self.assertEqual([name for name in os.listdir(tmp) if name.startswith('tmpgrd')], [])
      plain = read_ascii_grid(os.path.join(tmp, 'plain.asc'))
      filled = read_ascii_grid(os.path.join(tmp, 'filled.asc'))
      self.assertEqual(len(filled), 23 * 28)
      self.assertEqual(sum(1 for v in filled if v < 99990.0), len(filled))
      data = [(p, f) for p, f in zip(plain, filled) if p < 99990.0]
      self.assertGreater(len(data), 20)
      for p, f in data:
        self.assertEqual(p, f)

  def testSplineInterpolation(self):
    # spline interpolation (-C) takes every cell set from the data as a point, fills
    # empty cells within clip cells of the data (mode 2) and leaves the cells set
    # from the data as they are
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
           '--spacing=0.00006/0.00006/degrees', '--output-format=1']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')
      subprocess.check_output(cmd + ['--output=plain'], stderr=subprocess.STDOUT, cwd=tmp)
      output = subprocess.check_output(cmd + ['--clip=3/2', '--output=clip'], stderr=subprocess.STDOUT,
                                       cwd=tmp).decode()
      plain = read_ascii_grid(os.path.join(tmp, 'plain.asc'))
      clip = read_ascii_grid(os.path.join(tmp, 'clip.asc'))
      nset = sum(1 for v in plain if v < 99990.0)
      self.assertGreater(nset, 20)
      self.assertIn('spline interpolation with %d data points' % nset, output)
      self.assertEqual(len(clip), len(plain))
      self.assertGreater(sum(1 for v in clip if v < 99990.0), 2 * nset)
      for p, c in zip(plain, clip):
        if p < 99990.0:
          self.assertEqual(p, c)

  def testSpacingUnits(self):
    # -E takes one value for both directions, the units after either value (also
    # without a slash) and the unit names in any case; a projected grid (-J)
    # converts every unit to meters. mbgrid used to ignore -E with one value,
    # read the units by their first letter ("minutes" as meters, "ARCSEC" as
    # degrees) and use the values of a projected grid as meters whatever their
    # units
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--bounds=-120.0121/-120.0108/39.2139/39.2155',
           '--output-format=1']

    def grid(tmp, options):
      # the grid without the two header lines that name the user and the time
      output = subprocess.check_output(cmd + options + ['--output=grid'], stderr=subprocess.STDOUT,
                                       cwd=tmp).decode()
      with open(os.path.join(tmp, 'grid.asc')) as f:
        return f.read().split('\n')[2:], output

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      # geographic grids
      meters, _ = grid(tmp, ['--spacing=10/10/meters'])
      self.assertEqual(meters[0].split(), ['12', '19'])
      for option in ('--spacing=10', '--spacing=10/m', '--spacing=10m', '--spacing=10/10m', '--spacing=0.01/0.01/KM',
                     '--spacing=0.01/0.01km', '--spacing=10/10/Metres'):
        self.assertEqual(grid(tmp, [option])[0], meters, option)
      arcsec, _ = grid(tmp, ['--spacing=0.3/0.3/arcsec'])
      self.assertNotEqual(arcsec[0], meters[0])
      for option in ('--spacing=0.3/arcsec', '--spacing=0.3/0.3/ARCSEC', '--spacing=0.3/0.3/sec',
                     '--spacing=0.005/0.005/minutes'):
        self.assertEqual(grid(tmp, [option])[0], arcsec, option)

      # an unknown word is read as before, by its first letter, with a warning
      unknown, output = grid(tmp, ['--spacing=10/10/metric'])
      self.assertEqual(unknown, meters)
      self.assertIn('units "metric" (-E) are not known; read as meters', output)

      # projected grids: every unit is converted to meters, angles at the central
      # latitude; 0.36 arcsec are about 8.6 m east-west and 11.1 m north-south
      projected = ['--projection=UTM10N']
      meters, _ = grid(tmp, projected + ['--spacing=10/10/meters'])
      for option in ('--spacing=10', '--spacing=0.01/0.01/km', '--spacing=0.01/km', '--spacing=0.01/0.01km',
                     '--spacing=32.808398950131235/32.808398950131235/feet'):
        self.assertEqual(grid(tmp, projected + [option])[0], meters, option)
      _, output = grid(tmp, projected + ['--spacing=0.36/0.36/arcsec'])
      lines = output.split('\n')
      spacing = [line.split() for line in lines if line.startswith('Specified E') or line.startswith('Specified N')]
      self.assertEqual([s[-1] for s in spacing], ['meters', 'meters'])
      self.assertAlmostEqual(float(spacing[0][-2]), 8.6, delta=0.1)
      self.assertAlmostEqual(float(spacing[1][-2]), 11.1, delta=0.1)

      # an argument that cannot be read stops mbgrid (it used to be ignored)
      for option in ('--spacing=abc', '--spacing=10m/20m'):
        result = subprocess.run(cmd + [option, '--output=refused'], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, cwd=tmp)
        self.assertEqual(result.returncode, 9, option)
        self.assertIn('Invalid grid spacing option: ' + option, result.stdout.decode())

  def testProjectionInFeet(self):
    # a projection in feet (EPSG:2226, California zone 2 in US survey feet) gives the
    # grids of the same projection in meters (EPSG:26942) with the bounds and the cell
    # spacing in feet. mbgrid used to take the feet as meters: -E1/1/meters made cells
    # of 1 foot, and the footprint (-F5, -F6) and CUBE (-F9) algorithms mixed feet
    # with depths in meters
    foot = 1200.0 / 3937.0
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--output-format=1']
    lonlat = ['--bounds=-120.0119/-120.0110/39.2140/39.2154']

    def grid(tmp, epsg, options, root='grid'):
      # the bounds, cell spacing and values of the grid
      output = subprocess.check_output(cmd + ['--projection=EPSG:' + epsg, '--output=' + root] + options,
                                       stderr=subprocess.STDOUT, cwd=tmp).decode()
      path = os.path.join(tmp, root + '.asc')
      with open(path) as f:
        lines = f.read().split('\n')
      nx, ny = (int(v) for v in lines[2].split())
      bounds = [float(v) for v in lines[3].split()]
      spacing = [(bounds[1] - bounds[0]) / (nx - 1), (bounds[3] - bounds[2]) / (ny - 1)]
      return bounds, spacing, read_ascii_grid(path), output

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      for options in (['--algorithm=1'], ['--algorithm=2'], ['--algorithm=5'], ['--algorithm=6'], ['--algorithm=9'],
                      ['--algorithm=1', '--shift=10/20'], ['--algorithm=1', '--shift=10/20/2']):
        options = lonlat + ['--spacing=1/1/meters!'] + options
        bounds, spacing, meters, _ = grid(tmp, '26942', options)
        bounds_ft, spacing_ft, feet, output = grid(tmp, '2226', options)
        self.assertIn('Projection units: US survey feet', output)
        for i in range(4):
          self.assertAlmostEqual(bounds_ft[i] * foot, bounds[i], delta=0.001, msg=str(options))
        for i in range(2):
          self.assertAlmostEqual(spacing[i], 1.0, delta=0.0001)
          self.assertAlmostEqual(spacing_ft[i], 1.0 / foot, delta=0.0001)
        self.assertGreater(sum(1 for v in meters if v < 99990.0), 40, str(options))
        self.assertEqual(len(feet), len(meters))
        for m, ft in zip(meters, feet):
          self.assertAlmostEqual(m, ft, delta=0.02, msg=str(options))

      # feet are the feet of the projection; values without units are meters
      _, spacing, _, _ = grid(tmp, '2226', lonlat + ['--spacing=3/3/feet!'])
      self.assertAlmostEqual(spacing[0], 3.0, delta=1.0e-6)
      _, spacing, _, _ = grid(tmp, '2226', lonlat + ['--spacing=2!'])
      self.assertAlmostEqual(spacing[0], 2.0 / foot, delta=0.0001)

      # bounds as eastings and northings are in the units of the projection
      bounds, _, _, _ = grid(tmp, '2226', ['--bounds=7124892/7125158/2210101/2210617', '--spacing=1/1/meters'])
      for value, expected in zip(bounds, (7124892.0, 7125158.0, 2210101.0, 2210617.0)):
        self.assertAlmostEqual(value, expected, delta=0.001)

      # LTM in lower case is the same projection; with an origin it used to be refused
      local, _, _, _ = grid(tmp, '2226', lonlat + ['--spacing=1', '--projection=LTM-120.01/39.21'])
      lower, _, _, _ = grid(tmp, '2226', lonlat + ['--spacing=1', '--projection=ltm-120.01/39.21'])
      self.assertEqual(lower, local)
      self.assertLess(abs(lower[0]), 1000.0)

      # WGS84 given with -J is the same as no -J
      subprocess.check_output(cmd + lonlat + ['--spacing=1', '--output=geographic'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(os.path.join(tmp, 'geographic.asc')) as f:
        geographic = f.read().split('\n')[2:]
      grid(tmp, '4326', lonlat + ['--spacing=1'])
      with open(os.path.join(tmp, 'grid.asc')) as f:
        self.assertEqual(f.read().split('\n')[2:], geographic)

  def testGeographicDatum(self):
    # a geographic coordinate system in another datum (EPSG:4267, NAD27): the bounds
    # are in that datum, and the grid has the values of the WGS84 grid of the same area.
    # The shift was calculated with cs2cs from PROJ: 89 m east and 10 m north
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    swath = 'tahoe_98_134.0.em1000.mb51'
    cmd = [os.path.abspath(self.cmd), '--input=datalist.mb-1', '--spacing=1']
    wgs84 = ['--bounds=-120.0119/-120.0110/39.2140/39.2154']
    nad27 = ['--bounds=-120.0108694135/-120.0099693971/39.2140881540/39.2154881571', '--projection=EPSG:4267']
    wide = ['--bounds=-120.016/-120.007/39.211/39.219', '--spacing=5', '--clip=20', '--algorithm=1']
    wide27 = ['--bounds=-120.0149694/-120.0059693/39.2110881/39.2190881', '--projection=EPSG:4267',
              '--spacing=5', '--clip=20', '--algorithm=1']

    with tempfile.TemporaryDirectory() as tmp:
      shutil.copy(os.path.join(testdata, swath), tmp)
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as datalist:
        datalist.write(swath + ' 51\n')

      def grid(options):
        output = subprocess.check_output(cmd + options + ['--output-format=1', '--output=grid'],
                                         stderr=subprocess.STDOUT, cwd=tmp).decode()
        return read_ascii_grid(os.path.join(tmp, 'grid.asc')), output

      def compare(options, options27, delta, name):
        values, _ = grid(wgs84 + options)
        values27, output = grid(nad27 + options27)
        self.assertIn('Grid projection: EPSG:4267', output)
        self.assertGreater(sum(1 for v in values if v < 99990.0), 40, name)
        self.assertEqual(len(values), len(values27))
        for v, v27 in zip(values, values27):
          self.assertAlmostEqual(v, v27, delta=delta, msg=name)

      for algorithm in ('1', '2', '6', '9'):
        options = ['--algorithm=' + algorithm]
        compare(options, options, 0.01, 'algorithm ' + algorithm)

      # a CUBE predicted surface in either datum
      for root, options in (('wide', wide), ('wide27', wide27)):
        subprocess.check_output(cmd + options + ['--output=' + root], stderr=subprocess.STDOUT, cwd=tmp)
      cube = ['--algorithm=9', '--cube-extractor=predicted']
      compare(cube + ['--cube-prediction=wide.grd'], cube + ['--cube-prediction=wide27.grd'], 0.1, 'predictions')
      compare(cube + ['--cube-prediction=wide27.grd'], cube + ['--cube-prediction=wide.grd'], 0.1, 'other predictions')

      # without -R the bounds are those of the data, converted to the datum
      _, output = grid(['--algorithm=1', '--projection=EPSG:4267'])
      self.assertGreater(int(re.search(r'Bins set using data: +(\d+)', output).group(1)), 40)

      # an area outside the area of use of the datum is an error (EPSG:4230, European Datum 1950)
      result = subprocess.run(cmd + wgs84 + ['--algorithm=1', '--projection=EPSG:4230', '--output=refused'],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=tmp)
      self.assertNotEqual(result.returncode, 0)
      self.assertIn('not inside the area of use', result.stdout.decode())

  def testCubeInvalidOption(self):
    cmd = [self.cmd, '-F9', '--cube-order=4']
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = result.stdout.decode()
    self.assertNotEqual(0, result.returncode)
    self.assertIn('Invalid CUBE option: --cube-order=4', output)

  def testCubeOrderOfOtherEdition(self):
    # Order 3 exists only in edition 4 (and the CCOM table), Order 1a only
    # in editions 5 and 6, Exclusive Order only in edition 6
    bounds = ['-R-124.51/-124.49/40.79/40.81', '-E10/10/meters']
    for options, message in ((['--cube-order=3'], 'IHO S-44 edition 6 has no order 3'),
                             (['--cube-iho-edition=4', '--cube-order=1a'], 'IHO S-44 edition 4 has no order 1a'),
                             (['--cube-iho-edition=5', '--cube-order=exclusive'], 'IHO S-44 edition 5 has no order exclusive'),
                             (['--cube-iho-ccom', '--cube-order=1b'], 'errmod_iho table (--cube-iho-ccom) has no order 1b'),
                             (['--cube-iho-ccom', '--cube-iho-edition=4'], 'cannot be combined'),
                             (['--cube-iho-edition=3'], 'Invalid CUBE option: --cube-iho-edition=3')):
      cmd = [self.cmd, '-F9'] + options + bounds
      result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
      output = result.stdout.decode()
      self.assertNotEqual(0, result.returncode, options)
      self.assertIn(message, output)

  def testCubeIhoEdition(self):
    # the selected edition and order are reported before the data are read
    bounds = ['-R-124.51/-124.49/40.79/40.81', '-E10/10/meters']
    for options, message in ((['--cube-iho-edition=4', '--cube-order=3'],
                              'IHO S-44 Ed. 4 Order 3 (TVU a 1.000 m, b 0.0230; THU 150.0 m + 5% of depth)'),
                             (['--cube-iho-edition=5', '--cube-order=2'],
                              'IHO S-44 Ed. 5 Order 2 (TVU a 1.000 m, b 0.0230; THU 20.0 m + 10% of depth)'),
                             (['--cube-order=2', '--cube-iho-edition=4'],
                              'IHO S-44 Ed. 4 Order 2 (TVU a 1.000 m, b 0.0230; THU 20.0 m + 5% of depth)'),
                             (['--cube-iho-ccom', '--cube-order=special'],
                              'CCOM errmod_iho Special Order (TVU a 0.200 m, b 0.0075; THU 2.0 m + 0% of depth)')):
      cmd = [self.cmd, '-F9'] + options + bounds
      result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
      self.assertIn('Sounding uncertainty:   ' + message, result.stdout.decode())

  def testCubeRejectsAmplitude(self):
    cmd = [self.cmd, '-F9', '-A3', '-R-124.51/-124.49/40.79/40.81', '-E10/10/meters']
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = result.stdout.decode()
    self.assertNotEqual(0, result.returncode)
    self.assertIn('only available for bathymetry and topography', output)

  def testCubeRejectsTimeDifference(self):
    cmd = [self.cmd, '-F9', '-U10', '-R-124.51/-124.49/40.79/40.81', '-E10/10/meters']
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = result.stdout.decode()
    self.assertNotEqual(0, result.returncode)
    self.assertIn('cannot be used with CUBE gridding', output)

  def runCube(self, tmp, seafloor, depth, sensordepth, root, options):
    """Writes synthetic swath data and grids it as -G1 ascii grids."""
    swath = os.path.join(tmp, root + '.mb71')
    datalist = os.path.join(tmp, root + '_datalist.mb-1')
    subprocess.check_output([self.synthetic, swath, seafloor, str(depth), str(sensordepth)])
    with open(datalist, 'w') as f:
      f.write(swath + ' 71\n')
    cmd = [os.path.abspath(self.cmd), '-I' + datalist, '-O' + os.path.join(tmp, root), '-A1', '-G1'] + options
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmp).decode()
    print('\nOutput from ' + ' '.join(cmd) + ':\n--------------------------')
    print(output)
    return output

  def testCubeFlatSeafloor(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      output = self.runCube(tmp, 'flat', 100, 0, 'flat', ['-F9', '-E2/2/meters', '-M'])
      self.assertIn('CUBE (Combined Uncertainty and Bathymetric Estimator)', output)
      self.assertIn('Sounding uncertainty:   IHO S-44 Ed. 6 Order 2', output)
      errors, nnodes = depth_errors(os.path.join(tmp, 'flat.asc'), 100.0)
      self.assertGreater(len(errors), 0.85 * nnodes)
      self.assertLess(errors[-1], 0.25)
      for suffix in ('_num', '_sd', '_nhyp', '_strength'):
        self.assertTrue(os.path.exists(os.path.join(tmp, 'flat' + suffix + '.asc')), suffix)
      nhyp = read_ascii_grid(os.path.join(tmp, 'flat_nhyp.asc'))
      strength = read_ascii_grid(os.path.join(tmp, 'flat_strength.asc'))
      depth = read_ascii_grid(os.path.join(tmp, 'flat.asc'))
      for k, z in enumerate(depth):
        if z < 99990.0:
          self.assertGreaterEqual(nhyp[k], 1.0)
          self.assertGreaterEqual(strength[k], 0.0)
          self.assertLessEqual(strength[k], 5.0)

  def testCubeRejectsSpikes(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      self.runCube(tmp, 'spikes', 100, 0, 'cube', ['-F9', '-E2/2/meters'])
      self.runCube(tmp, 'spikes', 100, 0, 'median', ['-F2', '-E2/2/meters'])
      cube_errors, _ = depth_errors(os.path.join(tmp, 'cube.asc'), 100.0)
      median_errors, _ = depth_errors(os.path.join(tmp, 'median.asc'), 100.0)
      # 99th percentile of the node errors
      self.assertLess(cube_errors[int(0.99 * len(cube_errors))], 0.3)
      self.assertGreater(median_errors[int(0.99 * len(median_errors))], 1.0)

  def testCubePredictedRuleNeedsPrediction(self):
    cmd = [self.cmd, '-F9', '--cube-extractor=predicted', '-R-124.51/-124.49/40.79/40.81', '-E10/10/meters']
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = result.stdout.decode()
    self.assertNotEqual(0, result.returncode)
    self.assertIn('needs a predicted surface', output)

  def testCubeMedianPrediction(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      # sparse data (a few soundings per 2 m node): the median is taken on a
      # grid four times coarser, so single spikes do not become predictions
      output = self.runCube(tmp, 'spikes', 100, 0, 'pred',
                            ['-F9', '-E2/2/meters', '--cube-prediction=median/4', '--cube-extractor=predicted'])
      self.assertIn('Predicted surface:      median of the soundings nearest to each node', output)
      self.assertIn('4 times the node spacing', output)
      self.assertIn('data points used for the median predicted surface', output)
      self.assertIn('Predicted surface set at', output)
      errors, _ = depth_errors(os.path.join(tmp, 'pred.asc'), 100.0)
      self.assertLess(errors[int(0.99 * len(errors))], 0.3)

  def testCubeGridTitle(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    if shutil.which('gmt') is None:
      self.skipTest('gmt not found')
    with tempfile.TemporaryDirectory() as tmp:
      self.runCube(tmp, 'flat', 100, 0, 'title', ['-F9', '-E4/4/meters', '-G3', '--cube-iho-edition=5',
                                                  '--cube-order=1a'])
      info = subprocess.check_output(['gmt', 'grdinfo', os.path.join(tmp, 'title.grd')]).decode()
      self.assertIn('Bathymetry Grid (CUBE, IHO S-44 Ed. 5 Order 1a)', info)

  def testCubeDepthBelowSonar(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      # AUV 50 m above a 3000 m seafloor with spikes: uncertainties scaled by
      # the depth below the sonar reject the spikes, uncertainties scaled by
      # the full water depth let them bias the surface
      options = ['-F9', '-E4/4/meters', '--cube-order=special']
      self.runCube(tmp, 'spikes', 3000, 2950, 'sonar', options)
      self.runCube(tmp, 'spikes', 3000, 2950, 'surface', options + ['--cube-depth-reference=surface'])
      sonar_errors, _ = depth_errors(os.path.join(tmp, 'sonar.asc'), 3000.0)
      surface_errors, _ = depth_errors(os.path.join(tmp, 'surface.asc'), 3000.0)
      self.assertLess(sonar_errors[-1], 0.3)
      self.assertGreater(surface_errors[-1], 1.0)

  def testCubePredictionGridSign(self):
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      # a grid of heights (-A2) is the predicted surface of a topography
      # grid, but not of a bathymetry grid (-A1)
      swath = os.path.join(tmp, 'flat.mb71')
      datalist = os.path.join(tmp, 'flat_datalist.mb-1')
      subprocess.check_output([self.synthetic, swath, 'flat', '100', '0'])
      with open(datalist, 'w') as f:
        f.write(swath + ' 71\n')
      cmd = [os.path.abspath(self.cmd), '-I' + datalist]
      subprocess.check_output(cmd + ['-O' + os.path.join(tmp, 'height'), '-A2', '-F2', '-E4/4/meters'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      cube = cmd + ['-F9', '-E2/2/meters', '-G1', '--cube-prediction=' + os.path.join(tmp, 'height.grd')]
      result = subprocess.run(cube + ['-A1', '-O' + os.path.join(tmp, 'bathymetry')], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, cwd=tmp)
      self.assertEqual(12, result.returncode)  # MB_ERROR_BAD_PARAMETER
      self.assertIn('with -A1 its values must be depths (positive down)', result.stdout.decode())
      result = subprocess.run(cube + ['-A2', '-O' + os.path.join(tmp, 'topography')], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, cwd=tmp)
      self.assertEqual(0, result.returncode)
      self.assertIn('Predicted surface set at', result.stdout.decode())

  def testListOfFilesWithBlanks(self):
    # mbgrid lists the files that it used in a datalist named after the grid; with
    # blanks in their paths, gridding that datalist makes the same grid again
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', 'mb51')
    options = ['--bounds=-120.0121/-120.0108/39.2139/39.2155', '--dimensions=23/28', '--output-format=1']
    with tempfile.TemporaryDirectory() as tmp:
      survey = os.path.join(tmp, 'lake survey')
      os.mkdir(survey)
      shutil.copy(os.path.join(testdata, 'tahoe_98_134.0.em1000.mb51'), os.path.join(survey, 'line 134.mb51'))
      with open(os.path.join(survey, 'datalist.mb-1'), 'w') as datalist:
        datalist.write('line 134.mb51 51\n')
      grids = []
      for datalist, root in ((os.path.join(survey, 'datalist.mb-1'), 'first'), ('first.mb-1', 'second')):
        subprocess.check_output([os.path.abspath(self.cmd), '--input=' + datalist, '--output=' + root] + options,
                                stderr=subprocess.STDOUT, cwd=tmp)
        grids.append(read_ascii_grid(os.path.join(tmp, root + '.asc')))
    self.assertGreater(sum(1 for v in grids[0] if v < 99990.0), 20)
    self.assertEqual(grids[0], grids[1])

  def testFootprintGriddingOutputInSubfolder(self):
    # the second pass of -F5, -F7 and -F8 must read the input datalist, not
    # the output datalist, whose relative entries do not resolve from its folder
    if not built(self.synthetic):
      self.skipTest('mbcube_synthetic not built')
    with tempfile.TemporaryDirectory() as tmp:
      subprocess.check_output([self.synthetic, os.path.join(tmp, 'flat.mb71'), 'flat', '100', '0'])
      with open(os.path.join(tmp, 'datalist.mb-1'), 'w') as f:
        f.write('flat.mb71 71\n')
      os.mkdir(os.path.join(tmp, 'grids'))
      for algorithm in ('5', '7', '8'):
        cmd = [os.path.abspath(self.cmd), '-Idatalist.mb-1', '-Ogrids/flat' + algorithm, '-A1', '-G1',
               '-F' + algorithm, '-E4/4/meters']
        output = subprocess.check_output(cmd, stderr=subprocess.STDOUT, cwd=tmp).decode()
        self.assertNotIn('\n0 total data points processed', output, algorithm)
        values = read_ascii_grid(os.path.join(tmp, 'grids', 'flat' + algorithm + '.asc'))
        self.assertGreater(len([v for v in values if v < 99990.0]), 0.5 * len(values), algorithm)


if __name__ == '__main__':
  unittest.main()
