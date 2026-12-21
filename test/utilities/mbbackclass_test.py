#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests for mbbackclass command line app."""

import os
import re
import shutil
import subprocess
import tempfile
import unittest

# synthetic level grid: three bands of constant level from west to east
WEST, EAST, SOUTH, NORTH, INC = 10.0, 10.03, 54.0, 54.01, 0.0002
BANDS = ((10.01, -25.0), (10.02, -20.0), (None, -15.0))


def band_level(lon, offset=0.0):
  for edge, level in BANDS:
    if edge is None or lon < edge:
      return level + offset
  return None


class MbbackclassTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbbackclass'
    self.tmp = tempfile.TemporaryDirectory()

  def tearDown(self):
    self.tmp.cleanup()

  def path(self, name):
    return os.path.join(self.tmp.name, name)

  def make_grid(self, name, offset=0.0, south=SOUTH, value=None):
    xyz = self.path(name + '.xyz')
    nx = int(round((EAST - WEST) / INC)) + 1
    ny = int(round((NORTH - SOUTH) / INC)) + 1
    with open(xyz, 'w') as f:
      for j in range(ny):
        for i in range(nx):
          lon = WEST + i * INC
          lat = south + j * INC
          z = value(lon, lat) if value else band_level(lon, offset)
          f.write('%.6f %.6f %.3f\n' % (lon, lat, z))
    grid = self.path(name + '.grd')
    subprocess.run(['gmt', 'xyz2grd', xyz, '-R%.4f/%.4f/%.4f/%.4f' % (WEST, EAST, south, south + NORTH - SOUTH),
                    '-I%.4f' % INC, '-G' + grid], check=True, capture_output=True)
    return grid

  def grid_value(self, grid, lon, lat):
    # value of the grid node nearest to lon, lat (as gmt grdtrack -nn); read with gmt grd2xyz
    # because grdtrack cuts its -G grid name at a blank, which a temporary folder may contain
    out = subprocess.run(['gmt', 'grd2xyz', grid], check=True, capture_output=True, text=True).stdout
    nearest = None
    for line in out.splitlines():
      x, y, z = (float(v) for v in line.split()[:3])
      d = (x - lon) ** 2 + (y - lat) ** 2
      if nearest is None or d < nearest[0]:
        nearest = (d, z)
    return nearest[1]

  def write_samples(self, rows, header='id,lon,lat,label'):
    path = self.path('samples.csv')
    with open(path, 'w') as f:
      f.write('# synthetic samples\n' + header + '\n')
      for row in rows:
        f.write(row + '\n')
    return path

  def run_cmd(self, args):
    return subprocess.run([self.cmd] + args, capture_output=True, text=True)

  def testHelp(self):
    out = self.run_cmd(['-H'])
    self.assertEqual(0, out.returncode)
    self.assertIn('--samples=file {-Sfile}', out.stderr)
    self.assertIn('--level-grid=file {-Ifile}', out.stderr)
    self.assertIn('--theme-grid=file {-Tfile}', out.stderr)
    self.assertIn('--combine {-M}', out.stderr)
    self.assertIn('--group-column=name {-Kname}', out.stderr)
    self.assertIn('--training-areas=file {-Yfile}', out.stderr)

  def testUsage(self):
    # needs a sample file and exactly one of --label-column and --grain-columns
    self.assertNotEqual(0, self.run_cmd(['--label-column=label']).returncode)
    out = self.run_cmd(['--samples=x.csv', '--label-column=a', '--grain-columns=g,s,m'])
    self.assertNotEqual(0, out.returncode)
    self.assertIn('usage', out.stderr)
    self.assertNotEqual(0, self.run_cmd(['--samples=x.csv', '--label-column=a', '--smooth=4']).returncode)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testLabels(self):
    grid = self.make_grid('level')
    # three samples per band, and one "sand" sample in the mud band; a quoted
    # comment with a comma and a line break; a row without a position
    rows = ['m%d,10.005,%.4f,mud' % (k, 54.002 + 0.003 * k) for k in range(3)]
    rows += ['s%d,10.015,%.4f,sand' % (k, 54.002 + 0.003 * k) for k in range(3)]
    rows += ['c%d,10.025,%.4f,"gravel"' % (k, 54.002 + 0.003 * k) for k in range(3)]
    rows += ['odd,10.005,54.005,sand', 'far,11.0,54.005,mud', 'nopos,,54.005,mud']
    samples = self.write_samples(rows, 'id,lon,lat,label,comment')
    with open(samples) as f:
      text = f.read()
    with open(samples, 'w') as f:
      f.write(text.replace('odd,10.005,54.005,sand', 'odd,10.005,54.005,sand,"first try, empty\nsecond try ok"'))
    root = self.path('out')
    out = self.run_cmd(['--samples=' + samples, '--label-column=label', '--level-grid=' + grid,
                        '--output=' + root])
    self.assertEqual(0, out.returncode, out.stderr)
    with open(root + '_report.txt') as f:
      report = f.read()
    self.assertIn('12 rows; 11 with a position and a class; 1 without a position', report)
    self.assertIn('Used: 10 samples with a level in every level grid; 1 outside all areas', report)
    # class means: mud -25, sand (3 x -20 - 25) / 4, coarse -15
    self.assertRegex(report, r'mud +mean +-25\.00 dB')
    self.assertRegex(report, r'sand +mean +-21\.25 dB')
    self.assertRegex(report, r'gravel +mean +-15\.00 dB')
    self.assertIn('mud | -23.12 | sand; sand | -18.12 | gravel', report)
    # leave-one-out: only the "sand" sample in the mud band is predicted wrong;
    # kappa = (0.9 - 0.33) / (1 - 0.33)
    self.assertIn('leave-one-out: 10 samples, accuracy 0.90', report)
    self.assertIn('kappa 0.85', report)
    matrix = re.search(r'confusion matrix.*\n.*\n(.*)\n(.*)\n(.*)\n', report)
    self.assertEqual(['mud', '3', '0', '0'], matrix.group(1).split())
    self.assertEqual(['sand', '1', '3', '0'], matrix.group(2).split())
    self.assertEqual(['gravel', '0', '0', '3'], matrix.group(3).split())
    # class map: class numbers in order of appearance in the sample file
    self.assertEqual(1, self.grid_value(root + '_level.grd', 10.005, 54.005))
    self.assertEqual(2, self.grid_value(root + '_level.grd', 10.015, 54.005))
    self.assertEqual(3, self.grid_value(root + '_level.grd', 10.025, 54.005))
    with open(root + '_samples.txt') as f:
      lines = [l.split('\t') for l in f.read().splitlines() if not l.startswith('#')]
    odd = [l for l in lines if l[0] == 'odd'][0]
    self.assertEqual(['sand', '-25.000', 'mud', 'used'], [odd[4], odd[5], odd[6], odd[7]])
    far = [l for l in lines if l[0] == 'far'][0]
    self.assertEqual('outside', far[-1])
    # colour table: one colour per class with its name, no "no samples" entry
    # without themes; the positions of the 10 samples used; the plot command
    with open(root + '.cpt') as f:
      cpt = [l.split('\t') for l in f.read().splitlines() if not l.startswith('#')]
    self.assertEqual([['1', '31/119/180', ';mud'], ['2', '255/127/14', ';sand'], ['3', '44/160/44', ';gravel'],
                      ['N', '255/255/255']], cpt)
    with open(root + '_samples.xy') as f:
      self.assertEqual(10, len([l for l in f if not l.startswith('#')]))
    self.assertIn('mbm_grdplot -I%s_level.grd -G1 -W%s.cpt -MXSc0.15 -MXGblack -MXI%s_samples.xy -O%s_level_plot'
                  % (root, root, root, root), out.stdout)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testGrainSizesAreasAndLevelGrids(self):
    # two areas; two level grids per area, the second 1 dB brighter
    a1, a1b = self.make_grid('a1'), self.make_grid('a1b', 1.0)
    a2, a2b = self.make_grid('a2', 0.0, 55.0), self.make_grid('a2b', 1.0, 55.0)
    # gravel/mud rule 5/10: gravel 20 -> coarse; mud 40 -> mud-rich; else sand
    rows = []
    for k in range(3):
      rows.append('A%d;10.005;%.4f;0;40;60' % (k, 54.002 + 0.003 * k))
      rows.append('B%d;10.025;%.4f;20;5;75' % (k, 54.002 + 0.003 * k))
      rows.append('C%d;10.015;%.4f;0;5;95' % (k, 55.002 + 0.003 * k))
    with open(self.path('grain.txt'), 'w') as f:
      f.write('NAME\tLONGITUDE\tLATITUDE\tGRAVEL\tMUD\tSAND\n')
      for row in rows:
        f.write(row.replace(';', '\t') + '\n')
    root = self.path('g')
    out = self.run_cmd(['--samples=' + self.path('grain.txt'), '--grain-columns=GRAVEL,SAND,MUD',
                        '--id-column=NAME', '--area=north', '--level-grid=' + a2, '--level-grid=' + a2b,
                        '--area=south', '--level-grid=' + a1, '--level-grid=' + a1b, '--output=' + root])
    self.assertEqual(0, out.returncode, out.stderr)
    with open(root + '_report.txt') as f:
      report = f.read()
    self.assertIn('Area north: 3 samples used', report)
    self.assertIn('Area south: 6 samples used', report)
    self.assertRegex(report, r'mud-rich +mean +-25\.00 dB')
    self.assertRegex(report, r'sand +mean +-20\.00 dB')
    self.assertRegex(report, r'coarse +mean +-15\.00 dB')
    self.assertRegex(report, r'mud-rich +mean +-24\.00 dB')
    self.assertEqual(2, report.count('leave-one-out: 9 samples, accuracy 1.00'))
    self.assertIn('level grid 2 than with level grid 1: none', report)
    self.assertEqual(2, self.grid_value(root + '_north_level.grd', 10.015, 55.005))
    self.assertEqual(3, self.grid_value(root + '_south_level.grd', 10.025, 54.005))
    # the grain size classes have fixed colours
    with open(root + '.cpt') as f:
      cpt = f.read()
    self.assertIn('1\t123/93/58\t;mud-rich\n2\t242/210/122\t;sand\n3\t217/83/79\t;coarse\n', cpt)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testThemes(self):
    level = self.make_grid('level')

    def theme(lon, lat):
      # themes 1 and 2 in the west and middle bands; the east band split
      # from south to north into themes 3, 4 and 5
      if lon < 10.0099:
        return 1
      if lon < 10.0199:
        return 2
      return 3 if lat < 54.005 else (4 if lat < 54.009 else 5)
    themes = self.make_grid('themes', value=theme)
    rows = ['m%d,10.005,%.3f,mud' % (k, lat) for k, lat in enumerate((54.002, 54.005, 54.008))]
    rows += ['s%d,10.015,%.3f,sand' % (k, lat) for k, lat in enumerate((54.002, 54.005, 54.008))]
    rows += ['c%d,10.025,%.3f,coarse' % (k, lat) for k, lat in enumerate((54.001, 54.002, 54.003))]
    rows += ['alone,10.025,54.007,coarse']
    samples = self.write_samples(rows)
    root = self.path('t')
    out = self.run_cmd(['--samples=' + samples, '--label-column=label', '--level-grid=' + level,
                        '--theme-grid=' + themes, '--output=' + root])
    self.assertEqual(0, out.returncode, out.stderr)
    with open(root + '_report.txt') as f:
      report = f.read()
    themes_part = report[report.index('Themes, all areas'):]
    # the sample alone in theme 4 cannot be predicted from its theme
    self.assertIn('leave-one-out: 9 samples, accuracy 1.00', themes_part)
    self.assertIn('not predictable: 1 samples alone in their theme, 0 without a theme', themes_part)
    self.assertRegex(report, r'\n +5 +\d+ +[\d.]+ % +0/0/0 +none \(no samples')
    self.assertRegex(report, r'\n +4 +\d+ +[\d.]+ % +0/0/1 +coarse')
    # theme map: the class of each theme's samples, 0 where a theme has none
    self.assertEqual(1, self.grid_value(root + '_theme.grd', 10.005, 54.005))
    self.assertEqual(2, self.grid_value(root + '_theme.grd', 10.015, 54.005))
    self.assertEqual(3, self.grid_value(root + '_theme.grd', 10.025, 54.007))
    self.assertEqual(0, self.grid_value(root + '_theme.grd', 10.025, 54.0098))
    with open(root + '_samples.txt') as f:
      lines = [l.split('\t') for l in f.read().splitlines() if not l.startswith('#')]
    alone = [l for l in lines if l[0] == 'alone'][0]
    self.assertEqual(['4', '-', 'used'], alone[-3:])
    with open(root + '.cpt') as f:
      cpt = f.read()
    self.assertIn('0\t200/200/200\t;no samples\n', cpt)
    self.assertIn('-I%s_theme.grd' % root, out.stdout)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testRadiusIsACircle(self):
    # -10 dB within about 50 m of a position, -30 dB outside: most cells of
    # the square around the circle's corners are outside
    lon0, lat0 = 10.015, 54.005

    def value(lon, lat):
      x, y = (lon - lon0) * 111320.0 * 0.5877, (lat - lat0) * 110540.0
      return -10.0 if x * x + y * y <= 50.0 ** 2 else -30.0
    grid = self.make_grid('disc', value=value)
    samples = self.write_samples(['a,%f,%f,x' % (lon0, lat0)])

    def level(radius):
      out = self.run_cmd(['--samples=' + samples, '--label-column=label', '--level-grid=' + grid, '--smooth=0',
                          '--radius=%.1f' % radius, '--output=' + self.path('r')])
      self.assertEqual(0, out.returncode, out.stderr)
      with open(self.path('r_samples.txt')) as f:
        return float([l for l in f if not l.startswith('#')][0].split('\t')[5])
    # the disc fills 0.60 of a circle of 64.5 m radius but less than half of
    # the square around it
    self.assertEqual(-10.0, level(64.5))
    self.assertEqual(-30.0, level(90.0))

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testGroups(self):
    grid = self.make_grid('level')
    # station S1 holds both gravel samples: left out together, gravel cannot
    # be predicted any more, while leave-one-out predicts each from the other
    rows = ['m1,10.005,54.002,mud,S2', 'm2,10.005,54.005,mud,S3', 'm3,10.005,54.008,mud,',
            'c1,10.025,54.002,gravel,S1', 'c2,10.025,54.003,gravel,S1']
    samples = self.write_samples(rows, 'id,lon,lat,label,station')
    args = ['--samples=' + samples, '--label-column=label', '--level-grid=' + grid, '--output=' + self.path('g')]
    out = self.run_cmd(args)
    self.assertEqual(0, out.returncode, out.stderr)
    with open(self.path('g_report.txt')) as f:
      self.assertIn('leave-one-out: 5 samples, accuracy 1.00', f.read())
    out = self.run_cmd(args + ['--group-column=station'])
    self.assertEqual(0, out.returncode, out.stderr)
    with open(self.path('g_report.txt')) as f:
      report = f.read()
    self.assertIn('Groups from column station: 4;', report)
    self.assertIn('leave-one-group-out: 5 samples, accuracy 0.60', report)
    out = self.run_cmd(args + ['--group-column=none'])
    self.assertNotEqual(0, out.returncode)
    self.assertIn('lacks a column', out.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make the synthetic grids')
  def testCombineAndTrainingAreas(self):
    # two frequencies share a strong pattern in latitude, 0 to 8 dB; the two
    # classes differ only by 2 dB in the difference of the frequencies, so
    # neither frequency alone tells them apart but both together do
    def pattern(lat):
      return 8.0 * (lat - SOUTH) / (NORTH - SOUTH)

    def low(lon, lat):
      return -30.0 + pattern(lat)

    def high(lon, lat):
      return -25.0 + pattern(lat) + (2.0 if lon > 10.015 else 0.0)
    f1, f2 = self.make_grid('f1', value=low), self.make_grid('f2', value=high)
    lats = [54.0015 + 0.001 * k for k in range(8)]
    rows = ['a%d,10.005,%.4f,west' % (k, lat) for k, lat in enumerate(lats)]
    rows += ['b%d,10.025,%.4f,east' % (k, lat) for k, lat in enumerate(lats)]
    rows += ['in,10.0125,54.005,west']
    samples = self.write_samples(rows)
    # the class east has two types, in two polygons
    with open(self.path('areas.txt'), 'w') as f:
      f.write('# training areas\n> west\n10.011 54.001\n10.014 54.001\n10.014 54.009\n10.011 54.009\n')
      f.write('> dark = East\n10.016 54.001\n10.019 54.001\n10.019 54.004\n10.016 54.004\n')
      f.write('> bright = East\n10.016 54.006\n10.019 54.006\n10.019 54.009\n10.016 54.009\n')
    root = self.path('c')
    args = ['--samples=' + samples, '--label-column=label', '--level-grid=' + f1, '--output=' + root]
    self.assertNotEqual(0, self.run_cmd(args + ['--combine']).returncode)
    args += ['--level-grid=' + f2, '--training-areas=' + self.path('areas.txt')]
    out = self.run_cmd(args + ['--combine'])
    self.assertEqual(0, out.returncode, out.stderr)
    with open(root + '_report.txt') as f:
      report = f.read()
    single = float(re.search(r'Level grid 1\n(?:.*\n)*?  leave-one-out: 17 samples, accuracy ([\d.]+)', report).group(1))
    self.assertLess(single, 0.8)
    together = report[report.index('All level grids together'):]
    self.assertIn('leave-one-out: 17 samples, accuracy 1.00', together)
    self.assertIn('dark (class east)', report)
    self.assertIn('1 samples inside the training areas are left out', report)
    self.assertIn('training areas, all level grids together: 16 samples, accuracy 1.00', report)
    for name in ('_combined.grd', '_trained.grd'):
      self.assertEqual(1, self.grid_value(root + name, 10.005, 54.0052))
      self.assertEqual(2, self.grid_value(root + name, 10.025, 54.0052))
      self.assertIn('-I%s%s' % (root, name), out.stdout)
    with open(root + '_samples.txt') as f:
      lines = [l.split('\t') for l in f.read().splitlines()]
    self.assertEqual(['predicted_combined', 'trained_1', 'trained_2', 'trained_combined', 'status'], lines[2][-5:])
    inside = [l for l in lines if l[0] == 'in'][0]
    self.assertEqual(['west', '-', '-', '-', 'used'], inside[-5:])
    # without --combine the training areas use the first level grid for the map
    out = self.run_cmd(args)
    self.assertEqual(0, out.returncode, out.stderr)
    self.assertIn('c_trained.grd', out.stdout)
    self.assertNotIn('c_combined.grd', out.stdout)
    # a class no sample has, a polygon off the grid and one with two corners
    for text, message in (('> rock\n10.011 54.001\n10.014 54.001\n10.014 54.009\n', 'no sample can have'),
                          ('> west\n11.011 54.001\n11.014 54.001\n11.014 54.009\n', 'fewer than 5 cells'),
                          ('> west\n10.011 54.001\n10.014 54.001\n', 'fewer than 3 positions')):
      with open(self.path('areas.txt'), 'w') as f:
        f.write(text)
      out = self.run_cmd(args)
      self.assertNotEqual(0, out.returncode)
      self.assertIn(message, out.stderr)

  def testMissingColumn(self):
    samples = self.write_samples(['a,10,54,mud'])
    out = self.run_cmd(['--samples=' + samples, '--label-column=class', '--level-grid=none.grd',
                        '--output=' + self.path('x')])
    self.assertNotEqual(0, out.returncode)
    self.assertIn('lacks a column', out.stderr)


if __name__ == '__main__':
  unittest.main()
