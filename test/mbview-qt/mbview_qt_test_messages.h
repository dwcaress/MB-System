/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_test_messages.h  12/22/2026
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
 * Checks of the messages that mbeditviz-qt and mbgrdviz-qt show while they
 * work, for the tests of both, and copies of a real swath file, so that the
 * work sends many of them.
 */

#ifndef MBVIEW_QT_TEST_MESSAGES_H
#define MBVIEW_QT_TEST_MESSAGES_H

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QLabel>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <chrono>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

namespace mbvq_test {

/* the text label of a message dialog: the dialog also thanks for the patience */
inline QLabel *message_label(QWidget *dialog) {
  QLabel *text = nullptr;
  bool thanks = false;
  for (QLabel *label : dialog->findChildren<QLabel *>()) {
    const bool is_thanks = label->text().startsWith(QStringLiteral("Thank you for your patience"));
    thanks = thanks || is_thanks;
    if (!is_thanks)
      text = label;
  }
  return thanks ? text : nullptr;
}

/* the text of the message on the screen, or the last text of a hidden one;
   empty without one */
inline QString message_text(bool hidden = false) {
  for (QWidget *widget : QApplication::topLevelWidgets())
    if (qobject_cast<QDialog *>(widget) != nullptr && widget->isVisible() != hidden && message_label(widget) != nullptr)
      return message_label(widget)->text();
  return QString();
}

/* the texts of the messages in the order they are drawn */
class DrawnMessages final : public QObject {
 public:
  DrawnMessages() { qApp->installEventFilter(this); }
  bool eventFilter(QObject *object, QEvent *event) override {
    QLabel *label = event->type() == QEvent::Paint ? qobject_cast<QLabel *>(object) : nullptr;
    if (label == nullptr || qobject_cast<QDialog *>(label->window()) == nullptr || message_label(label->window()) != label)
      return false;
    if (!not_yet && (texts.isEmpty() || texts.last() != label->text()))
      texts.append(label->text());
    return not_yet;
  }
  QStringList texts;
  /* as if the dialog were not on the screen yet: nothing is drawn */
  bool not_yet = false;
};

/* The messages of a long work, which runs without the event loop: the first
   two are drawn at once, then at most one every 100 ms (drawing one takes
   longer than reading a small file), and one after a pause at once again. The
   100 ms start when a text is drawn. A dialog just opened is on the screen a
   moment later: the first text waits for that, but not for long, as the dialog
   may be out of sight. Until a text is drawn, every one asks for it.
   message(text, on) shows or hides one. */
inline void check_messages(const std::function<void(const QString &, bool)> &message,
                           const std::function<void(bool, const std::string &)> &check) {
  DrawnMessages drawn;
  const QString first = QStringLiteral("Reading files..."), format = QStringLiteral("Reading file %1 of 400...");
  message(first, true);
  check(drawn.texts == QStringList(first), "the first message is drawn at once");
  /* drawn once more, as when another window moves away, is no new text */
  for (QWidget *widget : QApplication::topLevelWidgets())
    widget->repaint();
  message(format.arg(1), true);
  check(drawn.texts == QStringList({first, format.arg(1)}), "the first two messages are drawn at once");
  QElapsedTimer timer;
  timer.start();
  for (int i = 2; i <= 400; i++)
    message(format.arg(i), true);
  const qint64 ms = timer.elapsed();
  check(drawn.texts.size() <= 3 + ms / 100, "of 399 more messages in " + std::to_string(ms) + " ms " +
                                                std::to_string(drawn.texts.size() - 2) + " are drawn");
  check(message_text() == format.arg(400), "the dialog has the last text");
  std::this_thread::sleep_for(std::chrono::milliseconds(110));
  message(QStringLiteral("Making grid..."), true);
  check(drawn.texts.endsWith(QStringLiteral("Making grid...")), "after a pause a message is drawn at once");
  message(QString(), false);
  check(message_text().isEmpty(), "the end of the work hides the dialog");
  /* the next work, whose dialog is on the screen a moment later, as with a
     window manager */
  drawn.texts.clear();
  drawn.not_yet = true;
  QTimer::singleShot(20, &drawn, [&drawn] {
    drawn.not_yet = false;
    for (QWidget *widget : QApplication::topLevelWidgets())
      if (QLabel *label = message_label(widget))
        label->update();
  });
  message(first, true);
  check(drawn.texts == QStringList(first), "the first message is drawn when its dialog is on the screen a moment later");
  message(QString(), false);
  /* and one whose dialog is out of sight */
  drawn.texts.clear();
  drawn.not_yet = true;
  timer.start();
  message(first, true);
  message(format.arg(1), true);
  const qint64 waited = timer.elapsed();
  check(message_text() == format.arg(1) && drawn.texts.isEmpty() && waited < 1000,
        "the work goes on when the dialog is out of sight (after " + std::to_string(waited) + " ms)");
  drawn.not_yet = false;
  timer.start();
  for (int i = 2; drawn.texts.isEmpty() && timer.elapsed() < 90; i++) {
    message(format.arg(i), true);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  check(!drawn.texts.isEmpty(), "texts that could not be drawn yet do not hold back the next ones");
  message(QString(), false);
}

/* n copies of a swath file and of its .inf file in dir, with their datalist:
   its path, empty if they could not be made */
inline std::string make_copies(const QTemporaryDir &dir, const char *file, const std::string &format, int n) {
  const QString source = QString::fromLocal8Bit(file), inf = QStringLiteral(".inf");
  std::string list;
  for (int i = 0; i < n; i++) {
    const std::string number = std::to_string(1000 + i).substr(1);
    const std::string name = "copy" + number + ".mb" + format;
    const QString copy = dir.filePath(QString::fromStdString(name));
    if (!QFile::copy(source, copy) || !QFile::copy(source + inf, copy + inf))
      return std::string();
    list += name + " " + format + "\n";
  }
  const std::string path = dir.filePath(QStringLiteral("copies.mb-1")).toLocal8Bit().toStdString();
  std::ofstream(path) << list;
  return path;
}

}  // namespace mbvq_test

#endif /* MBVIEW_QT_TEST_MESSAGES_H */
