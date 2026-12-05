#!/bin/sh
#------------------------------------------------------------------------------
#    The MB-system:  render_icons.sh  12/5/2026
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
#    MB-System was created by Caress and Chayes in 1992 at the
#      Lamont-Doherty Earth Observatory
#      Columbia University
#      Palisades, NY 10964
#
#    See README.md file for copying and redistribution conditions.
#------------------------------------------------------------------------------
#
# Renders the application icons of the Qt6 tools from svg/<style>/<tool>.svg
# to icons/<style>/<size>x<size>/<tool>.png, the files the build embeds and
# installs (the style is chosen with the CMake option qt6IconStyle). The PNG
# files are kept in the repository, so the build needs no SVG tools; run this
# only after changing an SVG file. Needs rsvg-convert (librsvg) and the font
# Times New Roman Bold Italic (or Times) for the "MB" mark.
#
# Usage: sh render_icons.sh   (from any directory)

set -e
here=$(cd "$(dirname "$0")" && pwd)
sizes="16 22 24 32 48 64 128 256 512"

for svg in "$here"/svg/*/*.svg; do
  style=$(basename "$(dirname "$svg")")
  tool=$(basename "$svg" .svg)
  for size in $sizes; do
    mkdir -p "$here/icons/$style/${size}x${size}"
    rsvg-convert -w "$size" -h "$size" "$svg" -o "$here/icons/$style/${size}x${size}/$tool.png"
  done
  echo "rendered $style/$tool"
done
