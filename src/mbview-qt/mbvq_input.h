/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_input.h  11/7/2026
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
 * The one translation of Qt mouse and key events into the toolkit-neutral
 * events of mbv_input.h, shared by all backends.
 */

#ifndef MBVIEW_QT_MBVQ_INPUT_H
#define MBVIEW_QT_MBVQ_INPUT_H

#include "mbv_input.h"

class QEvent;
class QMouseEvent;

namespace mbvq {

/* Translate a mouse or key event of a view whose pixels are scaled by
   device_pixel_ratio. Positions become physical pixels from the top left,
   as the core expects. Returns false for events the core does not take:
   other event types and buttons other than left, middle and right. A
   double click, which Qt sends in place of a quick second press at the same
   place, is passed on as that press.

   For laptops and trackpads without middle and right buttons, the left
   button pressed with Shift is the middle button (2) and pressed with
   Control the right button (3); Control wins when both are held. Qt calls
   the Command key Control on macOS, so there it is Command-click (a click
   with the Mac's Control key is a right-button press in Qt already). The
   button a left press stands for holds until the left button's release,
   whatever modifiers change meanwhile. */
bool translate_event(const QEvent *qevent, double device_pixel_ratio, struct mbv_input_event *event);

/* The buttons a mouse event reports down as the core sees them (bit 0
   left, 1 middle, 2 right), the left button as the button it stands for
   (translate_event): for a left press as its modifiers choose, otherwise as
   the last left press chose. */
int buttons_down(const QMouseEvent *mouse);

/* A translated event of the 3D soundings view, for the core unless the
   lasso of the soundings window takes it (mbvq_soundings.cc): the backends'
   soundings views call this in place of mb3dsoundings_input(). */
void soundings_input(const struct mbv_input_event *event);

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_INPUT_H */
