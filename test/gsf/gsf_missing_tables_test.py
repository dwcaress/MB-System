#!/usr/bin/env python3

"""Test of GSF (format 121) pings in which tables of the beams are missing.

GSF stores every quantity of the beams (depths, travel times, beam angles ...) in
a table of its own, and all tables are optional. The files are small parts of
public NOAA files: two pings of an EM302 (NOAA Ship Okeanos Explorer, cruise
EX1703), one ping of an EM304 with its intensity series (cruise EX2107), and four
pings of a Reson 8101 (survey boat AHI, survey AHI-03-06). The last two of these
four hold zeros in place of the beam angles, as in the original file, where the
survey software marked them as invalid. The mark (see gsf_ignored_pings_test.py)
and all other missing tables are taken out here. The files are read here
directly, not with MB-System.
"""

import os
import shutil
import struct
import subprocess
import tempfile
import unittest

TESTDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'utilities', 'testdata', 'mb121')
EM302 = '0156_20170314_153843_EX1703_MB-EM302.snipped.mb121'
EM304 = '0161_20211103_225304_EX2107_MB_EM304.snipped.mb121'
RESON_8101 = 'ahmba03214.d05.snipped.mb121'
PING = 2  # record id GSF_RECORD_SWATH_BATHYMETRY_PING
BEAMS, FLAGS = slice(16, 18), slice(20, 22)  # number of beams and ping flags in the bytes before the tables of a ping
DEPTH, ACROSS_TRACK, TRAVEL_TIME, BEAM_ANGLE, SCALE_FACTORS = 1, 2, 4, 5, 100  # table (subrecord) ids


def read(path):
  """The records of a GSF file as [record id, bytes]; pings as [PING, bytes before the tables, {table id: bytes}]."""
  with open(path, 'rb') as f:
    data = f.read()
  records = []
  k = 0
  while k + 8 <= len(data):
    size, record_id = struct.unpack('>II', data[k:k + 8])
    body = data[k + 8:k + 8 + size]
    k += 8 + size
    if record_id != PING:
      records.append([record_id, body])
      continue
    n = 42 if records[0][1].startswith(b'GSF-v02') else 56
    ping = [PING, body[:n], {}]
    while n + 4 < size:
      word = struct.unpack('>I', body[n:n + 4])[0]
      ping[2][word >> 24] = body[n + 4:n + 4 + (word & 0xffffff)]
      n += 4 + (word & 0xffffff)
    records.append(ping)
  return records


def pings(records):
  return [record for record in records if record[0] == PING]


class GsfTest(unittest.TestCase):
  """Runs the programs with changed copies of the files."""

  def setUp(self):
    self.utilities = os.path.abspath('../../src/utilities')
    for program in ('mbinfo', 'mblist', 'mbsvplist', 'mbcopy', 'mbset', 'mbprocess'):
      path = os.path.join(self.utilities, program)
      if not os.path.exists(path) and not os.path.exists(path + '.exe'):
        self.skipTest('%s not built' % path)
    self.dir = tempfile.mkdtemp()
    self.addCleanup(shutil.rmtree, self.dir)

  def run_program(self, program, *arguments):
    """Output and messages of a program that has to end normally."""
    result = subprocess.run([os.path.join(self.utilities, program), *arguments], cwd=self.dir,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    messages = result.stderr.decode(errors='replace')
    self.assertEqual(0, result.returncode, '%s %s: %s' % (program, ' '.join(arguments), messages))
    return result.stdout.decode(), messages

  def make_file(self, name, tables=(), flags=0):
    """Writes line.mb121: the file without some tables in its last ping, and with other
    ping flags: one value for all pings, a list, or None for those of the file. Returns
    its pings."""
    records = read(os.path.join(TESTDATA, name))
    for table in tables:
      del pings(records)[-1][2][table]
    for i, ping in enumerate(pings(records)):
      if flags is not None:
        value = struct.pack('>H', flags if isinstance(flags, int) else flags[i])
        ping[1] = ping[1][:FLAGS.start] + value + ping[1][FLAGS.stop:]
    with open(os.path.join(self.dir, 'line.mb121'), 'wb') as f:
      for record in records:
        body = record[1]
        if record[0] == PING:
          body += b''.join(struct.pack('>I', i << 24 | len(table)) + table for i, table in record[2].items())
          body += b'\0' * (-len(body) % 4)
        f.write(struct.pack('>II', len(body), record[0]) + body)
    return pings(records)

  def soundings(self, name='line.mb121'):
    """{ping: [(beam, depth, acrosstrack distance, alongtrack distance), ...]} of the good beams."""
    result = {}
    for line in self.run_program('mblist', '-F121', '-I' + name, '-MA', '-ON#zDE')[0].splitlines():
      ping, *sounding = line.split()
      result.setdefault(int(ping), []).append(tuple(float(value) for value in sounding))
    return result

  def process(self):
    """Writes linep.mb121: line.mb121 recalculated with its sound speed profile. Returns the messages."""
    self.run_program('mbsvplist', '-F121', '-O', '-Iline.mb121')
    self.run_program('mbset', '-F121', '-Iline.mb121', '-PSVPFILE:line.mb121_000.svp', '-PANGLEMODE:0')
    return self.run_program('mbprocess', '-F121', '-Iline.mb121', '-P')[1]

  def listing(self, program, *options):
    return self.run_program(program, '-F121', '-Iline.mb121', *options)[0]


class GsfMissingTablesTest(GsfTest):

  def testReading(self):
    # a ping has no soundings without the depths or the acrosstrack distances, and the
    # soundings of the file without any other table
    for name in (EM302, EM304, RESON_8101):
      self.make_file(name)
      sound_speeds = self.listing('mbsvplist', '-S')
      travel_times = self.listing('mblist', '-MA', '-ON#,T')
      complete = self.soundings()
      last = max(complete)
      without_last = {ping: soundings for ping, soundings in complete.items() if ping != last}
      for table, expected in ((DEPTH, without_last), (ACROSS_TRACK, without_last),
                              (TRAVEL_TIME, complete), (BEAM_ANGLE, complete)):
        with self.subTest(name, table=table):
          self.make_file(name, [table])
          self.listing('mbinfo')
          self.assertEqual(sound_speeds, self.listing('mbsvplist', '-S'))
          if expected:  # mblist refuses files without soundings in their first ping
            self.assertEqual(expected, self.soundings())
          if table == BEAM_ANGLE:
            self.assertEqual(travel_times, self.listing('mblist', '-MA', '-ON#,T'))

  def testOtherTablesAreKept(self):
    # mbcopy and mbprocess write the number of beams and the tables that are there as
    # they were (the scale factors in another form)
    for name in (EM302, EM304, RESON_8101):
      for table in (DEPTH, ACROSS_TRACK, TRAVEL_TIME, BEAM_ANGLE):
        with self.subTest(name, table=table):
          expected = self.make_file(name, [table])
          self.run_program('mbcopy', '-F121/121', '-Iline.mb121', '-Ocopy.mb121')
          self.process()
          for output in ('copy.mb121', 'linep.mb121'):
            written = pings(read(os.path.join(self.dir, output)))
            self.assertEqual(len(expected), len(written))
            (header, tables), (new_header, new_tables) = expected[-1][1:], written[-1][1:]
            self.assertEqual(header[BEAMS], new_header[BEAMS])
            self.assertNotIn(table, new_tables)
            for i in tables:
              if i != SCALE_FACTORS:
                self.assertEqual(tables[i], new_tables.get(i), '%s, table %d' % (output, i))

  def testIntensitySeries(self):
    # the beam angles are not needed to read the intensity series
    samples = []
    for tables in ((), (BEAM_ANGLE,)):
      self.make_file(EM304, tables)
      samples.append([float(line.split()[-1]) for line in self.listing('mblist', '-D5').splitlines()])
    self.assertGreater(len(samples[0]), 1000)
    self.assertEqual(*samples)

  def testRecalculation(self):
    # A ping without travel times or beam angles keeps its soundings: they are not
    # calculated from the values of the ping before. The other pings are recalculated.
    self.make_file(EM302)
    stored = self.soundings()
    self.assertNotIn('were not recalculated', self.process())
    recalculated = self.soundings('linep.mb121')
    for ping in (1, 2):
      self.assertNotEqual(stored[ping], recalculated[ping])
    for table in (TRAVEL_TIME, BEAM_ANGLE):
      with self.subTest(table=table):
        self.make_file(EM302, [table])
        messages = self.process()
        self.assertEqual({1: recalculated[1], 2: stored[2]}, self.soundings('linep.mb121'))
        self.assertRegex(messages, r'1 of 2 pings of <.*line\.mb121> have no travel times or beam angles')

  def testZeroBeamAngles(self):
    # zeros in place of the beam angles are unknown angles, not beams straight down
    self.make_file(RESON_8101)
    stored = self.soundings()
    messages = self.process()
    soundings = self.soundings('linep.mb121')
    self.assertRegex(messages, r'2 of 4 pings of <.*line\.mb121> have no travel times or beam angles')
    self.assertEqual([1, 2, 3, 4], sorted(soundings))
    for ping in (1, 2):
      self.assertNotEqual(stored[ping], soundings[ping])
    for ping in (3, 4):
      self.assertEqual(stored[ping], soundings[ping])
      self.assertEqual({(-0.1, 0.0, 0.0)}, {sounding[1:] for sounding in soundings[ping]})


if __name__ == '__main__':
  unittest.main()
