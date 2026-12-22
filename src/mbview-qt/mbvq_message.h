/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_message.h  12/22/2026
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
 * The dialog that asks for patience while a program works (do_mbview_message_on
 * and the "Please Wait..." dialog of mbeditviz-qt). The work goes on without
 * the event loop, so the dialog draws a text when it is given one. Drawing it
 * takes some ms, and loading, gridding and reading the navigation of many
 * files send one or more for each. So at most ten texts a second are drawn;
 * those between are passed over.
 */

#ifndef MBVIEW_QT_MBVQ_MESSAGE_H
#define MBVIEW_QT_MBVQ_MESSAGE_H

#include <QDialog>
#include <QElapsedTimer>
#include <QString>

class QEvent;
class QLabel;
class QWidget;

namespace mbvq {

class MessageDialog final : public QDialog {
 public:
  /* with the thanks for the patience above or below the text */
  MessageDialog(const QString &title, const QString &thanks, bool thanks_first, QWidget *parent);

  /* shows the text in front of the other windows, without taking user input */
  void show_text(const QString &text);

 protected:
  /* notes when a text is drawn: a dialog just shown is drawn a moment later
     on some platforms */
  bool eventFilter(QObject *object, QEvent *event) override;

 private:
  QLabel *text_;
  /* the text was not drawn yet */
  bool new_text_ = false;
  /* the texts drawn since the dialog was shown, and the time since the last */
  int drawn_ = 0;
  QElapsedTimer since_drawn_;
};

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_MESSAGE_H */
