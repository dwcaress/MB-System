/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_message.cc  12/22/2026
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

#include "mbvq_message.h"

#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QVBoxLayout>

namespace mbvq {

namespace {

/* the shortest time between two drawn texts (ms) */
constexpr int kInterval = 100;

}  // namespace

MessageDialog::MessageDialog(const QString &title, const QString &thanks, bool thanks_first, QWidget *parent)
    : QDialog(parent), text_(new QLabel) {
  setWindowTitle(title);
  auto *layout = new QVBoxLayout(this);
  layout->addWidget(text_);
  layout->insertWidget(thanks_first ? 0 : 1, new QLabel(thanks));
  text_->installEventFilter(this);
}

void MessageDialog::show_text(const QString &text) {
  text_->setText(text);
  new_text_ = true;
  if (!isVisible())
    drawn_ = 0;
  /* the first two texts are always drawn: "Loading files..." and the one that
     names the first file, which may take long */
  if (drawn_ >= 2 && since_drawn_.elapsed() < kInterval)
    return;
  show();
  raise();
  /* as XSync and XmUpdateDisplay: draw the message before the work goes on */
  QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

bool MessageDialog::eventFilter(QObject *object, QEvent *event) {
  if (event->type() == QEvent::Paint && new_text_) {
    new_text_ = false;
    drawn_++;
    since_drawn_.start();
  }
  return QDialog::eventFilter(object, event);
}

}  // namespace mbvq
