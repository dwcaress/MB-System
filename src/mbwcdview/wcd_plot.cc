/*--------------------------------------------------------------------
 *    The MB-system:  wcd_plot.cc  1/11/2026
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

#include "wcd_plot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <string>

#include <QMessageBox>
#include <QPainterPath>
#include <QPointer>
#include <QStringList>

#include "mbvq_choice.h"
#include "wcd_lasso.h"
#include "wcd_threads.h"

#ifdef MBWCD_HAVE_GL
#include <QOffscreenSurface>
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#endif

#ifdef MBWCD_HAVE_RHI
#include "wcd_swath_rhi.h"
#endif

namespace wcd {

namespace {

/* margins around the image area (logical pixels) */
constexpr double MARGIN_LEFT = 72.0, MARGIN_RIGHT = 104.0, MARGIN_TOP = 16.0, MARGIN_BOTTOM = 46.0;
constexpr double CAPTION_HEIGHT = 20.0;

#ifdef MBWCD_HAVE_GL
const char *vertex_shader =
    "#version 120\n"
    "attribute vec2 position;\n"
    "attribute float value;\n"
    "uniform vec4 transform;\n"  // sx, ox, sz, oz
    "uniform vec2 range;\n"      // vmin, vmax
    "varying float level;\n"
    "void main() {\n"
    "  gl_Position = vec4(position.x * transform.x + transform.y, position.y * transform.z + transform.w, 0.0, 1.0);\n"
    "  level = (value - range.x) / max(range.y - range.x, 1.0e-6);\n"
    "}\n";

const char *fragment_shader =
    "#version 120\n"
    "uniform sampler2D lut;\n"
    "varying float level;\n"
    "void main() {\n"
    "  gl_FragColor = texture2D(lut, vec2(clamp(level, 0.0, 1.0) * 255.0 / 256.0 + 0.5 / 256.0, 0.5));\n"
    "}\n";
#endif

}  // namespace

/* tick spacing 1, 2 or 5 x 10^n giving about n ticks over span */
double tick_step(double span, int n) {
  if (!(span > 0.0))
    return 1.0;
  const double raw = span / n;
  const double p = std::pow(10.0, std::floor(std::log10(raw)));
  const double m = raw / p;
  return (m < 1.5 ? 1.0 : (m < 3.5 ? 2.0 : (m < 7.5 ? 5.0 : 10.0))) * p;
}

QString tick_label(double v, double step) {
  const int decimals = step >= 1.0 ? 0 : std::min(3, (int)std::ceil(-std::log10(step)));
  return QString::number(std::fabs(v) < 0.5 * step * 1.0e-6 ? 0.0 : v, 'f', decimals);
}

/*--------------------------------------------------------------------*/
/* the renderer of the swath (wcd_plot.h) */
namespace {

/* mbwcdview's words in the lines of the choice and the check: its swath, no null drawing, and a failure list
   without the probes that work */
const mbvq::ProgramTexts renderer_texts = {"mbwcdview", "the swath is drawn", "the swath cannot be drawn", "draws it",
                                           false, false};

/* the choice of this process (choose_renderer()), with the API the check confirmed (check_renderer()) */
struct RendererChoice {
  bool made = false;
  mbvq::Backend backend = mbvq::Backend::Rhi;
  mbvq::RhiApi api = mbvq::RhiApi::Default;
} renderer_choice;

/* the drawings of this build */
mbvq::BuildFacts build_facts() {
  mbvq::BuildFacts build;
#ifdef MBWCD_HAVE_RHI
  build.rhi = true;
#endif
#ifdef MBWCD_HAVE_GL
  build.legacy = true;
#endif
  return build;
}

}  // namespace

mbvq::RendererOption take_renderer_option(int *argc, char **argv) {
  return mbvq::take_renderer_option(argc, argv, renderer_texts);
}

void choose_renderer(const mbvq::RendererOption &option, bool check_follows) {
  /* the option's value where it was given, and then MB_RENDERER is not read; the library sets the backend and the
     API in every case */
  std::string message;
  if (option.given)
    mbvq::choose_renderer(build_facts(), renderer_texts, option.value.c_str(), &renderer_choice.backend,
                          &renderer_choice.api, &message, "--renderer", check_follows);
  else
    mbvq::choose_renderer(build_facts(), renderer_texts, qgetenv("MB_RENDERER").constData(), &renderer_choice.backend,
                          &renderer_choice.api, &message, "MB_RENDERER", check_follows);
  if (!message.empty())
    std::fprintf(stderr, "%s\n", message.c_str());
  renderer_choice.made = true;
}

mbvq::StartDecision check_renderer(const mbvq::RendererOption &option, int verbose, int *status) {
  /* without the argument copy: mbwcdview never starts again, so where mbview-qt's check would start again with
     --renderer=legacy-gl, this one ends the start with its line and 14 */
  mbvq::RendererOption without_copy = option;
  without_copy.arguments.clear();
  mbvq::StartRequest request;
  request.backend = use_rhi() ? mbvq::Backend::Rhi : mbvq::Backend::LegacyGL;
  request.api = rhi_api();
  request.legacy_built = build_facts().legacy;
  const mbvq::StartDecision decision = mbvq::check_start(request, without_copy, verbose, status, renderer_texts,
                                                         mbvq::ProbeFeature::ElementIndexUint);
  /* before any view exists: the QRhi view is made with this API */
  if (decision.action == mbvq::StartAction::Draw)
    renderer_choice.api = decision.api;
  return decision;
}

bool use_rhi() {
  if (renderer_choice.made)
    return renderer_choice.backend == mbvq::Backend::Rhi;
  /* a host that never chose: MB_RENDERER, read once */
#if defined(MBWCD_HAVE_RHI) && defined(MBWCD_HAVE_GL)
  static const bool rhi = qgetenv("MB_RENDERER") != "legacy-gl";
  return rhi;
#elif defined(MBWCD_HAVE_RHI)
  return true;
#else
  return false;
#endif
}

mbvq::RhiApi rhi_api() { return renderer_choice.api; }

/* The program's failure message (set_failure_parent(), wcd_plot.h), as mbview-qt's (mbvq_dialogs.cc): one box over
   the program's window when the window of the QRhi swath view has no QRhi for it. The view claims it and queues
   show_failure_message(), outside the paint. */
namespace {

QPointer<QWidget> failure_parent;
/* at most one message per process: none yet, one queued, or one shown */
enum class FailureMessage { None, Queued, Shown };
FailureMessage failure_message = FailureMessage::None;

}  // namespace

void set_failure_parent(QWidget *parent) { failure_parent = parent; }

bool claim_failure_message() {
  if (failure_message != FailureMessage::None || failure_parent.isNull())
    return false;
  failure_message = FailureMessage::Queued;
  return true;
}

void show_failure_message(const QString &api) {
  /* the parent went before this queued call: no message, and a later failure may claim it again */
  if (failure_parent.isNull()) {
    failure_message = FailureMessage::None;
    return;
  }
  failure_message = FailureMessage::Shown;
  /* macOS shows no window title: the text names the program; it names --renderer=legacy-gl only where this build
     has the legacy OpenGL drawing */
#ifdef MBWCD_HAVE_GL
  const QString advice =
      QStringLiteral("Quit and start the program again with --renderer=legacy-gl to draw it with OpenGL.");
#else
  const QString advice = QStringLiteral("This build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON).");
#endif
  const QString text = QStringLiteral("mbwcdview: the swath could not be drawn with QRhi (%1). %2").arg(api, advice);
  auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("mbwcdview"), text, QMessageBox::Close,
                              failure_parent.data());
  box->setTextFormat(Qt::PlainText);
  box->setAttribute(Qt::WA_DeleteOnClose);
  /* a box is application-modal unless this comes before show(), and would then block the window; setModal(false)
     keeps the box's window flags, which QMessageBox::setWindowModality() resets to those of a plain dialog (without
     the fixed-size frame on Windows) */
  box->setModal(false);
  box->show();
}

/*--------------------------------------------------------------------*/
#ifdef MBWCD_HAVE_GL
SwathGL::SwathGL() = default;
SwathGL::~SwathGL() = default;

void SwathGL::init() {
  initializeOpenGLFunctions();
  program_ = std::make_unique<QOpenGLShaderProgram>();
  program_->addShaderFromSourceCode(QOpenGLShader::Vertex, vertex_shader);
  program_->addShaderFromSourceCode(QOpenGLShader::Fragment, fragment_shader);
  program_->bindAttributeLocation("position", 0);
  program_->bindAttributeLocation("value", 1);
  program_->link();
  vbo_ = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::VertexBuffer);
  vbo_->create();
  ibo_ = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::IndexBuffer);
  ibo_->create();
  lut_ = std::make_unique<QOpenGLTexture>(colormap_image());
  lut_->setMinMagFilters(QOpenGLTexture::Linear, QOpenGLTexture::Linear);
  lut_->setWrapMode(QOpenGLTexture::ClampToEdge);
}

void SwathGL::upload(const std::vector<float> &vertices, const std::vector<unsigned int> &indices) {
  vbo_->bind();
  vbo_->allocate(vertices.data(), (int)(vertices.size() * sizeof(float)));
  vbo_->release();
  ibo_->bind();
  ibo_->allocate(indices.data(), (int)(indices.size() * sizeof(unsigned int)));
  ibo_->release();
  nindices_ = (int)indices.size();
}

void SwathGL::setPalette(Palette palette) {
  if (palette == palette_ || lut_ == nullptr)
    return;
  palette_ = palette;
  lut_ = std::make_unique<QOpenGLTexture>(colormap_image(palette));
  lut_->setMinMagFilters(QOpenGLTexture::Linear, QOpenGLTexture::Linear);
  lut_->setWrapMode(QOpenGLTexture::ClampToEdge);
}

void SwathGL::draw(float sx, float ox, float sz, float oz, float vmin, float vmax) {
  if (nindices_ == 0 || !program_->isLinked())
    return;
  program_->bind();
  program_->setUniformValue("transform", sx, ox, sz, oz);
  program_->setUniformValue("range", vmin, vmax);
  program_->setUniformValue("lut", 0);
  lut_->bind(0);
  vbo_->bind();
  ibo_->bind();
  program_->enableAttributeArray(0);
  program_->enableAttributeArray(1);
  program_->setAttributeBuffer(0, GL_FLOAT, 0, 2, 3 * sizeof(float));
  program_->setAttributeBuffer(1, GL_FLOAT, 2 * sizeof(float), 1, 3 * sizeof(float));
  glDrawElements(GL_TRIANGLES, nindices_, GL_UNSIGNED_INT, nullptr);
  program_->disableAttributeArray(0);
  program_->disableAttributeArray(1);
  ibo_->release();
  vbo_->release();
  lut_->release();
  program_->release();
}
#endif

/*--------------------------------------------------------------------*/
void WcdPlot::setData(PlotData data) {
  data_ = std::move(data);
  mesh_dirty_ = true;
  updateView();
}

void WcdPlot::setColorRange(double vmin, double vmax) {
  vmin_ = vmin;
  vmax_ = vmax;
}

void WcdPlot::setDepthWindow(double dmin, double dmax) {
  if (dmin != dmin_ || dmax != dmax_)
    mesh_dirty_ = true;
  dmin_ = dmin;
  dmax_ = dmax;
  updateView();
}

void WcdPlot::setBeamRange(int first, int last) {
  first_beam_ = std::max(0, first);
  last_beam_ = last;
}

void WcdPlot::setAcrossMax(double xmax) {
  xmax_ = xmax;
  updateView();
}

/* visible range: across from the data (or +-xmax), depth from the window down to the data */
void WcdPlot::updateView() {
  double x0 = std::numeric_limits<double>::max(), x1 = -x0, z1 = -x0;
  const size_t n = data_.across.size();
  for (size_t i = 0; i < n; i++) {
    const float x = data_.across[i], z = data_.depth[i];
    if (std::isfinite(x) && std::isfinite(z) && std::isfinite(data_.amplitude[i]) && z >= dmin_ && z <= dmax_) {
      x0 = std::min(x0, (double)x);
      x1 = std::max(x1, (double)x);
      z1 = std::max(z1, (double)z);
    }
  }
  if (x0 > x1) {
    /* nothing to draw (fill values or a range window before the first echo): the frame of the samples' positions,
       so that the view keeps the size of the wedge */
    for (size_t i = 0; i < n; i++) {
      const float x = data_.across[i], z = data_.depth[i];
      if (std::isfinite(x) && std::isfinite(z) && z >= dmin_ && z <= dmax_) {
        x0 = std::min(x0, (double)x);
        x1 = std::max(x1, (double)x);
        z1 = std::max(z1, (double)z);
      }
    }
  }
  if (x0 > x1) {
    x0 = -1.0;
    x1 = 1.0;
    z1 = dmax_;
  }
  if (xmax_ > 0.0) {
    x0 = -xmax_;
    x1 = xmax_;
  }
  view_x0_ = x0;
  view_x1_ = x1 > x0 ? x1 : x0 + 1.0;
  view_z0_ = dmin_;
  view_z1_ = std::min(dmax_, z1);
  if (view_z1_ - view_z0_ < 1.0e-3)
    view_z1_ = view_z0_ + 1.0e-3;
}

/* the data's extent at one scale (1:1): the larger of the metres per pixel across and down, the axis with pixels
   to spare showing more, across about the middle of the data (0 with a fixed across range), depth from the top
   of the window down */
WcdPlot::ViewRange WcdPlot::viewRange(const QSize &size) const {
  ViewRange v = {view_x0_, view_x1_, view_z0_, view_z1_};
  if (!equal_scale_)
    return v;
  const QRectF r = plotRect(size);
  const double scale = std::max((v.x1 - v.x0) / r.width(), (v.z1 - v.z0) / r.height());
  const double middle = 0.5 * (v.x0 + v.x1);
  v.x0 = middle - 0.5 * scale * r.width();
  v.x1 = middle + 0.5 * scale * r.width();
  v.z1 = v.z0 + scale * r.height();
  return v;
}

QRectF WcdPlot::plotRect(const QSize &size) const {
  return QRectF(MARGIN_LEFT, MARGIN_TOP, std::max(10.0, size.width() - MARGIN_LEFT - MARGIN_RIGHT),
                std::max(10.0, size.height() - MARGIN_TOP - MARGIN_BOTTOM - CAPTION_HEIGHT));
}

bool WcdPlot::toData(const QPointF &pixel, const QSize &size, double &across, double &depth) const {
  const QRectF r = plotRect(size);
  if (!r.contains(pixel))
    return false;
  const ViewRange v = viewRange(size);
  across = v.x0 + (pixel.x() - r.left()) / r.width() * (v.x1 - v.x0);
  depth = v.z0 + (pixel.y() - r.top()) / r.height() * (v.z1 - v.z0);
  return true;
}

void WcdPlot::toDataClamped(const QPointF &pixel, const QSize &size, double &across, double &depth) const {
  const QRectF r = plotRect(size);
  const QPointF q(std::min(std::max(pixel.x(), r.left()), r.right()), std::min(std::max(pixel.y(), r.top()), r.bottom()));
  const ViewRange v = viewRange(size);
  across = v.x0 + (q.x() - r.left()) / r.width() * (v.x1 - v.x0);
  depth = v.z0 + (q.y() - r.top()) / r.height() * (v.z1 - v.z0);
}

QPointF WcdPlot::toPixel(double across, double depth, const QSize &size) const {
  const QRectF r = plotRect(size);
  const ViewRange v = viewRange(size);
  return QPointF(r.left() + (across - v.x0) / (v.x1 - v.x0) * r.width(),
                 r.top() + (depth - v.z0) / (v.z1 - v.z0) * r.height());
}

/*--------------------------------------------------------------------*/
void WcdPlot::buildMesh(std::vector<float> &vertices, std::vector<unsigned int> &indices, int nthreads) {
  const int nb = data_.nbeams, ns = data_.nsamples;
  vertices.resize((size_t)nb * ns * 3);
  std::vector<char> valid((size_t)nb * ns);
  /* a block of beams for each thread */
  const int nblocks = nthreads > 0 ? nthreads : thread_count(valid.size(), 50000);
  const auto first_beam = [&](int block) { return (int)((size_t)nb * block / nblocks); };
  on_threads(nblocks, [&](int block) {
    for (size_t i = (size_t)first_beam(block) * ns; i < (size_t)first_beam(block + 1) * ns; i++) {
      const float x = data_.across[i], z = data_.depth[i], a = data_.amplitude[i];
      valid[i] = std::isfinite(x) && std::isfinite(z) && std::isfinite(a) && z >= dmin_ && z <= dmax_;
      vertices[3 * i] = valid[i] ? x : 0.0f;
      vertices[3 * i + 1] = valid[i] ? z : 0.0f;
      vertices[3 * i + 2] = valid[i] ? a : 0.0f;
    }
  });
  /* the triangles from the beams of a block to the beams after them: writes their indices, if out is given, and returns
     how many they are */
  const auto triangles = [&](int block, unsigned int *out) {
    size_t n = 0;
    for (int b = first_beam(block); b < first_beam(block + 1) && b + 1 < nb; b++) {
      for (int k = 0; k + 1 < ns; k++) {
        const unsigned int i00 = b * ns + k, i01 = i00 + 1, i10 = i00 + ns, i11 = i10 + 1;
        if (valid[i00] && valid[i10] && valid[i01]) {
          if (out != nullptr) {
            out[n] = i00;
            out[n + 1] = i10;
            out[n + 2] = i01;
          }
          n += 3;
        }
        if (valid[i10] && valid[i11] && valid[i01]) {
          if (out != nullptr) {
            out[n] = i10;
            out[n + 1] = i11;
            out[n + 2] = i01;
          }
          n += 3;
        }
      }
    }
    return n;
  };
  /* counted first: the indices of each block follow those of the blocks before it */
  std::vector<size_t> start((size_t)nblocks + 1, 0);
  on_threads(nblocks, [&](int block) { start[(size_t)block + 1] = triangles(block, nullptr); });
  std::partial_sum(start.begin(), start.end(), start.begin());
  indices.resize(start.back());
  on_threads(nblocks, [&](int block) { triangles(block, indices.data() + start[block]); });
  mesh_dirty_ = false;
}

QRect WcdPlot::deviceViewport(const QSize &size, double dpr) const {
  const QRectF r = plotRect(size);
  return QRect((int)std::lround(r.left() * dpr), (int)std::lround((size.height() - r.bottom()) * dpr),
               (int)std::lround(r.width() * dpr), (int)std::lround(r.height() * dpr));
}

void WcdPlot::deviceTransform(const QSize &size, float &sx, float &ox, float &sz, float &oz) const {
  /* depth increases downward */
  const ViewRange v = viewRange(size);
  sx = (float)(2.0 / (v.x1 - v.x0));
  ox = (float)(-1.0 - v.x0 * sx);
  sz = (float)(-2.0 / (v.z1 - v.z0));
  oz = (float)(1.0 - v.z0 * sz);
}

#ifdef MBWCD_HAVE_GL
void WcdPlot::drawGL(SwathGL &gl, const QSize &size, double dpr) {
  const QRect v = deviceViewport(size, dpr);
  QOpenGLFunctions *f = QOpenGLContext::currentContext()->functions();
  f->glViewport(v.x(), v.y(), v.width(), v.height());
  float sx, ox, sz, oz;
  deviceTransform(size, sx, ox, sz, oz);
  gl.setPalette(palette_);
  gl.draw(sx, ox, sz, oz, (float)vmin_, (float)vmax_);
}
#endif

/*--------------------------------------------------------------------*/
void WcdPlot::drawOverlay(QPainter &p, const QSize &size, const QString &caption) const {
  const QRectF r = plotRect(size);
  p.setRenderHint(QPainter::Antialiasing, true);
  const ViewRange v = viewRange(size);
  auto px = [&](double x) { return r.left() + (x - v.x0) / (v.x1 - v.x0) * r.width(); };
  auto pz = [&](double z) { return r.top() + (z - v.z0) / (v.z1 - v.z0) * r.height(); };

  /* water column bottom detections and soundings, clipped to the image area */
  p.save();
  p.setClipRect(r);
  if (data_.show_wc_bottom) {
    QPainterPath path;
    bool open = false;
    for (size_t i = 0; i < data_.detect_across.size(); i++) {
      const double x = data_.detect_across[i], z = data_.detect_depth[i];
      if (!std::isfinite(x) || !std::isfinite(z)) {
        open = false;
        continue;
      }
      if (open)
        path.lineTo(px(x), pz(z));
      else
        path.moveTo(px(x), pz(z));
      open = true;
    }
    p.setPen(QPen(QColor(255, 165, 0), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
  }
  for (const Sounding &s : data_.soundings) {
    p.setPen(QPen(s.color, 1.0));
    p.setBrush(s.filled ? QBrush(s.color) : Qt::NoBrush);
    p.drawEllipse(QPointF(px(s.across), pz(s.depth)), 2.5, 2.5);
  }

  /* beams outside of the curtain's range under a light veil, the two boundary beams as lines */
  const int nb = data_.nbeams, ns = data_.nsamples;
  const int first = std::min(first_beam_, nb), last = last_beam_ < 0 ? nb - 1 : std::min(last_beam_, nb - 1);
  if (nb > 0 && (first > 0 || last < nb - 1)) {
    auto valid = [&](int b, int k) {
      const size_t i = (size_t)b * ns + k;
      return std::isfinite(data_.across[i]) && std::isfinite(data_.depth[i]) && std::isfinite(data_.amplitude[i]);
    };
    auto point = [&](int b, int k) {
      const size_t i = (size_t)b * ns + k;
      return QPointF(px(data_.across[i]), pz(data_.depth[i]));
    };
    auto ends = [&](int b, int &k0, int &k1) {
      k0 = 0;
      while (k0 < ns && !valid(b, k0))
        k0++;
      k1 = ns - 1;
      while (k1 >= k0 && !valid(b, k1))
        k1--;
      return k0 <= k1;
    };
    /* the outline of beams b0 .. b1: their first samples, along beam b1, their last samples back */
    auto veil = [&](int b0, int b1) {
      QPolygonF starts, ends_out;
      for (int b = b0; b <= b1; b++) {
        int k0, k1;
        if (ends(b, k0, k1)) {
          starts << point(b, k0);
          ends_out << point(b, k1);
        }
      }
      if (starts.size() < 2)
        return;
      QPolygonF outline = starts;
      for (int k = (int)ends_out.size() - 1; k >= 0; k--)
        outline << ends_out[k];
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(255, 255, 255, 170));
      p.drawPolygon(outline);
    };
    if (first > 0)
      veil(0, std::min(first, nb - 1));
    if (last < nb - 1)
      veil(std::max(last, 0), nb - 1);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 140, 0), 1.5));
    for (const int b : {first, last}) {
      if (b < 0 || b >= nb)
        continue;
      QPolygonF ray;
      for (int k = 0; k < ns; k++)
        if (valid(b, k))
          ray << point(b, k);
      p.drawPolyline(ray);
    }
  }
  p.restore();

  /* the lasso of the swath view */
  if (lasso_ != nullptr)
    lasso_->draw(p, r, [&](double x, double z) { return QPointF(px(x), pz(z)); });

  /* frame, ticks and labels */
  p.setRenderHint(QPainter::Antialiasing, false);
  p.setPen(QPen(Qt::black, 1.0));
  p.setBrush(Qt::NoBrush);
  p.drawRect(r);
  const QFontMetricsF fm(p.font());
  const double xs = tick_step(v.x1 - v.x0, 8);
  for (double x = std::ceil(v.x0 / xs) * xs; x <= v.x1 + 1.0e-9; x += xs) {
    p.drawLine(QPointF(px(x), r.bottom()), QPointF(px(x), r.bottom() + 4));
    const QString t = tick_label(x, xs);
    p.drawText(QPointF(px(x) - fm.horizontalAdvance(t) / 2, r.bottom() + 6 + fm.ascent()), t);
  }
  const double zs = tick_step(v.z1 - v.z0, 8);
  double tick_width = 0.0;
  for (double z = std::ceil(v.z0 / zs) * zs; z <= v.z1 + 1.0e-9; z += zs) {
    p.drawLine(QPointF(r.left() - 4, pz(z)), QPointF(r.left(), pz(z)));
    const QString t = tick_label(z, zs);
    tick_width = std::max(tick_width, fm.horizontalAdvance(t));
    p.drawText(QPointF(r.left() - 6 - fm.horizontalAdvance(t), pz(z) + fm.ascent() / 2 - 1), t);
  }
  const QString xlabel = "Across-track (m, starboard +)";
  p.drawText(QPointF(r.center().x() - fm.horizontalAdvance(xlabel) / 2, r.bottom() + 8 + 2 * fm.height()), xlabel);
  /* the depth label and its notes (second line), left of the depth tick labels, in a smaller
     font where the lines are longer than the plot is high or do not fit beside the tick labels */
  p.save();
  const QStringList ylines = data_.ylabel.split('\n');
  const double room = r.left() - 8.0 - tick_width;  // the lines end left of this x
  double ywidth = 0.0;
  for (const QString &line : ylines)
    ywidth = std::max(ywidth, fm.horizontalAdvance(line));
  const double thickness = fm.ascent() + fm.descent() + (ylines.size() - 1) * fm.lineSpacing();
  double scale = 1.0;
  if (ywidth > r.height() && r.height() > 0.0)
    scale = r.height() / ywidth;
  if (thickness > room && room > 0.0)
    scale = std::min(scale, room / thickness);
  if (scale < 1.0) {
    QFont font = p.font();
    if (font.pointSizeF() > 0.0)
      font.setPointSizeF(std::max(6.0, font.pointSizeF() * scale));
    else if (font.pixelSize() > 0)
      font.setPixelSize(std::max(8, (int)(font.pixelSize() * scale)));
    p.setFont(font);
  }
  const QFontMetricsF yfm(p.font());
  /* the first line at x 14, further left where the lines would reach the tick labels */
  const double x0 = std::max(yfm.ascent(), std::min(14.0, room - yfm.descent() - (ylines.size() - 1) * yfm.lineSpacing()));
  p.translate(x0, r.center().y());
  p.rotate(-90);
  for (int k = 0; k < ylines.size(); k++)
    p.drawText(QPointF(-yfm.horizontalAdvance(ylines[k]) / 2, k * yfm.lineSpacing()), ylines[k]);
  p.restore();

  /* colour bar */
  const QRectF cb(r.right() + 16, r.top() + 0.1 * r.height(), 16, 0.8 * r.height());
  QImage bar(1, 256, QImage::Format_RGB32);
  for (int i = 0; i < 256; i++)
    bar.setPixel(0, 255 - i, palette_color(palette_, i));
  p.drawImage(cb, bar);
  p.drawRect(cb);
  const double vs = tick_step(vmax_ - vmin_, 6);
  for (double v = std::ceil(vmin_ / vs) * vs; v <= vmax_ + 1.0e-9; v += vs) {
    const double y = cb.bottom() - (v - vmin_) / std::max(vmax_ - vmin_, 1.0e-6) * cb.height();
    p.drawLine(QPointF(cb.right(), y), QPointF(cb.right() + 4, y));
    p.drawText(QPointF(cb.right() + 6, y + fm.ascent() / 2 - 1), tick_label(v, vs));
  }
  p.save();
  p.translate(cb.right() + 50, cb.center().y() + fm.horizontalAdvance("Amplitude (dB)") / 2);
  p.rotate(-90);
  p.drawText(QPointF(0, 0), "Amplitude (dB)");
  p.restore();

  /* caption (file name and metadata) for saved images */
  if (!caption.isEmpty()) {
    const QRectF box(4, size.height() - CAPTION_HEIGHT + 2, fm.horizontalAdvance(caption) + 8, CAPTION_HEIGHT - 4);
    p.fillRect(box, QColor(0, 0, 0, 128));
    p.setPen(Qt::white);
    p.drawText(QPointF(box.left() + 4, box.top() + fm.ascent() + 1), caption);
  }
}

/*--------------------------------------------------------------------*/
#ifdef MBWCD_HAVE_GL
namespace {

/* the swath of the plot into image with an OpenGL context of its own */
void render_swath_gl(const WcdPlot &plot, const QSize &size, double scale, QImage &image) {
  const QSize pixels = image.size();
  QOffscreenSurface surface;
  surface.create();
  QOpenGLContext context;
  if (context.create() && context.makeCurrent(&surface)) {
    {
      QOpenGLFramebufferObjectFormat format;
      format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
      QOpenGLFramebufferObject fbo(pixels, format);
      fbo.bind();
      QOpenGLFunctions *f = context.functions();
      f->glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
      f->glClear(GL_COLOR_BUFFER_BIT);
      WcdPlot copy(plot);
      std::vector<float> vertices;
      std::vector<unsigned int> indices;
      copy.buildMesh(vertices, indices);
      SwathGL gl;
      gl.init();
      gl.upload(vertices, indices);
      copy.drawGL(gl, size, scale);
      f->glFinish();
      fbo.release();
      image = fbo.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    context.doneCurrent();
  }
}

}  // namespace
#endif

QImage WcdPlot::render(const QSize &size, double scale, const QString &caption) const {
  const QSize pixels(std::lround(size.width() * scale), std::lround(size.height() * scale));
  QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::white);

#if defined(MBWCD_HAVE_RHI) && defined(MBWCD_HAVE_GL)
  bool gl = !use_rhi();
  if (!gl && !render_swath_rhi(*this, size, scale, image)) {
    /* the OpenGL export where it is built, but never by itself on Apple Silicon */
    gl = mbvq::this_platform() != mbvq::Platform::AppleSilicon;
    if (gl)
      qWarning("mbwcdview: no QRhi for the image, so the water column is drawn with OpenGL instead if an OpenGL "
               "context can be made");
    else
      qWarning("mbwcdview: no QRhi for the image, so the water column is not drawn; --renderer=legacy-gl draws "
               "it with OpenGL");
  }
  if (gl) {
    /* a framebuffer that cannot be made (an image larger than the largest texture) gives a null image: after a
       failed QRhi image the white one stays */
    QImage drawn = image;
    render_swath_gl(*this, size, scale, drawn);
    if (!drawn.isNull() || !use_rhi())
      image = drawn;
  }
#elif defined(MBWCD_HAVE_RHI)
  if (!render_swath_rhi(*this, size, scale, image))
    qWarning("mbwcdview: no QRhi for the image, so the water column is not drawn");
#else
  render_swath_gl(*this, size, scale, image);
#endif
  image.setDevicePixelRatio(scale);
  QPainter painter(&image);
  drawOverlay(painter, size, caption);
  painter.end();
  return image;
}

}  // namespace wcd
