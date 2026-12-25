/*--------------------------------------------------------------------
 *    The MB-system:  mbedit_qt_dialogs_test.cc  25/12/2026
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
 * What the dialogs of mbedit-qt do while a thread reads or writes the pings. They
 * stay open and usable meanwhile, so whatever they do with the pings has to be
 * refused or has to wait, also the look at the result of mbclean, which ends when it
 * is ready. Arguments: the MBIO format and two swath files. They are edited, so they
 * must be scratch copies.
 */

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

#include "mbe_editor.h"

using mbe::EditorWidget;
using mbe::SavedEdits;

namespace {

int checks = 0, failures = 0;

#define CHECK(condition)                                  \
  do {                                                    \
    checks++;                                             \
    if (!(condition)) {                                   \
      failures++;                                         \
      printf("FAIL line %d: %s\n", __LINE__, #condition); \
      fflush(stdout);                                     \
    }                                                     \
  } while (0)

void start_watchdog(int seconds) {
  std::thread([seconds] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    printf("FAIL: stopped after %d s, %d checks done\n", seconds, checks);
    fflush(stdout);
    std::_Exit(4);
  }).detach();
}

void wait_until(const std::function<bool()> &reached) {
  QElapsedTimer timer;
  timer.start();
  QApplication::processEvents();
  while (!reached() && timer.elapsed() < 30000)
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  QApplication::processEvents();
}

/* the control of this name, or the button with this text in a dialog */
template <typename T> T *named(QWidget &parent, const char *name) {
  T *found = parent.findChild<T *>(name);
  if (found == nullptr) {
    printf("FAIL: there is no %s\n", name);
    std::exit(1);
  }
  return found;
}

QPushButton *button(QWidget *dialog, const QString &text) {
  for (QPushButton *b : dialog->findChildren<QPushButton *>())
    if (b->text() == text)
      return b;
  printf("FAIL: there is no button %s\n", qPrintable(text));
  std::exit(1);
}

void choose(EditorWidget &e, const QString &text) {
  for (QMenu *menu : e.menus())
    for (QAction *action : menu->actions())
      if (action->text() == text)
        action->trigger();
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr, "usage: mbedit_qt_dialogs_test format file1 file2\n");
    return 2;
  }
  start_watchdog(120);
  QApplication app(argc, argv);
  const int format = atoi(argv[1]);
  const QString first = argv[2], second = argv[3];

  /* nothing here has to ask: a question means that a button was not refused */
  int asked = 0;
  QTimer answers;
  QObject::connect(&answers, &QTimer::timeout, [&asked] {
    if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
      asked++;
      printf("asked: %s\n", qPrintable(box->text().simplified()));
      box->reject();
    }
  });
  answers.start(20);

  EditorWidget e;
  e.addInput(first.toStdString(), format);
  e.addInput(second.toStdString(), format);
  e.show();
  int jobs = 0;
  QObject::connect(&e, &EditorWidget::busyChanged, [&jobs](bool busy) { jobs += busy ? 1 : 0; });
  auto idle = [&e] { return !e.busy(); };
  CHECK(e.openFile(first, format, SavedEdits::Ignore));
  wait_until(idle);
  mbe::Session &s = e.session();
  CHECK(s.isOpen());
  CHECK(s.nbuff() > 1);

  /* flags to take away, and an earlier version of the edits to go back to */
  for (const char *name : {"button_flag_view", "button_unflag_view", "button_flag_view"}) {
    named<QPushButton>(e, name)->click();
    CHECK(e.save());
  }
  const long manual = s.countReason(mbe::REASON_MANUAL, mbe::SCOPE_BUFFER);
  CHECK(manual > 100);

  for (const char *text : {"Go To Specified Time...", "Filters...", "Flags by Reason...", "File Selection List...", "Preview mbclean...", "Edit History..."})
    choose(e, text);
  auto *filters = named<QDialog>(e, "dialog_filters"), *history = named<QDialog>(e, "dialog_history"), *go_to = named<QDialog>(e, "dialog_goto");
  auto *filters_apply = named<QPushButton>(e, "filters_apply");
  auto *threshold = filters->findChildren<QSpinBox *>().first();
  auto *files = named<QTableWidget>(e, "filelist");
  auto *reason = named<QComboBox>(e, "reason");
  auto *count = named<QLabel>(e, "reason_count"), *versions = named<QLabel>(e, "history_status"), *cleaned = named<QLabel>(e, "mbclean_status");
  auto *run = named<QPushButton>(e, "mbclean_run"), *accept = named<QPushButton>(e, "mbclean_accept"), *reject = named<QPushButton>(e, "mbclean_reject");
  named<QComboBox>(e, "scope")->setCurrentIndex(2);  // all pings in memory
  CHECK(named<QTableWidget>(e, "history_table")->rowCount() > 0);
  CHECK(count->text() == QString("%1 soundings").arg(manual));

  /* Everything in the dialogs that needs the pings, right after a job was started. The editor notices
     the end of a job only when events are handled, so this is during the job, however short it is. */
  auto press_all = [&](int open_file, int other_file) {
    CHECK(e.busy());
    const int jobs_before = jobs, threshold_before = s.filters.medianspike_threshold;
    const QString count_before = count->text(), versions_before = versions->text(), cleaned_before = cleaned->text();
    threshold->setValue(threshold->value() + 1);
    filters_apply->click();
    button(go_to, "Apply")->click();
    files->selectRow(other_file);
    button(named<QDialog>(e, "dialog_filelist"), "Edit Selected File")->click();
    named<QPushButton>(e, "history_preview")->click();
    named<QPushButton>(e, "history_restore")->click();
    named<QPushButton>(e, "reason_unflag")->click();
    reason->setCurrentIndex(1 - reason->currentIndex());
    run->click();
    e.loadFirstFile(true);
    CHECK(e.busy());
    CHECK(go_to->isVisible());
    CHECK(versions->text() == versions_before);
    CHECK(count->text() == count_before);
    CHECK(cleaned->text() == cleaned_before);
    CHECK(run->isEnabled());
    wait_until(idle);
    CHECK(jobs == jobs_before);
    CHECK(asked == 0);
    CHECK(s.isOpen());
    CHECK(s.filters.medianspike_threshold == threshold_before);
    CHECK(files->item(open_file, 0)->text() == "<loaded>");
    CHECK(files->item(other_file, 0)->text().isEmpty());
    /* the soundings of the other reason are counted when the job is over */
    CHECK(count->text() == QString("%1 soundings").arg(s.countReason(reason->currentData().toInt(), mbe::SCOPE_BUFFER)));
  };

  /* a filter run that changes nothing: no filter is chosen, and the file has no flags of an earlier run */
  filters_apply->click();
  press_all(0, 1);
  CHECK(QString(s.file()) == first);
  CHECK(s.changes() == 0);
  CHECK(s.countReason(mbe::REASON_MANUAL, mbe::SCOPE_BUFFER) == manual);

  /* another file is read, and the window with the versions of the first one closes */
  CHECK(e.openFile(second, format, SavedEdits::Ignore));
  CHECK(history->isVisible());
  press_all(1, 0);
  CHECK(QString(s.file()) == second);
  CHECK(s.changes() == 0);
  CHECK(!history->isVisible());

  /* mbclean ends during a job: its result is shown when the job is over */
  filters->hide();
  named<QLineEdit>(e, "mbclean_options")->setText("--mode=1 --max-acrosstrack=100");
  run->click();
  auto *process = e.findChild<QProcess *>();
  CHECK(process != nullptr);
  filters_apply->click();
  if (process != nullptr)
    process->waitForFinished(30000);
  CHECK(e.busy());
  CHECK(cleaned->text().startsWith("Running"));
  wait_until(idle);
  CHECK(cleaned->text().startsWith("mbclean would flag"));
  CHECK(!cleaned->text().startsWith("mbclean would flag 0 "));
  CHECK(accept->isEnabled());
  CHECK(reject->isEnabled());

  /* it can be accepted only while it is shown: not after another job ... */
  filters_apply->click();
  wait_until(idle);
  CHECK(!accept->isEnabled());
  CHECK(!reject->isEnabled());
  CHECK(!cleaned->text().startsWith("mbclean would flag"));

  /* ... and not when the preview of the filters has taken its place */
  auto ended = [run] { return run->isEnabled(); };
  run->click();
  wait_until(ended);
  CHECK(accept->isEnabled());
  choose(e, "Filters...");
  auto *label = named<QLabel>(e, "filters_preview_label");
  for (QCheckBox *box : filters->findChildren<QCheckBox *>())
    if (box->text() == "Flag by Beam Number")
      box->setChecked(true);
  wait_until([label] { return !label->text().isEmpty(); });
  CHECK(label->text().startsWith("Would flag"));
  CHECK(!accept->isEnabled());
  CHECK(s.changes() == 0);
  filters->hide();

  /* it is not taken for a file that was opened meanwhile */
  run->click();
  CHECK(e.openFile(first, format, SavedEdits::Apply));
  wait_until(idle);
  wait_until(ended);
  CHECK(QString(s.file()) == first);
  CHECK(cleaned->text().contains("not open any more"));
  CHECK(!accept->isEnabled());
  CHECK(s.changes() == 0);

  CHECK(asked == 0);
  CHECK(e.prepareToClose(nullptr));
  printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
