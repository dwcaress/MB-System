#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  mbio_py_watercolumn_r2sonic_test.py  8/12/2026
#
#    Copyright (c) 2026 by
#    Christian dos Santos Ferreira
#      MARUM
#      University of Bremen
#      Bremen Germany
#    David W. Caress (caress@mbari.org)
#      Monterey Bay Aquarium Research Institute
#      Moss Landing, California, USA
#    Dale N. Chayes
#      Center for Coastal and Ocean Mapping
#      University of New Hampshire
#      Durham, New Hampshire, USA
#
#    See README.md file for copying and redistribution conditions.
#--------------------------------------------------------------------
"""Water column of R2Sonic data (format 271, WCD0 packets) through MBIO (mb_extract_wc)
and mbio_py, on a synthetic *.wc file."""

import math
import os
import sys
import tempfile
import unittest

import numpy as np

import mbio_py as mb
from mbio_py import constants as K

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_r2sonic as S  # noqa: E402

MBF_R2SONICR = 271


class WaterColumnR2SonicTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.tmp = tempfile.TemporaryDirectory()
    cls.wc = S.write_wc(cls.tmp.name)
    with mb.Reader(cls.wc, format=MBF_R2SONICR) as r:
      cls.records = list(r)
    cls.wc_records = [rec for rec in cls.records if rec.kind == K.MB_DATA_WATER_COLUMN]

  @classmethod
  def tearDownClass(cls):
    cls.tmp.cleanup()

  def test_name_not_recognised(self):
    """As for Kongsberg *.kmwcd files, mb_get_format() does not take *.wc as an R2Sonic file."""
    self.assertEqual(mb.get_format(self.wc), 0)

  def test_records(self):
    """The fragment of an earlier ping is skipped; the BTH0 packet ends the first ping and is
    read as a survey ping; the end of the file ends the second."""
    kinds = [(rec.kind, rec.ping_number) for rec in self.records
             if rec.kind in (K.MB_DATA_WATER_COLUMN, K.MB_DATA_DATA)]
    self.assertEqual(kinds, [(K.MB_DATA_WATER_COLUMN, S.PING0), (K.MB_DATA_DATA, S.PING0),
                             (K.MB_DATA_WATER_COLUMN, S.PING0 + 1)])
    self.assertTrue(all(rec.water_column is not None for rec in self.wc_records))

  def test_geometry(self):
    for p, rec in enumerate(self.wc_records):
      wc = rec.water_column
      self.assertAlmostEqual(wc.time_d, S.ping_time(S.PING0 + p), places=6)
      self.assertEqual(wc.nbeams, S.NBEAMS)
      # angles from the vertical: the A1 angle minus the roll of A1 more info[0]
      np.testing.assert_allclose(wc.angle_across, np.degrees(np.array(S.ANGLES) - S.ROLL_INFO), atol=1e-4)
      np.testing.assert_allclose(wc.angle_along, 0.0)
      np.testing.assert_allclose(wc.sample_interval, 1.0 / S.SAMPLE_RATE, rtol=1e-6)
      np.testing.assert_allclose(wc.soundspeed, S.SOUND_SPEED)
      np.testing.assert_array_equal(wc.start_sample, 0)
      np.testing.assert_array_equal(wc.swath, 0)
      np.testing.assert_array_equal(wc.detect_sample, 0.0)
    self.assertEqual(list(self.wc_records[0].water_column.nsamples), [S.TOTAL_SAMPLES] * S.NBEAMS)
    self.assertEqual(list(self.wc_records[1].water_column.nsamples), [S.NSAMPLES_LAST] * S.NBEAMS)

  def test_amplitudes(self):
    """20 log10 of the magnitudes, of M2 (magnitude and phase) and M1 (magnitude) sections;
    the samples of the missing section are 0 dB."""
    for p, rec in enumerate(self.wc_records):
      wc = rec.water_column
      for b in range(S.NBEAMS):
        for k in range(wc.nsamples[b]):
          missing = p == 0 and S.MISSING[0] <= b < S.MISSING[0] + 2 and S.MISSING[1] <= k < S.MISSING[1] + 3
          expected = 0.0 if missing else 20.0 * math.log10(S.magnitude(S.PING0 + p, b, k))
          self.assertAlmostEqual(float(wc.amplitude[b, k]), expected, places=3, msg="ping %d beam %d sample %d"
                                 % (p, b, k))


if __name__ == "__main__":
  unittest.main()
