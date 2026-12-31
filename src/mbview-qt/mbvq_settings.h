/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_settings.h  12/31/2026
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
/*
 * What the menus of the map windows set and mbview itself does not know: the
 * colour scale (mbvq_scale.h) and what the mouse wheel zooms about
 * (mbvq::MapZoom). A new map starts with what was set last, and so does the
 * next run of a program that keeps it (keep_map_settings(), mbvq.h).
 */

#ifndef MBVIEW_QT_MBVQ_SETTINGS_H
#define MBVIEW_QT_MBVQ_SETTINGS_H

#include "mbvq_scale.h"

namespace mbvq {

struct MapSettings {
  bool scale_shown = false;
  ScalePlace scale_place;
  bool zoom_to_pointer = false; /* else to the centre of the view; for all maps */
};

const MapSettings &map_settings();
void set_map_settings(const MapSettings &settings);

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_SETTINGS_H */
