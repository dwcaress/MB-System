#!/usr/bin/env python3

"""Tests of the warning that mbgrid and mbmosaic give if the PROJ library lacks files.

PROJ needs grid files for the best conversion to datums such as NAD27. Without them it
takes a less accurate one and says nothing. Some installations of PROJ have these files
and others do not, so the tests hide them: PROJ gets a folder with its database only.
"""

import os
import re
import shutil
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
SWATH = 'tahoe_98_134.0.em1000.mb51'
BOUNDS = '--bounds=-120.0119/-120.0110/39.2140/39.2154'
SPACING = {'mbgrid': '--spacing=1', 'mbmosaic': '--grid-spacing=1'}

WARNING = re.compile(r'Warning: The PROJ library lacks (\d+) files? for the best conversion between WGS84 and (\S+) in '
                     r'this area\.\n(.*)\nGet the missing files? with:\n((?:     projsync --file \S+\n)+)'
                     r'See PROJ GRID FILES in the manual page of mbgrid\.\n')


class ProjFilesTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.utilities = os.path.abspath('../../src/utilities')
    cls.tmp = tempfile.TemporaryDirectory()
    cls.dir = cls.tmp.name
    shutil.copy(os.path.join(TESTDATA, 'mb51', SWATH), cls.dir)
    with open(os.path.join(cls.dir, 'datalist.mb-1'), 'w') as datalist:
      datalist.write(SWATH + ' 51\n')

    # mbgrid and mbmosaic run mbinfo and mblist by name: use the built programs
    cls.normal = dict(os.environ, PATH=cls.utilities + os.pathsep + os.environ.get('PATH', ''))

    database = cls.Database(cls.normal)
    if database is None:
      raise unittest.SkipTest('the database of PROJ was not found')
    with open(database, 'rb') as f:
      if b'https://cdn.proj.org/' not in f.read():
        raise unittest.SkipTest('this version of PROJ cannot tell which files it lacks')
    folder = os.path.join(cls.dir, 'proj')
    empty = os.path.join(cls.dir, 'empty')
    os.mkdir(folder)
    os.mkdir(empty)
    shutil.copy(database, folder)
    cls.hidden = dict(cls.normal, PROJ_DATA=folder, PROJ_LIB=folder, PROJ_USER_WRITABLE_DIRECTORY=empty,
                      PROJ_NETWORK='OFF', PROJ_ONLY_BEST_DEFAULT='OFF')
    if cls.Database(cls.hidden) != os.path.join(folder, 'proj.db'):
      raise unittest.SkipTest('this PROJ does not take its files from the folder in PROJ_DATA')

  @classmethod
  def tearDownClass(cls):
    cls.tmp.cleanup()

  @classmethod
  def Database(cls, env):
    """Returns the path of PROJ's database, which PROJ prints with PROJ_DEBUG=2."""
    result = subprocess.run([os.path.join(cls.utilities, 'mbgrid'), '--input=datalist.mb-1', '--output=database',
                             BOUNDS, SPACING['mbgrid'], '--projection=EPSG:32610'], env=dict(env, PROJ_DEBUG='2'),
                            cwd=cls.dir, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, universal_newlines=True)
    path = re.search(r'pj_open_lib\(proj\.db\): call fopen\((.*)\) - succeeded', result.stderr)
    return path and os.path.normpath(path.group(1))

  def Run(self, program, options, env=None):
    """Runs a program, without PROJ's files if env is not given. Returns its exit status and output."""
    result = subprocess.run([os.path.join(self.utilities, program), '--input=datalist.mb-1', '--output=grid'] + options,
                            env=env or self.hidden, cwd=self.dir, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            universal_newlines=True)
    return result.returncode, result.stdout

  def Warnings(self, program, options):
    """Runs a program that must succeed. Returns number of files, system, accuracy and commands of each warning."""
    status, output = self.Run(program, options)
    self.assertEqual(0, status, output)
    warnings = WARNING.findall(output)
    self.assertEqual(output.count('PROJ library lacks'), len(warnings), output)
    return warnings

  def testMissingFiles(self):
    # NAD27 as a geographic system and with a projection (UTM zone 10N)
    for program in ('mbgrid', 'mbmosaic'):
      for system in ('EPSG:4267', 'EPSG:26710'):
        warnings = self.Warnings(program, [BOUNDS, SPACING[program], '--projection=' + system])
        self.assertEqual([system], [w[1] for w in warnings], program)
        number, _, accuracy, commands = warnings[0]
        files = re.findall(r'projsync --file (us_noaa_\w+\.tif)\n', commands)
        self.assertIn('us_noaa_conus.tif', files)
        self.assertEqual(int(number), len(set(files)))
        self.assertEqual(int(number), commands.count('\n'))
        numbers = re.match(r'The conversion used instead is accurate to (\S+) m, the best one to (\S+) m\.$', accuracy)
        self.assertGreater(float(numbers.group(1)), float(numbers.group(2)))

  def testNoFileNeeded(self):
    # WGS84 with and without a projection, and WGS72, whose best conversion needs no file
    for program, systems in (('mbgrid', ('EPSG:4326', 'EPSG:32610', 'UTM10N', 'LTM-120.01/39.21', 'EPSG:4322')),
                             ('mbmosaic', ('UTM10N', 'EPSG:4322'))):
      self.assertEqual([], self.Warnings(program, [BOUNDS, SPACING[program]]))
      for system in systems:
        self.assertEqual([], self.Warnings(program, [BOUNDS, SPACING[program], '--projection=' + system]), system)

  def testNoOtherConversion(self):
    # NAD27(76) is used in Ontario, and its only conversion needs a file. The programs
    # stop, as for any system without a conversion, but they name the file first
    for program in ('mbgrid', 'mbmosaic'):
      status, output = self.Run(program, ['--bounds=-80/-79.99/45/45.01', SPACING[program], '--projection=EPSG:4608'])
      self.assertNotEqual(0, status)
      self.assertEqual(['There is no other conversion.'], [w[2] for w in WARNING.findall(output)], output)
      self.assertLess(output.index('projsync --file ca_'), output.index('No transformation from WGS84'))

  def testFilesOfThisComputer(self):
    # if this computer has the files there is no warning, and the grid is another one
    grids = []
    for env in (self.hidden, self.normal):
      status, output = self.Run('mbgrid', ['--bounds=-120.0108694135/-120.0099693971/39.2140881540/39.2154881571',
                                           '--spacing=1', '--output-format=1', '--projection=EPSG:4267'], env)
      self.assertEqual(0, status, output)
      with open(os.path.join(self.dir, 'grid.asc')) as grid:
        grids.append(grid.read().split('\n')[2:])
    if 'PROJ library lacks' not in output:
      self.assertNotEqual(grids[0], grids[1])

  def testPredictedSurface(self):
    # a CUBE predicted surface in NAD27 for a grid in WGS84; for a grid in NAD27 the
    # same warning is not given twice
    self.Warnings('mbgrid', ['--bounds=-120.016/-120.007/39.211/39.219', '--spacing=5', '--clip=20', '--algorithm=1',
                             '--projection=EPSG:4267'])
    os.replace(os.path.join(self.dir, 'grid.grd'), os.path.join(self.dir, 'surface.grd'))
    options = [BOUNDS, '--spacing=1', '--algorithm=9', '--cube-extractor=predicted', '--cube-prediction=surface.grd']
    self.assertEqual(['EPSG:4267'], [w[1] for w in self.Warnings('mbgrid', options)])
    self.assertEqual(['EPSG:4267'], [w[1] for w in self.Warnings('mbgrid', options + ['--projection=EPSG:4267'])])

  @unittest.skipIf(shutil.which('gmt') is None, 'needs the gmt program')
  def testBackgroundGrid(self):
    # a background grid in NAD27, without and with a projection, for a grid in WGS84
    for system in ('EPSG:4267', 'EPSG:26710'):
      self.Warnings('mbgrid', ['--bounds=-120.016/-120.007/39.211/39.219', '--spacing=5/5/meters', '--clip=20',
                               '--algorithm=1', '--projection=' + system])
      os.replace(os.path.join(self.dir, 'grid.grd'), os.path.join(self.dir, 'background.grd'))
      options = [BOUNDS, '--spacing=1/1/meters', '--algorithm=1', '--background=background.grd', '--projection=UTM10N']
      self.assertEqual([system], [w[1] for w in self.Warnings('mbgrid', options)])


if __name__ == '__main__':
  unittest.main()
