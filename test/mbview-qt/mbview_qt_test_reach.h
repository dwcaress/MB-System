/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_test_reach.h  12/30/2026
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
 * For the tests of the 3D soundings view: the ring that is its cursor in the
 * Erase and Restore modes, measured in the cursor's picture, and whether a
 * click changes the soundings inside the ring and no others. Lengths are
 * physical pixels.
 */

#ifndef MBVIEW_QT_TEST_REACH_H
#define MBVIEW_QT_TEST_REACH_H

#include <QApplication>
#include <QColor>
#include <QCursor>
#include <QImage>
#include <QMouseEvent>
#include <QPixmap>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mbview.h"
}
#include "mbvq_bridge.h"

namespace mbvq_test {

struct Ring {
  QColor color;        /* of its line; invalid: the cursor is no picture */
  double x = 0.0;      /* its middle, from the hot spot */
  double y = 0.0;
  double radius = 0.0; /* to the middle of its line */
  double width = 0.0;  /* from the nearest to the farthest pixel of its line */
  double dot = 0.0;    /* from its middle to that of its dot; NaN: no dot */
  bool whole = false;  /* nothing of it is cut off at the picture's edges */
};

inline Ring measure_ring(const QWidget *view) {
  Ring ring;
  const QCursor cursor = view->cursor();
  if (cursor.shape() != Qt::BitmapCursor)
    return ring;
  const QString platform = QGuiApplication::platformName();
  double ratio = view->devicePixelRatioF();
  /* macOS and Wayland show a cursor without QT_SCALE_FACTOR */
  const double factor = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble();
  if (factor > 0.0 && (platform == QStringLiteral("cocoa") || platform.startsWith(QStringLiteral("wayland"))))
    ratio /= factor;
  const QPixmap pixmap = cursor.pixmap();
  const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
  const double scale = ratio / pixmap.devicePixelRatio();
  /* the hot spot is in logical pixels, but under X11 in those of the picture */
  const QPointF hot = QPointF(cursor.hotSpot()) * (platform == QStringLiteral("xcb") ? 1.0 : ratio);

  /* the line and the dot are red or green, without blue, on white edges: how
     much of each pixel they cover, for a sum of positions or radii */
  struct Pixel {
    double x, y, covered;
  };
  std::vector<Pixel> line, dot;
  double most = 0.0;
  ring.whole = true;
  for (int iy = 0; iy < image.height(); iy++)
    for (int ix = 0; ix < image.width(); ix++) {
      const QRgb rgb = image.pixel(ix, iy);
      if (ix == 0 || iy == 0 || ix == image.width() - 1 || iy == image.height() - 1)
        ring.whole = ring.whole && qAlpha(rgb) == 0;
      const double covered = qAlpha(rgb) / 255.0 * (1.0 - qBlue(rgb) / 255.0);
      if (covered > most) {
        most = covered;
        ring.color = QColor(rgb);
      }
      const bool inner = std::hypot(ix + 0.5 - 0.5 * image.width(), iy + 0.5 - 0.5 * image.height()) < 0.2 * image.width();
      if (covered > 0.0)
        (inner ? dot : line).push_back({(ix + 0.5) * scale - hot.x(), (iy + 0.5) * scale - hot.y(), covered});
    }
  const auto middle = [](const std::vector<Pixel> &pixels) {
    double sum = 0.0, x = 0.0, y = 0.0;
    for (const Pixel &p : pixels) {
      sum += p.covered;
      x += p.covered * p.x;
      y += p.covered * p.y;
    }
    return QPointF(x / sum, y / sum);
  };
  const QPointF line_middle = middle(line), dot_middle = middle(dot);
  ring.x = line_middle.x();
  ring.y = line_middle.y();
  ring.dot = std::hypot(dot_middle.x() - ring.x, dot_middle.y() - ring.y);
  double sum = 0.0, nearest = 1.0e30, farthest = 0.0;
  for (const Pixel &p : line) {
    const double radius = std::hypot(p.x - ring.x, p.y - ring.y);
    sum += p.covered;
    ring.radius += p.covered * radius;
    if (p.covered > 0.5) {
      nearest = std::min(nearest, radius);
      farthest = std::max(farthest, radius);
    }
  }
  ring.radius /= sum;
  ring.width = farthest - nearest;
  return ring;
}

/* a whole ring of this colour and radius around the middle of the pixel under
   the mouse, with its dot there too; the fifth of a pixel is less than the
   distance between two soundings, which have whole pixels */
inline bool ring_fits(const Ring &ring, const QColor &color, double radius) {
  return ring.color == color && ring.whole && std::fabs(ring.radius - radius) < 0.2 && ring.width < 4.0 &&
         std::fabs(ring.x - 0.5) < 0.2 && std::fabs(ring.y - 0.5) < 0.2 && ring.dot < 0.2;
}

inline std::string ring_text(const Ring &ring) {
  if (!ring.color.isValid())
    return "no picture";
  char text[200];
  std::snprintf(text, sizeof(text), "%s, radius %.2f, middle %.2f %.2f from the hot spot, line %.1f wide, dot %.2f off%s",
                ring.color.name().toLatin1().constData(), ring.radius, ring.x, ring.y, ring.width, ring.dot,
                ring.whole ? "" : ", cut off");
  return text;
}

/* What clicks changed, against the ring put where they were made. */
struct Clicks {
  int inside = 0;   /* soundings inside the ring that the mode changes: good ones in Erase, flagged ones in Restore */
  int near_in = 0;  /* of these, less than 2 pixels from the ring */
  int near_out = 0; /* and the same outside the ring */
  int wrong = 0;    /* not changed inside the ring, or changed outside it */
};

/* A click of the left button at a pixel of the view (from its upper left
   corner) in the Erase or the Restore mode. Soundings on the ring itself, to a
   tenth of a pixel, are not compared. */
inline void click_ring(QWidget *view, const Ring &ring, bool erase, int x, int y,
                       const struct mb3dsoundings_struct &soundings, Clicks *clicks) {
  const double ratio = view->devicePixelRatioF();
  const int height = static_cast<int>(std::lround(view->height() * ratio));
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_screen_positions(0, &error);
  struct mbvq_soundings_state state;
  mbvq_c_soundings_state(&state);
  std::vector<char> before;
  for (int i = 0; i < soundings.num_soundings; i++)
    before.push_back(soundings.soundings[i].beamflag);
  const QPointF position(x / ratio, y / ratio);
  QMouseEvent press(QEvent::MouseButtonPress, position, view->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton,
                    Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), Qt::LeftButton, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(view, &release);
  for (int i = 0; i < soundings.num_soundings; i++) {
    const struct mb3dsoundings_sounding_struct &s = soundings.soundings[i];
    /* the middle of the sounding's pixel, whose rows the core counts from the bottom */
    const double from_ring =
        std::hypot(s.winx + 0.5 - (x + ring.x), height - 1 - s.winy + 0.5 - (y + ring.y)) - ring.radius;
    if (std::fabs(from_ring) < 0.1)
      continue;
    const bool changes = erase ? mb_beam_ok(before[i])
                               : !mb_beam_ok(before[i]) && !mb_beam_check_flag_null(before[i]) &&
                                     (state.view[MBVQ_SDG_VIEW_SECONDARY] || !mb_beam_check_flag_multipick(before[i]));
    const bool inside = from_ring < 0.0;
    if (changes) {
      clicks->inside += inside ? 1 : 0;
      clicks->near_in += inside && from_ring > -2.0 ? 1 : 0;
      clicks->near_out += !inside && from_ring < 2.0 ? 1 : 0;
    }
    clicks->wrong += (s.beamflag != before[i]) != (changes && inside) ? 1 : 0;
  }
}

/* Two clicks beside each of n soundings: the ring first just misses the
   sounding, then just holds it. */
inline Clicks click_beside(QWidget *view, const Ring &ring, bool erase, const struct mb3dsoundings_struct &soundings,
                           int n) {
  Clicks clicks;
  const int height = static_cast<int>(std::lround(view->height() * view->devicePixelRatioF()));
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_screen_positions(0, &error);
  for (int k = 0; k < n; k++)
    for (const double distance : {ring.radius + 1.0, ring.radius - 1.0}) {
      const struct mb3dsoundings_sounding_struct &s =
          soundings.soundings[(2 * k + 1) * (soundings.num_soundings / (2 * n))];
      click_ring(view, ring, erase, s.winx + static_cast<int>(std::lround(distance * std::cos(0.63 * k))),
                 height - 1 - s.winy + static_cast<int>(std::lround(distance * std::sin(0.63 * k))), soundings, &clicks);
    }
  return clicks;
}

inline std::string clicks_text(const Clicks &clicks) {
  return std::to_string(clicks.inside) + " soundings inside it, " + std::to_string(clicks.near_in) + " of them and " +
         std::to_string(clicks.near_out) + " others less than 2 pixels from it, " + std::to_string(clicks.wrong) +
         " wrong";
}

}  // namespace mbvq_test

#endif /* MBVIEW_QT_TEST_REACH_H */
