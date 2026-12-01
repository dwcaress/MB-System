#!/usr/bin/env python3

"""Tests for mbphoto2tiles command line app.

The tests build a small survey in a temporary directory: a navigation file, a platform model with an
INS and a stereo camera that is mounted 15 degrees from the INS axis, a camera calibration and an
imagelist, and check the poses that mbphoto2tiles writes."""

import math
import os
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
    pitch and heave (the fifteen columns of a navigation file), then camera, the two fields of view and the image."""
    rows = []
    for line in output.splitlines():
      if line.startswith('#') or not line.strip():
        continue
      f = line.split()
      rows.append({'epoch': float(f[6]), 'lon': float(f[7]), 'lat': float(f[8]), 'heading': float(f[9]),
                   'speed': float(f[10]), 'depth': float(f[11]), 'roll': float(f[12]), 'pitch': float(f[13]),
                   'heave': float(f[14]), 'camera': int(f[15]), 'fovx': float(f[16]), 'fovy': float(f[17]),
                   'image': f[18], 'columns': len(f)})
    return rows

  def testHelp(self):
    result = self.run_cmd('--help')
    self.assertEqual(result.returncode, 0)
    self.assertIn('mbphoto2tiles writes the pose of each navigated image', result.stderr)
    self.assertIn('usage: mbphoto2tiles', result.stderr)
    self.assertIn('--poses-file=file', result.stderr)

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
    # the fifteen columns of a navigation file, then camera, two fields of view and the image: nineteen
    self.assertTrue(all(r['columns'] == 19 for r in self.poses(result.stdout)))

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
