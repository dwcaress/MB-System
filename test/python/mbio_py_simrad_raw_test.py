#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  mbio_py_simrad_raw_test.py  29/11/2026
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
"""Simrad and Kongsberg single beam echosounder *.raw files (format 177, MBF_SIMEKRAW)
through MBIO and mbio_py, on synthetic EK60 and EK80 files: positions, bottom depths,
received power and Sv, recomputed here with numpy from the Kongsberg and echopype
formulas."""

import ctypes as C
import math
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

import numpy as np

import mbio_py as mb
from mbio_py import constants as K
from mbio_py._lib import lib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_simrad_raw as S  # noqa: E402

VALUE_SV, VALUE_PR, VALUE_TS, VALUE_ALONG, VALUE_ATHWART = 0, 1, 2, 3, 4  # MBSYS_SIMRADEK_VALUE_*


def read(path, value=VALUE_SV):
  """The survey records of a file, with water column, read as Sv or Pr."""
  with mb.Reader(path) as r:
    err = C.c_int()
    status = lib.mbsys_simradek_set_value(0, C.c_void_p(r._mbio.value), value, C.byref(err))
    assert status == K.MB_SUCCESS, err.value
    return [rec for rec in r if rec.kind == K.MB_DATA_DATA]


def nearest(table, value):
  return int(np.argmin(np.abs(np.asarray(table) - value)))


def absorption_fg(f, t, s, p, ph, c):
  """Francois and Garrison (1982) absorption (dB/m), f in Hz, p in dbar."""
  f = f / 1000.0
  a1 = 8.86 / c * 10 ** (0.78 * ph - 5)
  f1 = 2.8 * math.sqrt(s / 35) * 10 ** (4 - 1245 / (t + 273))
  a2 = 21.44 * s / c * (1 + 0.025 * t)
  p2 = 1 - 1.37e-4 * p + 6.2e-9 * p * p
  f2 = 8.17 * 10 ** (8 - 1990 / (t + 273)) / (1 + 0.0018 * (s - 35))
  p3 = 1 - 3.83e-5 * p + 4.9e-10 * p * p
  if t < 20:
    a3 = 4.937e-4 - 2.59e-5 * t + 9.11e-7 * t * t - 1.5e-8 * t ** 3
  else:
    a3 = 3.964e-4 - 1.146e-5 * t + 1.45e-7 * t * t - 6.5e-10 * t ** 3
  return (a1 * f1 * f * f / (f * f + f1 * f1) + a2 * p2 * f2 * f * f / (f * f + f2 * f2) + a3 * p3 * f * f) / 1000.0


def replica(pulse, f0, f1, slope, fs):
  """The transmit pulse through the synthetic filters (echopype tapered_chirp and
  filter_decimate_chirp) and its sampling frequency."""
  n = int(math.floor(pulse * float(np.float32(fs))))
  t = np.arange(n) / fs
  y = np.cos(np.pi * (f1 - f0) / pulse * t * t + 2 * np.pi * f0 * t)
  L = int(round(pulse * fs * slope * 2.0))
  if L > 1:
    w = 0.5 * (1.0 - np.cos(2.0 * np.pi * np.arange(L) / (L - 1)))
    w1, w2 = w[:L // 2], w[L // 2:]
    y[:len(w1)] *= w1
    y[n - len(w2):] *= w2
  y = y / np.max(y)
  h1 = np.array([complex(*v) for v in S.FILTER1[0]])
  h2 = np.array([complex(*v) for v in S.FILTER2[0]])
  y1 = np.convolve(y, h1)[::S.FILTER1[1]]
  y2 = np.convolve(y1, h2)[::S.FILTER2[1]]
  return y2, fs / (S.FILTER1[1] * S.FILTER2[1])


def tau_effective(pulse, frequency, slope, fs, f_end=None):
  """Effective pulse duration (echopype get_tau_effective): of the transmit signal for CW,
  of its normalised autocorrelation for FM."""
  y2, fs_deci = replica(pulse, frequency, frequency if f_end is None else f_end, slope, fs)
  if f_end is None or f_end == frequency:
    p = np.abs(y2) ** 2
  else:
    p = np.abs(np.convolve(y2, np.flip(np.conj(y2))) / np.linalg.norm(y2) ** 2) ** 2
  return p.sum() / (p.max() * fs_deci)


def compress(x, r):
  """Pulse compression as echopype compress_pulse: correlation with the replica / |replica|^2."""
  return np.convolve(x, np.flip(np.conj(r)))[r.size - 1:] / np.sum(np.abs(r) ** 2)


def ts(pr, offset, dt, c, frequency, power, gain, alpha, shift):
  """TS of received power samples (dB): 40 log r', no pulse duration, beam angle or Sa."""
  k = np.arange(len(pr)) + offset
  r = np.maximum(k * dt * c / 2 - shift, dt * c / 4)
  lam = c / frequency
  return pr + 40 * np.log10(r) + 2 * alpha * r - 10 * np.log10(power * lam * lam / (16 * np.pi ** 2)) - 2 * gain


def angle_bytes(ping, n, along, step):
  """The angle bytes the synthetic files write (athwartship, alongship pairs), as signed values."""
  b = np.array([(k * step + ping) % 256 for k in range(2 * n)], dtype=np.uint8).astype(np.int8).astype(float)
  return b[1::2] if along else b[0::2]


def sv(pr, offset, dt, c, frequency, power, tau, gain, sa, eba, alpha, shift):
  """Sv of received power samples (dB): the EK60/EK80 equation with the TVG range r'."""
  k = np.arange(len(pr)) + offset
  r = k * dt * c / 2 - shift
  r = np.maximum(r, dt * c / 4)
  lam = c / frequency
  csv = 10 * np.log10(power * lam * lam * c * tau / (32 * np.pi ** 2)) + 2 * gain + eba + 2 * sa
  return pr + 20 * np.log10(r) + 2 * alpha * r - csv


def fm_level(pr, c, spreading):
  """Sv (spreading 20) or TS (40) of the synthetic FM ping of channel 0 from its received power."""
  env = S.EK80_ENV
  f0, f1 = S.EK80_FM
  fc = 0.5 * (f0 + f1)
  cw = env["SoundSpeed"]
  alpha = absorption_fg(fc, env["Temperature"], env["Salinity"], env["Depth"], env["Acidity"], cw)
  # the table gain less the beam pattern term B of the angle offsets and the beam widths scaled to fc
  # (the synthetic broadband calibration has one row, at the nominal frequency, so it is not used)
  bw = 7.0 * c["frequency"] / fc
  fa, fb = (abs(c["angle"][1][0]) / (bw / 2)) ** 2, (abs(c["angle"][1][1]) / (bw / 2)) ** 2
  gain = c["gain"][nearest(S.EK80_PULSE_TABLE, c["pulse"])] - 0.5 * 6.0206 * (fa + fb - 0.18 * fa * fb)
  lam = cw / fc
  k = np.arange(len(pr))
  r = np.maximum(k * c["interval"] * cw / 2 - cw * c["pulse"] / 4, c["interval"] * cw / 4)
  if spreading == 40:
    return pr + 40 * np.log10(r) + 2 * alpha * r - 10 * np.log10(c["power"] * lam * lam / (16 * np.pi ** 2)) - 2 * gain
  tau = tau_effective(c["pulse"], f0, c["slope"], 1500000.0, f1)
  psi = c["eba"] + 20 * np.log10(c["frequency"] / fc)
  return (pr + 20 * np.log10(r) + 2 * alpha * r - 10 * np.log10(lam * lam * c["power"] * cw / (32 * np.pi ** 2))
          - 2 * gain - 10 * np.log10(tau) - psi)


class SimradRawTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.tmp = tempfile.TemporaryDirectory()
    cls.ek60 = S.write_ek60(cls.tmp.name)
    cls.ek80 = S.write_ek80(cls.tmp.name)
    cls.ek60_sv, cls.ek60_pr = read(cls.ek60), read(cls.ek60, VALUE_PR)
    cls.ek80_sv, cls.ek80_pr = read(cls.ek80), read(cls.ek80, VALUE_PR)

  @classmethod
  def tearDownClass(cls):
    cls.tmp.cleanup()

  def test_format_from_file(self):
    """*.raw files are recognised by their first datagram; other *.raw files are not."""
    self.assertEqual(mb.get_format(self.ek60), 177)
    self.assertEqual(mb.get_format(self.ek80), 177)
    other = os.path.join(self.tmp.name, "other.raw")
    with open(other, "wb") as f:
      f.write(b"\x10\x00\x00\x00ABCDEFGHIJKLMNOPQRSTUVWXYZ")
    self.assertEqual(mb.get_format(other), 0)

  def test_pings_and_channels(self):
    """One record per ping time, one beam per channel; a channel missing from a ping has
    no samples; the datagram with a bad trailing length is skipped."""
    for recs, nch in ((self.ek60_sv, len(S.EK60_CHANNELS)), (self.ek80_sv, len(S.EK80_CHANNELS))):
      self.assertEqual(len(recs), S.NPINGS)
      for p, rec in enumerate(recs):
        self.assertAlmostEqual(rec.time_d, S.PING_T0 + S.PING_DT * p, places=5)
        self.assertEqual(rec.water_column.nbeams, nch)
        self.assertEqual(len(rec.bath), nch)
    for p, rec in enumerate(self.ek60_sv):
      wc = rec.water_column
      self.assertEqual(list(wc.nsamples), [S.EK60_CHANNELS[0]["count"],
                                           0 if p == S.EK60_NO_CH2 else S.EK60_CHANNELS[1]["count"]])

  def test_navigation(self):
    """Positions interpolated between the NMEA fixes (GGA in NME0 and NME1; the sentence
    with a wrong checksum is not used), heading from HDT or the motion sensor,
    transducer depth from RAW0 or the configuration and environment, with the heave
    (RAW0 or MRU0, recorded positive down) added."""
    for recs, draft in ((self.ek60_sv, S.EK60_DRAFT + S.EK60_HEAVE), (self.ek80_sv, S.EK80_DRAFT + S.EK80_HEAVE)):
      for rec in recs:
        lon, lat = S.position(rec.time_d)
        self.assertAlmostEqual(rec.navlon, lon, places=7)
        self.assertAlmostEqual(rec.navlat, lat, places=7)
        self.assertAlmostEqual(rec.heading, S.HEADING, places=3)
        self.assertAlmostEqual(rec.sensordepth, draft, places=4)
        self.assertGreater(rec.speed, 0.0)

  def test_bottom(self):
    """EK60: BOT0 depths of the *.bot file (below the surface), per channel; EK80: the
    echosounder's DPT depth with its offset; detect_sample = range in samples."""
    for p, rec in enumerate(self.ek60_sv):
      for ci in range(len(S.EK60_CHANNELS)):
        present = not (ci == 1 and p == S.EK60_NO_CH2)
        self.assertEqual(mb.constants.beam_ok(rec.beamflag[ci]), present)
        if present:
          self.assertAlmostEqual(rec.bath[ci], S.ek60_bottom(p, ci), places=6)
          expected = (S.ek60_bottom(p, ci) - S.EK60_DRAFT - S.EK60_HEAVE) / (0.5 * S.EK60_INTERVAL * S.EK60_SOUNDSPEED)
          self.assertAlmostEqual(rec.water_column.detect_sample[ci], expected, places=2)
    for p, rec in enumerate(self.ek80_sv):
      for ci in range(len(S.EK80_CHANNELS)):
        self.assertAlmostEqual(rec.bath[ci], S.DPT_DEPTH + p + S.DPT_OFFSET, places=4)
    # without its *.bot file the EK60 file has no bottom depths
    alone = os.path.join(self.tmp.name, "alone")
    os.mkdir(alone)
    shutil.copy(self.ek60, alone)
    for rec in read(os.path.join(alone, os.path.basename(self.ek60))):
      self.assertFalse(any(mb.constants.beam_ok(f) for f in rec.beamflag))

  def test_ek60_power_and_sv(self):
    for p, (rs, rp) in enumerate(zip(self.ek60_sv, self.ek60_pr)):
      for ci, c in enumerate(S.EK60_CHANNELS):
        n = rp.water_column.nsamples[ci]
        if n == 0:
          continue
        pr = rp.water_column.amplitude[ci, :n]
        expected = np.array([S.power_index(p, ci, k) for k in range(n)]) * S.POWER_STEP
        np.testing.assert_allclose(pr, expected, atol=1e-4)
        j = nearest(S.EK60_PULSE_TABLE, S.EK60_PULSE)
        exp_sv = sv(expected, 0, S.EK60_INTERVAL, S.EK60_SOUNDSPEED, c["frequency"], S.EK60_POWER, S.EK60_PULSE,
                    S.EK60_GAIN_TABLE[j], S.EK60_SA_TABLE[j], S.EK60_EBA, c["absorption"],
                    S.EK60_INTERVAL * S.EK60_SOUNDSPEED)
        np.testing.assert_allclose(rs.water_column.amplitude[ci, :n], exp_sv, atol=2e-4)

  def test_ek80_power_and_sv(self):
    env = S.EK80_ENV
    c_w = env["SoundSpeed"]
    for p, (rs, rp) in enumerate(zip(self.ek80_sv, self.ek80_pr)):
      for ci, c in enumerate(S.EK80_CHANNELS):
        wc = rp.water_column
        n = wc.nsamples[ci]
        self.assertEqual(n, c["count"])
        self.assertAlmostEqual(wc.sample_interval[ci], c["interval"], places=9)
        self.assertAlmostEqual(wc.soundspeed[ci], c_w, places=6)
        pr = wc.amplitude[ci, :n]
        nsectors = c["data_type"] >> 8 if c["data_type"] & 0x0c else 0
        if nsectors:
          z_er = c["impedance"] if c["impedance"] else 1000.0
          z_et = 75.0
          y = np.zeros(n, complex)
          for k in range(n):
            vals = [S.complex_sample(p, ci, k, j) for j in range(nsectors)]
            if c["data_type"] & 0x04:  # float16 samples
              vals = [(float(np.float16(a)), float(np.float16(b))) for a, b in vals]
            y[k] = np.mean([complex(a, b) for a, b in vals])
          if ci == 0 and p == S.EK80_FM_PING:
            # FM: each sector compressed with the replica of the chirp, then their mean
            r, _ = replica(c["pulse"], *S.EK80_FM, c["slope"], 1500000.0)
            sec = np.array([[complex(*S.complex_sample(p, ci, k, j)) for k in range(n)] for j in range(nsectors)])
            y = np.mean([compress(sec[j], r) for j in range(nsectors)], axis=0)
          prx = nsectors * np.abs(y) ** 2 / 8.0 * ((z_er + z_et) / z_er) ** 2 / z_et
          # the reader's floor of -200 dB for empty samples (the last FM sample meets only the
          # replica's first value, which the taper makes 0)
          expected = 10 * np.log10(np.maximum(prx, 1e-20))
        else:
          expected = np.array([S.power_index(p, ci, k) for k in range(n)]) * S.POWER_STEP
        np.testing.assert_allclose(pr, expected, atol=2e-4, err_msg=c["id"])

        got = rs.water_column.amplitude[ci, :n]
        if ci == 0 and p == S.EK80_FM_PING:
          # FM at the centre frequency: table gain (no broadband calibration there), beam pattern term
          # 0 (no angle offsets), psi scaled, absorption at fc, tau of the autocorrelation, no Sa
          np.testing.assert_allclose(got, fm_level(expected, c, 20), atol=2e-4)
          continue
        gpt = c["type"] == "GPT"
        fs = 187500.0 if c["id"].startswith("WBT HP") else 1500000.0
        tau = c["pulse"] if gpt or not c["filters"] else tau_effective(c["pulse"], c["frequency"], c["slope"], fs)
        j = nearest(S.EK80_PULSE_TABLE, c["pulse"])
        alpha = absorption_fg(c["frequency"], env["Temperature"], env["Salinity"], env["Depth"], env["Acidity"], c_w)
        shift = c["interval"] * c_w if gpt else c_w * c["pulse"] / 4
        exp_sv = sv(expected, 0, c["interval"], c_w, c["frequency"], c["power"], tau, c["gain"][j], c["sa"][j],
                    c["eba"], alpha, shift)
        np.testing.assert_allclose(got, exp_sv, atol=2e-4, err_msg=c["id"])

  def test_ts_and_angles(self):
    """TS (40 log r', no Sa) and the physical split-beam angles: from the angle bytes of power
    data (electrical = byte x 180 / 128) and from the sector phases of 4-sector complex data,
    each / sensitivity - offset; none for channels without them and for FM pings."""
    # EK60: power and angle bytes
    recs = {v: read(self.ek60, v) for v in (VALUE_PR, VALUE_TS, VALUE_ALONG, VALUE_ATHWART)}
    for p in range(S.NPINGS):
      for ci, c in enumerate(S.EK60_CHANNELS):
        n = recs[VALUE_PR][p].water_column.nsamples[ci]
        if n == 0:
          continue
        pr = recs[VALUE_PR][p].water_column.amplitude[ci, :n]
        j = nearest(S.EK60_PULSE_TABLE, S.EK60_PULSE)
        expected = ts(pr, 0, S.EK60_INTERVAL, S.EK60_SOUNDSPEED, c["frequency"], S.EK60_POWER, S.EK60_GAIN_TABLE[j],
                      c["absorption"], S.EK60_INTERVAL * S.EK60_SOUNDSPEED)
        np.testing.assert_allclose(recs[VALUE_TS][p].water_column.amplitude[ci, :n], expected, atol=2e-4)
        for v, along in ((VALUE_ALONG, True), (VALUE_ATHWART, False)):
          sens, off = S.EK60_ANGLE["sensitivity"][0 if along else 1], S.EK60_ANGLE["offset"][0 if along else 1]
          expected = angle_bytes(p, n, along, 7) * 180.0 / 128.0 / sens - off
          np.testing.assert_allclose(recs[v][p].water_column.amplitude[ci, :n], expected, atol=1e-4)
    # EK80: 4-sector complex (channel 0), power and angle bytes (1), GPT power (2), 1 sector (3)
    recs = {v: read(self.ek80, v) for v in (VALUE_PR, VALUE_TS, VALUE_ALONG, VALUE_ATHWART)}
    env = S.EK80_ENV
    for p in range(S.NPINGS):
      for ci, c in enumerate(S.EK80_CHANNELS):
        n = c["count"]
        fm = ci == 0 and p == S.EK80_FM_PING
        pr = recs[VALUE_PR][p].water_column.amplitude[ci, :n]
        got = recs[VALUE_TS][p].water_column.amplitude[ci, :n]
        if fm:
          np.testing.assert_allclose(got, fm_level(pr, c, 40), atol=2e-4)
        else:
          gpt = c["type"] == "GPT"
          shift = c["interval"] * env["SoundSpeed"] if gpt else env["SoundSpeed"] * c["pulse"] / 4
          alpha = absorption_fg(c["frequency"], env["Temperature"], env["Salinity"], env["Depth"], env["Acidity"],
                                env["SoundSpeed"])
          expected = ts(pr, 0, c["interval"], env["SoundSpeed"], c["frequency"], c["power"],
                        c["gain"][nearest(S.EK80_PULSE_TABLE, c["pulse"])], alpha, shift)
          np.testing.assert_allclose(got, expected, atol=2e-4, err_msg=c["id"])
        for v, along in ((VALUE_ALONG, True), (VALUE_ATHWART, False)):
          wc = recs[v][p].water_column
          sens, off = c["angle"][0][0 if along else 1], c["angle"][1][0 if along else 1]
          if ci in (2, 3):
            self.assertEqual(wc.nsamples[ci], 0, (c["id"], p))
            continue
          if fm:
            # the compressed sectors; the sensitivity scaled to the centre frequency
            r, _ = replica(c["pulse"], *S.EK80_FM, c["slope"], 1500000.0)
            sec = [compress(np.array([complex(*S.complex_sample(p, ci, k, j)) for k in range(n)]), r) for j in range(4)]
            sens *= 0.5 * sum(S.EK80_FM) / c["frequency"]
          elif ci == 1:
            e = angle_bytes(p, n, along, 5) * 180.0 / 128.0
          if ci != 1:
            if not fm:
              sec = [np.array([complex(*S.complex_sample(p, ci, k, j)) for k in range(n)], complex) for j in range(4)]
            if along:
              e = np.angle((sec[2] + sec[3]) * np.conj(sec[0] + sec[1]), deg=True)
            else:
              e = np.angle((sec[0] + sec[3]) * np.conj(sec[1] + sec[2]), deg=True)
          np.testing.assert_allclose(wc.amplitude[ci, :n], e / sens - off, atol=1e-3, err_msg=c["id"])

  def test_mbinfo_and_read_only(self):
    """mbinfo reads the files; the format is read only: mbcopy writes no data."""
    binary = os.environ.get("MB_BINARY_DIR", "")
    mbinfo = os.path.join(binary, "src", "utilities", "mbinfo")
    mbcopy = os.path.join(binary, "src", "utilities", "mbcopy")
    if not os.path.exists(mbinfo) and not os.path.exists(mbinfo + ".exe"):
      self.skipTest("mbinfo not built")
    out = subprocess.run([mbinfo, "-I", self.ek60], capture_output=True, text=True, timeout=60).stdout
    self.assertIn("MBIO Data Format ID:  177", out)
    self.assertIn("Number of Records:                           %d" % S.NPINGS, out)
    if os.path.exists(mbcopy) or os.path.exists(mbcopy + ".exe"):
      target = os.path.join(self.tmp.name, "copy.raw")
      subprocess.run([mbcopy, "-F177/177", "-I", self.ek60, "-O", target], capture_output=True, text=True, timeout=60)
      self.assertEqual(os.path.getsize(target) if os.path.exists(target) else 0, 0)


if __name__ == "__main__":
  unittest.main()
