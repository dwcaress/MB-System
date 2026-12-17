#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests for mbbackpattern command line app."""

import subprocess
import unittest


class MbbackpatternTest(unittest.TestCase):

  def setUp(self):
    self.cmd = '../../src/utilities/mbbackpattern'

  def testNoArgs(self):
    raised = False
    try:
      subprocess.check_output([self.cmd], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertIn(b'Unable to open data list file: datalist.mb-1', e.output)
    self.assertTrue(raised)

  def testHelp(self):
    output = subprocess.check_output([self.cmd, '-H'], stderr=subprocess.STDOUT).decode()
    self.assertIn('Version', output)
    self.assertIn('residual beam pattern', output)
    for option in ('--angle-bin=degrees {-Ddegrees}', '--format=format {-Fformat}', '--help {-H}',
                   '--input=datalist {-Idatalist}', '--key=sector|angle {-Ksector|angle}',
                   '--local-keys=drop|keep {-Ldrop|keep}', '--min-count=count {-Ncount}', '--output=file {-Ofile}', '--verbose {-V}'):
      self.assertIn(option, output)

  def testBadKey(self):
    raised = False
    try:
      subprocess.check_output([self.cmd, '--key=sonar'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertIn(b'usage: mbbackpattern', e.output)
    self.assertTrue(raised)

  def testBadLocalKeys(self):
    raised = False
    try:
      subprocess.check_output([self.cmd, '--local-keys=ignore'], stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as e:
      raised = True
      self.assertIn(b'usage: mbbackpattern', e.output)
    self.assertTrue(raised)


if __name__ == '__main__':
  unittest.main()
