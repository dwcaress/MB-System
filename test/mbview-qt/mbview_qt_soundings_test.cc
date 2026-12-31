/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_soundings_test.cc  11/7/2026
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
 * Test program of the 3D soundings window of mbview-qt.
 *
 *   mbview_qt_soundings_test --null       checks without drawing (null
 *                                         backend), for ctest
 *   mbview_qt_soundings_test --gl         draws synthetic soundings with the
 *                                         legacy OpenGL backend (where it is
 *                                         built; 77, skipped, elsewhere) and
 *                                         edits and inspects soundings with
 *                                         mouse events
 *   mbview_qt_soundings_test --rhi        the same with the QRhi backend (where
 *                                         it is built), with the QRhi API that
 *                                         MB_RENDERER names (the platform's
 *                                         otherwise); the screen positions are
 *                                         computed when they are read
 *                                         (mb3dsoundings_screen_positions), as
 *                                         QRhi stores none
 *   mbview_qt_soundings_test --time N     draw times of N soundings with and
 *                                         without the bounding box, whose
 *                                         stippled lines make Apple's OpenGL
 *                                         fall back to software vertex
 *                                         processing (the legacy OpenGL
 *                                         backend, where it is built; 77,
 *                                         skipped, elsewhere)
 *   mbview_qt_soundings_test --show [N] [--point-size p] [--splat on|off]
 *                                         a window to use by hand, drawn with
 *                                         the backend the programs choose
 *                                         without --renderer: the one
 *                                         MB_RENDERER names, else the build's
 *                                         default, without their
 *                                         start-up check; Dismiss or closing
 *                                         the window ends the program
 *                                         (MBVIEW_QT_TEST_DISMISS: Dismiss after
 *                                         half a second); N soundings (20,000),
 *                                         p the Point size box's value under
 *                                         QRhi (0.5 to 8 in steps of 0.5; the
 *                                         other backends draw the core's 3
 *                                         px), and under QRhi whether the view
 *                                         splats (7d2); under QRhi, after the
 *                                         view's first frame, a line gives the
 *                                         physical size and whether it splats
 *                                         (with the legacy OpenGL backend a
 *                                         line says that it draws the core's
 *                                         3 px, with the null backend that it
 *                                         draws nothing)
 *
 * The synthetic soundings are pings of beams across a sloping, rippled
 * seafloor, every 23rd sounding flagged.
 */

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHideEvent>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPixmap>
#include <QPointer>
#ifdef MBVQ_HAVE_GL
#include <QOpenGLWidget>
#endif
#include <QRadioButton>
#ifdef MBVQ_HAVE_RHI
#include <QRhiWidget>
#endif
#include <QSlider>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mbview.h"
#include "mbv_draw_batch.h"
}
#include "mbvq.h"
#include "mbvq_axes.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"
#include "mbvq_soundings.h"
#ifdef MBVQ_HAVE_RHI
#include "mbvq_rhi.h"
#include "mbvq_rhi_model.h"
#endif
#include "mbview_qt_test_axes.h"
#include "mbview_qt_test_reach.h"

/* from the private soundings header, which needs the Motif-shaped headers */
extern "C" void mb3dsoundings_setviewtoggle(int toggle, bool state);
#ifdef MBVQ_HAVE_GL
constexpr int kViewToggleBoundingBox = 2; /* MBS_VIEWTOGGLE_BOUNDINGBOX */
#endif
constexpr int kViewToggleFlagged = 0;     /* MBS_VIEWTOGGLE_FLAGGED */
extern "C" void mb3dsoundings_setcolor(int mode);
constexpr int kViewColorFlag = 0; /* MBS_VIEW_COLOR_FLAG */
constexpr int kViewColorTopo = 1; /* MBS_VIEW_COLOR_TOPO */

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

/* the calling program's side, as mbeditviz */
struct mb3dsoundings_struct soundings;
std::vector<struct mb3dsoundings_sounding_struct> storage;
int dismiss_calls = 0;
/* --show: Dismiss ends the program (in mbeditviz the main window stays) */
bool quit_on_dismiss = false;
int edit_calls = 0;
int edit_ifile = -1, edit_iping = -1, edit_ibeam = -1;
char edit_flag = 0;
int info_calls = 0;
/* the beams per ping of make_soundings(), and the flags the program was
   told, per sounding, while the vector is not empty (the undo's checks) */
int soundings_nbeams = 1;
std::vector<char> program_flags;
/* the main window that test_dock leaves for the quit, deleted then */
QPointer<QMainWindow> quit_host;

void dismiss_notify() {
  dismiss_calls++;
  if (quit_on_dismiss)
    QTimer::singleShot(0, qApp, &QApplication::quit);
}
void edit_notify(int ifile, int iping, int ibeam, char beamflag, int flush) {
  /* FLUSHPREVIOUS only ends a series of edits; NOFLUSH and FLUSH carry one */
  if (flush == MB3DSDG_EDIT_FLUSHPREVIOUS)
    return;
  edit_calls++;
  edit_ifile = ifile;
  edit_iping = iping;
  edit_ibeam = ibeam;
  edit_flag = beamflag;
  const size_t k = static_cast<size_t>(iping) * soundings_nbeams + ibeam;
  if (k < program_flags.size())
    program_flags[k] = beamflag;
}
int bias_calls = 0, biasapply_calls = 0;
double bias_values[5] = {};
void bias_notify(double roll, double pitch, double heading, double timelag, double snell) {
  bias_calls++;
  bias_values[0] = roll;
  bias_values[1] = pitch;
  bias_values[2] = heading;
  bias_values[3] = timelag;
  bias_values[4] = snell;
}
void biasapply_notify(double roll, double pitch, double heading, double timelag, double snell) {
  (void)roll;
  (void)pitch;
  (void)heading;
  (void)timelag;
  (void)snell;
  biasapply_calls++;
}
int sparse_cells = -1, sparse_n = -1;
/* the undo's checks: the filter flags every 7th good sounding itself and
   tells the edit call, as mbeditviz flags those in sparse voxels */
bool sparse_flags = false;
void sparse_notify(int cells, int n) {
  sparse_cells = cells;
  sparse_n = n;
  if (!sparse_flags)
    return;
  int k = 0;
  for (auto &s : storage)
    if (mb_beam_ok(s.beamflag) && k++ % 7 == 0) {
      s.beamflag = static_cast<char>(MB_FLAG_FLAG | MB_FLAG_FILTER);
      soundings.num_soundings_unflagged--;
      soundings.num_soundings_flagged++;
      edit_notify(s.ifile, s.iping, s.ibeam, s.beamflag, MB3DSDG_EDIT_NOFLUSH);
    }
  edit_notify(0, 0, 0, MB_FLAG_NULL, MB3DSDG_EDIT_FLUSHPREVIOUS);
}
int color_notified = -1;
void color_notify(int color) { color_notified = color; }
int optimize_mode = -1;
void optimize_notify(int mode, double *roll, double *pitch, double *heading, double *timelag, double *snell) {
  (void)pitch;
  (void)heading;
  (void)timelag;
  (void)snell;
  optimize_mode = mode;
  *roll = 1.25;
}
void info_notify(int ifile, int iping, int ibeam, char *infostring) {
  info_calls++;
  std::snprintf(infostring, MB_PATH_MAXLINE, "Sounding: file %d ping %d beam %d", ifile, iping, ibeam);
}

/* pings along y, beams across x, 2 m spacing; depth negative */
void make_soundings(int npings, int nbeams) {
  storage.assign(static_cast<size_t>(npings) * nbeams, {});
  const double dx = 2.0, dy = 2.0;
  const double xhalf = 0.5 * dx * (nbeams - 1), yhalf = 0.5 * dy * (npings - 1);
  int flagged = 0;
  for (int iping = 0; iping < npings; iping++)
    for (int ibeam = 0; ibeam < nbeams; ibeam++) {
      struct mb3dsoundings_sounding_struct &s = storage[static_cast<size_t>(iping) * nbeams + ibeam];
      s.ifile = 0;
      s.iping = iping;
      s.iprofile = iping;
      s.ibeam = ibeam;
      s.beamcolor = MBV_COLOR_BLACK;
      s.x = -xhalf + dx * ibeam;
      s.y = -yhalf + dy * iping;
      s.z = -1000.0 + 0.05 * s.x + 3.0 * std::sin(s.y / 15.0);
      s.a = 50.0 + 10.0 * std::cos(s.x / 20.0);
      const bool flag = (iping * nbeams + ibeam) % 23 == 0;
      s.beamflag = flag ? static_cast<char>(MB_FLAG_FLAG | MB_FLAG_MANUAL) : static_cast<char>(MB_FLAG_NONE);
      s.beamflagorg = s.beamflag;
      flagged += flag ? 1 : 0;
    }
  std::memset(&soundings, 0, sizeof(soundings));
  soundings.xmin = -xhalf;
  soundings.xmax = xhalf;
  soundings.ymin = -yhalf;
  soundings.ymax = yhalf;
  soundings.bearing = 90.0;
  soundings.sinbearing = 1.0;
  soundings.cosbearing = 0.0;
  const double dxy = std::sqrt(4.0 * xhalf * xhalf + 4.0 * yhalf * yhalf);
  soundings.scale = 2.0 / dxy;
  soundings.zscale = soundings.scale;
  soundings.num_soundings = static_cast<int>(storage.size());
  soundings.num_soundings_alloc = soundings.num_soundings;
  soundings.num_soundings_flagged = flagged;
  soundings.num_soundings_unflagged = soundings.num_soundings - flagged;
  soundings.soundings = storage.data();
  soundings_nbeams = nbeams;
}

void open_soundings() {
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_open(0, &soundings, &error);
  mb3dsoundings_set_dismiss_notify(0, &dismiss_notify, &error);
  mb3dsoundings_set_edit_notify(0, &edit_notify, &error);
  mb3dsoundings_set_info_notify(0, &info_notify, &error);
  mb3dsoundings_set_bias_notify(0, &bias_notify, &error);
  mb3dsoundings_set_biasapply_notify(0, &biasapply_notify, &error);
  mb3dsoundings_set_flagsparsevoxels_notify(0, &sparse_notify, &error);
  mb3dsoundings_set_colorsoundings_notify(0, &color_notify, &error);
  mb3dsoundings_set_optimizebiasvalues_notify(0, &optimize_notify, &error);
}

QSlider *slider_after(QWidget *window, const char *label_text) {
  /* the slider in the same box as its label */
  for (QLabel *label : window->findChildren<QLabel *>())
    if (label->text() == QString::fromLatin1(label_text))
      for (QSlider *slider : label->parentWidget()->findChildren<QSlider *>()) {
        const int lx = label->mapTo(window, QPoint(0, 0)).x();
        const int sx = slider->mapTo(window, QPoint(0, 0)).x();
        if (std::abs(lx - sx) < 5)
          return slider;
      }
  return nullptr;
}

QAction *menu_action(QMainWindow *window, const char *menu, const char *text) {
  for (QAction *top : window->menuBar()->actions())
    if (top->text() == QString::fromLatin1(menu) && top->menu() != nullptr)
      for (QAction *action : top->menu()->actions())
        if (action->text() == QString::fromLatin1(text))
          return action;
  return nullptr;
}

QRadioButton *radio(QWidget *window, const char *text) {
  for (QRadioButton *button : window->findChildren<QRadioButton *>())
    if (button->text() == QString::fromLatin1(text))
      return button;
  return nullptr;
}

QString label_containing(QWidget *window, const char *text) {
  for (QLabel *label : window->findChildren<QLabel *>())
    if (label->text().contains(QString::fromLatin1(text)))
      return label->text();
  return QString();
}

void click(QWidget *view, QPointF position, Qt::MouseButton button = Qt::LeftButton) {
  QMouseEvent press(QEvent::MouseButtonPress, position, view->mapToGlobal(position), button, button, Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), button, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(view, &release);
}

/* the second click of a double click as Qt sends it: a double click in place
   of the press, then the release */
void double_click(QWidget *view, QPointF position) {
  QMouseEvent press(QEvent::MouseButtonDblClick, position, view->mapToGlobal(position), Qt::LeftButton,
                    Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), Qt::LeftButton, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(view, &release);
}

/* the left button pressed, moved or released at a pixel of the core (y up) */
void left_button(QWidget *view, QEvent::Type type, int x, int y) {
  const double dpr = view->devicePixelRatioF();
  const int gl_height = static_cast<int>(std::lround(view->height() * dpr));
  const QPointF position(x / dpr, (gl_height - 1 - y) / dpr);
  QMouseEvent event(type, position, view->mapToGlobal(position),
                    type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                    type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view, &event);
}

/* a key that chooses an edit mode in the view */
void mode_key(QWidget *view, Qt::Key code, const char *text) {
  QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, QString::fromLatin1(text));
  QApplication::sendEvent(view, &press);
  QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier, QString::fromLatin1(text));
  QApplication::sendEvent(view, &release);
}

/* how many line loops or points the view would draw now, without the black
   loops of its bounding box: the box of a grab is a yellow loop, the mark of
   the sounding picked last in the Info mode a point */
int drawn(int primitive) {
  struct mbv_draw_batch batch;
  mbv_draw_batch_init(&batch);
  mbv_draw_set_target(&batch);
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_plot(0, &error);
  mbv_draw_set_target(nullptr);
  int n = 0;
  for (int c = 0; c < batch.num_commands; c++) {
    const struct mbv_draw_command &command = batch.commands[c];
    if (command.kind != MBV_DRAW_PRIMITIVE || command.primitive != primitive)
      continue;
    const struct mbv_draw_vertex &v = batch.vertices[command.first];
    if (primitive != MBV_DRAW_LINE_LOOP || v.r != 0.0f || v.g != 0.0f || v.b != 0.0f)
      n++;
  }
  mbv_draw_batch_free(&batch);
  return n;
}

/* The Grab mode chosen with its key while the left button is down in another
   mode: that press began no box, so nothing is drawn or flagged, neither from
   the corner of the view nor from the corner of a grab that was left for
   another mode before its release. A whole grab flags the good soundings in
   its box. The Info mode serves as the other mode, since it flags nothing
   itself. The flags and the Toggle mode are put back at the end. */
void test_grab_key(mbvq::SoundingsWindow *window) {
  QWidget *view = window->widget()->view();
  std::vector<char> flags;
  for (const auto &s : storage)
    flags.push_back(s.beamflag);
  const int flagged_before = soundings.num_soundings_flagged;
  const int unflagged_before = soundings.num_soundings_unflagged;
  const auto restore = [&] {
    for (size_t i = 0; i < storage.size(); i++)
      storage[i].beamflag = flags[i];
    soundings.num_soundings_flagged = flagged_before;
    soundings.num_soundings_unflagged = unflagged_before;
  };
  const double dpr = view->devicePixelRatioF();
  const int width = static_cast<int>(std::lround(view->width() * dpr));
  const int height = static_cast<int>(std::lround(view->height() * dpr));
  const int x0 = width * 2 / 5, y0 = height * 2 / 5, x1 = width * 3 / 5, y1 = height * 3 / 5;
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_screen_positions(0, &error);
  const auto good_in = [&](int xmin, int ymin, int xmax, int ymax) {
    int n = 0;
    for (const auto &s : storage)
      n += mb_beam_ok(s.beamflag) && s.winx >= xmin && s.winx <= xmax && s.winy >= ymin && s.winy <= ymax ? 1 : 0;
    return n;
  };
  const auto flagged = [&] { return soundings.num_soundings_flagged - flagged_before; };

  /* no grab before: the old corner is that of the view, 0, 0 */
  const int from_corner = good_in(0, 0, x1, y1);
  radio(window, "Info")->click();
  left_button(view, QEvent::MouseButtonPress, x0, y0);
  mode_key(view, Qt::Key_T, "t");
  left_button(view, QEvent::MouseMove, x1, y1);
  int boxes = drawn(MBV_DRAW_LINE_LOOP);
  left_button(view, QEvent::MouseButtonRelease, x1, y1);
  check(radio(window, "Grab")->isChecked() && from_corner > 0 && boxes == 0 && flagged() == 0,
        "the Grab key during a press in the Info mode: no box is drawn (" + std::to_string(boxes) +
            ") and its release flags nothing (" + std::to_string(flagged()) + " flagged; " +
            std::to_string(from_corner) + " good soundings between the view's corner and the pointer)");
  restore();

  /* a grab left for the Info mode before its release, also one whose release
     the view never gets: it flags nothing and is over for the next press */
  for (const bool lost : {false, true}) {
    radio(window, "Grab")->click();
    left_button(view, QEvent::MouseButtonPress, x0, y0);
    left_button(view, QEvent::MouseMove, x1, y1);
    const int own_boxes = drawn(MBV_DRAW_LINE_LOOP);
    mode_key(view, Qt::Key_Y, "y");
    if (!lost)
      left_button(view, QEvent::MouseButtonRelease, x1, y1);
    const int left = flagged();
    left_button(view, QEvent::MouseButtonPress, x1, y0);
    boxes = drawn(MBV_DRAW_LINE_LOOP);
    mode_key(view, Qt::Key_T, "t");
    left_button(view, QEvent::MouseMove, x1, y1);
    left_button(view, QEvent::MouseButtonRelease, x1, y1);
    check(own_boxes == 1 && left == 0 && good_in(x0, y0, x1, y1) > 0 && boxes == 0 && flagged() == 0,
          std::string("a grab left for the Info mode") + (lost ? ", its release lost," : "") + " flags nothing (" +
              std::to_string(left) + "); the next press shows no box (" + std::to_string(boxes) +
              ") and with the Grab key flags nothing (" + std::to_string(flagged()) + ")");
    restore();
  }

  /* a whole grab */
  const int inside = good_in(x0, y0, x1, y1);
  left_button(view, QEvent::MouseButtonPress, x0, y0);
  left_button(view, QEvent::MouseMove, x1, y1);
  boxes = drawn(MBV_DRAW_LINE_LOOP);
  left_button(view, QEvent::MouseButtonRelease, x1, y1);
  check(inside > 0 && boxes == 1 && flagged() == inside && good_in(x0, y0, x1, y1) == 0,
        "a whole grab draws its box and flags the good soundings in it (" + std::to_string(flagged()) + " of " +
            std::to_string(inside) + ")");
  restore();
  radio(window, "Toggle")->click();
}

int edit_mode() {
  int edit = -1, mouse = -1;
  mbvq_c_soundings_modes(&edit, &mouse);
  return edit;
}

int mouse_mode() {
  int edit = -1, mouse = -1;
  mbvq_c_soundings_modes(&edit, &mouse);
  return mouse;
}

void lasso_release(QWidget *view, QPointF position) {
  QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), Qt::LeftButton, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(view, &release);
}

/* a left-button drag through the view positions: pressed at the first, moved
   through the others and released at the last, unless the caller releases it */
void lasso_drag(QWidget *view, const std::vector<QPointF> &points, bool release = true) {
  QMouseEvent press(QEvent::MouseButtonPress, points.front(), view->mapToGlobal(points.front()), Qt::LeftButton,
                    Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  for (size_t i = 1; i < points.size(); i++) {
    QMouseEvent move(QEvent::MouseMove, points[i], view->mapToGlobal(points[i]), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(view, &move);
  }
  if (release)
    lasso_release(view, points.back());
}

void key(QWidget *view, Qt::Key code, const char *text) {
  QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, QString::fromLatin1(text));
  QApplication::sendEvent(view, &press);
  QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier, QString::fromLatin1(text));
  QApplication::sendEvent(view, &release);
}

/* the yellow pixels of the lasso's outline over the view, -1 while it is not shown */
int lasso_yellow(QWidget *view) {
  QWidget *overlay = view->findChild<QWidget *>(QStringLiteral("mbvq_soundings_lasso"));
  if (overlay == nullptr || !overlay->isVisible())
    return -1;
  /* not premultiplied, so that the outline's half-covered edge pixels count */
  const QImage image = overlay->grab().toImage().convertToFormat(QImage::Format_ARGB32);
  int yellow = 0;
  for (int y = 0; y < image.height(); y++)
    for (int x = 0; x < image.width(); x++) {
      const QRgb pixel = image.pixel(x, y);
      if (qAlpha(pixel) > 64 && qRed(pixel) > 160 && qGreen(pixel) > 160 && qBlue(pixel) < 100)
        yellow++;
    }
  return yellow;
}

/* The lasso, a mode of the Qt window only: the good soundings inside an
   outline drawn with the left button are flagged as the Grab mode flags those
   inside its box. The outlines are made from the soundings' screen positions
   (the core's pixels, rows counted from the bottom); the flags, the counts and
   the edit mode are put back at the end. */
void test_lasso(mbvq::SoundingsWindow *window) {
  QWidget *view = window->widget()->view();
  const int mode_before = edit_mode();
  const int mouse_before = mouse_mode();
  std::vector<char> flags_before;
  for (const auto &s : storage)
    flags_before.push_back(s.beamflag);
  const int flagged_before = soundings.num_soundings_flagged;
  const int unflagged_before = soundings.num_soundings_unflagged;
  const auto restore = [&] {
    for (size_t i = 0; i < storage.size(); i++)
      storage[i].beamflag = flags_before[i];
    soundings.num_soundings_flagged = flagged_before;
    soundings.num_soundings_unflagged = unflagged_before;
  };
  const double dpr = view->devicePixelRatioF();
  const int gl_height = static_cast<int>(std::lround(view->height() * dpr));
  const auto at = [&](int x, int y) { return QPointF(x / dpr, (gl_height - 1 - y) / dpr); };
  int error = MB_ERROR_NO_ERROR;

  QRadioButton *lasso = radio(window, "Lasso");
  check(lasso != nullptr, "the edit modes have a Lasso button");
  if (lasso == nullptr)
    return;
  lasso->click();
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO && lasso->isChecked(), "the Lasso button sets the lasso mode");
  check(label_containing(window, "Mouse Mode:").contains(QStringLiteral("L: Edit (Lasso)")),
        "the mouse mode label names the lasso");
  check(view->cursor().shape() == Qt::CrossCursor, "the lasso has the Grab mode's cursor");

  /* an L over the middle of the soundings, whose notch at the top right has
     soundings too */
  mb3dsoundings_screen_positions(0, &error);
  int bx0 = storage[0].winx, bx1 = bx0, by0 = storage[0].winy, by1 = by0;
  for (const auto &s : storage) {
    bx0 = std::min(bx0, s.winx);
    bx1 = std::max(bx1, s.winx);
    by0 = std::min(by0, s.winy);
    by1 = std::max(by1, s.winy);
  }
  const int x0 = bx0 + (bx1 - bx0) / 5, x1 = bx0 + 4 * (bx1 - bx0) / 5, xm = (x0 + x1) / 2;
  const int y0 = by0 + (by1 - by0) / 5, y1 = by0 + 4 * (by1 - by0) / 5, ym = (y0 + y1) / 2;
  /* the side view of these soundings is a band some 25 pixels high */
  check(x1 - x0 > 8 && y1 - y0 > 8, "the soundings span enough of the view for the outlines (" +
                                          std::to_string(x1 - x0) + " x " + std::to_string(y1 - y0) + " of " +
                                          std::to_string(view->width()) + " x " + std::to_string(view->height()) +
                                          " pixels, ratio " + std::to_string(dpr) + ")");
  const std::vector<QPointF> outline = {at(x0, y0), at(x1, y0), at(x1, ym), at(xm, ym), at(xm, y1), at(x0, y1)};
  const auto inside = [&](int x, int y) {
    return (x0 < x && x < x1 && y0 < y && y < ym) || (x0 < x && x < xm && y0 < y && y < y1);
  };
  const auto outside = [&](int x, int y) {
    return !((x0 <= x && x <= x1 && y0 <= y && y <= ym) || (x0 <= x && x <= xm && y0 <= y && y <= y1));
  };

  /* while it is drawn it is shown and nothing is flagged */
  uint64_t position1 = 0, color1 = 0, mask1 = 0, position2 = 0, color2 = 0, mask2 = 0;
  mb3dsoundings_getmarks(0, &position1, &color1, &mask1, &error);
  int calls = edit_calls;
  lasso_drag(view, outline, false);
  const int yellow = lasso_yellow(view);
  check(yellow > 50 && edit_calls == calls,
        "the outline is shown while it is drawn, nothing is flagged yet (" + std::to_string(yellow) + " pixels)");
  lasso_release(view, outline.back());
  check(lasso_yellow(view) == -1, "the outline goes at the release");
  int inside_good = 0, wrong_inside = 0, notch_good = 0, wrong_outside = 0, changed = 0;
  for (size_t i = 0; i < storage.size(); i++) {
    const struct mb3dsoundings_sounding_struct &s = storage[i];
    const bool was_good = mb_beam_ok(flags_before[i]);
    changed += s.beamflag != flags_before[i] ? 1 : 0;
    if (inside(s.winx, s.winy)) {
      inside_good += was_good ? 1 : 0;
      if (s.beamflag != (was_good ? static_cast<char>(MB_FLAG_FLAG | MB_FLAG_MANUAL) : flags_before[i]))
        wrong_inside++;
    }
    else if (outside(s.winx, s.winy)) {
      wrong_outside += s.beamflag != flags_before[i] ? 1 : 0;
      notch_good += was_good && xm < s.winx && s.winx < x1 && ym < s.winy && s.winy < y1 ? 1 : 0;
    }
  }
  check(inside_good > 0 && wrong_inside == 0, "the good soundings inside the outline are flagged, the flagged stay so (" +
                                                   std::to_string(inside_good) + " flagged)");
  check(notch_good > 0 && wrong_outside == 0, "the soundings outside are untouched, " + std::to_string(notch_good) +
                                                  " good ones in the notch of the L among them");
  check(edit_calls == calls + changed && soundings.num_soundings_flagged == flagged_before + changed &&
            soundings.num_soundings_unflagged == unflagged_before - changed,
        "each flagged sounding is one edit for the program, and the counts follow");
  mb3dsoundings_getmarks(0, &position2, &color2, &mask2, &error);
  check(color2 > color1 && position2 == position1 && mask2 == mask1, "the lasso raises the colour mark only");
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO, "the lasso stays on for the next outline");

  /* a rectangle flags what the Grab mode's box with its corners flags, the
     soundings on its edges aside (the box takes them, the outline may not) */
  restore();
  calls = edit_calls;
  lasso_drag(view, {at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
  const int lasso_edits = edit_calls - calls;
  std::vector<char> by_lasso;
  for (const auto &s : storage)
    by_lasso.push_back(s.beamflag);
  restore();
  radio(window, "Grab")->click();
  check(edit_mode() == MBVQ_SDG_EDIT_GRAB, "the Grab button ends the lasso");
  lasso_drag(view, {at(x0, y0), at(x1, y1)});
  int differ = 0, edges = 0;
  for (size_t i = 0; i < storage.size(); i++) {
    const struct mb3dsoundings_sounding_struct &s = storage[i];
    const bool on_x = (s.winx == x0 || s.winx == x1) && y0 <= s.winy && s.winy <= y1;
    const bool on_y = (s.winy == y0 || s.winy == y1) && x0 <= s.winx && s.winx <= x1;
    if (on_x || on_y)
      edges++;
    else if (s.beamflag != by_lasso[i])
      differ++;
  }
  check(lasso_edits > 0 && differ == 0, "a rectangular outline flags what the Grab mode's box flags (" +
                                            std::to_string(lasso_edits) + " soundings; " + std::to_string(edges) +
                                            " on the edges not compared)");
  restore();

  /* outlines without area flag nothing: a click, two points, a line */
  lasso->click();
  calls = edit_calls;
  click(view, at(xm, ym));
  lasso_drag(view, {at(x0, y0)}, false);
  lasso_release(view, at(x1, y1));
  lasso_drag(view, {at(x0, ym), at(xm, ym), at(x1, ym)});
  check(edit_calls == calls && lasso_yellow(view) == -1, "a click, two points or a straight line flag nothing");

  /* keys: t, a mode key of the core, ends the lasso; h chooses it */
  view->setFocus();
  key(view, Qt::Key_T, "t");
  check(edit_mode() == MBVQ_SDG_EDIT_GRAB && radio(window, "Grab")->isChecked() &&
            label_containing(window, "Mouse Mode:").contains(QStringLiteral("L: Edit (Grab)")),
        "the core's t key chooses Grab and ends the lasso");
  key(view, Qt::Key_H, "h");
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO && lasso->isChecked() &&
            label_containing(window, "Mouse Mode:").contains(QStringLiteral("L: Edit (Lasso)")),
        "the h key chooses the lasso, as in mbedit-qt");

  /* a middle-button drag across the soundings (rotating, it changes the
     status line), and whether any flag differs from the start */
  const auto middle_drag = [&] {
    QMouseEvent press(QEvent::MouseButtonPress, at(xm, ym), view->mapToGlobal(at(xm, ym)), Qt::MiddleButton,
                      Qt::MiddleButton, Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    const QPointF to = at(xm + 60, ym + 40);
    QMouseEvent move(QEvent::MouseMove, to, view->mapToGlobal(to), Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
    QApplication::sendEvent(view, &move);
    QMouseEvent release(QEvent::MouseButtonRelease, to, view->mapToGlobal(to), Qt::MiddleButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(view, &release);
  };
  const auto unchanged = [&] {
    for (size_t i = 0; i < storage.size(); i++)
      if (storage[i].beamflag != flags_before[i])
        return false;
    return true;
  };

  /* a left press that the core holds when the lasso is chosen ends there;
     the core would finish it as a Grab box from an old corner (here that of
     the Grab drag above): pressed in the Erase mode, away from the
     soundings, with h in mid-drag... */
  const QPointF corner(4.0, 4.0);
  radio(window, "Erase")->click();
  calls = edit_calls;
  lasso_drag(view, {corner, corner + QPointF(4.0, 0.0)}, false);
  key(view, Qt::Key_H, "h");
  QMouseEvent across(QEvent::MouseMove, at(xm, ym), view->mapToGlobal(at(xm, ym)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
  QApplication::sendEvent(view, &across);
  lasso_release(view, at(xm, ym));
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO && edit_calls == calls && unchanged() && lasso_yellow(view) == -1,
        "h in a drag of another mode ends that drag: nothing is flagged at its release");

  /* ... or with its release lost, by the Lasso button: the middle button
     then rotates and flags nothing */
  radio(window, "Erase")->click();
  lasso_drag(view, {corner}, false);
  lasso->click();
  QString status = label_containing(window, "Azi:");
  calls = edit_calls;
  middle_drag();
  check(!status.isEmpty() && label_containing(window, "Azi:") != status && edit_calls == calls && unchanged(),
        "after a left release lost in another mode the Lasso button ends that press: the middle button rotates");
  mbvq_c_soundings_resetview();

  /* an outline whose release the view will not get ends with its window
     deactivated or with the view hidden; a late release flags nothing */
  calls = edit_calls;
  lasso_drag(view, {at(x0, y0), at(x1, y0), at(x1, y1)}, false);
  const int drawn = lasso_yellow(view);
  QEvent deactivate(QEvent::WindowDeactivate);
  QApplication::sendEvent(view, &deactivate);
  const int deactivated = lasso_yellow(view);
  QEvent activate(QEvent::WindowActivate);
  QApplication::sendEvent(view, &activate);
  lasso_release(view, at(x0, y1));
  lasso_drag(view, {at(x0, y0), at(x1, y0), at(x1, y1)}, false);
  QHideEvent hide;
  QApplication::sendEvent(view, &hide);
  const int hidden = lasso_yellow(view);
  lasso_release(view, at(x0, y1));
  check(drawn > 0 && deactivated == -1 && hidden == -1 && edit_calls == calls && unchanged(),
        "an outline ends with its window deactivated or its view hidden, and its late release flags nothing");

  /* the mouse modes keep the lasso and its label */
  menu_action(window, "Mouse", "Pan and Zoom")->trigger();
  QString label = label_containing(window, "Mouse Mode:");
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO && mouse_mode() == MBVQ_SDG_MOUSE_PANZOOM &&
            label.contains(QStringLiteral("L: Edit (Lasso)")) && label.contains(QStringLiteral("M: Pan")),
        "a change to Pan and Zoom keeps the lasso and its label");
  menu_action(window, "Mouse", "Rotate Soundings")->trigger();
  label = label_containing(window, "Mouse Mode:");
  check(edit_mode() == MBVQ_SDG_EDIT_LASSO && mouse_mode() == MBVQ_SDG_MOUSE_ROTATE &&
            label.contains(QStringLiteral("L: Edit (Lasso)")) && label.contains(QStringLiteral("M: Rotate")),
        "a change back to Rotate keeps the lasso and its label");

  /* the middle button still rotates, without an outline */
  status = label_containing(window, "Azi:");
  calls = edit_calls;
  middle_drag();
  check(!status.isEmpty() && label_containing(window, "Azi:") != status && edit_calls == calls &&
            lasso_yellow(view) == -1,
        "the middle button rotates the soundings in the lasso mode, without an outline");
  mbvq_c_soundings_resetview();

  /* the modes as before */
  const char *const labels[MBVQ_SDG_EDIT_MODES] = {"Toggle", "Pick", "Erase", "Restore", "Grab", "Info", "Lasso"};
  if (mode_before >= 0 && mode_before < MBVQ_SDG_EDIT_MODES)
    radio(window, labels[mode_before])->click();
  menu_action(window, "Mouse", mouse_before == MBVQ_SDG_MOUSE_PANZOOM ? "Pan and Zoom" : "Rotate Soundings")->trigger();
  check(edit_mode() == mode_before && mouse_mode() == mouse_before, "the edit and mouse modes are back as before");
}

/* the Edit menu's Undo (k 0) or Redo (k 1), whatever its text */
QAction *edit_item(QMainWindow *window, int k) {
  for (QAction *top : window->menuBar()->actions())
    if (top->text() == QStringLiteral("Edit") && top->menu() != nullptr) {
      const QList<QAction *> items = top->menu()->actions();
      return k < items.size() ? items[k] : nullptr;
    }
  return nullptr;
}

std::vector<char> window_flags() {
  std::vector<char> flags;
  flags.reserve(storage.size());
  for (const auto &s : storage)
    flags.push_back(s.beamflag);
  return flags;
}

int flags_changed(const std::vector<char> &a, const std::vector<char> &b) {
  int n = 0;
  for (size_t i = 0; i < a.size() && i < b.size(); i++)
    n += a[i] != b[i] ? 1 : 0;
  return n;
}

/* The undo of the Edit menu, which Motif does not have: an edit (a click, an
   Erase stroke, a Grab box, a lasso, a key, the program's sparse voxel
   filter) is a step that Undo takes back and Redo makes again, exactly,
   telling the program every flag as an edit does. The soundings are handed
   over again first, as mbeditviz does for a new area, which starts a new
   history; the flags, the modes and the dismiss count are as before at the
   end. */
void test_undo(mbvq::SoundingsWindow *window) {
  QWidget *view = window->widget()->view();
  const int dismiss_before = dismiss_calls;
  int error = MB_ERROR_NO_ERROR;
  open_soundings();
  QAction *undo = edit_item(window, 0);
  QAction *redo = edit_item(window, 1);
  check(undo != nullptr && redo != nullptr, "the soundings window has an Edit menu with Undo and Redo");
  if (undo == nullptr || redo == nullptr)
    return;
  check(undo->shortcut() == QKeySequence(QKeySequence::Undo) && redo->shortcut() == QKeySequence(QKeySequence::Redo),
        "Undo and Redo have the standard keys");
  check(!undo->isEnabled() && !redo->isEnabled() && undo->text() == QStringLiteral("Undo") &&
            redo->text() == QStringLiteral("Redo"),
        "new soundings have nothing to undo or redo");

  /* the flags at the start, in the window, its counts and the program */
  const std::vector<char> flags0 = window_flags();
  program_flags = flags0;
  /* the counts as the core keeps them: a null sounding is in neither */
  const auto as_after = [&](const std::vector<char> &flags) {
    int flagged = 0;
    int unflagged = 0;
    for (char f : flags)
      if (!mb_beam_check_flag_null(f))
        (mb_beam_ok(f) ? unflagged : flagged)++;
    return window_flags() == flags && program_flags == flags && soundings.num_soundings_flagged == flagged &&
           soundings.num_soundings_unflagged == unflagged;
  };
  const auto as_start = [&] { return as_after(flags0); };
  check(as_start(), "the counts at the start are those of the flags");

  /* the soundings' place in the view, as in test_lasso */
  mb3dsoundings_screen_positions(0, &error);
  const double dpr = view->devicePixelRatioF();
  const int gl_height = static_cast<int>(std::lround(view->height() * dpr));
  const auto at = [&](int x, int y) { return QPointF(x / dpr, (gl_height - 1 - y) / dpr); };
  int bx0 = storage[0].winx, bx1 = bx0, by0 = storage[0].winy, by1 = by0;
  for (const auto &s : storage) {
    bx0 = std::min(bx0, s.winx);
    bx1 = std::max(bx1, s.winx);
    by0 = std::min(by0, s.winy);
    by1 = std::max(by1, s.winy);
  }
  const int x0 = bx0 + (bx1 - bx0) / 5, x1 = bx0 + 4 * (bx1 - bx0) / 5, xm = (x0 + x1) / 2;
  const int y0 = by0 + (by1 - by0) / 5, y1 = by0 + 4 * (by1 - by0) / 5, ym = (y0 + y1) / 2;
  /* the good sounding nearest a screen position */
  const auto good_near = [&](int x, int y) {
    size_t best = 0;
    double best_d = 1.0e30;
    for (size_t i = 0; i < storage.size(); i++) {
      const double d = std::hypot(storage[i].winx - x, storage[i].winy - y);
      if (mb_beam_ok(storage[i].beamflag) && d < best_d) {
        best_d = d;
        best = i;
      }
    }
    return best;
  };
  std::vector<QPointF> row;
  for (int x = x0; x <= x1; x += 2)
    row.push_back(at(x, ym));
  const std::vector<QPointF> half_row(row.begin(), row.begin() + row.size() / 2);

  /* a click in Toggle mode */
  radio(window, "Toggle")->click();
  const size_t a = good_near(xm, ym);
  int calls = edit_calls;
  click(view, at(storage[a].winx, storage[a].winy));
  const std::vector<char> flags_toggle = window_flags();
  check(edit_calls == calls + 1 && flags_changed(flags_toggle, flags0) == 1 && !mb_beam_ok(storage[a].beamflag) &&
            undo->isEnabled() && undo->text() == QStringLiteral("Undo Toggle") && !redo->isEnabled(),
        "a click in Toggle mode is a step: Undo Toggle");
  uint64_t position1 = 0, color1 = 0, mask1 = 0, position2 = 0, color2 = 0, mask2 = 0;
  mb3dsoundings_getmarks(0, &position1, &color1, &mask1, &error);
  calls = edit_calls;
  undo->trigger();
  mb3dsoundings_getmarks(0, &position2, &color2, &mask2, &error);
  check(as_start() && edit_calls == calls + 1 && edit_iping == storage[a].iping && edit_ibeam == storage[a].ibeam &&
            edit_flag == flags0[a],
        "Undo sets the flag back and tells the program, as an edit; the counts follow");
  check(color2 > color1 && position2 == position1 && mask2 == mask1, "Undo raises the colour mark only");
  check(!undo->isEnabled() && undo->text() == QStringLiteral("Undo") && redo->isEnabled() &&
            redo->text() == QStringLiteral("Redo Toggle"),
        "then nothing is left to undo, and Redo names the step");
  const QString undone = label_containing(window, "Undone:");
  check(undone.contains(QStringLiteral("Tot:")) && undone.endsWith(QStringLiteral("Undone: Toggle, 1 sounding")),
        "the status line names the step undone after the counts: " + undone.toStdString());
  calls = edit_calls;
  redo->trigger();
  check(as_after(flags_toggle) && edit_calls == calls + 1 && undo->text() == QStringLiteral("Undo Toggle") &&
            !redo->isEnabled() && label_containing(window, "Redone:").endsWith(QStringLiteral("Redone: Toggle, 1 sounding")),
        "Redo makes the edit again, tells the program and says so");
  undo->trigger();

  /* a double click in Toggle mode: its second press, which Qt sends as a
     double click, is a press as from X, so it toggles the sounding back */
  calls = edit_calls;
  click(view, at(storage[a].winx, storage[a].winy));
  double_click(view, at(storage[a].winx, storage[a].winy));
  check(as_start() && edit_calls == calls + 2 && undo->text() == QStringLiteral("Undo Toggle"),
        "a double click in Toggle mode flags the sounding and unflags it again, two edits (" +
            std::to_string(edit_calls - calls) + ") and two steps");
  undo->trigger();
  undo->trigger();
  check(as_start() && !undo->isEnabled(), "two Undos take both back");

  /* an Erase stroke */
  radio(window, "Erase")->click();
  lasso_drag(view, row);
  const std::vector<char> flags_erase = window_flags();
  const int erased = flags_changed(flags_erase, flags0);
  check(erased > 1 && undo->text() == QStringLiteral("Undo Erase") && !redo->isEnabled(),
        "an Erase stroke is one step (" + std::to_string(erased) + " soundings), and Redo has nothing left");
  undo->trigger();
  check(as_start() && redo->text() == QStringLiteral("Redo Erase") &&
            label_containing(window, "Undone:").endsWith(QStringLiteral("Undone: Erase, ") + QString::number(erased) +
                                                         QStringLiteral(" soundings")),
        "Undo takes back the whole stroke");
  redo->trigger();
  check(as_after(flags_erase), "Redo erases the same soundings again");
  undo->trigger();

  /* a Grab box and a lasso */
  radio(window, "Grab")->click();
  lasso_drag(view, {at(x0, y0), at(xm, y1)});
  const int grabbed = flags_changed(window_flags(), flags0);
  check(grabbed > 0 && undo->text() == QStringLiteral("Undo Grab"), "a Grab box is a step: Undo Grab");
  undo->trigger();
  check(as_start(), "Undo takes back the box");
  radio(window, "Lasso")->click();
  lasso_drag(view, {at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
  const std::vector<char> flags_lasso = window_flags();
  check(flags_changed(flags_lasso, flags0) > 0 && undo->text() == QStringLiteral("Undo Lasso"),
        "a lasso is a step: Undo Lasso");
  undo->trigger();
  check(as_start(), "Undo takes back the lasso");
  redo->trigger();
  check(as_after(flags_lasso), "Redo flags the lasso's soundings again");
  undo->trigger();

  /* keys: a mode key makes no step, the edit keys do */
  view->setFocus();
  key(view, Qt::Key_T, "t");
  check(!undo->isEnabled() && redo->text() == QStringLiteral("Redo Lasso"), "a key that edits nothing makes no step");
  key(view, Qt::Key_Comma, ",");
  check(flags_changed(window_flags(), flags0) > 0 && undo->text() == QStringLiteral("Undo Flag View"),
        "the , key is a step: Undo Flag View");
  undo->trigger();
  check(as_start(), "Undo takes back Flag View");
  /* the ping keys act on the ping of the last edited sounding, which Flag
     View forgets: a click and its undo set it */
  radio(window, "Toggle")->click();
  click(view, at(storage[a].winx, storage[a].winy));
  undo->trigger();
  key(view, Qt::Key_Z, "z");
  const int bad_ping = flags_changed(window_flags(), flags0);
  check(bad_ping > 0 && undo->text() == QStringLiteral("Undo Bad Ping"),
        "the z key is a step: Undo Bad Ping (" + std::to_string(bad_ping) + " soundings)");
  undo->trigger();
  check(as_start(), "Undo takes back Bad Ping");
  /* ! sets the ping's soundings to null, which neither count holds (the
     ping has a flagged sounding too): Undo and Redo keep the counts so */
  click(view, at(storage[a].winx, storage[a].winy));
  undo->trigger();
  key(view, Qt::Key_Exclam, "!");
  const std::vector<char> flags_zero = window_flags();
  const int zeroed = flags_changed(flags_zero, flags0);
  int zeroed_flagged = 0;
  for (size_t i = 0; i < flags0.size(); i++)
    zeroed_flagged += flags_zero[i] != flags0[i] && !mb_beam_ok(flags0[i]) ? 1 : 0;
  check(zeroed > 1 && zeroed_flagged > 0 && undo->text() == QStringLiteral("Undo Zero Ping") && as_after(flags_zero),
        "the ! key is a step: Undo Zero Ping (" + std::to_string(zeroed) + " soundings, " +
            std::to_string(zeroed_flagged) + " flagged)");
  undo->trigger();
  check(as_start(), "Undo takes back Zero Ping; the counts follow");
  redo->trigger();
  check(as_after(flags_zero), "Redo sets the ping to null again; the counts follow");
  undo->trigger();

  /* z with Control (Command on macOS) or Meta is not the Bad Ping key: a
     shortcut that did not act never flags a ping */
  calls = edit_calls;
  for (Qt::KeyboardModifier modifier : {Qt::ControlModifier, Qt::MetaModifier}) {
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Z, modifier, QStringLiteral("z"));
    QApplication::sendEvent(view, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Z, modifier, QStringLiteral("z"));
    QApplication::sendEvent(view, &release);
  }
  check(edit_calls == calls && as_start() && !undo->isEnabled(),
        "z pressed with Control (Command on macOS) or Meta flags nothing");
  /* [ typed with AltGr: Windows reports Control and Alt, and the key chooses
     Grab; elsewhere Control and Alt make no key */
  {
    const int mode_before = edit_mode();
    QKeyEvent press(QEvent::KeyPress, Qt::Key_BracketLeft, Qt::ControlModifier | Qt::AltModifier, QStringLiteral("["));
    QApplication::sendEvent(view, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_BracketLeft, Qt::ControlModifier | Qt::AltModifier,
                      QStringLiteral("["));
    QApplication::sendEvent(view, &release);
#ifdef _WIN32
    check(edit_mode() == MBVQ_SDG_EDIT_GRAB && mode_before != MBVQ_SDG_EDIT_GRAB,
          "[ typed with AltGr (Control and Alt on Windows) chooses Grab");
#else
    check(edit_mode() == mode_before && mode_before != MBVQ_SDG_EDIT_GRAB,
          "[ with Control and Alt is no key outside Windows");
#endif
    radio(window, "Toggle")->click();
  }

  /* the program's own edits: the sparse voxel filter */
  sparse_flags = true;
  menu_action(window, "Action", "Filter by sparse voxels (1 X cell, n<10)")->trigger();
  sparse_flags = false;
  const std::vector<char> flags_sparse = window_flags();
  check(flags_changed(flags_sparse, flags0) > 0 &&
            undo->text() == QStringLiteral("Undo Filter by sparse voxels (1 X cell, n<10)"),
        "the program's sparse voxel filter is a step");
  undo->trigger();
  check(as_start(), "Undo takes back the filter's flags");
  redo->trigger();
  check(as_after(flags_sparse), "Redo sets the filter's flags again");
  undo->trigger();
  menu_action(window, "Action", "Color Unflagged Soundings Red")->trigger();
  check(!undo->isEnabled() && redo->isEnabled(), "an action that flags nothing makes no step");

  /* two steps go back and come again in order; a new edit ends Redo */
  radio(window, "Toggle")->click();
  click(view, at(storage[a].winx, storage[a].winy));
  const std::vector<char> flags_1 = window_flags();
  radio(window, "Lasso")->click();
  lasso_drag(view, {at(x0, y0), at(xm, y0), at(xm, ym), at(x0, ym)});
  const std::vector<char> flags_2 = window_flags();
  undo->trigger();
  check(as_after(flags_1) && undo->text() == QStringLiteral("Undo Toggle") && redo->text() == QStringLiteral("Redo Lasso"),
        "Undo takes back the last of two steps");
  undo->trigger();
  check(as_start() && redo->text() == QStringLiteral("Redo Toggle"), "a second Undo the first");
  redo->trigger();
  redo->trigger();
  check(as_after(flags_2) && !redo->isEnabled(), "Redo makes both again, in order");
  undo->trigger();
  radio(window, "Toggle")->click();
  const size_t b = good_near(x1, y1);
  click(view, at(storage[b].winx, storage[b].winy));
  check(!redo->isEnabled() && undo->text() == QStringLiteral("Undo Toggle"), "a new edit ends what Redo had");
  undo->trigger();
  undo->trigger();
  check(as_start() && !undo->isEnabled(), "and everything is undone");

  /* Undo during a stroke takes back what it erased so far and stays on for
     what the stroke erases next; the rest of the stroke is a step of its own */
  const auto move_through = [&](size_t from, size_t to) {
    for (size_t k = from; k < to; k++) {
      QMouseEvent move(QEvent::MouseMove, row[k], view->mapToGlobal(row[k]), Qt::NoButton, Qt::LeftButton,
                       Qt::NoModifier);
      QApplication::sendEvent(view, &move);
    }
  };
  const size_t quarter = row.size() / 4;
  radio(window, "Erase")->click();
  lasso_drag(view, std::vector<QPointF>(row.begin(), row.begin() + static_cast<std::ptrdiff_t>(quarter)), false);
  check(flags_changed(window_flags(), flags0) > 0, "a quarter of a stroke erased soundings");
  check(undo->isEnabled(), "Undo is on during a stroke, with nothing in the history before it");
  undo->trigger();
  check(as_start() && redo->text() == QStringLiteral("Redo Erase") && undo->isEnabled(),
        "Undo during a stroke takes back what it erased so far, and stays on");
  move_through(quarter, half_row.size());
  check(flags_changed(window_flags(), flags0) > 0, "the stroke goes on erasing");
  undo->trigger();
  check(as_start() && undo->isEnabled(), "a second Undo in the stroke takes back what it erased since the first");
  move_through(half_row.size(), row.size());
  lasso_release(view, row.back());
  check(flags_changed(window_flags(), flags0) > 0 && undo->text() == QStringLiteral("Undo Erase") && !redo->isEnabled(),
        "the rest of the stroke is a new step");
  undo->trigger();
  check(as_start() && !undo->isEnabled(), "Undo takes back the rest");

  /* a stroke whose release the view will not get is a step at once; a key
     after it is a step of its own, and the late release makes none */
  lasso_drag(view, half_row, false);
  QEvent deactivate(QEvent::WindowDeactivate);
  QApplication::sendEvent(view, &deactivate);
  check(undo->text() == QStringLiteral("Undo Erase"), "a stroke ends as a step with its window deactivated");
  QEvent activate(QEvent::WindowActivate);
  QApplication::sendEvent(view, &activate);
  view->setFocus();
  key(view, Qt::Key_Comma, ",");
  check(undo->text() == QStringLiteral("Undo Flag View"), "a key after it is a step of its own");
  lasso_release(view, half_row.back());
  check(undo->text() == QStringLiteral("Undo Flag View"), "the late release makes no step in Erase mode");
  undo->trigger();
  undo->trigger();
  check(as_start() && !undo->isEnabled(), "both are undone");
  /* in Grab mode the core flags the box at the release, also a late one:
     that is one step, named Grab */
  radio(window, "Grab")->click();
  lasso_drag(view, {at(x0, y0), at(xm, y1)}, false);
  QApplication::sendEvent(view, &deactivate);
  check(!undo->isEnabled() && flags_changed(window_flags(), flags0) == 0,
        "a Grab box whose window is deactivated has flagged nothing yet");
  QApplication::sendEvent(view, &activate);
  lasso_release(view, at(xm, y1));
  check(flags_changed(window_flags(), flags0) == grabbed && undo->text() == QStringLiteral("Undo Grab"),
        "its late release flags the box as one step: Undo Grab");
  undo->trigger();
  check(as_start() && !undo->isEnabled(), "Undo takes it back");

  /* a click in Info mode makes no step */
  mbvq_c_soundings_edit_mode(MBVQ_SDG_EDIT_INFO);
  click(view, at(storage[a].winx, storage[a].winy));
  check(!undo->isEnabled(), "a click in Info mode makes no step");

  /* Dismiss and new soundings end the history, Undo's and Redo's steps; the
     edits stay with the program */
  radio(window, "Toggle")->click();
  click(view, at(storage[a].winx, storage[a].winy));
  const size_t c = good_near(x0, y0);
  click(view, at(storage[c].winx, storage[c].winy));
  undo->trigger();
  check(undo->isEnabled() && redo->isEnabled(), "two clicks and an Undo leave a step to undo and one to redo");
  const std::vector<char> flags_dismissed = window_flags();
  menu_action(window, "Dismiss", "Dismiss")->trigger();
  check(!undo->isEnabled() && !redo->isEnabled() && program_flags == window_flags(),
        "Dismiss ends the history; the program keeps the edit");
  calls = edit_calls;
  window->widget()->undo();
  window->widget()->redo();
  check(edit_calls == calls && window_flags() == flags_dismissed, "after Dismiss Undo and Redo set no flag");
  open_soundings();
  check(!undo->isEnabled() && !redo->isEnabled(), "showing the soundings again brings no history back");
  mb3dsoundings_screen_positions(0, &error);
  click(view, at(storage[a].winx, storage[a].winy));
  check(undo->isEnabled() && as_start(), "a click is a step (the sounding good again)");
  click(view, at(storage[a].winx, storage[a].winy));
  undo->trigger();
  check(undo->isEnabled() && redo->isEnabled() && as_start(), "a second click and its Undo leave both on");
  open_soundings();
  check(!undo->isEnabled() && !redo->isEnabled(), "new soundings in the shown window end the history at once");
  calls = edit_calls;
  window->widget()->redo();
  check(edit_calls == calls && as_start(), "Redo then sets no flag");

  program_flags.clear();
  dismiss_calls = dismiss_before;
  radio(window, "Toggle")->click();
}

/*------------------------------------------------------------------------------*/
/* The cursor of the Erase and Restore modes: a ring, red or green, with a dot
   in its middle. A click changes the soundings inside it and no others
   (mbview_qt_test_reach.h). A drag with the middle button has its own cursor,
   then the ring is back. The view sets it again when the mouse enters, for a
   window that came from a screen of another pixel ratio. The Toggle mode has
   the cross. The flags are put back at the end. */
void test_reach_cursor(mbvq::SoundingsWindow *window) {
  QWidget *view = window->widget()->view();
  const std::vector<char> flags = window_flags();
  const int flagged = soundings.num_soundings_flagged, unflagged = soundings.num_soundings_unflagged;
  for (const bool erase : {true, false}) {
    const std::string mode = erase ? "Erase" : "Restore";
    const QColor color = erase ? QColor(220, 0, 0) : QColor(0, 150, 0);
    /* every sounding good for Erase, flagged for Restore */
    for (auto &s : storage)
      s.beamflag = erase ? static_cast<char>(MB_FLAG_NONE) : static_cast<char>(MB_FLAG_FLAG | MB_FLAG_MANUAL);
    mode_key(view, erase ? Qt::Key_E : Qt::Key_R, erase ? "e" : "r");
    const mbvq_test::Ring ring = mbvq_test::measure_ring(view);
    const auto fits = [&] {
      return mbvq_test::ring_fits(mbvq_test::measure_ring(view), color, mbvq_c_soundings_erase_reach());
    };
    check(fits(), "the cursor of the " + mode + " mode is a ring: " + mbvq_test::ring_text(ring));
    const mbvq_test::Clicks clicks = mbvq_test::click_beside(view, ring, erase, soundings, 25);
    check(clicks.wrong == 0 && clicks.near_in > 12 && clicks.near_out > 12,
          "clicks in the " + mode + " mode change what is inside the ring: " + mbvq_test::clicks_text(clicks));

    const QPointF at(0.5 * view->width(), 0.5 * view->height());
    QMouseEvent press(QEvent::MouseButtonPress, at, view->mapToGlobal(at), Qt::MiddleButton, Qt::MiddleButton,
                      Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    const bool other = !fits();
    QMouseEvent release(QEvent::MouseButtonRelease, at, view->mapToGlobal(at), Qt::MiddleButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(view, &release);
    check(other && fits(), "the middle button has another cursor, then the ring is back");
    view->setCursor(Qt::CrossCursor);
    QEnterEvent enter(at, at, view->mapToGlobal(at));
    QApplication::sendEvent(view, &enter);
    check(fits(), "the view sets the ring again when the mouse enters");
  }
  mode_key(view, Qt::Key_Q, "q");
  check(edit_mode() == MBVQ_SDG_EDIT_TOGGLE && view->cursor().shape() == Qt::CrossCursor, "the Toggle mode has the cross");

  for (size_t i = 0; i < storage.size(); i++)
    storage[i].beamflag = flags[i];
  soundings.num_soundings_flagged = flagged;
  soundings.num_soundings_unflagged = unflagged;
}

/*------------------------------------------------------------------------------*/
int test_null() {
  make_soundings(100, 50);
  open_soundings();
  mbvq::SoundingsWindow *window = mbvq::soundings_window();
  check(window != nullptr && window->isVisible(), "mb3dsoundings_open shows the soundings window");
  if (window == nullptr)
    return 1;
  check(window->windowTitle() == QStringLiteral("3D Soundings"), "the window title is that of Motif");
  check(radio(window, "Toggle") != nullptr && radio(window, "Toggle")->isChecked(), "the Toggle edit mode is set");
  check(label_containing(window, "Mouse Mode:").contains(QStringLiteral("L: Edit (Toggle)")),
        "the mouse mode label shows the Motif default text");

  /* the edit modes */
  radio(window, "Erase")->click();
  check(edit_mode() == MBVQ_SDG_EDIT_ERASE, "the Erase button sets the erase mode");
  check(label_containing(window, "Mouse Mode:").contains(QStringLiteral("L: Edit (Erase)")),
        "the mouse mode label names the erase mode");
  radio(window, "Info")->click();
  check(edit_mode() == MBVQ_SDG_EDIT_INFO, "the Info button sets the info mode");

  /* the mouse modes, in the menu and the buttons */
  QAction *panzoom = menu_action(window, "Mouse", "Pan and Zoom");
  check(panzoom != nullptr, "the Mouse menu has Pan and Zoom");
  if (panzoom != nullptr)
    panzoom->trigger();
  check(mouse_mode() == MBVQ_SDG_MOUSE_PANZOOM && radio(window, "Pan and Zoom")->isChecked(),
        "Mouse > Pan and Zoom sets the mode and the button");
  check(label_containing(window, "Mouse Mode:").contains(QStringLiteral("M: Pan")), "the label names Pan and Zoom");
  radio(window, "Rotate Soundings")->click();
  check(mouse_mode() == MBVQ_SDG_MOUSE_ROTATE && menu_action(window, "Mouse", "Rotate Soundings")->isChecked(),
        "the Rotate Soundings button sets the mode and the menu");

  /* Reset View: the status line */
  radio(window, "Toggle")->click();
  mbvq_c_soundings_resetview();
  const QString status = label_containing(window, "Tot:");
  check(status.contains(QStringLiteral("Tot:5000")) && status.contains(QStringLiteral("Flagged:218")),
        "Reset View shows the sounding counts in the status line: " + status.toStdString());

  /* the axes over the view (mbvq_axes.h): the View menu item, off by
     default in the library (the programs turn the axes on), the directions
     after Reset View (elevation 0, azimuth 0: the soundings seen from the
     side) for the bearing 90 of these soundings (x east) and for the bearing
     0 (x north), and where the view draws their arrows */
  {
    QWidget *view = window->widget()->view();
    mbvq::AxesPainter *painter = mbvq::view_axes(view);
    QAction *item = menu_action(window, "View", "Show Axes");
    check(painter != nullptr && item != nullptr && item->isCheckable() && !item->isChecked() && !painter->shown(),
          "the view has axes, not shown by default, with Show Axes unchecked in View");
    if (item != nullptr)
      item->trigger();
    check(item != nullptr && item->isChecked() && painter != nullptr && painter->shown(), "Show Axes shows them");
    const auto near = [](const double v[3], double x, double y, double z) {
      return std::fabs(v[0] - x) < 1.0e-9 && std::fabs(v[1] - y) < 1.0e-9 && std::fabs(v[2] - z) < 1.0e-9;
    };
    const double ratio = view->devicePixelRatioF();
    const double width = static_cast<double>(std::lround(view->width() * ratio));
    const double height = static_cast<double>(std::lround(view->height() * ratio));
    struct mbvq_axes axes;
    check(mbvq_c_soundings_axes(&axes) && axes.display_3d && near(axes.east, 1.0, 0.0, 0.0) &&
              near(axes.north, 0.0, 0.0, -1.0) && near(axes.up, 0.0, 1.0, 0.0) &&
              std::fabs(axes.across - width / std::max(width, height)) < 1.0e-6 &&
              std::fabs(axes.upward - height / std::max(width, height)) < 1.0e-6,
          "Reset View, bearing 90: X (east) to the right, Y (north) away from the viewer, Z (up) up the view, "
          "stretched as the view stretches the soundings");
    {
      const QImage image = mbvq_test::axes_corner(view->grab().toImage());
      const double r = image.devicePixelRatio();
      const auto pixel = [&image, r](double dx, double dy) {
        return image.pixel(static_cast<int>(std::lround(0.5 * image.width() + dx * r)),
                           static_cast<int>(std::lround(0.5 * image.height() + dy * r)));
      };
      /* X and Z lie across the screen: a step of one arrow (36 logical
         pixels) along each, stretched as the view stretches the soundings */
      const double x_length = 36.0 * axes.across, z_length = 36.0 * axes.upward;
      const auto red = [](QRgb p) { return qAlpha(p) > 200 && qRed(p) > qGreen(p) + 40 && qRed(p) > qBlue(p) + 40; };
      const auto blue = [](QRgb p) { return qAlpha(p) > 200 && qBlue(p) > qRed(p) + 40 && qBlue(p) > qGreen(p) + 40; };
      check(red(pixel(0.75 * x_length, 0.0)) && !red(pixel(x_length + 3.0, 0.0)) &&
                blue(pixel(0.0, -0.75 * z_length)) && !blue(pixel(0.0, -(z_length + 3.0))),
            "the view draws X red to the right and Z blue upwards in its lower left corner, each as long as a step "
            "along its axis in the view, which stretches the soundings: X " +
                std::to_string(x_length) + ", Z " + std::to_string(z_length) + " logical pixels");
    }
    if (item != nullptr)
      item->trigger();
    check(item != nullptr && !item->isChecked() && painter != nullptr && !painter->shown(),
          "and Show Axes hides them again");
    soundings.sinbearing = 0.0;
    soundings.cosbearing = 1.0;
    check(mbvq_c_soundings_axes(&axes) && near(axes.east, 0.0, 0.0, 1.0) && near(axes.north, 1.0, 0.0, 0.0) &&
              near(axes.up, 0.0, 1.0, 0.0),
          "bearing 0 (x north): east towards the viewer, north to the right");
    soundings.sinbearing = 1.0;
    soundings.cosbearing = 0.0;
  }

  /* the soundings as data, for a renderer without OpenGL
     (src/mbview/mbv_soundings_core.c): what changed, the colours and display
     positions it draws, and the screen positions a pick needs - which the null
     backend never draws, so they are filled on demand */
  {
    int error = MB_ERROR_NO_ERROR;
    uint64_t position = 0, color = 0, mask = 0;
    mb3dsoundings_getmarks(0, &position, &color, &mask, &error);
    uint64_t position2 = 0, color2 = 0, mask2 = 0;
    mb3dsoundings_getmarks(0, &position2, &color2, &mask2, &error);
    check(position > 0 && color > 0 && mask > 0, "handing over the soundings raised every mark");
    check(position2 == position && color2 == color && mask2 == mask, "reading the marks changes nothing");

    int count = 0;
    mb3dsoundings_getcount(0, &count, &error);
    check(count == static_cast<int>(storage.size()), "the count of the soundings shown (" + std::to_string(count) + ")");
    int manual = 0;
    for (const auto &sounding : storage)
      manual += (sounding.beamflag & MB_FLAG_MANUAL) != 0 ? 1 : 0;

    /* the flag colour mode with flagged soundings shown: the unflagged ones in
       their beam colour (black here), the manually flagged ones red */
    std::vector<unsigned char> rgba(4 * storage.size());
    int n = 0;
    int colors_status = mb3dsoundings_colors(0, count, rgba.data(), &n, &error);
    int black = 0, red = 0, other = 0;
    for (size_t i = 0; i < storage.size(); i++) {
      const unsigned char *c = &rgba[4 * i];
      const bool flagged_manual = (storage[i].beamflag & MB_FLAG_MANUAL) != 0;
      if (!flagged_manual && c[0] == 0 && c[1] == 0 && c[2] == 0 && c[3] == 255)
        black++;
      else if (flagged_manual && c[0] == 255 && c[1] == 0 && c[2] == 0 && c[3] == 255)
        red++;
      else
        other++;
    }
    check(colors_status == MB_SUCCESS && n == count && red == manual && black == count - manual && other == 0,
          "the colours of the flag mode: " + std::to_string(black) + " unflagged black, " + std::to_string(red) +
              " flagged red");

    /* a buffer for fewer soundings than there are is refused untouched */
    std::vector<unsigned char> small(4, 7);
    colors_status = mb3dsoundings_colors(0, 1, small.data(), &n, &error);
    check(colors_status == MB_FAILURE && error == MB_ERROR_BAD_PARAMETER && n == count && small[0] == 7,
          "a buffer for fewer soundings than there are is refused");

    /* colours become bytes by rounding the exact product with 255 to nearest,
       so the grey table's 0.7 and 0.9 give 178 and 229, the bytes Apple's
       OpenGL writes (lroundf of the float product gives 179 and 230) */
    {
      size_t k = 0;
      while (k < storage.size() && !mb_beam_ok(storage[k].beamflag))
        k++;
      bool exact = false;
      std::string bytes = "no unflagged sounding";
      if (k < storage.size()) {
        const float saved[3] = {storage[k].r, storage[k].g, storage[k].b};
        storage[k].r = 0.7f;
        storage[k].g = 0.9f;
        storage[k].b = 0.5f;
        mb3dsoundings_setcolor(kViewColorTopo);
        mb3dsoundings_colors(0, count, rgba.data(), &n, &error);
        const unsigned char *c = &rgba[4 * k];
        exact = c[0] == 178 && c[1] == 229 && c[2] == 128 && c[3] == 255;
        bytes = std::to_string(c[0]) + ", " + std::to_string(c[1]) + ", " + std::to_string(c[2]);
        mb3dsoundings_setcolor(kViewColorFlag);
        storage[k].r = saved[0];
        storage[k].g = saved[1];
        storage[k].b = saved[2];
      }
      check(exact, "colours 0.7, 0.9 and 0.5 become the exactly rounded bytes (" + bytes + ")");
    }

    /* setting the colour modes above raised the colour mark, and only it; the
       marks after it are the base of the next check */
    {
      uint64_t position_c = 0, color_c = 0, mask_c = 0;
      mb3dsoundings_getmarks(0, &position_c, &color_c, &mask_c, &error);
      check(color_c > color && position_c == position && mask_c == mask,
            "setting the colour mode raises the colour mark only");
      position = position_c;
      color = color_c;
      mask = mask_c;
    }

    /* hiding the flagged soundings raises only the colour mark, and exactly
       those soundings get alpha 0 */
    mb3dsoundings_setviewtoggle(kViewToggleFlagged, false);
    uint64_t position3 = 0, color3 = 0, mask3 = 0;
    mb3dsoundings_getmarks(0, &position3, &color3, &mask3, &error);
    check(color3 > color && position3 == position && mask3 == mask,
          "hiding the flagged soundings raises the colour mark only");
    mb3dsoundings_colors(0, count, rgba.data(), &n, &error);
    int hidden = 0;
    bool hidden_flagged = true;
    for (size_t i = 0; i < storage.size(); i++) {
      const bool flagged_manual = (storage[i].beamflag & MB_FLAG_MANUAL) != 0;
      if (rgba[4 * i + 3] == 0) {
        hidden++;
        hidden_flagged = hidden_flagged && flagged_manual;
      } else if (flagged_manual) {
        hidden_flagged = false;
      }
    }
    check(hidden_flagged && hidden == manual,
          "with flagged soundings hidden exactly those " + std::to_string(hidden) + " have alpha 0");
    mb3dsoundings_setviewtoggle(kViewToggleFlagged, true);

    /* the display positions are those the drawing uses */
    std::vector<float> xyz(3 * storage.size());
    mb3dsoundings_positions(0, count, xyz.data(), &n, &error);
    bool same = n == count;
    for (size_t i = 0; same && i < storage.size(); i++)
      same = xyz[3 * i] == storage[i].glx && xyz[3 * i + 1] == storage[i].gly && xyz[3 * i + 2] == storage[i].glz;
    check(same, "the display positions are glx/gly/glz of every sounding");

    /* the view reset rescales z: the position mark rises, the colour mark not */
    mb3dsoundings_getmarks(0, &position3, &color3, &mask3, &error);
    mbvq_c_soundings_resetview();
    uint64_t position4 = 0, color4 = 0, mask4 = 0;
    mb3dsoundings_getmarks(0, &position4, &color4, &mask4, &error);
    check(position4 > position3 && color4 == color3, "a view reset raises the position mark and not the colour mark");

    /* a click edits the sounding under it although nothing has been drawn:
       the screen positions are filled for the current camera on demand */
    QWidget *view = window->widget()->view();
    const double dpr = view->devicePixelRatioF();
    const int gl_width = static_cast<int>(std::lround(view->width() * dpr));
    const int gl_height = static_cast<int>(std::lround(view->height() * dpr));
    mb3dsoundings_screen_positions(0, &error);
    size_t target = storage.size();
    double best = 1.0e30;
    for (size_t i = 0; i < storage.size(); i++) {
      if (!mb_beam_ok(storage[i].beamflag))
        continue;
      const double d = std::hypot(storage[i].winx - 0.5 * gl_width, storage[i].winy - 0.5 * gl_height);
      if (d < best) {
        best = d;
        target = i;
      }
    }
    check(target < storage.size() && best < 0.25 * std::min(gl_width, gl_height),
          "after filling the screen positions a sounding lies near the middle of the view");
    if (target < storage.size()) {
      const int x = storage[target].winx, y = storage[target].winy;
      mb3dsoundings_getmarks(0, &position3, &color3, &mask3, &error);
      const int calls = edit_calls;
      click(view, QPointF(x / dpr, (gl_height - 1 - y) / dpr));
      spin(50);
      size_t edited = storage.size();
      for (size_t i = 0; i < storage.size(); i++)
        if (storage[i].ifile == edit_ifile && storage[i].iping == edit_iping && storage[i].ibeam == edit_ibeam)
          edited = i;
      check(edit_calls == calls + 1 && edited < storage.size() && std::abs(storage[edited].winx - x) <= 1 &&
                std::abs(storage[edited].winy - y) <= 1 && !mb_beam_ok(storage[edited].beamflag),
            "a click flags the sounding under it, with nothing drawn");
      mb3dsoundings_getmarks(0, &position4, &color4, &mask4, &error);
      check(color4 > color3 && position4 == position3, "the edit raises the colour mark only");
      click(view, QPointF(x / dpr, (gl_height - 1 - y) / dpr));
      spin(50);
      check(edit_calls == calls + 2 && edited < storage.size() && mb_beam_ok(storage[edited].beamflag),
            "a second click restores it");
    }

    /* the program recoloured the soundings itself, as mbeditviz does when its
       colour table changes */
    mb3dsoundings_getmarks(0, &position3, &color3, &mask3, &error);
    mb3dsoundings_colors_changed(0, &error);
    mb3dsoundings_getmarks(0, &position4, &color4, &mask4, &error);
    check(color4 > color3 && position4 == position3 && mask4 == mask3,
          "the program telling of new colours raises the colour mark only");
  }

  test_lasso(window);
  test_undo(window);
  test_reach_cursor(window);

  /* the drawing as data (src/mbview/mbv_draw_batch.h): with a batch as the
     target the view is recorded, not drawn - here without any OpenGL context,
     where an OpenGL call would crash on macOS (on Linux and Windows a call
     without a context does nothing). The view shows the bounding box (its
     six faces as stippled line loops, black, with the depth test) and the
     soundings, whose points are a slot between them. */
  {
    struct mbv_draw_batch batch;
    mbv_draw_batch_init(&batch);
    mbv_draw_set_target(&batch);
    int error = MB_ERROR_NO_ERROR;
    mb3dsoundings_plot(0, &error);
    mbv_draw_set_target(nullptr);
    int loops = 0, loops_ok = 0, slot_count = 0, other = 0;
    for (int c = 0; c < batch.num_commands; c++) {
      const struct mbv_draw_command &command = batch.commands[c];
      if (command.kind == MBV_DRAW_SLOT && command.primitive == MBV_DRAW_SLOT_SOUNDINGS) {
        slot_count++;
      } else if (command.kind == MBV_DRAW_PRIMITIVE && command.primitive == MBV_DRAW_LINE_LOOP) {
        loops++;
        bool ok = command.count == 4 && command.stipple && command.depth_test && command.camera;
        for (int v = command.first; ok && v < command.first + command.count; v++)
          ok = batch.vertices[v].r == 0.0f && batch.vertices[v].g == 0.0f && batch.vertices[v].b == 0.0f;
        loops_ok += ok ? 1 : 0;
      } else {
        other++;
      }
    }
    check(mbv_draw_get_target() == nullptr && !batch.failed, "filling a batch draws nothing and leaves OpenGL as the target");
    check(loops == 6 && loops_ok == 6 && batch.num_vertices == 24,
          "the batch holds the bounding box: " + std::to_string(loops) + " stippled black line loops, " +
              std::to_string(batch.num_vertices) + " vertices");
    check(slot_count == 1 && other == 0, "the soundings points are one slot in the batch");

    /* the recorder keeps OpenGL's rules: a vertex outside begin and end draws
       nothing, state changes inside are ignored, an empty primitive is no
       command */
    mbv_draw_batch_clear(&batch);
    mbv_draw_batch_vertex3f(&batch, 1.0f, 2.0f, 3.0f);
    mbv_draw_batch_begin(&batch, MBV_DRAW_LINES);
    mbv_draw_batch_end(&batch);
    mbv_draw_batch_color3f(&batch, 1.0f, 0.5f, 0.0f);
    mbv_draw_batch_begin(&batch, MBV_DRAW_LINE_STRIP);
    mbv_draw_batch_line_width(&batch, 7.0f);
    mbv_draw_batch_vertex3f(&batch, 0.0f, 0.0f, 0.0f);
    mbv_draw_batch_vertex3f(&batch, 1.0f, 1.0f, 0.0f);
    mbv_draw_batch_end(&batch);
    check(batch.num_commands == 1 && batch.num_vertices == 2 && batch.commands[0].primitive == MBV_DRAW_LINE_STRIP &&
              batch.commands[0].line_width == 1.0f && batch.vertices[0].r == 1.0f &&
              batch.vertices[0].g == 0.5f && batch.vertices[0].b == 0.0f,
          "the recorder keeps OpenGL's rules and the colour as given (1, 0.5, 0)");

    /* a line width or point size of 0 or less is an error in OpenGL, which
       keeps the one it has */
    mbv_draw_batch_line_width(&batch, 0.0f);
    mbv_draw_batch_point_size(&batch, -2.0f);
    mbv_draw_batch_begin(&batch, MBV_DRAW_POINTS);
    mbv_draw_batch_vertex3f(&batch, 0.0f, 0.0f, 0.0f);
    mbv_draw_batch_end(&batch);
    check(batch.num_commands == 2 && batch.commands[1].line_width == 1.0f && batch.commands[1].point_size == 1.0f,
          "a line width or point size of 0 or less is ignored, as OpenGL ignores it");

    /* the map's markers: a shape is recorded where its display list is
       defined, which changes nothing; a marker takes the current colour and
       joins the run of the marker before it; a disk marker leaves the ring
       colour current, as its display list does; a marker of a list with no
       shape draws nothing */
    mbv_draw_batch_clear(&batch);
    mbv_draw_batch_marker(&batch, 40, 1.0f, 2.0f, 3.0f);
    const bool nothing_without_shape = batch.num_commands == 0 && batch.num_instances == 0;
    mbv_draw_batch_color3f(&batch, 1.0f, 0.0f, 0.0f);
    mbv_draw_batch_marker_disks(&batch, 40, 2.0, 1.6, 10, 4, 0.0f, 0.0f, 0.0f);
    const bool shape_keeps_colour = batch.color[0] == 1.0f && batch.color[1] == 0.0f && batch.color[2] == 0.0f;
    mbv_draw_batch_marker(&batch, 40, 1.0f, 2.0f, 3.0f);
    mbv_draw_batch_marker(&batch, 40, 4.0f, 5.0f, 6.0f);
    mbv_draw_batch_marker_sphere(&batch, 41, 0.5, 10, 8);
    mbv_draw_batch_color3f(&batch, 0.0f, 0.0f, 1.0f);
    mbv_draw_batch_marker(&batch, 41, 7.0f, 8.0f, 9.0f);
    mbv_draw_batch_group(&batch, MBV_DRAW_GROUP_VECTOR);
    const struct mbv_draw_command *cmd = batch.commands;
    check(nothing_without_shape && shape_keeps_colour && batch.num_commands == 5 && batch.num_shapes == 2 &&
              batch.num_instances == 3 && cmd[0].kind == MBV_DRAW_SHAPE && cmd[1].kind == MBV_DRAW_MARKERS &&
              cmd[1].primitive == 0 && cmd[1].first == 0 && cmd[1].count == 2 && cmd[2].kind == MBV_DRAW_SHAPE &&
              cmd[3].kind == MBV_DRAW_MARKERS && cmd[3].primitive == 1 && cmd[3].first == 2 && cmd[3].count == 1 &&
              cmd[4].kind == MBV_DRAW_GROUP && cmd[4].primitive == MBV_DRAW_GROUP_VECTOR,
          "markers are recorded as their shapes where they are defined and as runs of markers, in drawing order");
    const struct mbv_draw_instance *in = batch.instances;
    const struct mbv_draw_shape *sh = batch.shapes;
    check(batch.num_instances == 3 && batch.num_shapes == 2 && in[0].r == 1.0f && in[0].g == 0.0f && in[0].b == 0.0f &&
              in[1].r == 0.0f && in[1].g == 0.0f && in[1].b == 0.0f && in[1].x == 4.0f && in[1].y == 5.0f &&
              in[1].z == 6.0f && in[2].b == 1.0f && sh[0].kind == MBV_DRAW_SHAPE_DISKS && sh[0].list == 40 &&
              sh[0].outer == 2.0 && sh[0].inner == 1.6 && sh[0].slices == 10 && sh[0].ring_slices == 4 &&
              sh[1].kind == MBV_DRAW_SHAPE_SPHERE && sh[1].list == 41 && sh[1].outer == 0.5 && sh[1].slices == 10 &&
              sh[1].stacks == 8,
          "a marker takes the current colour and a disk marker leaves its ring colour current, as OpenGL does");
    mbv_draw_batch_line_width(&batch, 3.0f);
    const int before = batch.num_commands;
    mbv_draw_batch_slot(&batch, MBV_DRAW_SLOT_CONTOURS_FULL);
    check(batch.num_commands == before + 1 && batch.commands[before].kind == MBV_DRAW_SLOT &&
              batch.commands[before].primitive == MBV_DRAW_SLOT_CONTOURS_FULL &&
              batch.commands[before].line_width == 3.0f && batch.color[0] == 0.0f && batch.color[1] == 0.0f &&
              batch.color[2] == 0.0f && batch.line_width == 1.0f,
          "a contour slot is recorded and leaves black and a line width of 1 current, as the contour display list does");
    mbv_draw_batch_clear(&batch);
    check(batch.num_commands == 0 && batch.num_shapes == 0 && batch.num_instances == 0,
          "clearing the batch empties its shapes and markers too");
    mbv_draw_batch_free(&batch);
  }

  /* keys reach the core: ',' flags all soundings in view */
  int unflagged = 0;
  for (const auto &s : storage)
    unflagged += mb_beam_ok(s.beamflag) ? 1 : 0;
  edit_calls = 0;
  window->widget()->view()->setFocus();
  QKeyEvent comma(QEvent::KeyPress, Qt::Key_Comma, Qt::NoModifier, QStringLiteral(","));
  QApplication::sendEvent(window->widget()->view(), &comma);
  QKeyEvent comma_up(QEvent::KeyRelease, Qt::Key_Comma, Qt::NoModifier, QStringLiteral(","));
  QApplication::sendEvent(window->widget()->view(), &comma_up);
  /* ',' flags every unflagged sounding, whatever its screen position */
  check(edit_calls == unflagged, "the ',' key flags the soundings in view (" +
                                                             std::to_string(edit_calls) + " edits)");

  /* the View menu shows and sets the core state */
  struct mbvq_soundings_state state;
  QAction *box = menu_action(window, "View", "Show Bounding Box");
  QAction *flagged = menu_action(window, "View", "Show Flagged Soundings");
  check(box != nullptr && box->isChecked() && flagged != nullptr && flagged->isChecked() &&
            menu_action(window, "View", "Show No Profiles")->isChecked() &&
            menu_action(window, "View", "Color by Flag State")->isChecked(),
        "the View menu shows the initial state (box, flagged, no profiles, colour by flag)");
  flagged->trigger();
  menu_action(window, "View", "Show All Profiles")->trigger();
  menu_action(window, "View", "Color by Topography")->trigger();
  mbvq_c_soundings_state(&state);
  check(!state.view[MBVQ_SDG_VIEW_FLAGGED] && state.profiles == MBVQ_SDG_PROFILES_ALL &&
            state.color == MBVQ_SDG_COLOR_TOPO,
        "View menu items set flagged, profiles and colouring");

  /* the Action menu calls the program */
  menu_action(window, "Action", "Color Unflagged Soundings Red")->trigger();
  check(color_notified == MBV_COLOR_RED, "Color Unflagged Soundings Red asks the program for red");
  menu_action(window, "Action", "Filter by sparse voxels (1 X cell, n<10)")->trigger();
  check(sparse_cells == 1 && sparse_n == 10, "the first sparse voxel filter asks for 1 cell, n<10");
  menu_action(window, "Action", "Apply Bias Values to Grid")->trigger();
  check(biasapply_calls == 1, "Apply Bias Values to Grid calls the program");
  int actions = 0;
  for (QAction *top : window->menuBar()->actions())
    if (top->text() == QStringLiteral("Action"))
      for (QAction *action : top->menu()->actions())
        actions += action->isSeparator() ? 0 : 1;
  check(actions == MBVQ_SDG_ACTIONS, "the Action menu has the 21 Motif items");

  /* optimisation: the program returns the new roll bias, the slider shows it */
  QSlider *roll = slider_after(window, "Roll Bias (degrees)");
  check(roll != nullptr, "a Roll Bias slider");
  menu_action(window, "Action", "Optimize Bias Values (roll)")->trigger();
  check(optimize_mode == MB3DSDG_OPTIMIZEBIASVALUES_R && roll != nullptr && roll->value() == 125 &&
            roll->minimum() == 0 && roll->maximum() == 200,
        "Optimize Bias Values (roll) sets the slider to 1.25 with the Motif range 0 to 2");

  /* a released slider value reaches the program; at an end the range moves */
  QSlider *pitch = slider_after(window, "Pitch Bias (degrees)");
  const int calls = bias_calls;
  pitch->setValue(50);
  check(bias_calls == calls + 1 && std::fabs(bias_values[1] - 0.5) < 1e-9 && std::fabs(bias_values[0] - 1.25) < 1e-9,
        "a pitch slider value of 0.50 reaches the program with the roll bias 1.25");
  pitch->setValue(pitch->maximum());
  check(pitch->minimum() == 0 && pitch->maximum() == 200, "at the end of its range the slider recentres on the value");
  QSlider *snell = slider_after(window, "Snell Correction");
  check(snell != nullptr && snell->value() == 10000 && snell->minimum() == 9900 && snell->maximum() == 10100,
        "the Snell slider runs from 0.99 to 1.01 at 1.0000");

  /* a Grab key while the left button is down; with new soundings, since the ','
     key flagged all of them */
  make_soundings(100, 50);
  open_soundings();
  test_grab_key(window);

  /* a sounding picked in the Info mode is marked by the drawing until Dismiss:
     the program releases the soundings then, so a mark left over would point
     into freed memory (here they stay, and it would show as a drawn point) */
  {
    QWidget *view = window->widget()->view();
    int error = MB_ERROR_NO_ERROR;
    mb3dsoundings_screen_positions(0, &error);
    size_t good = 0;
    while (good < storage.size() && !mb_beam_ok(storage[good].beamflag))
      good++;
    const int calls = info_calls;
    radio(window, "Info")->click();
    if (good < storage.size()) {
      left_button(view, QEvent::MouseButtonPress, storage[good].winx, storage[good].winy);
      left_button(view, QEvent::MouseButtonRelease, storage[good].winx, storage[good].winy);
    }
    check(info_calls > calls && drawn(MBV_DRAW_POINTS) == 1, "a sounding picked in the Info mode is marked in the drawing");
  }

  /* Dismiss hides the window and tells the program; open shows it again */
  QAction *dismiss = menu_action(window, "Dismiss", "Dismiss");
  check(dismiss != nullptr, "the Dismiss menu has Dismiss");
  uint64_t before_dismiss[3] = {0, 0, 0}, after_dismiss[3] = {0, 0, 0};
  {
    int error = MB_ERROR_NO_ERROR;
    mb3dsoundings_getmarks(0, &before_dismiss[0], &before_dismiss[1], &before_dismiss[2], &error);
  }
  if (dismiss != nullptr)
    dismiss->trigger();
  check(!window->isVisible() && dismiss_calls == 1, "Dismiss hides the window and calls the dismiss notify");
  {
    int error = MB_ERROR_NO_ERROR;
    mb3dsoundings_getmarks(0, &after_dismiss[0], &after_dismiss[1], &after_dismiss[2], &error);
  }
  check(after_dismiss[0] > before_dismiss[0] && after_dismiss[1] > before_dismiss[1] &&
            after_dismiss[2] > before_dismiss[2],
        "Dismiss raises every mark: the program releases the soundings");
  check(edit_mode() == MBVQ_SDG_EDIT_INFO && drawn(MBV_DRAW_POINTS) == 0, "after Dismiss no sounding is marked");
  open_soundings();
  check(mbvq::soundings_window() == window && window->isVisible(), "a second open shows the same window");
  window->close();
  check(!window->isVisible() && dismiss_calls == 2, "closing the window works as Dismiss");

  /* end: the window is destroyed */
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_end(0, &error);
  check(mbvq::soundings_window() == nullptr, "mb3dsoundings_end destroys the window");
  open_soundings();
  check(mbvq::soundings_window() != nullptr && mbvq::soundings_window()->isVisible(),
        "open after end creates and shows a window again");
  mb3dsoundings_end(0, &error);
  return failures == 0 ? 0 : 1;
}

/*------------------------------------------------------------------------------*/
/* The view's picture: QOpenGLWidget::grabFramebuffer() for OpenGL, and
   QRhiWidget::grabFramebuffer() for QRhi, which renders a new frame (a fill
   of the view, with its side effects) and reads it back. */
QImage grab(QWidget *view) {
#ifdef MBVQ_HAVE_GL
  if (auto *gl = qobject_cast<QOpenGLWidget *>(view))
    return gl->grabFramebuffer();
#endif
#ifdef MBVQ_HAVE_RHI
  if (auto *rhi = qobject_cast<QRhiWidget *>(view))
    return rhi->grabFramebuffer();
#endif
  return QImage();
}

/* The soundings are drawn and have screen positions. OpenGL stores them
   while it draws; QRhi stores none, so they are computed here when read, as
   the pick, erase, grab and info functions compute them
   (mb3dsoundings_screen_positions), once the view has drawn a frame (its
   size is then known). */
bool wait_drawn(QWidget *view, int timeout_ms) {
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
      for (const auto &s : storage)
        if (s.winx != 0 || s.winy != 0)
          return true;
    }
    spin(50);
  }
  (void)view;
  return false;
}

/* the unflagged sounding nearest to the middle of the view (window pixels) */
int middle_sounding(QWidget *view) {
  const double ratio = view->devicePixelRatioF();
  const double cx = 0.5 * view->width() * ratio, cy = 0.5 * view->height() * ratio;
  int best = -1;
  double best_d = 1e30;
  for (size_t i = 0; i < storage.size(); i++) {
    if (storage[i].beamflag != MB_FLAG_NONE)
      continue;
    const double d = std::hypot(storage[i].winx - cx, storage[i].winy - cy);
    if (d < best_d) {
      best_d = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

QPointF window_position(QWidget *view, const struct mb3dsoundings_sounding_struct &s) {
  const double ratio = view->devicePixelRatioF();
  const int height = static_cast<int>(std::lround(view->height() * ratio));
  return QPointF(s.winx / ratio, (height - 1 - s.winy) / ratio);
}

int test_gl(bool rhi) {
  make_soundings(100, 50);
  open_soundings();
  mbvq::SoundingsWindow *window = mbvq::soundings_window();
  QWidget *view = window != nullptr ? window->widget()->view() : nullptr;
  if (rhi) {
#ifdef MBVQ_HAVE_RHI
    check(view != nullptr && mbvq::view_state(view).rhi_view, "the soundings view is a QRhi widget");
#endif
  }
  else {
#ifdef MBVQ_HAVE_GL
    view = qobject_cast<QOpenGLWidget *>(view);
#else
    view = nullptr;
#endif
    check(view != nullptr, "the soundings view is an OpenGL widget");
  }
  if (view == nullptr)
    return 1;
  check(wait_drawn(view, 10000), "the soundings are drawn and have screen positions");
  const QImage image = grab(view);
  int dark = 0;
  for (int y = 0; y < image.height(); y += 3)
    for (int x = 0; x < image.width(); x += 3)
      if (qGray(image.pixel(x, y)) < 128)
        dark++;
  check(dark > 100, "the drawing shows soundings (" + std::to_string(dark) + " dark samples)");
  if (const char *snapshot = std::getenv("MBVIEW_QT_TEST_SNAPSHOT"))
    image.save(QString::fromLocal8Bit(snapshot));

  /* Toggle: a click flags the sounding under the mouse */
  const int i = middle_sounding(view);
  check(i >= 0, "an unflagged sounding near the middle of the view");
  if (i < 0)
    return 1;
  const struct mb3dsoundings_sounding_struct target = storage[i];
  click(view, window_position(view, target));
  spin(100);
  check(edit_calls == 1 && edit_iping == target.iping && edit_ibeam == target.ibeam,
        "a click in Toggle mode edits that sounding (ping " + std::to_string(edit_iping) + " beam " +
            std::to_string(edit_ibeam) + ")");
  check(mb_beam_check_flag_flagged(storage[i].beamflag), "the sounding is now flagged");
  click(view, window_position(view, storage[i]));
  spin(100);
  check(edit_calls == 2 && mb_beam_ok(storage[i].beamflag), "a second click unflags it");

  /* Undo and Redo in the Edit menu: the view draws the flags they set as it
     drew those of the edit. The , key flags every sounding in view, drawn
     red (one sounding would hide here among the pings of its beam, which
     this view shows end-on). */
  QAction *undo = edit_item(window, 0);
  QAction *redo = edit_item(window, 1);
  check(undo != nullptr && redo != nullptr && undo->text() == QStringLiteral("Undo Toggle"),
        "the Edit menu can undo the click");
  if (undo != nullptr && redo != nullptr) {
    const int good = soundings.num_soundings_unflagged;
    const QImage good_image = grab(view);
    view->setFocus();
    key(view, Qt::Key_Comma, ",");
    spin(100);
    const QImage flagged_image = grab(view);
    check(undo->text() == QStringLiteral("Undo Flag View") && soundings.num_soundings_unflagged < good &&
              flagged_image != good_image,
          "the , key flags the soundings in view (" + std::to_string(good - soundings.num_soundings_unflagged) +
              "), and the view draws them");
    undo->trigger();
    spin(100);
    const bool undone_flags = soundings.num_soundings_unflagged == good;
    const QImage undone = grab(view);
    redo->trigger();
    spin(100);
    const bool redone_flags = soundings.num_soundings_unflagged < good;
    const QImage redone = grab(view);
    undo->trigger();
    spin(100);
    check(undone_flags && undone == good_image, "Undo unflags them, drawn as before the key");
    check(redone_flags && redone == flagged_image, "Redo flags them again, drawn as after the key");
    check(soundings.num_soundings_unflagged == good, "a second Undo unflags them again");
  }

  /* Lasso: an outline drawn around the sounding flags it, at the screen
     positions of the drawn frame, and is shown over the view meanwhile */
  QRadioButton *lasso = radio(window, "Lasso");
  check(lasso != nullptr, "the edit modes have a Lasso button");
  if (lasso != nullptr) {
    lasso->click();
    const QPointF c = window_position(view, storage[i]);
    const double r = 3.0;
    const std::vector<QPointF> square = {c + QPointF(-r, -r), c + QPointF(r, -r), c + QPointF(r, r),
                                         c + QPointF(-r, r)};
    const int calls = edit_calls;
    lasso_drag(view, square, false);
    spin(100);
    const int yellow = lasso_yellow(view);
    lasso_release(view, square.back());
    spin(100);
    check(yellow > 20 && edit_calls > calls && mb_beam_check_flag_flagged(storage[i].beamflag),
          "an outline drawn around the sounding in Lasso mode flags it (" + std::to_string(yellow) +
              " outline pixels while drawn)");
    radio(window, "Toggle")->click();
    click(view, window_position(view, storage[i]));
    spin(100);
    check(mb_beam_ok(storage[i].beamflag), "a click in Toggle mode unflags it again");
  }

  /* Info: a click asks the program for the sounding information */
  mbvq_c_soundings_edit_mode(MBVQ_SDG_EDIT_INFO);
  click(view, window_position(view, storage[i]));
  spin(100);
  check(info_calls >= 1 && label_containing(window, "Sounding: file 0").contains(QStringLiteral("beam")),
        "a click in Info mode shows the sounding information in the status line");
  QSlider *any_slider = window->findChild<QSlider *>();
  check(any_slider != nullptr && !any_slider->isVisible(), "the sliders give way to the sounding information");
  mbvq_c_soundings_edit_mode(MBVQ_SDG_EDIT_TOGGLE);
  check(any_slider != nullptr && any_slider->isVisible(), "the sliders come back in Toggle mode");

  /* the axes follow the soundings on screen: after a rotation with the
     middle button (Rotate Soundings), the view drew the axes of the turned
     soundings last, to within the change that makes no new picture
     (mbvq::axes_still(), about a quarter of a physical pixel at a tip); and,
     shown for the check, the view draws their picture, upright, over the
     soundings in its lower left corner and changes nothing else
     (mbvq_axes.h) */
  {
    mbvq::AxesPainter *painter = mbvq::view_axes(view);
    if (painter != nullptr)
      painter->set_shown(true);
    const int pictures = painter != nullptr ? painter->pictures() : 0;
    mbvq_c_soundings_mouse_mode(MBVQ_SDG_MOUSE_ROTATE);
    struct mbvq_axes before, after;
    const bool there = mbvq_c_soundings_axes(&before);
    const QPointF a(view->width() * 0.4, view->height() * 0.5), b(view->width() * 0.6, view->height() * 0.4);
    QMouseEvent press(QEvent::MouseButtonPress, a, view->mapToGlobal(a), Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    for (int k = 1; k <= 10; k++) {
      const QPointF p = a + (b - a) * (k / 10.0);
      QMouseEvent move(QEvent::MouseMove, p, view->mapToGlobal(p), Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
      QApplication::sendEvent(view, &move);
      spin(30);
    }
    QMouseEvent release(QEvent::MouseButtonRelease, b, view->mapToGlobal(b), Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &release);
    spin(500);
    const bool turned = there && mbvq_c_soundings_axes(&after);
    struct mbvq_axes drawn = {};
    const bool shown = painter != nullptr && painter->drawn(&drawn);
    double change = 0.0, lag = 0.0;
    for (int r = 0; r < 3; r++) {
      if (turned)
        change = std::max(change, std::max(std::fabs(after.east[r] - before.east[r]), std::fabs(after.up[r] - before.up[r])));
      lag = std::max(lag, std::max(std::fabs(after.east[r] - drawn.east[r]),
                                   std::max(std::fabs(after.north[r] - drawn.north[r]),
                                            std::fabs(after.up[r] - drawn.up[r]))));
    }
    const int made = painter != nullptr ? painter->pictures() - pictures : 0;
    check(turned && change > 0.1 && shown && made > 0 && lag < mbvq::axes_still(drawn, view->devicePixelRatioF()),
          "a rotation changes the directions by up to " + std::to_string(change) + ", the view made " +
              std::to_string(made) + " pictures of the axes, the last one with the directions of the turned " +
              "soundings (difference " + std::to_string(lag) + ")");
    if (painter != nullptr)
      painter->set_shown(false);
    const mbvq_test::AxesDrawn picture = mbvq_test::axes_drawn(view, grab, rhi ? "soundings_rhi" : "soundings_gl");
    check(picture.differ == 0 && picture.painted > 200 && picture.outside == 0 && picture.changed == 0,
          "the axes drawn by the view over the soundings: " + std::to_string(picture.painted) + " pixels painted, " +
              std::to_string(picture.differ) + " pixels off in the corner, " + std::to_string(picture.outside) +
              " changed outside it, " + std::to_string(picture.changed) + " changed without them");
  }

  /* the ring of the Erase and Restore modes as the cursor of this platform */
  test_reach_cursor(window);

  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_end(0, &error);
  check(mbvq::soundings_window() == nullptr, "mb3dsoundings_end destroys the window");
  return failures == 0 ? 0 : 1;
}

/*------------------------------------------------------------------------------*/
/* The soundings window as a dock of the program's main window, as
   mbeditviz-qt makes it (set_soundings_dock_host): it opens floating with
   its menus in its own bar; it docks (as a drag onto the host's right edge
   does) and floats again; its close button and Dismiss hide it, and it comes
   back where it was; it ends while floating; should its host be deleted
   first, the soundings move to a window of their own. Edits and their undo
   act in each place; under QRhi the view draws after each move. Last, the
   soundings end while docked and the host closes, as mbeditviz-qt quits;
   at the quit (in main) the host goes first, with the ended dock in it. */
int test_dock(bool rhi) {
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_end(0, &error);
  auto *host = new QMainWindow;
  host->setCentralWidget(new QLabel(QStringLiteral("the program's map")));
  host->resize(1300, 900);
  host->show();
  /* the host as a program should give it: nullptr once it is deleted */
  const QPointer<QMainWindow> first_host = host;
  mbvq::set_soundings_dock_host([first_host] { return first_host.data(); });
  make_soundings(60, 40);
  open_soundings();
  spin(200);
  mbvq::SoundingsDock *dock = mbvq::soundings_dock();
  mbvq::SoundingsWidget *widget = mbvq::soundings_widget();
  check(dock != nullptr && widget != nullptr && mbvq::soundings_window() == nullptr && dock->widget() == widget &&
            dock->parentWidget() == host,
        "with a dock host the soundings window is a dock of the host");
  if (dock == nullptr || widget == nullptr) {
    mbvq::set_soundings_dock_host({});
    return 1;
  }
  check(dock->isFloating() && dock->isVisible() && std::abs(dock->width() - 1040) <= 8 &&
            std::abs(dock->height() - 600) <= 40 && dock->windowTitle() == widget->title(),
        "it opens floating with the window's size and title (" + std::to_string(dock->width()) + " x " +
            std::to_string(dock->height()) + ")");
  check((dock->allowedAreas() & Qt::TopDockWidgetArea) == 0 &&
            (dock->allowedAreas() & (Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea)) ==
                (Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea) &&
            dock->features().testFlag(QDockWidget::DockWidgetMovable) &&
            dock->features().testFlag(QDockWidget::DockWidgetFloatable),
        "it docks at the left, right and bottom edges");
  QMenuBar *bar = widget->findChild<QMenuBar *>();
  QStringList titles;
  if (bar != nullptr)
    for (QAction *action : bar->actions())
      titles << action->text();
  check(bar != nullptr && bar->isVisible() && !bar->isNativeMenuBar() &&
            titles == QStringList({QStringLiteral("Edit"), QStringLiteral("View"), QStringLiteral("Mouse"),
                                   QStringLiteral("Action"), QStringLiteral("Dismiss")}),
        "its menus are in its own bar: " + titles.join(QStringLiteral(", ")).toStdString());
  /* a menu item in the bar of the soundings widget shown now */
  const auto item = [](const char *menu, const char *text) -> QAction * {
    QMenuBar *menus = mbvq::soundings_widget() != nullptr ? mbvq::soundings_widget()->findChild<QMenuBar *>() : nullptr;
    if (menus == nullptr)
      return nullptr;
    for (QAction *top : menus->actions())
      if (top->text() == QString::fromLatin1(menu) && top->menu() != nullptr)
        for (QAction *action : top->menu()->actions())
          if (action->text() == QString::fromLatin1(text))
            return action;
    return nullptr;
  };
  /* the view draws (QRhi), the , key flags the soundings in view and Undo
     takes them back */
  const auto works = [&](const std::string &where) {
    QWidget *view = mbvq::soundings_widget() != nullptr ? mbvq::soundings_widget()->view() : nullptr;
    if (view == nullptr) {
      check(false, "a view " + where);
      return;
    }
    spin(200);
    if (rhi) {
      const QImage image = grab(view);
      int dark = 0;
      for (int y = 0; y < image.height(); y += 3)
        for (int x = 0; x < image.width(); x += 3)
          dark += qGray(image.pixel(x, y)) < 128 ? 1 : 0;
      check(dark > 100, "the view draws " + where + " (" + std::to_string(dark) + " dark samples)");
    }
    const int good = soundings.num_soundings_unflagged;
    view->setFocus();
    key(view, Qt::Key_Comma, ",");
    const bool flagged = soundings.num_soundings_unflagged < good;
    QAction *undo = item("Edit", "Undo Flag View");
    if (undo != nullptr)
      undo->trigger();
    check(flagged && undo != nullptr && soundings.num_soundings_unflagged == good,
          "the , key flags the soundings " + where + ", and Undo in its menu takes them back");
  };
  works("floating");

  /* docked, as a drag onto the host's right edge docks it, and floated again */
  dock->setFloating(false);
  spin(100);
  check(!dock->isFloating() && dock->isVisible() && host->dockWidgetArea(dock) == Qt::RightDockWidgetArea &&
            dock->window() == host,
        "it docks at the right edge of the host");
  works("docked");
  dock->setFloating(true);
  spin(100);
  check(dock->isFloating() && dock->isVisible() && dock->window() == dock, "and floats again");
  works("floating again");

  /* its close button works as Dismiss; the next show brings it back floating */
  const int dismissed = dismiss_calls;
  dock->close();
  spin(50);
  check(dismiss_calls == dismissed + 1 && !dock->isVisible() && mbvq::soundings_dock() == dock,
        "closing the dock works as Dismiss; it stays for the next show");
  /* the host's menu of docks (the context menu of its menu bar) would show
     the hidden dock without the core: it does not list it */
  QMenu *docks = host->createPopupMenu();
  check(!dock->toggleViewAction()->isVisible() && (docks == nullptr || docks->isEmpty()),
        "the host's menu of docks does not list the soundings");
  delete docks;
  open_soundings();
  spin(100);
  check(mbvq::soundings_dock() == dock && dock->isVisible() && dock->isFloating(),
        "the next show brings it back floating");

  /* Dismiss while docked: the next show brings it back docked */
  dock->setFloating(false);
  spin(100);
  QAction *dismiss = item("Dismiss", "Dismiss");
  check(dismiss != nullptr, "its Dismiss menu has Dismiss");
  if (dismiss != nullptr)
    dismiss->trigger();
  spin(50);
  check(dismiss_calls == dismissed + 2 && !dock->isVisible(), "Dismiss hides the docked dock");
  open_soundings();
  spin(100);
  check(dock->isVisible() && !dock->isFloating() && host->dockWidgetArea(dock) == Qt::RightDockWidgetArea,
        "the next show brings it back docked");
  works("docked again");

  /* ended while floating: hidden now, deleted at the next safe point, and
     the next soundings get a dock of their own */
  dock->setFloating(true);
  spin(100);
  QPointer<QDockWidget> ended = dock;
  mb3dsoundings_end(0, &error);
  check(mbvq::soundings_dock() == nullptr && mbvq::soundings_widget() == nullptr && !ended.isNull() &&
            !ended->isVisible(),
        "mb3dsoundings_end hides the floating dock");
  open_soundings();
  spin(200);
  dock = mbvq::soundings_dock();
  widget = mbvq::soundings_widget();
  bar = widget != nullptr ? widget->findChild<QMenuBar *>() : nullptr;
  check(ended.isNull() && dock != nullptr && widget != nullptr && dock->isVisible() && dock->isFloating(),
        "the next soundings get a new dock, the old one deleted");
  if (dock == nullptr || widget == nullptr || bar == nullptr) {
    mbvq::set_soundings_dock_host({});
    return 1;
  }
  works("in the new dock");

  /* the host deleted while the soundings are docked in it: they move to a
     window of their own, shown as the dock was, with the window's menu bar */
  dock->setFloating(false);
  spin(100);
  delete host;
  host = nullptr;
  spin(200);
  mbvq::SoundingsWindow *window = mbvq::soundings_window();
  check(mbvq::soundings_dock() == nullptr && mbvq::soundings_widget() == widget && window != nullptr &&
            window->centralWidget() == widget && window->isVisible() && !bar->isVisible(),
        "should the host go first, the soundings move to a window of their own, shown");
  if (window != nullptr) {
    QAction *undo = menu_action(window, "Edit", "Undo");
    check(undo != nullptr, "the window's own menu bar has the menus");
    QWidget *view = widget->view();
    if (rhi) {
      const QImage image = grab(view);
      int dark = 0;
      for (int y = 0; y < image.height(); y += 3)
        for (int x = 0; x < image.width(); x += 3)
          dark += qGray(image.pixel(x, y)) < 128 ? 1 : 0;
      check(dark > 100, "the view draws in that window (" + std::to_string(dark) + " dark samples)");
    }
    const int good = soundings.num_soundings_unflagged;
    view->setFocus();
    key(view, Qt::Key_Comma, ",");
    QAction *undo_view = menu_action(window, "Edit", "Undo Flag View");
    const bool flagged = soundings.num_soundings_unflagged < good;
    if (undo_view != nullptr)
      undo_view->trigger();
    check(flagged && undo_view != nullptr && soundings.num_soundings_unflagged == good,
          "the , key and Undo act there");
  }
  mb3dsoundings_end(0, &error);

  /* the host gone, its function gives nullptr: the next soundings get a
     window of their own */
  open_soundings();
  spin(100);
  check(mbvq::soundings_dock() == nullptr && mbvq::soundings_window() != nullptr &&
            mbvq::soundings_window()->isVisible(),
        "with the host gone the next soundings get a window of their own");
  mb3dsoundings_end(0, &error);

  /* as mbeditviz-qt quits while the soundings are docked: they end (the
     dock hidden and queued for deletion), the map window closes, and the
     program quits (main). At the quit the map window goes first, with the
     ended dock inside it, as the library's map windows are deleted before
     the soundings' queue: main connects the deletion of quit_host, which
     stands for the map window, before the soundings are first made. */
  host = new QMainWindow;
  host->setCentralWidget(new QLabel(QStringLiteral("the program's map")));
  host->resize(1300, 900);
  host->show();
  const QPointer<QMainWindow> last_host = host;
  mbvq::set_soundings_dock_host([last_host] { return last_host.data(); });
  open_soundings();
  spin(200);
  dock = mbvq::soundings_dock();
  check(dock != nullptr && dock->parentWidget() == host, "a new host gets the next soundings");
  if (dock != nullptr) {
    dock->setFloating(false);
    spin(100);
    works("docked in the new host");
  }
  mb3dsoundings_end(0, &error);
  check(mbvq::soundings_dock() == nullptr && dock != nullptr && dock->parentWidget() == host && !dock->isVisible(),
        "the soundings end: the dock is hidden, still in the host");
  host->hide();
  quit_host = host;
  mbvq::set_soundings_dock_host({});
  return failures == 0 ? 0 : 1;
}

/*------------------------------------------------------------------------------*/
#ifdef MBVQ_HAVE_GL
int test_time(int n) {
  const int nbeams = 400;
  make_soundings(std::max(1, n / nbeams), nbeams);
  open_soundings();
  mbvq::SoundingsWindow *window = mbvq::soundings_window();
  auto *view = window != nullptr ? qobject_cast<QOpenGLWidget *>(window->widget()->view()) : nullptr;
  if (view == nullptr || !wait_drawn(view, 20000)) {
    std::printf("FAIL: not drawn\n");
    return 1;
  }
  for (bool box : {true, false, true, false}) {
    mb3dsoundings_setviewtoggle(kViewToggleBoundingBox, box);
    view->grabFramebuffer();
    QElapsedTimer timer;
    timer.start();
    const int frames = 5;
    for (int f = 0; f < frames; f++)
      view->grabFramebuffer();
    std::printf("%d soundings, bounding box %s: %.1f ms per drawing\n", soundings.num_soundings, box ? "on " : "off",
                static_cast<double>(timer.elapsed()) / frames);
  }
  int error = MB_ERROR_NO_ERROR;
  mb3dsoundings_end(0, &error);
  return 0;
}
#endif

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const char *mode = argc > 1 ? argv[1] : "";
  const bool null = std::strcmp(mode, "--null") == 0;
  const bool rhi = std::strcmp(mode, "--rhi") == 0;
  const bool show = std::strcmp(mode, "--show") == 0;
  /* --show's options (7d2): the number of soundings first (a positive
     integer, 20,000 if not given), the Point size box's value (as the box
     allows: 0.5 to 8 in steps of 0.5) and, under QRhi, whether the view
     splats; anything else gives the usage line */
  int show_count = 20000;
  double show_point_size = 0.0;
  bool arguments = true;
#ifdef MBVQ_HAVE_RHI
  bool show_splat = false;
  mbvq::Splat splat = mbvq::Splat::Auto;
#endif
  for (int i = 2; show && i < argc; i++) {
    char rest = 0;
    if (std::strcmp(argv[i], "--point-size") == 0) {
      if (i + 1 >= argc || std::sscanf(argv[++i], "%lf%c", &show_point_size, &rest) != 1 ||
          !(show_point_size >= 0.5 && show_point_size <= 8.0) ||
          std::floor(2.0 * show_point_size) != 2.0 * show_point_size)
        arguments = false;
    }
#ifdef MBVQ_HAVE_RHI
    else if (std::strcmp(argv[i], "--splat") == 0) {
      show_splat = true;
      if (i + 1 < argc && std::strcmp(argv[i + 1], "on") == 0)
        splat = mbvq::Splat::On;
      else if (i + 1 < argc && std::strcmp(argv[i + 1], "off") == 0)
        splat = mbvq::Splat::Off;
      else
        arguments = false;
      i++;
    }
#endif
    else if (i != 2 || std::sscanf(argv[i], "%d%c", &show_count, &rest) != 1 || show_count < 1)
      arguments = false;
  }
  if (!arguments || (!null && !rhi && std::strcmp(mode, "--gl") != 0 && std::strcmp(mode, "--time") != 0 && !show)) {
#ifdef MBVQ_HAVE_RHI
    std::fprintf(stderr, "usage: mbview_qt_soundings_test --null | --gl | --rhi | --time N | --show [N] "
                         "[--point-size p] [--splat on|off]\n");
#else
    std::fprintf(stderr, "usage: mbview_qt_soundings_test --null | --gl | --rhi | --time N | --show [N] "
                         "[--point-size p]\n");
#endif
    return 2;
  }
  /* --gl and --time need the legacy OpenGL backend: a build without it would
     draw with QRhi instead */
  if ((std::strcmp(mode, "--gl") == 0 || std::strcmp(mode, "--time") == 0) &&
      !mbvq::backend_built(mbvq::Backend::LegacyGL)) {
    std::printf("skipped: this build has no legacy OpenGL drawing\n");
    return 77;
  }
  if (rhi) {
    if (!mbvq::backend_built(mbvq::Backend::Rhi)) {
      std::printf("skipped: this build has no QRhi drawing\n");
      return 77;
    }
    /* the API that MB_RENDERER names, the platform's otherwise */
    mbvq::Backend chosen = mbvq::Backend::Rhi;
    mbvq::RhiApi api = mbvq::RhiApi::Default;
    std::string message;
    mbvq::choose_renderer(std::getenv("MB_RENDERER"), &chosen, &api, &message);
    mbvq::set_backend(mbvq::Backend::Rhi, chosen == mbvq::Backend::Rhi ? api : mbvq::RhiApi::Default);
    /* the test ends after two minutes even if it hangs */
    std::thread([] {
      std::this_thread::sleep_for(std::chrono::seconds(120));
      std::fprintf(stderr, "mbview_qt_soundings_test --rhi: watchdog, stopped after 120 s\n");
      std::fflush(stdout);
      std::_Exit(4);
    }).detach();
  }
  else if (std::strcmp(mode, "--show") == 0) {
    /* drawn with the backend the programs choose without --renderer: the one
       MB_RENDERER names, else the build's default, without their start-up
       check */
    mbvq::set_backend_from_environment();
  }
  else
    mbvq::set_backend(null ? mbvq::Backend::Null : mbvq::Backend::LegacyGL);
  QApplication app(argc, argv);
  /* test_dock's main window goes first at the quit, as the programs' map
     windows go before the queue of ended soundings windows: connected before
     the soundings are first made */
  QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] { delete quit_host.data(); });
  int error = MB_ERROR_NO_ERROR;
  mbview_startup(0, nullptr, nullptr, &error);
  mb3dsoundings_startup(0, nullptr, nullptr, &error);

  if (null) {
    int status = test_null();
    /* the dock, then the quit through the event loop, as the programs quit */
    status |= test_dock(false);
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    QApplication::exec();
    return status;
  }
  if (std::strcmp(mode, "--gl") == 0 || rhi) {
    int status = test_gl(rhi);
    /* under QRhi the test ends through the event loop's quit, as the
       programs do: aboutToQuit deletes the closed soundings window before the
       QApplication goes (a QRhiWidget window left for that leaves the Vulkan
       swapchain behind its surface); the dock before it, under QRhi */
    if (rhi) {
      status |= test_dock(true);
      QTimer::singleShot(0, qApp, &QCoreApplication::quit);
      QApplication::exec();
    }
    return status;
  }
#ifdef MBVQ_HAVE_GL
  if (std::strcmp(mode, "--time") == 0)
    return test_time(argc > 2 ? std::atoi(argv[2]) : 200000);
#endif
  /* the point size and the splat mode before the window opens */
  if (show_point_size > 0.0)
    mbvq::set_soundings_point_size(show_point_size);
#ifdef MBVQ_HAVE_RHI
  if (show_splat)
    mbvq::set_soundings_splat(splat);
#endif
  make_soundings(std::max(1, show_count / 200), 200);
  /* Dismiss only hides the window, as in Motif, so it ends the program here */
  quit_on_dismiss = true;
  open_soundings();
  /* under QRhi, after the view's first drawn frame: its physical point size
     and whether its frames splat, from its statistics; the legacy OpenGL
     backend draws the core's 3 px points, the null backend nothing */
  bool qrhi_view = false;
#ifdef MBVQ_HAVE_RHI
  qrhi_view = mbvq::backend() == mbvq::Backend::Rhi;
  if (qrhi_view) {
    auto *first_frame = new QTimer(qApp);
    QObject::connect(first_frame, &QTimer::timeout, qApp, [first_frame] {
      QWidget *view = mbvq::soundings_widget() != nullptr ? mbvq::soundings_widget()->view() : nullptr;
      if (view == nullptr || !mbvq::view_state(view).drawn)
        return;
      first_frame->stop();
      first_frame->deleteLater();
      const mbvq::RenderStats stats = mbvq::view_stats(view);
      mbvq::rhi::Style style;
      style.ratio = view->devicePixelRatioF();
      style.point_size = mbvq::soundings_point_size();
      std::printf("info\tshow\tpoint size %.1f logical px, %d physical px at ratio %.2f; splat %d (available %d)\n",
                  style.point_size, style.point(3.0), style.ratio, stats.splat ? 1 : 0, stats.splat_available ? 1 : 0);
    });
    first_frame->start(20);
  }
#endif
  if (!qrhi_view)
    std::printf("info\tshow\t%s\n", mbvq::backend() == mbvq::Backend::LegacyGL
                                        ? "the legacy OpenGL backend draws the core's 3 px points (no point size "
                                          "or splatting of QRhi)"
                                        : "the null backend draws nothing");
  /* MBVIEW_QT_TEST_DISMISS: press Dismiss after half a second (a check that
     Dismiss ends this program) */
  if (std::getenv("MBVIEW_QT_TEST_DISMISS") != nullptr)
    QTimer::singleShot(500, qApp, [] { mbvq_c_soundings_dismiss(); });
  const int status = app.exec();
  mb3dsoundings_end(0, &error);
  return status;
}
