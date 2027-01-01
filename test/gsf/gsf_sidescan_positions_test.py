#!/usr/bin/env python3

"""Test of the places of the sidescan samples in GSF (format 121) files.

GSF stores the samples of each beam (its intensity series) in order of increasing
range, with the number of the sample of the bottom detection. That sample lies at
the sounding. The others follow along the seafloor, to the side on which the echoes
of the next beams come back later. The series of a Reson 8101 are longer than the
footprints of the beams: only the samples in the footprint are sidescan. The files are
one ping each of public NOAA files with their intensity series: an EM302 above the
steep flank of a seamount and an EM304 (NOAA Ship Okeanos Explorer, cruises EX1703 and
EX2107), and a Reson 8101 in 20 m of water (survey boat AHI, survey AHI0804). The
series and the travel times are read here directly, not with MB-System.
"""

import math
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gsf_missing_tables_test as gsf

EM302 = '0156_20170314_153843_EX1703_MB-EM302.sidescan.snipped.mb121'
# sample rate (Hz) of the EM302 ping, and the beams whose samples run to port: both as the
# sonar stored them in its own file (.all) of the same line
SAMPLE_RATE = 590.319
TO_PORT = ((0, 79), (96, 97), (100, 126), (132, 133), (137, 137), (147, 147), (150, 151), (155, 155), (158, 160),
           (172, 172), (175, 175), (179, 193), (209, 209), (217, 219), (235, 240), (246, 247), (259, 265), (275, 275),
           (280, 280), (297, 297), (300, 300), (313, 313))
RESON_8101 = 'ahmba08144.d05.snipped.mb121'
RESON_RATE, RESON_SOUND_SPEED, RESON_BEAMWIDTH = 15000.0, 1490.0, 1.5  # Hz, m/s, degrees: as stored in the ping
DRAFT = slice(26, 30)  # depth corrector (cm) in the bytes before the tables of a ping
INTENSITY_SERIES = 21  # table id
SERIES_RATE = slice(21, 29)  # sample rate (whole Hz, and the fraction times 4e9) in the intensity series of the EM302
SENSORS = {122: 8, 134: 50, 156: 64}  # table id of the sensor: bytes that the series hold for it


class Ping:
  """The ping of a file as GSF stores it."""

  def __init__(self, header, tables):
    beams, = struct.unpack('>H', header[gsf.BEAMS])
    scales = struct.iter_unpack('>IIi', tables[gsf.SCALE_FACTORS][4:4 + 12 * tables[gsf.SCALE_FACTORS][3]])
    scale, offset = next((scale, offset) for table, scale, offset in scales if table >> 24 == gsf.TRAVEL_TIME)
    times = tables[gsf.TRAVEL_TIME]
    size = len(times) // beams
    self.travel_times = [int.from_bytes(times[i * size:(i + 1) * size], 'big') / scale - offset for i in range(beams)]
    self.detections = []  # number of the sample of the bottom detection of each beam
    self.series = []  # samples of each beam
    table = tables[INTENSITY_SERIES]
    digits = table[0] // 4  # hexadecimal digits of a sample
    k = 21 + next(size for sensor, size in SENSORS.items() if sensor in tables)
    for _ in range(beams):
      count, detection = struct.unpack('>HH', table[k:k + 4])
      size = 3 * ((count + 1) // 2) if digits == 3 else count * digits // 2  # two samples of 12 bits in three bytes
      text = table[k + 12:k + 12 + size].hex()
      self.detections.append(detection)
      self.series.append([int(text[i:i + digits], 16) for i in range(0, count * digits, digits)])
      k += 12 + size


class GsfSidescanPositionsTest(gsf.GsfTest):

  def read_file(self, name, draft=None, series_rate=None):
    """Writes line.mb121: a file with one ping, with another draft (cm) or sample rate (Hz) of
    the intensity series if one is given. Returns the ping."""
    (_, header, tables), = self.make_file(name, flags=None)
    series = tables[INTENSITY_SERIES]
    path = os.path.join(self.dir, 'line.mb121')
    with open(path, 'rb') as f:
      data = f.read()
    if draft is not None:
      data = data.replace(header[:DRAFT.stop], header[:DRAFT.start] + struct.pack('>i', draft))
    if series_rate is not None:
      data = data.replace(series[:SERIES_RATE.stop], series[:SERIES_RATE.start] + struct.pack('>II', series_rate, 0))
    with open(path, 'wb') as f:
      f.write(data)
    return Ping(header, tables)

  def good_beams(self, name='line.mb121'):
    """[(beam, depth, acrosstrack distance), ...] of a file."""
    return [(int(beam), depth, across) for beam, depth, across, _ in self.soundings(name)[1]]

  def samples(self, ping, name='line.mb121'):
    """{beam: {number of the sample: (distance from the sounding (m), positive to starboard, value)}}
    of the good beams of a file, as MB-System reads them."""
    listed = {}
    for line in self.run_program('mblist', '-F121', '-I' + name, '-NA', '-O#db')[0].splitlines():
      number, distance, value = line.split()
      listed[int(number)] = float(distance), float(value)
    result = {}
    for beam, _, across in self.good_beams(name):
      first = sum(len(samples) for samples in ping.series[:beam])
      result[beam] = {number - first: (listed[number][0] - across, listed[number][1])
                      for number in range(first, first + len(ping.series[beam])) if number in listed}
    return result

  def testValues(self):
    # all samples of the good beams are read, and that of the bottom detection lies at the sounding
    for name, beams in ((EM302, 307), (gsf.EM304, 794)):
      with self.subTest(name):
        ping = self.read_file(name)
        samples = self.samples(ping)
        self.assertEqual(beams, len(samples))
        for beam, places in samples.items():
          self.assertEqual(ping.series[beam], [places[j][1] for j in range(len(ping.series[beam]))], beam)
          if ping.detections[beam] in places:  # not in all beams of the EM302 file, which counts from 1
            self.assertAlmostEqual(0.0, places[ping.detections[beam]][0], delta=0.001, msg=beam)

  def testDirection(self):
    # away from the ship in most beams, but also towards it where the seafloor rises steeply
    for name in (EM302, gsf.EM304):
      with self.subTest(name):
        ping = self.read_file(name)
        to_port = {beam for beam, places in self.samples(ping).items() if places[len(places) - 1][0] < places[0][0]}
        falling, rising = [], []
        for beam, _, _ in self.good_beams():
          times = ping.travel_times[max(beam - 1, 0):beam + 2]
          if times == sorted(times, reverse=True):
            falling.append(beam)
          elif times == sorted(times):
            rising.append(beam)
        self.assertGreater(min(len(falling), len(rising)), 100)
        self.assertEqual([], [beam for beam in falling if beam not in to_port])
        self.assertEqual([], [beam for beam in rising if beam in to_port])
        if name == EM302:
          self.assertEqual({beam for beam, _, _ in self.good_beams() if any(a <= beam <= b for a, b in TO_PORT)}, to_port)

  def testSpacing(self):
    # The samples lie as far apart as their sample rate says, but not wider than the footprint
    # of a beam of 1 degree. Their rate can be lower than that of the ping.
    for series_rate in (None, 400):
      with self.subTest(series_rate):
        ping = self.read_file(EM302, series_rate=series_rate)
        samples = self.samples(ping)
        within_footprint = 0
        for beam, depth, across in self.good_beams():
          distance = math.hypot(depth, across)
          spacing = 0.5 * 1500.0 / (series_rate or SAMPLE_RATE) * distance / abs(across)
          footprint = math.radians(1.0) * distance * distance / depth
          places = samples[beam]
          if len(places) * spacing > footprint:
            spacing = footprint / len(places)
            within_footprint += 1
          for j in range(1, len(places)):
            self.assertAlmostEqual(1.0, abs(places[j][0] - places[j - 1][0]) / spacing, delta=0.01, msg=beam)
        self.assertLess(within_footprint, len(samples) // 4)

  def testUnknownDraft(self):
    # a draft of 99.99 m means that it is not known, not that the sonar is so deep in the water
    self.assertEqual(*(self.samples(self.read_file(gsf.EM304, draft=draft)) for draft in (0, 9999)))

  def testSamplesInFootprint(self):
    # Reson 8101: the samples of the water above the seafloor and of the seafloor outside
    # the footprint are not read
    ping = self.read_file(RESON_8101)
    samples = self.samples(ping)
    for beam, _, across in self.good_beams():
      beam_range = 0.5 * RESON_SOUND_SPEED * ping.travel_times[beam]
      depth = math.sqrt(beam_range ** 2 - across ** 2)
      footprint = math.radians(RESON_BEAMWIDTH) * beam_range ** 2 / depth
      expected = {}
      for j in range(len(ping.series[beam])):
        sample_range = beam_range + 0.5 * RESON_SOUND_SPEED * (j - ping.detections[beam]) / RESON_RATE
        if j == ping.detections[beam]:
          expected[j] = 0.0
        elif sample_range > depth:
          distance = math.sqrt(sample_range ** 2 - depth ** 2) - abs(across)
          if abs(distance) < 0.5 * footprint:
            expected[j] = math.copysign(1.0, across) * distance
      self.assertEqual(sorted(expected), sorted(samples[beam]), beam)
      for j, distance in expected.items():
        self.assertAlmostEqual(distance, samples[beam][j][0], delta=0.01, msg=(beam, j))
        self.assertEqual(ping.series[beam][j], samples[beam][j][1], (beam, j))
    # below the ship only the bottom detection is left (the stored series of beam 51 ends before it)
    self.assertEqual([1, 1, 0, 1, 1], [len(samples[beam]) for beam in range(49, 54)])
    self.assertEqual((4524, 1585), (sum(len(ping.series[beam]) for beam in samples), sum(map(len, samples.values()))))

  def testSamplesAreKept(self):
    # mbprocess leaves samples that are not read as they are, also where it cuts all others
    ping = self.read_file(RESON_8101)
    samples = self.samples(ping)
    for parameter, cut in (('-PDRAFTOFFSET:5.0', False), ('-PSSCUTDISTANCE:-100.0:100.0', True)):
      with self.subTest(parameter):
        self.run_program('mbset', '-F121', '-Iline.mb121', parameter)
        self.run_program('mbprocess', '-F121', '-Iline.mb121', '-P')
        (_, header, tables), = gsf.pings(gsf.read(os.path.join(self.dir, 'linep.mb121')))
        processed = Ping(header, tables)
        for beam, series in enumerate(ping.series):
          self.assertEqual([0 if cut and j in samples.get(beam, ()) else sample for j, sample in enumerate(series)],
                           processed.series[beam], beam)
        if not cut:
          self.assertEqual(samples, self.samples(processed, 'linep.mb121'))


if __name__ == '__main__':
  unittest.main()
