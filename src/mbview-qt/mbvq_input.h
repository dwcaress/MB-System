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
 * events of mbv_input.h, and the mouse-wheel zoom of the map views, shared
 * by all backends.
 */

#ifndef MBVIEW_QT_MBVQ_INPUT_H
#define MBVIEW_QT_MBVQ_INPUT_H

#include <QTimer>
#include <cstddef>
#include <functional>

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

/* The zoom of a map view with the mouse wheel, or with a pinch on a
   trackpad, which the core does not have: in every mouse mode, about the
   centre of the view, as the zoom drag of the Pan & Zoom mode, or the place
   under the pointer, as the Mouse menu says (mbvq_settings.h). A notch of the
   wheel turned away from the user makes the map larger by a quarter, turned
   back smaller by as much; the smaller steps of trackpads and finer wheels
   zoom by their part of a notch. The steps that follow each other are one
   turn of the wheel, which ends when no step came for a quarter of a second
   or a button is pressed. */
class MapZoom {
 public:
  /* changed is called when a turn begins (true) and ends, for a view that
     draws differently meanwhile; it may be empty */
  explicit MapZoom(size_t instance, std::function<void(bool)> changed = nullptr);
  ~MapZoom();
  MapZoom(const MapZoom &) = delete;
  MapZoom &operator=(const MapZoom &) = delete;
  /* An event of the view, before the view handles it. True for the wheel and
     the pinch, which end here, also where they do not zoom: before the view
     has drawn (ready), while a mouse button is down (the middle one often is
     the wheel), and for what a trackpad sends after the fingers left it.
     Other events belong to the view. */
  bool event(QEvent *qevent, double device_pixel_ratio, bool ready);
  /* whether the wheel turns over any map: the background work of the maps
     waits meanwhile (mbvq_c_work) */
  static bool turning() { return turns_ > 0; }

 private:
  void end();

  size_t instance_;
  std::function<void(bool)> changed_;
  QTimer rest_;
  bool active_ = false;
  static int turns_; /* the maps with a turn */
};

/* A translated event of the 3D soundings view, for the core unless the
   lasso of the soundings window takes it (mbvq_soundings.cc): the backends'
   soundings views call this in place of mb3dsoundings_input(). */
void soundings_input(const struct mbv_input_event *event);

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_INPUT_H */
