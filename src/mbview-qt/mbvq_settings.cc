/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_settings.cc  12/31/2026
 *
 *    Copyright (c) 2026 by
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/

#include "mbvq_settings.h"

#include <QSettings>
#include <QString>
#include <algorithm>
#include <iterator>
#include <memory>

#include "mbvq.h"

namespace mbvq {

namespace {

MapSettings current;

/* whether a program keeps them (keep_map_settings()), and the file for them in
   place of the user's settings */
bool kept = false;
QString kept_file;

/* open for one use only: nothing is left to write as the program ends */
std::unique_ptr<QSettings> open_store() {
  return kept_file.isEmpty() ? std::make_unique<QSettings>(QStringLiteral("MB-System"), QStringLiteral("mbview-qt"))
                             : std::make_unique<QSettings>(kept_file, QSettings::IniFormat);
}

constexpr char kShown[] = "color_scale";
constexpr char kHorizontal[] = "color_scale_horizontal";
constexpr char kCorner[] = "color_scale_corner";
constexpr char kSize[] = "color_scale_size";
constexpr char kPointer[] = "wheel_zooms_to_pointer";

}  // namespace

const MapSettings &map_settings() { return current; }

void set_map_settings(const MapSettings &settings) {
  const MapSettings before = current;
  current = settings;
  if (!kept)
    return;
  /* only what changed: another of the programs may have set the rest */
  const std::unique_ptr<QSettings> store = open_store();
  if (current.scale_shown != before.scale_shown)
    store->setValue(kShown, current.scale_shown);
  if (current.scale_place.horizontal != before.scale_place.horizontal)
    store->setValue(kHorizontal, current.scale_place.horizontal);
  if (current.scale_place.corner != before.scale_place.corner)
    store->setValue(kCorner, static_cast<int>(current.scale_place.corner));
  if (current.scale_place.percent != before.scale_place.percent)
    store->setValue(kSize, current.scale_place.percent);
  if (current.zoom_to_pointer != before.zoom_to_pointer)
    store->setValue(kPointer, current.zoom_to_pointer);
}

void keep_map_settings(bool scale_shown, const QString &file) {
  kept = true;
  kept_file = file;
  const std::unique_ptr<QSettings> store = open_store();
  current = MapSettings();
  current.scale_shown = store->value(kShown, scale_shown).toBool();
  current.scale_place.horizontal = store->value(kHorizontal, current.scale_place.horizontal).toBool();
  const int corner = store->value(kCorner, static_cast<int>(current.scale_place.corner)).toInt();
  if (corner >= static_cast<int>(ScaleCorner::UpperLeft) && corner <= static_cast<int>(ScaleCorner::LowerRight))
    current.scale_place.corner = static_cast<ScaleCorner>(corner);
  const int percent = store->value(kSize, current.scale_place.percent).toInt();
  if (std::find(std::begin(kScaleSizes), std::end(kScaleSizes), percent) != std::end(kScaleSizes))
    current.scale_place.percent = percent;
  current.zoom_to_pointer = store->value(kPointer, current.zoom_to_pointer).toBool();
}

}  // namespace mbvq
