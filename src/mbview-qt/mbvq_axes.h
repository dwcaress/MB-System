/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_axes.h  12/14/2026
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
 * The orientation of a view, drawn over its lower left corner: in a 3D view
 * an axis triad, X (east) red, Y (north) green and Z (up) blue, as shaded
 * arrows that turn as the view's camera turns the scene. They point where
 * the axes point on the screen and are as long there as a step along each
 * axis, as the view shows the scene (the 3D soundings view stretches its
 * picture to the view's shape, as the Motif mbeditviz does, and draws the
 * edges of its box so): an arrow tilted towards or away from the viewer is
 * shorter, down to its tip seen end on, and so is one along the direction
 * in which the view squeezes its picture; their shafts and cones keep their
 * width. Two arrows that point the same way on the screen (looking due
 * north, Y away from the viewer and Z towards it) lie one over the other,
 * their letters side by side. A map's axes are those at the place of the map
 * seen at the centre of the view (at the grid's nearest edge where that
 * place lies beyond it), with true north; the 3D soundings view's X and Y
 * are the east and north of the UTM grid that mbeditviz shows the soundings
 * in (grid north, which differs from true north by the grid convergence away
 * from the zone's central meridian). In a 2D map a north arrow, which points
 * to true north (in a projected display it leans by the grid convergence).
 * The map windows and the 3D soundings window show it on their View menu.
 *
 * QPainter paints the picture (axes_picture()), and each view draws it as
 * the last thing in its frames, after the axes of the frame's camera
 * (AxesPainter, which every map and 3D soundings view of the backends has:
 * view_axes(), mbvq_backend.h): the QRhi views as one textured quad in their
 * render pass, the OpenGL views with glDrawPixels at the end of paintGL(),
 * the null views with QPainter. A widget of its own over the view would cost
 * every frame in which the axes turn another composition of the window by
 * Qt: an ordinary child widget an upload of the window's buffer over the
 * whole view (4.6 ms more per frame of a 2380 x 1600 pixel view on Metal),
 * a QRhiWidget stacked on top of the view a frame of its own that waits for
 * the GPU (about 2.5 ms more with its picture). Drawn in the view's own
 * frame, a frame in which the axes turn costs the time of a new picture
 * (0.15 ms at ratio 2 on an Apple M3 Max) and its upload, and a frame in
 * which they do not turn nothing measurable.
 *
 * The picture is made again only when the axes would move by a quarter of a
 * physical pixel or more; the axes are shown where a program turns them on
 * (set_axes_default(), mbvq.h) and the View menus switch them.
 */

#ifndef MBVIEW_QT_MBVQ_AXES_H
#define MBVIEW_QT_MBVQ_AXES_H

#include <QImage>
#include <QRect>
#include <QSize>
#include <functional>
#include <utility>

#include "mbvq_bridge.h"

namespace mbvq {

/* fills the axes of a view and says whether there are any */
using AxesSource = std::function<bool(struct mbvq_axes *)>;

/* The picture of axes (a triad in 3D, a north arrow in 2D), pixels in size
   at ratio physical pixels per logical pixel, centred: premultiplied RGBA
   (QImage::Format_RGBA8888_Premultiplied), transparent where nothing is
   drawn; fully transparent without axes. Its rows top down, or bottom up
   (as OpenGL takes them) with bottom_up. */
QImage axes_picture(const struct mbvq_axes *axes, QSize pixels, double ratio, bool bottom_up = false);

/* A picture over a view as painted (premultiplied ARGB32) at ratio, as the
   views draw it: premultiplied RGBA8888, its rows top down, or bottom up with
   bottom_up. */
QImage texture_picture(const QImage &painted, double ratio, bool bottom_up);

/* Where a view of pixels in size (physical pixels) at ratio draws the
   picture: a square of 104 logical pixels, 4 from the left and lower edges,
   in physical pixels from the upper left corner of the view. */
QRect axes_rect(QSize pixels, double ratio);

/* The change of a component of axes (an eye coordinate of east, north or
   up, or a pixel scale) from which a picture of them at ratio is made again
   (AxesPainter::picture()): it moves an arrow by about a quarter of a
   physical pixel, a letter by at most about twice that. Sized for the
   fastest turn: in a 3D view by the smaller pixel scale (an arrow along the
   direction in which a view squeezes its picture turns fastest), whatever
   the axes' directions; in a 2D view by the length of north on the screen
   (short where north points mostly towards or away from the viewer, as near
   the edge of a globe), smaller still in a view that stretches its
   picture. */
double axes_still(const struct mbvq_axes &axes, double ratio);

/* The axes of a view and their picture. The view takes the picture in each
   frame, after its camera is set, and draws it at axes_rect(). */
class AxesPainter {
 public:
  void set_source(AxesSource source) { source_ = std::move(source); }
  void set_shown(bool shown) { shown_ = shown; }
  bool shown() const { return shown_; }
  /* The picture of the axes now at ratio, rows bottom up with bottom_up;
     null while they are not shown or there are none. It is made again only
     when a component changed by axes_still() or more since the last one (or
     ratio, bottom_up or the display changed); otherwise the same image
     (QImage::cacheKey()) comes back. */
  QImage picture(double ratio, bool bottom_up);
  /* for tests: the pictures made, and the axes of the last one (false if
     none was made) */
  int pictures() const { return pictures_; }
  bool drawn(struct mbvq_axes *axes) const;

 private:
  AxesSource source_;
  bool shown_ = false;
  QImage picture_;
  struct mbvq_axes axes_ = {};
  bool valid_ = false;
  double ratio_ = 0.0;
  bool bottom_up_ = false;
  int pictures_ = 0;
};

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_AXES_H */
