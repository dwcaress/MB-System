/*--------------------------------------------------------------------
 *    The MB-system:  WcdView.h  1/11/2026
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

#ifndef MBWCDVIEW_WCDVIEW_H
#define MBWCDVIEW_WCDVIEW_H

#include <QWidget>

#include "wcd_lasso.h"
#include "wcd_plot.h"

namespace wcd {

/* the widget that draws the swath: with QRhi (wcd_view_rhi.h) or with OpenGL (wcd_view_gl.h) */
class SwathDrawing {
 public:
  virtual ~SwathDrawing() = default;
  virtual void redraw() = 0;
};

/* the water column swath plot in the window: the plot and the widget that draws it, as the
   renderer's choice says (use_rhi(), wcd_plot.h: --renderer, else MB_RENDERER): with QRhi
   where it is built, unless legacy-gl asks for OpenGL where that is built too, and with
   OpenGL otherwise */
class WcdView : public QWidget {
  Q_OBJECT

 public:
  explicit WcdView(QWidget *parent = nullptr);
  ~WcdView() override;
  wcd::WcdPlot &plot() { return plot_; }
  /* draw again after the plot changed */
  void redraw();
  bool usesRhi() const { return rhi_; }
  /* in lasso mode the left button draws the lasso (see LassoEditor) instead of clicking */
  void setLassoMode(bool on);
  bool lassoMode() const { return lasso_mode_; }
  LassoEditor &lasso() { return lasso_; }
  const LassoEditor &lasso() const { return lasso_; }
  QWidget *drawingWidget() const { return drawing_widget_; }

 signals:
  void clicked(double across, double depth);
  void lassoChanged();

 protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

 private:
  wcd::WcdPlot plot_;
  QWidget *drawing_widget_ = nullptr;
  SwathDrawing *drawing_ = nullptr;
  bool rhi_ = false;
  LassoEditor lasso_;
  bool lasso_mode_ = false;
};

}  // namespace wcd

#endif
