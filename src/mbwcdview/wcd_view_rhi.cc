/*--------------------------------------------------------------------
 *    The MB-system:  wcd_view_rhi.cc  12/11/2026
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

#include "wcd_view_rhi.h"

#include <cstdio>
#include <vector>

#include <QCoreApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>

#include "mbvq.h"
#include "wcd_swath_rhi.h"

namespace wcd {

namespace {

/* the QRhiWidget API of the renderer's API (wcd_plot.h), as mbview-qt's QRhi views map it (mbvq_backend_rhi.cc) */
QRhiWidget::Api widget_api(mbvq::RhiApi api) {
  switch (api) {
  case mbvq::RhiApi::OpenGL:
    return QRhiWidget::Api::OpenGL;
  case mbvq::RhiApi::Metal:
    return QRhiWidget::Api::Metal;
  case mbvq::RhiApi::Vulkan:
    return QRhiWidget::Api::Vulkan;
  case mbvq::RhiApi::Direct3D11:
    return QRhiWidget::Api::Direct3D11;
  case mbvq::RhiApi::Direct3D12:
    return QRhiWidget::Api::Direct3D12;
  case mbvq::RhiApi::Default:
    break;
  }
  /* the platform's API, set explicitly: Metal on Apple, Direct3D 11 on Windows, OpenGL elsewhere */
#if defined(__APPLE__)
  return QRhiWidget::Api::Metal;
#elif defined(_WIN32)
  return QRhiWidget::Api::Direct3D11;
#else
  return QRhiWidget::Api::OpenGL;
#endif
}

/* the view's API in the failure's texts, named as mbview-qt's QRhi views name it (mbvq_backend_rhi.cc) */
const char *api_name(QRhiWidget::Api api) {
  switch (api) {
  case QRhiWidget::Api::Null:
    return "Null";
  case QRhiWidget::Api::OpenGL:
    return "OpenGL";
  case QRhiWidget::Api::Metal:
    return "Metal";
  case QRhiWidget::Api::Vulkan:
    return "Vulkan";
  case QRhiWidget::Api::Direct3D11:
    return "Direct3D 11";
  case QRhiWidget::Api::Direct3D12:
    return "Direct3D 12";
  }
  return "QRhi";
}

/* the failure line is written once per process */
bool failure_written = false;

/* the axes, colour bar, soundings and bottom line, drawn with QPainter over the swath */
class Overlay : public QWidget {
 public:
  Overlay(const WcdPlot &plot, QWidget *parent) : QWidget(parent), plot_(plot) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
  }

 protected:
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    plot_.drawOverlay(painter, size());
  }

 private:
  const WcdPlot &plot_;
};

/* the message over a view that cannot be drawn. It fills its background itself (no setAutoFillBackground()): Qt does
   not draw a widget that a child known as opaque covers whole, and then the swath would not be tried again */
class FailureLabel : public QLabel {
 public:
  explicit FailureLabel(QWidget *parent) : QLabel(parent) {
    setAlignment(Qt::AlignCenter);
    setWordWrap(true);
    setMargin(12);
  }

 protected:
  void paintEvent(QPaintEvent *event) override {
    QPainter(this).fillRect(rect(), palette().window());
    QLabel::paintEvent(event);
  }
};

}  // namespace

RhiSwathView::RhiSwathView(WcdPlot &plot, QWidget *parent)
    : QRhiWidget(parent), plot_(plot), overlay_(new Overlay(plot, this)) {
  /* before the view is in a window: the API of the renderer's choice and check */
  setApi(widget_api(rhi_api()));
  /* renderFailed: the view's window has no QRhi for it (it comes inside the
     paint, at every paint, or from a grab), so this connection is made once,
     here. Where the program set a failure parent, the first such failure
     after set_failure_parent() (wcd_plot.h) also brings the program's
     message, queued after this paint or grab; the call captures no view,
     which may go before it runs. */
  connect(this, &QRhiWidget::renderFailed, this, [this] {
    swath_.reset();
    showFailure();
    if (claim_failure_message()) {
      const QString name = QString::fromLatin1(api_name(api()));
      QMetaObject::invokeMethod(QCoreApplication::instance(), [name] { show_failure_message(name); },
                                Qt::QueuedConnection);
    }
  });
}

RhiSwathView::~RhiSwathView() {
  /* Up to Qt 6.12.0 (QTBUG-151834), a view moved to another window by floating
     or docking its dock leaves the cleanup callback of QRhiWidget in the QRhi of
     the window it left, which would then call this deleted widget when that
     window closes. Remove it from every earlier QRhi still alive, together with
     this view's own callbacks. */
  for (QRhi *r : std::as_const(seen_)) {
    r->removeCleanupCallback(&seen_);
    if (r != rhi())
      r->removeCleanupCallback(static_cast<QRhiWidget *>(this));
  }
  swath_.reset();
}

void RhiSwathView::redraw() {
  update();
  overlay_->update();
}

void RhiSwathView::releaseResources() { swath_.reset(); }

void RhiSwathView::initialize(QRhiCommandBuffer *) {
  /* called for the first frame, after a resize, and in another window: the
     resources of a QRhi left behind went with it or are dropped here */
  if (rhi() != rhi_) {
    swath_.reset();
    rhi_ = rhi();
    if (rhi_ != nullptr && !seen_.contains(rhi_)) {
      seen_.insert(rhi_);
      /* this view has its own: the start-up check's QRhi can go */
      mbvq::release_check_device();
      rhi_->addCleanupCallback(&seen_, [this](QRhi *dying) {
        seen_.remove(dying);
        if (dying == rhi_) {
          swath_.reset();
          rhi_ = nullptr;
        }
      });
    }
  }
  /* Qt makes the render target before it calls initialize(), unless told
     not to (setAutoRenderTarget()); without one render() shows the failure */
  if (swath_ == nullptr && rhi_ != nullptr && renderTarget() != nullptr) {
    swath_ = std::make_unique<SwathRhi>(rhi_);
    if (!swath_->init(renderTarget()->renderPassDescriptor(), renderTarget()->sampleCount())) {
      /* its pipeline cannot be made here: tried again at the next initialize() */
      swath_.reset();
      showFailure();
    }
    plot_.requestMesh();
  }
  /* a working swath again (after a failure, a dock or a lost device) */
  if (swath_ != nullptr)
    hideFailure();
}

void RhiSwathView::render(QRhiCommandBuffer *cb) {
  /* After a paint that could not make the render target or its depth-stencil
     buffer, QRhiWidget calls render() without one: nothing to draw into. The
     swath goes too: its pipeline was made for the render pass that went with
     that target, and the next initialize() makes it for the new one. */
  if (renderTarget() == nullptr) {
    swath_.reset();
    showFailure();
    return;
  }
  QRhiResourceUpdateBatch *updates = rhi()->nextResourceUpdateBatch();
  if (swath_ != nullptr) {
    if (plot_.meshChanged()) {
      std::vector<float> vertices;
      std::vector<unsigned int> indices;
      plot_.buildMesh(vertices, indices);
      if (swath_->upload(updates, vertices, indices))
        hideFailure();
      else {
        /* no graphics memory for the mesh: tried again at the next frame */
        plot_.requestMesh();
        showFailure();
      }
    }
    swath_->update(updates, plot_, size());
  }
  cb->beginPass(renderTarget(), Qt::white, {1.0f, 0}, updates);
  if (swath_ != nullptr)
    swath_->draw(cb, plot_.deviceViewport(size(), devicePixelRatioF()));
  cb->endPass();
}

void RhiSwathView::mousePressEvent(QMouseEvent *event) {
  double across, depth;
  if (event->button() == Qt::LeftButton && plot_.toData(event->position(), size(), across, depth))
    emit clicked(across, depth);
  QRhiWidget::mousePressEvent(event);
}

void RhiSwathView::resizeEvent(QResizeEvent *event) {
  QRhiWidget::resizeEvent(event);
  overlay_->setGeometry(rect());
  if (failure_ != nullptr)
    failure_->setGeometry(rect());
}

void RhiSwathView::showFailure() {
  /* --renderer=legacy-gl is named only where this build has the legacy
     OpenGL drawing, as in the start-up check's line */
#ifdef MBWCD_HAVE_GL
  const QString advice = QStringLiteral("--renderer=legacy-gl draws it with OpenGL");
#else
  const QString advice = QStringLiteral("this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)");
#endif
  const QString text = QStringLiteral("mbwcdview: the swath could not be drawn with QRhi (%1); %2")
                           .arg(QString::fromLatin1(api_name(api())), advice);
  if (!failure_written) {
    std::fprintf(stderr, "%s\n", qPrintable(text));
    failure_written = true;
  }
  if (failure_ == nullptr)
    failure_ = new FailureLabel(this);
  failure_->setText(text);
  failure_->setGeometry(rect());
  failure_->show();
  failure_->raise();
}

void RhiSwathView::hideFailure() {
  if (failure_ != nullptr)
    failure_->hide();
}

}  // namespace wcd
