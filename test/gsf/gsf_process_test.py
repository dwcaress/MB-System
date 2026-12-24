#!/usr/bin/env python3

"""Tests of the pings mbprocess writes back to a GSF (format 121) file.

The input is one ping of a real file: EM304 data of the NOAA Ship Okeanos
Explorer, cruise EX2107 (public domain, NOAA NCEI). GSF stores a depth as
(depth + offset) * multiplier in two or four bytes. This file has four bytes
and minus the shallowest depth of the ping as offset. hypack() makes a flat
seafloor in 150 m of it and stores the depths as HYPACK does: in two bytes, with
the largest multiplier that fits, and a draft of zero.
The files are read here directly, not with MB-System.
"""

import os
import struct
import subprocess
import tempfile
import unittest

INPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121',
                     '0161_20211103_225304_EX2107_MB_EM304.snipped.mb121')
PING = 2  # record id GSF_RECORD_SWATH_BATHYMETRY_PING
PING_HEADER = 56  # bytes before the first subrecord
POSITION = 8  # longitude and latitude in 1e-7 degrees
DRAFT = 26
DEPTH, BEAM_FLAGS, SCALE_FACTORS = 1, 16, 100  # subrecord ids
FIELD_SIZE_TWO = 0x20
NO_LONGITUDE, NO_LATITUDE = 1810000000, 910000000
NULL_BEAM = 0x01


class Ping:
  """The records of a GSF file with one ping, whose depths and flags can be changed."""

  def __init__(self, path):
    self.records = []
    with open(path, 'rb') as f:
      data = f.read()
    k = 0
    while k + 8 <= len(data):
      size, record_id = struct.unpack('>II', data[k:k + 8])
      self.records.append([record_id, data[k + 8:k + 8 + size]])
      k += 8 + size
    self.index = [r[0] for r in self.records].index(PING)
    body = self.records[self.index][1]
    self.header = bytearray(body[:PING_HEADER])
    self.beams = struct.unpack('>H', body[16:18])[0]
    self.sub = []
    k = PING_HEADER
    while k + 4 <= len(body):
      word = struct.unpack('>I', body[k:k + 4])[0]
      if word == 0:  # padding
        break
      self.sub.append([word >> 24, body[k + 4:k + 4 + (word & 0xffffff)]])
      k += 4 + (word & 0xffffff)

  def get(self, sub_id):
    return next(s for s in self.sub if s[0] == sub_id)

  def position(self):
    return struct.unpack('>ii', self.header[POSITION:POSITION + 8])

  def flags(self):
    return bytearray(self.get(BEAM_FLAGS)[1][:self.beams])

  def scale(self):
    """offset and multiplier of the depths, and where they are in their subrecord"""
    table = self.get(SCALE_FACTORS)[1]
    for k in range(4, len(table), 12):
      if table[k] == DEPTH:
        multiplier, offset = struct.unpack('>ii', table[k + 4:k + 12])
        return offset, multiplier, k

  def depths(self):
    offset, multiplier, _ = self.scale()
    data = self.get(DEPTH)[1]
    code = 'I' if len(data) >= 4 * self.beams else 'H'
    size = struct.calcsize(code) * self.beams
    return [v / multiplier - offset for v in struct.unpack('>%d%s' % (self.beams, code), data[:size])]

  def hypack(self):
    """A flat seafloor in 150 m, stored as HYPACK does; returns the depths."""
    self.header[DRAFT:DRAFT + 4] = bytes(4)
    depths = self.depths()
    depths = [150.1 + (d - min(depths)) / 50 for d in depths]
    offset = -int(min(depths))
    multiplier = int(65535 / (max(depths) + offset))
    raw = [int((d + offset) * multiplier + 0.501) for d in depths]
    self.get(DEPTH)[1] = struct.pack('>%dH' % self.beams, *raw)
    k = self.scale()[2]
    table = bytearray(self.get(SCALE_FACTORS)[1])
    table[k + 1] = FIELD_SIZE_TWO
    table[k + 4:k + 12] = struct.pack('>ii', multiplier, offset)
    self.get(SCALE_FACTORS)[1] = bytes(table)
    return self.depths()

  def write(self, path):
    body = bytes(self.header) + b''.join(struct.pack('>I', i << 24 | len(d)) + d for i, d in self.sub)
    self.records[self.index][1] = body + b'\0' * (-len(body) % 4)
    with open(path, 'wb') as f:
      for record_id, data in self.records:
        f.write(struct.pack('>II', len(data), record_id) + data)


class GsfProcessTest(unittest.TestCase):

  def setUp(self):
    self.tmpdir = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmpdir.cleanup)
    self.utilities = os.path.abspath('../../src/utilities')
    self.ping = Ping(INPUT)
    self.depths = self.ping.depths()
    self.assertEqual(len(self.depths), 800)

  def process(self, tide):
    """The ping after mbprocess has subtracted a constant tide (m) from its depths."""
    self.ping.write(os.path.join(self.tmpdir.name, 'line.mb121'))
    with open(os.path.join(self.tmpdir.name, 'tide.txt'), 'w') as f:
      f.write('800000000 %f\n2100000000 %f\n' % (tide, tide))
    for cmd in (['mbset', '-F121', '-Iline.mb121', '-PTIDEFILE:tide.txt', '-PTIDEFORMAT:1', '-PTIDEMODE:1'],
                ['mbprocess', '-F121', '-Iline.mb121', '-P']):
      subprocess.check_output([os.path.join(self.utilities, cmd[0])] + cmd[1:], cwd=self.tmpdir.name,
                              stderr=subprocess.STDOUT)
    return Ping(os.path.join(self.tmpdir.name, 'linep.mb121'))

  def assertDepths(self, ping, tide, delta):
    """All depths but those of null beams are the original ones less the tide."""
    self.assertEqual(ping.beams, 800)
    flags = ping.flags()
    wrong = [(k, d, o - tide) for k, (d, o) in enumerate(zip(ping.depths(), self.depths))
             if flags[k] != NULL_BEAM and abs(d - (o - tide)) > delta]
    self.assertEqual(wrong, [])

  def testNoPosition(self):
    # a ping without a position keeps the values that mean "unknown"
    self.ping.header[POSITION:POSITION + 8] = struct.pack('>ii', NO_LONGITUDE, NO_LATITUDE)
    self.assertEqual(self.process(0.0).position(), (NO_LONGITUDE, NO_LATITUDE))

  def testPositionOnTheEquator(self):
    # a latitude of zero does not change the longitude (a zero is stored as "unknown" and read as zero)
    longitude = self.ping.position()[0]
    self.ping.header[POSITION + 4:POSITION + 8] = struct.pack('>i', 0)
    self.assertEqual(self.process(0.0).position(), (longitude, NO_LATITUDE))

  def testDepthsLessThanTheOffset(self):
    # with the tide the shallowest depths do not fit the offset of the file any more
    self.assertEqual(self.ping.scale()[:2], (-4193, 1000))
    self.assertDepths(self.process(2.0), 2.0, 0.001)

  def testScaleFactorIsKept(self):
    # depths that fill the two bytes completely, and nothing to correct: nothing changes
    self.depths = self.ping.hypack()
    offset, multiplier, _ = self.ping.scale()
    self.assertGreater(multiplier, 10000)
    ping = self.process(0.0)
    self.assertDepths(ping, 0.0, 0.0)
    self.assertEqual(ping.scale()[:2], (offset, multiplier))

  def testScaleFactorIsReplaced(self):
    # offset and multiplier are replaced together, and the depths stay in steps of 0.1 mm
    self.depths = self.ping.hypack()
    for tide in (2.0, -2.0):
      ping = self.process(tide)
      self.assertDepths(ping, tide, 0.0001)
      self.assertEqual(ping.scale()[1], 10000)

  def testNullBeams(self):
    # null beams have a depth of zero, which does not make the steps of the other depths coarser
    self.depths = self.ping.hypack()
    offset, multiplier, _ = self.ping.scale()
    flags = self.ping.flags()
    flags[0] = flags[400] = NULL_BEAM
    self.ping.get(BEAM_FLAGS)[1] = bytes(flags) + self.ping.get(BEAM_FLAGS)[1][self.ping.beams:]
    ping = self.process(0.0)
    self.assertEqual(ping.flags(), flags)
    self.assertEqual(ping.scale()[:2], (offset, multiplier))
    self.assertDepths(ping, 0.0, 0.0)
    self.assertEqual([ping.depths()[k] for k in (0, 400)], [-offset, -offset])


if __name__ == '__main__':
  unittest.main()
