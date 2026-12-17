#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests of dual head EM3002 data, incomplete pings and damaged records in formats 56 and 57.

Synthetic lines (Kongsberg EM datagram format 850-160692: I, P, D, f and S datagrams). The two
sonar heads are at different depths, and every sounding has its own depth and distance.
"""

import os
import struct
import subprocess
import tempfile
import unittest

EM3002 = 3020
DATE = 20260102
RATE = 14000
NBEAMS = 40                        # per head
NPINGS = 8
SERIALS = (478, 480)
TRANSDUCER_DEPTH = (341, 330)      # cm
FULL = list(range(NBEAMS))


def datagram(kind, ping, serial, msec, body):
  data = struct.pack('<BBHIIHH', 2, ord(kind), EM3002, DATE, msec, ping, serial) + body
  if len(data) % 2 == 0:  # the spare byte that gives the datagram an even length
    data += b'\0'
  return struct.pack('<I', len(data) + 3) + data + struct.pack('<BH', 3, sum(data[1:]) & 0xFFFF)


def depth(ping, head, beam):
  """Depth below the transducer (cm)."""
  return 2000 + 10 * ping + 200 * head + beam


def across(head, beam):
  """Acrosstrack distance (cm)."""
  return (-3000 if head == 0 else 100) + 70 * beam


def level(ping, head, beam):
  """Seabed image sample (0.5 dB)."""
  return -20 - 2 * ping - 30 * head - beam % 5


def expected_soundings(ping, head, beams=FULL):
  """Beam number, depth (m) and distance (m) of the soundings, as listed."""
  return [(b + NBEAMS * head, round((depth(ping, head, b) + TRANSDUCER_DEPTH[head]) / 100, 2), round(across(head, b) / 100, 2))
          for b in beams]


def write_line(path, beams=None, numbers=None, heads=None, skip=(), image_delay=None, start=True, pixels=None):
  """Format 56 file.

  beams: beams with soundings, by (ping, head)
  numbers: function changing the beam numbers of the depth datagram, by (ping, head)
  heads: heads recorded, by ping
  skip: (datagram, ping, head) left out
  image_delay: time (msec) by which the seabed images are later than the depths, by ping
  start: with a start datagram
  """
  out = b''
  if start:
    out += datagram('I', 1, SERIALS[0], 0, struct.pack('<H', SERIALS[1]) + b'WLZ=0.00,S1Z=0.00,S2Z=0.00,')
  for p in range(-1, NPINGS + 1):
    msec = 3600000 + 1000 * p
    out += datagram('P', p + 2, SERIALS[0], msec,
                    struct.pack('<iiHHHHBB', int(53.0 * 2e7) + 100 * p, int(-5.0 * 1e7), 0, 200, 0, 0, 1, 0))
    if not 0 <= p < NPINGS:
      continue
    for h in (heads or {}).get(p, (0, 1)):
      used = (beams or {}).get((p, h), FULL)
      number = (numbers or {}).get((p, h), lambda b: b + 1)
      d = struct.pack('<HHHBBBBH', 0, 15000, TRANSDUCER_DEPTH[h], NBEAMS, len(used), 1, 1, RATE)
      f = struct.pack('<HHIiHHHH', 1, len(used), 100 * RATE, 0, 15000, NBEAMS, 0, 0)
      f += struct.pack('<hHIIIHBB', 0, 0, 150, 0, 300000, 667, 0, 0)
      s = struct.pack('<HHHHHbbHBB', 7200, 150, 300, 0, 0, -10, -20, 15, 100, len(used))
      samples = b''
      for b in used:
        x = across(h, b)
        d += struct.pack('<hhhhHHBBbB', depth(p, h, b), x, 0, 9000 - abs(x) // 2, 9000 if x > 0 else 27000,
                         1000 + 10 * abs(b - 20), 10, 10, level(p, h, b), number(b))
        f += struct.pack('<hHBBBBhH', 0, 2000, 0, 0, 10, 10, b, 0)
        s += struct.pack('<BbHH', b, 1, 3, 1)
        samples += struct.pack('<3b', *([level(p, h, b)] * 3))
      for kind, body in (('D', d + b'\0'), ('f', f), ('S', s + samples)):
        if (kind, p, h) not in skip:
          out += datagram(kind, p + 1, SERIALS[h], msec + ((image_delay or {}).get(p, 0) if kind == 'S' else 0), body)
  with open(path, 'wb') as f:
    f.write(out)


class Simrad2DualHeadTest(unittest.TestCase):

  def setUp(self):
    self.tmp = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmp.cleanup)
    self.bin = os.path.abspath('../../src/utilities')

  def path(self, name):
    return os.path.join(self.tmp.name, name)

  def run_program(self, *args):
    return subprocess.run([os.path.join(self.bin, args[0])] + list(args[1:]), cwd=self.tmp.name, check=True,
                          capture_output=True, text=True, errors='replace').stdout

  def rows(self, name, *args):
    out = self.run_program('mblist', '-I', name, '-F' + name[-2:], *args)
    return [[float(v) for v in line.split()] for line in out.splitlines()]

  def soundings(self, name):
    """Beam number, depth and distance of the soundings, by ping."""
    pings = {}
    for number, beam, z, x in self.rows(name, '-MA', '-ON#zD'):
      pings.setdefault(int(number), []).append((int(beam), round(z, 2), round(x, 2)))
    return [pings[k] for k in sorted(pings)]

  def sidescan(self, name):
    """Distance and value of the sidescan pixels with data, by head and ping number."""
    pings = {}
    for number, x, value in self.rows(name, '-NA', '-ONDb'):
      pings.setdefault(int(number), []).append((x, value))
    return [[[v for v in pings.get(p + 1, []) if (v[0] > 0) == bool(h)] for h in (0, 1)] for p in range(NPINGS)]

  def copy(self, name, out):
    self.run_program('mbcopy', '-F%s/%s' % (name[-2:], out[-2:]), '-I', name, '-O', out)

  def process(self, name):
    self.run_program('mbset', '-F57', '-I', name, '-PROLLBIASMODE:1', '-PROLLBIAS:0.0')
    self.run_program('mbprocess', '-F57', '-I', name)
    return name.replace('.', 'p.')

  def testSoundingsUnchangedByWriting(self):
    """Writing must not move soundings, whichever beams and heads a ping has."""
    beams = {(1, 0): FULL[:-3], (2, 1): FULL[4:], (3, 0): [], (4, 1): [], (5, 0): FULL[2:30]}
    write_line(self.path('line.mb56'), beams=beams, heads={6: (0,)})
    expected = [sum((expected_soundings(p, h, beams.get((p, h), FULL)) for h in ((0,) if p == 6 else (0, 1))), [])
                for p in range(NPINGS)]
    self.assertEqual(self.soundings('line.mb56'), expected)
    self.copy('line.mb56', 'line.mb57')
    self.assertEqual(self.soundings('line.mb57'), expected)
    image = self.sidescan('line.mb57')
    once = self.process('line.mb57')
    self.assertEqual(self.soundings(once), expected)
    self.assertEqual(self.sidescan(once), image)
    twice = self.process(once)
    self.assertEqual(self.soundings(twice), expected)
    self.assertEqual(self.sidescan(twice), image)

  def testRecordMissingForOneHead(self):
    """A head without a record must not get that of the ping before, nor give it to the other head."""
    write_line(self.path('whole.mb56'))
    whole = self.sidescan('whole.mb56')
    for ping in whole:
      self.assertGreater(min(len(head) for head in ping), 20)
    for head in (0, 1):
      write_line(self.path('line.mb56'), skip=(('S', 3, head), ('f', 5, head)))
      self.copy('line.mb56', 'line.mb57')
      self.copy('line.mb57', 'back.mb56')
      for name in ('line.mb56', 'line.mb57', 'back.mb56'):
        image = self.sidescan(name)
        for p in range(NPINGS):
          self.assertEqual(len(image[p][1]), 0 if (p, head) == (3, 1) else len(whole[p][1]), (name, p))
          # a ping whose first head has no seabed image is given none
          self.assertEqual(len(image[p][0]), 0 if (p, head) == (3, 0) else len(whole[p][0]), (name, p))

  def testImageTimeStamp(self):
    """Depth and seabed image datagrams of one ping can have time stamps 1 msec apart."""
    write_line(self.path('whole.mb56'))
    write_line(self.path('line.mb56'), image_delay={2: 1, 4: -1})
    self.copy('line.mb56', 'line.mb57')
    for name in ('line.mb56', 'line.mb57'):
      self.assertEqual(self.soundings(name), self.soundings('whole.mb56'))
      self.assertEqual([[len(head) for head in ping] for ping in self.sidescan(name)],
                       [[len(head) for head in ping] for ping in self.sidescan('whole.mb56')])

  def testDamagedDepths(self):
    """Depth datagrams with impossible beam numbers are rejected, and the other pings are read."""
    for head in (0, 1):
      for number in (lambda b: 0, lambda b: b + 200, lambda b: 255 - b):
        write_line(self.path('line.mb56'), numbers={(3, head): number})
        self.copy('line.mb56', 'line.mb57')
        for name in ('line.mb56', 'line.mb57'):
          pings = self.soundings(name)
          for p in range(NPINGS):
            if p != 3:
              self.assertIn(expected_soundings(p, 0) + expected_soundings(p, 1), pings)

  def testNoStartDatagram(self):
    """Without a start datagram the number of heads is unknown, and one head is read."""
    write_line(self.path('line.mb56'), start=False, heads={p: (0,) for p in range(NPINGS)})
    self.assertEqual(self.soundings('line.mb56'), [expected_soundings(p, 0) for p in range(NPINGS)])
    self.copy('line.mb56', 'line.mb57')
    self.assertEqual(self.soundings('line.mb57'), [expected_soundings(p, 0) for p in range(NPINGS)])

  def testRecordsOutOfOrder(self):
    """A late seabed image or a damaged ping counter does not make a ping come twice."""
    write_line(self.path('whole.mb56'))
    with open(self.path('whole.mb56'), 'rb') as f:
      data = f.read()
    records = []
    i = 0
    while i < len(data):
      size = 4 + struct.unpack_from('<I', data, i)[0]
      records.append(data[i:i + size])
      i += size

    def index(kind, ping, head):
      return next(i for i, r in enumerate(records)
                  if r[5] == ord(kind) and struct.unpack_from('<HH', r, 16) == (ping + 1, SERIALS[head]))

    late = list(records)
    late.insert(index('D', 4, 0), late.pop(index('S', 3, 1)))  # after the depths of the next ping
    damaged = list(records)
    record = bytearray(damaged[index('f', 3, 0)])
    struct.pack_into('<H', record, 16, 900)
    damaged[index('f', 3, 0)] = bytes(record)
    for lines in (late, damaged):
      with open(self.path('line.mb56'), 'wb') as f:
        f.write(b''.join(lines))
      self.copy('line.mb56', 'line.mb57')
      for name in ('line.mb56', 'line.mb57'):
        self.assertEqual(self.soundings(name), self.soundings('whole.mb56'))
        self.assertEqual(len(self.rows(name, '-O#')), NPINGS)

  def testLastPingOfOneHead(self):
    """The last ping of a file is read if only one head recorded it, and without a stop datagram."""
    for head in (0, 1):
      write_line(self.path('line.mb56'), heads={NPINGS - 1: (head,)})
      self.copy('line.mb56', 'line.mb57')
      for name in ('line.mb56', 'line.mb57'):
        last = self.soundings(name)[-1]
        self.assertEqual(len(self.soundings(name)), NPINGS)
        self.assertEqual([row[1:] for row in last], [row[1:] for row in expected_soundings(NPINGS - 1, head)])

  def testDamagedPixelCount(self):
    """The processed sidescan of format 57 has at most 1024 pixels."""
    write_line(self.path('line.mb56'))
    self.copy('line.mb56', 'line.mb57')
    with open(self.path('line.mb57'), 'rb') as f:
      data = bytearray(f.read())
    i = 0
    records = []
    while i + 8 < len(data):
      order = next(o for o in '<>' if struct.unpack_from(o + 'I', data, i)[0] < 100000)
      if data[i + 4:i + 6] == b'\x02\xe2':
        records.append((i, order))
      i += 4 + struct.unpack_from(order + 'I', data, i)[0]
    self.assertEqual(len(records), 2 * NPINGS)
    i, order = records[7]
    self.assertEqual(struct.unpack_from(order + 'H', data, i + 8 + 30)[0], 1024)
    struct.pack_into(order + 'H', data, i + 8 + 30, 9999)
    with open(self.path('bad.mb57'), 'wb') as f:
      f.write(data)
    self.copy('bad.mb57', 'copy.mb57')
    self.assertEqual(self.sidescan('copy.mb57'), self.sidescan('bad.mb57'))
    whole = self.sidescan('line.mb57')
    image = self.sidescan('bad.mb57')
    self.assertEqual(image[:3] + image[4:], whole[:3] + whole[4:])
    self.assertEqual(image[3][1], [])


if __name__ == '__main__':
  unittest.main()
