/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_backend_null.cc  11/7/2026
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
 * Null backend: draws nothing. The core keeps glx_init false, so it skips
 * all drawing, while every other part (mouse modes, background work, labels)
 * runs as usual. Terrain picks are found on the CPU (mbvq_pick_cpu.c), so
 * the mouse modes pick as with a drawing backend. For tests without a
 * display.
 */

#include <QEvent>
#include <QPainter>
#include <QWidget>
#include <cmath>

#include "mbv_input.h"
#include "mbv_render.h"
#include "mbvq_axes.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"
#include "mbvq_input.h"
#include "mbvq_scale.h"

namespace mbvq {
namespace null_backend {

namespace {

/* a picture over a view at a rectangle in physical pixels */
void draw_picture(QPainter *painter, const QImage &picture, QRect at, double ratio) {
  if (!picture.isNull() && !at.isEmpty())
    painter->drawImage(QRectF(at.left() / ratio, at.top() / ratio, at.width() / ratio, at.height() / ratio), picture);
}

QSize physical_size(const QWidget *view) {
  const double ratio = view->devicePixelRatioF();
  return QSize(static_cast<int>(std::lround(view->width() * ratio)), static_cast<int>(std::lround(view->height() * ratio)));
}

/* the axes' picture over the lower left corner of a view (mbvq_axes.h) */
void draw_axes(QPainter *painter, const QWidget *view, AxesPainter *axes) {
  const double ratio = view->devicePixelRatioF();
  draw_picture(painter, axes->picture(ratio, false), axes_rect(physical_size(view), ratio), ratio);
}

/* the colour scale's over its corner of a map (mbvq_scale.h), beside the axes
   where they are shown */
void draw_scale(QPainter *painter, const QWidget *view, ScalePainter *scale, bool axes) {
  const double ratio = view->devicePixelRatioF();
  const QSize pixels = physical_size(view);
  const QImage picture = scale->picture(pixels, ratio, false);
  draw_picture(painter, picture, scale_rect(pixels, picture.size(), ratio, scale->place(), axes), ratio);
}

class NullMapView final : public QWidget {
 public:
  NullMapView(size_t instance, QWidget *parent) : QWidget(parent), instance_(instance), zoom_(instance) {
    setFocusPolicy(Qt::StrongFocus);
  }
  AxesPainter *axes() { return &axes_; }
  ScalePainter *scale() { return &scale_; }

 protected:
  void resizeEvent(QResizeEvent *) override {
    mbvq_c_resize(instance_, static_cast<int>(std::lround(width() * devicePixelRatioF())),
                  static_cast<int>(std::lround(height() * devicePixelRatioF())));
  }
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.fillRect(rect(), palette().window());
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("(no renderer)"));
    draw_axes(&painter, this, &axes_);
    draw_scale(&painter, this, &scale_, axes_.shown());
  }
  bool event(QEvent *qevent) override {
    if (zoom_.event(qevent, devicePixelRatioF(), true))
      return true;
    struct mbv_input_event event;
    if (translate_event(qevent, devicePixelRatioF(), &event)) {
      mbvq_c_input(instance_, &event);
      return true;
    }
    return QWidget::event(qevent);
  }

 private:
  size_t instance_;
  MapZoom zoom_;
  AxesPainter axes_;
  ScalePainter scale_;
};

/* The 3D soundings view: nothing is drawn, so mb3dsoundings_plot() stores no
   screen positions; the pick, erase, grab and info functions fill them for the
   current camera with mb3dsoundings_screen_positions(). */
class NullSoundingsView final : public QWidget {
 public:
  explicit NullSoundingsView(QWidget *parent) : QWidget(parent) { setFocusPolicy(Qt::StrongFocus); }
  AxesPainter *axes() { return &axes_; }

 protected:
  void resizeEvent(QResizeEvent *) override {
    mbvq_c_soundings_resize(static_cast<int>(std::lround(width() * devicePixelRatioF())),
                            static_cast<int>(std::lround(height() * devicePixelRatioF())));
  }
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.fillRect(rect(), palette().window());
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("(no renderer)"));
    draw_axes(&painter, this, &axes_);
  }
  bool event(QEvent *qevent) override {
    struct mbv_input_event event;
    if (translate_event(qevent, devicePixelRatioF(), &event)) {
      soundings_input(&event);
      return true;
    }
    return QWidget::event(qevent);
  }

 private:
  AxesPainter axes_;
};

bool defer_draw(int view, size_t instance, int rez) {
  (void)view;
  (void)instance;
  (void)rez;
  return true;
}

}  // namespace

void install() {
  const struct mbv_render_ops ops = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, defer_draw,
                                     mbvq_pick_cpu_terrain, mbvq_pick_cpu_viewbounds};
  mbv_render_set_ops(&ops);
}

QWidget *create_map_view(size_t instance, QWidget *parent) { return new NullMapView(instance, parent); }

QWidget *create_profile_view(size_t instance, QWidget *parent) {
  /* nothing is drawn; the size is still passed on as for a drawing */
  auto *view = new QWidget(parent);
  (void)instance;
  return view;
}

QWidget *create_soundings_view(QWidget *parent) { return new NullSoundingsView(parent); }

AxesPainter *view_axes(QWidget *view) {
  if (auto *map = dynamic_cast<NullMapView *>(view))
    return map->axes();
  if (auto *soundings = dynamic_cast<NullSoundingsView *>(view))
    return soundings->axes();
  return nullptr;
}

ScalePainter *view_scale(QWidget *view) {
  auto *map = dynamic_cast<NullMapView *>(view);
  return map != nullptr ? map->scale() : nullptr;
}

}  // namespace null_backend
}  // namespace mbvq
