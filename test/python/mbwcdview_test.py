#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  mbwcdview_test.py  1/11/2026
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
"""mbwcdview (C++/Qt6) without a window: usage, --dump and --export on a synthetic
*.kmall/*.kmwcd pair, *.wcd file, Reson 7k *.s7k file and R2Sonic *.wc file. Run only when built with
-DbuildQt6Tools=ON. On Linux an image needs a display too: where there is none, the test starts an X server of its own
(Xvfb, see ../xvfb_helper.py), and skips what writes an image where Xvfb is not installed."""

import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(1, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import synth_all as A  # noqa: E402
import synth_kmall as S  # noqa: E402
import synth_simrad_raw as SB  # noqa: E402
import synth_s7k as R  # noqa: E402
import synth_segy as G  # noqa: E402
import synth_jsf as J  # noqa: E402
import synth_r2sonic as R2  # noqa: E402
from xvfb_helper import XvfbTestCase  # noqa: E402


def read_png(path):
  """Width, height, bytes per pixel and rows of an 8 bit RGB or RGBA PNG without interlace, as Qt writes them."""
  with open(path, "rb") as f:
    data = f.read()
  pos, header, idat = 8, None, b""
  while pos < len(data):
    length, kind = struct.unpack(">I4s", data[pos:pos + 8])
    if kind == b"IHDR":
      header = struct.unpack(">IIBBBBB", data[pos + 8:pos + 8 + length])
    elif kind == b"IDAT":
      idat += data[pos + 8:pos + 8 + length]
    pos += 12 + length
  width, height, depth, color, _, _, interlace = header
  if depth != 8 or color not in (2, 6) or interlace != 0:
    raise ValueError("unsupported PNG %s" % (header,))
  bpp = 3 if color == 2 else 4
  stride = width * bpp
  raw = zlib.decompress(idat)
  rows, prev = [], bytearray(stride)
  for y in range(height):
    start = y * (stride + 1)
    kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
    for i in range(stride):
      a = line[i - bpp] if i >= bpp else 0
      b = prev[i]
      c = prev[i - bpp] if i >= bpp else 0
      if kind == 1:
        line[i] = (line[i] + a) & 0xff
      elif kind == 2:
        line[i] = (line[i] + b) & 0xff
      elif kind == 3:
        line[i] = (line[i] + ((a + b) >> 1)) & 0xff
      elif kind == 4:
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        line[i] = (line[i] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 0xff
    rows.append(line)
    prev = line
  return width, height, bpp, rows


def read_vec(path):
  """Header lines and segments (lists of lon, lat, z, value) of an mbgrdviz vector file."""
  header, segments = [], [[]]
  with open(path) as f:
    for line in f:
      if line.startswith("##"):
        header.append(line.strip())
      elif line.startswith(">"):
        segments.append([])
      else:
        segments[-1].append(tuple(float(v) for v in line.split()))
  return header, [seg for seg in segments if seg]


def read_ply(path):
  """Header lines and records (x, y, z, r, g, b, amplitude, ping) of a PLY file written by mbwcdview."""
  with open(path, "rb") as f:
    data = f.read()
  end = data.index(b"end_header\n") + len(b"end_header\n")
  header = data[:end].decode().splitlines()
  size = struct.calcsize("<fffBBBfI")
  records = [struct.unpack_from("<fffBBBfI", data, end + i * size) for i in range((len(data) - end) // size)]
  return header, records, (len(data) - end) % size


def read_las(path):
  """Header fields, variable length records and points (x, y, z, intensity, gps time, r, g, b, amplitude, ping)
  of a LAS 1.4 point format 7 file with two extra attributes."""
  with open(path, "rb") as f:
    data = f.read()
  h = {"signature": data[0:4], "encoding": struct.unpack_from("<H", data, 6)[0],
       "version": struct.unpack_from("<BB", data, 24), "header_size": struct.unpack_from("<H", data, 94)[0]}
  h["offset"], h["nvlr"], h["format"], h["length"] = struct.unpack_from("<IIBH", data, 96)
  h["scale"] = struct.unpack_from("<3d", data, 131)
  h["origin"] = struct.unpack_from("<3d", data, 155)
  h["bounds"] = struct.unpack_from("<6d", data, 179)  # max x, min x, max y, min y, max z, min z
  h["count"] = struct.unpack_from("<Q", data, 247)[0]
  vlrs, pos = [], h["header_size"]
  for _ in range(h["nvlr"]):
    user, record, length = struct.unpack_from("<16sHH", data, pos + 2)
    vlrs.append((user.rstrip(b"\0").decode(), record, data[pos + 54:pos + 54 + length]))
    pos += 54 + length
  points = []
  for i in range(h["count"]):
    o = h["offset"] + i * h["length"]
    x, y, z, intensity = struct.unpack_from("<iiiH", data, o)
    gps, r, g, b, amplitude, ping = struct.unpack_from("<dHHHfI", data, o + 22)
    points.append((h["origin"][0] + x * h["scale"][0], h["origin"][1] + y * h["scale"][1],
                   h["origin"][2] + z * h["scale"][2], intensity, gps, r, g, b, amplitude, ping))
  return h, vlrs, points, len(data) - h["offset"] - h["count"] * h["length"]


def local_metres(lon, lat, lon0, lat0):
  """East and north (m) of lon, lat from lon0, lat0 on a sphere, good over a few hundred metres."""
  return (lon - lon0) * 111194.9 * math.cos(math.radians(lat0)), (lat - lat0) * 111194.9


class OwnDisplay(XvfbTestCase):
  """The X server that MbwcdviewTest starts on Linux without a display (no cases of its own)."""


class MbwcdviewTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.program = os.environ["MBWCDVIEW"]
    cls.tmp = tempfile.TemporaryDirectory()
    cls.kmall, cls.kmwcd = S.write_line(cls.tmp.name)
    cls.display = True
    if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
      try:
        OwnDisplay.setUpClass()
        os.environ["DISPLAY"] = OwnDisplay.display
      except unittest.SkipTest:
        cls.display = False

  @classmethod
  def tearDownClass(cls):
    OwnDisplay.tearDownClass()
    cls.tmp.cleanup()

  def needs_display(self):
    """Called before what writes an image: the rest of the case is skipped without a display."""
    if not self.display:
      self.skipTest("an image needs a display, and Xvfb is not installed")

  def test_usage(self):
    result = subprocess.run([self.program, "-H"], capture_output=True, text=True, timeout=60)
    self.assertEqual(result.returncode, 0)
    self.assertIn("usage: mbwcdview", result.stderr)
    self.assertIn("--slant-range=min/max", result.stderr)
    self.assertIn("--renderer=auto|metal|d3d11|d3d12|vulkan|opengl|legacy-gl|null", result.stderr)
    # a missing or unknown --renderer value gives one line and stays for getopt_long, which rejects it
    values = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null"
    for arguments, line in ((["--renderer=bogus"], "mbwcdview: --renderer=bogus is not one of " + values),
                            (["--renderer"], "mbwcdview: --renderer needs one of " + values),
                            (["--renderer=Metal"], "mbwcdview: --renderer=Metal is not one of " + values)):
      result = subprocess.run([self.program] + arguments, capture_output=True, text=True, timeout=60)
      self.assertEqual(result.returncode, 9, arguments)
      self.assertIn("usage: mbwcdview", result.stderr, arguments)
      self.assertEqual(result.stderr.splitlines().count(line), 1, result.stderr)
    # null is a valid value, though mbwcdview has no null drawing: -H returns before the choice, without a line
    result = subprocess.run([self.program, "--renderer=null", "-H"], capture_output=True, text=True, timeout=60)
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn("usage: mbwcdview", result.stderr)
    self.assertNotIn("mbwcdview: --renderer", result.stderr)

  def test_dump(self):
    out = subprocess.run([self.program, "--dump", "-I", self.kmwcd, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn(S.KMALL_NAME, out)
    self.assertIn("water column pings %d, matched %d" % (S.NPINGS - 1, S.NPINGS - 1), out)
    self.assertIn("fill value -94.0 dB, amplitude -55.0 .. -10.0 dB", out)
    self.assertIn("ping number %d" % (S.PING0 + 2), out)
    ratio = re.search(r"straight ([0-9.]+), ray traced ([0-9.]+)", out)
    self.assertIsNotNone(ratio, out)
    # flat seafloor, constant sound speed: both geometries agree and put the detections on the
    # soundings, apart from the 1-2 deg along track tilt of the sectors (cos 2 deg = 0.9994)
    self.assertAlmostEqual(float(ratio.group(1)), float(ratio.group(2)), places=4)
    self.assertAlmostEqual(float(ratio.group(1)), 1.0, delta=0.001)

  def test_export(self):
    self.needs_display()
    image = os.path.join(self.tmp.name, "ping.png")
    subprocess.run([self.program, "-I", self.kmall, "--ping=1", "--bottom", "--wc-bottom", "--export=" + image,
                    "--size=800x600"], check=True)
    with open(image, "rb") as f:
      self.assertEqual(f.read(8), b"\x89PNG\r\n\x1a\n")
    # --renderer=null: mbwcdview has no null drawing, so the image is drawn as by default, after one line
    image = os.path.join(self.tmp.name, "ping_null.png")
    result = subprocess.run([self.program, "-I", self.kmall, "--ping=1", "--renderer=null", "--export=" + image,
                             "--size=400x300"], capture_output=True, text=True, timeout=120)
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(image, "rb") as f:
      self.assertEqual(f.read(8), b"\x89PNG\r\n\x1a\n")
    head = "mbwcdview: --renderer=null is not possible here: mbwcdview has no null drawing; the swath is drawn with "
    lines = [line for line in result.stderr.splitlines() if line.startswith(head)]
    self.assertEqual(len(lines), 1, result.stderr)
    api = {"darwin": "Metal", "win32": "Direct3D 11"}.get(sys.platform, "OpenGL")
    self.assertIn(lines[0][len(head):], ("QRhi and " + api, "OpenGL"))

  def test_export_draws_swath(self):
    # the swath is drawn on the graphics card (QRhi or OpenGL): the image area of the
    # plot holds many colours of the colour map, where axes and labels have none
    self.needs_display()
    image = os.path.join(self.tmp.name, "swath.png")
    subprocess.run([self.program, "-I", self.kmall, "--ping=1", "--export=" + image, "--size=400x300"], check=True)
    width, height, bpp, rows = read_png(image)
    # image area of WcdPlot::plotRect(): margins 72 left, 104 right, 16 top, 46 + 20 bottom
    colours = set()
    for y in range(16 + 4, height - 66 - 4):
      row = rows[y]
      for x in range(72 + 4, width - 104 - 4):
        r, g, b = row[x * bpp], row[x * bpp + 1], row[x * bpp + 2]
        if max(r, g, b) - min(r, g, b) > 16:
          colours.add((r, g, b))
    self.assertGreater(len(colours), 20)

  def export_3d(self, name, *options):
    """Run a 3D export of the synthetic line into the temporary directory; the prefix of its files."""
    prefix = os.path.join(self.tmp.name, name)
    result = subprocess.run([self.program, "-I", self.kmall, "--export-3d-name=" + prefix] + list(options),
                            capture_output=True, text=True, timeout=120)
    self.assertEqual(result.returncode, 0, result.stderr)
    return prefix, result.stderr

  def test_export_3d_formats(self):
    """The fans of all water column pings and the curtain in the three formats agree point for point."""
    prefix, _ = self.export_3d("all3d", "--export-3d=both", "--pings=0/%d" % (S.NPINGS - 2),
                               "--format-3d=vec,ply,las")
    for kind in ("fan", "curtain"):
      header, segments = read_vec(prefix + "_%s.vec" % kind)
      self.assertIn("## Vector File Version 1.0", header)
      self.assertIn("## MIN -55.0", header)
      self.assertIn("## MAX -10.0", header)
      points = [p for seg in segments for p in seg]
      self.assertGreater(len(points), 100)
      # one segment per ping for the fans; the fill value (-94 dB) is no data before the first echo of a beam, and
      # data within it, as in the swath view: sample INNER_FILL of beam 1 of the first ping, in both swaths
      self.assertEqual(len(segments), S.NPINGS - 1 if kind == "fan" else 1)
      inner_fill = [p for p in points if p[3] == -94.0]
      self.assertEqual(len(inner_fill), 2 if kind == "fan" else 0)
      self.assertTrue(all(-55.0 <= p[3] <= -10.0 for p in points if p[3] != -94.0))
      self.assertTrue(all(p[2] < 0.0 for p in points))
      ply_header, records, rest = read_ply(prefix + "_%s.ply" % kind)
      self.assertEqual(rest, 0)
      self.assertIn("element vertex %d" % len(points), ply_header)
      self.assertEqual(len(records), len(points))
      h, vlrs, las, rest = read_las(prefix + "_%s.las" % kind)
      self.assertEqual((h["signature"], h["version"], h["format"], h["length"], h["header_size"]),
                       (b"LASF", (1, 4), 7, 44, 375))
      self.assertEqual(h["encoding"], 0x11)
      self.assertEqual(rest, 0)
      self.assertEqual(h["count"], len(points))
      self.assertEqual([(u, r) for u, r, _ in vlrs], [("LASF_Projection", 2112), ("LASF_Spec", 4)])
      wkt = vlrs[0][2].decode()
      self.assertIn("UTM zone", wkt)
      ply_offset = [line for line in ply_header if line.startswith("comment offset")][0].split()
      self.assertEqual((float(ply_offset[2]), float(ply_offset[3])), h["origin"][:2])
      for c, (hi, lo) in enumerate(((0, 1), (2, 3), (4, 5))):
        values = [p[c] for p in las]
        self.assertAlmostEqual(max(values), h["bounds"][hi], delta=0.001)
        self.assertAlmostEqual(min(values), h["bounds"][lo], delta=0.001)
      lon0, lat0 = points[0][0], points[0][1]
      for v, r, l in zip(points, records, las):
        self.assertAlmostEqual(v[2], r[2], delta=0.006)
        self.assertAlmostEqual(v[2], l[2], delta=0.006)
        self.assertAlmostEqual(v[3], l[8], delta=0.051)
        self.assertEqual(r[7], l[9])
        self.assertEqual((r[3] * 257, r[4] * 257, r[5] * 257), l[5:8])
        self.assertAlmostEqual(r[0] + h["origin"][0], l[0], delta=0.002)
        self.assertAlmostEqual(r[1] + h["origin"][1], l[1], delta=0.002)
      # the projected distances are those of the longitudes and latitudes (UTM scale within 0.1 %)
      far = max(range(len(points)), key=lambda i: math.hypot(*local_metres(points[i][0], points[i][1], lon0, lat0)))
      d_geo = math.hypot(*local_metres(points[far][0], points[far][1], lon0, lat0))
      d_utm = math.hypot(las[far][0] - las[0][0], las[far][1] - las[0][1])
      self.assertGreater(d_geo, 5.0)
      self.assertAlmostEqual(d_utm / d_geo, 1.0, delta=0.002)
      # the ping numbers and the times of the pings
      pings = sorted(set(l[9] for l in las))
      self.assertEqual(pings, list(range(S.PING0 + 1, S.PING0 + S.NPINGS)))
      for l in las[:20]:
        # adjusted standard GPS time: 18 leap seconds in 2025
        self.assertAlmostEqual(l[4] + 1.0e9 + 315964800.0 - 18.0, S.ping_time(l[9]), delta=0.05)

  def test_export_3d_fan_geometry(self):
    """A fan stands across the track at its ping's position, starboard to the right of the heading."""
    lasso = os.path.join(self.tmp.name, "sides.lasso")
    sides = {}
    for side, x0, x1 in (("starboard", 0.5, 1.0e5), ("port", -1.0e5, -0.5)):
      with open(lasso, "w") as f:
        f.write("# one side of the fans\nfan\n%g 0\n%g 0\n%g 1e5\n%g 1e5\n" % (x0, x1, x1, x0))
      prefix, _ = self.export_3d("side_" + side, "--export-3d=fan", "--ping=0", "--lasso=" + lasso)
      _, segments = read_vec(prefix + "_fan.vec")
      sides[side] = segments[0]
    lat0, lon0 = S.position(S.ping_time(S.PING0 + 1))
    h = math.radians(S.HEADING)
    for side, sign in (("starboard", 1.0), ("port", -1.0)):
      self.assertGreater(len(sides[side]), 20)
      for p in sides[side]:
        e, n = local_metres(p[0], p[1], lon0, lat0)
        across, along = e * math.cos(h) - n * math.sin(h), e * math.sin(h) + n * math.cos(h)
        self.assertGreater(sign * across, 0.4, (side, p))
        self.assertLess(abs(along), 0.05 * abs(across) + 0.5, (side, p))

  def test_slant_range(self):
    """--slant-range cuts every beam at the same distance from the transducer, in the fans and the curtain."""
    step = 0.5 * S.SOUNDSPEED / S.FS  # 37.5 m per sample, the first at START_SAMPLE
    lat0, lon0 = S.position(S.ping_time(S.PING0 + 1))
    h = math.radians(S.HEADING)
    prefix, _ = self.export_3d("slant", "--export-3d=fan", "--ping=0", "--straight", "--slant-range=400/900")
    _, segments = read_vec(prefix + "_fan.vec")
    ranges, outer = [], []
    for p in segments[0]:
      e, n = local_metres(p[0], p[1], lon0, lat0)
      across = e * math.cos(h) - n * math.sin(h)
      r = math.sqrt(e * e + n * n + (-p[2] - S.DRAFT) ** 2)  # beams lean a little along track too
      ranges.append(r)
      if abs(math.degrees(math.atan2(abs(across), -p[2] - S.DRAFT))) > 0.75 * S.ANGLE_MAX:
        outer.append(r)
    self.assertGreater(len(ranges), 50)
    # the samples from 412.5 m to 900 m: on nadir and on the outer beams alike
    self.assertAlmostEqual(min(ranges), 412.5, delta=1.5)  # positions of the vec files and the moving ship: about 1 m; the samples next to the window are 37.5 m away
    self.assertAlmostEqual(max(ranges), 900.0, delta=1.5)
    self.assertGreater(len(outer), 5)
    self.assertAlmostEqual(min(outer), 412.5, delta=1.5)
    self.assertAlmostEqual(max(outer), 900.0, delta=1.5)
    prefix_all, _ = self.export_3d("slant_all", "--export-3d=fan", "--ping=0", "--straight")
    self.assertGreater(len(read_vec(prefix_all + "_fan.vec")[1][0]), len(ranges))
    # the curtain: no cell from samples beyond 900 m (straight down at most 900 m below the transducer)
    prefix, _ = self.export_3d("slant_curtain", "--export-3d=curtain", "--straight", "--slant-range=400/900")
    _, segments = read_vec(prefix + "_curtain.vec")
    depths = [-p[2] for seg in segments for p in seg]
    out = subprocess.run([self.program, "--dump", "-I", self.kmall, "--straight", "--slant-range=400/900"],
                         capture_output=True, text=True, check=True).stdout
    cell = float(re.search(r"cells of ([0-9.]+) m", out).group(1))
    self.assertLessEqual(max(depths), S.DRAFT + 900.0 + 0.5 * step + cell)
    self.assertGreaterEqual(min(depths), S.DRAFT + 400.0 * math.cos(math.radians(S.ANGLE_MAX)) - 0.5 * step - cell)
    filled = int(re.search(r"filled (\d+)", out).group(1))
    out_all = subprocess.run([self.program, "--dump", "-I", self.kmall, "--straight"], capture_output=True,
                             text=True, check=True).stdout
    self.assertLess(filled, int(re.search(r"filled (\d+)", out_all).group(1)))
    # refused values
    for value in ("900/400", "-1/10", "abc"):
      result = subprocess.run([self.program, "-I", self.kmall, "--dump", "--slant-range=" + value],
                              capture_output=True, text=True, timeout=60)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn("usage: mbwcdview", result.stderr, value)

  def test_export_3d_range_budget(self):
    prefix, _ = self.export_3d("range3d", "--export-3d=fan", "--pings=0/3", "--range=-30/-20")
    header, segments = read_vec(prefix + "_fan.vec")
    points = [p for seg in segments for p in seg]
    self.assertIn("## MIN -30.0", header)
    self.assertGreater(len(points), 20)
    self.assertTrue(all(-30.0 <= p[3] <= -20.0 for p in points))
    _, all_segments = read_vec(self.export_3d("range3d_all", "--export-3d=fan", "--pings=0/3")[0] + "_fan.vec")
    n = sum(len(seg) for seg in all_segments)
    self.assertLess(len(points), n)
    budget = n // 7
    prefix, err = self.export_3d("budget3d", "--export-3d=fan", "--pings=0/3", "--budget=%d" % budget, "-V")
    _, segments = read_vec(prefix + "_fan.vec")
    stride = -(-n // budget)
    self.assertEqual(sum(len(seg) for seg in segments), -(-n // stride))
    self.assertIn("fan: %d points of 4 pings" % n, err)
    self.assertIn("(stride %d)" % stride, err)
    # every second ping: two segments
    _, segments = read_vec(self.export_3d("step3d", "--export-3d=fan", "--pings=0/3/2")[0] + "_fan.vec")
    self.assertEqual(len(segments), 2)

  def test_export_3d_lasso(self):
    """Fan polygons select by across track distance and depth, curtain polygons by along track distance and depth."""
    lasso = os.path.join(self.tmp.name, "depth.lasso")
    depth = S.DRAFT + 0.5 * S.BOTTOM_BELOW_TX
    with open(lasso, "w") as f:
      f.write("fan\n-1e5 0\n1e5 0\n1e5 %g\n-1e5 %g\n" % (depth, depth))
    prefix, _ = self.export_3d("lasso3d", "--export-3d=both", "--pings=0/3", "--lasso=" + lasso)
    _, segments = read_vec(prefix + "_fan.vec")
    points = [p for seg in segments for p in seg]
    self.assertGreater(len(points), 20)
    self.assertTrue(all(p[2] >= -depth for p in points))
    # no curtain polygon: no curtain cells
    self.assertFalse(os.path.exists(prefix + "_curtain.vec"))
    # a curtain polygon over the first metres of the track and the upper water: fans of the first ping only
    with open(lasso, "w") as f:
      f.write("curtain\n-1 0\n1 0\n1 %g\n-1 %g\n" % (depth, depth))
    prefix, err = self.export_3d("lasso3d_curtain", "--export-3d=both", "--pings=0/3", "--lasso=" + lasso, "-V")
    _, fan = read_vec(prefix + "_fan.vec")
    _, curtain = read_vec(prefix + "_curtain.vec")
    self.assertEqual(len(fan), 1)
    self.assertIn("fan: %d points of 4 pings" % len(fan[0]), err)
    self.assertTrue(all(p[2] >= -depth for p in fan[0] + curtain[0]))
    self.assertEqual(len(set((p[0], p[1]) for p in curtain[0])), 1)
    for bad in ("fan\n0 0\n1 1\n", "0 0\n", "fan\n0 zero\n"):
      with open(lasso, "w") as f:
        f.write(bad)
      result = subprocess.run([self.program, "-I", self.kmall, "--export-3d=fan", "--lasso=" + lasso,
                               "--export-3d-name=" + os.path.join(self.tmp.name, "bad3d")], capture_output=True,
                              text=True, timeout=60)
      self.assertNotEqual(result.returncode, 0, bad)

  def test_export_3d_options(self):
    for bad in ("--export-3d=side", "--format-3d=vec,xyz", "--pings=3/1", "--pings=0/2/0", "--range=-10/-30",
                "--budget=-5", "--range=low"):
      result = subprocess.run([self.program, "-I", self.kmall, bad], capture_output=True, text=True, timeout=60)
      self.assertNotEqual(result.returncode, 0, bad)
      self.assertIn("usage: mbwcdview", result.stderr, bad)

  def test_dump_curtain(self):
    """The curtain of the line: one column per water column ping at its along-track distance
    (the synthetic line moves 1e-5 deg in latitude and longitude per second)."""
    out = subprocess.run([self.program, "--dump", "-I", self.kmwcd, "--beams=4/11"], capture_output=True, text=True,
                         check=True).stdout
    found = re.search(r"curtain: beams (\d+) \.\. (\d+) of (\d+) per swath, (ray traced|straight rays), (\d+) columns x "
                      r"(\d+) cells of ([0-9.e-]+) m, filled (\d+), along track ([0-9.]+) m", out)
    self.assertIsNotNone(found, out)
    self.assertEqual(found.group(1, 2, 3), ("4", "11", str(S.NBEAMS)))
    self.assertEqual(int(found.group(5)), S.NPINGS - 1)
    self.assertGreater(int(found.group(8)), 0)
    # first to last water column ping (fan 0 times), flat earth as the curtain computes it
    t0, t1 = S.ping_time(S.PING0 + 1), S.ping_time(S.PING0 + S.NPINGS - 1)
    (lat0, lon0), (lat1, lon1) = S.position(t0), S.position(t1)
    dn = (lat1 - lat0) * 111320.0
    de = (lon1 - lon0) * 111320.0 * math.cos(math.radians(0.5 * (lat0 + lat1)))
    self.assertAlmostEqual(float(found.group(9)), math.hypot(dn, de), delta=0.05)
    # the deepest sample is within the cells
    self.assertGreater(int(found.group(6)) * float(found.group(7)), S.DRAFT + S.BOTTOM_BELOW_TX)
    all_beams = subprocess.run([self.program, "--dump", "-I", self.kmwcd], capture_output=True, text=True,
                               check=True).stdout
    self.assertIn("curtain: beams 0 .. %d of %d per swath" % (S.NBEAMS - 1, S.NBEAMS), all_beams)

  def test_single_beam(self):
    """Single beam echosounder files (format 177): the channels in --dump, the curtain of one
    channel (--channel) at the sample resolution, Sv or received power (--value), the curtain
    image and its 3D export, and the swath outputs refused."""
    directory = os.path.join(self.tmp.name, "single_beam")
    os.makedirs(directory, exist_ok=True)
    ek60, ek80 = SB.write_ek60(directory), SB.write_ek80(directory)
    usage = subprocess.run([self.program, "-H"], capture_output=True, text=True)
    self.assertIn("--channel=index --value=sv|pr|ts|along|athwart|envelope|amplitude", usage.stderr)
    self.assertIn("--heave --no-heave --sound-speed=m/s", usage.stderr)
    self.assertIn("--export-3d=fan|curtain|both|bottom[,...]", usage.stderr)

    out = subprocess.run([self.program, "--dump", "-I", ek80], capture_output=True, text=True, check=True).stdout
    self.assertIn("single beam echosounder, 4 channels, values Sv (dB re 1 m^-1), colour range -80.0 .. -30.0 dB", out)
    self.assertIn("channel 0: 38 kHz WBT 999001-15 ES38-7 (FM), %d pings, %d bottom depths" % (SB.NPINGS, SB.NPINGS),
                  out)
    self.assertIn("channel 2: 200 kHz GPT 0090720b1234-1 ES200-7C, %d pings" % SB.NPINGS, out)
    self.assertIn("curtain: beams 0 .. 0 of 4 per swath", out)
    # one channel, in cells of about its sample spacing (16 us at 1495.5 m/s: 0.012 m)
    out = subprocess.run([self.program, "--dump", "-I", ek80, "--channel=1"], capture_output=True, text=True,
                         check=True).stdout
    found = re.search(r"curtain: beams 1 \.\. 1 of 4 per swath, straight rays, (\d+) columns x (\d+) cells of "
                      r"([0-9.e-]+) m", out)
    self.assertIsNotNone(found, out)
    self.assertEqual((int(found.group(1)), float(found.group(3))), (SB.NPINGS, 0.02))
    out = subprocess.run([self.program, "--dump", "-I", ek60, "--value=pr"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("values received power Pr (dB re 1 W)", out)
    # TS and the split-beam angles (the EK60 file has angle bytes)
    out = subprocess.run([self.program, "--dump", "-I", ek60, "--value=ts"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("values TS (dB re 1 m^2), colour range", out)
    for name, label in (("along", "alongship"), ("athwart", "athwartship")):
      out = subprocess.run([self.program, "--dump", "-I", ek60, "--value=" + name], capture_output=True, text=True,
                           check=True).stdout
      found = re.search(r"values %s angle \(deg\), colour range (-?[0-9.]+) \.\. ([0-9.]+) deg" % label, out)
      self.assertIsNotNone(found, out)
      self.assertEqual(float(found.group(1)), -float(found.group(2)))
    out = subprocess.run([self.program, "--dump", "-I", ek60, "--value=pr"], capture_output=True, text=True,
                         check=True).stdout
    # the heave (recorded positive down) in the transducer depth, unless --no-heave
    self.assertIn("heave -%.2f .. -%.2f m (positive up), applied" % (SB.EK60_HEAVE, SB.EK60_HEAVE), out)
    self.assertIn("transducer depth %.3f m" % (SB.EK60_DRAFT + SB.EK60_HEAVE), out)
    out = subprocess.run([self.program, "--dump", "-I", ek60, "--no-heave"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("not applied", out)
    self.assertIn("transducer depth %.3f m" % SB.EK60_DRAFT, out)
    self.assertIn("channel 1: 120 kHz GPT 120 kHz 00907205a6d0 4-1 ES120-7C, %d pings, %d bottom depths"
                  % (SB.NPINGS - 1, SB.NPINGS - 1), out)

    # the curtain's axis: distance for the moving line, the ping index for a ship that stays put
    # (Auto), and as chosen
    still = SB.write_ek60(directory, name="synth_ek60_still-D20231114-T221320", moving=False)
    for path, axis, unit in ((ek60, "auto", "m"), (still, "auto", "pings"), (ek60, "ping", "pings"),
                             (still, "distance", "pings")):
      out = subprocess.run([self.program, "--dump", "-I", path, "--curtain-axis=" + axis], capture_output=True,
                           text=True, check=True).stdout
      self.assertRegex(out, r"along track [0-9.]+ %s\n" % unit, (path, axis))
    result = subprocess.run([self.program, "--dump", "-I", ek60, "--curtain-axis=time"], capture_output=True,
                            text=True)
    self.assertNotEqual(result.returncode, 0)

    # the curtain as 3D points (all pings by default): cells at the ping positions, depths below
    # the surface; the bottom: one point per ping at the depth of the *.bot file
    prefix = os.path.join(directory, "ek60")
    subprocess.run([self.program, "-I", ek60, "--export-3d=curtain,bottom", "--format-3d=vec,las", "--range=-200/200",
                    "--export-3d-name=" + prefix], check=True)
    header, bottom = read_vec(prefix + "_bottom.vec")
    self.assertEqual(len(bottom), 1)  # one vector
    self.assertEqual([round(-p[2], 3) for p in bottom[0]], [SB.ek60_bottom(p, 0) for p in range(SB.NPINGS)])
    self.assertEqual([round(p[1], 7) for p in bottom[0]],
                     [round(SB.position(SB.PING_T0 + SB.PING_DT * p)[1], 7) for p in range(SB.NPINGS)])
    h, vlrs, las_points, rest = read_las(prefix + "_bottom.las")
    self.assertEqual((h["count"], rest), (SB.NPINGS, 0))
    self.assertEqual([p[9] for p in las_points], list(range(1, SB.NPINGS + 1)))  # ping numbers
    # the second channel has no samples in one ping, so no bottom point there
    subprocess.run([self.program, "-I", ek60, "--channel=1", "--export-3d=bottom", "--export-3d-name=" + prefix + "1"],
                   check=True)
    self.assertEqual(len(read_vec(prefix + "1_bottom.vec")[1][0]), SB.NPINGS - 1)
    self.assertFalse(os.path.exists(prefix + "1_curtain.vec"))
    header, segments = read_vec(prefix + "_curtain.vec")
    points = [p for seg in segments for p in seg]
    self.assertGreater(len(points), 0)
    for lon, lat, z, value in points[::97]:
      self.assertLess(z, -SB.EK60_DRAFT + 0.2)
      self.assertTrue(-200.0 <= value <= 200.0)
    lons = sorted(set(round(p[0], 7) for p in points))
    self.assertEqual(len(lons), SB.NPINGS)
    h, vlrs, las_points, rest = read_las(prefix + "_curtain.las")
    self.assertEqual((h["count"], rest), (len(points), 0))

    # the curtain image with the bottom
    self.needs_display()
    image = os.path.join(directory, "curtain.png")
    subprocess.run([self.program, "-I", ek60, "--channel=1", "--bottom", "--export-curtain=" + image,
                    "--size=500x300"], check=True)
    self.assertTrue(os.path.getsize(image) > 0)

    # what single beam data cannot do, and --channel elsewhere
    for args, text in (([ek60, "--export=" + image], "no swath view"),
                       ([ek60, "--export-3d=fan"], "no fans"),
                       ([ek60, "--export-3d=both"], "no fans"),
                       ([self.kmall, "--export-3d=bottom"], "single beam echosounder and sub-bottom data only"),
                       ([ek60, "--export-3d=curtain,bottoms"], "usage: mbwcdview"),
                       ([ek60, "--channel=2", "--export-curtain=" + image], "no channel 2: the file has 2 channels"),
                       ([self.kmall, "--channel=1", "--export-curtain=" + image], "--channel is for single beam"),
                       ([ek60, "--channel=1", "--beams=0/1", "--dump"], "exclude each other"),
                       ([ek60, "--value=db", "--dump"], "usage: mbwcdview"),
                       ([ek60, "--channel=x", "--dump"], "usage: mbwcdview")):
      result = subprocess.run([self.program, "-I"] + args, capture_output=True, text=True, timeout=60)
      self.assertNotEqual(result.returncode, 0, args)
      self.assertIn(text, result.stderr, args)

  def test_sub_bottom(self):
    """Sub-bottom profiler SEG-Y files (format 160): IBM and IEEE samples, both byte orders, the positions in
    each coordinate unit and through a projection, the envelope and amplitude in the curtain's 3D export
    against numpy, the depths with the sound speed, the bottom of the trace headers, and the refusals."""
    import numpy as np  # the python tests run only where numpy is installed
    directory = os.path.join(self.tmp.name, "sub_bottom")
    os.makedirs(directory, exist_ok=True)
    ibm = G.write(os.path.join(directory, "line_ibm.sgy"))
    ieee = G.write(os.path.join(directory, "line_ieee_le.segy"), little=True, sample_format=5, coordinates="degrees")
    projected = G.write(os.path.join(directory, "line_utm.seg"), coordinates="utm")
    usage = subprocess.run([self.program, "-H"], capture_output=True, text=True).stderr
    self.assertIn("--segy-coordinates=auto|arcsec|degrees|dms|projection --segy-scalar=scalar", usage)

    lat1 = G.position(1)[1]
    for path, args in ((ibm, []), (ieee, []), (projected, ["--segy-coordinates=EPSG:32632"]),
                       (projected, ["--segy-coordinates=UTM32N"])):
      out = subprocess.run([self.program, "--dump", "-I", path, "--ping=1"] + args, capture_output=True, text=True,
                           check=True).stdout
      self.assertIn("water column pings %d, matched %d, samples %d" % (G.NTRACES, G.NTRACES, G.NTRACES * G.NSAMPS),
                    out)
      self.assertIn("sub-bottom profiler (SEG-Y), 1 channels, values envelope (dB re 1 sample unit)", out)
      self.assertIn("sound speed 1500.0 m/s", out)
      self.assertIn("channel 0: SEG-Y traces, %d pings, %d bottom depths" % (G.NTRACES, G.NTRACES), out)
      self.assertIn("lat %.6f lon %.6f" % (lat1, G.LON0), out, path)
      self.assertIn("transducer depth %.3f m" % G.SOURCE_DEPTH, out)
    # UTM coordinates in headers that claim seconds of arc (as the TOPAS file of PANGAEA 973669): wrong positions
    # as read, right ones with the projection, which replaces the units
    claimed = G.write(os.path.join(directory, "line_utm_as_arcsec.sgy"), coordinates="utm", claimed_units=2)
    out = subprocess.run([self.program, "--dump", "-I", claimed, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertNotIn("lat %.6f lon %.6f" % (lat1, G.LON0), out)
    out = subprocess.run([self.program, "--dump", "-I", claimed, "--ping=1", "--segy-coordinates=EPSG:32632"],
                         capture_output=True, text=True, check=True).stdout
    self.assertIn("lat %.6f lon %.6f" % (lat1, G.LON0), out)
    # the depth window: a fiftieth of the traces' depth span above their first sample
    top = G.SOURCE_DEPTH + 0.5 * G.SOUND_SPEED * 1e-3 * G.DELAY_MS
    span = 0.5 * G.SOUND_SPEED * G.NSAMPS * G.DT_US * 1e-6
    self.assertIn("depth window from %.1f m" % (top - 0.02 * span), out)
    # projected coordinates without a projection: no positions, the curtain by ping
    out = subprocess.run([self.program, "--dump", "-I", projected], capture_output=True, text=True, check=True).stdout
    self.assertIn("lat nan lon nan", out)
    self.assertRegex(out, r"along track [0-9.]+ pings\n")
    # the coordinate units and scalar as given: the IBM file's seconds of arc read as degrees / 360000
    out = subprocess.run([self.program, "--dump", "-I", ibm, "--segy-coordinates=degrees", "--segy-scalar=-360000"],
                         capture_output=True, text=True)
    self.assertNotEqual(out.returncode, 0)  # the scalar must fit in 16 bits
    out = subprocess.run([self.program, "--dump", "-I", ieee, "--segy-coordinates=arcsec", "--segy-scalar=-10000"],
                         capture_output=True, text=True, check=True).stdout
    self.assertIn("lat %.6f lon %.6f" % (G.LAT0 / 3600.0, G.LON0 / 3600.0), out)

    def envelope_db(trace, amplitude=False):
      """The envelope (or |amplitude|) in dB of a stored trace, as numpy computes it."""
      x = np.array(G.stored(trace))
      if amplitude:
        return 20.0 * np.log10(np.maximum(np.abs(x), 1e-30))
      n = len(x)
      nfft = 1 << (n - 1).bit_length()
      h = np.zeros(nfft)
      h[0] = 1.0
      h[1:nfft // 2] = 2.0
      h[nfft // 2] = 1.0
      return 20.0 * np.log10(np.maximum(np.abs(np.fft.ifft(np.fft.fft(x, nfft) * h))[:n], 1e-30))

    def curtain(path, name, *args):
      prefix = os.path.join(directory, name)
      subprocess.run([self.program, "-I", path, "--export-3d=curtain,bottom", "--format-3d=vec", "--range=-1000/1000",
                      "--export-3d-name=" + prefix] + list(args), check=True, timeout=120)
      points = np.array([p for seg in read_vec(prefix + "_curtain.vec")[1] for p in seg])
      bottom = [p for seg in read_vec(prefix + "_bottom.vec")[1] for p in seg]
      return points, bottom

    sample_depth = G.SOURCE_DEPTH + 0.5 * G.SOUND_SPEED * (1e-3 * G.DELAY_MS + np.arange(G.NSAMPS) * G.DT_US * 1e-6)
    results = {}
    for path, name, args, amplitude in ((ibm, "ibm", [], False), (ieee, "ieee", [], False),
                                        (ibm, "amp", ["--value=amplitude", "--combine=max"], True)):
      points, bottom = curtain(path, name, *args)
      results[name] = points
      # the bottom of the trace headers, one point per trace
      self.assertEqual([round(-p[2], 2) for p in bottom], [G.water_depth(t) for t in range(G.NTRACES)])
      for t in (0, G.NTRACES - 1):
        cells = points[np.abs(points[:, 1] - G.position(t)[1]) < 1e-7]
        self.assertGreater(len(cells), 1000)
        if amplitude:
          # |amplitude| changes from sample to sample: the strongest sample in each cell (--combine=max)
          db = envelope_db(t, True)
          cell = float(re.search(r"cells of ([0-9.]+) m", subprocess.run(
              [self.program, "--dump", "-I", path], capture_output=True, text=True, check=True).stdout).group(1))
          pairs = []
          for z, value in zip(-cells[:, 2], cells[:, 3]):
            inside = np.abs(sample_depth - z) <= 0.5 * cell + 1e-6
            if inside.any():
              pairs.append((value, db[inside].max()))
          self.assertGreater(len(pairs), 1000)
          difference = np.abs(np.diff(np.array(pairs), axis=1))
        else:
          reference = np.interp(-cells[:, 2], sample_depth, envelope_db(t))
          difference = np.abs(cells[:, 3] - reference)
        self.assertLess(np.median(difference), 0.05, (name, t))
        if not amplitude:
          # the seafloor echo at its depth, the reflector below it, within a cell
          strongest = -cells[np.argmax(cells[:, 3]), 2]
          self.assertAlmostEqual(strongest, G.water_depth(t), delta=0.06)
    # the two files hold the same traces (IBM rounding apart)
    self.assertEqual(results["ibm"].shape, results["ieee"].shape)
    self.assertLess(np.max(np.abs(results["ibm"][:, 3] - results["ieee"][:, 3])[results["ibm"][:, 3] > 0.0]), 0.11)
    # another sound speed moves the echo
    points, _ = curtain(ibm, "fast", "--sound-speed=1600")
    cells = points[np.abs(points[:, 1] - G.position(0)[1]) < 1e-7]
    strongest = -cells[np.argmax(cells[:, 3]), 2]
    self.assertAlmostEqual(strongest, G.SOURCE_DEPTH + (G.water_depth(0) - G.SOURCE_DEPTH) * 1600.0 / 1500.0,
                           delta=0.06)

    # the curtain's cells from a little above the first sample, not from the surface; every cell a sample
    # covers (half way to its neighbours) is filled, the first sample's too
    out = subprocess.run([self.program, "--dump", "-I", ibm], capture_output=True, text=True, check=True).stdout
    found = re.search(r"cells of ([0-9.]+) m from ([0-9.]+) m, filled (\d+)", out)
    self.assertIsNotNone(found, out)
    dz, step = float(found.group(1)), 0.5 * G.SOUND_SPEED * G.DT_US * 1e-6
    first, last = sample_depth[0] - 0.5 * step, sample_depth[-1] + 0.5 * step
    self.assertEqual(int(found.group(3)), G.NTRACES * (math.ceil(last / dz - 1e-9) - math.floor(first / dz + 1e-9)))
    self.assertLessEqual(float(found.group(2)), top)
    self.assertGreater(float(found.group(2)), top - 2.0 * float(found.group(1)) - 0.04)

    # the water depth below the source, as PARASOUND and TOPAS exports write it, and the source depth
    below = G.write(os.path.join(directory, "line_below.sgy"), water_depth_below_source=True, source_depth=False)
    for args, offset in (([], -G.SOURCE_DEPTH), (["--segy-water-depth=transducer"], -G.SOURCE_DEPTH),
                         (["--segy-water-depth=transducer", "--segy-source-depth=%g" % G.SOURCE_DEPTH], 0.0)):
      _, bottom = curtain(below, "below", *args)
      self.assertEqual([round(-p[2], 2) for p in bottom], [round(G.water_depth(t) + offset, 2)
                                                          for t in range(G.NTRACES)], args)
    out = subprocess.run([self.program, "--dump", "-I", below, "--segy-source-depth=%g" % G.SOURCE_DEPTH],
                         capture_output=True, text=True, check=True).stdout
    self.assertIn("transducer depth %.3f m" % G.SOURCE_DEPTH, out)

    # traces that share their time keep their own positions
    same = G.write(os.path.join(directory, "line_same_time.sgy"), trace_dt=0)
    points, _ = curtain(same, "same")
    self.assertEqual(len(np.unique(np.round(points[:, 1], 7))), G.NTRACES)
    out = subprocess.run([self.program, "--dump", "-I", same, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("lat %.6f lon %.6f" % (lat1, G.LON0), out)

    # positions from a navigation file, by time, for traces without (Knudsen SEG-Y): three kinds of file
    unplaced = G.write(os.path.join(directory, "line_no_positions.sgy"), positions=False)
    out = subprocess.run([self.program, "--dump", "-I", unplaced, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("lat nan lon nan", out)
    for kind in ("r2r", "mbsystem", "epoch"):
      nav = G.write_nav(os.path.join(directory, "line_%s.nav" % kind), kind)
      out = subprocess.run([self.program, "--dump", "-I", unplaced, "--ping=1", "--nav=" + nav], capture_output=True,
                           text=True, check=True).stdout
      found = re.search(r"lat ([-0-9.]+) lon ([-0-9.]+)", out)
      self.assertAlmostEqual(float(found.group(1)), lat1, delta=1e-7, msg=kind)
      self.assertAlmostEqual(float(found.group(2)), G.LON0, delta=1e-7, msg=kind)
      self.assertIn("position records %d" % G.NTRACES, out)
    # traces outside the navigation file's times get no position
    short = os.path.join(directory, "line_short.nav")
    with open(short, "w") as f:
      f.write("%.3f %.9f %.9f\n%.3f %.9f %.9f\n" % (G.trace_time(5), G.LON0, G.LAT0, G.trace_time(6), G.LON0, G.LAT0))
    out = subprocess.run([self.program, "--dump", "-I", unplaced, "--ping=1", "--nav=" + short], capture_output=True,
                         text=True, check=True).stdout
    self.assertIn("lat nan lon nan", out)
    self.assertIn("survey pings %d, position records 2," % G.NTRACES, out)

    # PARASOUND PS3: the same traces in compressed words (gain step, sign, mantissa), no source depth
    ps3 = G.write_ps3(os.path.join(directory, "line.ps3"))
    out = subprocess.run([self.program, "--dump", "-I", ps3, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("sub-bottom profiler (PARASOUND PS3), 1 channels, values envelope", out)
    self.assertIn("water column pings %d, matched %d, samples %d" % (G.NTRACES, G.NTRACES, G.NTRACES * G.NSAMPS),
                  out)
    found = re.search(r"lat ([-0-9.]+) lon ([-0-9.]+)", out)  # 0.1 seconds of arc in the file
    self.assertAlmostEqual(float(found.group(1)), lat1, delta=3e-5)
    self.assertAlmostEqual(float(found.group(2)), G.LON0, delta=3e-5)
    self.assertIn("transducer depth 0.000 m", out)
    self.assertIn("0 bottom depths", out)  # the water depths of PS3 trace headers are not used
    cell = float(re.search(r"cells of ([0-9.]+) m", out).group(1))
    half = 0.25 * G.SOUND_SPEED * G.DT_US * 1e-6

    def ps3_curtain(path, name, *args):
      prefix = os.path.join(directory, name)
      subprocess.run([self.program, "-I", path, "--export-3d=curtain", "--format-3d=vec", "--range=-1000/1000",
                      "--segy-source-depth=%g" % G.SOURCE_DEPTH, "--combine=max", "--export-3d-name=" + prefix]
                     + list(args), check=True, timeout=120)
      return np.array([p for seg in read_vec(prefix + "_curtain.vec")[1] for p in seg])

    # magnitudes (an envelope already): each cell the largest of its samples, decoded, in dB
    points = ps3_curtain(ps3, "ps3")
    for t in (0, G.NTRACES - 1):
      lats = np.unique(np.round(points[:, 1], 7))  # one per trace, northward
      cells = points[np.abs(points[:, 1] - lats[t]) < 5e-8]
      db = 20.0 * np.log10(np.maximum(np.abs(np.array(G.ps3_stored(t), dtype=float)), 1e-30))
      pairs = []
      for z, value in zip(-cells[:, 2], cells[:, 3]):
        top_cell = math.floor(z / cell) * cell
        inside = (sample_depth + half > top_cell) & (sample_depth - half < top_cell + cell)
        if inside.any() and db[inside].max() > 20.0:  # the echoes, written with every gain step
          pairs.append((value, db[inside].max()))
      self.assertGreater(len(pairs), 40)
      self.assertLess(np.max(np.abs(np.diff(np.array(pairs), axis=1))), 0.06, t)

    # a carrier (signed words): its envelope, as that of the SEG-Y file of the same samples, 12 dB up (scale 4)
    carrier = G.write_ps3(os.path.join(directory, "carrier.ps3"), carrier=True)
    ieee = G.write(os.path.join(directory, "line_ieee.sgy"), sample_format=5)
    a = ps3_curtain(carrier, "carrier")
    b = ps3_curtain(ieee, "ieee")
    self.assertEqual(a.shape, b.shape)
    strong = b[:, 3] > 20.0  # the echoes
    self.assertGreater(int(strong.sum()), 100)
    self.assertLess(np.max(np.abs(a[strong, 3] - b[strong, 3] - 20.0 * math.log10(4.0))), 0.06)
    out = subprocess.run([self.program, "--dump", "-I", carrier, "--value=amplitude"], capture_output=True,
                         text=True, check=True).stdout
    self.assertIn("values amplitude", out)

    # gain steps without a known factor: those samples are set to zero, with a warning
    unknown = G.write_ps3(os.path.join(directory, "unknown.ps3"), unknown_steps=7)
    result = subprocess.run([self.program, "--dump", "-I", unknown], capture_output=True, text=True, check=True)
    self.assertIn("7 samples with a PS3 gain step of 4 to 7, whose factor is not known, were set to zero",
                  result.stderr)
    self.assertNotIn("gain step", subprocess.run([self.program, "--dump", "-I", ps3], capture_output=True, text=True,
                                                 check=True).stderr)

    self.needs_display()
    image = os.path.join(directory, "curtain.png")
    subprocess.run([self.program, "-I", ibm, "--bottom", "--export-curtain=" + image, "--size=500x300"], check=True)
    self.assertTrue(os.path.getsize(image) > 0)
    for args, text in (([ibm, "--export=" + image], "no swath view"),
                       ([ibm, "--export-3d=fan"], "no fans"),
                       ([ibm, "--segy-coordinates=nowhere", "--dump"], "unknown coordinate units or projection"),
                       ([ibm, "--sound-speed=10", "--dump"], "usage: mbwcdview"),
                       ([ibm, "--value=loud", "--dump"], "usage: mbwcdview"),
                       ([ibm, "--segy-water-depth=seafloor", "--dump"], "usage: mbwcdview"),
                       ([ibm, "--segy-source-depth=-1", "--dump"], "usage: mbwcdview"),
                       ([ibm, "--nav=" + os.path.join(directory, "missing.nav"), "--dump"],
                        "cannot open the navigation file")):
      result = subprocess.run([self.program, "-I"] + args, capture_output=True, text=True, timeout=60)
      self.assertNotEqual(result.returncode, 0, args)
      self.assertIn(text, result.stderr, args)

  def test_sub_bottom_jsf(self):
    """Sub-bottom pings of EdgeTech *.jsf files (format 132), read with mb_extract_segy(): envelope and analytic
    data, the depths with the exact sample interval (46.875 us), the bottom from the sonar depth and altitude, the
    positions and the values against the samples written."""
    import numpy as np  # the python tests run only where numpy is installed
    directory = os.path.join(self.tmp.name, "jsf")
    os.makedirs(directory, exist_ok=True)
    dt = J.SAMPLE_INTERVAL_NS * 1e-9
    for data_format in (0, 1):
      path = J.write(os.path.join(directory, "line%d.jsf" % data_format), data_format)
      out = subprocess.run([self.program, "--dump", "-I", path], capture_output=True, text=True, check=True).stdout
      self.assertIn("water column pings %d, matched %d, samples %d" % (J.NPINGS, J.NPINGS, J.NPINGS * J.NSAMPS), out)
      self.assertIn("sub-bottom profiler (MBIO format 132), 1 channels, values envelope", out)
      self.assertIn("channel 0: sub-bottom traces, %d pings, %d bottom depths" % (J.NPINGS, J.NPINGS), out)
      self.assertIn("transducer depth %.3f m" % J.SONAR_DEPTH, out)
      found = re.search(r"lat ([-0-9.]+) lon ([-0-9.]+)", out)
      # MBIO keeps the positions of these files in 0.01 seconds of arc (truncated)
      self.assertAlmostEqual(float(found.group(1)), J.LAT0, delta=1e-5)
      self.assertAlmostEqual(float(found.group(2)), J.LON0, delta=1e-5)
      prefix = os.path.join(directory, "jsf%d" % data_format)
      subprocess.run([self.program, "-I", path, "--export-3d=curtain,bottom", "--format-3d=vec", "--range=-1000/1000",
                      "--combine=max", "--export-3d-name=" + prefix], check=True, timeout=120)
      bottom = [p for seg in read_vec(prefix + "_bottom.vec")[1] for p in seg]
      self.assertEqual([round(-p[2], 2) for p in bottom], [round(J.SONAR_DEPTH + J.altitude(i), 2)
                                                          for i in range(J.NPINGS)])
      points = np.array([p for seg in read_vec(prefix + "_curtain.vec")[1] for p in seg])
      cell = float(re.search(r"cells of ([0-9.]+) m", out).group(1))
      depth = J.SONAR_DEPTH + 0.5 * J.SOUND_SPEED * dt * np.arange(J.NSAMPS)
      lons = np.unique(np.round(points[:, 0], 7))  # one per ping, eastward
      self.assertEqual(len(lons), J.NPINGS)
      for i in (0, J.NPINGS - 1):
        cells = points[np.abs(points[:, 0] - lons[i]) < 5e-8]
        self.assertGreater(len(cells), 500)
        # the strongest cell at the seafloor echo: the exact sample interval, not 46 us (1.9 % shallower)
        self.assertAlmostEqual(-cells[np.argmax(cells[:, 3]), 2], J.SONAR_DEPTH + J.altitude(i), delta=cell + 0.02)
        db = np.array([20.0 * math.log10(J.stored_envelope(i, k, data_format)) for k in range(J.NSAMPS)])
        pairs = []
        for z, value in zip(-cells[:, 2], cells[:, 3]):
          top = math.floor(z / cell) * cell
          inside = (depth + 0.5 * 0.5 * J.SOUND_SPEED * dt > top) & (depth - 0.5 * 0.5 * J.SOUND_SPEED * dt < top + cell)
          if inside.any():
            pairs.append((value, db[inside].max()))
        difference = np.abs(np.diff(np.array(pairs), axis=1))
        self.assertLess(np.median(difference), 0.06, (data_format, i))
    # the amplitude of analytic data: the real part
    out = subprocess.run([self.program, "--dump", "-I", os.path.join(directory, "line1.jsf"), "--value=amplitude"],
                         capture_output=True, text=True, check=True).stdout
    self.assertIn("values amplitude (dB re 1 sample unit)", out)

  def test_curtain_options(self):
    self.needs_display()
    image = os.path.join(self.tmp.name, "curtain.png")
    subprocess.run([self.program, "-I", self.kmall, "--beams=2/13", "--combine=max", "--palette=haxby",
                    "--exaggeration=2", "--export-curtain=" + image, "--size=800x400"], check=True)
    width, height, bpp, rows = read_png(image)
    self.assertEqual((width, height), (800, 400))
    for bad in ("--beams=5", "--beams=9/3", "--combine=sum", "--palette=jet", "--curtain=above",
                "--exaggeration=0"):
      result = subprocess.run([self.program, "-I", self.kmall, bad, "--export-curtain=" + image], capture_output=True,
                              text=True)
      self.assertNotEqual(result.returncode, 0, bad)
      self.assertIn("usage: mbwcdview", result.stderr, bad)

  def test_export_palette(self):
    # the swath in another palette: Grayscale has no colours, only greys
    self.needs_display()
    image = os.path.join(self.tmp.name, "gray.png")
    subprocess.run([self.program, "-I", self.kmall, "--ping=1", "--palette=grayscale", "--export=" + image,
                    "--size=400x300"], check=True)
    self.assertEqual(len(self.plot_colours(image)), 0)

  def test_dump_datalist(self):
    """A datalist stands for its first file without a window; the two files of the line count once."""
    datalist = os.path.join(self.tmp.name, "lines.mb-1")
    with open(datalist, "w") as f:
      f.write("%s 261\n%s 261\n" % (self.kmall, self.kmwcd))
    out = subprocess.run([self.program, "--dump", "-I", datalist], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("datalist %s: 1 files, the first shown" % datalist, out)
    self.assertIn("water column pings %d, matched %d" % (S.NPINGS - 1, S.NPINGS - 1), out)

  def test_dump_wcd(self):
    wcd = A.write(os.path.join(self.tmp.name, A.WCD_NAME))
    out = subprocess.run([self.program, "--dump", "-I", wcd, "--ping=2"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("water column pings %d, matched 0" % len(A.PINGS), out)
    self.assertIn("amplitude %.1f .. " % (0.5 * -128 - A.TVG_OFFSET), out)
    self.assertIn("fill value none", out)
    self.assertIn("ping number %d" % A.PINGS[2], out)
    self.assertIn("beams %d," % (A.nbeams_read(2) + 2), out)  # two empty beams mark the lost datagram

  def test_dump_r2sonic(self):
    """An R2Sonic *.wc file finds its survey file, the *.bath logged last before it (not the
    later one), and its water column pings are matched to the survey pings by ping number."""
    directory = os.path.join(self.tmp.name, "r2sonic")
    os.makedirs(directory)
    wc = R2.write_wc(directory)
    bath = R2.write_bath(directory, R2.BATH_NAME, [R2.PING0 - 1, R2.PING0, R2.PING0 + 1])
    R2.write_bath(directory, R2.LATER_BATH_NAME, [R2.PING0 + 50])
    out = subprocess.run([self.program, "--dump", "-I", wc], capture_output=True, text=True, check=True).stdout
    self.assertIn("survey file: %s\nwater column file: %s" % (os.path.abspath(bath), wc), out)
    self.assertIn("survey pings 3,", out)
    self.assertIn("water column pings 2, matched 2", out)
    self.assertIn("ping number %d" % R2.PING0, out)
    self.assertIn("beams %d," % R2.NBEAMS, out)

  def test_dump_s7k(self):
    """A *.s7k holds the survey pings and the water column; its soundings are the detections,
    which the water column gives in fractions of a sample, so the beams are compared with the
    soundings of their travel time (with an extra detection early in ping 0, by index most outer
    beams would get a neighbour's sounding, metres away)."""
    s7k = R.write(self.tmp.name)
    out = subprocess.run([self.program, "--dump", "-I", s7k, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    nwc = R.NPINGS - len(R.NO_WC)
    self.assertIn("survey file: %s\nwater column file: %s" % (s7k, s7k), out)
    self.assertIn("survey pings %d," % R.NPINGS, out)
    self.assertIn("water column pings %d, matched %d" % (nwc, nwc), out)
    self.assertIn("fill value none", out)
    self.assertIn("ping number %d" % (R.PING0 + 1), out)
    # the sonar is far below the surface: the depth window starts just above it
    window = re.search(r"longest slant range ([0-9.]+) m, depth window from ([0-9.]+) m", out)
    self.assertIsNotNone(window, out)
    self.assertAlmostEqual(float(window.group(2)), R.SENSORDEPTH - 0.1 * float(window.group(1)), delta=0.11)
    ratio = re.search(r"straight ([0-9.]+), ray traced ([0-9.]+)", out)
    self.assertIsNotNone(ratio, out)
    # flat seafloor, constant sound speed, no profile: the detections lie on the soundings
    self.assertAlmostEqual(float(ratio.group(1)), 1.0, delta=1.0e-4)
    self.assertEqual(ratio.group(1), ratio.group(2))
    across = re.search(r"sounding\|: straight ([0-9.]+) m", out)
    self.assertIsNotNone(across, out)
    self.assertLess(float(across.group(1)), 0.05)
    self.assertIn("by travel time: %d (detections in fractions of a sample), 0 (" % R.NBEAMS, out)

  def plot_colours(self, image):
    """Colours in the image area of the plot (as in test_export_draws_swath)."""
    width, height, bpp, rows = read_png(image)
    colours = set()
    for y in range(16 + 4, height - 66 - 4):
      row = rows[y]
      for x in range(72 + 4, width - 104 - 4):
        r, g, b = row[x * bpp], row[x * bpp + 1], row[x * bpp + 2]
        if max(r, g, b) - min(r, g, b) > 16:
          colours.add((r, g, b))
    return colours

  def test_export_s7k(self):
    self.needs_display()
    s7k = R.write(self.tmp.name)
    image = os.path.join(self.tmp.name, "s7k.png")
    subprocess.run([self.program, "-I", s7k, "--ping=0", "--bottom", "--wc-bottom", "--export=" + image,
                    "--size=400x300"], check=True)
    self.assertTrue(os.path.getsize(image) > 0)
    # without the overlays, whose markers alone have many colours: the swath is drawn
    subprocess.run([self.program, "-I", s7k, "--ping=0", "--export=" + image, "--size=400x300"], check=True)
    self.assertGreater(len(self.plot_colours(image)), 20)

  def test_export_one_to_one(self):
    # the wedge view of --export is drawn at 1:1: the drawn wedge has the same width to height in a wide and
    # a tall image (each axis stretched to the image area, it would follow the image's shape)
    self.needs_display()
    s7k = R.write(self.tmp.name)
    shapes = []
    for size in ((900, 400), (400, 900)):
      image = os.path.join(self.tmp.name, "s7k_%dx%d.png" % size)
      subprocess.run([self.program, "-I", s7k, "--ping=0", "--export=" + image, "--size=%dx%d" % size], check=True)
      width, height, bpp, rows = read_png(image)
      xs, ys = [], []
      for y in range(16 + 1, height - 66 - 1):  # the image area of WcdPlot::plotRect()
        row = rows[y]
        for x in range(72 + 1, width - 104 - 1):
          r, g, b = row[x * bpp], row[x * bpp + 1], row[x * bpp + 2]
          if max(r, g, b) - min(r, g, b) > 16:
            xs.append(x)
            ys.append(y)
      self.assertGreater(len(xs), 100)
      shapes.append((max(xs) - min(xs) + 1) / (max(ys) - min(ys) + 1))
    self.assertAlmostEqual(shapes[0], shapes[1], delta=0.05 * shapes[0])

  def test_dump_extra_detections(self):
    """With an extra detection in the first receive fan and a sound speed gradient, straight
    rays put the detections on the (straight ray) soundings and ray tracing through the
    gradient moves the outer ones away: the pairs found once serve both geometries (paired in
    each geometry the ray traced comparison found no soundings). test_dump_pairing checks
    the pairs themselves."""
    directory = os.path.join(self.tmp.name, "extra")
    os.mkdir(directory)
    kmall, kmwcd = S.write_line(directory, extra=True, extra_fan=0, svp_gradient=40.0)
    out = subprocess.run([self.program, "--dump", "-I", kmwcd, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    across = re.search(r"sounding\|: straight ([0-9.na]+) m, ray traced ([0-9.na]+) m", out)
    self.assertIsNotNone(across, out)
    self.assertLess(float(across.group(1)), 0.5)
    self.assertGreater(float(across.group(2)), 5.0)

  def test_dump_pairing(self):
    """Soundings that a sonar's ray tracing moved toward nadir, here by a fifth of their across
    track distance, lie nearer in direction to another beam's detection than to their own;
    with the extra detection in the first fan they are not in beam order either. Each beam
    finds its own sounding by travel time, so the outer beams' water column detections (on
    straight rays) lie a fifth of their across track distance outside their soundings."""
    directory = os.path.join(self.tmp.name, "pairing")
    os.mkdir(directory)
    kmall, kmwcd = S.write_line(directory, extra=True, extra_fan=0, sounding_scale=0.8)
    out = subprocess.run([self.program, "--dump", "-I", kmwcd, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    ratio = re.search(r"straight ([0-9.na]+), ray traced ([0-9.na]+)", out)
    self.assertIsNotNone(ratio, out)
    self.assertAlmostEqual(float(ratio.group(1)), 1.0, delta=0.001)
    across = re.search(r"sounding\|: straight ([0-9.na]+) m, ray traced ([0-9.na]+) m", out)
    self.assertIsNotNone(across, out)
    outer = 0.2 * S.BOTTOM_BELOW_TX * math.tan(math.radians(S.ANGLE_MAX))
    self.assertAlmostEqual(float(across.group(1)), outer, delta=1.0)
    self.assertEqual(across.group(1), across.group(2))  # constant sound speed: ray tracing changes nothing
    self.assertIn("by travel time: %d (detections in fractions of a sample), 0 (whole samples, ties by beam angle), "
                  "0 (whole samples, ties by direction)" % (2 * S.NBEAMS), out)

  def whole_samples_dump(self, name, **options):
    """--dump of the pairing line of test_dump_pairing with its water column detections in
    whole samples, as *.all and *.wcd files give them; returns the output and the outer beams'
    across track difference to expect when each beam takes its own sounding (the detection on
    straight rays at the whole sample before the sounding's travel time)."""
    directory = os.path.join(self.tmp.name, name)
    os.mkdir(directory)
    kmall, kmwcd = S.write_line(directory, extra=True, extra_fan=0, sounding_scale=0.8, whole_samples=True,
                                **options)
    out = subprocess.run([self.program, "--dump", "-I", kmwcd, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    x = S.BOTTOM_BELOW_TX * math.tan(math.radians(S.ANGLE_MAX))
    det = S.detect_samples(0)
    return out, x * int(det) / det - 0.8 * x

  def test_dump_pairing_whole_samples(self):
    """Whole samples do not give the soundings' travel times exactly: each beam takes the
    sounding nearest in time, of those within a sample the one nearest in beam angle (the
    beam angles MBIO gives agree with those of the water column), its own."""
    out, outer = self.whole_samples_dump("whole")
    self.assertIn("by travel time: 0 (detections in fractions of a sample), %d (whole samples, ties by beam angle), "
                  "0 (whole samples, ties by direction)" % (2 * S.NBEAMS), out)
    across = re.search(r"sounding\|: straight ([0-9.na]+) m", out)
    self.assertIsNotNone(across, out)
    self.assertAlmostEqual(float(across.group(1)), outer, delta=1.0)

  def test_dump_pairing_whole_samples_angles_off(self):
    """As test_dump_pairing_whole_samples, with the soundings' beam angles 7.5 deg off those of
    the water column (as MBIO's for kmall, computed with the roll at the echo, can be): ties go
    by direction, and each beam still takes its own sounding."""
    out, outer = self.whole_samples_dump("whole_off", rx_angle_offset=7.5)
    self.assertIn("by travel time: 0 (detections in fractions of a sample), 0 (whole samples, ties by beam angle), "
                  "%d (whole samples, ties by direction)" % (2 * S.NBEAMS), out)
    across = re.search(r"sounding\|: straight ([0-9.na]+) m", out)
    self.assertIsNotNone(across, out)
    self.assertAlmostEqual(float(across.group(1)), outer, delta=1.0)

  def test_unmatched_deep(self):
    """A water column ping without its survey ping, from a sonar deep below the surface whose
    depth changes from ping to ping, is drawn at the transducer depth interpolated from the
    survey pings around it, inside the default depth window."""
    directory = os.path.join(self.tmp.name, "deep")
    os.mkdir(directory)
    kmall, kmwcd = S.write_line(directory, draft=3000.0, draft_step=10.0, skip_mrz=(S.PING0 + 2,))
    out = subprocess.run([self.program, "--dump", "-I", kmwcd, "--ping=1"], capture_output=True, text=True,
                         check=True).stdout
    self.assertIn("water column pings %d, matched %d" % (S.NPINGS - 1, S.NPINGS - 2), out)
    # half way between the pings before (3010 m) and after (3030 m) it
    self.assertIn("ping number %d" % (S.PING0 + 2), out)
    self.assertIn("transducer depth 3020.000 m (interpolated)", out)
    window = re.search(r"longest slant range ([0-9.]+) m, depth window from ([0-9.]+) m", out)
    self.assertIsNotNone(window, out)
    self.assertAlmostEqual(float(window.group(2)), 3000.0 - 0.1 * float(window.group(1)), delta=0.11)
    self.needs_display()
    image = os.path.join(directory, "unmatched.png")
    subprocess.run([self.program, "-I", kmwcd, "--ping=1", "--export=" + image, "--size=400x300"], check=True)
    self.assertGreater(len(self.plot_colours(image)), 20)

  def test_dump_no_data(self):
    """An empty file or one without data of its format has neither survey nor water column:
    --dump fails with a message."""
    directory = os.path.join(self.tmp.name, "nodata")
    os.mkdir(directory)
    for name, content in (("empty.kmall", b""), ("garbage.kmall", b"no sonar data here\n" * 50),
                          ("empty.s7k", b""), ("garbage.s7k", b"no sonar data here\n" * 50)):
      path = os.path.join(directory, name)
      with open(path, "wb") as f:
        f.write(content)
      result = subprocess.run([self.program, "--dump", "-I", path], capture_output=True, text=True)
      self.assertNotEqual(result.returncode, 0, name)
      self.assertIn("no water column or survey data", result.stderr, name)

  def test_ship_window(self):
    """A ship's transducer is shallower than the longest slant range: the window starts at the
    surface."""
    directory = os.path.join(self.tmp.name, "ship")
    os.mkdir(directory)
    kmall, kmwcd = S.write_line(directory, draft=300.0)
    out = subprocess.run([self.program, "--dump", "-I", kmall], capture_output=True, text=True,
                         check=True).stdout
    window = re.search(r"longest slant range ([0-9.]+) m, depth window from ([0-9.]+) m", out)
    self.assertIsNotNone(window, out)
    self.assertGreater(300.0, 0.1 * float(window.group(1)))  # the rule before started below the surface
    self.assertEqual(float(window.group(2)), 0.0)

  def test_window(self):
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    raw = SB.write_ek60(self.tmp.name)  # single beam data
    segy = G.write(os.path.join(self.tmp.name, "window_line.sgy"))  # sub-bottom profiler data
    result = subprocess.run([os.environ["MBWCDVIEW_WINDOW_TEST"], self.kmall, self.tmp.name, raw, segy],
                            capture_output=True, text=True, cwd=self.tmp.name, env=env, timeout=300)
    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
    self.assertIn(" 0 failed", result.stdout)
    # the lines of its start-up check cases with the test hooks (where QRhi is built): each once on stderr
    for line in re.findall(r"^stderr line: (.*)$", result.stdout, re.M):
      self.assertEqual(result.stderr.splitlines().count(line), 1, line)

  def test_embed(self):
    # two copies of the line, because each tool opens its own files
    a, b = (os.path.join(self.tmp.name, name) for name in ("embed_a", "embed_b"))
    os.mkdir(a)
    os.mkdir(b)
    file_a = S.write_line(a)[0]
    file_b = S.write_line(b)[0]
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    raw = SB.write_ek60(b)  # single beam data
    segy = G.write(os.path.join(b, "embed_line.sgy"))  # sub-bottom profiler data
    result = subprocess.run([os.environ["MBWCDVIEW_EMBED_TEST"], file_a, file_b, self.tmp.name, raw, segy],
                            capture_output=True, text=True, cwd=self.tmp.name, env=env, timeout=300)
    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
    self.assertIn(" 0 failed", result.stdout)


if __name__ == "__main__":
  unittest.main()
