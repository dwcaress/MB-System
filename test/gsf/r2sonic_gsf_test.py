#!/usr/bin/env python3

"""Tests of the R2Sonic sonar settings of GSF (format 121) files.

mblist lists the settings each ping logs in its R2Sonic subrecord (.h, .T,
.t, .L, .r, .a), and mbcopy --frequency-range (-K) splits a MultiMode file
into the pings of one frequency. The input files are written by
r2sonic_gsf_synthetic (r2sonic_gsf_synthetic.cc), whose header lists the
settings of each frequency.
"""

import math
import os
import shutil
import subprocess
import tempfile
import unittest

# frequency (Hz): tx_power, rx_gain, pulse length (us), sample rate (Hz), absorption (dB/km)
SETTINGS = {
    100000: (191.0, 2.0, 60, 50000, 30.0),
    200000: (194.0, 4.0, 45, 60000, 50.0),
    400000: (197.0, 6.0, 30, 70000, 100.0),
}
PINGS = 9
BEAMS = 11


class R2SonicGsfTest(unittest.TestCase):

  def setUp(self):
    self.writer = os.path.abspath('r2sonic_gsf_synthetic')
    self.mblist = os.path.abspath('../../src/utilities/mblist')
    self.mbcopy = os.path.abspath('../../src/utilities/mbcopy')
    self.mbinfo = os.path.abspath('../../src/utilities/mbinfo')
    for program in (self.writer, self.mblist, self.mbcopy, self.mbinfo):
      if not os.path.exists(program):
        self.skipTest(os.path.basename(program) + ' not built')
    self.tmpdir = tempfile.mkdtemp()
    self.addCleanup(shutil.rmtree, self.tmpdir)

  def write(self, name, mixed=False):
    path = os.path.join(self.tmpdir, name)
    cmd = [self.writer, path] + (['mixed'] if mixed else [])
    subprocess.check_call(cmd)
    return path

  def run_mblist(self, path, output, *options):
    cmd = [self.mblist, '-F121', '-I', path, '-O' + output] + list(options)
    text = subprocess.check_output(cmd, stderr=subprocess.DEVNULL).decode()
    return [line.split() for line in text.splitlines()]

  def testSettings(self):
    path = self.write('multifreq.gsf')
    rows = self.run_mblist(path, 'M.h.T.t.L.r.a')
    self.assertEqual(PINGS, len(rows))
    for i, row in enumerate(rows):
      frequency = (100000, 200000, 400000)[i % 3]
      power, gain, pulse, rate, absorption = SETTINGS[frequency]
      self.assertAlmostEqual(1700000000.0 + i, float(row[0]), places=3)
      self.assertEqual(frequency, int(float(row[1])))
      self.assertAlmostEqual(power, float(row[2]), places=1)
      self.assertAlmostEqual(gain, float(row[3]), places=1)
      self.assertEqual(pulse, int(row[4]))
      self.assertEqual(rate, int(row[5]))
      self.assertAlmostEqual(absorption, float(row[6]), places=2)

  def testOtherSensorPingKeepsItsPlace(self):
    path = self.write('mixed.gsf', mixed=True)
    rows = self.run_mblist(path, 'M.h.T.t.a')
    self.assertEqual(PINGS, len(rows))
    self.assertEqual(200000, int(float(rows[-2][1])))
    for value in rows[-1][1:]:
      self.assertTrue(math.isnan(float(value)), rows[-1])

  def testFrequencyRange(self):
    path = self.write('multifreq.gsf')
    for kilohertz in (100, 200, 400):
      out = os.path.join(self.tmpdir, 'split_%d.gsf' % kilohertz)
      fmin, fmax = 0.75 * kilohertz, 1.25 * kilohertz
      cmd = [self.mbcopy, '-F121/121', '-I', path, '-O', out, '-K%g/%g' % (fmin, fmax), '-V']
      log = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
      self.assertIn('6 input data records outside the frequency range', log)
      self.assertIn('3 output data records', log)

      # same pings, beams, amplitudes and beam flags as in the input
      rows = self.run_mblist(out, 'M.h#ZBF', '-MA')
      expected = [row for row in self.run_mblist(path, 'M.h#ZBF', '-MA')
                  if int(float(row[1])) == 1000 * kilohertz]
      self.assertEqual(3 * BEAMS - 3, len(rows))
      self.assertEqual(expected, rows)

      info = subprocess.check_output([self.mbinfo, '-F121', '-I', out]).decode()
      self.assertRegex(info, r'Number of Records:\s+3\n')
      self.assertRegex(info, r'Number of Flagged Beams:\s+3 ')

      comments = subprocess.check_output([self.mbinfo, '-F121', '-I', out, '-C']).decode()
      self.assertIn('Frequency range:    %f %f kHz' % (fmin, fmax), comments)

  def testFrequencyRangeLongOption(self):
    path = self.write('multifreq.gsf')
    out = os.path.join(self.tmpdir, 'split.gsf')
    cmd = [self.mbcopy, '--format=121', '--input=' + path, '--output=' + out,
           '--frequency-range=350/450']
    subprocess.check_call(cmd, stderr=subprocess.DEVNULL)
    rows = self.run_mblist(out, 'M.h')
    self.assertEqual([400000] * 3, [int(float(row[1])) for row in rows])

  def testFrequencyRangePartialCopy(self):
    # different input and output systems: only the beams are copied
    path = self.write('multifreq.gsf')
    out = os.path.join(self.tmpdir, 'split.mb71')
    cmd = [self.mbcopy, '-F121/71', '-I', path, '-O', out, '-K150/250', '-V']
    log = subprocess.check_output(cmd, stderr=subprocess.STDOUT).decode()
    self.assertIn('6 input data records outside the frequency range', log)
    self.assertIn('3 output data records', log)
    text = subprocess.check_output([self.mblist, '-F71', '-I', out, '-OM'],
                                   stderr=subprocess.DEVNULL).decode()
    times = [float(line) for line in text.split()]
    self.assertEqual([1700000001.0, 1700000004.0, 1700000007.0], times)

  def testFrequencyRangeReversed(self):
    path = self.write('multifreq.gsf')
    out = os.path.join(self.tmpdir, 'split.gsf')
    cmd = [self.mbcopy, '-F121', '-I', path, '-O', out, '-K450/350']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'is above the maximum', context.exception.output)

  def testFrequencyRangeStopsOnPingWithoutSettings(self):
    path = self.write('mixed.gsf', mixed=True)
    out = os.path.join(self.tmpdir, 'split.gsf')
    cmd = [self.mbcopy, '-F121', '-I', path, '-O', out, '-K350/450']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'is not recorded', context.exception.output)

  def testFrequencyRangeRefusesPingAveraging(self):
    path = self.write('multifreq.gsf')
    out = os.path.join(self.tmpdir, 'split.gsf')
    cmd = [self.mbcopy, '-F121', '-I', path, '-O', out, '-K350/450', '-P2']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'cannot be used with ping averaging', context.exception.output)

  def testFrequencyRangeBadArgument(self):
    cmd = [self.mbcopy, '-K350']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'usage:', context.exception.output)


if __name__ == '__main__':
  unittest.main()
