/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_backend_gl.cc  11/7/2026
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
 * Legacy OpenGL backend: the map view is a QOpenGLWidget with a 2.1
 * compatibility context, in which the mbview drawing functions run
 * unchanged.
 *
 * - The core draws only inside paintGL(). A plot request from anywhere
 *   else is queued (defer_draw) and painted in order, so that
 *   mbview_plotlowhigh() gives a low then a high resolution paint.
 * - Mouse and key events reach the core inside a pick scope: the context
 *   is current and a private framebuffer without multisampling is bound,
 *   because mbview_findpointrez() draws colour-coded triangles and reads
 *   them back. The widget's own framebuffer is bound again afterwards.
 * - data->width and data->height are physical pixels.
 * - The 3D soundings view also draws only inside paintGL(). Its picks use
 *   the screen positions that mb3dsoundings_plot() stores for each sounding
 *   (gluProject), so its mouse and key events need no context. gl_width and
 *   gl_height are physical pixels.
 */

#include <QApplication>
#include <QEvent>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLWidget>
#include <QSurfaceFormat>
#include <cmath>
#include <deque>
#include <memory>

#include "mbv_gl.h"
#include "mbv_input.h"
#include "mbv_render.h"
#include "mbvq_axes.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"
#include "mbvq_input.h"
#include "mbvq_scale.h"

namespace mbvq {
namespace gl_backend {

namespace {

class GlMapView final : public QOpenGLWidget {
 public:
  GlMapView(size_t instance, QWidget *parent);
  ~GlMapView() override;
  /* queue a drawing at resolution rez; false if it must be drawn now */
  bool defer(int rez);
  AxesPainter *axes() { return &axes_; }
  ScalePainter *scale() { return &scale_; }

 protected:
  void initializeGL() override;
  void resizeGL(int width, int height) override;
  void paintGL() override;
  bool event(QEvent *qevent) override;

 private:
  int pixel_width() const { return static_cast<int>(std::lround(width() * devicePixelRatioF())); }
  int pixel_height() const { return static_cast<int>(std::lround(height() * devicePixelRatioF())); }
  void deliver(const struct mbv_input_event &event);
  /* free the OpenGL objects of this view while its context still exists */
  void release_gl();

  size_t instance_;
  std::deque<int> queue_;
  bool painting_ = false;
  std::unique_ptr<QOpenGLFramebufferObject> pick_fbo_;
  MapZoom zoom_;
  AxesPainter axes_;
  ScalePainter scale_;
};

GlMapView *views[MBVQ_MAX_WINDOWS] = {};

/* The profile view: mbview_plotprofile() draws only inside paintGL(); its
   size is the profile drawing size (prwidth, prheight). No input, as in Motif. */
class GlProfileView final : public QOpenGLWidget {
 public:
  GlProfileView(size_t instance, QWidget *parent);
  ~GlProfileView() override;
  bool defer();

 protected:
  void resizeGL(int width, int height) override;
  void paintGL() override;

 private:
  int pixel_width() const { return static_cast<int>(std::lround(width() * devicePixelRatioF())); }
  int pixel_height() const { return static_cast<int>(std::lround(height() * devicePixelRatioF())); }

  size_t instance_;
  bool painting_ = false;
};

GlProfileView *profile_views[MBVQ_MAX_WINDOWS] = {};

/* The 3D soundings view (one per program, as in Motif). */
class GlSoundingsView final : public QOpenGLWidget {
 public:
  explicit GlSoundingsView(QWidget *parent);
  ~GlSoundingsView() override;
  bool defer();
  AxesPainter *axes() { return &axes_; }

 protected:
  void resizeGL(int width, int height) override;
  void paintGL() override;
  bool event(QEvent *qevent) override;

 private:
  int pixel_width() const { return static_cast<int>(std::lround(width() * devicePixelRatioF())); }
  int pixel_height() const { return static_cast<int>(std::lround(height() * devicePixelRatioF())); }

  bool painting_ = false;
  AxesPainter axes_;
};

GlSoundingsView *soundings_view = nullptr;

/* After the core's drawing in a paintGL(): every pixel of the view opaque. The
   core clears with the alpha 0, which does not show elsewhere, but under
   Wayland a window whose frame Qt draws is transparent, and the view's
   background comes out black. Nothing on the other platforms. */
void make_opaque() {
  static const bool wayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
  if (!wayland)
    return;
  glPushAttrib(GL_COLOR_BUFFER_BIT | GL_SCISSOR_BIT);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glPopAttrib();
}

/* A picture (its rows bottom up) over a view of pixel_width x pixel_height at
   a rectangle, drawn last in its paintGL(): glDrawPixels with the colours
   premultiplied, the OpenGL state of the core's drawing saved and restored
   around it (OpenGL 1.1 only). */
void draw_picture(const QImage &picture, QRect at, int pixel_width, int pixel_height) {
  if (picture.isNull() || at.isEmpty())
    return;
  glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_VIEWPORT_BIT | GL_TRANSFORM_BIT |
               GL_PIXEL_MODE_BIT);
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glMatrixMode(GL_PROJECTION);
  glPushMatrix();
  glLoadIdentity();
  glMatrixMode(GL_MODELVIEW);
  glPushMatrix();
  glLoadIdentity();
  glViewport(0, 0, pixel_width, pixel_height);
  static const GLenum kOff[] = {GL_DEPTH_TEST, GL_LIGHTING,  GL_TEXTURE_2D,     GL_FOG,   GL_ALPHA_TEST,
                                GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_COLOR_LOGIC_OP, GL_DITHER};
  for (const GLenum capability : kOff)
    glDisable(capability);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glPixelZoom(1.0f, 1.0f);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
  glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
  /* the picture's lower left pixel on the window's pixel at.left(), at its
     bottom row counted from below */
  const int bottom = pixel_height - 1 - at.bottom();
  glRasterPos2f(-1.0f + 2.0f * static_cast<float>(at.left()) / static_cast<float>(pixel_width),
                -1.0f + 2.0f * static_cast<float>(bottom) / static_cast<float>(pixel_height));
  glDrawPixels(picture.width(), picture.height(), GL_RGBA, GL_UNSIGNED_BYTE, picture.constBits());
  glMatrixMode(GL_MODELVIEW);
  glPopMatrix();
  glMatrixMode(GL_PROJECTION);
  glPopMatrix();
  glPopClientAttrib();
  glPopAttrib();
}

/* the axes' picture (mbvq_axes.h) over the lower left corner of a view */
void draw_axes(AxesPainter *axes, int pixel_width, int pixel_height, double ratio) {
  draw_picture(axes->picture(ratio, true), axes_rect(QSize(pixel_width, pixel_height), ratio), pixel_width, pixel_height);
}

/* the colour scale's (mbvq_scale.h) over its corner of a map, beside the axes
   where they are shown */
void draw_scale(ScalePainter *scale, bool axes, int pixel_width, int pixel_height, double ratio) {
  const QSize pixels(pixel_width, pixel_height);
  const QImage picture = scale->picture(pixels, ratio, true);
  draw_picture(picture, scale_rect(pixels, picture.size(), ratio, scale->place(), axes), pixel_width, pixel_height);
}

GlSoundingsView::GlSoundingsView(QWidget *parent) : QOpenGLWidget(parent) {
  setFocusPolicy(Qt::StrongFocus);
  soundings_view = this;
}

GlSoundingsView::~GlSoundingsView() {
  if (soundings_view == this)
    soundings_view = nullptr;
}

bool GlSoundingsView::defer() {
  if (painting_)
    return false;
  update();
  return true;
}

void GlSoundingsView::resizeGL(int width, int height) {
  (void)width;
  (void)height;
  mbvq_c_soundings_resize(pixel_width(), pixel_height());
}

void GlSoundingsView::paintGL() {
  glViewport(0, 0, pixel_width(), pixel_height());
  painting_ = true;
  mbvq_c_soundings_plot();
  painting_ = false;
  make_opaque();
  draw_axes(&axes_, pixel_width(), pixel_height(), devicePixelRatioF());
}

bool GlSoundingsView::event(QEvent *qevent) {
  struct mbv_input_event event;
  if (translate_event(qevent, devicePixelRatioF(), &event)) {
    /* nothing is drawn before the first paint, so nothing can be picked */
    if (isValid())
      soundings_input(&event);
    return true;
  }
  return QOpenGLWidget::event(qevent);
}

GlProfileView::GlProfileView(size_t instance, QWidget *parent) : QOpenGLWidget(parent), instance_(instance) {
  profile_views[instance_] = this;
}

GlProfileView::~GlProfileView() {
  if (profile_views[instance_] == this)
    profile_views[instance_] = nullptr;
}

bool GlProfileView::defer() {
  if (painting_)
    return false;
  update();
  return true;
}

void GlProfileView::resizeGL(int width, int height) {
  (void)width;
  (void)height;
  mbvq_c_profile_resize(instance_, pixel_width(), pixel_height());
}

void GlProfileView::paintGL() {
  glViewport(0, 0, pixel_width(), pixel_height());
  glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  painting_ = true;
  mbvq_c_plotprofile(instance_);
  painting_ = false;
  make_opaque();
}

GlMapView::GlMapView(size_t instance, QWidget *parent) : QOpenGLWidget(parent), instance_(instance), zoom_(instance) {
  setFocusPolicy(Qt::StrongFocus);
  views[instance_] = this;
}

GlMapView::~GlMapView() {
  views[instance_] = nullptr;
  release_gl();
}

void GlMapView::initializeGL() {
  connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] { release_gl(); }, Qt::DirectConnection);
}

void GlMapView::release_gl() {
  if (!pick_fbo_)
    return;
  makeCurrent();
  pick_fbo_.reset();
  doneCurrent();
}

bool GlMapView::defer(int rez) {
  if (painting_)
    return false;
  if (queue_.empty() || queue_.back() != rez)
    queue_.push_back(rez);
  update();
  return true;
}

void GlMapView::resizeGL(int width, int height) {
  (void)width;
  (void)height;
  mbvq_c_resize(instance_, pixel_width(), pixel_height());
}

void GlMapView::paintGL() {
  int rez = mbvq_c_lastdrawrez(instance_);
  if (!queue_.empty()) {
    rez = queue_.front();
    queue_.pop_front();
  }
  if (rez == MBVQ_REZ_NONE)
    rez = MBVQ_REZ_LOW;
  glViewport(0, 0, pixel_width(), pixel_height());
  painting_ = true;
  mbvq_c_plot(instance_, rez);
  painting_ = false;
  make_opaque();
  draw_axes(&axes_, pixel_width(), pixel_height(), devicePixelRatioF());
  draw_scale(&scale_, axes_.shown(), pixel_width(), pixel_height(), devicePixelRatioF());
  if (!queue_.empty())
    update();
}

bool GlMapView::event(QEvent *qevent) {
  /* its place under the pointer is found on the CPU: no pick scope */
  if (zoom_.event(qevent, devicePixelRatioF(), isValid()))
    return true;
  struct mbv_input_event event;
  if (translate_event(qevent, devicePixelRatioF(), &event)) {
    deliver(event);
    return true;
  }
  return QOpenGLWidget::event(qevent);
}

void GlMapView::deliver(const struct mbv_input_event &event) {
  /* nothing is drawn before the first paint, so nothing can be picked */
  if (!isValid())
    return;
  makeCurrent();
  const int width = pixel_width();
  const int height = pixel_height();
  if (!pick_fbo_ || pick_fbo_->size() != QSize(width, height)) {
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::Depth);
    format.setSamples(0);
    pick_fbo_ = std::make_unique<QOpenGLFramebufferObject>(width, height, format);
  }
  pick_fbo_->bind();
  glViewport(0, 0, width, height);
  mbvq_c_input(instance_, &event);
  pick_fbo_->release();
  /* release() can leave framebuffer 0 bound */
  context()->functions()->glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
  doneCurrent();
}

bool defer_draw(int view, size_t instance, int rez) {
  if (view == MBV_RENDER_PROFILE) {
    if (instance >= MBVQ_MAX_WINDOWS || profile_views[instance] == nullptr)
      return true;
    return profile_views[instance]->defer();
  }
  if (view == MBV_RENDER_SOUNDINGS)
    return soundings_view == nullptr ? true : soundings_view->defer();
  if (view != MBV_RENDER_MAP)
    return true;
  if (instance >= MBVQ_MAX_WINDOWS || views[instance] == nullptr)
    return true;
  return views[instance]->defer(rez);
}

}  // namespace

void configure() {
  QSurfaceFormat format;
  format.setVersion(2, 1);
  format.setProfile(QSurfaceFormat::CompatibilityProfile);
  format.setDepthBufferSize(24);
  format.setSamples(0);
  QSurfaceFormat::setDefaultFormat(format);
  /* A map moved into a dock, or floated, gets a new top-level window. Without
     sharing, Qt then replaces its context and the contour display lists are lost. */
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#ifdef _WIN32
  QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
#endif
}

void install() {
  /* The contexts belong to the QOpenGLWidgets: create, destroy, make
     current and present need nothing, and picks draw into a private
     framebuffer, so there is no read buffer to switch. */
  const struct mbv_render_ops ops = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, defer_draw};
  mbv_render_set_ops(&ops);
}

QWidget *create_map_view(size_t instance, QWidget *parent) { return new GlMapView(instance, parent); }

QWidget *create_profile_view(size_t instance, QWidget *parent) { return new GlProfileView(instance, parent); }

QWidget *create_soundings_view(QWidget *parent) { return new GlSoundingsView(parent); }

AxesPainter *view_axes(QWidget *view) {
  if (auto *map = dynamic_cast<GlMapView *>(view))
    return map->axes();
  if (auto *soundings = dynamic_cast<GlSoundingsView *>(view))
    return soundings->axes();
  return nullptr;
}

ScalePainter *view_scale(QWidget *view) {
  auto *map = dynamic_cast<GlMapView *>(view);
  return map != nullptr ? map->scale() : nullptr;
}

}  // namespace gl_backend
}  // namespace mbvq
