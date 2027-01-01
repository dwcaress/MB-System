#!/usr/bin/env python3

"""Tests of the R2Sonic sonar settings of GSF (format 121) files.

mblist lists the settings each ping logs in its R2Sonic subrecord (.h, .T,
.t, .L, .r, .a), and mbcopy --frequency-range (-K) splits a MultiMode file
into the pings of one frequency. mbcopy --amplitude-to-db (-A) converts the
beam amplitudes from magnitudes to dB, and mbprocess (BSLEVELMODE) reduces
them, converted or not, with the gain the sonar logged, once only. The snippets follow the beam
amplitudes, stored as dB in MB-System's encoding (MBSYS_GSF_INTENSITY_DB,
mbsys_gsf.h), which read_snippets() decodes from the GSF records themselves.
The snippet samples are placed with
the sample rate of the snippets, and only inside the footprint of their beam.
The input files are written by
r2sonic_gsf_synthetic (r2sonic_gsf_synthetic.cc), whose header lists the
settings of each frequency.
"""

import math
import os
import re
import struct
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
SAMPLES = 5
INTENSITY_DB = 0x80000000
INTENSITY_REDUCED = 0x40000000


def read_snippets(path):
  """Return per survey ping (applied_corrections, [[samples of beam k]]) from the
  snippet subrecord (21) of a GSF file of 16-bit samples, as GSF stores them."""
  pings = []
  with open(path, 'rb') as f:
    while True:
      head = f.read(8)
      if len(head) < 8:
        return pings
      size, record_id = struct.unpack('>II', head)
      body = f.read(size)
      if (record_id & 0x3fffff) != 2:  # GSF_RECORD_SWATH_BATHYMETRY_PING
        continue
      beams = struct.unpack('>H', body[16:18])[0]
      offset = 56  # ping header
      while offset + 4 <= len(body):
        subrecord = struct.unpack('>I', body[offset:offset + 4])[0]
        sub_id, sub_size = subrecord >> 24, subrecord & 0xffffff
        if sub_id == 21:
          brb = body[offset + 4:offset + 4 + sub_size]
          corrections = struct.unpack('>I', brb[1:5])[0]
          # bits per sample, corrections, spare, R2Sonic imagery header
          p = 1 + 4 + 16 + 168
          series = []
          for _ in range(beams):
            count = struct.unpack('>H', brb[p:p + 2])[0]
            p += 12
            series.append(list(struct.unpack('>%dH' % count, brb[p:p + 2 * count])))
            p += 2 * count
          pings.append((corrections, series))
        offset += 4 + sub_size


def move_beam(path, beam, other):
  """Give a beam the across-track distance (subrecord 2, two bytes) of another beam."""
  with open(path, 'rb') as f:
    data = bytearray(f.read())
  k = 0
  while k + 8 <= len(data):
    size, record_id = struct.unpack('>II', data[k:k + 8])
    k += 8
    if (record_id & 0x3fffff) == 2:  # GSF_RECORD_SWATH_BATHYMETRY_PING
      s = k + 56  # ping header
      while s < k + size and data[s] != 2:
        s += 4 + int.from_bytes(data[s + 1:s + 4], 'big')
      s += 4
      data[s + 2 * beam:s + 2 * beam + 2] = data[s + 2 * other:s + 2 * other + 2]
    k += size
  with open(path, 'wb') as f:
    f.write(data)


def magnitude(ping, beam, sample):
  """Snippet sample of the synthetic file (r2sonic_gsf_synthetic.cc)."""
  if beam == 0 and sample == 4:
    return 0
  return 100 * (beam + 1) + 10 * sample + (1, 2, 4)[ping % 3]


def snippet_distance(ping, beam, sample):
  """Acrosstrack distance (m) of a snippet sample of the "snippetrate" file on its
  flat 20 m seafloor, or None where it lies outside the footprint of its beam."""
  depth = 20.0
  across = 4.0 * (beam - BEAMS // 2)
  if sample == 2:  # bottom detection
    return across
  slant = math.hypot(depth, across) + (sample - 2) * 0.5 * 1480.5 / 8550.0
  if slant <= depth:
    return None
  distance = math.copysign(math.sqrt(slant * slant - depth * depth), across)
  # logged beamwidth 1/f degrees (f = 1, 2, 4), scaled from 400 kHz to the ping's frequency
  f = (1, 2, 4)[ping % 3]
  beamwidth = math.radians(1.0 / f * 4.0 / f)
  if abs(distance - across) > 0.5 * beamwidth * (depth * depth + across * across) / depth:
    return None
  return distance


class R2SonicGsfTest(unittest.TestCase):

  def setUp(self):
    self.writer = os.path.abspath('r2sonic_gsf_synthetic')
    self.mblist = os.path.abspath('../../src/utilities/mblist')
    self.mbcopy = os.path.abspath('../../src/utilities/mbcopy')
    self.mbinfo = os.path.abspath('../../src/utilities/mbinfo')
    self.mbset = os.path.abspath('../../src/utilities/mbset')
    self.mbprocess = os.path.abspath('../../src/utilities/mbprocess')
    for program in (self.writer, self.mblist, self.mbcopy, self.mbinfo, self.mbset, self.mbprocess):
      if not os.path.exists(program) and not os.path.exists(program + '.exe'):
        self.skipTest(os.path.basename(program) + ' not built')
    self.tmpdir = tempfile.mkdtemp()
    self.addCleanup(shutil.rmtree, self.tmpdir)

  def write(self, name, mixed=False, snippetrate=False):
    path = os.path.join(self.tmpdir, name)
    cmd = [self.writer, path] + (['mixed'] if mixed else []) + (['snippetrate'] if snippetrate else [])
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

      info = subprocess.check_output([self.mbinfo, '-F121', '-I', out], text=True)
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


  def to_db(self, path, name, *options):
    out = os.path.join(self.tmpdir, name)
    cmd = [self.mbcopy, '-F121/121', '-I', path, '-O', out] + list(options)
    subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    return out

  def level_state(self, path, values):
    info = subprocess.check_output([self.mbinfo, '-F121', '-I', path, '--backscatter'],
                                   stderr=subprocess.DEVNULL, text=True)
    match = re.search(r'Applied to %s \(\d+ pings\):\s+(.*)\n' % values, info)
    self.assertIsNotNone(match, info)
    return match.group(1)

  def amplitude_state(self, path):
    return self.level_state(path, 'beam amplitude')

  def sidescan_state(self, path):
    return self.level_state(path, r'sidescan\s+')

  def reduce(self, path, outname, *options):
    out = os.path.join(self.tmpdir, outname)
    subprocess.check_output([self.mbset, '-F121', '-I', path, '-PBSLEVELMODE:1',
                             '-PBSLEVELBEAMWIDTH:1.0/2.0', '-POUTFILE:' + out],
                            stderr=subprocess.STDOUT)
    subprocess.check_output([self.mbprocess, '-F121', '-I', path] + list(options),
                            stderr=subprocess.STDOUT)
    return out

  def testAmplitudeToDb(self):
    path = self.write('multifreq.gsf')
    out = self.to_db(path, 'db.gsf', '-A')
    before = self.run_mblist(path, 'M#B', '-MA')
    after = self.run_mblist(out, 'M#B', '-MA')
    self.assertEqual(len(before), len(after))
    for row_in, row_out in zip(before, after):
      self.assertEqual(row_in[:2], row_out[:2])
      # the one-byte field of the synthetic file keeps steps of 1/6 dB
      self.assertAlmostEqual(20.0 * math.log10(float(row_in[2])), float(row_out[2]), delta=0.1)
    comments = subprocess.check_output([self.mbinfo, '-F121', '-I', out, '-C']).decode()
    self.assertIn('Beam amplitudes converted from magnitudes to dB', comments)

    # a second conversion is refused
    cmd = [self.mbcopy, '-F121/121', '-I', out, '-O', os.path.join(self.tmpdir, 'db2.gsf'),
           '--amplitude-to-db']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'converted before', context.exception.output)

  def testAmplitudeToDbNeedsGsfOutput(self):
    path = self.write('multifreq.gsf')
    cmd = [self.mbcopy, '-F121/71', '-I', path, '-O', os.path.join(self.tmpdir, 'out.mb71'), '-A']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'needs GSF (format 121) input and output', context.exception.output)

  def testLevelStates(self):
    path = self.write('multifreq.gsf')
    self.assertEqual('unknown', self.amplitude_state(path))
    out = self.to_db(path, 'db.gsf', '-A')
    self.assertEqual('gain: range law and source level', self.amplitude_state(out))

  def testReduction(self):
    path = self.write('multifreq.gsf')
    db = self.to_db(path, 'db.gsf', '-A')
    reduced = self.reduce(db, 'dbp.gsf')
    self.assertEqual('source level, range loss, true-seafloor area', self.amplitude_state(reduced))
    before = self.run_mblist(db, 'M#B', '-MA')
    after = self.run_mblist(reduced, 'M#B', '-MA')
    self.assertEqual(len(before), len(after))
    for row_in, row_out in zip(before, after):
      # source level near 194 dB and range law well above 10 dB are removed
      self.assertLess(float(row_out[2]), float(row_in[2]) - 150.0, row_out)

    # a reduced file is not reduced again, also when mbprocess strips the comments
    again = self.reduce(reduced, 'dbpp.gsf')
    self.assertEqual(after, self.run_mblist(again, 'M#B', '-MA'))
    stripped = self.reduce(db, 'dbn.gsf', '-N')
    self.assertEqual(after, self.run_mblist(stripped, 'M#B', '-MA'))
    self.assertEqual('source level, range loss, true-seafloor area', self.amplitude_state(stripped))

  def testSnippetsToDb(self):
    path = self.write('multifreq.gsf')
    out = self.to_db(path, 'db.gsf', '-A')
    pings = read_snippets(out)
    self.assertEqual(PINGS, len(pings))
    for i, (corrections, series) in enumerate(pings):
      self.assertEqual(INTENSITY_DB, corrections)
      for k in range(BEAMS):
        for j in range(SAMPLES):
          value = magnitude(i, k, j)
          expected = 0 if value == 0 else round((20.0 * math.log10(value) + 300.0) * 100.0)
          self.assertEqual(expected, series[k][j], (i, k, j))
    self.assertEqual('gain: range law and source level', self.sidescan_state(out))

  def testSnippetReduction(self):
    path = self.write('multifreq.gsf')
    db = self.to_db(path, 'db.gsf', '-A')
    reduced = self.reduce(db, 'dbp.gsf')
    self.assertEqual('source level, range loss, true-seafloor area', self.sidescan_state(reduced))
    before = read_snippets(db)
    after = read_snippets(reduced)
    self.assertEqual(PINGS, len(after))
    for (_, series_in), (corrections, series_out) in zip(before, after):
      self.assertEqual(INTENSITY_DB | INTENSITY_REDUCED, corrections)
      for k in range(BEAMS):
        for sample_in, sample_out in zip(series_in[k], series_out[k]):
          if sample_in == 0 or k == 3:
            # no value stays so; the flagged beam, not reduced, becomes no value
            self.assertEqual(0, sample_out)
          else:
            # source level near 194 dB and range law well above 10 dB are removed
            self.assertLess(sample_out / 100.0 - 300.0, sample_in / 100.0 - 300.0 - 150.0)

    # not reduced again, also after a copy without comments
    again = self.reduce(reduced, 'dbpp.gsf')
    self.assertEqual(after, read_snippets(again))
    copy = os.path.join(self.tmpdir, 'copy.gsf')
    subprocess.check_output([self.mbcopy, '-F121/121', '-I', reduced, '-O', copy, '-N'], stderr=subprocess.STDOUT)
    self.assertEqual('source level, range loss, true-seafloor area', self.amplitude_state(copy))
    self.assertEqual('source level, range loss, true-seafloor area', self.sidescan_state(copy))
    amplitudes = self.run_mblist(reduced, 'M#B', '-MA')
    again = self.reduce(copy, 'copyp.gsf')
    self.assertEqual(amplitudes, self.run_mblist(again, 'M#B', '-MA'))
    self.assertEqual(after, read_snippets(again))

    # reduced values are not converted to dB again
    cmd = [self.mbcopy, '-F121/121', '-I', reduced, '-O', os.path.join(self.tmpdir, 'db2.gsf'), '-A']
    with self.assertRaises(subprocess.CalledProcessError) as context:
      subprocess.check_output(cmd, stderr=subprocess.STDOUT)
    self.assertIn(b'converted before', context.exception.output)

  def testLinearSnippetsUnchanged(self):
    # mbprocess overwrote the snippets of flagged beams before
    path = self.write('multifreq.gsf')
    processed = self.process(path, 'p.gsf')
    self.assertEqual(read_snippets(path), read_snippets(processed))
    self.assertEqual('unknown', self.sidescan_state(processed))

  def testLinearAmplitudesUnchanged(self):
    path = self.write('multifreq.gsf')
    processed = self.process(path, 'p.gsf')
    self.assertEqual(self.run_mblist(path, 'M#B', '-MA'), self.run_mblist(processed, 'M#B', '-MA'))
    # a processed file that was not reduced still reads as linear and can be converted
    self.assertEqual('unknown', self.amplitude_state(processed))
    db = self.to_db(processed, 'pdb.gsf', '-A')
    self.assertEqual('gain: range law and source level', self.amplitude_state(db))

  def testLinearFileReduced(self):
    # a linear file gives the levels of the same file converted to dB before
    path = self.write('multifreq.gsf')
    reduced = self.reduce(path, 'p.gsf')
    converted = self.reduce(self.to_db(path, 'db.gsf', '-A'), 'dbp.gsf')
    self.assertEqual('source level, range loss, true-seafloor area', self.amplitude_state(reduced))
    self.assertEqual('source level, range loss, true-seafloor area', self.sidescan_state(reduced))
    self.assertEqual(read_snippets(converted), read_snippets(reduced))
    rows = self.run_mblist(reduced, 'M#B', '-MA')
    self.assertGreater(len(rows), 0)
    for row, row_converted in zip(rows, self.run_mblist(converted, 'M#B', '-MA')):
      self.assertEqual(row[:2], row_converted[:2])
      # the one-byte field of the converted file keeps steps of 1/6 dB
      self.assertAlmostEqual(float(row[2]), float(row_converted[2]), delta=0.1)

  def testReductionWithoutSlope(self):
    # two beams at the same across-track distance give no seafloor slope: they and their
    # neighbours are reduced as on a flat seafloor, and do not keep the level of the file
    path = self.write('multifreq.gsf')
    move_beam(path, 8, 9)
    subprocess.check_output([self.mbset, '-F121', '-I', path, '-PBSLEVELSLOPE:1'], stderr=subprocess.STDOUT)
    rows = self.run_mblist(self.reduce(path, 'p.gsf'), '#B', '-MA')
    self.assertGreater(len(rows), 0)
    for beam, level in rows:
      self.assertLess(float(level), -100.0, beam)

  def process(self, path, outname, *parameters):
    out = os.path.join(self.tmpdir, outname)
    subprocess.check_output([self.mbset, '-F121', '-I', path, '-POUTFILE:' + out] + list(parameters),
                            stderr=subprocess.STDOUT)
    subprocess.check_output([self.mbprocess, '-F121', '-I', path], stderr=subprocess.STDOUT)
    return out

  def testSnippetPlacement(self):
    path = self.write('rate.gsf', snippetrate=True)
    # ping time, acrosstrack distance and value of every sample read
    placed = {}
    for time, distance, value in self.run_mblist(path, 'Mdb', '-NA'):
      placed[(int(float(time)) - 1700000000, int(float(value)))] = float(distance)
    expected = {}
    for i in range(PINGS):
      for k in range(BEAMS):
        for j in range(SAMPLES):
          distance = snippet_distance(i, k, j)
          if k != 3 and distance is not None and magnitude(i, k, j) > 0:
            expected[(i, magnitude(i, k, j))] = distance
    # near nadir only the bottom detection lies in the footprint, far out all samples
    self.assertIn((0, magnitude(0, 5, 2)), expected)
    self.assertNotIn((0, magnitude(0, 5, 3)), expected)
    self.assertIn((0, magnitude(0, 10, 4)), expected)
    # later samples lie farther out on both sides
    self.assertLess(expected[(0, magnitude(0, 1, 4))], expected[(0, magnitude(0, 1, 0))])
    self.assertGreater(expected[(0, magnitude(0, 9, 4))], expected[(0, magnitude(0, 9, 0))])
    self.assertEqual(sorted(expected), sorted(placed))
    for key, distance in expected.items():
      self.assertAlmostEqual(distance, placed[key], delta=0.02)

    # the same samples are read from the processed file, whose draft is stored as
    # unknown (depth corrector 99.99 m)
    processed = self.process(path, 'ratep.gsf')
    self.assertEqual(self.run_mblist(path, 'Mdb', '-NA'), self.run_mblist(processed, 'Mdb', '-NA'))

  def testSnippetsOutsideFootprintKept(self):
    # mbprocess changes the bathymetry, not the samples outside the footprint
    path = self.write('rate.gsf', snippetrate=True)
    deeper = self.process(path, 'draft.gsf', '-PDRAFTOFFSET:5.0')
    self.assertEqual([25.0] * PINGS, [float(row[0]) for row in self.run_mblist(deeper, 'z')])
    self.assertEqual(read_snippets(path), read_snippets(deeper))

    # a sidescan cut of the whole swath removes the samples in the footprint only
    cut = self.process(path, 'cut.gsf', '-PSSCUTDISTANCE:-100.0:100.0')
    for i, (_, series) in enumerate(read_snippets(cut)):
      for k in range(BEAMS):
        for j in range(SAMPLES):
          kept = k == 3 or snippet_distance(i, k, j) is None
          self.assertEqual(magnitude(i, k, j) if kept else 0, series[k][j], (i, k, j))

  def testSnippetsAfterRollBias(self):
    # a roll bias moves the soundings, and so the footprints: a sample that was not
    # read before it is not read from the processed file either, corrected or not
    path = self.write('rate.gsf', snippetrate=True)
    before = self.run_mblist(path, 'Mb', '-NA')
    biased = self.process(path, 'bias.gsf', '-PROLLBIASMODE:1', '-PROLLBIAS:3.0')
    self.assertNotEqual(self.run_mblist(path, 'd', '-MA'), self.run_mblist(biased, 'd', '-MA'))
    after = self.run_mblist(biased, 'Mb', '-NA')
    self.assertGreater(len(after), 0)
    self.assertEqual([], [row for row in after if row not in before])
    for (_, series_in), (_, series_out) in zip(read_snippets(path), read_snippets(biased)):
      for samples_in, samples_out in zip(series_in, series_out):
        for sample_in, sample_out in zip(samples_in, samples_out):
          self.assertIn(sample_out, (0, sample_in))

    cut = self.process(path, 'biascut.gsf', '-PROLLBIASMODE:1', '-PROLLBIAS:3.0',
                       '-PSSCUTDISTANCE:-100.0:100.0')
    self.assertEqual([], self.run_mblist(cut, 'Mb', '-NA'))

  def testSnippetsOutsideFootprintNotReduced(self):
    # samples that were not reduced become no value, as those of flagged beams
    path = self.to_db(self.write('rate.gsf', snippetrate=True), 'db.gsf', '-A')
    for i, (corrections, series) in enumerate(read_snippets(self.reduce(path, 'dbp.gsf'))):
      self.assertEqual(INTENSITY_DB | INTENSITY_REDUCED, corrections)
      for k in range(BEAMS):
        for j in range(SAMPLES):
          reduced = k != 3 and snippet_distance(i, k, j) is not None and magnitude(i, k, j) > 0
          self.assertEqual(reduced, series[k][j] > 0, (i, k, j))


if __name__ == '__main__':
  unittest.main()
