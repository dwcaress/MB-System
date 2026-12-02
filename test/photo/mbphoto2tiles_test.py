#!/usr/bin/env python3

"""Tests for mbphoto2tiles command line app.

The tests build a small survey in a temporary directory: a navigation file, a platform model with an
INS and a stereo camera that is mounted 15 degrees from the INS axis, a camera calibration and an
imagelist, and check the poses that mbphoto2tiles writes."""

import math
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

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

  def run_cmd(self, *args):
    return subprocess.run([self.cmd] + list(args), cwd=self.dir, capture_output=True, text=True)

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

  def testHelp(self):
    result = self.run_cmd('--help')
    self.assertEqual(result.returncode, 0)
    self.assertIn('mbphoto2tiles writes the pose and image plane of each navigated image', result.stderr)
    self.assertIn('usage: mbphoto2tiles', result.stderr)
    self.assertIn('--poses-file=file', result.stderr)
    self.assertIn('--topography-grid=file', result.stderr)
    self.assertIn('--standoff=meters', result.stderr)
    self.assertIn('--glb=file', result.stderr)
    self.assertIn('--local-frame', result.stderr)
    self.assertIn('--lift[=meters]', result.stderr)

  def testBadOption(self):
    result = self.run_cmd('--no-such-option')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('usage: mbphoto2tiles', result.stderr)

  def testLeftCameraIsTheDefault(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.stdout)
    self.assertEqual(len(rows), 2)
    self.assertEqual([r['camera'] for r in rows], [0, 0])
    self.assertEqual([r['image'] for r in rows], ['left_1.pgm', 'left_2.pgm'])
    self.assertAlmostEqual(rows[0]['epoch'], EPOCH, places=3)
    self.assertAlmostEqual(rows[1]['epoch'], EPOCH + 5.0, places=3)
    self.assertIn('Poses written:                    2', result.stderr)

  def testHeaderAndColumns(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    headers = [line for line in result.stdout.splitlines() if line.startswith('##')]
    self.assertTrue(any('navigation file' in line for line in headers))
    # the fifteen columns of a navigation file, then camera, two fields of view, range, range source, twelve corner values and the image: 33
    self.assertTrue(all(r['columns'] == 33 for r in self.poses(result.stdout)))

  def testPoseBothCameras(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--use-both-cameras')
    self.assertEqual(result.returncode, 0, result.stderr)
    rows = self.poses(result.stdout)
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
    rows = self.poses(result.stdout)
    self.assertEqual([r['camera'] for r in rows], [1, 1])
    self.assertEqual([r['image'] for r in rows], ['right_1.pgm', 'right_2.pgm'])

  def testFieldOfView(self):
    result = self.run_cmd('--input=imagelist.mb-2')
    for r in self.poses(result.stdout):
      self.assertAlmostEqual(r['fovx'], 90.0, places=2)
      self.assertAlmostEqual(r['fovy'], math.degrees(2.0 * math.atan(0.5)), places=2)

  def testPosesFile(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--poses-file=poses.txt')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual([line for line in result.stdout.splitlines() if not line.startswith('#')], [])
    with open(os.path.join(self.dir, 'poses.txt')) as f:
      rows = self.poses(f.read())
    self.assertEqual(len(rows), 2)

  def testImageOutsideTheNavigation(self):
    # the second pair is 5 s later; shorten the navigation so that it ends before it
    write(os.path.join(self.dir, 'navigation.fnv'), ''.join(NAVIGATION.splitlines(True)[:1]) +
          '2018 09 25 15 55 31.000000 %.6f %.10f %.10f 0.000 0.500 837.0000 -2.160 7.730 0.0000\n' % (EPOCH + 1.0, LON, LAT))
    result = self.run_cmd('--input=imagelist.mb-2')
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(len(self.poses(result.stdout)), 1)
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
    for r in self.poses(result.stdout):
      self.assertEqual(r['source'], 'f')
      self.assertAlmostEqual(r['range'], 3.0, places=3)
      self.checkImagePlane(r, 3.0)

  def testFixedStandoff(self):
    result = self.run_cmd('--input=imagelist.mb-2', '--standoff=5.5')
    for r in self.poses(result.stdout):
      self.assertEqual(r['source'], 'f')
      self.assertAlmostEqual(r['range'], 5.5, places=3)
      self.checkImagePlane(r, 5.5)

  def testBadStandoff(self):
    for value in ('0', '-2', 'many'):
      result = self.run_cmd('--input=imagelist.mb-2', '--standoff=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a distance in meters', result.stderr)

  def testNoRangeWithoutAnImageSize(self):
    for name in ('left_1.pgm', 'left_2.pgm'):
      os.remove(os.path.join(self.dir, name))
    result = self.run_cmd('--input=imagelist.mb-2')
    for r in self.poses(result.stdout):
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
    rows = self.poses(result.stdout)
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
    for r in self.poses(result.stdout):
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
    rows = self.poses(result.stdout)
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
    self.assertEqual(len(self.poses(result.stdout)), 4)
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

  def testLiftIsAcceptedAndLeavesThePosesAndTheGlbAlone(self):
    # the lift is for the tileset, which is not written yet: a GLB is never lifted
    plain = self.run_cmd('--input=imagelist.mb-2', '--glb=plain.glb', '--local-frame', '--geoorigin=-122.3,36.39,-840')
    for option in ('--lift', '--lift=900', '--lift=0'):
      lifted = self.run_cmd('--input=imagelist.mb-2', '--glb=lifted.glb', '--local-frame', '--geoorigin=-122.3,36.39,-840', option)
      self.assertEqual(lifted.returncode, 0, option + lifted.stderr)
      self.assertIn('--lift lifts a tileset', lifted.stderr)
      self.assertEqual(lifted.stdout, plain.stdout, option)
      with open(os.path.join(self.dir, 'plain.glb'), 'rb') as a, open(os.path.join(self.dir, 'lifted.glb'), 'rb') as b:
        self.assertEqual(a.read(), b.read(), option)
    self.assertNotIn('--lift lifts a tileset', plain.stderr)

  def testBadLift(self):
    for value in ('-5', 'high', '12m', ''):
      result = self.run_cmd('--input=imagelist.mb-2', '--lift=' + value)
      self.assertNotEqual(result.returncode, 0, value)
      self.assertIn('is not a number of meters, zero or more', result.stderr)

  def testLiftValueAsASeparateWordIsRefused(self):
    # an optional value is taken only if it is attached with an equals sign; "--lift 900" would leave 900 to be ignored
    result = self.run_cmd('--input=imagelist.mb-2', '--lift', '900')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unexpected argument: 900', result.stderr)
    self.assertIn('equals sign', result.stderr)

  def testStrayArgumentIsRefused(self):
    result = self.run_cmd('--input=imagelist.mb-2', 'imagelist2.mb-2')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('Unexpected argument: imagelist2.mb-2', result.stderr)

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
