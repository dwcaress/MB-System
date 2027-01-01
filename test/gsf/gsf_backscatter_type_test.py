#!/usr/bin/env python3

"""Tests of the angle correction of GSF (format 121) files in dB and linear files.

GSF asks for amplitudes in dB, but R2Sonic files written by Qimera and the Reson
8101 files of NOAA hold the linear values of the sonar. mbbackangle finds out
which kind a file holds and writes the correction type into its parameter file:
mbprocess subtracts the table from values in dB and divides linear values by it,
and warns when table and values are of different kinds.
The real files are cut-outs of NOAA data (public domain): four pings of a Reson
8101 (linear), one or two pings of the EM302 and EM304 of the Okeanos Explorer
(dB). The snippets are tested with the file of r2sonic_gsf_synthetic
(r2sonic_gsf_synthetic.cc): linear amplitudes 10 * k + f of beam k, with f the
frequency in units of 100 kHz, and linear snippets.
"""

import math
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121')
RESON_8101 = 'ahmba03214.d05.snipped.mb121'
DECIBEL = ('0107_20211101_081015_EX2107_MB_EM304.snipped.mb121',
           '0156_20170314_153843_EX1703_MB-EM302.snipped.mb121',
           '0161_20211103_225304_EX2107_MB_EM304.snipped.mb121')
PING = 2  # record id GSF_RECORD_SWATH_BATHYMETRY_PING
PING_HEADER = 42  # bytes before the first subrecord, in GSF 2.02 as the Reson 8101 file
ACROSS_TRACK = 2  # subrecord id


def steepen(path):
  """Place the two beams after every tenth beam of the Reson 8101 file at one across-track
  distance, just to port of that beam, as the beams on a steep slope may lie."""
  with open(path, 'rb') as f:
    data = bytearray(f.read())
  k = 0
  while k + 8 <= len(data):
    size, record_id = struct.unpack('>II', data[k:k + 8])
    k += 8
    if record_id == PING:
      beams = struct.unpack('>H', data[k + 16:k + 18])[0]
      s = k + PING_HEADER
      word = struct.unpack('>I', data[s:s + 4])[0]
      while word >> 24 != ACROSS_TRACK:
        s += 4 + (word & 0xffffff)
        word = struct.unpack('>I', data[s:s + 4])[0]
      for i in range(s + 4, s + 4 + 2 * (beams - 2), 20):
        distance = struct.unpack('>h', data[i:i + 2])[0]
        data[i + 2:i + 6] = struct.pack('>hh', distance - 1, distance - 1)
    k += size
  with open(path, 'wb') as f:
    f.write(data)


class GsfBackscatterTypeTest(unittest.TestCase):

  def setUp(self):
    self.tmpdir = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmpdir.cleanup)
    self.utilities = os.path.abspath('../../src/utilities')
    self.writer = os.path.abspath('r2sonic_gsf_synthetic')

  def run_program(self, program, *args):
    return subprocess.check_output([os.path.join(self.utilities, program)] + list(args), cwd=self.tmpdir.name,
                                   stderr=subprocess.DEVNULL).decode()

  def messages(self, program, *args):
    return subprocess.run([os.path.join(self.utilities, program)] + list(args), cwd=self.tmpdir.name, check=True,
                          stdout=subprocess.DEVNULL, stderr=subprocess.PIPE).stderr.decode()

  def copy(self, name):
    shutil.copy(os.path.join(TESTDATA, name), os.path.join(self.tmpdir.name, 'line.mb121'))

  def correction_types(self, name):
    """AMPCORRTYPE and SSCORRTYPE that mbbackangle writes for a file (None: no table)."""
    for data in ('-A1', '-A2'):
      self.run_program('mbbackangle', '-F121', '-I', name, data, '-N61/60', '-R30')
    types = {}
    with open(os.path.join(self.tmpdir.name, name + '.par')) as f:
      for line in f:
        if line.startswith(('AMPCORRTYPE', 'SSCORRTYPE')):
          types[line.split()[0]] = int(line.split()[1])
    return types.get('AMPCORRTYPE'), types.get('SSCORRTYPE')

  def amplitudes(self, name):
    """(across-track distance, amplitude) of all good beams."""
    rows = self.run_program('mblist', '-F121', '-I', name, '-MA', '-ODB').splitlines()
    return [tuple(float(x) for x in row.split()) for row in rows]

  def process_with_table(self, port, starboard):
    """The amplitudes after mbprocess has used a table with one value for each side. The
    reference value is the mean of both, as the table at 30 degrees is on each side."""
    with open(os.path.join(self.tmpdir.name, 'table.aga'), 'w') as f:
      f.write('# table: 0\n# nping: 4\n# time: 2000/01/01 00:00:00.000000  946684800.0\n# nangles: 4\n')
      f.write('-80.0 %f 1.0\n-0.001 %f 1.0\n0.001 %f 1.0\n80.0 %f 1.0\n' % (port, port, starboard, starboard))
      f.write('#\n#\n#\n')
    self.run_program('mbset', '-F121', '-I', 'line.mb121', '-PAMPCORRFILE:table.aga')
    self.run_program('mbprocess', '-F121', '-I', 'line.mb121', '-P')
    return self.amplitudes('linep.mb121')

  def testLinearAmplitudes(self):
    self.copy(RESON_8101)
    self.assertEqual(self.correction_types('line.mb121')[0], 1)
    before = self.amplitudes('line.mb121')
    after = self.process_with_table(50.0, 100.0)
    self.assertEqual(len(before), len(after))
    self.assertGreater(len(before), 100)
    for (across, value), (_, result) in zip(before, after):
      # divided by the table and multiplied with the reference value of 75
      factor = 1.5 if across < 0.0 else 0.75
      self.assertAlmostEqual(result, factor * value, delta=0.51)
    # the file has one byte for an amplitude, and the larger values need two
    self.assertGreater(max(result for _, result in after), 255.0)

  def testSteepSlope(self):
    # the angle of a beam next to two beams at the same across-track distance cannot be
    # computed: its amplitude is not divided by zero (65535, the largest value GSF holds)
    self.copy(RESON_8101)
    steepen(os.path.join(self.tmpdir.name, 'line.mb121'))
    self.run_program('mbbackangle', '-F121', '-I', 'line.mb121', '-A1', '-Q', '-N61/60', '-R30')
    self.run_program('mbprocess', '-F121', '-I', 'line.mb121', '-P')
    values = [value for _, value in self.amplitudes('linep.mb121')]
    self.assertGreater(len(values), 100)
    self.assertLess(max(values), 65535.0)

  def testDecibelAmplitudes(self):
    for name in DECIBEL:
      self.copy(name)
      self.assertEqual(self.correction_types('line.mb121')[0], 0, name)
      before = self.amplitudes('line.mb121')
      after = self.process_with_table(-30.0, -20.0)
      self.assertEqual(len(before), len(after), name)
      for (across, value), (_, result) in zip(before, after):
        # the table is subtracted and the reference value of -25 dB added
        self.assertAlmostEqual(result, value + (5.0 if across < 0.0 else -5.0), delta=0.51, msg=name)

  def testR2Sonic(self):
    subprocess.check_call([self.writer, os.path.join(self.tmpdir.name, 'linear.mb121')])
    self.assertEqual(self.correction_types('linear.mb121'), (1, 1))
    # the same file after its amplitudes and snippets are converted to dB
    self.run_program('mbcopy', '-F121/121', '-I', 'linear.mb121', '-O', 'db.mb121', '--amplitude-to-db')
    self.assertEqual(self.correction_types('db.mb121'), (0, 0))

  def testTableOfOtherKind(self):
    subprocess.check_call([self.writer, os.path.join(self.tmpdir.name, 'linear.mb121')])
    self.assertEqual(self.correction_types('linear.mb121'), (1, 1))
    self.assertNotIn('run mbbackangle again', self.messages('mbprocess', '-F121', '-I', 'linear.mb121', '-P'))
    # the types of tables made for dB
    self.run_program('mbset', '-F121', '-I', 'linear.mb121', '-PAMPCORRTYPE:0', '-PSSCORRTYPE:0')
    messages = self.messages('mbprocess', '-F121', '-I', 'linear.mb121', '-P')
    self.assertEqual(2, messages.count('Warning: 9 of 9 pings of'), messages)
    self.assertIn('hold linear amplitudes, but their correction table is for dB amplitudes (AMPCORRTYPE 0)', messages)
    self.assertIn('hold linear sidescan values, but their correction table is for dB values (SSCORRTYPE 0)', messages)
    # tables made of the linear values, before the level reduction was switched on
    self.run_program('mbset', '-F121', '-I', 'linear.mb121', '-PAMPCORRTYPE:1', '-PSSCORRTYPE:1', '-PBSLEVELMODE:1')
    messages = self.messages('mbprocess', '-F121', '-I', 'linear.mb121', '-P')
    self.assertEqual(2, messages.count('Warning: 9 of 9 pings of'), messages)
    self.assertIn('hold dB amplitudes, but their correction table is for linear amplitudes (AMPCORRTYPE 1)', messages)
    self.assertIn('hold dB sidescan values, but their correction table is for linear values (SSCORRTYPE 1)', messages)
    self.assertEqual(self.correction_types('linear.mb121'), (0, 0))
    self.assertNotIn('run mbbackangle again', self.messages('mbprocess', '-F121', '-I', 'linear.mb121', '-P'))

  def testChangedSettings(self):
    # the file has another source level and gain for each of its three frequencies
    subprocess.check_call([self.writer, os.path.join(self.tmpdir.name, 'all.mb121')])
    self.run_program('mbcopy', '-F121/121', '-I', 'all.mb121', '-O', 'one.mb121', '--frequency-range=50/150')
    note = 'settings of the sonar change in these data (source level 191 to 197 dB, gain 2 to 6)'
    table = ('-F121', '-A1', '-N61/60', '-R30', '-I')
    self.assertIn(note, self.messages('mbbackangle', *table, 'all.mb121'))
    self.assertNotIn('settings of the sonar change', self.messages('mbbackangle', *table, 'one.mb121'))
    self.run_program('mbset', '-F121', '-I', 'all.mb121', '-PBSLEVELMODE:1')
    self.assertNotIn('settings of the sonar change', self.messages('mbbackangle', *table, 'all.mb121'))

  def testResponse(self):
    # the angular response is in dB for both files: 20 log10 of the linear values
    subprocess.check_call([self.writer, os.path.join(self.tmpdir.name, 'all.mb121')])
    self.run_program('mbcopy', '-F121/121', '-I', 'all.mb121', '-O', 'linear.mb121', '--frequency-range=50/150')
    self.run_program('mbcopy', '-F121/121', '-I', 'linear.mb121', '-O', 'db.mb121', '--amplitude-to-db')
    levels = {}
    for name in ('linear', 'db'):
      self.run_program('mbbackangle', '-F121', '-I', name + '.mb121', '-A1', '-N161/80', '-R30',
                       '--response=' + name + '.txt', '--response-only')
      with open(os.path.join(self.tmpdir.name, name + '.txt')) as f:
        rows = [line.split() for line in f if line.strip() and not line.startswith('#')]
      levels[name] = {float(row[0]): float(row[2]) for row in rows}
    for k in range(11):
      if k == 3:  # flagged
        continue
      angle = math.degrees(math.atan2(4.0 * (k - 5), 20.0))
      for name, values in levels.items():
        nearest = min(values, key=lambda a: abs(a - angle))
        self.assertLess(abs(nearest - angle), 0.51, (name, k))
        self.assertAlmostEqual(values[nearest], 20.0 * math.log10(10 * k + 1), delta=0.1, msg=(name, k))


if __name__ == '__main__':
  unittest.main()
