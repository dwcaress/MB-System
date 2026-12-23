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
#include <QThread>
#include <QVBoxLayout>

namespace mbvq {

namespace {

/* the shortest time between two drawn texts (ms) */
constexpr int kInterval = 100;
/* the longest wait until a dialog just opened is drawn (ms) */
constexpr int kOpening = 100;

/* one round of events, without the user's input */
void process_events() { QApplication::processEvents(QEventLoop::ExcludeUserInputEvents); }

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
  const bool opens = !isVisible();
  text_->setText(text);
  new_text_ = true;
  if (opens)
    drawn_ = 0;
  /* the first two texts are always drawn: "Loading files..." and the one that
     names the first file, which may take long */
  if (drawn_ >= 2 && since_drawn_.elapsed() < kInterval)
    return;
  show();
  raise();
  /* as XSync and XmUpdateDisplay: draw the message before the work goes on. A
     dialog just opened can be drawn when it is on the screen: on macOS and
     Windows in one of the next rounds of events, on Linux when the window
     manager has placed it. It may stay out of sight, as on another desktop, so
     the wait is short. */
  QElapsedTimer opening;
  opening.start();
  process_events();
  while (opens && new_text_ && opening.elapsed() < kOpening) {
    process_events();
    if (new_text_)
      QThread::msleep(1);
  }
  /* with Wayland what was drawn goes to the screen in the next round */
  process_events();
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
