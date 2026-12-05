#!/usr/bin/env python3
#--------------------------------------------------------------------
#    The MB-system:  mbeditviz_qt_test.py  8/11/2026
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
"""mbeditviz-qt from the command line: the usage text and the option
--renderer. Run only when built with -DbuildQt6Tools=ON."""

import os
import subprocess
import unittest

# the values of --renderer, as the line about a bad one lists them
VALUES = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null"
USAGE_LINE = "--renderer=auto|metal|d3d11|d3d12|vulkan|opengl|legacy-gl|null"


class MbeditvizQtTest(unittest.TestCase):

  def run_program(self, arguments, renderer=None):
    """the program with these arguments, MB_RENDERER set to renderer or unset,
    on the offscreen platform: the program shows its window before it parses
    its options, so no run opens a window"""
    environment = dict(os.environ)
    environment.pop("MB_RENDERER", None)
    if renderer is not None:
      environment["MB_RENDERER"] = renderer
    environment["QT_QPA_PLATFORM"] = "offscreen"
    return subprocess.run([os.environ["MBEDITVIZ_QT"]] + arguments, capture_output=True, text=True,
                          env=environment, timeout=60)

  @staticmethod
  def lines(result):
    """the lines of mbview-qt on stderr"""
    return [line for line in result.stderr.splitlines() if line.startswith("mbview-qt:")]

  def test_usage(self):
    result = subprocess.run([os.environ["MBEDITVIZ_QT"], "-H"], capture_output=True, text=True, timeout=60)
    self.assertEqual(result.returncode, 0)
    self.assertIn("Program mbeditviz-qt", result.stderr)
    for option in ("--delete-input-file", "--format", "--help", "--input", "--renderer", "--simple-mean-grid",
                   "--verbose"):
      self.assertIn(option, result.stderr)
    self.assertIn(USAGE_LINE, result.stderr)

  def test_renderer_with_help(self):
    # the option is gone before mbeditviz_init() parses the rest, in both forms
    for arguments in (["--renderer=null", "-H"], ["--renderer", "null", "-H"]):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 0)
        self.assertIn(USAGE_LINE, result.stderr)
        self.assertEqual(self.lines(result), [])

  def test_bad_renderer(self):
    # the line, then mbeditviz_init() rejects the element: the usage error,
    # which also wins over -H
    for arguments in (["--renderer=bogus"], ["--renderer=bogus", "-H"]):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments)
        self.assertEqual(result.returncode, 9)
        self.assertIn("usage:", result.stderr)
        self.assertIn("Program <mbeditviz-qt> Terminated", result.stderr)
        self.assertEqual(self.lines(result), ["mbview-qt: --renderer=bogus is not one of " + VALUES])

  def test_after_bad_renderer(self):
    # the element after a bad --renderer is looked at by itself: a valid
    # --renderer=null there is taken, so MB_RENDERER is not read
    missing = "mbview-qt: --renderer needs one of " + VALUES
    unknown = "mbview-qt: --renderer=bogus is not one of " + VALUES
    for arguments, line in ((["--renderer", "--renderer=null", "-H"], missing),
                            (["--renderer=bogus", "--renderer=null", "-H"], unknown)):
      with self.subTest(arguments=arguments):
        result = self.run_program(arguments, renderer="bogus")
        self.assertEqual(result.returncode, 9)
        self.assertIn("Program <mbeditviz-qt> Terminated", result.stderr)
        self.assertEqual(self.lines(result), [line])

  def test_renderer_before_environment(self):
    # with the option given MB_RENDERER is not read: no line about its value
    result = self.run_program(["--renderer=null", "-H"], renderer="bogus")
    self.assertEqual(result.returncode, 0)
    self.assertNotIn("MB_RENDERER=bogus", result.stderr)
    self.assertEqual(self.lines(result), [])


if __name__ == "__main__":
  unittest.main()
