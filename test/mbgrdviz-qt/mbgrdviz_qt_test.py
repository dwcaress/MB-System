#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  mbgrdviz_qt_test.py  7/11/2026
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
"""mbgrdviz-qt from the command line: the usage text, a bad option and the
option --renderer. The program parses its options before it opens a window,
so no display is needed. Run only when built with -DbuildQt6Tools=ON."""

import os
import subprocess
import unittest

# the values of --renderer, as the line about a bad one lists them
VALUES = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null"
USAGE_LINE = "--renderer=auto|metal|d3d11|d3d12|vulkan|opengl|legacy-gl|null"


class MbgrdvizQtTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.program = os.environ["MBGRDVIZ_QT"]

  def run_program(self, arguments):
    """the program with these arguments, without MB_RENDERER and on the
    offscreen platform: a start that goes wrong opens no window"""
    environment = dict(os.environ)
    environment.pop("MB_RENDERER", None)
    environment["QT_QPA_PLATFORM"] = "offscreen"
    return subprocess.run([self.program] + arguments, capture_output=True, text=True, env=environment,
                          timeout=60)

  @staticmethod
  def lines(result):
    """the lines of mbview-qt on stderr"""
    return [line for line in result.stderr.splitlines() if line.startswith("mbview-qt:")]

  def test_usage(self):
    result = subprocess.run([self.program, "-H"], capture_output=True, text=True, timeout=60)
    self.assertEqual(result.returncode, 0)
    self.assertIn("Program mbgrdviz-qt", result.stderr)
    self.assertIn("interactive 2D/3Dvizualization of GMT grids", result.stderr)
    for option in ("--grid-file", "--help", "--overlay-file", "--renderer", "--test", "--verbose"):
      self.assertIn(option, result.stderr)
    self.assertIn(USAGE_LINE, result.stderr)

  def test_bad_option(self):
    result = subprocess.run([self.program, "--no-such-option"], capture_output=True, text=True, timeout=60)
    self.assertNotEqual(result.returncode, 0)
    self.assertIn("usage:", result.stderr)
    self.assertIn("Program <mbgrdviz-qt> Terminated", result.stderr)

  def test_bad_renderer(self):
    # an unknown, missing or miscased value: one line, then the usage error,
    # which also wins over -H
    unknown = "mbview-qt: --renderer=bogus is not one of " + VALUES
    for arguments, line in ((["--renderer=bogus"], unknown),
                            (["--renderer"], "mbview-qt: --renderer needs one of " + VALUES),
                            (["--renderer=Metal"], "mbview-qt: --renderer=Metal is not one of " + VALUES),
                            (["--renderer=bogus", "-H"], unknown)):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 9)
        self.assertIn("usage:", result.stderr)
        self.assertIn("Program <mbgrdviz-qt> Terminated", result.stderr)
        self.assertEqual(self.lines(result), [line])

  def test_after_bad_renderer(self):
    # the element after a bad --renderer is looked at by itself and stays:
    # the parser names it too
    missing = "mbview-qt: --renderer needs one of " + VALUES
    unknown = "mbview-qt: --renderer=bogus is not one of " + VALUES
    for arguments, line in ((["--renderer", "--no-such-option"], missing),
                            (["--renderer=bogus", "--no-such-option"], unknown)):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 9)
        self.assertIn("no-such-option", result.stderr)
        self.assertEqual(self.lines(result), [line])

  def test_not_the_option(self):
    # no abbreviation and no other spelling: the program's parser rejects them
    # without a line about --renderer
    for arguments in (["--rend=metal"], ["--Renderer=metal"], ["-renderer=metal"]):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 9)
        self.assertIn("usage:", result.stderr)
        self.assertEqual(self.lines(result), [])

  def test_renderer_with_help(self):
    # a valid value leaves the command line in both forms: -H then prints
    # the usage, which lists the option, and exits before any window
    for arguments in (["--renderer=null", "-H"], ["--renderer", "null", "-H"]):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 0)
        self.assertIn(USAGE_LINE, result.stderr)
        self.assertEqual(self.lines(result), [])


if __name__ == "__main__":
  unittest.main()
