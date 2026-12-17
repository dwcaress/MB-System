/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_test_axes.h  12/15/2026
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
 * What mbview_qt_test and mbview_qt_soundings_test check of the axes a view
 * draws over its lower left corner (mbvq_axes.h): their place and picture in
 * the view's picture, for every backend.
 */

#ifndef MBVIEW_QT_TEST_AXES_H
#define MBVIEW_QT_TEST_AXES_H

#include <QImage>
#include <QPainter>
#include <QRect>
#include <QString>
#include <QWidget>
#include <cstdlib>
#include <functional>

#include "mbvq_axes.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"

namespace mbvq_test {

struct AxesDrawn {
  struct mbvq_axes axes = {}; /* the axes of the picture the view drew */
  int differ = -1;            /* pixels in the corner off (-1: no axes or no picture) */
  int painted = 0;            /* pixels of the axes' picture more than half opaque */
  int outside = 0;            /* pixels changed outside the corner */
  int changed = 0;            /* pixels changed between the two pictures without the axes */
};

/* The axes over a view, shown for this check and set back afterwards: the
   view's picture with them against its pictures without them, before and
   after (grab: new frames of the same drawing, for a view that does not draw
   its own widget's picture). Outside axes_rect() nothing may change. In it,
   the picture with them must be the picture of the axes the view drew
   (AxesPainter::drawn(), painted again here with axes_picture(), rows top
   down) over the picture without them, blended with the colours
   premultiplied by alpha, to within two steps per colour byte. name: of the
   pictures saved with MBVIEW_QT_TEST_AXES. */
inline AxesDrawn axes_drawn(QWidget *view, const std::function<QImage(QWidget *)> &grab, const char *name) {
  AxesDrawn result;
  mbvq::AxesPainter *axes = view != nullptr ? mbvq::view_axes(view) : nullptr;
  if (axes == nullptr)
    return result;
  const auto picture = [view, &grab]() {
    QImage image = grab(view);
    if (image.isNull())
      image = view->grab().toImage();
    return image.convertToFormat(QImage::Format_RGB32);
  };
  const bool shown = axes->shown();
  axes->set_shown(false);
  const QImage without = picture();
  axes->set_shown(true);
  const QImage with = picture();
  const bool there = axes->drawn(&result.axes);
  axes->set_shown(false);
  const QImage again = picture();
  axes->set_shown(shown);
  if (!there || without.isNull() || with.size() != without.size() || again.size() != without.size())
    return result;

  const double ratio = view->devicePixelRatioF();
  const QRect corner = mbvq::axes_rect(without.size(), ratio);
  const QImage expected = mbvq::axes_picture(&result.axes, corner.size(), ratio);
  /* with MBVIEW_QT_TEST_AXES=directory: the corner with the axes and the
     picture the check expects there */
  if (const char *save = std::getenv("MBVIEW_QT_TEST_AXES")) {
    const QString to = QString::fromLocal8Bit(save) + QStringLiteral("/") + QString::fromLatin1(name);
    with.copy(corner).save(to + QStringLiteral("_drawn.png"));
    QImage composed = without.copy(corner).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&composed);
    painter.drawImage(0, 0, expected);
    painter.end();
    composed.save(to + QStringLiteral("_expected.png"));
  }
  result.differ = 0;
  for (int y = 0; y < without.height(); y++)
    for (int x = 0; x < without.width(); x++) {
      const QRgb under = without.pixel(x, y), over = with.pixel(x, y);
      result.changed += again.pixel(x, y) != under ? 1 : 0;
      if (!corner.contains(x, y)) {
        result.outside += over != under ? 1 : 0;
        continue;
      }
      /* the picture's bytes R, G, B and A, premultiplied */
      const uchar *p = expected.constScanLine(y - corner.top()) + 4 * (x - corner.left());
      const int below[3] = {qRed(under), qGreen(under), qBlue(under)};
      const int drawn[3] = {qRed(over), qGreen(over), qBlue(over)};
      bool off = false;
      for (int c = 0; c < 3; c++)
        off = off || std::abs(drawn[c] - (p[c] + (255 - p[3]) * below[c] / 255)) > 2;
      result.differ += off ? 1 : 0;
      result.painted += p[3] > 128 ? 1 : 0;
    }
  return result;
}

/* the part of a view's picture under the axes (axes_rect()), at the
   picture's pixel ratio */
inline QImage axes_corner(const QImage &picture) {
  const double ratio = picture.devicePixelRatio();
  QImage corner = picture.copy(mbvq::axes_rect(picture.size(), ratio));
  corner.setDevicePixelRatio(ratio);
  return corner;
}

}  // namespace mbvq_test

#endif
