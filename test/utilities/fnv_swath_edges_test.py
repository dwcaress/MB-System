#!/usr/bin/env python3

# See README file for copying and redistribution conditions.

"""Tests of the port and starboard positions in the .fnv files of mbpreprocess and mbprocess.

The last four columns of a .fnv file are the positions of the outermost usable beams of a ping. A
ping without usable beams has the ship's position in both.
"""

import math
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

MB_PATH_MAXLINE = 1024
MBP_EDIT_ZERO = 3                  # makes a null beam


def km(a, b):
  """Distance between two positions (longitude, latitude)."""
  (lon1, lat1), (lon2, lat2) = [[float(v) for v in p] for p in (a, b)]
  return 111.3 * math.hypot((lon2 - lon1) * math.cos(math.radians(lat1)), lat2 - lat1)


class FnvSwathEdgesTest(unittest.TestCase):

  def setUp(self):
    self.tmp = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmp.cleanup)
    self.bin = os.path.abspath('../../src/utilities')
    self.env = dict(os.environ, PATH=self.bin + os.pathsep + os.environ.get('PATH', ''))

  def path(self, name):
    return os.path.join(self.tmp.name, name)

  def copy(self, name):
    testdata = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata')
    shutil.copy(os.path.join(testdata, name), self.tmp.name)

  def run_program(self, *args):
    subprocess.run([os.path.join(self.bin, args[0])] + list(args[1:]), cwd=self.tmp.name, env=self.env,
                   check=True, capture_output=True)

  def pings(self, name):
    """Time and the ship, port and starboard positions of each ping, as printed."""
    with open(self.path(name)) as f:
      lines = [line.split() for line in f if not line.startswith('#')]
    return [(v[6], v[7:9], v[15:17], v[17:19]) for v in lines]

  def check(self, name, at_ship):
    """at_ship: for each ping, whether it has no usable beams."""
    pings = self.pings(name)
    self.assertEqual(len(at_ship), len(pings))
    for i, (_, ship, port, stbd) in enumerate(pings):
      with self.subTest(file=name, ping=i):
        if at_ship[i]:
          self.assertEqual([ship, ship], [port, stbd])
        else:  # the outermost beams are 3.5 km from the ship, on both sides
          self.assertGreater(km(ship, port), 3.0)
          self.assertGreater(km(ship, stbd), 3.0)
          self.assertGreater(km(port, stbd), 6.0)

  def process_null_beams(self):
    """Processed EM120 line of three pings, the second one with null beams only.

    The null beams keep their distances in the file.
    """
    self.copy('mb56/nbp1403-filtered-em120.mb56')
    self.run_program('mbpreprocess', '--input=nbp1403-filtered-em120.mb56', '--format=56')
    self.check('nbp1403-filtered-em120.mb57.fnv', [False, False, False])
    time_d = float(self.pings('nbp1403-filtered-em120.mb57.fnv')[1][0])
    # the edits that mbclean writes for a ping outside its --bounds
    with open(self.path('nbp1403-filtered-em120.mb57.esf'), 'wb') as esf:
      esf.write(b'ESFVERSION03\nESF Mode: 0\n'.ljust(MB_PATH_MAXLINE, b'\0'))
      for beam in range(191):
        esf.write(struct.pack('>dii', time_d, beam, MBP_EDIT_ZERO))
    self.run_program('mbset', '-F57', '-Inbp1403-filtered-em120.mb57',
                     '-PEDITSAVEFILE:nbp1403-filtered-em120.mb57.esf')
    self.run_program('mbprocess', '-F57', '-Inbp1403-filtered-em120.mb57')

  def testNullBeamsMbprocess(self):
    self.process_null_beams()
    self.check('nbp1403-filtered-em120p.mb57.fnv', [False, True, False])

  def testNullBeamsMbpreprocess(self):
    self.process_null_beams()
    self.run_program('mbpreprocess', '--input=nbp1403-filtered-em120p.mb57', '--format=57')
    self.check('nbp1403-filtered-em120pr.mb57.fnv', [False, True, False])

  def testNoBeams(self):
    self.copy('mb192/TN136HS.309.snipped.mb192')
    self.run_program('mbpreprocess', '--input=TN136HS.309.snipped.mb192', '--format=192')
    self.check('TN136HS.309.snippedr.mb192.fnv', [True, True])
    self.run_program('mbset', '-F192', '-ITN136HS.309.snipped.mb192', '-PMETAVESSEL:Test')
    self.run_program('mbprocess', '-F192', '-ITN136HS.309.snipped.mb192')
    self.check('TN136HS.309.snippedp.mb192.fnv', [True, True])


if __name__ == '__main__':
  unittest.main()
