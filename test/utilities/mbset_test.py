#!/usr/bin/env python3

# Copyright 2019 Google Inc. All Rights Reserved.
#
# See README file for copying and redistribution conditions.

"""Tests for mbset command line app."""

import os
import shutil
import subprocess
import tempfile
import unittest


class MbsetTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbset'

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
    self.assertIn('setting values in an mbprocess parameter file', output)
    self.assertIn('usage:', output)
    self.assertIn('-PPARAMETER:value', output)

  def testHelpVerbose2(self):
    cmd = [self.cmd, '-h', '-V', '-V']
    output = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('setting values in an mbprocess parameter file', output)
    self.assertIn('usage:', output)
    self.assertIn('-PPARAMETER:value', output)
    # No dbg2 info printed.

  def testBackscatterLevelKeywords(self):
    # The BSLEVEL keywords go into the parameter file only when the reduction is on,
    # so parameter files of everyone else stay as they were.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    with tempfile.TemporaryDirectory() as tmp:
      swath = os.path.join(tmp, os.path.basename(src))
      shutil.copy(src, swath)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PAMPCORRANGLE:45'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('AMPCORRANGLE 45.000000', text)
      self.assertNotIn('BSLEVEL', text)
      # Lambert's law flattening is kept by default (imagery)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSLEVELMODE:1'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        self.assertIn('BSLEVELLAMBERT 0\n', par.read())
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSLEVELMODE:1', '-PBSLEVELSLOPE:3',
                               '-PBSLEVELBEAMWIDTH:1.5/2.0', '-PBSLEVELLAMBERT:1'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('BSLEVELMODE 1\n', text)
      self.assertIn('BSLEVELSLOPE 3\n', text)
      self.assertIn('BSLEVELBEAMWIDTH 1.500000/2.000000\n', text)
      self.assertIn('BSLEVELLAMBERT 1\n', text)
      self.assertIn('AMPCORRANGLE 45.000000', text)

  def testPathsWithBlanks(self):
    # File paths given with -P keep their blanks, in the parameter file and when
    # mbset reads that file again to change another value.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    with tempfile.TemporaryDirectory() as tmp:
      folder = os.path.join(tmp, 'survey data')
      os.mkdir(folder)
      swath = os.path.join(folder, os.path.basename(src))
      shutil.copy(src, swath)
      nav = os.path.join(folder, 'nav file.txt')
      svp = os.path.join(folder, 'sound speed.svp')
      for name in (nav, svp):
        open(name, 'w').close()
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PNAVFILE:' + nav, '-PSVPFILE:' + svp],
                              stderr=subprocess.STDOUT, cwd=tmp)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PAMPCORRANGLE:45'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        values = dict(line.rstrip('\n').split(' ', 1) for line in par
                      if line.startswith(('NAVFILE ', 'SVPFILE ')))
      self.assertTrue(values['NAVFILE'].endswith('nav file.txt'), values)
      self.assertTrue(values['SVPFILE'].endswith('sound speed.svp'), values)
      self.assertEqual(nav, os.path.normpath(os.path.join(folder, values['NAVFILE'])))

  def testBackscatterPatternKeywords(self):
    # The BSPATTERN keywords go into the parameter file only when set; the file name
    # (made a full path where it cannot be written relative to the data) turns the
    # mode on and stays in the parameter file when the mode is turned off.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    with tempfile.TemporaryDirectory() as tmp:
      swath = os.path.join(tmp, os.path.basename(src))
      shutil.copy(src, swath)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PAMPCORRANGLE:45'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        self.assertNotIn('BSPATTERN', par.read())
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSPATTERNFILE:survey.bsp'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('BSPATTERNMODE 1\n', text)
      self.assertRegex(text, r'BSPATTERNFILE \S*survey\.bsp\n')
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSPATTERNMODE:0'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('BSPATTERNMODE 0\n', text)
      self.assertRegex(text, r'BSPATTERNFILE \S*survey\.bsp\n')

  def testBackscatterAbsorptionKeywords(self):
    # BSLEVELABSORPTION and BSLEVELABSORPTIONFILE are written with the level reduction
    # only when set; the file name turns the mode on, and the mode can be turned off
    # again without losing the file name.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    with tempfile.TemporaryDirectory() as tmp:
      swath = os.path.join(tmp, os.path.basename(src))
      shutil.copy(src, swath)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSLEVELMODE:1'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        self.assertNotIn('BSLEVELABSORPTION', par.read())
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSLEVELABSORPTIONFILE:cast.ctd'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('BSLEVELABSORPTION 1\n', text)
      self.assertRegex(text, r'BSLEVELABSORPTIONFILE \S*cast\.ctd\n')
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PBSLEVELABSORPTION:0'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertIn('BSLEVELABSORPTION 0\n', text)
      self.assertRegex(text, r'BSLEVELABSORPTIONFILE \S*cast\.ctd\n')

  def testThemeCorrectionKeywords(self):
    # AMPCORRTHEMEFILE and SSCORRTHEMEFILE go into the parameter file only when set,
    # and each is read back as written.
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       'testdata/mb58/0008_20111219_210356_METEOR_EM122.snipped.all')
    cmd = os.path.abspath(self.cmd)
    with tempfile.TemporaryDirectory() as tmp:
      swath = os.path.join(tmp, os.path.basename(src))
      shutil.copy(src, swath)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PAMPCORRANGLE:45'], stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        self.assertNotIn('THEMEFILE', par.read())
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PAMPCORRTHEMEFILE:themes.btc'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertRegex(text, r'AMPCORRTHEMEFILE \S*themes\.btc\n')
      self.assertNotIn('SSCORRTHEMEFILE', text)
      subprocess.check_output([cmd, '-I' + swath, '-F58', '-PSSCORRTHEMEFILE:other.btc'],
                              stderr=subprocess.STDOUT, cwd=tmp)
      with open(swath + '.par') as par:
        text = par.read()
      self.assertRegex(text, r'AMPCORRTHEMEFILE \S*themes\.btc\n')
      self.assertRegex(text, r'SSCORRTHEMEFILE \S*other\.btc\n')

  # TODO(schwehr): Add tests of actual usage.


if __name__ == '__main__':
  unittest.main()
