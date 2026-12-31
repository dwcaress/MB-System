/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_input.cc  11/7/2026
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

#include "mbvq_input.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <utility>

#include "mbvq_bridge.h"
#include "mbvq_settings.h"

namespace mbvq {

/* a notch of the wheel is 15 degrees, which Qt gives in eighths of a degree,
   and zooms as in the views of mbedit-qt and mbwcdview */
static const double kNotch = 120.0;
static const double kNotchFactor = 1.25;
/* a turn of the wheel ends this long after its last step */
static const int kRestMs = 250;

/* The core's button (1, 2 or 3) that the left button stands for, set by
   each left press. The release goes to the view of the press (Qt's
   implicit grab), and there is one pointer, so one value serves the
   process. */
static int left_button = 1;

/* the button a left press with these modifiers stands for */
static int left_button_for(Qt::KeyboardModifiers modifiers) {
  if (modifiers.testFlag(Qt::ControlModifier))
    return 3;
  if (modifiers.testFlag(Qt::ShiftModifier))
    return 2;
  return 1;
}

static bool left_press(const QMouseEvent *mouse) {
  return (mouse->type() == QEvent::MouseButtonPress || mouse->type() == QEvent::MouseButtonDblClick) &&
         mouse->button() == Qt::LeftButton;
}

static int button_number(const QMouseEvent *mouse) {
  switch (mouse->button()) {
  case Qt::LeftButton:
    if (left_press(mouse))
      left_button = left_button_for(mouse->modifiers());
    return left_button;
  case Qt::MiddleButton:
    return 2;
  case Qt::RightButton:
    return 3;
  default:
    return 0;
  }
}

bool translate_event(const QEvent *qevent, double device_pixel_ratio, struct mbv_input_event *event) {
  *event = mbv_input_event{MBV_INPUT_OTHER, 0, 0, 0, 0};
  switch (qevent->type()) {
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonDblClick:
  case QEvent::MouseButtonRelease:
  case QEvent::MouseMove: {
    const auto *mouse = static_cast<const QMouseEvent *>(qevent);
    if (qevent->type() == QEvent::MouseMove) {
      /* the core gets motion only while a button is down, as from Motif */
      if (mouse->buttons() == Qt::NoButton)
        return false;
      event->type = MBV_INPUT_MOTION;
    }
    else {
      event->button = button_number(mouse);
      if (event->button == 0)
        return false;
      /* a quick second press at the same place comes as a double click, in
         place of the press: a press for the core, as every press from X */
      event->type = qevent->type() == QEvent::MouseButtonRelease ? MBV_INPUT_RELEASE : MBV_INPUT_PRESS;
    }
    event->x = static_cast<int>(std::lround(mouse->position().x() * device_pixel_ratio));
    event->y = static_cast<int>(std::lround(mouse->position().y() * device_pixel_ratio));
    return true;
  }
  case QEvent::KeyPress:
  case QEvent::KeyRelease: {
    /* auto-repeated keys come as press and release pairs, as from X */
    const auto *key = static_cast<const QKeyEvent *>(qevent);
    event->type = qevent->type() == QEvent::KeyPress ? MBV_INPUT_KEYPRESS : MBV_INPUT_KEYRELEASE;
    const QString text = key->text();
    event->key = text.isEmpty() ? 0 : text.at(0).toLatin1();
    return true;
  }
  default:
    return false;
  }
}

int buttons_down(const QMouseEvent *mouse) {
  const Qt::MouseButtons down = mouse->buttons();
  int buttons = (down.testFlag(Qt::MiddleButton) ? 2 : 0) | (down.testFlag(Qt::RightButton) ? 4 : 0);
  if (down.testFlag(Qt::LeftButton))
    buttons |= 1 << ((left_press(mouse) ? left_button_for(mouse->modifiers()) : left_button) - 1);
  return buttons;
}

int MapZoom::turns_ = 0;

MapZoom::MapZoom(size_t instance, std::function<void(bool)> changed)
    : instance_(instance), changed_(std::move(changed)) {
  rest_.setSingleShot(true);
  rest_.setInterval(kRestMs);
  rest_.callOnTimeout([this] { end(); });
}

MapZoom::~MapZoom() {
  /* a view that goes within a turn: nothing left to draw */
  if (active_)
    turns_--;
}

bool MapZoom::event(QEvent *qevent, double device_pixel_ratio, bool ready) {
  double factor = 1.0;
  QPointF position;
  switch (qevent->type()) {
  case QEvent::Wheel: {
    const auto *wheel = static_cast<const QWheelEvent *>(qevent);
    if (wheel->buttons() == Qt::NoButton && wheel->phase() != Qt::ScrollMomentum)
      factor = std::pow(kNotchFactor, wheel->angleDelta().y() / kNotch);
    position = wheel->position();
    break;
  }
  case QEvent::NativeGesture: {
    const auto *gesture = static_cast<const QNativeGestureEvent *>(qevent);
    if (gesture->gestureType() != Qt::ZoomNativeGesture)
      return false;
    /* the part by which the fingers moved apart or, negative, together */
    if (gesture->buttons() == Qt::NoButton)
      factor = std::max(0.5, 1.0 + gesture->value());
    position = gesture->position();
    break;
  }
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonDblClick:
    end();
    return false;
  default:
    return false;
  }
  qevent->accept();
  if (!ready || factor == 1.0 ||
      !mbvq_c_zoom(instance_, factor, map_settings().zoom_to_pointer,
                   static_cast<int>(std::lround(position.x() * device_pixel_ratio)),
                   static_cast<int>(std::lround(position.y() * device_pixel_ratio))))
    return true;
  if (!active_) {
    active_ = true;
    turns_++;
    if (changed_)
      changed_(true);
  }
  rest_.start();
  return true;
}

void MapZoom::end() {
  if (!active_)
    return;
  active_ = false;
  turns_--;
  rest_.stop();
  if (changed_)
    changed_(false);
  mbvq_c_zoom_end(instance_);
}

}  // namespace mbvq
