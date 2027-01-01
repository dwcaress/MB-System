/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_scale.h  12/31/2026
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
 * The colour scale of a map, drawn over a corner of its view: the colours of
 * the grid shown, without shading, as an upright bar with the largest value at
 * its top or a lying one with it at its right end, the values at its ends and
 * round values between them, under the name of the grid shown (the topography,
 * its slope or the overlay). With histogram equalization every colour of the
 * table has the same length on the bar, whose values then rise unevenly, and
 * "equalized" is written under or beside the name. Where values beyond the
 * range have a colour of their own (slopes steeper than it), the bar ends in
 * a tip of that colour. A light panel keeps the scale readable over the map.
 * The View menu of the map windows shows and hides it, places it and sets its
 * size.
 *
 * QPainter paints the picture (scale_picture()), and each view draws it last
 * in its frames, as it draws the axes (mbvq_axes.h). The core gives the
 * colours and values (mbvq_c_scale(), mbvq_bridge.h) in about 5
 * microseconds, so every frame compares them, and the picture is made again
 * only when they, the view's size or its pixel ratio changed. A view too
 * small for the scale draws none.
 */

#ifndef MBVIEW_QT_MBVQ_SCALE_H
#define MBVIEW_QT_MBVQ_SCALE_H

#include <QImage>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <functional>
#include <utility>
#include <vector>

#include "mbvq_bridge.h"

namespace mbvq {

/* fills the colour scale of a view and says whether there is one */
using ScaleSource = std::function<bool(struct mbvq_scale *)>;

/* how a scale stands in a view: upright or lying, in which corner, and its
   size in percent, one of those in the View menu */
enum class ScaleCorner { UpperLeft, UpperRight, LowerLeft, LowerRight };
constexpr int kScaleSizes[] = {50, 100, 200};
struct ScalePlace {
  bool horizontal = false;
  ScaleCorner corner = ScaleCorner::UpperRight;
  int percent = 100;
};

/* a value written beside the bar: its place along it, from 0 at the lower to
   1 at the upper end, and its text */
struct ScaleTick {
  double place;
  QString text;
};

/* how a scale is laid out, in logical pixels: its panel, the bar and the
   first baselines of the texts from the panel's upper left corner; the title
   begins at the bar's left edge */
struct ScaleLayout {
  bool horizontal = false;
  int percent = 100; /* its size */
  QSizeF panel;
  QRectF bar;
  QString title;
  QString note; /* "equalized", or empty */
  double title_baseline = 0.0;
  double note_left = 0.0;
  double note_baseline = 0.0;
  std::vector<ScaleTick> ticks; /* the two ends first */
};

/* The layout of a scale in a view of a size in logical pixels. All its
   measures go with its size, but its letters get no smaller than can be read,
   and the bar no longer than the view has room for. A view without room for
   that size gets the next smaller one, and false where it has none for any. */
bool scale_layout(const struct mbvq_scale &scale, QSizeF view, const ScalePlace &place, ScaleLayout *layout);

/* The picture of a scale for a view of pixels in size (physical pixels) at
   ratio physical pixels per logical pixel: premultiplied RGBA
   (QImage::Format_RGBA8888_Premultiplied), its rows top down, or bottom up
   (as OpenGL takes them) with bottom_up; null if the view has no room. */
QImage scale_picture(const struct mbvq_scale &scale, QSize pixels, double ratio, const ScalePlace &place, bool bottom_up = false);

/* Where a view of pixels in size (physical pixels) at ratio draws a picture
   of a size: 8 logical pixels from the edges of its corner, in physical
   pixels from the upper left corner of the view. Where the view shows its
   axes (mbvq_axes.h) an upright scale stands above them and a lying one
   beside them, or the other way round where only that has room. Empty if the
   view has no room. */
QRect scale_rect(QSize pixels, QSize picture, double ratio, const ScalePlace &place, bool axes);

/* The colour scale of a view and its picture, which the view takes in each
   frame, after its nodes are coloured, and draws at scale_rect(). */
class ScalePainter {
 public:
  void set_source(ScaleSource source) { source_ = std::move(source); }
  void set_shown(bool shown) { shown_ = shown; }
  bool shown() const { return shown_; }
  void set_place(const ScalePlace &place);
  const ScalePlace &place() const { return place_; }
  /* The picture for a view of pixels in size at ratio, rows bottom up with
     bottom_up; null while the scale is not shown, there is none or the view
     has no room. While nothing changed, but for the size of a view that keeps
     the bar's length, the same image (QImage::cacheKey()) comes back. */
  QImage picture(QSize pixels, double ratio, bool bottom_up);
  /* for tests: the pictures made */
  int pictures() const { return pictures_; }

 private:
  ScaleSource source_;
  bool shown_ = false;
  ScalePlace place_;
  QImage picture_;
  struct mbvq_scale scale_ = {};
  bool valid_ = false; /* the rest is that of scale_, ratio_, bottom_up_ and place_ */
  bool fits_ = false;  /* the view, of the size view_, has room for a scale */
  QSizeF view_;
  ScaleLayout layout_; /* of picture_ */
  double ratio_ = 0.0;
  bool bottom_up_ = false;
  int pictures_ = 0;
};

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_SCALE_H */
