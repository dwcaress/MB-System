#!/usr/bin/env python3

"""Tests for mbphoto2tiles command line app.

The tests build a small survey in a temporary directory: a navigation file, a platform model with an
INS and a stereo camera that is mounted 15 degrees from the INS axis, a camera calibration and an
imagelist, and check the poses that mbphoto2tiles writes."""

import math
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib

EPOCH = 1537890930.0
LON = -122.3044
LAT = 36.3925
DEPTH = 837.0
ROLL = -2.16
PITCH = 7.73
HEADING = 0.0

NAVIGATION = ''.join(
    '2018 09 25 15 55 %09.6f %.6f %.10f %.10f %.3f 0.500 %.4f %.3f %.3f 0.0000\n'
    % (t - 1537890900.0, t, LON, LAT, HEADING, DEPTH, ROLL, PITCH)
    for t in (EPOCH - 20.0, EPOCH + 20.0))

# An INS at the origin, which is the source of position, depth, heading and attitude, and a stereo camera with a
# camera 0.14 m to port and one 0.06 m to starboard of it, 0.218 m below it, both pitched 15 degrees
PLATFORM = """MB-SYSTEM_VERSION        5.8.2beta14
FILE_VERSION             1.00
PLATFORM_TYPE            3  ## ROV
PLATFORM_NAME            Test ROV
PLATFORM_ORGANIZATION    Test
DOCUMENTATION_URL
START_TIME_D             0.000000
END_TIME_D               0.000000
PLATFORM_NUM_SENSORS     2
SOURCE_POSITION          0
SOURCE_DEPTH             0
SOURCE_HEADING           0
SOURCE_ROLLPITCH         0
SOURCE_HEAVE             0
SENSOR_TYPE                0  101  ## INS
SENSOR_MODEL                 0  Test INS
SENSOR_MANUFACTURER          0  Test
SENSOR_SERIALNUMBER          0  1
SENSOR_CAPABILITY1           0         193
SENSOR_CAPABILITY2           0           0
SENSOR_NUM_OFFSETS           0   1
OFFSET_POSITION              0       0    0.000000    0.000000    0.000000
OFFSET_ATTITUDE              0       0    0.000000    0.000000    0.000000
SENSOR_TIME_LATENCY_STATIC   0        0.000000
SENSOR_TYPE                1   51  ## Camera stereo
SENSOR_MODEL                 1  Test camera
SENSOR_MANUFACTURER          1  Test
SENSOR_SERIALNUMBER          1  1
SENSOR_CAPABILITY1           1           0
SENSOR_CAPABILITY2           1    33554432
SENSOR_NUM_OFFSETS           1   2
OFFSET_POSITION              1       0   -0.140000    0.000000   -0.218000
OFFSET_ATTITUDE              1       0    0.000000    0.000000   15.000000
OFFSET_POSITION              1       1    0.060000    0.000000   -0.218000
OFFSET_ATTITUDE              1       1    0.000000    0.000000   15.000000
"""

# Camera matrices for 200 x 100 pixel images with a focal length of 100 pixels: a horizontal field of view of
# 90 degrees and a vertical one of 2 atan(0.5) = 53.13 degrees
CALIBRATION = """%YAML:1.0
M1: !!opencv-matrix
   rows: 3
   cols: 3
   dt: d
   data: [ 100., 0., 100., 0., 100., 50., 0., 0., 1. ]
M2: !!opencv-matrix
   rows: 3
   cols: 3
   dt: d
   data: [ 100., 0., 100., 0., 100., 50., 0., 0., 1. ]
"""

IMAGELIST = """#STEREOCAMERA
##
#PARAMETER --platform-file=platform.plf
#PARAMETER --camera-sensor=1
#PARAMETER --nav-sensor=0
#PARAMETER --sensordepth-sensor=0
#PARAMETER --heading-sensor=0
#PARAMETER --attitude-sensor=0
#PARAMETER --calibration-file=calibration.yml
#PARAMETER --navigation-file=navigation.fnv
##
left_%(n)d.pgm\t\tright_%(n)d.pgm\t\t%(t).6f\t%(t).6f\t0.0\t0.0\t0.0\t0.0
"""


def rph2rot(roll, pitch, heading):
  """The rotation matrix of roll, pitch and heading in degrees: heading about the vertical, then pitch, then roll."""
  sr, sp, sh = (math.sin(math.radians(a)) for a in (roll, pitch, heading))
  cr, cp, ch = (math.cos(math.radians(a)) for a in (roll, pitch, heading))
  return [[ch * cp, -sh * cr + ch * sp * sr, sh * sr + ch * sp * cr],
          [sh * cp, ch * cr + sh * sp * sr, -ch * sr + sh * sp * cr],
          [-sp, cp * sr, cp * cr]]


def rot2rph(r):
  """Roll, pitch and heading in degrees of a rotation matrix."""
  heading = math.atan2(r[1][0], r[0][0])
  sh, ch = math.sin(heading), math.cos(heading)
  pitch = math.atan2(-r[2][0], r[0][0] * ch + r[1][0] * sh)
  roll = math.atan2(r[0][2] * sh - r[1][2] * ch, -r[0][1] * sh + r[1][1] * ch)
  return [math.degrees(a) for a in (roll, pitch, heading)]


def camera_attitude(roll, pitch, heading, offset_roll, offset_pitch, offset_heading):
  """The attitude of a camera that is mounted with an offset on a platform with the given attitude: the product of
  the two rotations, as the platform model does, and not the sum of the angles."""
  a = rph2rot(roll, pitch, heading)
  b = rph2rot(offset_roll, offset_pitch, offset_heading)
  product = [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
  return rot2rph(product)


def read_glb(path):
  """The JSON and the binary chunk of a GLB, checking the container: the header, the chunk types and the lengths."""
  with open(path, 'rb') as f:
    data = f.read()
  magic, version, length = struct.unpack('<III', data[:12])
  assert magic == 0x46546C67 and version == 2 and length == len(data), (magic, version, length, len(data))
  json_length, json_type = struct.unpack('<II', data[12:20])
  assert json_type == 0x4E4F534A and json_length % 4 == 0
  document = json.loads(data[20:20 + json_length])
  offset = 20 + json_length
  bin_length, bin_type = struct.unpack('<II', data[offset:offset + 8])
  assert bin_type == 0x004E4942 and bin_length % 4 == 0 and offset + 8 + bin_length == len(data)
  return document, data[offset + 8:]


def accessor_values(document, binary, index):
  """The values of an accessor of float32 vectors or uint16 scalars as tuples."""
  accessor = document['accessors'][index]
  view = document['bufferViews'][accessor['bufferView']]
  start = view.get('byteOffset', 0) + accessor.get('byteOffset', 0)
  width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[accessor['type']]
  code = {5126: 'f', 5123: 'H'}[accessor['componentType']]
  values = struct.unpack('<' + code * (accessor['count'] * width), binary[start:start + accessor['count'] * width * struct.calcsize(code)])
  return [tuple(values[i * width:(i + 1) * width]) for i in range(accessor['count'])]


def jpeg_size(data):
  """The width and height of a JPEG, from its start of frame marker."""
  assert data[:2] == b'\xff\xd8', 'not a JPEG'
  i = 2
  while i < len(data):
    assert data[i] == 0xFF
    marker = data[i + 1]
    length = struct.unpack('>H', data[i + 2:i + 4])[0]
    if marker in (0xC0, 0xC1, 0xC2):
      height, width = struct.unpack('>HH', data[i + 5:i + 9])
      return width, height
    i += 2 + length
  raise AssertionError('no start of frame')


def write(path, text):
  with open(path, 'w') as f:
    f.write(text)


def write_image(path):
  """A 200 x 100 pixel gray image, as a binary PGM that OpenCV reads."""
  with open(path, 'wb') as f:
    f.write(b'P5\n200 100\n255\n' + bytes(200 * 100))


def write_mb251(path, pings):
  """A swath file of format 251 (MBF_PHOTGRAM, soundings of photogrammetry) as mbr_photgram.c reads it: the 16-byte header, then for each ping a
  survey record, all little-endian: the size of the record, the label DDPG, the time, longitude, latitude and sensor depth as doubles, the heading,
  roll, pitch, speed and altitude as floats, the number of soundings, each as the across track, along track and depth (doubles, depth below the
  sensor) and the beam flag and red, green and blue (bytes), then END! and a 16-bit checksum of the record. Each ping is a dict of time, lon, lat,
  sensordepth, heading and soundings, a list of (across, along, depth, flag)."""
  out = bytearray(b'##PHOTGRAM##V001')
  for ping in pings:
    body = struct.pack('<4sddddfffffI', b'DDPG', ping['time'], ping['lon'], ping['lat'], ping['sensordepth'], ping['heading'],
                       0.0, 0.0, 0.0, 1.0, len(ping['soundings']))
    for across, along, depth, flag in ping['soundings']:
      body += struct.pack('<dddBBBB', across, along, depth, flag, 0, 0, 0)
    body += b'END!'
    record = struct.pack('<I', len(body) + 6) + body
    out += record + struct.pack('<H', sum(record) & 0xFFFF)
  with open(path, 'wb') as f:
    f.write(out)


def read_png(data):
  """The size and the rows of RGB bytes of an 8 bit truecolor PNG, which is what mbphoto2tiles writes with --surface-texture-format=png."""
  assert data[:8] == b'\x89PNG\r\n\x1a\n'
  position, idat = 8, b''
  width = height = 0
  while position < len(data):
    length, kind = struct.unpack('>I4s', data[position:position + 8])
    body = data[position + 8:position + 8 + length]
    position += 12 + length
    if kind == b'IHDR':
      width, height, depth, color_type = struct.unpack('>IIBB', body[:10])
      assert depth == 8 and color_type == 2, (depth, color_type)
    elif kind == b'IDAT':
      idat += body
  raw = zlib.decompress(idat)
  stride = 3 * width
  rows, previous = [], bytearray(stride)
  for y in range(height):
    kind = raw[y * (stride + 1)]
    line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
    for i in range(stride):
      a = line[i - 3] if i >= 3 else 0
      b = previous[i]
      c = previous[i - 3] if i >= 3 else 0
      if kind == 1:
        line[i] = (line[i] + a) & 255
      elif kind == 2:
        line[i] = (line[i] + b) & 255
      elif kind == 3:
        line[i] = (line[i] + ((a + b) >> 1)) & 255
      elif kind == 4:
        pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
        line[i] = (line[i] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
    rows.append(line)
    previous = line
  return width, height, rows


class Mbphoto2tilesTest(unittest.TestCase):

  def setUp(self):
    self.cmd = os.path.abspath('../../src/photo/mbphoto2tiles')
    self.tmp = tempfile.TemporaryDirectory()
    self.dir = self.tmp.name
    write(os.path.join(self.dir, 'navigation.fnv'), NAVIGATION)
    write(os.path.join(self.dir, 'platform.plf'), PLATFORM)
    write(os.path.join(self.dir, 'calibration.yml'), CALIBRATION)
    for name in ('left_1.pgm', 'right_1.pgm', 'left_2.pgm', 'right_2.pgm'):
      write_image(os.path.join(self.dir, name))
    write(os.path.join(self.dir, 'imagelist.mb-2'),
          (IMAGELIST % {'n': 1, 't': EPOCH}) +
          (IMAGELIST.split('##\n')[-1] % {'n': 2, 't': EPOCH + 5.0}))

  def tearDown(self):
    self.tmp.cleanup()

  def run_raw(self, *args):
    return subprocess.run([self.cmd] + list(args), cwd=self.dir, capture_output=True, text=True)

  def run_cmd(self, *args):
    """Runs the program. The poses go only to a poses file, so one is added unless the test names its own, and what it holds
    is in result.poses_text (empty if none was written); the standard output must be empty."""
    self.nruns = getattr(self, 'nruns', 0) + 1
    name = 'poses_run_%d.txt' % self.nruns
    if not any(a.startswith('--poses-file') for a in args):
      args = args + ('--poses-file=' + name,)
    else:
      name = [a.split('=', 1)[1] for a in args if a.startswith('--poses-file=')][0]
    result = self.run_raw(*args)
    path = os.path.join(self.dir, name)
    self.assertEqual(result.stdout, '', 'nothing goes to the standard output')
    result.poses_text = ''
    if os.path.exists(path):
      with open(path) as f:
        result.poses_text = f.read()
    return result

  def poses(self, output):
    """The rows of the pose output: date and time (six columns), then epoch seconds, lon, lat, heading, speed, depth, roll,
    pitch and heave (the fifteen columns of a navigation file), then camera, the two fields of view, the range to the
    image plane and its source, the longitude, latitude and depth of the four corners of the plane, and the image."""
    rows = []
    for line in output.splitlines():
      if line.startswith('#') or not line.strip():
        continue
      f = line.split()
      rows.append({'epoch': float(f[6]), 'lon': float(f[7]), 'lat': float(f[8]), 'heading': float(f[9]),
                   'speed': float(f[10]), 'depth': float(f[11]), 'roll': float(f[12]), 'pitch': float(f[13]),
                   'heave': float(f[14]), 'camera': int(f[15]), 'fovx': float(f[16]), 'fovy': float(f[17]),
                   'range': float(f[18]), 'source': f[19],
                   'corners': [(float(f[20 + 3 * i]), float(f[21 + 3 * i]), float(f[22 + 3 * i])) for i in range(4)],
                   'image': f[32], 'columns': len(f)})
    return rows

  def testOptionValueThatIsAnOptionNamesTheMissingEquals(self):
    for option in ('--surface-tileset', '--glb', '--input'):
      result = self.run_cmd(option, '--topography-grid=grid.grd')
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn('%s needs a value, but was followed by --topography-grid=grid.grd' % option, result.stderr)
      self.assertIn('attach the value with =', result.stderr)

  def testHelp(self):
    result = self.run_cmd('--help')
    self.assertEqual(result.returncode, 0)
    self.assertIn('mbphoto2tiles writes the pose and image plane of each navigated image', result.stderr)
    self.assertIn('usage: mbphoto2tiles', result.stderr)
    self.assertIn('--poses-file=file', result.stderr)
    self.assertIn('--start=yyyy/mm/dd/hh/mm/ss.ssssss', result.stderr)
    self.assertIn('--end=yyyy/mm/dd/hh/mm/ss.ssssss', result.stderr)
    self.assertIn('--topography-grid=file', result.stderr)
    self.assertIn('--offset=meters', result.stderr)
    self.assertIn('--surface-tileset=directory', result.stderr)
    self.assertIn('--surface-tile-size=meters', result.stderr)
    self.assertIn('--surface-vertices=n', result.stderr)
    self.assertIn('--surface-soundings=datalist|file', result.stderr)
    self.assertIn('--surface-min-soundings=n', result.stderr)
    self.assertIn('--surface-texture-size=pixels', result.stderr)
    self.assertIn('--surface-texture-format=jpeg|png', result.stderr)
    self.assertIn('--standoff=meters', result.stderr)
    self.assertIn('--glb=file', result.stderr)
    self.assertIn('--no-glb', result.stderr)
    self.assertIn('--local-frame', result.stderr)
    self.assertIn('--lift[=meters]', result.stderr)
    # the image planes are only a GLB: no tileset of them
    self.assertNotIn('--tileset=directory', result.stderr)
    self.assertNotIn('--tile-size=meters', result.stderr)

  def testBadOption(self):
    result = self.run_cmd('--no-such-option')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('usage: mbphoto2tiles', result.stderr)

  def testLeftCameraIsTheDefault(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.poses_text)
    self.assertEqual(len(rows), 2)
    self.assertEqual([r['camera'] for r in rows], [0, 0])
    self.assertEqual([r['image'] for r in rows], ['left_1.pgm', 'left_2.pgm'])
    self.assertAlmostEqual(rows[0]['epoch'], EPOCH, places=3)
    self.assertAlmostEqual(rows[1]['epoch'], EPOCH + 5.0, places=3)
    self.assertIn('Poses written:                    2', result.stderr)

  def testHeaderAndColumns(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    headers = [line for line in result.poses_text.splitlines() if line.startswith('##')]
    self.assertTrue(any('navigation file' in line for line in headers))
    # the fifteen columns of a navigation file, then camera, two fields of view, range, range source, twelve corner values and the image: 33
    self.assertTrue(all(r['columns'] == 33 for r in self.poses(result.poses_text)))

  def testPoseBothCameras(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.poses_text)
    self.assertEqual(len(rows), 4)
    left, right = rows[0], rows[1]
    self.assertEqual((left['camera'], right['camera']), (0, 1))
    self.assertEqual((left['image'], right['image']), ('left_1.pgm', 'right_1.pgm'))

    # Orientation: the attitude of the INS composed with the 15 degree pitch of the camera mount in the platform model.
    # The pitch is the INS pitch plus 15 degrees, but the roll is not that of the INS: the platform model multiplies the
    # rotation matrices, which shifts roll and heading by a fraction of a degree (here 0.16 degrees of roll)
    roll, pitch, heading = camera_attitude(ROLL, PITCH, HEADING, 0.0, 15.0, 0.0)
    self.assertAlmostEqual(pitch, PITCH + 15.0, delta=0.05)
    for r in (left, right):
      self.assertAlmostEqual(r['pitch'], pitch, delta=0.005)
      self.assertAlmostEqual(r['roll'], roll, delta=0.005)
      self.assertAlmostEqual(r['heading'] % 360.0, heading % 360.0, delta=0.005)
      self.assertEqual(r['heave'], 0.0)

    # Position: the lever arm puts the left camera 0.14 m to port and the right one 0.06 m to starboard of the INS
    # when heading north, so 0.2 m apart in longitude, with the same latitude
    meters_per_degree = 111320.0 * math.cos(math.radians(LAT))
    self.assertAlmostEqual((right['lon'] - left['lon']) * meters_per_degree, 0.2, delta=0.01)
    self.assertAlmostEqual(left['lat'], right['lat'], places=7)
    self.assertAlmostEqual((left['lon'] - LON) * meters_per_degree, -0.14, delta=0.01)
    self.assertAlmostEqual((right['lon'] - LON) * meters_per_degree, 0.06, delta=0.01)

  def testRightCameraOnly(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--use-right-camera')
    rows = self.poses(result.poses_text)
    self.assertEqual([r['camera'] for r in rows], [1, 1])
    self.assertEqual([r['image'] for r in rows], ['right_1.pgm', 'right_2.pgm'])

  def testFieldOfView(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    for r in self.poses(result.poses_text):
      self.assertAlmostEqual(r['fovx'], 90.0, places=2)
      self.assertAlmostEqual(r['fovy'], math.degrees(2.0 * math.atan(0.5)), places=2)

  def testPosesFile(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--poses-file=poses.txt')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(result.stdout, '')
    with open(os.path.join(self.dir, 'poses.txt')) as f:
      rows = self.poses(f.read())
    self.assertEqual(len(rows), 2)

  def testNoPosesFileWritesNoPoses(self):
    result = self.run_raw('--input=imagelist.mb-2')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(result.stdout, '')
    self.assertNotIn('## Camera poses', result.stderr)
    self.assertIn('Poses (no --poses-file, none written): 2', result.stderr)
    self.assertIn('[command]', result.stderr)
    self.assertNotIn('[pose]', result.stderr)
    self.assertFalse([name for name in os.listdir(self.dir) if name.startswith('poses')])

  def testVerboseLogsEachPoseAtDebug(self):
    for option in ('--verbose', '-V'):
      result = self.run_raw('--input=imagelist.mb-2', option)
      self.assertEqual(result.returncode, 0, result.stderr)
      self.assertEqual(result.stdout, '')
      logged = [line for line in result.stderr.splitlines() if 'DEBUG' in line and '[pose]' in line]
      self.assertEqual(len(logged), 2, option)
      rows = self.poses(' '.join(line.split('[pose]', 1)[1] for line in logged[:1]))
      self.assertEqual(len(rows), 1)
      self.assertEqual(rows[0]['image'], 'left_1.pgm')

  def testVerboseLogsTheImagesLeftOut(self):
    result = self.run_raw('--input=imagelist.mb-2', '--stride=2', '--verbose')
    self.assertIn('[skip] left out by --stride:', result.stderr)
    result = self.run_raw('--input=imagelist.mb-2', '--stride=2')
    self.assertNotIn('[skip]', result.stderr)

  def testShortOptionsAreTheLongOnes(self):
    result = self.run_raw('-H')
    self.assertEqual(result.returncode, 0)
    self.assertIn('usage: mbphoto2tiles', result.stderr)
    self.assertIn('--verbose | -V', result.stderr)
    self.assertIn('--help | -H', result.stderr)
    self.assertEqual(self.run_raw('-h').stderr, result.stderr)

  def testImageOutsideTheNavigation(self):
    # the second pair is 5 s later; shorten the navigation so that it ends before it
    write(os.path.join(self.dir, 'navigation.fnv'), ''.join(NAVIGATION.splitlines(True)[:1]) +
          '2018 09 25 15 55 31.000000 %.6f %.10f %.10f 0.000 0.500 837.0000 -2.160 7.730 0.0000\n' % (EPOCH + 1.0, LON, LAT))
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 1)
    self.assertIn('Images without navigation:        1', result.stderr)

  def meters(self, corner, origin):
    """The east, north and down offsets in meters of a (lon, lat, depth) from another."""
    phi = math.radians(origin[1])
    per_degree_lon = 111412.84 * math.cos(phi) - 93.5 * math.cos(3.0 * phi)
    per_degree_lat = 111132.92 - 559.82 * math.cos(2.0 * phi) + 1.175 * math.cos(4.0 * phi)
    return ((corner[0] - origin[0]) * per_degree_lon,
            (corner[1] - origin[1]) * per_degree_lat,
            corner[2] - origin[2])

  def checkImagePlane(self, row, range_expected):
    """The corners are a rectangle of the size that the field of view and the range give, perpendicular to the
    optical axis, whose center is the range from the camera."""
    camera = (row['lon'], row['lat'], row['depth'])
    ul, ur, lr, ll = (self.meters(c, camera) for c in row['corners'])
    sub = lambda a, b: tuple(x - y for x, y in zip(a, b))
    length = lambda a: math.sqrt(sum(x * x for x in a))
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    width = length(sub(ur, ul))
    height = length(sub(ll, ul))
    self.assertAlmostEqual(width, 2.0 * range_expected * math.tan(math.radians(0.5 * row['fovx'])), delta=0.02)
    self.assertAlmostEqual(height, 2.0 * range_expected * math.tan(math.radians(0.5 * row['fovy'])), delta=0.02)
    self.assertAlmostEqual(length(sub(lr, ll)), width, delta=0.02)
    self.assertAlmostEqual(length(sub(lr, ur)), height, delta=0.02)
    self.assertAlmostEqual(dot(sub(ur, ul), sub(ll, ul)) / (width * height), 0.0, delta=0.002)
    center = tuple(sum(c[i] for c in (ul, ur, lr, ll)) / 4.0 for i in range(3))
    self.assertAlmostEqual(length(center), range_expected, delta=0.02)
    return center

  def testFixedStandoffIsTheDefault(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras')
    for r in self.poses(result.poses_text):
      self.assertEqual(r['source'], 'f')
      self.assertAlmostEqual(r['range'], 3.0, places=3)
      self.checkImagePlane(r, 3.0)

  def testFixedStandoff(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--standoff=5.5')
    for r in self.poses(result.poses_text):
      self.assertEqual(r['source'], 'f')
      self.assertAlmostEqual(r['range'], 5.5, places=3)
      self.checkImagePlane(r, 5.5)

  def testBadStandoff(self):
    for value in ('0', '-2', 'many'):
      result = self.run_cmd('--input=imagelist.mb-2', '--standoff=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a distance in meters', result.stderr)

  def testOffsetDrawsThePlaneCloserToTheCamera(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--standoff=3', '--offset=0.5')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.poses_text)
    self.assertTrue(rows)
    for r in rows:
      # the range written is that of the seafloor; the plane is 0.5 m nearer, with the size the field of view gives there
      self.assertAlmostEqual(r['range'], 3.0, places=3)
      self.assertEqual(r['source'], 'f')
      self.checkImagePlane(r, 2.5)

  def testNoOffsetIsTheDefault(self):
    plain = self.run_cmd('--input=imagelist.mb-2', '--standoff=3')
    zero = self.run_cmd('--input=imagelist.mb-2', '--standoff=3', '--offset=0')
    self.assertEqual(plain.poses_text.replace('--offset=0', ''), zero.poses_text.replace('--offset=0', ''))
    for r in self.poses(zero.poses_text):
      self.checkImagePlane(r, 3.0)

  def testOffsetReachingTheCameraLeavesNoPlane(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--standoff=3', '--offset=3', '--glb=none.glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    for r in self.poses(result.poses_text):
      self.assertEqual(r['source'], 'n')
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'none.glb')))

  def testOffsetSelectsWhatTheGlbHolds(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--standoff=3', '--offset=1', '--glb=near.glb', '--local-frame')
    self.assertEqual(result.returncode, 0, result.stderr)
    plain = self.run_cmd('--input=imagelist.mb-2', '--standoff=3', '--glb=far.glb', '--local-frame')
    self.assertEqual(plain.returncode, 0, plain.stderr)
    widths = {}
    for name in ('near', 'far'):
      document, binary = read_glb(os.path.join(self.dir, name + '.glb'))
      p = accessor_values(document, binary, document['meshes'][0]['primitives'][0]['attributes']['POSITION'])
      widths[name] = math.sqrt(sum((a - b) ** 2 for a, b in zip(p[0], p[1])))
    # 6 m wide at 3 m, 4 m wide at 2 m
    self.assertAlmostEqual(widths['far'], 6.0, delta=0.02)
    self.assertAlmostEqual(widths['near'], 4.0, delta=0.02)

  def testBadOffset(self):
    for value in ('-1', 'near', '1m', 'nan'):
      result = self.run_cmd('--input=imagelist.mb-2', '--offset=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a distance in meters of zero or more', result.stderr)

  def testNoRangeWithoutAnImageSize(self):
    for name in ('left_1.pgm', 'left_2.pgm'):
      os.remove(os.path.join(self.dir, name))
    result = self.run_cmd('--input=imagelist.mb-2')
    for r in self.poses(result.poses_text):
      self.assertEqual(r['source'], 'n')
      self.assertEqual(r['range'], 0.0)
      self.assertEqual(r['fovx'], 0.0)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testTopographyGridSetsTheRange(self):
    # a flat seafloor 840 m deep: the optical axis meets it where the center of the image plane is
    grid = os.path.join(self.dir, 'flat.grd')
    made = subprocess.run(['gmt', 'grdmath', '-R-122.31/-122.30/36.38/36.40', '-I0.0005', '-840', '=', grid],
                          capture_output=True, text=True, cwd=self.dir)
    self.assertEqual(made.returncode, 0, made.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras', '--topography-grid=flat.grd', '--standoff=3.0')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.poses_text)
    self.assertEqual(len(rows), 4)
    for r in rows:
      self.assertEqual(r['source'], 'g')
      center = self.checkImagePlane(r, r['range'])
      # the camera is about 2.8 m above the seafloor and pitched 22.7 degrees, so the range is longer than the altitude
      altitude = 840.0 - r['depth']
      self.assertGreater(r['range'], altitude)
      self.assertLess(r['range'], altitude / math.cos(math.radians(40.0)))
      self.assertNotAlmostEqual(r['range'], 3.0, places=2)
      # the center of the plane is on the seafloor
      self.assertAlmostEqual(r['depth'] + center[2], 840.0, delta=0.02)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testTopographyGridThatTheAxisMissesUsesTheStandoff(self):
    # a grid far from the survey: the axis does not meet it, so the fixed standoff is used
    grid = os.path.join(self.dir, 'elsewhere.grd')
    made = subprocess.run(['gmt', 'grdmath', '-R-100.01/-100.00/10.00/10.01', '-I0.0005', '-840', '=', grid],
                          capture_output=True, text=True, cwd=self.dir)
    self.assertEqual(made.returncode, 0, made.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=elsewhere.grd', '--standoff=4.0')
    self.assertEqual(result.returncode, 0, result.stderr)
    for r in self.poses(result.poses_text):
      self.assertEqual(r['source'], 'f')
      self.assertAlmostEqual(r['range'], 4.0, places=3)

  def testMissingTopographyGridFile(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=nothing.grd')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('MBIO Error loading topography grid', result.stderr)

  def glbImages(self, document, binary):
    sizes = []
    for image in document['images']:
      view = document['bufferViews'][image['bufferView']]
      start = view.get('byteOffset', 0)
      sizes.append(jpeg_size(binary[start:start + view['byteLength']]))
      self.assertEqual(image['mimeType'], 'image/jpeg')
    return sizes

  def testGlbPlanesMatchThePoses(self):
    # in the local frame (x east, y up, z south) a corner is where the pose output puts it
    origin = (LON, LAT, -842.845)
    glb = os.path.join(self.dir, 'images.glb')
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras', '--glb=images.glb', '--local-frame',
                          '--geoorigin=%.6f,%.6f,%.3f' % origin)
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('Planes in the GLB:                4', result.stderr)
    rows = self.poses(result.poses_text)
    document, binary = read_glb(glb)
    self.assertEqual(document['asset']['version'], '2.0')
    self.assertIn('KHR_materials_unlit', document['extensionsUsed'])
    primitives = document['meshes'][0]['primitives']
    self.assertEqual(len(primitives), 4)
    self.assertEqual(len(document['materials']), 4)
    self.assertEqual(len(document['textures']), 4)
    self.assertEqual(self.glbImages(document, binary), [(200, 100)] * 4)
    extras = document['asset']['extras']['MB-System']
    self.assertEqual(extras['georeference']['vertexCoordinates'], 'localEastUpSouth')
    self.assertEqual(extras['content']['planes'], 4)
    for primitive, row in zip(primitives, rows):
      positions = accessor_values(document, binary, primitive['attributes']['POSITION'])
      self.assertEqual(len(positions), 4)
      accessor = document['accessors'][primitive['attributes']['POSITION']]
      for axis in range(3):
        self.assertAlmostEqual(accessor['min'][axis], min(p[axis] for p in positions), places=4)
        self.assertAlmostEqual(accessor['max'][axis], max(p[axis] for p in positions), places=4)
      for (x, y, z), corner in zip(positions, row['corners']):
        east, north, down = self.meters(corner, (origin[0], origin[1], -origin[2]))
        self.assertAlmostEqual(x, east, delta=0.02)
        self.assertAlmostEqual(y, -down, delta=0.02)
        self.assertAlmostEqual(z, -north, delta=0.02)
      uvs = accessor_values(document, binary, primitive['attributes']['TEXCOORD_0'])
      self.assertEqual(uvs, [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)])
      self.assertEqual([i[0] for i in accessor_values(document, binary, primitive['indices'])], [0, 2, 1, 0, 3, 2])

  def testGlbInEcefHasTheSamePlanes(self):
    # the default frame is ECEF minus the GeoOrigin: a rotation of the local frame, so edge lengths are the same
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=ecef.glb', '--geoorigin=%.6f,%.6f,%.3f' % (LON, LAT, -842.845))
    self.assertEqual(result.returncode, 0, result.stderr)
    self.run_cmd('--input=imagelist.mb-2', '--glb=local.glb', '--local-frame', '--geoorigin=%.6f,%.6f,%.3f' % (LON, LAT, -842.845))
    length = lambda a, b: math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))
    planes = {}
    for name in ('ecef', 'local'):
      document, binary = read_glb(os.path.join(self.dir, name + '.glb'))
      planes[name] = accessor_values(document, binary, document['meshes'][0]['primitives'][0]['attributes']['POSITION'])
      if name == 'ecef':
        self.assertEqual(document['asset']['extras']['MB-System']['georeference']['vertexCoordinates'], 'relativeToCenter')
        self.assertEqual(len(document['asset']['extras']['MB-System']['georeference']['center']), 3)
    for i in range(4):
      self.assertAlmostEqual(length(planes['ecef'][i], planes['ecef'][(i + 1) % 4]), length(planes['local'][i], planes['local'][(i + 1) % 4]), delta=0.001)
    # the plane is a few meters from the GeoOrigin, which is at the center of the survey, so the vertices are small numbers
    self.assertLess(max(abs(c) for p in planes['ecef'] for c in p), 100.0)
    # a corner of 6 x 3 m, the plane that a 3 m standoff and the field of view give
    self.assertAlmostEqual(length(planes['ecef'][0], planes['ecef'][1]), 6.0, delta=0.02)
    self.assertAlmostEqual(length(planes['ecef'][0], planes['ecef'][3]), 3.0, delta=0.02)

  def testGlbDefaultGeoOriginIsTheCenterOfThePlanes(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=images.glb', '--local-frame')
    self.assertEqual(result.returncode, 0, result.stderr)
    document, binary = read_glb(os.path.join(self.dir, 'images.glb'))
    positions = [p for primitive in document['meshes'][0]['primitives'] for p in accessor_values(document, binary, primitive['attributes']['POSITION'])]
    for axis in range(3):
      self.assertAlmostEqual(sum(p[axis] for p in positions) / len(positions), 0.0, delta=0.05)
    self.assertIn('GeoOrigin', result.stderr)

  def testTextureSize(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=small.glb', '--texture-size=64')
    self.assertEqual(result.returncode, 0, result.stderr)
    document, binary = read_glb(os.path.join(self.dir, 'small.glb'))
    self.assertEqual(self.glbImages(document, binary), [(64, 32)] * 2)

  def testPlaneWithoutAReadableImageIsLeftOut(self):
    # the imagelist reader lists only images that exist, so the file is there but is not an image
    write(os.path.join(self.dir, 'right_1.pgm'), 'this is not an image\n')
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras', '--glb=images.glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 4)
    self.assertIn('Planes in the GLB:                3', result.stderr)
    self.assertIn('Planes left out, image not read:  1', result.stderr)
    document, binary = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 3)

  def testNoGlbWithoutPlanes(self):
    for name in ('left_1.pgm', 'left_2.pgm'):
      os.remove(os.path.join(self.dir, name))
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=images.glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'images.glb')))

  def testBadGlbOptions(self):
    for option, message in (('--texture-size=0', 'number of pixels'), ('--jpeg-quality=101', 'percent from 1 to 100'),
                            ('--jpeg-quality=0', 'percent from 1 to 100'), ('--geoorigin=here', 'longitude,latitude,height'),
                            ('--geoorigin=-122.3,95.0,0', 'longitude,latitude,height')):
      result = self.run_cmd('--input=imagelist.mb-2', '--glb=images.glb', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn(message, result.stderr)

  def testUnwritableGlb(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=no_such_directory/images.glb')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to write GLB file', result.stderr)

  def testBadLift(self):
    for value in ('-5', 'high', '12m', ''):
      result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=tiles', '--lift=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a number of meters, zero or more', result.stderr)

  def testLiftValueAsASeparateWordIsRefused(self):
    # an optional value is taken only if it is attached with an equals sign; "--lift 900" would leave 900 to be ignored
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=tiles', '--lift', '900')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unexpected argument: 900', result.stderr)
    self.assertIn('equals sign', result.stderr)

  def testStrayArgumentIsRefused(self):
    result = self.run_cmd('--input=imagelist.mb-2', 'imagelist2.mb-2')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unexpected argument: imagelist2.mb-2', result.stderr)

  # --- the GLB, and the images that it holds ---

  def spread(self, count, step_seconds=5.0, speed=0.6):
    """A survey of count images, one every step_seconds, with the vehicle moving east at speed m/s: the images are 3 m apart
    at the defaults, with planes 6 m wide at the default standoff of 3 m."""
    meters_per_degree = 111412.84 * math.cos(math.radians(LAT)) - 93.5 * math.cos(3.0 * math.radians(LAT))
    t0, t1 = EPOCH - 20.0, EPOCH + step_seconds * count + 20.0
    lines = ''.join(
        '2018 09 25 15 55 %09.6f %.6f %.10f %.10f %.3f %.3f %.4f %.3f %.3f 0.0000\n'
        % (t - 1537890900.0, t, LON + (t - EPOCH) * speed / meters_per_degree, LAT, 90.0, speed * 3.6, DEPTH, ROLL, PITCH)
        for t in (t0, t1))
    write(os.path.join(self.dir, 'navigation.fnv'), lines)
    rows = IMAGELIST.split('##\n')[0] + '##\n'
    rows = '##\n'.join(IMAGELIST.split('##\n')[:-1]) + '##\n'
    for n in range(count):
      write_image(os.path.join(self.dir, 'left_s%d.pgm' % n))
      write_image(os.path.join(self.dir, 'right_s%d.pgm' % n))
      rows += 'left_s%d.pgm\t\tright_s%d.pgm\t\t%.6f\t%.6f\t0.0\t0.0\t0.0\t0.0\n' % (n, n, EPOCH + step_seconds * n, EPOCH + step_seconds * n)
    write(os.path.join(self.dir, 'imagelist.mb-2'), rows)

  def nodes(self, node, depth=0):
    """Every node of the tree below a node, with its depth."""
    yield node, depth
    for child in node.get('children', []):
      yield from self.nodes(child, depth + 1)

  def level(self, node):
    """The level of a tile, from its uri L<level>/tile_I_J.glb."""
    return int(node['content']['uri'].split('/')[0][1:])

  def testGlbIsWrittenByDefault(self):
    # images.glb in the current directory, where the survey page of mbmesh finds it as a GLB beneath the survey directory,
    # in the frame of the GLBs of mbmesh (ECEF minus the GeoOrigin) with the left images
    result = self.run_cmd('--input=imagelist.mb-2', '--geoorigin=%.6f,%.6f,%.3f' % (LON, LAT, -842.845))
    self.assertEqual(result.returncode, 0, result.stderr)
    document, binary = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 2)
    georeference = document['asset']['extras']['MB-System']['georeference']
    self.assertEqual(georeference['vertexCoordinates'], 'relativeToCenter')
    self.assertEqual(georeference['crs'], 'EPSG:4978')
    # the keys that mbmesh reads from the GLB to place it with the others
    self.assertEqual(len(georeference['center']), 3)
    self.assertEqual(georeference['geodeticCenter']['height'], -842.845)
    self.assertEqual(set(georeference['extent']), {'west', 'east', 'south', 'north'})
    self.assertIn('Planes in the GLB:                2', result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 2)

  def testNoGlbWritesNone(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'images.glb')))
    self.assertNotIn('Planes in the GLB', result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 2)

  def testGlbAndNoGlbTogether(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=images2.glb', '--no-glb')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--glb and --no-glb together', result.stderr)

  def testGlbNamedByTheUserReplacesTheDefault(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--glb=mine.glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertTrue(os.path.exists(os.path.join(self.dir, 'mine.glb')))
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'images.glb')))

  def testStartLeavesOutEarlierImages(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--start=2018/09/25/15/55/33')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.poses_text)
    self.assertEqual([r['image'] for r in rows], ['left_2.pgm'])
    self.assertIn('Images outside --start and --end: 2', result.stderr)   # both images of the first pair

  def testEndLeavesOutLaterImages(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--end=2018/09/25/15/55/33')
    self.assertEqual([r['image'] for r in self.poses(result.poses_text)], ['left_1.pgm'])
    self.assertIn('Images outside --start and --end: 2', result.stderr)

  def testStartAndEndAreInclusiveAndSecondsMayBeFractional(self):
    # a time range that has both pairs, to the microsecond at the ends
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--use-both-cameras',
                          '--start=2018/09/25/15/55/30.000000', '--end=2018/09/25/15/55/35.000000')
    self.assertEqual(len(self.poses(result.poses_text)), 4)
    self.assertIn('Images outside --start and --end: 0', result.stderr)
    # starting a microsecond after the first pair leaves it out
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--start=2018/09/25/15/55/30.000001')
    self.assertEqual([r['image'] for r in self.poses(result.poses_text)], ['left_2.pgm'])

  def testStartAndEndSelectWhatTheGlbHolds(self):
    self.spread(8)   # images at 5 s intervals from 15:55:30
    result = self.run_cmd('--input=imagelist.mb-2', '--start=2018/09/25/15/55/40', '--end=2018/09/25/15/55/50')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 3)   # 40, 45 and 50 seconds
    document, _ = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 3)

  def testNothingInTheTimeRange(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--start=2019/01/01/00/00/00')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(self.poses(result.poses_text), [])
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'images.glb')))
    self.assertIn('Images outside --start and --end: 4', result.stderr)

  def testBadTimes(self):
    for option in ('--start=yesterday', '--start=2018/09/25', '--start=2018/09/25/15/55', '--end=2018/13/01/00/00/00',
                   '--end=2018/09/25/24/00/00', '--end=2018/09/25/15/55/60', '--start=2018/09/25/15/55/30/extra',
                   '--start=1900/01/01/00/00/00'):
      result = self.run_cmd('--input=imagelist.mb-2', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn('is not a time, yyyy/mm/dd/hh/mm/ss.ssssss', result.stderr, option)

  def testStartAfterEnd(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--start=2018/09/25/15/55/35', '--end=2018/09/25/15/55/30')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--start is after --end', result.stderr)

  def testStrideKeepsEveryNthImageStartingWithTheFirst(self):
    self.spread(10)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--stride=3')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual([r['image'] for r in self.poses(result.poses_text)], ['left_s0.pgm', 'left_s3.pgm', 'left_s6.pgm', 'left_s9.pgm'])
    self.assertIn('Images left out by --stride=3:     12', result.stderr)   # six pairs, both images of each
    # a stride of one is no stride, and it is the default
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--stride=1')
    self.assertEqual(len(self.poses(result.poses_text)), 10)
    self.assertNotIn('Images left out by --stride', result.stderr)

  def testStrideKeepsWholePairsAndCountsAfterTheTimeRange(self):
    self.spread(10)   # at 5 s intervals from 15:55:30
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--use-both-cameras', '--stride=3', '--start=2018/09/25/15/55/40')
    self.assertEqual(result.returncode, 0, result.stderr)
    images = sorted(r['image'] for r in self.poses(result.poses_text))
    self.assertEqual(images, ['left_s2.pgm', 'left_s5.pgm', 'left_s8.pgm', 'right_s2.pgm', 'right_s5.pgm', 'right_s8.pgm'])

  def testStrideSelectsWhatTheGlbHolds(self):
    self.spread(10)
    result = self.run_cmd('--input=imagelist.mb-2', '--stride=2')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(len(self.poses(result.poses_text)), 5)
    document, _ = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 5)

  def testBadStride(self):
    for value in ('0', '-2', 'many', '2.5', '', '10x'):
      result = self.run_cmd('--input=imagelist.mb-2', '--stride=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a whole number of one or more', result.stderr, value)

  # the images of spread() are 3 m apart, with planes 6 m wide: --max-overlap=f keeps an image that is (1 - f) * 6 m from the kept ones

  def testMaxOverlapKeepsTheImagesThatAreFarEnoughApart(self):
    self.spread(10)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--max-overlap=0.4')   # 3.6 m: every second image
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual([r['image'] for r in self.poses(result.poses_text)], ['left_s0.pgm', 'left_s2.pgm', 'left_s4.pgm', 'left_s6.pgm', 'left_s8.pgm'])
    self.assertIn('Images left out by --max-overlap=0.4: 5', result.stderr)   # the left image of five pairs
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--max-overlap=0.6')   # 2.4 m: all of them
    self.assertEqual(len(self.poses(result.poses_text)), 10)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--max-overlap=0.1')   # 5.4 m: every second
    self.assertEqual(len(self.poses(result.poses_text)), 5)

  def testMaxOverlapKeepsWholePairs(self):
    self.spread(10)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--use-both-cameras', '--max-overlap=0.4')
    self.assertEqual(result.returncode, 0, result.stderr)
    images = sorted(r['image'] for r in self.poses(result.poses_text))
    self.assertEqual(images, sorted(['left_s%d.pgm' % n for n in (0, 2, 4, 6, 8)] + ['right_s%d.pgm' % n for n in (0, 2, 4, 6, 8)]))
    self.assertIn('Images left out by --max-overlap=0.4: 10', result.stderr)   # both images of five pairs

  def testMaxOverlapAndStrideTogether(self):
    self.spread(10)
    # every second image first, 6 m apart, which all clear 3.6 m
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--stride=2', '--max-overlap=0.4')
    self.assertEqual(len(self.poses(result.poses_text)), 5)
    # every third, 9 m apart, with the planes 6 m wide that cannot overlap
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--stride=3', '--max-overlap=0')
    self.assertEqual(len(self.poses(result.poses_text)), 4)

  def testMaxOverlapSelectsWhatTheGlbHolds(self):
    self.spread(10)
    result = self.run_cmd('--input=imagelist.mb-2', '--max-overlap=0.4')
    self.assertEqual(result.returncode, 0, result.stderr)
    document, _ = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 5)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testMaxOverlapThinsThePlanesButNotTheSurface(self):
    self.spread(10)
    grid = self.makeGrid('flat.grd', '-840')
    # without --max-overlap, and with --stride=2, which thins every product, for the control
    all_planes, _ = self.surface(grid, '--surface-tile-size=2', directory='all')
    _, thinned_by_stride = self.surface(grid, '--surface-tile-size=2', '--stride=2', directory='stride')
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN, '--max-overlap=0.4',
                          '--surface-tileset=thin', '--surface-tile-size=2', '--surface-vertices=9', '--surface-texture-size=0', '--no-draco')
    self.assertEqual(result.returncode, 0, result.stderr)
    # the GLB holds the five planes that --max-overlap keeps, and so do the poses
    document, _ = read_glb(os.path.join(self.dir, 'images.glb'))
    self.assertEqual(len(document['meshes'][0]['primitives']), 5)
    self.assertEqual(len(self.poses(result.poses_text)), 5)
    self.assertIn('Images not shown, --max-overlap=0.4 (used for the surface): 5', result.stderr)
    # the surface covers all ten, as it does without --max-overlap, and more than that of the five that --stride=2 leaves
    _, thin_tiles = self.surfaceTiles('thin')
    _, all_tiles = self.surfaceTiles('all')
    self.assertEqual(len(thin_tiles), len(all_tiles))
    with open(os.path.join(self.dir, 'stride', 'tileset.json')) as f:
      stride_tiles = [n for n, _ in self.nodes(json.load(f)['root']) if 'content' in n and self.level(n) == 0]
    self.assertGreater(len(thin_tiles), len(stride_tiles))

  def testBadMaxOverlap(self):
    for value in ('-0.1', '1.5', 'half', '', '0.5x', 'nan'):
      result = self.run_cmd('--input=imagelist.mb-2', '--max-overlap=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a fraction from 0 to 1', result.stderr, value)

  # The seafloor surface tileset: tiles that are meshes of the topography grid
  ORIGIN = (LON, LAT, -842.845)

  def makeGrid(self, name, expression, region='-R-122.31/-122.30/36.38/36.40', increment='-I0.0005'):
    """A topography grid made by gmt grdmath from an expression such as -840 (a flat seafloor 840 m deep)."""
    grid = os.path.join(self.dir, name)
    made = subprocess.run(['gmt', 'grdmath', region, increment] + expression.split() + ['=', grid], capture_output=True, text=True, cwd=self.dir)
    self.assertEqual(made.returncode, 0, made.stderr)
    return grid

  def surface(self, grid, *args, directory='surface'):
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=' + directory, '--surface-tile-size=8', '--surface-vertices=9', '--no-glb', '--no-draco',
                          '--surface-texture-size=0', *args)
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, directory, 'tileset.json')) as f:
      return json.load(f), result

  def surfaceTile(self, node, directory='surface'):
    """The positions, normals, texture coordinates and triangles of the tile of a node."""
    document, binary = read_glb(os.path.join(self.dir, directory, node['content']['uri']))
    attributes = document['meshes'][0]['primitives'][0]['attributes']
    return {'document': document,
            'position': accessor_values(document, binary, attributes['POSITION']),
            'normal': accessor_values(document, binary, attributes['NORMAL']),
            'texcoord': accessor_values(document, binary, attributes['TEXCOORD_0']),
            'index': [i[0] for i in accessor_values(document, binary, document['meshes'][0]['primitives'][0]['indices'])]}

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesetStructure(self):
    tileset, result = self.surface(self.makeGrid('flat.grd', '-840'))
    self.assertEqual(tileset['asset']['version'], '1.1')
    root = tileset['root']
    self.assertEqual(root['refine'], 'REPLACE')
    self.assertEqual(len(root['transform']), 16)
    surface = tileset['extras']['surface']
    self.assertEqual(surface['role'], 'surface')
    self.assertEqual(surface['source'], 'grid')
    self.assertEqual(surface['verticesPerEdge'], 9)
    self.assertEqual(surface['tileSizeMeters'], 8)
    self.assertEqual(surface['vertexSpacingMeters'][:3], [1.0, 2.0, 4.0])
    nodes = list(self.nodes(root))
    with_content = [n for n, _ in nodes if 'content' in n]
    self.assertEqual(len(with_content), surface['tiles'])
    self.assertEqual(surface['levels'], max(self.level(n) for n in with_content) + 1)
    for node, _ in nodes:
      if 'content' in node:
        self.assertTrue(os.path.isfile(os.path.join(self.dir, 'surface', node['content']['uri'])), node['content']['uri'])
        # the finest level has no error; a parent has more than its children, the spacing of the vertices at the coarse levels
        if self.level(node) == 0:
          self.assertEqual(node['geometricError'], 0.0)
        else:
          self.assertGreaterEqual(node['geometricError'], surface['vertexSpacingMeters'][self.level(node)])
      for child in node.get('children', []):
        self.assertGreater(node['geometricError'], child['geometricError'])
    self.assertIn('Tiles in the surface tileset:     %d' % surface['tiles'], result.stderr)
    self.assertIn('Surface tileset of %d tiles' % surface['tiles'], result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesAreMeshesOfAFlatGrid(self):
    tileset, _ = self.surface(self.makeGrid('flat.grd', '-840'))
    tiles = [n for n, _ in self.nodes(tileset['root']) if 'content' in n and self.level(n) == 0]
    self.assertGreater(len(tiles), 1)
    up = -840.0 - self.ORIGIN[2]   # the height of the seafloor above the GeoOrigin
    for node in tiles:
      tile = self.surfaceTile(node)
      document = tile['document']
      material = document['materials'][0]['pbrMetallicRoughness']
      self.assertEqual(material['baseColorFactor'], [0.75, 0.75, 0.75, 1.0])
      self.assertNotIn('KHR_materials_unlit', document.get('extensionsUsed', []))
      count = len(tile['position'])
      self.assertEqual(count, 81)    # nine vertices on a side, all on the grid
      self.assertEqual(len(tile['index']), 3 * 2 * 8 * 8)
      for (x, y, z), (nx, ny, nz), (u, v) in zip(tile['position'], tile['normal'], tile['texcoord']):
        self.assertAlmostEqual(y, up, delta=0.01)
        self.assertAlmostEqual(math.sqrt(nx * nx + ny * ny + nz * nz), 1.0, places=5)
        self.assertAlmostEqual(ny, 1.0, places=4)
        self.assertTrue(0.0 <= u <= 1.0 and 0.0 <= v <= 1.0)
      self.assertLess(max(tile['index']), count)
      # a tile is eight meters across, with the vertices every meter, on the lattice from the GeoOrigin
      xs = sorted(set(round(p[0]) for p in tile['position']))
      self.assertEqual(len(xs), 9)
      self.assertEqual(xs[-1] - xs[0], 8)
      self.assertEqual(xs[0] % 8, 0)
      for p in tile['position']:
        self.assertAlmostEqual(p[0], round(p[0]), delta=0.01)
        self.assertAlmostEqual(p[2], round(p[2]), delta=0.01)
      # the triangles face up in the frame of the glTF (counterclockwise as seen from above)
      for t in range(0, len(tile['index']), 3):
        a, b, c = (tile['position'][tile['index'][t + k]] for k in range(3))
        ab = tuple(b[k] - a[k] for k in range(3))
        ac = tuple(c[k] - a[k] for k in range(3))
        self.assertGreater(ab[2] * ac[0] - ab[0] * ac[2], 0.0)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceFollowsATiltedGrid(self):
    # a seafloor 840 m deep at the latitude of the survey that rises to the north by 20000 m per degree of latitude: a slope of 0.18
    grid = self.makeGrid('tilted.grd', 'Y %.4f SUB 20000 MUL -840 ADD' % LAT, region='-R-122.3050/-122.3030/36.3910/36.3940', increment='-I0.000001')
    tileset, _ = self.surface(grid)
    slope = 20000.0 / 110966.0
    nodes = [n for n, _ in self.nodes(tileset['root']) if 'content' in n and self.level(n) == 0]
    self.assertGreater(len(nodes), 1)
    # gmt grdmath computes Y in single precision, so the grid steps about 0.4 m in latitude, 0.08 m in height: the vertices follow it to within a few
    # centimeters one by one, and the mean of the differences, the slope and the mean normal are much closer
    heights, normals = [], []
    for node in nodes:
      tile = self.surfaceTile(node)
      for (x, y, z), (nx, ny, nz) in zip(tile['position'], tile['normal']):
        north = -z
        heights.append((north, y - (-840.0 - self.ORIGIN[2] + slope * north)))
        normals.append((nx, ny, nz))
        self.assertAlmostEqual(y, -840.0 - self.ORIGIN[2] + slope * north, delta=0.06)
        # the normal of a surface that rises to the north leans to the south, which is +Z in the frame of the glTF
        self.assertAlmostEqual(nx, 0.0, delta=0.08)
        self.assertAlmostEqual(nz, slope / math.sqrt(1.0 + slope * slope), delta=0.08)
        self.assertAlmostEqual(math.sqrt(nx * nx + ny * ny + nz * nz), 1.0, places=5)
    count = len(heights)
    self.assertAlmostEqual(sum(h for _, h in heights) / count, 0.0, delta=0.01)
    mean_north = sum(n for n, _ in heights) / count
    fitted = sum((n - mean_north) * h for n, h in heights) / sum((n - mean_north) ** 2 for n, _ in heights)
    self.assertAlmostEqual(fitted, 0.0, delta=0.01)
    self.assertAlmostEqual(sum(v[2] for v in normals) / count, slope / math.sqrt(1.0 + slope * slope), delta=0.01)
    self.assertAlmostEqual(sum(v[1] for v in normals) / count, 1.0 / math.sqrt(1.0 + slope * slope), delta=0.01)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceNeighborsShareTheirEdge(self):
    grid = self.makeGrid('tilted.grd', 'Y %.4f SUB 20000 MUL -840 ADD X %.4f SUB 5000 MUL ADD' % (LAT, LON),
                         region='-R-122.3050/-122.3030/36.3910/36.3940', increment='-I0.000001')
    tileset, _ = self.surface(grid)
    cells = {}
    for node, _ in self.nodes(tileset['root']):
      if 'content' in node and self.level(node) == 0:
        i, j = (int(v) for v in node['content']['uri'].split('tile_')[1][:-4].split('_'))
        cells[(i, j)] = node
    pairs = [(a, b) for a in cells for b in cells if b == (a[0] + 1, a[1])]
    self.assertTrue(pairs, sorted(cells))
    for a, b in pairs:
      left, right = self.surfaceTile(cells[a]), self.surfaceTile(cells[b])
      east = 8.0 * (a[0] + 1)
      edge = lambda tile: sorted((p, n) for p, n in zip(tile['position'], tile['normal']) if abs(p[0] - east) < 0.01)
      self.assertGreater(len(edge(left)), 2)
      for (p, n), (q, m) in zip(edge(left), edge(right)):
        for k in range(3):
          self.assertAlmostEqual(p[k], q[k], delta=1e-4)
          self.assertAlmostEqual(n[k], m[k], delta=1e-4)
      self.assertEqual(len(edge(left)), len(edge(right)))

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceHasNoTilesWhereTheGridHasNoData(self):
    full, _ = self.surface(self.makeGrid('full.grd', '-840'), directory='full')
    # a grid that covers only the south of the survey area: the tiles to the north are left out, and the ones at its edge have fewer triangles
    half = self.makeGrid('half.grd', '-840', region='-R-122.31/-122.30/36.38/%.6f' % (LAT + 0.00002))
    tileset, _ = self.surface(half, directory='half')
    self.assertLess(tileset['extras']['surface']['tiles'], full['extras']['surface']['tiles'])
    counts = [len(self.surfaceTile(n, 'half')['index']) for n, _ in self.nodes(tileset['root']) if 'content' in n and self.level(n) == 0]
    self.assertTrue(all(c > 0 for c in counts))
    self.assertTrue(any(c < 3 * 2 * 8 * 8 for c in counts), counts)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceOfAGridThatDoesNotCoverThePlanes(self):
    grid = self.makeGrid('elsewhere.grd', '-840', region='-R-100.01/-100.00/10.00/10.01')
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--surface-tileset=surface', '--no-glb')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('does not cover the image planes', result.stderr)
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'surface', 'tileset.json')))

  def testSurfaceTilesetNeedsATopographyGrid(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--no-glb')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--surface-tileset needs a topography grid', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesetFrameAndLiftAreThoseGiven(self):
    grid = self.makeGrid('flat.grd', '-840')
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN, '--lift=856',
                          '--surface-tileset=surface', '--surface-tile-size=8', '--surface-vertices=9', '--no-glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, 'surface', 'tileset.json')) as f:
      surface = json.load(f)
    self.assertEqual(surface['extras']['georeference']['liftMeters'], 856.0)
    self.assertEqual(surface['extras']['georeference']['geodeticCenter']['height'], self.ORIGIN[2])

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesetLiftWithoutAValueIsDecidedFromThePlanes(self):
    grid = self.makeGrid('flat.grd', '-840')
    tileset, result = self.surface(grid, '--lift')
    # the lowest plane is about 840 m below the ellipsoid: lifted 850 m to put it 10 m above
    self.assertAlmostEqual(tileset['extras']['georeference']['liftMeters'], 850.0, delta=1.0)
    self.assertNotIn('WARN ', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesetBelowTheEllipsoidIsWarnedAboutUnlessLifted(self):
    grid = self.makeGrid('flat.grd', '-840')
    _, result = self.surface(grid)
    self.assertIn('the lowest point of the surface is', result.stderr)
    _, lifted = self.surface(grid, '--lift=856')
    self.assertNotIn('WARN ', lifted.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceDefaults(self):
    grid = self.makeGrid('flat.grd', '-840')
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=surface', '--no-glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, 'surface', 'tileset.json')) as f:
      surface = json.load(f)['extras']['surface']
    self.assertEqual(surface['tileSizeMeters'], 8)
    self.assertEqual(surface['verticesPerEdge'], 255)

  def patternImages(self):
    """The images of the survey replaced by a gradient: red is the column and green twice the row, so that a texel of a texture says which
    pixel of the image it was taken from. The image of the first pose is a gradient and that of the second, taken from the same place, is black."""
    data = bytearray()
    for y in range(100):
      for x in range(200):
        data += bytes((x, 2 * y, 128))
    with open(os.path.join(self.dir, 'left_1.pgm'), 'wb') as f:
      f.write(b'P6\n200 100\n255\n' + bytes(data))

  def seen(self, pose, east, north, height):
    """The pixel (column, row) of the image of a pose where a point at the east and north of the GeoOrigin and a height above the ellipsoid is seen: the ray from the camera to the
    point meets the plane of the pose, whose corners are those of the image in the order of its columns and rows. This uses the pose and the corners
    that the program wrote, not its projection."""
    def enu(lon, lat, height):
      phi = math.radians(self.ORIGIN[1])
      meters_lat = 111132.92 - 559.82 * math.cos(2 * phi) + 1.175 * math.cos(4 * phi)
      meters_lon = 111412.84 * math.cos(phi) - 93.5 * math.cos(3 * phi)
      return [(lon - self.ORIGIN[0]) * meters_lon, (lat - self.ORIGIN[1]) * meters_lat, height - self.ORIGIN[2]]
    camera = enu(pose['lon'], pose['lat'], -pose['depth'])
    corners = [enu(lon, lat, -depth) for lon, lat, depth in pose['corners']]
    along_u = [corners[1][i] - corners[0][i] for i in range(3)]
    along_v = [corners[3][i] - corners[0][i] for i in range(3)]
    normal = [along_u[1] * along_v[2] - along_u[2] * along_v[1], along_u[2] * along_v[0] - along_u[0] * along_v[2],
              along_u[0] * along_v[1] - along_u[1] * along_v[0]]
    ray = [[east, north, height - self.ORIGIN[2]][i] - camera[i] for i in range(3)]
    t = sum(normal[i] * (corners[0][i] - camera[i]) for i in range(3)) / sum(normal[i] * ray[i] for i in range(3))
    hit = [camera[i] + t * ray[i] - corners[0][i] for i in range(3)]
    if t <= 0.0:
      return (-1000.0, -1000.0)   # behind the camera
    return (sum(hit[i] * along_u[i] for i in range(3)) / sum(a * a for a in along_u) * 200.0,
            sum(hit[i] * along_v[i] for i in range(3)) / sum(a * a for a in along_v) * 100.0)

  def texture(self, node, directory='surface'):
    """The size and the rows of the PNG texture of a tile, and its glTF document."""
    document, binary = read_glb(os.path.join(self.dir, directory, node['content']['uri']))
    view = document['bufferViews'][document['images'][0]['bufferView']]
    start = view.get('byteOffset', 0)
    return read_png(binary[start:start + view['byteLength']]), document

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTextureIsTakenFromTheImageThatSeesTheSurface(self):
    self.patternImages()
    grid = self.makeGrid('flat.grd', '-840')
    tileset, result = self.surface(grid, '--surface-texture-size=64', '--surface-texture-format=png')
    pose = self.poses(result.poses_text)[0]
    compared, fills = 0, 0
    for node, _ in self.nodes(tileset['root']):
      if 'content' not in node or self.level(node) != 0:
        continue
      (width, height, rows), document = self.texture(node)
      self.assertEqual((width, height), (64, 64))
      self.assertIn('KHR_materials_unlit', document['extensionsUsed'])
      self.assertIn('KHR_materials_unlit', document['materials'][0]['extensions'])
      self.assertEqual(document['materials'][0]['pbrMetallicRoughness']['baseColorTexture'], {'index': 0})
      i, j = (int(v) for v in os.path.basename(node['content']['uri'])[5:-4].split('_'))
      for y in range(0, 64, 3):
        for x in range(0, 64, 3):
          east = (i + (x + 0.5) / 64) * 8.0
          north = (j + 1 - (y + 0.5) / 64) * 8.0
          u, v = self.seen(pose, east, north, -840.0)
          color = tuple(rows[y][3 * x:3 * x + 3])
          if 3 < u < 196 and 3 < v < 96:
            self.assertLessEqual(abs(color[0] - u), 3, (i, j, x, y, u, v, color))
            self.assertLessEqual(abs(color[1] - 2 * v), 5, (i, j, x, y, u, v, color))
            self.assertEqual(color[2], 128)
            compared += 1
          elif u < -3 or v < -3 or u > 203 or v > 103:
            self.assertEqual(color, (192, 192, 192), (i, j, x, y, u, v, color))
            fills += 1
    self.assertGreater(compared, 50)
    self.assertGreater(fills, 50)
    self.assertIn('Tiles with a texture:', result.stderr)

  def blueOfTheTexture(self, gain, exposure, *args):
    """The blue of the texels of the finest tiles that the image of the first pose, whose blue is 128 everywhere, paints, with that image
    listed with a gain and an exposure; the colors of all of them, which must be one."""
    self.patternImages()
    path = os.path.join(self.dir, 'imagelist.mb-2')
    text = (IMAGELIST % {'n': 1, 't': EPOCH}) + (IMAGELIST.split('##\n')[-1] % {'n': 2, 't': EPOCH + 5.0})
    text = text.replace('\t0.0\t0.0\t0.0\t0.0', '\t%.1f\t%.1f\t%.1f\t%.1f' % (gain, gain, exposure, exposure), 1)
    write(path, text)
    tileset, result = self.surface(self.makeGrid('flat.grd', '-840'), '--surface-texture-size=64', '--surface-texture-format=png', *args)
    pose = self.poses(result.poses_text)[0]
    blues = set()
    for node, _ in self.nodes(tileset['root']):
      if 'content' not in node or self.level(node) != 0:
        continue
      (width, height, rows), document = self.texture(node)
      i, j = (int(v) for v in os.path.basename(node['content']['uri'])[5:-4].split('_'))
      for y in range(0, 64, 3):
        for x in range(0, 64, 3):
          u, v = self.seen(pose, (i + (x + 0.5) / 64) * 8.0, (j + 1 - (y + 0.5) / 64) * 8.0, -840.0)
          if 3 < u < 196 and 3 < v < 96:
            blues.add(rows[y][3 * x + 2])
    return blues, result

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCameraSettingsCorrectionIsOffByDefault(self):
    blues, result = self.blueOfTheTexture(12.0, 4000.0)
    self.assertEqual(blues, {128})
    self.assertNotIn('[correction]', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCameraSettingsCorrectionOfTheGain(self):
    # 12 dB against the reference of 14 dB: 10^(2/20) = 1.2589, and 128 becomes 161
    blues, result = self.blueOfTheTexture(12.0, 0.0, '--correction-camera-settings')
    self.assertEqual(blues, {161})
    self.assertIn('[correction]', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCameraSettingsCorrectionOfTheExposure(self):
    # 4000 microseconds has the step 1.14 where the reference of 8000 has 1; a gain of zero is not known and not corrected for
    blues, result = self.blueOfTheTexture(0.0, 4000.0, '--correction-camera-settings')
    self.assertEqual(blues, {146})

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCameraSettingsCorrectionToAGivenReference(self):
    blues, result = self.blueOfTheTexture(12.0, 4000.0, '--correction-camera-settings', '--reference-gain=12', '--reference-exposure=4000')
    self.assertEqual(blues, {128})
    blues, result = self.blueOfTheTexture(14.0, 8000.0, '--correction-camera-settings')
    self.assertEqual(blues, {128})

  def grayOfTheTexture(self, value, *args, imagelist=None, correction=None):
    """The pixel (column, row) and the gray of the texels of the finest tiles that the image of the first pose, a gray of the given value everywhere,
    paints, and the result; the other image of the survey is black. The imagelist and a correction file can be replaced."""
    with open(os.path.join(self.dir, 'left_1.pgm'), 'wb') as f:
      f.write(b'P6\n200 100\n255\n' + bytes((value,) * 3 * 200 * 100))
    if imagelist is not None:
      write(os.path.join(self.dir, 'imagelistc.mb-2'), imagelist)
    if correction is not None:
      write(os.path.join(self.dir, 'ImageCorrectionStereo.yml'), correction)
    tileset, result = self.surface(self.makeGrid('flat.grd', '-840'), '--surface-texture-size=64', '--surface-texture-format=png', *args)
    pose = self.poses(result.poses_text)[0]
    texels = []
    for node, _ in self.nodes(tileset['root']):
      if 'content' not in node or self.level(node) != 0:
        continue
      try:
        (width, height, rows), document = self.texture(node)
      except (KeyError, IndexError):
        continue
      i, j = (int(v) for v in os.path.basename(node['content']['uri'])[5:-4].split('_'))
      for y in range(0, 64, 3):
        for x in range(0, 64, 3):
          u, v = self.seen(pose, (i + (x + 0.5) / 64) * 8.0, (j + 1 - (y + 0.5) / 64) * 8.0, -840.0)
          if 3 < u < 196 and 3 < v < 96:
            texels.append((u, tuple(rows[y][3 * x:3 * x + 3])))
    return texels, result

  CORRECTION_TABLE = (200.0, 100.0, 50.0)   # the Y of the table at the nodes of x, 0, 100 and 200 pixels, whatever y and the standoff

  def correctionFile(self, version=2):
    """A correction file of version 2 with tables for 3 by 3 by 3 nodes, of the pixels 0, 100 and 200 in x, 0, 50 and 100 in y and the standoffs 0, 5 and
    10 m, whose Y depends only on x, the same for both cameras."""
    values = ', '.join('%.1f' % self.CORRECTION_TABLE[i] for i in range(3) for j in range(3) for k in range(3))
    table = '!!opencv-nd-matrix\n   sizes: [ 3, 3, 3 ]\n   dt: f\n   data: [ ' + values + ' ]\n'
    return ('%YAML:1.0\n---\nImageCorrectionVersion: ' + str(version) + '\nImageCorrectionBounds: !!opencv-matrix\n   rows: 3\n   cols: 3\n   dt: f\n'
            '   data: [ 0., 200., 100., 0., 100., 50., 0., 10., 5. ]\nImageCorrectionReferenceGain: 0.\nImageCorrectionReferenceExposure: 0.\n'
            'ImageCorrectionTable1: ' + table + 'ImageCorrectionTable2: ' + table)

  def correctedImagelist(self, *parameters):
    return ('#STEREOCAMERA\n##\n' + ''.join('#PARAMETER %s\n' % p for p in parameters) + '##\nimagelist.mb-2\n')

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCorrectionFileCorrectsByTheTableAtThePixel(self):
    # the reference is the Y of the table at the middle of the image, 100; a pixel of Y 100 becomes 100 * 100 / (the table at its column)
    texels, result = self.grayOfTheTexture(100, '--correction-file=ImageCorrectionStereo.yml', correction=self.correctionFile())
    self.assertIn('image correction table', result.stderr)
    self.assertGreater(len(texels), 50)
    columns = set()
    for u, color in texels:
      table = 200.0 - u if u < 100.0 else 100.0 - 0.5 * (u - 100.0)
      expected = 100.0 * 100.0 / table
      self.assertLessEqual(abs(color[1] - expected), 4.0, (u, color, expected))
      columns.add(int(u // 20))
    self.assertGreater(len(columns), 5)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testCorrectionFileOfAnImagelistIsUsedAndTheCommandLineDecides(self):
    parameters = ('--correction-file=ImageCorrectionStereo.yml',)
    texels, result = self.grayOfTheTexture(100, imagelist=self.correctedImagelist(*parameters), correction=self.correctionFile())
    self.assertEqual(result.returncode, 0, result.stderr)
    # the default imagelist when there is none is imagelistc.mb-2 in the directory; the correction is in the texture
    result = self.run_cmd('--topography-grid=flat.grd', '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN, '--surface-tileset=surface2', '--surface-tile-size=8',
                          '--surface-vertices=9', '--no-glb', '--surface-texture-size=64')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('image correction table', result.stderr)
    self.assertIn('ImageCorrectionStereo.yml', result.stderr)
    # an unreadable file
    write(os.path.join(self.dir, 'imagelistc.mb-2'), self.correctedImagelist('--correction-file=missing.yml'))
    result = self.run_cmd('--topography-grid=flat.grd', '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN, '--surface-tileset=surface3', '--surface-vertices=9')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to read the image correction file', result.stderr)

  def testNoInputIsImagelistcIfThereIsOne(self):
    plain = self.run_raw('--verbose', '--verbose')
    self.assertRegex(plain.stderr, r'ImageListFile:\s+imagelist\.mb-2\n')
    write(os.path.join(self.dir, 'imagelistc.mb-2'), '#STEREOCAMERA\nimagelist.mb-2\n')
    corrected = self.run_raw('--verbose', '--verbose')
    self.assertRegex(corrected.stderr, r'ImageListFile:\s+imagelistc\.mb-2\n')
    given = self.run_raw('--verbose', '--verbose', '--input=imagelist.mb-2')
    self.assertRegex(given.stderr, r'ImageListFile:\s+imagelist\.mb-2\n')

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testDarkImagesAreIgnoredOrMultiplied(self):
    texels, result = self.grayOfTheTexture(100, '--dark-image-multiply=150/2')
    self.assertGreater(len(texels), 50)
    self.assertEqual({color[1] for _, color in texels}, {200})
    texels, result = self.grayOfTheTexture(100, '--dark-image-ignore=150')
    self.assertEqual(texels, [])
    self.assertIn('are not used for the texture', result.stderr)
    # an image that is not dark is as it is: its mean of Y is 100, above 50
    texels, result = self.grayOfTheTexture(100, '--dark-image-ignore=50', '--dark-image-multiply=50/2')
    self.assertEqual({color[1] for _, color in texels}, {100})

  def testCorrectionFileAndDarkImageOptions(self):
    for option in ('--correction-file=x.yml', '--dark-image-ignore=25', '--dark-image-multiply=55/2.25'):
      result = self.run_cmd('--input=imagelist.mb-2', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn('correct the images of the texture that --surface-tileset writes; use it too', result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--correction-file=x.yml', '--correction-camera-settings')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('two ways to correct the images; use one of them', result.stderr)
    for option in ('--dark-image-ignore=0', '--dark-image-ignore=x', '--dark-image-multiply=55', '--dark-image-multiply=55/0', '--dark-image-multiply=/2',
                   '--dark-image-multiply=55/2x'):
      result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn(option.split('=')[0] + '=', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testThreadsDoNotChangeTheSurfaceTileset(self):
    self.patternImages()
    grid = self.makeGrid('flat.grd', '-840')
    outputs = []
    for n, directory in ((1, 'serial'), (4, 'threads4'), (16, 'threads16')):
      tileset, result = self.surface(grid, '--surface-texture-size=64', '--surface-texture-format=png', '--threads=%d' % n, directory=directory)
      tileset['extras'].pop('provenance')
      files = {}
      for root, _, names in os.walk(os.path.join(self.dir, directory)):
        for name in names:
          if name.endswith('.glb'):
            with open(os.path.join(root, name), 'rb') as f:
              files[os.path.relpath(os.path.join(root, name), os.path.join(self.dir, directory))] = f.read()
      outputs.append((tileset, files))
    self.assertGreater(len(outputs[0][1]), 5)
    for tileset, files in outputs[1:]:
      self.assertEqual(tileset, outputs[0][0])
      self.assertEqual(sorted(files), sorted(outputs[0][1]))
      for name in files:
        self.assertEqual(files[name], outputs[0][1][name], name)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testThreadsWithTheDarkImageOptionsAndACorrectionFile(self):
    args = ('--correction-file=ImageCorrectionStereo.yml', '--dark-image-ignore=1', '--dark-image-multiply=150/1.5')
    results = []
    for n in (1, 4):
      texels, result = self.grayOfTheTexture(100, *args, '--threads=%d' % n, correction=self.correctionFile())
      self.assertGreater(len(texels), 50)
      results.append(sorted(texels))
    self.assertEqual(results[0], results[1])

  def testThreadsOption(self):
    for value in ('0', '-1', 'x', '4x', '257', ''):
      result = self.run_cmd('--input=imagelist.mb-2', '--threads=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('--threads=%s is not a whole number from 1 to 256' % value, result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--threads=3', '--verbose', '--verbose')
    self.assertRegex(result.stderr, r'threads:\s+3\n')

  def dracoRun(self, grid, directory, *args):
    """The surface of a grid with the options of surface() but with Draco as it is by default, unless args say --no-draco."""
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + grid, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=' + directory, '--surface-tile-size=8', '--surface-vertices=33', '--no-glb',
                          '--surface-texture-size=64', '--surface-texture-format=png', *args)
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, directory, 'tileset.json')) as f:
      return json.load(f), result

  def tileFiles(self, directory):
    files = {}
    for root, _, names in os.walk(os.path.join(self.dir, directory)):
      for name in names:
        if name.endswith('.glb'):
          with open(os.path.join(root, name), 'rb') as f:
            files[os.path.relpath(os.path.join(root, name), os.path.join(self.dir, directory))] = f.read()
    return files

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesAreCompressedWithDraco(self):
    self.patternImages()
    grid = self.makeGrid('flat.grd', '-840')
    tileset, result = self.dracoRun(grid, 'compressed')
    plain_tileset, _ = self.dracoRun(grid, 'arrays', '--no-draco')
    self.assertIn('compressed with Draco, positions to 0.001 m and normals in 10 bits', result.stderr)
    compressed, arrays = self.tileFiles('compressed'), self.tileFiles('arrays')
    self.assertEqual(sorted(compressed), sorted(arrays))
    self.assertGreater(len(compressed), 5)
    textured = 0
    for name in compressed:
      document, binary = read_glb(os.path.join(self.dir, 'compressed', name))
      plain, plain_binary = read_glb(os.path.join(self.dir, 'arrays', name))
      self.assertEqual(document['extensionsRequired'], ['KHR_draco_mesh_compression'])
      self.assertIn('KHR_draco_mesh_compression', document['extensionsUsed'])
      self.assertNotIn('extensionsRequired', plain)
      primitive = document['meshes'][0]['primitives'][0]
      self.assertEqual(primitive['attributes'], {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2})
      stream = primitive['extensions']['KHR_draco_mesh_compression']
      self.assertEqual(stream['bufferView'], 0)
      self.assertEqual(sorted(stream['attributes']), ['NORMAL', 'POSITION', 'TEXCOORD_0'])
      self.assertEqual(len(set(stream['attributes'].values())), 3)
      view = document['bufferViews'][0]
      self.assertEqual(binary[view['byteOffset']:view['byteOffset'] + 5], b'DRACO')
      # the accessors have no buffer views, and say what the stream decodes to
      for accessor in document['accessors']:
        self.assertNotIn('bufferView', accessor)
      self.assertEqual(document['accessors'][3]['componentType'], 5125)
      plain_accessors = plain['accessors']
      self.assertGreaterEqual(document['accessors'][0]['count'], plain_accessors[0]['count'])
      self.assertEqual(document['accessors'][3]['count'], plain_accessors[3]['count'])
      self.assertEqual(document['accessors'][0]['min'], plain_accessors[0]['min'])
      self.assertEqual(document['accessors'][0]['max'], plain_accessors[0]['max'])
      content = document['asset']['extras']['MB-System']['content']
      self.assertEqual(content['compression']['extension'], 'KHR_draco_mesh_compression')
      self.assertLessEqual(content['compression']['positionStep'], 0.001)
      self.assertGreater(content['compression']['positionStep'], 0.0005)
      self.assertEqual(content['compression']['normalBits'], 10)
      self.assertNotIn('compression', plain['asset']['extras']['MB-System']['content'])
      self.assertEqual(content['triangles'], plain['asset']['extras']['MB-System']['content']['triangles'])
      # the texture is the same, and its buffer view follows the stream
      self.assertEqual(('images' in document), ('images' in plain))
      if 'images' in document:
        textured += 1
        self.assertEqual(document['images'][0]['bufferView'], 1)
        a, b = document['bufferViews'][1], plain['bufferViews'][plain['images'][0]['bufferView']]
        self.assertEqual(a['byteLength'], b['byteLength'])
        self.assertEqual(binary[a['byteOffset']:a['byteOffset'] + a['byteLength']], plain_binary[b['byteOffset']:b['byteOffset'] + b['byteLength']])
        self.assertIn('KHR_materials_unlit', document['extensionsUsed'])
      self.assertEqual(document['buffers'][0]['byteLength'], len(binary))
      self.assertLess(len(compressed[name]), len(arrays[name]))
    self.assertGreater(textured, 0)
    # the tileset is that of the arrays, apart from the provenance, which tells the options
    for t in (tileset, plain_tileset):
      t['extras'].pop('provenance')
    self.assertEqual(tileset, plain_tileset)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testDracoPrecisionAndNormalBitsAndThreads(self):
    self.patternImages()
    grid = self.makeGrid('flat.grd', '-840')
    self.dracoRun(grid, 'fine', '--threads=1')
    _, result = self.dracoRun(grid, 'coarse', '--draco-precision=0.05', '--draco-normal-bits=6', '--threads=1')
    self.assertIn('positions to 0.05 m and normals in 6 bits', result.stderr)
    self.dracoRun(grid, 'threads', '--threads=8')
    fine, coarse, threads = self.tileFiles('fine'), self.tileFiles('coarse'), self.tileFiles('threads')
    self.assertEqual(fine, threads)   # the same bytes on any number of threads
    for name in fine:
      document, _ = read_glb(os.path.join(self.dir, 'coarse', name))
      content = document['asset']['extras']['MB-System']['content']['compression']
      self.assertLessEqual(content['positionStep'], 0.05)
      self.assertEqual(content['normalBits'], 6)
      self.assertLess(len(coarse[name]), len(fine[name]), name)

  def testDracoOptions(self):
    result = self.run_cmd('--help')
    for option in ('--no-draco', '--draco-precision=meters', '--draco-normal-bits=n'):
      self.assertIn(option, result.stderr)
    for value in ('0', '-1', 'x', '', '1x'):
      result = self.run_cmd('--input=imagelist.mb-2', '--draco-precision=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('--draco-precision: ', result.stderr)
      self.assertIn('is not a size in meters', result.stderr)
    for value in ('1', '31', 'x', '', '8.5'):
      result = self.run_cmd('--input=imagelist.mb-2', '--draco-normal-bits=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('--draco-normal-bits: ', result.stderr)
      self.assertIn('is not a number of bits', result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-draco', '--draco-precision=0.01', '--verbose', '--verbose')
    self.assertRegex(result.stderr, r'draco:\s+no\n')
    self.assertRegex(result.stderr, r'draco_precision:\s+0.010000\n')

  def testCameraSettingsCorrectionOptions(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--correction-camera-settings')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--correction-camera-settings corrects the images of the texture that --surface-tileset writes; use it too', result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--reference-gain=12', '--surface-tileset=surface')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--reference-gain and --reference-exposure are the settings that --correction-camera-settings or --correction-file corrects to; use one of them too', result.stderr)
    for option in ('--reference-gain=0', '--reference-gain=x', '--reference-exposure=-1', '--reference-exposure=8000us'):
      result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--correction-camera-settings', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn(option.split('=')[0] + '=', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTextureOfACoarseTileIsTheReducedTexturesBelowIt(self):
    self.patternImages()
    tileset, _ = self.surface(self.makeGrid('flat.grd', '-840'), '--surface-texture-size=64', '--surface-texture-format=png')
    compared = 0
    for node, _ in self.nodes(tileset['root']):
      if 'content' not in node or self.level(node) != 1:
        continue
      parent_name = os.path.basename(node['content']['uri'])[5:-4].split('_')
      pi, pj = int(parent_name[0]), int(parent_name[1])
      (_, _, parent_rows), _ = self.texture(node)
      for child in node.get('children', []):
        if 'content' not in child:
          continue
        document, _ = read_glb(os.path.join(self.dir, 'surface', child['content']['uri']))
        if 'images' not in document:
          continue
        (_, _, child_rows), _ = self.texture(child)
        name = os.path.basename(child['content']['uri'])[5:-4].split('_')
        ci, cj = int(name[0]), int(name[1])
        column0, row0 = (ci - 2 * pi) * 32, (1 - (cj - 2 * pj)) * 32
        for y in range(0, 32, 3):
          for x in range(0, 32, 3):
            for channel in range(3):
              block = [child_rows[2 * y + dy][3 * (2 * x + dx) + channel] for dy in (0, 1) for dx in (0, 1)]
              self.assertLessEqual(abs(parent_rows[row0 + y][3 * (column0 + x) + channel] - sum(block) / 4.0), 1.0, (ci, cj, x, y))
            compared += 1
    self.assertGreater(compared, 50)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTextureDefaultsToAnUnlitJpeg(self):
    self.patternImages()
    result = self.run_cmd('--input=imagelist.mb-2', '--topography-grid=' + self.makeGrid('flat.grd', '-840'), '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=surface', '--surface-tile-size=8', '--surface-vertices=9', '--no-glb')
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, 'surface', 'tileset.json')) as f:
      tileset = json.load(f)
    surface = tileset['extras']['surface']
    self.assertEqual(surface['textureSizePixels'], 2048)
    self.assertGreater(surface['texturedTiles'], 0)
    textured = 0
    for node, _ in self.nodes(tileset['root']):
      if 'content' not in node:
        continue
      document, binary = read_glb(os.path.join(self.dir, 'surface', node['content']['uri']))
      if 'images' in document:
        textured += 1
        self.assertEqual(document['images'][0]['mimeType'], 'image/jpeg')
        view = document['bufferViews'][document['images'][0]['bufferView']]
        self.assertEqual(binary[view['byteOffset']:view['byteOffset'] + 2], b'\xff\xd8')
        self.assertEqual(document['samplers'][0]['wrapS'], 33071)
        self.assertEqual(document['meshes'][0]['primitives'][0]['attributes']['TEXCOORD_0'], 2)
        self.assertTrue(document['asset']['extras']['MB-System']['content']['textured'])
    self.assertEqual(textured, surface['texturedTiles'])

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTilesWithoutAnImageStayGrey(self):
    # the vehicle moves 90 m east between the two images, so that their planes are apart, and the second image cannot be read
    write(os.path.join(self.dir, 'navigation.fnv'), ''.join(
        '2018 09 25 15 55 %09.6f %.6f %.10f %.10f %.3f 0.500 %.4f %.3f %.3f 0.0000\n'
        % (t - 1537890900.0, t, lon, LAT, HEADING, DEPTH, ROLL, PITCH)
        for t, lon in ((EPOCH - 20.0, LON), (EPOCH + 20.0, LON + 0.0016))))
    with open(os.path.join(self.dir, 'left_2.pgm'), 'w') as f:
      f.write('not an image')
    grid = self.makeGrid('flat.grd', '-840', region='-R-122.31/-122.29/36.38/36.40')
    tileset, result = self.surface(grid, '--surface-texture-size=64')
    self.assertIn('Unable to read image', result.stderr)
    self.assertIn('Surface planes, image not read:   1', result.stderr)
    textured, grey = 0, 0
    for node, _ in self.nodes(tileset['root']):
      if 'content' in node:
        document, _ = read_glb(os.path.join(self.dir, 'surface', node['content']['uri']))
        if 'images' in document:
          textured += 1
        else:
          grey += 1
          self.assertEqual(document['materials'][0]['pbrMetallicRoughness']['baseColorFactor'], [0.75, 0.75, 0.75, 1.0])
          self.assertNotIn('extensionsUsed', document)
    self.assertGreater(textured, 0)
    self.assertGreater(grey, 0)
    self.assertEqual(tileset['extras']['surface']['texturedTiles'], textured)

  def soundingsFile(self, name, depth=840.0, heading=0.0, slope=0.0, across=(-6.0, 6.0), along=(-6.0, 6.0), step=0.1, flag=0):
    """A file of soundings, one ping at the camera of the survey, over a patch of the seafloor with the soundings step apart: the seafloor is
    depth deep where it is level and rises by slope per meter to the east (the heading turns the offsets: at 90 degrees the track is to the east)."""
    sounding_list = []
    na = int(round((across[1] - across[0]) / step))
    nl = int(round((along[1] - along[0]) / step))
    for ia in range(na):
      for il in range(nl):
        a = across[0] + (ia + 0.5) * step
        l = along[0] + (il + 0.5) * step
        east = a * math.cos(math.radians(heading)) + l * math.sin(math.radians(heading))
        sounding_list.append((a, l, depth - slope * east - DEPTH, flag))
    write_mb251(os.path.join(self.dir, name), [{'time': EPOCH, 'lon': LON, 'lat': LAT, 'sensordepth': DEPTH, 'heading': heading,
                                                 'soundings': sounding_list}])

  def surfaceOfSoundings(self, path, *args, directory='surface'):
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-soundings=' + path, '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=' + directory, '--surface-tile-size=8', '--surface-vertices=9', '--no-glb', '--no-draco',
                          '--surface-texture-size=0', '--standoff=3', *args)
    return result

  def surfaceTiles(self, directory='surface'):
    with open(os.path.join(self.dir, directory, 'tileset.json')) as f:
      tileset = json.load(f)
    return tileset, [self.surfaceTile(n, directory) for n, _ in self.nodes(tileset['root']) if 'content' in n and self.level(n) == 0]

  def testSurfaceOfLevelSoundings(self):
    self.soundingsFile('level.mb251')
    result = self.surfaceOfSoundings('level.mb251')
    self.assertEqual(result.returncode, 0, result.stderr)
    tileset, tiles = self.surfaceTiles()
    self.assertEqual(tileset['extras']['surface']['source'], 'soundings')
    self.assertGreater(len(tiles), 0)
    up = -840.0 - self.ORIGIN[2]
    checked = 0
    for tile in tiles:
      for x, y, z in tile['position']:
        self.assertAlmostEqual(x, round(x), places=3)   # on the lattice, a meter apart
        if abs(x) <= 5.0 and abs(z) <= 5.0:
          self.assertAlmostEqual(y, up, delta=0.002)
          checked += 1
    self.assertGreater(checked, 50)
    self.assertIn('Soundings read, binned, flagged:  14400, 14400, 0', result.stderr)
    self.assertIn('[soundings]', result.stderr)

  def testSurfaceOfSoundingsFollowsTheSlopeWhateverTheHeading(self):
    # the seafloor rises 0.1 m for each meter to the east; the track is to the east, so that along is east and across is south
    for heading in (0.0, 90.0, 200.0):
      self.soundingsFile('slope.mb251', slope=0.1, heading=heading)
      result = self.surfaceOfSoundings('slope.mb251', directory='surface%d' % heading)
      self.assertEqual(result.returncode, 0, result.stderr)
      _, tiles = self.surfaceTiles('surface%d' % heading)
      checked = 0
      for tile in tiles:
        for x, y, z in tile['position']:
          if abs(x) <= 4.0 and abs(z) <= 4.0:
            self.assertAlmostEqual(y, -840.0 - self.ORIGIN[2] + 0.1 * x, delta=0.003, msg='heading %g x %g z %g' % (heading, x, z))
            checked += 1
      self.assertGreater(checked, 30, heading)

  def testSurfaceOfSoundingsHasHolesWhereThereAreNone(self):
    # soundings only to the north of the camera: no vertex south of it, and none with fewer soundings than the minimum
    self.soundingsFile('north.mb251', along=(0.0, 6.0))
    result = self.surfaceOfSoundings('north.mb251')
    self.assertEqual(result.returncode, 0, result.stderr)
    _, tiles = self.surfaceTiles()
    self.assertGreater(len(tiles), 0)
    for tile in tiles:
      for x, y, z in tile['position']:
        self.assertLessEqual(z, 0.001)   # glTF z is south
    result = self.surfaceOfSoundings('north.mb251', '--surface-min-soundings=1000', directory='toomany')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('No vertex of the surface has 1000 soundings', result.stderr)

  def testSurfaceOfSoundingsLeavesOutFlaggedBeams(self):
    # the same patch twice: once at the right depth and once flagged and far too deep
    self.soundingsFile('good.mb251')
    self.soundingsFile('flagged.mb251', depth=890.0, flag=1)
    with open(os.path.join(self.dir, 'both.mb-1'), 'w') as f:
      f.write('good.mb251 251\nflagged.mb251 251\n')
    result = self.surfaceOfSoundings('both.mb-1')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('Soundings read, binned, flagged:  28800, 14400, 14400', result.stderr)
    _, tiles = self.surfaceTiles()
    for tile in tiles:
      for x, y, z in tile['position']:
        if abs(x) <= 5.0 and abs(z) <= 5.0:
          self.assertAlmostEqual(y, -840.0 - self.ORIGIN[2], delta=0.002)

  def testSurfaceOfSoundingsInSeveralFilesIsTheSameAsOne(self):
    self.soundingsFile('all.mb251')
    self.soundingsFile('west.mb251', across=(-6.0, 0.0))
    self.soundingsFile('east.mb251', across=(0.0, 6.0))
    with open(os.path.join(self.dir, 'halves.mb-1'), 'w') as f:
      f.write('west.mb251 251\neast.mb251 251\n')
    self.assertEqual(self.surfaceOfSoundings('all.mb251', directory='one').returncode, 0)
    result = self.surfaceOfSoundings('halves.mb-1', directory='two')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('Soundings read, binned, flagged:  14400, 14400, 0', result.stderr)
    _, one = self.surfaceTiles('one')
    _, two = self.surfaceTiles('two')
    self.assertEqual(sorted(sorted(t['position']) for t in one), sorted(sorted(t['position']) for t in two))

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceOfSoundingsLogsTheDifferenceFromTheGrid(self):
    # the grid is 840 m deep and the soundings 840.5 m: the surface follows the soundings, and the log says that they are 0.5 m lower
    self.soundingsFile('deeper.mb251', depth=840.5)
    result = self.surfaceOfSoundings('deeper.mb251', '--topography-grid=' + self.makeGrid('flat.grd', '-840'))
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('heights of the soundings minus those of the topography grid', result.stderr)
    match = re.search(r'vertices of L0: mean (\S+) m, median (\S+) m, standard deviation (\S+) m', result.stderr)
    self.assertTrue(match, result.stderr)
    self.assertAlmostEqual(float(match.group(1)), -0.5, delta=0.001)
    self.assertAlmostEqual(float(match.group(2)), -0.5, delta=0.001)
    self.assertLess(float(match.group(3)), 0.001)
    self.assertIn('The surface is not corrected for the difference', result.stderr)
    _, tiles = self.surfaceTiles()
    for tile in tiles:
      for x, y, z in tile['position']:
        if abs(x) <= 5.0 and abs(z) <= 5.0:
          self.assertAlmostEqual(y, -840.5 - self.ORIGIN[2], delta=0.002)

  def testSurfaceOfSoundingsIsTextured(self):
    self.patternImages()
    self.soundingsFile('level.mb251')
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-soundings=level.mb251', '--geoorigin=%.6f,%.6f,%.3f' % self.ORIGIN,
                          '--surface-tileset=surface', '--surface-tile-size=8', '--surface-vertices=9', '--no-glb', '--standoff=3')
    self.assertEqual(result.returncode, 0, result.stderr)
    with open(os.path.join(self.dir, 'surface', 'tileset.json')) as f:
      surface = json.load(f)['extras']['surface']
    self.assertEqual(surface['source'], 'soundings')
    self.assertGreater(surface['texturedTiles'], 0)

  def testBadSurfaceSoundingsOptions(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-soundings=level.mb251')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--surface-soundings gives the soundings that --surface-tileset makes into a surface', result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--surface-min-soundings=5')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--surface-min-soundings applies to the soundings of --surface-soundings', result.stderr)
    for value in ('0', '-3', '1000001', 'many', '5.5'):
      result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--surface-soundings=level.mb251', '--surface-min-soundings=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a whole number from 1 to 1000000', result.stderr, value)
    result = self.run_cmd('--input=imagelist.mb-2', '--surface-tileset=surface', '--surface-soundings=')
    self.assertIn('--surface-soundings needs the name of a swath file or a datalist', result.stderr)
    result = self.surfaceOfSoundings('missing.mb251')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to open the swath file', result.stderr)

  def testBadSurfaceOptions(self):
    for option, value, message in (('--surface-tile-size', '0', 'is not a size in meters greater than zero'),
                                   ('--surface-tile-size', '-4', 'is not a size in meters greater than zero'),
                                   ('--surface-tile-size', 'big', 'is not a size in meters greater than zero'),
                                   ('--surface-tile-size', '8m', 'is not a size in meters greater than zero'),
                                   ('--surface-vertices', '1', 'is not a whole number from 2 to 255'),
                                   ('--surface-vertices', '256', 'is not a whole number from 2 to 255'),
                                   ('--surface-vertices', '9.5', 'is not a whole number from 2 to 255'),
                                   ('--surface-vertices', 'many', 'is not a whole number from 2 to 255'),
                                   ('--surface-texture-size', '15', 'is not an even number of pixels from 16 to 8192, or 0 for no texture'),
                                   ('--surface-texture-size', '1025', 'is not an even number of pixels from 16 to 8192, or 0 for no texture'),
                                   ('--surface-texture-size', '9000', 'is not an even number of pixels from 16 to 8192, or 0 for no texture'),
                                   ('--surface-texture-size', 'big', 'is not an even number of pixels from 16 to 8192, or 0 for no texture'),
                                   ('--surface-texture-format', 'tiff', 'is not jpeg or png'),
                                   ('--surface-tileset', '', '--surface-tileset needs the name of a directory')):
      result = self.run_cmd('--input=imagelist.mb-2', option + '=' + value)
      self.assertNotEqual(result.returncode, 0, option + value)
      self.assertIn(message, result.stderr, option + value)

  def testTilesetOfThePlanesIsGone(self):
    # the image planes are a GLB and poses only; --tileset and --tile-size are not options
    for option in ('--tileset=tiles', '--tile-size=2'):
      result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', option)
      self.assertNotEqual(result.returncode, 0, option)
      self.assertIn('usage: mbphoto2tiles', result.stderr)
    self.assertFalse(os.path.exists(os.path.join(self.dir, 'tiles')))

  def testSurfaceDirectoryThatMbmeshWouldLeaveOut(self):
    # the survey page of mbmesh leaves out directories called tiles and chunks: the program says so before it needs the grid
    for name in ('tiles', 'chunks', 'tiles/', 'some/where/chunks'):
      result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--surface-tileset=' + name)
      self.assertIn('does not offer a directory called', result.stderr, name)
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--surface-tileset=tileset')
    self.assertNotIn('does not offer', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceInADirectoryThatCannotBeMade(self):
    write(os.path.join(self.dir, 'blocked'), 'a file\n')
    result = self.run_cmd('--input=imagelist.mb-2', '--no-glb', '--topography-grid=' + self.makeGrid('flat.grd', '-840'), '--surface-tileset=blocked/tiles')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to make the tileset directory', result.stderr)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceTransformIsTheFrameOfTheGeoOrigin(self):
    tileset, _ = self.surface(self.makeGrid('flat.grd', '-840'))
    t = tileset['root']['transform']
    origin = self.ORIGIN
    lon, lat = math.radians(origin[0]), math.radians(origin[1])
    east = (-math.sin(lon), math.cos(lon), 0.0)
    north = (-math.sin(lat) * math.cos(lon), -math.sin(lat) * math.sin(lon), math.cos(lat))
    up = (math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat))
    for got, want in ((t[0:3], east), (t[4:7], north), (t[8:11], up)):
      for a, b in zip(got, want):
        self.assertAlmostEqual(a, b, places=9)
    self.assertEqual((t[3], t[7], t[11], t[15]), (0, 0, 0, 1))
    # the position is that of the GeoOrigin in WGS 84 ECEF
    a, f = 6378137.0, 1.0 / 298.257223563
    e2 = f * (2.0 - f)
    n = a / math.sqrt(1.0 - e2 * math.sin(lat) ** 2)
    height = origin[2]
    ecef = ((n + height) * math.cos(lat) * math.cos(lon), (n + height) * math.cos(lat) * math.sin(lon),
            (n * (1.0 - e2) + height) * math.sin(lat))
    for got, want in zip(t[12:15], ecef):
      self.assertAlmostEqual(got, want, delta=0.01)
    georeference = tileset['extras']['georeference']
    self.assertEqual(georeference['liftMeters'], 0)
    self.assertEqual(georeference['geodeticCenter']['height'], origin[2])
    # the seafloor is 840 m deep, which is 2.845 m above the GeoOrigin at -842.845 m
    self.assertAlmostEqual(tileset['root']['boundingVolume']['box'][2], -840.0 - origin[2], delta=0.01)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceLiftMovesOnlyTheTransform(self):
    grid = self.makeGrid('flat.grd', '-840')
    plain, _ = self.surface(grid, directory='plain')
    lifted, result = self.surface(grid, '--lift=900', directory='lifted')
    self.assertEqual(lifted['extras']['georeference']['liftMeters'], 900)
    self.assertIn('lift 900.000 m', result.stderr)
    # the transform's position is 900 m higher along the vertical, its axes and the tile contents are the same
    a, b = plain['root']['transform'], lifted['root']['transform']
    self.assertEqual(a[0:12], b[0:12])
    up = a[8:11]
    for i in range(3):
      self.assertAlmostEqual(b[12 + i] - a[12 + i], 900.0 * up[i], delta=0.001)
    self.assertEqual(plain['root']['boundingVolume'], lifted['root']['boundingVolume'])
    for tile in sorted(os.listdir(os.path.join(self.dir, 'plain', 'L0'))):
      with open(os.path.join(self.dir, 'plain', 'L0', tile), 'rb') as x, open(os.path.join(self.dir, 'lifted', 'L0', tile), 'rb') as y:
        self.assertEqual(x.read(), y.read(), tile)

  @unittest.skipUnless(shutil.which('gmt'), 'gmt is needed to make a topography grid')
  def testSurfaceWithLiftZeroHasNoLift(self):
    tileset, _ = self.surface(self.makeGrid('flat.grd', '-840'), '--lift=0')
    self.assertEqual(tileset['extras']['georeference']['liftMeters'], 0)

  def testLiftNeedsATileset(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--lift')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('--lift lifts the tileset that --surface-tileset writes; use it too', result.stderr)
    result = self.run_cmd('--input=imagelist.mb-2', '--lift', '--surface-tileset=surface')
    self.assertNotIn('--lift lifts the tileset that --surface-tileset writes; use it too', result.stderr)

  def testMissingNavigationFile(self):
    os.remove(os.path.join(self.dir, 'navigation.fnv'))
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to Open Navigation File', result.stderr)

  def testMissingPlatformFile(self):
    os.remove(os.path.join(self.dir, 'platform.plf'))
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unable to open and parse platform file', result.stderr)


if __name__ == '__main__':
  unittest.main()
