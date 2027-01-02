/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_qt_test.cc  11/8/2026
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
 * Test of mbeditviz-qt without drawing (null backend):
 *   mbeditviz_qt_test              the windows, menus, buttons and dialogs
 *                                  without data (for ctest), and which
 *                                  command lines ask for the help, which
 *                                  skips the start-up check (asks_for_help)
 *   mbeditviz_qt_test [--gl | --rhi] --data LIST  also with swath data from
 *                                  the datalist LIST, without edits (nothing
 *                                  is written): the file list and status,
 *                                  View All, the grid parameters dialog, Apply
 *                                  (grid and map view), an area picked in the
 *                                  map, which opens the 3D soundings view with
 *                                  the soundings inside it, Generate New Grid,
 *                                  and Quit, which unloads and unlocks the
 *                                  files; with --gl (legacy OpenGL backend) or
 *                                  --rhi (QRhi backend, with the API
 *                                  MB_RENDERER names), each where it is built
 *                                  (77, skipped, elsewhere), which need a
 *                                  display, the views draw
 *   mbeditviz_qt_test [--gl | --rhi] --copies FILE FORMAT N
 *                                  the same with N copies of FILE and its .inf
 *                                  file, made in a temporary directory, and
 *                                  edits: the Erase and Restore modes change
 *                                  the soundings inside the ring of their
 *                                  cursor
 *   mbeditviz_qt_test --bounds FILE FORMAT [FILE FORMAT ...]
 *                                  View All with copies of the FILEs and their
 *                                  .inf files, then the port and starboard
 *                                  points of each ping: its outermost usable
 *                                  beams, or the ship's position if it has no
 *                                  usable beam; the files together must have
 *                                  pings with usable beams, with unusable
 *                                  beams only and without beams
 *   mbeditviz_qt_test --saves FILE FORMAT
 *                                  Edit mode with a copy of FILE and its .inf
 *                                  file: soundings are erased, a new grid is made
 *                                  or the map closed and opened again (both save
 *                                  the edits, as Quit does), and some of them are
 *                                  restored; the edit save file must have each
 *                                  change once, and the file loaded again must
 *                                  have the flags it had
 *   mbeditviz_qt_test --crash FILE FORMAT
 *                                  a second process (--session) edits three
 *                                  copies of FILE and ends without Quit: the
 *                                  edit save files must have its edits, the
 *                                  parameter files must name them, and View
 *                                  Selected and View All ask once about the
 *                                  files that are still locked
 *   mbeditviz_qt_test --unsaved FILE FORMAT
 *                                  edits that cannot be saved, because a folder
 *                                  has the name of the edit save file and, not on
 *                                  Windows, because files cannot grow, as on a
 *                                  full disk: the message, the question of Quit,
 *                                  and nothing is lost once they can be saved
 *   mbeditviz_qt_test [--rhi] --parity-qt LIST EDITS N [OFFSET]
 *                                  edit parity, Qt side (the legacy OpenGL
 *                                  backend, where it is built, 77 elsewhere,
 *                                  or QRhi with --rhi; needs a display): Edit
 *                                  mode, View All, Apply, an area pick, then
 *                                  N mouse clicks in Toggle mode on soundings
 *                                  of the 3D view, Quit; writes each edit made
 *                                  (file, ping, beam, new flag) to EDITS. QRhi
 *                                  stores no screen positions: they are
 *                                  computed for the clicks as the soundings
 *                                  view's picks compute them
 *                                  (mb3dsoundings_screen_positions)
 *   mbeditviz_qt_test --parity-ref LIST EDITS
 *                                  edit parity, reference side (no drawing):
 *                                  the same files in Edit mode, View All,
 *                                  Apply, then the edits of EDITS given
 *                                  straight to mbeditviz_mb3dsoundings_edit(),
 *                                  which the Motif soundings window calls too,
 *                                  then Quit
 *   Run the two on fresh copies of the same data; their .esf and .esf.stream
 *   files must be identical.
 */

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <cstring>
#include <cmath>
#include <string>
#include <thread>
#include <utility>
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

#include "mbeditviz_qt_bridge.h"
#include "mbvq_bridge.h"
#include "mbvq_soundings.h"
#include "mbeditviz_qt_controller.h"
#include "mbeditviz_qt_filelist.h"
#include "mbeditviz_qt_window.h"
#include "mbview_qt_test_messages.h"
#include "mbview_qt_test_reach.h"
#include "mbvq.h"
#include "mbvq_backend.h"
#ifdef MBVQ_HAVE_RHI
#include "mbvq_rhi.h"
#endif

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mb_process.h"
#include "mbv_xtypes.h"
#include "mbview.h"
#include "mbeditviz.h"
/* mbview_area(), the area pick of the mouse */
#include "MB3DView.h"
#include "MB3DSiteList.h"
#include "MB3DRouteList.h"
#include "MB3DNavList.h"
#include "mbviewprivate.h"
}

namespace {

int failures = 0;

void check(bool ok, const std::string &what) {
  std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
    failures++;
}

void spin(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

QAction *menu_action(QMainWindow *window, const char *menu, const char *text) {
  for (QAction *top : window->menuBar()->actions())
    if (top->text() == QString::fromLatin1(menu) && top->menu() != nullptr)
      for (QAction *action : top->menu()->actions())
        if (action->text() == QString::fromLatin1(text))
          return action;
  return nullptr;
}

QPushButton *button(QWidget *window, const QString &text) {
  for (QPushButton *b : window->findChildren<QPushButton *>())
    if (b->text() == text)
      return b;
  return nullptr;
}

QRadioButton *radio(QWidget *window, const char *text) {
  for (QRadioButton *b : window->findChildren<QRadioButton *>())
    if (b->text() == QString::fromLatin1(text))
      return b;
  return nullptr;
}

QString label_containing(QWidget *window, const char *text) {
  for (QLabel *label : window->findChildren<QLabel *>())
    if (label->text().contains(QString::fromLatin1(text)))
      return label->text();
  return QString();
}

QDialog *visible_dialog(QWidget *window, const char *title) {
  for (QDialog *d : window->findChildren<QDialog *>())
    if (d->windowTitle() == QString::fromLatin1(title) && d->isVisible())
      return d;
  return nullptr;
}

/* The 3D soundings view drew a frame and its soundings have screen
   positions. OpenGL stores them while it draws; QRhi stores none, so they are
   computed here, once the view has drawn (its size is known then), as the
   view's picks compute them (mb3dsoundings_screen_positions). */
bool soundings_drawn(QWidget *view, int timeout_ms) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < timeout_ms) {
    bool drawn = true;
#ifdef MBVQ_HAVE_RHI
    if (mbvq::view_state(view).rhi_view)
      drawn = mbvq::view_state(view).drawn;
#endif
    if (drawn) {
      int error = MB_ERROR_NO_ERROR;
      mb3dsoundings_screen_positions(0, &error);
      for (int i = 0; i < mbev_selected.num_soundings; i++)
        if (mbev_selected.soundings[i].winx != 0 || mbev_selected.soundings[i].winy != 0)
          return true;
    }
    spin(50);
  }
  (void)view;
  return false;
}

/* The cursor of the Erase and Restore modes: a ring, and a click changes the
   soundings inside it and no others (mbview_qt_test_reach.h). Erase flags
   them, Restore then unflags them again. */
void check_reach(QWidget *window, QWidget *view) {
  for (const bool erase : {true, false}) {
    const std::string mode = erase ? "Erase" : "Restore";
    radio(window, mode.c_str())->click();
    const mbvq_test::Ring ring = mbvq_test::measure_ring(view);
    check(mbvq_test::ring_fits(ring, erase ? QColor(220, 0, 0) : QColor(0, 150, 0), mbvq_c_soundings_erase_reach()),
          "the cursor of the " + mode + " mode is a ring: " + mbvq_test::ring_text(ring));
    const mbvq_test::Clicks clicks = mbvq_test::click_beside(view, ring, erase, mbev_selected, 10);
    check(clicks.wrong == 0 && clicks.near_in > 5 && clicks.near_out > 5,
          "clicks in the " + mode + " mode change what is inside the ring: " + mbvq_test::clicks_text(clicks));
  }
}

/* the backend of --rhi: QRhi with the API that MB_RENDERER names, the
   platform's otherwise; false where this build has no QRhi drawing */
bool set_rhi_backend() {
  if (!mbvq::backend_built(mbvq::Backend::Rhi))
    return false;
  mbvq::Backend chosen = mbvq::Backend::Rhi;
  mbvq::RhiApi api = mbvq::RhiApi::Default;
  std::string message;
  mbvq::choose_renderer(std::getenv("MB_RENDERER"), &chosen, &api, &message);
  mbvq::set_backend(mbvq::Backend::Rhi, chosen == mbvq::Backend::Rhi ? api : mbvq::RhiApi::Default);
  return true;
}

/* the test ends after seconds even if it hangs */
void start_watchdog(int seconds) {
  std::thread([seconds] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::fprintf(stderr, "mbeditviz_qt_test: watchdog, stopped after %d s\n", seconds);
    std::fflush(stdout);
    std::_Exit(4);
  }).detach();
}

/* whether the help is asked for, on a command line after the program's name
   (asks_for_help, the start-up check's skip); argv must stay as it is */
void check_help() {
  const struct {
    std::vector<std::string> arguments;
    bool help;
  } cases[] = {{{"-H"}, true},
               {{"-h"}, true},
               {{"--help"}, true},
               {{"--h"}, true},
               {{"--he"}, true},
               {{"--hel"}, true},
               {{"-VH"}, true},
               {{"-vh"}, true},
               {{"-G", "-h"}, true},
               {{"-GgH"}, true},
               {{"--input=x", "-H"}, true},
               {{"--format=x", "-H"}, true},
               {{"file", "-H"}, true},
               {{"-I", "--", "-H"}, true},
               {{"-I", "-H"}, false},
               {{"-i", "-H"}, false},
               {{"--input", "-H"}, false},
               {{"--in", "-H"}, false},
               {{"--i", "-H"}, false},
               {{"--format", "-H"}, false},
               {{"--for", "-H"}, false},
               {{"-Fh"}, false},
               {{"-fh"}, false},
               {{"-F", "-H"}, false},
               {{"-f", "-H"}, false},
               {{"--", "-H"}, false},
               {{"--help=x"}, false},
               {{"--helpx"}, false},
               {{"-I", "file", "-V", "-G"}, false},
               {{}, false}};
  for (const auto &c : cases) {
    std::vector<std::string> strings(1, "mbeditviz-qt");
    strings.insert(strings.end(), c.arguments.begin(), c.arguments.end());
    std::vector<char *> argv;
    for (std::string &argument : strings)
      argv.push_back(&argument[0]);
    argv.push_back(nullptr);
    const std::vector<char *> before = argv;
    const bool help = mbevq::asks_for_help(static_cast<int>(strings.size()), argv.data());
    std::string line;
    for (const std::string &argument : c.arguments)
      line += (line.empty() ? "" : " ") + argument;
    check(help == c.help && argv == before, "asks_for_help(" + (line.empty() ? std::string("nothing") : line) +
                                                ") is " + (c.help ? "true" : "false") + ", argv unchanged");
  }
}

/* the Motif button labels, converted as the window converts them */
const QString kViewAll = mbvq::label_text(":::t\"View\":t\"All\"\"Files\"");
const QString kViewSelected = mbvq::label_text(":::t\"View\":t\"Selected\"\"Files\"");
const QString kRemove = mbvq::label_text(":::t\"Remove\":t\"Selected\"\"Files\"");

/* The map has the track of each file. A track's line on the seafloor has points
   between two pings that lie in different cells of the grid. */
void check_tracks(int files) {
  struct mbview_struct *data = nullptr;
  int tracks = 0, crossing = 0, draped = 0, error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, 0, &data, &error);
  mbview_getnavcount(0, 0, &tracks, &error);
  const auto cell = [data](const mbev_ping_struct &ping) {
    return std::make_pair(static_cast<int>((ping.navlonx - data->primary_xmin) / data->primary_dx),
                          static_cast<int>((ping.navlaty - data->primary_ymin) / data->primary_dy));
  };
  for (int i = 0; i < files; i++) {
    bool crosses = false;
    for (int j = 1; j < mbev_files[i].num_pings; j++)
      crosses = crosses || cell(mbev_files[i].pings[j]) != cell(mbev_files[i].pings[j - 1]);
    crossing += crosses ? 1 : 0;
    int pings = 0, points = 0;
    mbview_getnavpointcount(0, 0, i, &pings, &points, &error);
    draped += points > 0 ? 1 : 0;
  }
  check(tracks == files && draped == crossing,
        "the map has the tracks of the " + std::to_string(files) + " files, " + std::to_string(draped) + " of the " +
            std::to_string(crossing) + " that cross grid cells with their line on the seafloor");
}

}  // namespace

/* Apply in the grid parameters window: the loaded files are gridded */
bool apply_grid(MbeditvizWindow &window) {
  spin(200);
  QDialog *grid = visible_dialog(&window, "Grid Parameters");
  if (grid == nullptr)
    return false;
  button(grid, QStringLiteral("Apply"))->click();
  spin(300);
  return mbev_grid.status == MBEV_GRID_VIEWED && mbev_num_files_loaded == mbev_num_files;
}

/* open the datalist, Edit mode, View All, Apply: files loaded and gridded */
bool parity_open(MbeditvizWindow &window, const char *datalist) {
  char program[] = "mbeditviz-qt";
  char opt_i[] = "-I";
  std::string list = datalist;
  char *args[] = {program, opt_i, list.data(), nullptr};
  window.controller()->init(3, args);
  spin(200);
  window.controller()->setEditMode(true);
  button(&window, kViewAll)->click();
  return apply_grid(window);
}

struct Edit {
  int ifile, iping, ibeam, flag;
};

/* Under QRhi the test ends through the event loop's quit, as the program
   does: aboutToQuit deletes the closed windows before the QApplication goes
   (a QRhiWidget window left for that leaves the Vulkan swapchain behind its
   surface). */
void leave_event_loop() {
  if (mbvq::backend() != mbvq::Backend::Rhi)
    return;
  QTimer::singleShot(0, qApp, &QCoreApplication::quit);
  QApplication::exec();
}

/* the Qt side: real mouse clicks in Toggle mode on soundings of the 3D view */
int parity_qt(const char *datalist, const char *edits_file, int count, int offset) {
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  check(parity_open(window, datalist), "Edit mode, View All and Apply load and grid the files");

  /* an area across the middle of the map opens the 3D soundings view */
  QElapsedTimer timer;
  timer.start();
  while (mbvq_c_lastdrawrez(0) != MBVQ_REZ_FULL && timer.elapsed() < 20000)
    spin(50);
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, 0, &data, &error);
  mbview_area(0, MBV_AREALENGTH_DOWN, data->width * 2 / 5, data->height / 2);
  mbview_area(0, MBV_AREALENGTH_MOVE, data->width * 3 / 5, data->height / 2);
  mbview_area(0, MBV_AREALENGTH_UP, data->width * 3 / 5, data->height / 2);
  spin(500);
  mbvq::SoundingsWindow *soundings = mbvq::soundings_window();
  QWidget *view = soundings != nullptr ? soundings->widget()->view() : nullptr;
  check(view != nullptr && mbev_selected.num_soundings > 0,
        "the soundings view opens with " + std::to_string(mbev_selected.num_soundings) + " soundings");
  if (view == nullptr || mbev_selected.num_soundings == 0)
    return 1;
#ifdef MBVQ_HAVE_RHI
  if (mbvq::backend() == mbvq::Backend::Rhi)
    check(mbvq::view_state(view).rhi_view, "the soundings view is a QRhi view");
#endif
  check(soundings_drawn(view, 20000), "the soundings view drew and the soundings have screen positions");

  /* clicks on soundings spread over the selection; each click must change
     exactly one sounding, which is recorded */
  const double ratio = view->devicePixelRatioF();
  const int width = static_cast<int>(std::lround(view->width() * ratio));
  const int height = static_cast<int>(std::lround(view->height() * ratio));
  std::vector<Edit> edits;
  std::vector<char> before(static_cast<size_t>(mbev_selected.num_soundings));
  const int n = mbev_selected.num_soundings;
  for (int k = 0; k < count; k++) {
    /* the screen positions of the current camera (QRhi stores none) */
    {
      int error = MB_ERROR_NO_ERROR;
      mb3dsoundings_screen_positions(0, &error);
    }
    int i = (offset + (k * 9973) + k * n / count) % n;
    /* the next sounding inside the view */
    int tries = 0;
    while (tries < n && (mbev_selected.soundings[i].winx < 5 || mbev_selected.soundings[i].winx > width - 5 ||
                         mbev_selected.soundings[i].winy < 5 || mbev_selected.soundings[i].winy > height - 5)) {
      i = (i + 1) % n;
      tries++;
    }
    for (int j = 0; j < n; j++)
      before[j] = mbev_selected.soundings[j].beamflag;
    const QPointF position(mbev_selected.soundings[i].winx / ratio, (height - 1 - mbev_selected.soundings[i].winy) / ratio);
    QMouseEvent press(QEvent::MouseButtonPress, position, view->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &release);
    spin(150);
    int changed = 0;
    for (int j = 0; j < n; j++)
      if (mbev_selected.soundings[j].beamflag != before[j]) {
        changed++;
        const auto &s = mbev_selected.soundings[j];
        edits.push_back({s.ifile, s.iping, s.ibeam, static_cast<unsigned char>(s.beamflag)});
      }
    if (changed != 1)
      std::printf("      click %d changed %d soundings\n", k, changed);
  }
  check(static_cast<int>(edits.size()) == count, std::to_string(edits.size()) + " soundings edited by " +
                                                     std::to_string(count) + " clicks");
  std::ofstream out(edits_file);
  for (const Edit &e : edits)
    out << e.ifile << ' ' << e.iping << ' ' << e.ibeam << ' ' << e.flag << '\n';
  out.close();

  /* Dismiss, then Quit: the edits are written */
  mbvq_c_soundings_dismiss();
  window.close();
  spin(300);
  check(mbev_num_files_loaded == 0, "Quit unloads the files");
  std::printf("%d failures\n", failures);
  leave_event_loop();
  return failures == 0 ? 0 : 1;
}

/* the reference side: the recorded edits given straight to the edit function */
int parity_ref(const char *datalist, const char *edits_file) {
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  check(parity_open(window, datalist), "Edit mode, View All and Apply load and grid the files");
  std::ifstream in(edits_file);
  Edit e;
  int count = 0;
  while (in >> e.ifile >> e.iping >> e.ibeam >> e.flag) {
    mbeditviz_mb3dsoundings_edit(e.ifile, e.iping, e.ibeam, static_cast<char>(e.flag), MB3DSDG_EDIT_FLUSH);
    count++;
  }
  check(count > 0, std::to_string(count) + " edits replayed");
  window.close();
  spin(300);
  check(mbev_num_files_loaded == 0, "Quit unloads the files");
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

/* The port and starboard points of all pings. The positions of unusable beams
   are never calculated, so a ping without a usable beam has only the ship's.
   arguments: file, format, file, format, ... */
int swath_bounds(int count, char **arguments) {
  QTemporaryDir copies;
  std::string datalist = copies.filePath(QStringLiteral("copies.mb-1")).toLocal8Bit().toStdString();
  std::ofstream list(datalist);
  for (int i = 0; i + 1 < count; i += 2) {
    const QFileInfo file(QString::fromLocal8Bit(arguments[i]));
    const QString copy = copies.filePath(file.fileName()), inf = QStringLiteral(".inf");
    check(QFile::copy(file.filePath(), copy) && QFile::copy(file.filePath() + inf, copy + inf),
          file.fileName().toStdString() + " and its .inf file are copied");
    list << file.fileName().toStdString() << ' ' << arguments[i + 1] << '\n';
  }
  list.close();
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  char program[] = "mbeditviz-qt";
  char opt_i[] = "-I";
  char *args[] = {program, opt_i, datalist.data(), nullptr};
  window.controller()->init(3, args);
  spin(200);
  window.controller()->setEditMode(false);
  button(&window, kViewAll)->click();
  spin(200);
  check(mbev_num_files == count / 2 && mbev_num_files_loaded == mbev_num_files,
        "View All loads " + std::to_string(mbev_num_files_loaded) + " files");

  const char *kinds[] = {"pings with usable beams have their points at the outermost ones",
                         "pings with unusable beams only have their points at the ship",
                         "pings without beams have their points at the ship"};
  int pings[3] = {0, 0, 0}, right[3] = {0, 0, 0};
  for (int i = 0; i < mbev_num_files; i++)
    for (int j = 0; j < mbev_files[i].num_pings; j++) {
      const struct mbev_ping_struct &ping = mbev_files[i].pings[j];
      int port = -1, stbd = -1;
      for (int k = 0; k < ping.beams_bath; k++) {
        if (mb_beam_check_flag_unusable(ping.beamflag[k]))
          continue;
        if (port < 0 || ping.bathacrosstrack[k] < ping.bathacrosstrack[port])
          port = k;
        if (stbd < 0 || ping.bathacrosstrack[k] > ping.bathacrosstrack[stbd])
          stbd = k;
      }
      const int kind = port >= 0 ? 0 : (ping.beams_bath > 0 ? 1 : 2);
      const double *lon = ping.bathlon, *lat = ping.bathlat;
      pings[kind]++;
      if (ping.portlon == (kind == 0 ? lon[port] : ping.navlon) && ping.portlat == (kind == 0 ? lat[port] : ping.navlat) &&
          ping.stbdlon == (kind == 0 ? lon[stbd] : ping.navlon) && ping.stbdlat == (kind == 0 ? lat[stbd] : ping.navlat))
        right[kind]++;
      else
        std::printf("      file %d ping %d: ship %f %f, port %g %g, starboard %g %g\n", i, j, ping.navlon, ping.navlat,
                    ping.portlon, ping.portlat, ping.stbdlon, ping.stbdlat);
    }
  for (int kind = 0; kind < 3; kind++)
    check(pings[kind] > 0 && right[kind] == pings[kind],
          std::to_string(right[kind]) + " of " + std::to_string(pings[kind]) + " " + kinds[kind]);

  window.close();
  spin(200);
  check(mbev_num_files_loaded == 0, "Quit unloads the files");
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

/* the flags of all soundings of the loaded files */
std::vector<int> loaded_flags() {
  std::vector<int> flags;
  for (int i = 0; i < mbev_num_files; i++)
    for (int j = 0; mbev_files[i].load_status && j < mbev_files[i].num_pings; j++)
      for (int k = 0; k < mbev_files[i].pings[j].beams_bath; k++)
        flags.push_back(static_cast<unsigned char>(mbev_files[i].pings[j].beamflag[k]));
  return flags;
}

/* gives soundings another flag, as the 3D soundings window does */
void set_flags(const std::vector<Edit> &soundings, int flag) {
  for (const Edit &e : soundings)
    mbeditviz_mb3dsoundings_edit(e.ifile, e.iping, e.ibeam, static_cast<char>(flag), MB3DSDG_EDIT_NOFLUSH);
  mbeditviz_mb3dsoundings_edit(0, 0, 0, MB_FLAG_NULL, MB3DSDG_EDIT_FLUSHPREVIOUS);
}

/* The edits are saved each time the grid goes: with Generate New Grid, when the
   map is closed and with Quit. A sounding that gets back the flag it was loaded
   with after one of them has to be saved again. */
int saved_edits(const char *file, const char *format) {
  QTemporaryDir copies;
  const std::string datalist = mbvq_test::make_copies(copies, file, format, 1);
  check(!datalist.empty(), "a copy of the swath file and its .inf file");
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  const bool opened = !datalist.empty() && parity_open(window, datalist.c_str());
  check(opened, "Edit mode, View All and Apply load and grid the file");
  if (!opened)
    return 1;

  /* ends a session and starts the next one: Quit, without closing the window, and View All */
  const auto next_session = [&window] {
    const std::vector<int> flags = loaded_flags();
    mbeditviz_qt_quit();
    check(mbev_num_files_loaded == 0, "Quit unloads the file");
    button(&window, kViewAll)->click();
    const std::vector<int> again = loaded_flags();
    size_t different = 0;
    for (size_t i = 0; i < flags.size() && i < again.size(); i++)
      different += flags[i] != again[i] ? 1 : 0;
    check(again.size() == flags.size() && different == 0, "loaded again, " + std::to_string(different) + " of " +
                                                              std::to_string(flags.size()) + " soundings have another flag");
  };

  /* the first session flags one of four groups of the good soundings, as a filter does */
  const int by_filter = MB_FLAG_FLAG + MB_FLAG_FILTER, by_hand = MB_FLAG_FLAG + MB_FLAG_MANUAL;
  std::vector<Edit> group[4];
  size_t count = 0;
  for (int j = 0; j < mbev_files[0].num_pings; j++)
    for (int k = 0; k < mbev_files[0].pings[j].beams_bath; k++)
      if (mb_beam_ok(mbev_files[0].pings[j].beamflag[k]))
        group[count++ % 4].push_back({0, j, k, MB_FLAG_NONE});
  check(group[3].size() > 100, "the file has " + std::to_string(count) + " good soundings");
  set_flags(group[3], by_filter);
  next_session();
  check(apply_grid(window), "Apply grids the file");

  /* the second one erases the other groups and restores this one, and makes a new grid */
  for (int i = 0; i < 3; i++)
    set_flags(group[i], by_hand);
  set_flags(group[3], MB_FLAG_NONE);
  menu_action(&window, "Options", "Generate New Grid")->trigger();
  check(apply_grid(window), "Generate New Grid and Apply grid it again");
  size_t kept = 0;
  for (const Edit &e : group[3])
    kept += static_cast<unsigned char>(mbev_files[0].pings[e.iping].beamflagorg[e.ibeam]) == by_filter ? 1 : 0;
  check(kept == group[3].size(), "the flags from the file, which erasing a restored sounding gives back, are kept");

  /* then it restores the first group and flags the last one again, and closes the map */
  set_flags(group[0], MB_FLAG_NONE);
  set_flags(group[3], by_filter);
  window.controller()->mapWindow()->close();
  spin(100);
  check(mbev_grid.status == MBEV_GRID_NONE, "the map is closed");
  button(&window, kViewAll)->click();
  check(apply_grid(window), "View All and Apply open it again");

  /* at last it restores the second group; the third one stays erased */
  set_flags(group[1], MB_FLAG_NONE);
  next_session();

  struct mb_esf_struct esf;
  mb_path esffile = "";
  int error = MB_ERROR_NO_ERROR;
  const bool read = mb_esf_load(0, name, mbev_files[0].path, true, MBP_ESF_NOWRITE, esffile, &esf, &error) == MB_SUCCESS;
  const size_t saved = read ? static_cast<size_t>(esf.nedit) : 0;
  const size_t changes = 2 * (group[0].size() + group[1].size()) + group[2].size() + 3 * group[3].size();
  if (read)
    mb_esf_close(0, &esf, &error);
  check(saved == changes, std::to_string(changes) + " changes of flags, " + std::to_string(saved) + " edits in the edit save file");

  window.close();
  spin(200);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

/* the message boxes of the program, answered with a click on a button */
class Boxes final : public QObject {
 public:
  Boxes() { startTimer(5); }
  /* the button; QMessageBox::NoButton: the one that is no standard button */
  QMessageBox::StandardButton answer = QMessageBox::Ok;
  /* called before the click */
  std::function<void()> before;
  /* the texts since the last call */
  QStringList take() { return std::exchange(texts_, QStringList()); }

 protected:
  void timerEvent(QTimerEvent *) override {
    QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    if (box == nullptr)
      return;
    texts_.append(box->text());
    if (before)
      std::exchange(before, nullptr)();
    for (QAbstractButton *button : box->buttons())
      if (box->standardButton(button) == answer) {
        button->click();
        return;
      }
    box->reject();
  }

 private:
  QStringList texts_;
};

/* every step-th good sounding of a loaded file, from the first-th on */
std::vector<Edit> good_soundings(int ifile, int first, int step) {
  std::vector<Edit> soundings;
  int count = 0;
  for (int j = 0; j < mbev_files[ifile].num_pings; j++)
    for (int k = 0; k < mbev_files[ifile].pings[j].beams_bath; k++)
      if (mb_beam_ok(mbev_files[ifile].pings[j].beamflag[k]) && count++ % step == first)
        soundings.push_back({ifile, j, k, MB_FLAG_NONE});
  return soundings;
}

/* the second process of --crash: it erases soundings of the first two files, restores some of them in a later
   step, writes the flags of all soundings to flags_file and ends without Quit and without closing its files */
int crash_session(const char *datalist, const char *flags_file) {
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  if (!parity_open(window, datalist))
    return 1;
  for (int i = 0; i < 2; i++) {
    const std::vector<Edit> some = good_soundings(i, 0, 3), others = good_soundings(i, 1, 30);
    set_flags(some, MB_FLAG_FLAG + MB_FLAG_MANUAL);
    set_flags(others, MB_FLAG_FLAG + MB_FLAG_FILTER);
    set_flags(std::vector<Edit>(some.begin(), some.begin() + some.size() / 2), MB_FLAG_NONE);
  }
  std::ofstream out(flags_file);
  for (int flag : loaded_flags())
    out << flag << '\n';
  out.close();
  std::_Exit(0);
}

/* whether the parameter file of a swath file names its edit save file, for mbprocess */
bool names_edits(const char *path) {
  struct mb_process_struct process;
  int error = MB_ERROR_NO_ERROR;
  return mb_pr_readpar(0, const_cast<char *>(path), false, &process, &error) == MB_SUCCESS &&
         process.mbp_edit_mode == MBP_EDIT_ON &&
         QFileInfo(QString::fromLocal8Bit(process.mbp_editfile)) ==
             QFileInfo(QString::fromLocal8Bit(path) + QStringLiteral(".esf"));
}

int after_crash(const char *file, const char *format) {
  QTemporaryDir copies;
  const std::string datalist = mbvq_test::make_copies(copies, file, format, 3);
  check(!datalist.empty(), "three copies of the swath file and its .inf file");
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);

  const QString flags_file = copies.filePath(QStringLiteral("flags.txt"));
  QProcess session;
  session.setProcessChannelMode(QProcess::ForwardedChannels);
  session.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--session"), QString::fromLocal8Bit(datalist.c_str()), flags_file});
  check(session.waitForFinished(40000) && session.exitStatus() == QProcess::NormalExit && session.exitCode() == 0,
        "a session of another process that ends without Quit");
  std::vector<int> flags;
  std::ifstream in(flags_file.toLocal8Bit().constData());
  for (int flag; in >> flag;)
    flags.push_back(flag);

  MbeditvizWindow window;
  window.show();
  char program[] = "mbeditviz-qt", opt_i[] = "-I";
  std::string list = datalist;
  char *args[] = {program, opt_i, list.data(), nullptr};
  window.controller()->init(3, args);
  window.controller()->setEditMode(true);
  bool uselockfiles = false; /* lock files are off on Windows, or with uselockfiles:0 */
  mb_uselockfiles(0, &uselockfiles);
  const auto lock = [](int i) { return QString::fromLocal8Bit(mbev_files[i].path) + QStringLiteral(".lck"); };
  int locked = 0, named = 0;
  for (int i = 0; i < mbev_num_files; i++) {
    locked += QFile::exists(lock(i)) ? 1 : 0;
    named += names_edits(mbev_files[i].path) ? 1 : 0;
  }
  check(mbev_num_files == 3 && locked == (uselockfiles ? 3 : 0),
        std::to_string(locked) + " of its 3 files are still locked");
  check(named == 2, "the parameter files of the " + std::to_string(named) + " edited ones name the edit save file");

  /* without a yes the locked files stay closed, and nothing more is said about them; without lock files nothing is asked */
  Boxes boxes;
  const auto asked = [&boxes](int files) {
    const QStringList texts = boxes.take();
    return texts.size() == 1 && texts.first().startsWith(QStringLiteral("%1 files are locked:").arg(files)) &&
           texts.first().contains(QStringLiteral("running <mbeditviz-qt>"));
  };
  if (uselockfiles) {
    boxes.answer = QMessageBox::No;
    window.controller()->setSelectedRows({0, 2});
    button(&window, kViewSelected)->click();
    check(asked(2) && mbev_num_files_loaded == 0, "View Selected asks once about two locked files; No loads none of them");
    check(QFile::remove(lock(2)), "the lock of the third file is removed");
    button(&window, kViewAll)->click();
    check(asked(2) && mbev_num_files_loaded == 1 && mbev_files[2].load_status,
          "View All asks once about the other two; No loads the third file only");
    boxes.answer = QMessageBox::Yes;
    button(&window, kViewAll)->click();
    check(asked(2) && mbev_num_files_loaded == 3, "View All asks again; Yes loads all files");
  }
  else {
    button(&window, kViewAll)->click();
    check(boxes.take().isEmpty() && mbev_num_files_loaded == 3, "View All loads all files and asks nothing");
  }

  const std::vector<int> again = loaded_flags();
  size_t different = 0;
  for (size_t i = 0; i < flags.size() && i < again.size(); i++)
    different += flags[i] != again[i] ? 1 : 0;
  check(!flags.empty() && again.size() == flags.size() && different == 0,
        std::to_string(different) + " of " + std::to_string(flags.size()) +
            " soundings have another flag than at the end of the session");

  /* a lock of another user stays */
  if (uselockfiles) {
    mbeditviz_qt_quit();
    std::ofstream(lock(1).toLocal8Bit().constData()) << "# locked\nLocking Program: mbedit\nLocking User: someone else\n"
                                                        "Locking CPU: elsewhere\nLocking Time: then\nLocking Purpose ID: 2\n";
    button(&window, kViewAll)->click();
    const QStringList texts = boxes.take();
    check(texts.size() == 1 && texts.first().startsWith(QStringLiteral("Unable to open input file:")) &&
              mbev_num_files_loaded == 2 && QFile::exists(lock(1)),
          "a file locked by another user is refused");
  }

  window.close();
  spin(200);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

#ifndef _WIN32
/* as on a full disk: no file of this process gets larger than size; -1: no limit any more */
void limit_file_size(qint64 size) {
  std::signal(SIGXFSZ, SIG_IGN);
  struct rlimit limit;
  getrlimit(RLIMIT_FSIZE, &limit);
  limit.rlim_cur = size < 0 ? limit.rlim_max : static_cast<rlim_t>(size);
  setrlimit(RLIMIT_FSIZE, &limit);
}
#endif

int unsaved_edits(const char *file, const char *format) {
  QTemporaryDir copies;
  const std::string datalist = mbvq_test::make_copies(copies, file, format, 2);
  check(!datalist.empty(), "two copies of the swath file and its .inf file");
  int qt_argc = 1;
  char name[] = "mbeditviz_qt_test";
  char *qt_argv[] = {name, nullptr};
  QApplication app(qt_argc, qt_argv);
  MbeditvizWindow window;
  window.show();
  const bool opened = !datalist.empty() && parity_open(window, datalist.c_str());
  check(opened, "Edit mode, View All and Apply load and grid the files");
  if (!opened)
    return 1;
  Boxes boxes;
  const QString told = QStringLiteral("Unable to save the edits of ");
  const int by_hand = MB_FLAG_FLAG + MB_FLAG_MANUAL;
  const auto esf = [](int i) { return QString::fromLocal8Bit(mbev_files[i].path) + QStringLiteral(".esf"); };
  /* whether the files loaded by a new session have the flags of this one */
  const auto saved = [&window] {
    const std::vector<int> flags = loaded_flags();
    mbeditviz_qt_quit();
    button(&window, kViewAll)->click();
    return apply_grid(window) && loaded_flags() == flags;
  };

  const std::vector<Edit> first = good_soundings(0, 0, 4), second = good_soundings(0, 1, 4), other = good_soundings(1, 0, 4);
  const QString name0 = QString::fromLocal8Bit(mbev_files[0].name);
  QStringList texts;

#ifndef _WIN32
  /* the disk has space for the first edit, but not for the larger parameter file that names the edit save file */
  const QString par = QString::fromLocal8Bit(mbev_files[0].path) + QStringLiteral(".par");
  limit_file_size(1200);
  set_flags({first.front()}, by_hand);
  texts = boxes.take();
  limit_file_size(-1);
  check(texts.size() == 1 && texts.first().simplified().startsWith(told + name0) &&
            QFileInfo(esf(0)).size() == 1024 + 16 && QFileInfo(par).size() <= 1200,
        "a message says it when only the parameter file cannot be written");
  set_flags({first.front()}, MB_FLAG_NONE);
  check(boxes.take().isEmpty() && names_edits(mbev_files[0].path) && QFileInfo(par).size() > 1200 && saved(),
        "with space again the next step writes it");
  mbeditviz_qt_quit();
  QFile::remove(esf(0));
  button(&window, kViewAll)->click();
  check(apply_grid(window), "the files are opened again without edits");
#endif

  /* folders have the names of the edit save files */
  QDir().mkdir(esf(0));
  QDir().mkdir(esf(1));
  std::vector<Edit> both = first;
  both.insert(both.end(), other.begin(), other.end());
  set_flags(both, by_hand);
  texts = boxes.take();
  check(texts.size() == 1 && texts.first().simplified().startsWith(told + QStringLiteral("2 files: ") + name0),
        "a message says that the edits of both files cannot be saved");
  QDir().rmdir(esf(1));
  set_flags(second, by_hand);
  check(boxes.take().isEmpty() && QFileInfo(esf(1)).size() > 1024,
        "the next step saves those of the second file and does not say it again");
  boxes.answer = QMessageBox::Cancel;
  window.close();
  texts = boxes.take();
  check(texts.size() == 1 && texts.first().contains(told.trimmed()) && window.isVisible() && mbev_num_files_loaded == 2,
        "Quit asks; with Cancel the program goes on");
  QDir().rmdir(esf(0));
  set_flags(other, MB_FLAG_NONE);
  check(boxes.take().isEmpty() && saved(), "without the folder the next step, in any file, saves them");

#ifndef _WIN32
  /* the disk gets full while edits are written: some of them may be in the file. Those that are undone before
     there is space again must be undone in the file as well */
  limit_file_size(QFileInfo(esf(0)).size() + 160);
  set_flags(first, MB_FLAG_NONE);
  texts = boxes.take();
  set_flags(first, by_hand);
  const QStringList more = boxes.take();
  limit_file_size(-1);
  check(texts.size() == 1 && more.isEmpty(), "a message says it when the disk is full, and once");
  set_flags(other, by_hand);
  check(boxes.take().isEmpty() && saved(), "with space again the next step saves them");

  /* the disk is full before the edit save file is made: only its name is there */
  mbeditviz_qt_quit();
  QFile::remove(esf(1));
  button(&window, kViewAll)->click();
  check(apply_grid(window), "the files are opened again, the second one without an edit save file");
  limit_file_size(0);
  set_flags(other, by_hand);
  texts = boxes.take();
  limit_file_size(-1);
  check(texts.size() == 1 && QFileInfo(esf(1)).size() == 0, "a message says it when the new edit save file stays empty");
  set_flags(second, MB_FLAG_NONE);
  std::string header(12, ' ');
  std::ifstream(esf(1).toLocal8Bit().constData()).read(&header[0], 12);
  check(header == "ESFVERSION03" && saved(), "with space again the next step writes its header and the edits");
#endif

  /* Quit without the edits, and after another try */
  const std::vector<int> before = loaded_flags();
  for (const QMessageBox::StandardButton answer : {QMessageBox::NoButton, QMessageBox::Retry}) {
    mbeditviz_qt_regrid();
    check(apply_grid(window), "Generate New Grid and Apply grid the files again");
    QFile::rename(esf(0), esf(0) + QStringLiteral(".kept"));
    QDir().mkdir(esf(0));
    set_flags(first, MB_FLAG_NONE);
    const std::vector<int> flags = loaded_flags();
    texts = boxes.take();
    check(texts.size() == 1 && texts.first().simplified().startsWith(told + name0) && flags != before,
          "a message says that the edits of the file cannot be saved");
    const auto back = [&esf] {
      QDir().rmdir(esf(0));
      QFile::rename(esf(0) + QStringLiteral(".kept"), esf(0));
    };
    boxes.answer = answer;
    if (answer == QMessageBox::Retry)
      boxes.before = back;
    const bool closed = answer == QMessageBox::Retry ? window.close() : window.controller()->prepareToClose();
    check(closed && boxes.take().size() == 1 && mbev_num_files_loaded == 0,
          answer == QMessageBox::Retry ? "Quit asks; Retry saves them" : "Quit asks; Quit gives them up");
    if (answer != QMessageBox::Retry)
      back();
    button(&window, kViewAll)->click();
    check(loaded_flags() == (answer == QMessageBox::Retry ? flags : before), "the flags of the files loaded again");
  }
  check(!window.isVisible(), "the window is closed");

  window.close();
  spin(200);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  /* --rhi: the QRhi backend for the modes that draw */
  const bool rhi = argc > 1 && std::strcmp(argv[1], "--rhi") == 0;
  if (rhi) {
    argc--;
    argv++;
    if (!set_rhi_backend()) {
      std::printf("skipped: this build has no QRhi drawing\n");
      return 77;
    }
    start_watchdog(240);
  }
  if (argc >= 5 && std::strcmp(argv[1], "--parity-qt") == 0) {
    if (!rhi) {
      /* a build without the legacy OpenGL backend would draw with QRhi */
      if (!mbvq::backend_built(mbvq::Backend::LegacyGL)) {
        std::printf("skipped: this build has no legacy OpenGL drawing\n");
        return 77;
      }
      mbvq::set_backend(mbvq::Backend::LegacyGL);
    }
    return parity_qt(argv[2], argv[3], std::atoi(argv[4]), argc > 5 ? std::atoi(argv[5]) : 0);
  }
  if (argc == 4 && std::strcmp(argv[1], "--parity-ref") == 0) {
    mbvq::set_backend(mbvq::Backend::Null);
    return parity_ref(argv[2], argv[3]);
  }
  if (argc >= 4 && argc % 2 == 0 && std::strcmp(argv[1], "--bounds") == 0) {
    mbvq::set_backend(mbvq::Backend::Null);
    start_watchdog(100);
    return swath_bounds(argc - 2, argv + 2);
  }
  if (argc == 4 && std::strcmp(argv[1], "--saves") == 0) {
    mbvq::set_backend(mbvq::Backend::Null);
    start_watchdog(50);
    return saved_edits(argv[2], argv[3]);
  }
  if (argc == 4 && (std::strcmp(argv[1], "--session") == 0 || std::strcmp(argv[1], "--crash") == 0 ||
                    std::strcmp(argv[1], "--unsaved") == 0)) {
    mbvq::set_backend(mbvq::Backend::Null);
    start_watchdog(50);
    if (std::strcmp(argv[1], "--session") == 0)
      return crash_session(argv[2], argv[3]);
    return std::strcmp(argv[1], "--crash") == 0 ? after_crash(argv[2], argv[3]) : unsaved_edits(argv[2], argv[3]);
  }
  const char *datalist = nullptr;
  bool gl = argc > 1 && std::strcmp(argv[1], "--gl") == 0;
  if (gl) {
    argc--;
    argv++;
    /* a build without the legacy OpenGL backend would draw with QRhi */
    if (!mbvq::backend_built(mbvq::Backend::LegacyGL)) {
      std::printf("skipped: this build has no legacy OpenGL drawing\n");
      return 77;
    }
  }
  QTemporaryDir copies;
  std::string copies_list;
  if (argc == 3 && std::strcmp(argv[1], "--data") == 0)
    datalist = argv[2];
  else if (argc == 5 && std::strcmp(argv[1], "--copies") == 0) {
    copies_list = mbvq_test::make_copies(copies, argv[2], argv[3], std::atoi(argv[4]));
    if (copies_list.empty()) {
      std::fprintf(stderr, "mbeditviz_qt_test: could not copy %s and its .inf file\n", argv[2]);
      return 1;
    }
    datalist = copies_list.c_str();
    start_watchdog(100);
  }
  else if (argc != 1 || gl || rhi) {
    std::fprintf(stderr, "usage: mbeditviz_qt_test [[--gl | --rhi] (--data datalist | --copies file format n)] | "
                         "--bounds file format [file format ...] | --saves file format | "
                         "--crash file format | --unsaved file format | "
                         "[--rhi] --parity-qt list edits n [offset] | --parity-ref list edits\n");
    return 2;
  }
  /* before any backend or QApplication: asks_for_help() is pure */
  if (datalist == nullptr && !gl && !rhi)
    check_help();
  if (!rhi)
    mbvq::set_backend(gl ? mbvq::Backend::LegacyGL : mbvq::Backend::Null);
  /* the checks that draw: with OpenGL or QRhi */
  gl = gl || rhi;
  int qt_argc = 1;
  QApplication app(qt_argc, argv);
  MbeditvizWindow window;
  window.show();

  /* the window as Motif: menus, mode, buttons, status */
  check(window.windowTitle() == QStringLiteral("MBeditviz"), "the window title is that of Motif");
  check(menu_action(&window, "File", "Open Swath Data") != nullptr && menu_action(&window, "File", "Quit") != nullptr &&
            menu_action(&window, "Options", "Generate New Grid") != nullptr &&
            menu_action(&window, "Help", "About") != nullptr,
        "File, Options and Help menus with the Motif items");
  check(button(&window, kViewAll) != nullptr && button(&window, kViewSelected) != nullptr &&
            button(&window, kRemove) != nullptr,
        "the View All, View Selected and Remove buttons");
  check(radio(&window, "Edit Bathymetry") != nullptr && radio(&window, "Edit Bathymetry")->isChecked(),
        "Edit Bathymetry is the starting mode");
  check(label_containing(&window, "Available Files: 0").contains(QStringLiteral("Grid Not Generated")),
        "the status shows no files and no grid");
  if (button(&window, kViewAll) == nullptr) {
    std::printf("%d failures\n", failures + 1);
    return 1;
  }
  check(!button(&window, kViewAll)->isEnabled() && menu_action(&window, "File", "Open Swath Data")->isEnabled(),
        "without files only opening is possible");

  /* the mode: in the main window only with files (Motif), always in the open
     dialog, and shared between both */
  check(!radio(&window, "Browse Only")->isEnabled(), "without files the main window mode buttons are disabled");
  menu_action(&window, "File", "Open Swath Data")->trigger();
  QDialog *open = visible_dialog(&window, "Open Swath Data");
  check(open != nullptr, "File > Open Swath Data shows the open dialog");
  if (open != nullptr) {
    radio(open, "Browse Only")->click();
    check(!mbeditviz_qt_edit_mode() && radio(&window, "Browse Only")->isChecked(),
          "Browse Only in the open dialog sets the mode, the main window shows it");
    open->hide();
  }

  /* the "Please Wait..." messages */
  mbvq_test::check_messages([&window](const QString &text, bool on) { window.controller()->showMessage(text, on); }, check);

  if (datalist != nullptr) {
    /* open the datalist as -I does */
    char program[] = "mbeditviz-qt";
    char opt_i[] = "-I";
    std::string list = datalist;
    char *args[] = {program, opt_i, list.data(), nullptr};
    window.controller()->init(3, args);
    spin(200);
    const int files = mbev_num_files;
    check(files > 0 && window.fileList()->list()->count() == files,
          "the file list shows the " + std::to_string(files) + " files of the datalist");
    check(files > 0 && window.fileList()->list()->item(0)->text().contains(QStringLiteral(".mb")),
          "a list row names its file: " + (files > 0 ? window.fileList()->list()->item(0)->text().toStdString() : std::string()));
    const QString status = label_containing(&window, "Available Files");
    check(status.contains(QStringLiteral("Available Files: %1").arg(files)) && status.contains(QStringLiteral("Loaded Files: 0")),
          "the status counts the files, none loaded");
    check(button(&window, kViewAll)->isEnabled() && !menu_action(&window, "Options", "Generate New Grid")->isEnabled(),
          "with files the view buttons are enabled");

    /* View All loads the files and asks for the grid parameters */
    mbvq_test::DrawnMessages drawn;
    QElapsedTimer work;
    work.start();
    button(&window, kViewAll)->click();
    qint64 work_ms = work.elapsed();
    check(drawn.texts.value(0) == QStringLiteral("Loading files...") &&
              drawn.texts.value(1).startsWith(QStringLiteral("Loading file 1 of ")),
          "the first two messages are drawn: " + drawn.texts.mid(0, 2).join(QStringLiteral(" ")).toStdString());
    spin(200);
    QDialog *grid = visible_dialog(&window, "Grid Parameters");
    check(grid != nullptr, "View All shows the grid parameters dialog");
    check(mbev_num_files_loaded == files &&
              label_containing(&window, "Loaded Files").contains(QStringLiteral("Loaded Files: %1").arg(files)),
          "View All loads all files");
    if (grid != nullptr) {
      check(label_containing(grid, "Suggested Grid Parameters").contains(QStringLiteral("Cell Size")),
            "the dialog shows the grid bounds and suggested parameters");
      QSlider *cell = grid->findChild<QSlider *>();
      const int columns = mbev_grid_n_columns;
      cell->setValue(cell->value() * 2);
      check(mbev_grid_n_columns < columns && label_containing(grid, "Selected Grid Parameters")
                                                 .contains(QStringLiteral("Dimensions: %1").arg(mbev_grid_n_columns)),
            "a doubled cell size shrinks the grid (" + std::to_string(columns) + " to " +
                std::to_string(mbev_grid_n_columns) + " columns)");

      /* Apply makes the grid and opens the map view */
      work.start();
      button(grid, QStringLiteral("Apply"))->click();
      work_ms += work.elapsed();
      /* three or more messages for each file; the first two of each work, and
         what other drawing shows of them, come on top of ten a second */
      check(drawn.texts.size() <= 6 + work_ms / 100, "loading and gridding " + std::to_string(files) + " files drew " +
                                                         std::to_string(drawn.texts.size()) + " messages in " +
                                                         std::to_string(work_ms) + " ms");
      spin(300);
      check(mbev_grid.status == MBEV_GRID_VIEWED && mbvq::window(0) != nullptr, "Apply makes the grid and opens the map");
      check_tracks(files);
      check(label_containing(&window, "Grid:").contains(QStringLiteral("Dimensions:")), "the status shows the grid");
      check(!button(&window, kViewAll)->isEnabled() && menu_action(&window, "Options", "Generate New Grid")->isEnabled(),
            "with a grid only Generate New Grid is possible");

      /* an area picked in the map opens the 3D soundings view */
      {
        QElapsedTimer timer;
        timer.start();
        while (gl && mbvq_c_lastdrawrez(0) != MBVQ_REZ_FULL && timer.elapsed() < 20000)
          spin(50);
        struct mbview_struct *data = nullptr;
        int error = MB_ERROR_NO_ERROR;
        mbview_getdataptr(0, 0, &data, &error);
        const int x0 = data->width * 2 / 5, x1 = data->width * 3 / 5, y = data->height / 2;
        mbview_area(0, MBV_AREALENGTH_DOWN, x0, y);
        mbview_area(0, MBV_AREALENGTH_MOVE, x1, y);
        mbview_area(0, MBV_AREALENGTH_UP, x1, y);
        spin(500);
        check(data->area_type == MBV_AREA_QUAD && mbev_selected.num_soundings > 0 &&
                  mbvq::soundings_window() != nullptr && mbvq::soundings_window()->isVisible(),
              "an area pick opens the soundings view with " + std::to_string(mbev_selected.num_soundings) +
                  " soundings");
        QWidget *view = mbvq::soundings_window() != nullptr ? mbvq::soundings_window()->widget()->view() : nullptr;
        if (rhi) {
#ifdef MBVQ_HAVE_RHI
          check(view != nullptr && mbvq::view_state(view).rhi_view, "the soundings view is a QRhi view");
#endif
        }
        const bool drew = view != nullptr && soundings_drawn(view, 20000);
        check(drew, "the soundings view draws them and they have screen positions");
        /* edits, which are written beside the data: only for the copies */
        if (drew && !copies_list.empty())
          check_reach(mbvq::soundings_window(), view);
      }

      /* Generate New Grid asks for the grid parameters again */
      menu_action(&window, "Options", "Generate New Grid")->trigger();
      spin(200);
      grid = visible_dialog(&window, "Grid Parameters");
      check(grid != nullptr, "Generate New Grid shows the grid parameters dialog");
      if (grid != nullptr)
        button(grid, QStringLiteral("Dismiss"))->click();
    }

    /* Quit unloads the files and removes their locks */
    window.close();
    spin(200);
    check(mbev_num_files_loaded == 0, "Quit unloads the files");
    const QDir dir = QFileInfo(QString::fromLocal8Bit(datalist)).absoluteDir();
    check(dir.entryList({QStringLiteral("*.lck")}).isEmpty(), "no lock files are left");
  }

  std::printf("%d failures\n", failures);
  leave_event_loop();
  return failures == 0 ? 0 : 1;
}
