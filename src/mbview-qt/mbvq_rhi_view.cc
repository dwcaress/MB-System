/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_rhi_view.cc  1/2/2027
 *
 *    Copyright (c) 2027 by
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

#include "mbvq_rhi_view.h"

#include <QLabel>
#include <QPainter>

#include <functional>
#include <utility>

#include <rhi/qrhi.h>

namespace mbvq {

namespace {

/* The message. It fills its background itself (no setAutoFillBackground()):
   Qt does not paint a widget that a child known as opaque covers whole when it
   paints other widgets of the window too, and then the view below the message
   would not be tried again. */
class MessageLabel : public QLabel {
 public:
  MessageLabel(QWidget *parent, std::function<void()> clicked) : QLabel(parent), clicked_(std::move(clicked)) {
    setAlignment(Qt::AlignCenter);
    setWordWrap(true);
    setMargin(12);
    setCursor(Qt::ArrowCursor);
    setAttribute(Qt::WA_NoMousePropagation);
  }

 protected:
  void paintEvent(QPaintEvent *event) override {
    QPainter(this).fillRect(rect(), palette().window());
    QLabel::paintEvent(event);
  }
  void mouseReleaseEvent(QMouseEvent *) override { clicked_(); }

 private:
  std::function<void()> clicked_;
};

}  // namespace

void RhiViewBase::paintEvent(QPaintEvent *event) {
  const int renders = renders_;
  QRhiWidget::paintEvent(event);
  /* render() was called, or there was nothing to paint; without a QRhi,
     renderFailed came */
  if (renders_ != renders || !updatesEnabled() || size().isEmpty() || rhi() == nullptr)
    return;
  /* no frame could begin: this paint came inside another frame (a view
     resized in its own paint), or the device is lost */
  if (rhi()->isRecordingFrame() || rhi()->isDeviceLost())
    return;
  /* Qt could not make the picture or what goes with it */
  drop_picture();
  picture_failed();
}

void RhiViewBase::resizeEvent(QResizeEvent *event) {
  QRhiWidget::resizeEvent(event);
  if (message_ != nullptr)
    message_->setGeometry(rect());
}

bool RhiViewBase::begin_render() {
  renders_++;
  /* the views use no multisampling, so the picture is the color texture; its
     native texture is 0 where there was no memory for it, but not on OpenGL */
  bool made = renderTarget() != nullptr && colorTexture()->nativeTexture().object != 0 && !fail_picture_;
  /* for a picture of another size the render target is made again here and not
     in the pass, where Qt does not look whether that worked */
  if (made && colorTexture()->pixelSize() != picture_size_)
    made = static_cast<QRhiTextureRenderTarget *>(renderTarget())->create();
  if (made) {
    picture_size_ = colorTexture()->pixelSize();
    return true;
  }
  fail_picture_ = false;
  drop_picture();
  picture_failed();
  return false;
}

/* The picture is made again with one pixel, for which there is memory: it can
   then be shown (below the message), read back and deleted like any other. The
   next paint finds the wrong size, makes the picture again in full, with the
   depth-stencil buffer, which is only marked here, and calls initialize(). */
void RhiViewBase::drop_picture() {
  picture_size_ = QSize();
  if (colorTexture() != nullptr) {
    colorTexture()->setPixelSize(QSize(1, 1));
    colorTexture()->create();
  }
  if (depthStencilBuffer() != nullptr)
    depthStencilBuffer()->setPixelSize(QSize(1, 1));
}

void RhiViewBase::show_message(const QString &text, bool no_memory) {
  if (message_ == nullptr)
    message_ = new MessageLabel(this, [this] {
      drop_picture();
      update();
    });
  message_->setText(no_memory ? text + QStringLiteral("\n\nClick here to try again.") : text);
  message_->setGeometry(rect());
  message_->show();
  message_->raise();
}

void RhiViewBase::hide_message() {
  if (message_ != nullptr)
    message_->hide();
}

bool RhiViewBase::message_shown() const { return message_ != nullptr && !message_->isHidden(); }

}  // namespace mbvq
