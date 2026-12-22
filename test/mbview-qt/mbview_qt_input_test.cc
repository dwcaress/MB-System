/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_input_test.cc  11/29/2026
 *
 *    Copyright (c) 2026 by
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
 * The translation of Qt mouse events into the core's events
 * (mbvq::translate_event, mbvq::buttons_down), with no window: the left
 * button pressed with Shift stands for the middle button and pressed with
 * Control (Command on macOS) for the right button, for laptops and
 * trackpads without them, until its release.
 *
 *   mbview_qt_input_test   for ctest (QT_QPA_PLATFORM=offscreen)
 */

#include <QApplication>
#include <QMouseEvent>
#include <cstdio>
#include <string>

#include "mbv_input.h"
#include "mbvq_input.h"

namespace {

int failures = 0;

void check(bool ok, const std::string &what) {
  std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
    failures++;
}

const QPointF position(10.0, 20.0);

/* the core's event for a mouse event, and the buttons down as the core sees
   them; type MBV_INPUT_OTHER where the core takes no event */
struct Seen {
  int type;
  int button;
  int buttons;
};

Seen mouse(QEvent::Type type, Qt::MouseButton button, Qt::MouseButtons down,
           Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  const QMouseEvent qevent(type, position, position, button, down, modifiers);
  const int buttons = mbvq::buttons_down(&qevent);
  struct mbv_input_event event;
  if (!mbvq::translate_event(&qevent, 1.0, &event))
    return Seen{MBV_INPUT_OTHER, 0, buttons};
  return Seen{event.type, event.button, buttons};
}

std::string text(const Seen &seen) {
  return "type " + std::to_string(seen.type) + " button " + std::to_string(seen.button) + " buttons " +
         std::to_string(seen.buttons);
}

bool is(const Seen &seen, int type, int button, int buttons) {
  return seen.type == type && seen.button == button && seen.buttons == buttons;
}

}  // namespace

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  const QEvent::Type press = QEvent::MouseButtonPress, release = QEvent::MouseButtonRelease,
                     move = QEvent::MouseMove, dblclick = QEvent::MouseButtonDblClick;

  /* a plain left drag is button 1 */
  Seen a = mouse(press, Qt::LeftButton, Qt::LeftButton);
  Seen b = mouse(move, Qt::NoButton, Qt::LeftButton);
  Seen c = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 1, 1) && is(b, MBV_INPUT_MOTION, 0, 1) && is(c, MBV_INPUT_RELEASE, 1, 0),
        "a plain left drag is button 1 (" + text(a) + "; " + text(b) + "; " + text(c) + ")");

  /* Shift: the middle button, also after Shift is let go */
  a = mouse(press, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
  b = mouse(move, Qt::NoButton, Qt::LeftButton);
  c = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 2, 2) && is(b, MBV_INPUT_MOTION, 0, 2) && is(c, MBV_INPUT_RELEASE, 2, 0),
        "a left drag pressed with Shift is button 2 until its release, Shift let go meanwhile (" + text(a) + "; " +
            text(b) + "; " + text(c) + ")");

  /* Control: the right button, also where Shift is pressed meanwhile */
  a = mouse(press, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
  b = mouse(move, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
  c = mouse(release, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
  check(is(a, MBV_INPUT_PRESS, 3, 4) && is(b, MBV_INPUT_MOTION, 0, 4) && is(c, MBV_INPUT_RELEASE, 3, 0),
        "a left drag pressed with Control is button 3 until its release, Shift pressed meanwhile (" + text(a) +
            "; " + text(b) + "; " + text(c) + ")");

  /* both: Control wins */
  a = mouse(press, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier | Qt::ControlModifier);
  c = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 3, 4) && is(c, MBV_INPUT_RELEASE, 3, 0),
        "a left press with Shift and Control is button 3 (" + text(a) + "; " + text(c) + ")");

  /* the next plain press is button 1 again */
  a = mouse(press, Qt::LeftButton, Qt::LeftButton);
  c = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 1, 1) && is(c, MBV_INPUT_RELEASE, 1, 0),
        "a plain left press after an emulated one is button 1 again (" + text(a) + "; " + text(c) + ")");

  /* the real middle and right buttons keep their numbers whatever the
     modifiers, also with an emulated button held */
  a = mouse(press, Qt::MiddleButton, Qt::MiddleButton, Qt::ControlModifier);
  c = mouse(release, Qt::MiddleButton, Qt::NoButton, Qt::ControlModifier);
  Seen d = mouse(press, Qt::RightButton, Qt::RightButton, Qt::ShiftModifier);
  Seen e = mouse(release, Qt::RightButton, Qt::NoButton, Qt::ShiftModifier);
  check(is(a, MBV_INPUT_PRESS, 2, 2) && is(c, MBV_INPUT_RELEASE, 2, 0) && is(d, MBV_INPUT_PRESS, 3, 4) &&
            is(e, MBV_INPUT_RELEASE, 3, 0),
        "the middle and right buttons stay buttons 2 and 3 with Control or Shift (" + text(a) + "; " + text(c) +
            "; " + text(d) + "; " + text(e) + ")");
  a = mouse(press, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
  b = mouse(press, Qt::MiddleButton, Qt::LeftButton | Qt::MiddleButton);
  c = mouse(release, Qt::MiddleButton, Qt::LeftButton);
  d = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 3, 4) && is(b, MBV_INPUT_PRESS, 2, 6) && is(c, MBV_INPUT_RELEASE, 2, 4) &&
            is(d, MBV_INPUT_RELEASE, 3, 0),
        "the middle button pressed and released during a left drag pressed with Control: the left button stays "
        "button 3 (" + text(a) + "; " + text(b) + "; " + text(c) + "; " + text(d) + ")");

  /* a double click: Qt sends a quick second press at the same place as a
     double click, in place of the press; the core takes it as that press,
     of the button it chose, as it takes every press from X */
  a = mouse(press, Qt::LeftButton, Qt::LeftButton);
  b = mouse(release, Qt::LeftButton, Qt::NoButton);
  c = mouse(dblclick, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
  d = mouse(release, Qt::LeftButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 1, 1) && is(b, MBV_INPUT_RELEASE, 1, 0) && is(c, MBV_INPUT_PRESS, 2, 2) &&
            is(d, MBV_INPUT_RELEASE, 2, 0),
        "a double click whose second press has Shift: that press is a press of button 2, and its release is "
        "button 2 (" + text(a) + "; " + text(b) + "; " + text(c) + "; " + text(d) + ")");
  a = mouse(dblclick, Qt::MiddleButton, Qt::MiddleButton);
  b = mouse(release, Qt::MiddleButton, Qt::NoButton);
  check(is(a, MBV_INPUT_PRESS, 2, 2) && is(b, MBV_INPUT_RELEASE, 2, 0),
        "a double click of the middle button is a press of button 2 (" + text(a) + "; " + text(b) + ")");

  /* positions become physical pixels */
  const QMouseEvent scaled(press, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  struct mbv_input_event event;
  const bool taken = mbvq::translate_event(&scaled, 2.0, &event);
  mouse(release, Qt::LeftButton, Qt::NoButton);
  check(taken && event.x == 20 && event.y == 40,
        "positions are scaled by the device pixel ratio (" + std::to_string(event.x) + ", " +
            std::to_string(event.y) + ")");

  return failures == 0 ? 0 : 1;
}
