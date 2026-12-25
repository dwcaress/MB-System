#!/usr/bin/env python3

"""Test of GSF (format 121) pings that are marked as unusable.

The first bit of the ping flags says that a ping cannot be used. The other bits only
give the reason, or tell which corrections were applied to the ping. The Reson 8101 file
(see gsf_missing_tables_test.py) has two good pings with verified tides and two pings that
the survey software marked because of a bad sound speed profile.
"""

import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gsf_missing_tables_test as gsf

GOOD, UNUSABLE = 0xc000, 0xc401  # ping flags of the Reson 8101 file
IGNORE_PING = 0x0001  # GSF_IGNORE_PING
MANUAL = 0x05  # MB-System's flag for beams flagged by hand
BEAM_FLAGS, INTENSITY_SERIES = 16, 21  # table ids
UNFLAG = 2  # MBP_EDIT_UNFLAG


class GsfIgnoredPingsTest(gsf.GsfTest):

  def flags(self, name='line.mb121'):
    """{ping: [flag of each beam]}"""
    result = {}
    for line in self.run_program('mblist', '-F121', '-I' + name, '-MA', '-U3', '-ON#F')[0].splitlines():
      ping, _, flag = line.split()
      result.setdefault(int(ping), []).append(int(flag))
    return result

  def written(self, name):
    """[(ping flags, tables)] of each ping of a file."""
    return [(struct.unpack('>H', header[gsf.FLAGS])[0], tables)
            for _, header, tables in gsf.pings(gsf.read(os.path.join(self.dir, name)))]

  def testReading(self):
    # all good beams of marked pings are read as flagged by hand
    self.make_file(gsf.RESON_8101)
    unmarked = self.flags()
    self.assertEqual([1, 2, 3, 4], sorted(self.soundings()))
    self.make_file(gsf.RESON_8101, flags=None)
    self.assertEqual([1, 2], sorted(self.soundings()))
    flags = self.flags()
    for ping in (1, 2):
      self.assertEqual(unmarked[ping], flags[ping])
    for ping in (3, 4):
      self.assertIn(0, unmarked[ping])
      self.assertEqual([flag if flag & 1 else flag | MANUAL for flag in unmarked[ping]], flags[ping])

  def testOtherBits(self):
    # the other bits do not matter
    self.make_file(gsf.RESON_8101)
    soundings = self.soundings()
    for bits in (GOOD, 0x0400, 0xffff & ~IGNORE_PING):
      with self.subTest(bits=hex(bits)):
        self.make_file(gsf.RESON_8101, flags=bits)
        self.assertEqual(soundings, self.soundings())

  def testWriting(self):
    # the marks are kept. mbcopy writes the beam flags as they were, mbprocess as they are read
    self.make_file(gsf.RESON_8101, flags=None)
    original = self.written('line.mb121')
    self.run_program('mbcopy', '-F121/121', '-Iline.mb121', '-Ocopy.mb121')
    self.process()
    copy, processed = self.written('copy.mb121'), self.written('linep.mb121')
    self.assertEqual([GOOD, GOOD, UNUSABLE, UNUSABLE], [flags for flags, _ in original])
    self.assertEqual([flags for flags, _ in original], [flags for flags, _ in copy])
    self.assertEqual([flags for flags, _ in original], [flags for flags, _ in processed])
    for i in range(4):
      self.assertEqual(original[i][1][BEAM_FLAGS], copy[i][1][BEAM_FLAGS])
    self.assertEqual(self.flags(), {i + 1: list(tables[BEAM_FLAGS]) for i, (_, tables) in enumerate(processed)})

  def testUnflaggedBeam(self):
    # a beam unflagged in mbedit is good again, and its ping is not marked any more
    self.make_file(gsf.RESON_8101, flags=None)
    beam = self.flags()[4].index(MANUAL)
    time = float(self.listing('mblist', '-ON#M').splitlines()[3].split()[-1])
    with open(os.path.join(self.dir, 'line.mb121.esf'), 'wb') as f:
      f.write(b'ESFVERSION03\nESF Mode: 0\n'.ljust(1024, b'\0') + struct.pack('>dii', time, beam, UNFLAG))
    self.run_program('mbset', '-F121', '-Iline.mb121', '-PEDITSAVEFILE:line.mb121.esf')
    self.run_program('mbprocess', '-F121', '-Iline.mb121', '-P')
    self.assertEqual([GOOD, GOOD, UNUSABLE, UNUSABLE & ~IGNORE_PING],
                     [flags for flags, _ in self.written('linep.mb121')])
    soundings = self.soundings('linep.mb121')
    self.assertEqual([1, 2, 4], sorted(soundings))
    self.assertEqual([beam], [sounding[0] for sounding in soundings[4]])

  def testIntensitySeries(self):
    # the intensity series of a marked ping is not read as sidescan, and stays in the file
    self.make_file(gsf.EM304)
    self.assertRegex(self.listing('mbinfo'), r'Number of Good Pixels: +[1-9]')
    self.make_file(gsf.EM304, flags=IGNORE_PING)
    self.assertRegex(self.listing('mbinfo'), r'Number of Good Pixels: +0 ')
    self.process()
    (_, original), = self.written('line.mb121')
    (flags, processed), = self.written('linep.mb121')
    self.assertEqual(IGNORE_PING, flags)
    self.assertEqual(original[INTENSITY_SERIES], processed[INTENSITY_SERIES])


if __name__ == '__main__':
  unittest.main()
