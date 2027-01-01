/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_test.cc  11/7/2026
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
 * Test program of the mbview-qt library.
 *
 *   mbview_qt_test --null         checks without drawing (null backend; picks are
 *                                 found on the CPU), for ctest
 *   mbview_qt_test --gl [--3d]    draws a synthetic grid with the legacy OpenGL
 *                                 backend, where it is built (77, skipped,
 *                                 elsewhere), waits for the full resolution
 *                                 drawing and checks picks made with mouse events
 *   mbview_qt_test --rhi [--3d]   the same with the QRhi backend, where it is built
 *                                 (77, skipped, elsewhere), its profile view a
 *                                 QRhi view too
 *   mbview_qt_test --show [--3d] [--edit] [grid]   opens a window to use by hand,
 *                                 drawn with the backend the programs choose
 *                                 without --renderer: the one MB_RENDERER
 *                                 names, else the build's default, without
 *                                 their start-up check
 *                                 (--edit: sites, routes and polylines enabled); with
 *                                 MBVIEW_QT_TEST_SNAPSHOT=file it saves the first
 *                                 full resolution drawing and quits; with
 *                                 MBVIEW_QT_TEST_CLOSE also set, it picks and
 *                                 closes the window instead (=exit: then calls
 *                                 exit() as the macOS Quit menu does)
 *
 * The synthetic grid is a smooth surface known in closed form, so that the
 * picked depths can be checked against it. --gl and --rhi have a watchdog.
 * With MBVIEW_QT_TEST_AXES=directory, --null saves the pictures of its
 * checks of the axes and north arrow there.
 */

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QImage>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#ifdef MBVQ_HAVE_GL
#include <QOpenGLWidget>
#endif
#include <QPixmap>
#include <QScrollArea>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#ifdef MBVQ_HAVE_RHI
#include <QRhiWidget>

#include "mbvq_rhi.h"
#endif

extern "C" {
#include "mb_aux.h"
#include "mb_define.h"
#include "mb_status.h"
#include "mbview.h"
}
#include "mbv_camera.h"
#include "mbv_draw_batch.h"
#include "mbv_ui.h"
#include "mbvq.h"
#include "mbvq_axes.h"
#include "mbvq_bridge.h"
#include "mbvq_dialogs.h"
#include "mbvq_input.h"
#include "mbvq_lists.h"
#include "mbvq_profile.h"
#include "mbvq_scale.h"
#include "mbvq_settings.h"
#include "mbvq_window.h"
#include "mbview_qt_test_axes.h"

/* mbview_qt_test_core.c */
extern "C" bool mbview_qt_test_project(size_t instance);
extern "C" void mbview_qt_test_unproject(size_t instance);
extern "C" bool mbview_qt_test_unprojected_position(size_t instance);
extern "C" void mbview_qt_test_uncolor(size_t instance);
extern "C" bool mbview_qt_test_colored(size_t instance);
extern "C" double mbview_qt_test_overlay_value(size_t instance, int i, int j);
extern "C" void mbview_qt_test_unequalize(size_t instance);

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

/* the test ends after seconds even if it hangs */
void start_watchdog(int seconds, const char *mode) {
  std::thread([seconds, mode] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::fprintf(stderr, "mbview_qt_test %s: watchdog, stopped after %d s\n", mode, seconds);
    std::fflush(stdout);
    std::_Exit(4);
  }).detach();
}

/* the picture of a map view that draws, OpenGL or QRhi; under QRhi
   grabFramebuffer() draws a new frame, a fill with its side effects */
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

/* the synthetic surface: a seamount on a sloping plain, depth negative */
constexpr double kXmin = 10.0, kXmax = 10.2, kYmin = 54.0, kYmax = 54.15;
constexpr int kColumns = 241, kRows = 181;
double surface(double lon, double lat) {
  const double dx = (lon - 10.1) / 0.04;
  const double dy = (lat - 54.075) / 0.03;
  return -1000.0 + 300.0 * std::exp(-(dx * dx + dy * dy)) - 400.0 * (lon - kXmin);
}

int dismissed = 0;
int dismiss(size_t instance) {
  (void)instance;
  dismissed++;
  return MB_SUCCESS;
}

/* open one mbview instance the way mbgrdviz does, with a synthetic or a GMT grid */
bool open_view(bool mode3d, const char *grdfile, size_t *instance, bool utm = false) {
  const int verbose = 0;
  int error = MB_ERROR_NO_ERROR;
  if (mbview_init(verbose, instance, &error) != MB_SUCCESS)
    return false;
  char title[] = "mbview_qt_test";
  mbview_setwindowparms(verbose, *instance, &dismiss, title, 100, 100, 640, 480, 100, 500, 5, 1, &error);

  int grid_projection_mode = MBV_PROJECTION_GEOGRAPHIC;
  char grid_projection_id[MB_PATH_MAXLINE] = "EPSG:4326";
  float nodatavalue = -99999.0f;
  int nxy = kColumns * kRows, n_columns = kColumns, n_rows = kRows;
  double zmin = 0.0, zmax = 0.0, xmin = kXmin, xmax = kXmax, ymin = kYmin, ymax = kYmax;
  double dx = (kXmax - kXmin) / (kColumns - 1), dy = (kYmax - kYmin) / (kRows - 1);
  float *grid = nullptr;
  if (grdfile != nullptr) {
    if (mb_read_gmt_grd(verbose, const_cast<char *>(grdfile), &grid_projection_mode, grid_projection_id, &nodatavalue, &nxy,
                        &n_columns, &n_rows, &zmin, &zmax, &xmin, &xmax, &ymin, &ymax, &dx, &dy, &grid, nullptr, nullptr,
                        &error) != MB_SUCCESS) {
      std::fprintf(stderr, "cannot read %s\n", grdfile);
      return false;
    }
  }
  else {
    grid = static_cast<float *>(std::malloc(sizeof(float) * nxy));
    zmin = 1.0e9;
    zmax = -1.0e9;
    for (int i = 0; i < n_columns; i++)
      for (int j = 0; j < n_rows; j++) {
        const double z = surface(xmin + i * dx, ymin + j * dy);
        grid[i * n_rows + j] = static_cast<float>(z);
        zmin = std::min(zmin, z);
        zmax = std::max(zmax, z);
      }
    if (utm) {
      /* the same values as a grid in UTM coordinates */
      grid_projection_mode = MBV_PROJECTION_PROJECTED;
      std::snprintf(grid_projection_id, sizeof(grid_projection_id), "EPSG:32632");
      xmin = 565000.0;
      ymin = 5983000.0;
      dx = 50.0;
      dy = 90.0;
      xmax = xmin + (n_columns - 1) * dx;
      ymax = ymin + (n_rows - 1) * dy;
    }
  }

  /* display projection as in do_mbgrdviz_openprimary */
  int display_projection_mode = MBV_PROJECTION_GEOGRAPHIC;
  char display_projection_id[MB_PATH_MAXLINE];
  std::snprintf(display_projection_id, sizeof(display_projection_id), "EPSG:4326");
  if (grid_projection_mode == MBV_PROJECTION_PROJECTED) {
    display_projection_mode = grid_projection_mode;
    std::snprintf(display_projection_id, sizeof(display_projection_id), "%s", grid_projection_id);
  }
  else if (ymax > -80.0 && ymin < 84.0 && xmax - xmin <= 20.0 && ymax - ymin <= 20.0) {
    display_projection_mode = MBV_PROJECTION_PROJECTED;
    double lon_origin = 0.5 * (xmin + xmax);
    if (lon_origin > 180.0)
      lon_origin -= 360.0;
    std::snprintf(display_projection_id, sizeof(display_projection_id), "LTM%.5f/%.5f", lon_origin, 0.5 * (ymin + ymax));
  }

  int primary_colortable = MBV_COLORTABLE_HAXBY, primary_colortable_mode = MBV_COLORTABLE_NORMAL;
  int primary_shade_mode = MBV_SHADE_VIEW_SLOPE;
  int slope_colortable = MBV_COLORTABLE_HAXBY, slope_colortable_mode = MBV_COLORTABLE_REVERSED;
  int secondary_colortable = MBV_COLORTABLE_HAXBY, secondary_colortable_mode = MBV_COLORTABLE_NORMAL;
  double illuminate_magnitude = 1.0, illuminate_elevation = 5.0, illuminate_azimuth = 90.0, slope_magnitude = 1.0;
  mb_mbview_defaults(verbose, &primary_colortable, &primary_colortable_mode, &primary_shade_mode, &slope_colortable,
                     &slope_colortable_mode, &secondary_colortable, &secondary_colortable_mode, &illuminate_magnitude,
                     &illuminate_elevation, &illuminate_azimuth, &slope_magnitude);
  const double contour_interval = std::pow(10.0, std::floor(std::log10(zmax - zmin)) - 1.0);
  int status = mbview_setviewcontrols(
      verbose, *instance, mode3d ? MBV_DISPLAY_3D : MBV_DISPLAY_2D, MBV_MOUSE_MOVE, MBV_GRID_VIEW_PRIMARY, false, false, false,
      primary_shade_mode, MBV_SHADE_VIEW_NONE, MBV_SHADE_VIEW_NONE, MBV_VIEW_OFF, MBV_VIEW_OFF, MBV_VIEW_OFF, MBV_VIEW_OFF,
      MBV_VIEW_OFF, MBV_VIEW_OFF, MBV_VIEW_OFF, 1.0, mode3d ? 45.0 : 90.0, 0.0, 90.0, 0.0, illuminate_magnitude,
      illuminate_elevation, illuminate_azimuth, slope_magnitude, 1.0, 0.0, MBV_COLORTABLE_NORMAL, contour_interval,
      display_projection_mode, display_projection_id, &error);
  if (status == MB_SUCCESS)
    status = mbview_setprimarygrid(verbose, *instance, grid_projection_mode, grid_projection_id, nodatavalue, n_columns,
                                   n_rows, zmin, zmax, xmin, xmax, ymin, ymax, dx, dy, grid, &error);
  if (grdfile != nullptr)
    mb_freed(verbose, __FILE__, __LINE__, reinterpret_cast<void **>(&grid), &error);
  else
    std::free(grid);
  if (status == MB_SUCCESS)
    status = mbview_setprimarycolortable(verbose, *instance, primary_colortable, primary_colortable_mode, zmin, zmax, &error);
  if (status == MB_SUCCESS)
    status = mbview_setslopecolortable(verbose, *instance, slope_colortable, slope_colortable_mode, 0.0, 0.5, &error);
  if (status == MB_SUCCESS)
    status = mbview_open(verbose, *instance, &error);
  return status == MB_SUCCESS;
}

QAction *mouse_action(QWidget *window, const QString &text) {
  /* menu items only, not the title actions of the menus */
  for (QAction *action : window->findChildren<QAction *>())
    if (action->text() == text && action->menu() == nullptr)
      return action;
  return nullptr;
}

QRadioButton *mouse_button(QWidget *window, const QString &text) {
  for (QRadioButton *button : window->findChildren<QRadioButton *>())
    if (button->text() == text)
      return button;
  return nullptr;
}

int action_calls = 0;
size_t action_instance = MBV_NO_WINDOW;
void count_action(Widget w, XtPointer client_data, XtPointer call_data) {
  (void)w;
  (void)call_data;
  action_calls++;
  action_instance = reinterpret_cast<size_t>(client_data);
}

void click(QWidget *view, QPointF position) {
  QMouseEvent press(QEvent::MouseButtonPress, position, view->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton,
                    Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, position, view->mapToGlobal(position), Qt::LeftButton, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(view, &release);
}

/* a mouse event of the button, reporting these buttons down */
void mouse(QWidget *view, QEvent::Type type, QPointF position, Qt::MouseButton button, Qt::MouseButtons buttons) {
  QMouseEvent event(type, position, view->mapToGlobal(position), button, buttons, Qt::NoModifier);
  QApplication::sendEvent(view, &event);
}

/* a turn of the mouse wheel by notches, positive away from the user */
void wheel(QWidget *view, QPointF position, double notches, Qt::MouseButtons buttons = Qt::NoButton,
           Qt::ScrollPhase phase = Qt::NoScrollPhase) {
  QWheelEvent event(position, view->mapToGlobal(position), QPoint(),
                    QPoint(0, static_cast<int>(std::lround(120.0 * notches))), buttons, Qt::NoModifier, phase, false);
  QApplication::sendEvent(view, &event);
}

/* The mouse wheel over the map view (mbvq::MapZoom): a notch enlarges the map
   by a quarter about the centre of the view or, with that item of the Mouse
   menu, about the place under the pointer, in 2D and in 3D and in every mouse
   mode, up to its limits; and the pan of the 3D view, which holds a place under
   the pointer. The null backend never plots, so the data are projected here as
   a plot projects them; the view is set back afterwards. */
void test_zoom(size_t instance, QWidget *window) {
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, instance, &data, &error);
  QWidget *view = mbvq::map_view(instance);
  if (data == nullptr || view == nullptr) {
    check(false, "a map to zoom");
    return;
  }
  QAction *to_center = mouse_action(window, QStringLiteral("Wheel: Zoom to Center"));
  QAction *to_pointer = mouse_action(window, QStringLiteral("Wheel: Zoom to Pointer"));
  const auto told = [window](const QString &text) {
    for (const QLabel *label : window->findChildren<QLabel *>())
      if (label->text().startsWith(QStringLiteral("Mouse Mode:")) && label->text().endsWith(text))
        return true;
    return false;
  };
  if (to_center == nullptr || to_pointer == nullptr) {
    check(false, "the Mouse menu has both items of the wheel");
    return;
  }
  const bool center_first = to_center->isChecked() && !to_pointer->isChecked() && told(QStringLiteral("\nWheel: Zoom to center"));
  to_pointer->trigger();
  check(center_first && !to_center->isChecked() && to_pointer->isChecked() && told(QStringLiteral("\nWheel: Zoom to pointer")),
        "the wheel zooms to the centre at first, to the pointer with that item of the Mouse menu, and the label below the mouse "
        "modes says which");
  const double ratio = view->devicePixelRatioF();
  const auto camera = [instance](double projection[16], double modelview[16]) { mbvq_c_camera(instance, projection, modelview); };
  const auto field = [instance](int f) {
    struct mbvq_controls controls;
    mbvq_c_controls(instance, &controls);
    return controls.field[f];
  };
  const auto pixel = [ratio](QPointF p) { return QPoint(static_cast<int>(std::lround(p.x() * ratio)), static_cast<int>(std::lround(p.y() * ratio))); };
  /* the display coordinates of the terrain seen at a pixel, false for none */
  const auto terrain_at = [instance, data](QPoint p, double display[3]) {
    double xgrid, ygrid, zdata, xlon, ylat;
    if (!mbvq_pick_cpu_terrain(instance, p.x(), data->height - 1 - p.y(), &xgrid, &ygrid, &zdata))
      return false;
    mbview_projectgrid2ll(instance, xgrid, ygrid, &xlon, &ylat);
    mbview_projectll2display(instance, xlon, ylat, zdata, &display[0], &display[1], &display[2]);
    return true;
  };
  const auto difference = [](const double a[16], const double b[16]) {
    double largest = 0.0;
    for (int k = 0; k < 16; k++)
      largest = std::max(largest, std::fabs(a[k] - b[k]));
    return largest;
  };

  /* no zoom before the first drawing */
  mbview_qt_test_unproject(instance);
  const double zoom = field(MBVQ_F_ZOOM2D);
  const QPointF at(0.7 * view->width(), 0.3 * view->height());
  wheel(view, at, 1.0);
  check(field(MBVQ_F_ZOOM2D) == zoom, "the wheel does nothing before the first drawing");
  check(mbview_qt_test_project(instance), "the data projected");

  /* ---- 2D: the display place under the pointer */
  const auto place = [&](QPointF p) {
    double projection[16], modelview[16];
    camera(projection, modelview);
    return QPointF((2.0 * (pixel(p).x() + 0.5) / data->width - 1.0) / projection[0] - modelview[12],
                   (1.0 - 2.0 * (pixel(p).y() + 0.5) / data->height) / projection[5] - modelview[13]);
  };
  double projection0[16], modelview0[16], projection[16], modelview[16];
  camera(projection0, modelview0);
  const QPointF before = place(at);
  mbvq_c_set_mouse_mode(instance, MBV_MOUSE_AREA);
  wheel(view, at, 1.0);
  QPointF after = place(at);
  check(std::fabs(field(MBVQ_F_ZOOM2D) / zoom - 1.25) < 1.0e-6 && std::fabs(after.x() - before.x()) < 1.0e-6 &&
            std::fabs(after.y() - before.y()) < 1.0e-6 && std::fabs(before.x()) > 0.1 && std::fabs(before.y()) > 0.1,
        "2D: a notch of the wheel enlarges the map by 1.25 about the place under the pointer, in another mouse mode too");
  mbvq_c_set_mouse_mode(instance, MBV_MOUSE_MOVE);
  for (int k = 0; k < 8; k++)
    wheel(view, at, -0.125);
  camera(projection, modelview);
  check(difference(projection, projection0) < 1.0e-6 && difference(modelview, modelview0) < 1.0e-6,
        "eight small steps back, as of a trackpad, are a notch: the view of before");
#ifndef QT_NO_GESTURES
  {
    QNativeGestureEvent pinch(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(), 2, at, at,
                              view->mapToGlobal(at), 0.25, QPointF());
    QApplication::sendEvent(view, &pinch);
    after = place(at);
    check(std::fabs(field(MBVQ_F_ZOOM2D) / zoom - 1.25) < 1.0e-6 && std::fabs(after.x() - before.x()) < 1.0e-6 &&
              std::fabs(after.y() - before.y()) < 1.0e-6,
          "a pinch that spreads the fingers by a quarter zooms as a notch");
    wheel(view, at, -1.0);
  }
#endif
  const double still = field(MBVQ_F_ZOOM2D);
  wheel(view, at, 1.0, Qt::MiddleButton);
  wheel(view, at, 1.0, Qt::NoButton, Qt::ScrollMomentum);
  QWheelEvent sideways(at, view->mapToGlobal(at), QPoint(), QPoint(120, 0), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false);
  QApplication::sendEvent(view, &sideways);
  check(field(MBVQ_F_ZOOM2D) == still && sideways.isAccepted(),
        "no zoom with a mouse button down, after the fingers left a trackpad, or sideways");
  wheel(view, at, 100.0);
  const double most = field(MBVQ_F_ZOOM2D);
  wheel(view, at, 1.0);
  const double most_again = field(MBVQ_F_ZOOM2D);
  wheel(view, at, -200.0);
  const double least = field(MBVQ_F_ZOOM2D);
  wheel(view, at, -1.0);
  check(std::fabs(most - 10000.0) < 1.0e-2 && most_again == most && std::fabs(least - 0.1) < 1.0e-6 &&
            field(MBVQ_F_ZOOM2D) == least,
        "the zoom ends at " + std::to_string(most) + " and " + std::to_string(least));

  /* a zoom typed in beyond the limit stays until the wheel turns back */
  const auto type2d = [instance](const char *x, const char *y, const char *size) {
    const char *text[MBVQ_FIELDS];
    std::fill(text, text + MBVQ_FIELDS, "0");
    text[MBVQ_F_OFFSET2DX] = x;
    text[MBVQ_F_OFFSET2DY] = y;
    text[MBVQ_F_ZOOM2D] = size;
    const int toggle[MBVQ_TOGGLES] = {};
    mbvq_c_apply(instance, MBVQ_DIALOG_VIEW2D, text, toggle);
  };
  type2d("0.0", "0.0", "50000");
  wheel(view, at, 1.0);
  const double beyond = field(MBVQ_F_ZOOM2D);
  wheel(view, at, -1.0);
  check(beyond == 50000.0 && std::fabs(field(MBVQ_F_ZOOM2D) - 40000.0) < 1.0,
        "a zoom of 50000 set in the 2D Controls dialog stays until the wheel turns back");

  /* the 2D Controls dialog shows the values while it is open */
  auto *map = window->findChild<mbvq::MapWidget *>();
  if (map != nullptr) {
    type2d("0.0", "0.0", "2.0");
    map->dialogs()->show_dialog(MBVQ_DIALOG_VIEW2D);
    wheel(view, at, 1.0);
    const QString size = map->dialogs()->field(MBVQ_F_ZOOM2D)->text(), offset = map->dialogs()->field(MBVQ_F_OFFSET2DX)->text();
    check(size == QStringLiteral("2.5") && offset == QString::asprintf("%g", field(MBVQ_F_OFFSET2DX)) && offset != QStringLiteral("0"),
          "the open 2D Controls dialog shows the new zoom " + size.toStdString() + " and offset " + offset.toStdString());
    for (QDialog *dialog : window->findChildren<QDialog *>())
      dialog->close();
  }
  /* about the centre: the pan stays as it is */
  type2d("0.25", "-0.5", "2.0");
  to_center->trigger();
  wheel(view, at, 1.0);
  check(std::fabs(field(MBVQ_F_ZOOM2D) - 2.5) < 1.0e-6 && field(MBVQ_F_OFFSET2DX) == 0.25 && field(MBVQ_F_OFFSET2DY) == -0.5,
        "2D: zoomed to the centre, the map is enlarged where it is, wherever the pointer is");
  to_pointer->trigger();
  type2d("0.0", "0.0", "1.0");

  /* ---- 3D, the model and the view turned: where a place of the display is
     seen (pixels from the top left) and how far it is from the eye */
  const int display_mode = data->display_mode;
  const double angles[] = {data->modelelevation3d, data->modelazimuth3d, data->viewelevation3d, data->viewazimuth3d};
  data->display_mode = MBV_DISPLAY_3D;
  data->modelelevation3d = 40.0;
  data->modelazimuth3d = 30.0;
  data->viewelevation3d = 80.0;
  data->viewazimuth3d = 10.0;
  const auto seen = [&](const double place3d[3], double *distance) {
    camera(projection, modelview);
    const int viewport[4] = {0, 0, data->width, data->height};
    double x = 0.0, y = 0.0, z = 0.0;
    mbv_camera_project(modelview, projection, viewport, place3d[0], place3d[1], place3d[2], &x, &y, &z);
    *distance = -(modelview[2] * place3d[0] + modelview[6] * place3d[1] + modelview[10] * place3d[2] + modelview[14]);
    return QPointF(x, data->height - y);
  };
  const QPointF on(0.4 * view->width(), 0.7 * view->height());
  double terrain[3] = {}, distance0 = 0.0, distance1 = 0.0;
  bool found = terrain_at(pixel(on), terrain);
  const QPointF seen0 = seen(terrain, &distance0);
  camera(projection0, modelview0);
  wheel(view, on, 1.0);
  const QPointF seen1 = seen(terrain, &distance1);
  check(found && std::fabs(distance0 / distance1 - 1.25) < 1.0e-3 && std::hypot(seen1.x() - seen0.x(), seen1.y() - seen0.y()) < 1.0,
        "3D: a notch brings the terrain under the pointer 1.25 times nearer (from " + std::to_string(distance0) + " to " +
            std::to_string(distance1) + ") and leaves it there (moved by " +
            std::to_string(std::hypot(seen1.x() - seen0.x(), seen1.y() - seen0.y())) + " pixels)");
  for (int k = 0; k < 4; k++)
    wheel(view, on, 1.0);
  for (int k = 0; k < 5; k++)
    wheel(view, on, -1.0);
  camera(projection, modelview);
  check(difference(modelview, modelview0) < 1.0e-5, "five notches back and forth give the view of before");
  for (int k = 0; k < 60; k++)
    wheel(view, on, 1.0);
  seen(terrain, &distance1);
  camera(projection0, modelview0);
  wheel(view, on, 1.0);
  camera(projection, modelview);
  check(std::fabs(distance1 - 0.06) < 0.005 && difference(modelview, modelview0) == 0.0,
        "the zoom ends before the terrain passes the eye (distance " + std::to_string(distance1) + ")");
  for (int k = 0; k < 80; k++)
    wheel(view, on, -1.0);
  const double farthest = 10.0 * 8.64 * data->height / data->width;
  seen(terrain, &distance1);
  check(std::fabs(distance1 / farthest - 1.0) < 1.0e-2, "and at a distance of " + std::to_string(distance1));

  /* about the centre: what is seen there comes nearer and stays there */
  const auto turn = [&](double viewelevation, double viewazimuth) {
    spin(300);
    mbvq_c_resetview(instance);
    data->display_mode = MBV_DISPLAY_3D;
    data->modelelevation3d = 40.0;
    data->modelazimuth3d = 30.0;
    data->viewelevation3d = viewelevation;
    data->viewazimuth3d = viewazimuth;
  };
  turn(80.0, 10.0);
  to_center->trigger();
  const bool middle = terrain_at(QPoint(data->width / 2, data->height / 2), terrain);
  const QPointF center0 = seen(terrain, &distance0);
  wheel(view, on, 1.0);
  const QPointF center1 = seen(terrain, &distance1);
  check(middle && std::fabs(distance0 / distance1 - 1.25) < 1.0e-3 && std::hypot(center1.x() - center0.x(), center1.y() - center0.y()) < 1.0,
        "3D: zoomed to the centre, the terrain there comes 1.25 times nearer and stays there (moved by " +
            std::to_string(std::hypot(center1.x() - center0.x(), center1.y() - center0.y())) + " pixels)");
  to_pointer->trigger();

  /* ---- the pan of the 3D view: the place the middle button was pressed on
     follows the pointer, in a new view and zoomed in, however the view is
     turned; the most it was off it, in pixels, and how far it is from the eye */
  const auto pan = [&](QPointF from, QPointF to, double *before_pan, double *after_pan) {
    double held[3] = {}, off = 0.0;
    if (!terrain_at(pixel(from), held))
      return 1.0e9;
    const QPointF start = seen(held, before_pan);
    mouse(view, QEvent::MouseButtonPress, from, Qt::MiddleButton, Qt::MiddleButton);
    for (int k = 1; k <= 5; k++) {
      const QPointF now = from + (to - from) * (k / 5.0);
      mouse(view, QEvent::MouseMove, now, Qt::NoButton, Qt::MiddleButton);
      const QPoint way = pixel(now) - pixel(from);
      const QPointF moved = seen(held, after_pan) - start;
      off = std::max(off, std::hypot(moved.x() - way.x(), moved.y() - way.y()));
    }
    mouse(view, QEvent::MouseButtonRelease, to, Qt::MiddleButton, Qt::NoButton);
    return off;
  };
  const QPointF away(0.25 * view->width(), 0.45 * view->height());
  std::string distances;
  double most_off = 0.0, change = 0.0;
  for (const double azimuth : {0.0, 10.0})
    for (const int notches : {0, 5, 10}) {
      turn(azimuth == 0.0 ? 90.0 : 80.0, azimuth);
      for (int k = 0; k < notches; k++)
        wheel(view, on, 1.0);
      const double zoom3d = field(MBVQ_F_MODEL_3DZOOM);
      most_off = std::max(most_off, pan(on, away, &distance0, &distance1));
      change = std::max(change, std::fabs(distance1 / distance0 - 1.0));
      if (azimuth == 0.0)
        change = std::max(change, std::fabs(field(MBVQ_F_MODEL_3DZOOM) - zoom3d));
      distances += (distances.empty() ? "" : ", ") + std::to_string(distance0);
    }
  check(most_off < 0.5 && change < 1.0e-4,
        "3D: a pan holds the terrain under the pointer (at most " + std::to_string(most_off) + " pixels off) at its distance (" +
            distances + ")");
  /* beside the terrain it follows the pointer about as fast; and the wheel,
     the pan and the drag that zooms leave each other alone */
  turn(90.0, 0.0);
  const QPointF beside(3.0, view->height() - 3.0);
  double none[3];
  const bool background = !terrain_at(pixel(beside), none);
  found &= terrain_at(pixel(on), terrain);
  const QPointF beside0 = seen(terrain, &distance0);
  mouse(view, QEvent::MouseButtonPress, beside, Qt::MiddleButton, Qt::MiddleButton);
  mouse(view, QEvent::MouseMove, beside + QPointF(60.0, -40.0), Qt::NoButton, Qt::MiddleButton);
  mouse(view, QEvent::MouseButtonRelease, beside + QPointF(60.0, -40.0), Qt::MiddleButton, Qt::NoButton);
  const QPointF way = (seen(terrain, &distance1) - beside0) / ratio;
  check(background && found && way.x() > 30.0 && way.x() < 120.0 && way.y() < -20.0 && way.y() > -80.0,
        "beside the terrain a pan by 60 and -40 pixels moves it by " + std::to_string(way.x()) + " and " + std::to_string(way.y()));
  const double zoom_before = field(MBVQ_F_MODEL_3DZOOM), x_before = field(MBVQ_F_OFFSET3DX);
  mouse(view, QEvent::MouseButtonPress, on, Qt::RightButton, Qt::RightButton);
  mouse(view, QEvent::MouseMove, on - QPointF(30.0, 0.1 * view->height()), Qt::NoButton, Qt::RightButton);
  mouse(view, QEvent::MouseButtonRelease, on - QPointF(30.0, 0.1 * view->height()), Qt::RightButton, Qt::NoButton);
  check(field(MBVQ_F_MODEL_3DZOOM) > zoom_before && field(MBVQ_F_OFFSET3DX) == x_before, "the drag that zooms still does, and pans nothing");

  /* where the pixel shows no terrain a step is in proportion to the distances
     of the terrain in view */
  turn(90.0, 0.0);
  double nearest = 1.0e9, farthest_node = 0.0;
  camera(projection0, modelview0);
  for (int k = 0; k < data->primary_nxy; k++) {
    const double d = -(modelview0[2] * data->primary_x[k] + modelview0[6] * data->primary_y[k] +
                       modelview0[10] * data->primary_z[k] + modelview0[14]);
    nearest = std::min(nearest, d);
    farthest_node = std::max(farthest_node, d);
  }
  wheel(view, beside, 1.0);
  camera(projection, modelview);
  const double step = 5.0 * (modelview[14] - modelview0[14]);
  check(background && nearest > 1.0 && step > nearest && step < farthest_node,
        "beside the terrain a notch is that of a place at a distance of " + std::to_string(step) + ", between the nearest (" +
            std::to_string(nearest) + ") and the farthest terrain (" + std::to_string(farthest_node) + ")");

  spin(300);
  mbvq_c_resetview(instance);
  data->display_mode = display_mode;
  data->modelelevation3d = angles[0];
  data->modelazimuth3d = angles[1];
  data->viewelevation3d = angles[2];
  data->viewazimuth3d = angles[3];
  mbview_qt_test_unproject(instance);
  to_center->trigger();
}

/* The axes and north arrow over the map view (mbvq_axes.h): the View menu
   item, off by default in the library (the programs turn the axes on), the
   directions the core gives them for known camera angles and, in a UTM
   display off its central meridian, against the grid convergence, and where
   the view draws their arrows, in its lower left corner also when it grows.
   The null backend never plots, so the data are projected here as a plot
   projects them; the display projection, the display mode, the angles and
   the menu item are set back afterwards. */
void test_axes(size_t instance, QWidget *window) {
  constexpr double kPi = 3.14159265358979323846;
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, instance, &data, &error);
  auto *map = window->findChild<mbvq::MapWidget *>();
  QWidget *view = map != nullptr ? map->map_view() : nullptr;
  mbvq::AxesPainter *painter = view != nullptr ? mbvq::view_axes(view) : nullptr;
  QAction *item = mouse_action(window, QStringLiteral("Axes and North Arrow"));
  check(data != nullptr && painter != nullptr && item != nullptr && item->isCheckable() && !item->isChecked() &&
            !painter->shown() && !mbvq::axes_default(),
        "the map view has axes, not shown by default, with Axes and North Arrow unchecked in View");
  if (data == nullptr || painter == nullptr || item == nullptr)
    return;
  item->trigger();
  check(item->isChecked() && painter->shown(), "Axes and North Arrow shows them");

  struct mbvq_axes axes;
  mbview_qt_test_unproject(instance);
  check(!mbvq_c_map_axes(instance, &axes), "no axes while the data are not projected");

  /* set back at the end */
  const int display_mode = data->display_mode;
  const int projection_mode = data->display_projection_mode;
  const std::string projection_id = data->display_projection_id;
  const double model_elevation = data->modelelevation3d, model_azimuth = data->modelazimuth3d;
  const double view_elevation = data->viewelevation3d, view_azimuth = data->viewazimuth3d;

  const auto project = [instance, data](int mode, const char *id) {
    data->display_projection_mode = mode;
    std::snprintf(data->display_projection_id, sizeof(data->display_projection_id), "%s", id);
    return mbview_qt_test_project(instance);
  };
  const auto turn = [instance, data, &axes](int mode, double elevation, double azimuth) {
    data->display_mode = mode;
    data->modelelevation3d = elevation;
    data->modelazimuth3d = azimuth;
    data->viewelevation3d = 90.0;
    data->viewazimuth3d = 0.0;
    return mbvq_c_map_axes(instance, &axes);
  };
  const auto near = [](const double v[3], double x, double y, double z, double tolerance) {
    return std::fabs(v[0] - x) <= tolerance && std::fabs(v[1] - y) <= tolerance && std::fabs(v[2] - z) <= tolerance;
  };
  const auto square = [&axes]() { return std::fabs(axes.across - 1.0) < 1.0e-5 && std::fabs(axes.upward - 1.0) < 1.0e-5; };
  /* the view's picture under the axes, and its pixel at logical dx, dy from
     the centre */
  const char *save = std::getenv("MBVIEW_QT_TEST_AXES");
  const auto picture = [view, save](const char *name) {
    const QImage image = mbvq_test::axes_corner(view->grab().toImage());
    if (save != nullptr)
      image.save(QString::fromLocal8Bit(save) + QStringLiteral("/") + QString::fromLatin1(name));
    return image;
  };
  const auto pixel = [](const QImage &image, double dx, double dy) {
    const double ratio = image.devicePixelRatio();
    return image.pixel(static_cast<int>(std::lround(0.5 * image.width() + dx * ratio)),
                       static_cast<int>(std::lround(0.5 * image.height() + dy * ratio)));
  };
  /* red (0), green (1) or blue (2) well above the other two, opaque */
  const auto colour = [](QRgb p, int channel) {
    const int c[3] = {qRed(p), qGreen(p), qBlue(p)};
    return qAlpha(p) > 200 && c[channel] > c[(channel + 1) % 3] + 40 && c[channel] > c[(channel + 2) % 3] + 40;
  };

  /* a geographic display: east, north and up are the display's axes */
  check(project(MBV_PROJECTION_GEOGRAPHIC, "EPSG:4326"), "the data projected in a geographic display");
  check(turn(MBV_DISPLAY_2D, 90.0, 0.0) && !axes.display_3d && near(axes.north, 0.0, 1.0, 0.0, 1.0e-9) &&
            near(axes.east, 1.0, 0.0, 0.0, 1.0e-9) && square(),
        "2D, geographic: north up the view, east to the right");
  check(turn(MBV_DISPLAY_3D, 90.0, 0.0) && axes.display_3d && near(axes.east, 1.0, 0.0, 0.0, 1.0e-9) &&
            near(axes.north, 0.0, 1.0, 0.0, 1.0e-9) && near(axes.up, 0.0, 0.0, 1.0, 1.0e-9) && square(),
        "3D seen from above: X (east) to the right, Y (north) up the view, Z (up) towards the viewer");
  {
    const QImage image = picture("axes_above.png");
    check(colour(pixel(image, 18.0, 0.0), 0) && colour(pixel(image, 0.0, -18.0), 1) &&
              colour(pixel(image, 0.0, 0.0), 2),
          "the view draws X red to the right, Y green upwards and Z blue at the centre of its lower left corner");
    const QSize window_size = window->size();
    const int view_height = view->height();
    window->resize(window_size + QSize(40, 30));
    QCoreApplication::processEvents();
    const bool grown = view->height() > view_height;
    const QImage moved = picture("axes_above_grown.png");
    check(grown && colour(pixel(moved, 18.0, 0.0), 0) && colour(pixel(moved, 0.0, -18.0), 1) &&
              colour(pixel(moved, 0.0, 0.0), 2),
          "and there also when the view grows");
    window->resize(window_size);
    QCoreApplication::processEvents();
    item->trigger();
    const QImage hidden = picture("axes_hidden.png");
    check(!item->isChecked() && !painter->shown() && !colour(pixel(hidden, 18.0, 0.0), 0) &&
              !colour(pixel(hidden, 0.0, 0.0), 2),
          "Axes and North Arrow hides them");
    item->trigger();
    check(item->isChecked() && colour(pixel(picture("axes_shown.png"), 0.0, 0.0), 2), "and shows them again");
  }
  check(turn(MBV_DISPLAY_3D, 90.0, 90.0) && near(axes.east, 0.0, 1.0, 0.0, 1.0e-9) &&
            near(axes.north, -1.0, 0.0, 0.0, 1.0e-9) && near(axes.up, 0.0, 0.0, 1.0, 1.0e-9),
        "a model azimuth of 90 degrees turns east up the view and north to the left");
  {
    const QImage image = picture("axes_azimuth90.png");
    check(colour(pixel(image, 0.0, -18.0), 0) && colour(pixel(image, -18.0, 0.0), 1),
          "and the view draws X upwards and Y to the left");
  }
  /* each arrow is as long on the screen as a step along its axis
     (mbvq_axes.h), as the 3D soundings view draws the edges of its box:
     east, north and up tilted 35 degrees towards the viewer (seen from above
     the north-east), in a picture stretched to half its height as the 3D
     soundings view stretches the soundings; each measured from the ball
     along its direction on the screen to its tip, against the length of a
     step of one arrow (36 logical pixels) on the screen */
  {
    struct mbvq_axes oblique = {};
    const double h = std::sqrt(0.5), l = std::sqrt(1.0 / 6.0), t = std::sqrt(1.0 / 3.0);
    const double east[3] = {-h, -l, t}, north[3] = {h, -l, t}, up[3] = {0.0, 2.0 * l, t};
    for (int r = 0; r < 3; r++) {
      oblique.east[r] = east[r];
      oblique.north[r] = north[r];
      oblique.up[r] = up[r];
    }
    oblique.across = 1.0;
    oblique.upward = 0.5;
    oblique.display_3d = true;
    const double ratio = 2.0;
    const QImage image = mbvq::axes_picture(&oblique, QSize(208, 208), ratio).convertToFormat(QImage::Format_ARGB32);
    const auto reach = [&image, &oblique, &colour, ratio](const double v[3], int channel) {
      const double dx = oblique.across * v[0], dy = -oblique.upward * v[1];
      const double length = std::hypot(dx, dy);
      double reached = 0.0;
      for (double d = 6.0; d < 50.0; d += 0.25) {
        const QRgb p = image.pixel(static_cast<int>(std::lround(0.5 * image.width() + ratio * d * dx / length)),
                                   static_cast<int>(std::lround(0.5 * image.height() + ratio * d * dy / length)));
        if (!colour(p, channel))
          break;
        reached = d;
      }
      return reached;
    };
    const auto step = [&oblique](const double v[3]) {
      return 36.0 * std::hypot(oblique.across * v[0], oblique.upward * v[1]);
    };
    const double x = reach(east, 0), y = reach(north, 1), z = reach(up, 2);
    const double step_x = step(east), step_y = step(north), step_z = step(up);
    check(std::fabs(x - step_x) < 1.5 && std::fabs(y - step_y) < 1.5 && std::fabs(z - step_z) < 1.5,
          "each arrow as long as a step along its axis, tilted 35 degrees towards the viewer in a picture "
          "stretched to half its height: X " +
              std::to_string(x) + " (step " + std::to_string(step_x) + "), Y " + std::to_string(y) + " (step " +
              std::to_string(step_y) + "), Z " + std::to_string(z) + " (step " + std::to_string(step_z) +
              ") logical pixels");
  }
  /* and two arrows on one line of the screen have their letters side by
     side: looking due north from 45 degrees above, Y (away from the viewer)
     and Z (towards it, the nearer, its letter to the right) both point up,
     their tips 25.5 logical pixels above the centre; the middles of the
     green and blue letters' pixels more than 30 logical pixels above it */
  {
    struct mbvq_axes due_north = {};
    const double h = std::sqrt(0.5);
    const double east[3] = {1.0, 0.0, 0.0}, north[3] = {0.0, h, -h}, up[3] = {0.0, h, h};
    for (int r = 0; r < 3; r++) {
      due_north.east[r] = east[r];
      due_north.north[r] = north[r];
      due_north.up[r] = up[r];
    }
    due_north.across = 1.0;
    due_north.upward = 1.0;
    due_north.display_3d = true;
    const double ratio = 2.0;
    const QImage image = mbvq::axes_picture(&due_north, QSize(208, 208), ratio).convertToFormat(QImage::Format_ARGB32);
    double sum[2] = {0.0, 0.0};
    int count[2] = {0, 0};
    for (int row = 0; row < image.height() / 2 - static_cast<int>(30.0 * ratio); row++)
      for (int column = 0; column < image.width(); column++)
        for (int k = 0; k < 2; k++)
          if (colour(image.pixel(column, row), k + 1)) {
            sum[k] += column / ratio;
            count[k]++;
          }
    const double green = count[0] > 0 ? sum[0] / count[0] : 0.0, blue = count[1] > 0 ? sum[1] / count[1] : 0.0;
    check(count[0] > 10 && count[1] > 10 && blue - green > 8.0,
          "Y and Z on one line of the screen (looking due north): their letters side by side, Y at " +
              std::to_string(green) + " and Z at " + std::to_string(blue) + " logical pixels from the left (" +
              std::to_string(count[0]) + " and " + std::to_string(count[1]) + " pixels)");
  }
  /* a 2D north arrow seen nearly end on, as near the edge of a globe where
     north points mostly away from the viewer, turns faster: its picture is
     made again after a smaller change (mbvq::axes_still()) */
  {
    struct mbvq_axes flat = {}, limb = {};
    flat.across = flat.upward = limb.across = limb.upward = 1.0;
    flat.north[1] = 1.0;
    limb.north[1] = 0.05;
    limb.north[2] = -std::sqrt(1.0 - 0.05 * 0.05);
    const double still_flat = mbvq::axes_still(flat, 2.0), still_limb = mbvq::axes_still(limb, 2.0);
    check(still_limb > 0.0 && still_limb < 0.06 * still_flat,
          "a 2D north arrow seen nearly end on is made again after a smaller change: " + std::to_string(still_limb) +
              " against " + std::to_string(still_flat) + " for north in the screen's plane");
  }
  check(turn(MBV_DISPLAY_3D, 0.0, 0.0) && near(axes.east, 1.0, 0.0, 0.0, 1.0e-9) &&
            near(axes.north, 0.0, 0.0, -1.0, 1.0e-9) && near(axes.up, 0.0, 1.0, 0.0, 1.0e-9),
        "a model elevation of 0 degrees shows the map edge on: north away from the viewer, up up the view");
  {
    const QImage image = picture("axes_elevation0.png");
    check(colour(pixel(image, 18.0, 0.0), 0) && colour(pixel(image, 0.0, -18.0), 2),
          "and the view draws X to the right and Z upwards");
  }
  /* elevation 30, azimuth 30: turned by 30 degrees about up, then tilted by
     60 degrees about the view's horizontal */
  const double c30 = std::sqrt(3.0) / 2.0;
  check(turn(MBV_DISPLAY_3D, 30.0, 30.0) && near(axes.east, c30, 0.25, -0.5 * c30, 1.0e-6) &&
            near(axes.north, -0.5, 0.5 * c30, -0.75, 1.0e-6) && near(axes.up, 0.0, c30, 0.5, 1.0e-6),
        "elevation and azimuth 30 degrees: east to the right and away, north to the left and away, up towards the "
        "viewer");
  {
    const QImage image = picture("axes_oblique.png");
    check(colour(pixel(image, 26.0 * c30, -6.5), 0) && colour(pixel(image, 0.0, -26.0 * c30), 2),
          "and the view draws X red to the right and Z blue upwards");
  }

  /* UTM zone 32 (central meridian 9 E): at the grid's centre, 10.1 E
     54.075 N, true north lies west of grid north by the convergence
     atan(tan(1.1 degrees) sin(54.075 degrees)), 0.891 degree */
  check(project(MBV_PROJECTION_PROJECTED, "UTM32N"), "the data projected in UTM zone 32");
  const double convergence = std::atan(std::tan(1.1 * kPi / 180.0) * std::sin(54.075 * kPi / 180.0));
  const bool utm = turn(MBV_DISPLAY_2D, 90.0, 0.0);
  check(utm && std::fabs(axes.north[0] + std::sin(convergence)) < 1.0e-4 &&
            std::fabs(axes.north[1] - std::cos(convergence)) < 1.0e-4 &&
            std::fabs(axes.east[1] - std::sin(convergence)) < 1.0e-4 && square(),
        "2D, UTM: north leans west by " + std::to_string(std::atan2(-axes.north[0], axes.north[1]) * 180.0 / kPi) +
            " degrees, the grid convergence " + std::to_string(convergence * 180.0 / kPi));
  {
    const QImage image = picture("north_utm.png");
    const QRgb dark = pixel(image, -3.0, 3.0), light = pixel(image, 3.0, 3.0);
    check(qAlpha(dark) > 200 && qRed(dark) < 90 && qGreen(dark) < 90 && qBlue(dark) < 90 && qAlpha(light) > 200 &&
              qRed(light) > 200 && qGreen(light) > 200 && qBlue(light) > 200,
          "the view draws the north arrow, its left half dark and its right half light");
  }

  /* a spheroid display around the grid's centre: seen from above, up
     towards the viewer, and east, north and up a right-handed frame */
  check(project(MBV_PROJECTION_SPHEROID, "EPSG:4326"), "the data projected in a spheroid display");
  const bool spheroid = turn(MBV_DISPLAY_3D, 90.0, 0.0);
  const double up_from_frame[3] = {axes.east[1] * axes.north[2] - axes.east[2] * axes.north[1],
                                   axes.east[2] * axes.north[0] - axes.east[0] * axes.north[2],
                                   axes.east[0] * axes.north[1] - axes.east[1] * axes.north[0]};
  check(spheroid && near(axes.up, 0.0, 0.0, 1.0, 1.0e-3) &&
            near(up_from_frame, axes.up[0], axes.up[1], axes.up[2], 1.0e-6),
        "3D on the spheroid: up towards the viewer seen from above, east x north = up");

  data->display_mode = display_mode;
  data->modelelevation3d = model_elevation;
  data->modelazimuth3d = model_azimuth;
  data->viewelevation3d = view_elevation;
  data->viewazimuth3d = view_azimuth;
  check(project(projection_mode, projection_id.c_str()), "the data projected again in the display of before");
  mbview_qt_test_unproject(instance);
  item->trigger();
  check(!item->isChecked() && !painter->shown(), "the axes hidden again");
}

/* an item of View > Color Scale */
QAction *scale_action(QWidget *window, const char *text) {
  for (QAction *action : window->findChildren<QAction *>())
    if (action->menu() != nullptr && action->text() == QStringLiteral("Color Scale"))
      for (QAction *item : action->menu()->actions()) {
        if (item->text() == QLatin1String(text))
          return item;
        if (item->menu() != nullptr)
          for (QAction *size : item->menu()->actions())
            if (size->text() == QLatin1String(text))
              return size;
      }
  return nullptr;
}

/* where a map's view of pixels in size shows its colour scale */
QRect scale_place(size_t instance, QSize pixels, double ratio, const mbvq::ScalePlace &place, bool axes) {
  struct mbvq_scale scale;
  if (!mbvq_c_scale(instance, &scale))
    return QRect();
  return mbvq::scale_rect(pixels, mbvq::scale_picture(scale, pixels, ratio, place).size(), ratio, place, axes);
}

/* the step of a colour scale that a value lies in */
int scale_step(const struct mbvq_scale &scale, double value) {
  int k = 0;
  while (k < MBVQ_SCALE_STEPS - 1 && value > scale.value[k + 1])
    k++;
  return k;
}

/* The colour scale over the map view (mbvq_scale.h): its items in the View
   menu, not shown by default in the library; its colours against those the core
   gives the nodes, for every colour table in both directions, with and without
   histogram equalization, on land and at sea and for the slope; the values
   beside it; its sizes; and its picture in the view, upright and lying in every
   corner, made again only when it changes. */
void test_scale(size_t instance, QWidget *window) {
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, instance, &data, &error);
  QWidget *view = mbvq::map_view(instance);
  mbvq::ScalePainter *painter = view != nullptr ? mbvq::view_scale(view) : nullptr;
  QAction *item = scale_action(window, "Show");
  QAction *upright = scale_action(window, "Vertical"), *lying = scale_action(window, "Horizontal");
  QAction *right = scale_action(window, "Upper Right"), *whole = scale_action(window, "100%");
  check(data != nullptr && painter != nullptr && item != nullptr && item->isCheckable() && !item->isChecked() &&
            !painter->shown() && !mbvq::map_settings().scale_shown && mbvq::view_scale(window) == nullptr && upright != nullptr &&
            lying != nullptr && right != nullptr && whole != nullptr && scale_action(window, "50%") != nullptr &&
            scale_action(window, "200%") != nullptr && upright->isChecked() && right->isChecked() && whole->isChecked(),
        "the map view has a colour scale, not shown by default, and View > Color Scale to show, place and size it: upright at the "
        "upper right with 100% at first");
  if (data == nullptr || painter == nullptr || item == nullptr || upright == nullptr || lying == nullptr || right == nullptr ||
      whole == nullptr)
    return;

  /* ---- the colours against the nodes': the grid moved up to lie about sea
     level, without shading */
  const std::vector<float> values(data->primary_data, data->primary_data + data->primary_nxy);
  const int grid_mode = data->grid_mode, shade = data->primary_shade_mode, slope_shade = data->slope_shade_mode;
  const int table = data->primary_colortable, table_mode = data->primary_colortable_mode;
  const int slope_table = data->slope_colortable, slope_table_mode = data->slope_colortable_mode;
  const double lowest = data->primary_colortable_min, highest = data->primary_colortable_max;
  const double slope_highest = data->slope_colortable_max;
  double low = 1.0e9, high = -1.0e9;
  for (int k = 0; k < data->primary_nxy; k++) {
    data->primary_data[k] += 900.0f;
    low = std::min(low, static_cast<double>(data->primary_data[k]));
    high = std::max(high, static_cast<double>(data->primary_data[k]));
  }
  mbvq_c_view(instance, MBVQ_VIEW_SHADE_NONE, true);
  const auto prepare = [&]() {
    mbview_qt_test_uncolor(instance);
    return mbview_prepare_nodes(0, instance, 0, data->primary_n_columns - 1, 0, data->primary_n_rows - 1, 1, &error) == MB_SUCCESS;
  };
  struct mbvq_scale scale;
  int checked = 0, wrong = 0, uneven = 0;
  bool ends = true, labels = true;
  double worst = 0.0;
  std::string failed;
  for (const int mode : {MBV_GRID_VIEW_PRIMARY, MBV_GRID_VIEW_PRIMARYSLOPE})
    for (int histogram = 0; histogram < 2; histogram++)
      for (int colors = MBV_COLORTABLE_HAXBY; colors <= MBV_COLORTABLE_SEALEVEL2; colors++)
        for (const int direction : {MBV_COLORTABLE_NORMAL, MBV_COLORTABLE_REVERSED}) {
          data->grid_mode = mode;
          data->primary_colortable = data->slope_colortable = colors;
          data->primary_colortable_mode = data->slope_colortable_mode = direction;
          data->primary_histogram = data->primaryslope_histogram = histogram != 0;
          data->primary_colortable_min = low;
          data->primary_colortable_max = high;
          data->slope_colortable_max = 0.05;
          mbview_qt_test_unequalize(instance);
          /* no scale of an equalization that is not made */
          const bool early = mbvq_c_scale(instance, &scale);
          const bool ready = prepare() && mbvq_c_scale(instance, &scale);
          ends = ends && ready && early == (histogram == 0) && scale.equalized == (histogram != 0) &&
                 scale.value[0] == (mode == MBV_GRID_VIEW_PRIMARY ? low : 0.0) &&
                 scale.value[MBVQ_SCALE_STEPS] == (mode == MBV_GRID_VIEW_PRIMARY ? high : 0.05) &&
                 std::is_sorted(std::begin(scale.value), std::end(scale.value));
          labels = labels && std::string(scale.label) == (mode == MBV_GRID_VIEW_PRIMARY ? "Topography (m)" : "Slope (m/m)");
          int bad = 0, lower_half = 0, within = 0;
          for (int k = 0; k < data->primary_nxy; k++) {
            const double value = mode == MBV_GRID_VIEW_PRIMARY ? data->primary_data[k]
                                                               : std::hypot(data->primary_dzdx[k], data->primary_dzdy[k]);
            const unsigned char *expected = nullptr;
            if (value > scale.value[0] && value < scale.value[MBVQ_SCALE_STEPS]) {
              const int step = scale_step(scale, value);
              expected = scale.color[step];
              within++;
              lower_half += step < MBVQ_SCALE_STEPS / 2;
            }
            else if (value > scale.value[MBVQ_SCALE_STEPS] && scale.above)
              expected = scale.above_color;
            if (expected == nullptr)
              continue;
            checked++;
            const auto differ = [data, k](const unsigned char color[3]) {
              return std::max({std::fabs(255.0 * data->primary_r[k] - color[0]), std::fabs(255.0 * data->primary_g[k] - color[1]),
                               std::fabs(255.0 * data->primary_b[k] - color[2])});
            };
            double difference = differ(expected);
            /* the tables that change at sea level do so within a step */
            const int step = scale_step(scale, value);
            if (colors >= MBV_COLORTABLE_SEALEVEL1 && scale.value[step] < 0.0 && scale.value[step + 1] > 0.0)
              difference = std::min({difference, differ(scale.color[step - 1]), differ(scale.color[step + 1])});
            worst = std::max(worst, difference);
            bad += difference > 8.0;
          }
          /* with equalization half of the values lie below the middle of the
             bar (the tables that change at sea level equalize land and sea
             each on their own) */
          if (histogram && colors < MBV_COLORTABLE_SEALEVEL1 && std::abs(2 * lower_half - within) > within / 10)
            uneven++;
          if (bad > 0 && failed.empty())
            failed = " (grid mode " + std::to_string(mode) + ", table " + std::to_string(colors) + ", direction " +
                     std::to_string(direction) + ", equalization " + std::to_string(histogram) + ": " + std::to_string(bad) + " nodes)";
          wrong += bad;
        }
  check(ends && labels, "the scale goes from the lower to the upper end of the colour range, rising, with the grid's name; "
                        "none before the equalization is made");
  check(checked > 1000000 && wrong == 0,
        "the scale's colours are those of the nodes: " + std::to_string(checked) + " colours of 56 settings, at most " +
            std::to_string(worst) + " of 255 off" + failed);
  check(uneven == 0, "with equalization half of the values lie below the middle of the scale");
  check(scale.above == false && [&] {
    /* slopes beyond the range are blue or red with the other tables */
    data->slope_colortable = MBV_COLORTABLE_HAXBY;
    data->slope_colortable_mode = MBV_COLORTABLE_NORMAL;
    prepare();
    const bool blue = mbvq_c_scale(instance, &scale) && scale.above && !scale.below && scale.above_color[0] == 0 &&
                      scale.above_color[1] == 0 && scale.above_color[2] == 255;
    data->slope_colortable_mode = MBV_COLORTABLE_REVERSED;
    prepare();
    return blue && mbvq_c_scale(instance, &scale) && scale.above && !scale.below && scale.above_color[0] == 255 &&
           scale.above_color[1] == 0 && scale.above_color[2] == 0;
  }(), "slopes steeper than the range have their own colour at the scale's end where the map gives them one");
  data->grid_mode = MBV_GRID_VIEW_PRIMARY;
  data->primary_histogram = data->primaryslope_histogram = false;
  data->primary_colortable_max = data->primary_colortable_min;
  check(!mbvq_c_scale(instance, &scale), "no scale of an empty colour range");

  /* everything as before */
  std::copy(values.begin(), values.end(), data->primary_data);
  data->grid_mode = grid_mode;
  data->primary_colortable = table;
  data->primary_colortable_mode = table_mode;
  data->slope_colortable = slope_table;
  data->slope_colortable_mode = slope_table_mode;
  data->primary_colortable_min = lowest;
  data->primary_colortable_max = highest;
  data->slope_colortable_max = slope_highest;
  mbview_qt_test_unequalize(instance);

  /* ---- the values beside the bar */
  const auto range = [](double from, double to, bool equalized) {
    struct mbvq_scale made = {};
    made.equalized = equalized;
    /* equalized: most values near the lower end */
    for (int i = 0; i <= MBVQ_SCALE_STEPS; i++) {
      const double at = static_cast<double>(i) / MBVQ_SCALE_STEPS;
      made.value[i] = i == MBVQ_SCALE_STEPS ? to : from + (to - from) * (equalized ? std::pow(at, 6.0) : at);
    }
    return made;
  };
  const auto texts = [&range](double from, double to, bool equalized) {
    const struct mbvq_scale made = range(from, to, equalized);
    mbvq::ScaleLayout layout;
    std::string all;
    if (!mbvq::scale_layout(made, QSizeF(800.0, 600.0), mbvq::ScalePlace(), &layout))
      return std::string("no room");
    double last = 0.0;
    for (size_t i = 0; i < layout.ticks.size(); i++) {
      const mbvq::ScaleTick &tick = layout.ticks[i];
      if (i > 1 && (tick.place - last) * layout.bar.height() < 12.0)
        all += "(too near)";
      last = i > 1 ? tick.place : 0.0;
      all += (all.empty() ? "" : " ") + tick.text.toStdString();
      /* the place is that of the value written */
      if (i > 1 && std::fabs(made.value[static_cast<int>(std::lround(tick.place * MBVQ_SCALE_STEPS))] - tick.text.toDouble()) >
                       0.02 * (to - from))
        all += "(misplaced)";
    }
    return all;
  };
  /* round values near an end have no room, whatever the font: -5000 and -0.03 */
  const std::string deep = texts(-5040.25, -1360.97, false), slope = texts(0.0, 0.5, false), sea = texts(-35.0, 120.0, false),
                    small = texts(-0.0312, 0.0148, false), even = texts(-5240.25, -1360.97, true);
  check(deep == "-5040 -1361 -4000 -3000 -2000" && slope == "0 0.5 0.1 0.2 0.3 0.4" && sea == "-35 120 0 50 100" &&
            small == "-0.0312 0.0148 -0.02 -0.01 0 0.01",
        "round values between the two ends: " + deep + "; " + slope + "; " + sea + "; " + small);
  check(even == "-5240 -1361 -5235 -5200 -4800 -4000", "with equalization rounded as the values around them allow: " + even);
  /* under a lying bar the texts stand beside each other, all within the
     panel, in every size */
  {
    std::string all;
    int crowded = 0;
    for (const int percent : mbvq::kScaleSizes)
      for (const auto &ends : std::vector<std::pair<double, double>>{
               {-5040.25, -1360.97}, {0.0, 0.5}, {-35.0, 120.0}, {-0.0312, 0.0148}, {-10923.4, 8848.9}, {-3.0e-5, 2.0e8}})
        for (const bool equalized : {false, true})
          for (const double width : {460.0, 640.0, 1200.0}) {
            struct mbvq_scale made = range(ends.first, ends.second, equalized);
            made.above = made.below = equalized;
            std::snprintf(made.label, sizeof(made.label), "Standard Deviation of the Soundings");
            mbvq::ScaleLayout layout;
            if (!mbvq::scale_layout(made, QSizeF(width, 600.0), {true, mbvq::ScaleCorner::UpperRight, percent}, &layout) ||
                layout.percent != percent) {
              crowded++;
              continue;
            }
            QFont font;
            font.setPixelSize(percent == 50 ? 8 : percent == 100 ? 11 : 22);
            const QFontMetricsF metrics(font);
            const double least = 3.0 * font.pixelSize() / 11.0;
            std::vector<mbvq::ScaleTick> ticks = layout.ticks;
            std::sort(ticks.begin(), ticks.end(), [](const mbvq::ScaleTick &a, const mbvq::ScaleTick &b) { return a.place < b.place; });
            double edge = 0.0;
            for (const mbvq::ScaleTick &tick : ticks) {
              const double middle = layout.bar.left() + tick.place * layout.bar.width(), half = 0.5 * metrics.horizontalAdvance(tick.text);
              crowded += middle - half < edge + least;
              edge = middle + half;
              if (width == 1200.0 && !equalized && percent == 100)
                all += (all.empty() ? "" : " ") + tick.text.toStdString();
            }
            crowded += edge + least > layout.panel.width();
            crowded += equalized && layout.bar.left() + QFontMetricsF([&font] { QFont bold(font); bold.setWeight(QFont::DemiBold); return bold; }())
                                                                .horizontalAdvance(layout.title) + least > layout.note_left;
          }
    check(crowded == 0, "under a lying bar the values have room beside each other: " + all);
  }

  /* ---- the picture in the view */
  const auto picture = [view]() {
    QImage image(view->size() * view->devicePixelRatioF(), QImage::Format_ARGB32);
    image.setDevicePixelRatio(view->devicePixelRatioF());
    image.fill(Qt::white);
    view->render(&image);
    image.setDevicePixelRatio(1.0);
    return image;
  };
  mbvq_c_view(instance, MBVQ_VIEW_SHADE_NONE, true);
  const QImage without = picture();
  item->trigger();
  check(item->isChecked() && painter->shown() && painter->pictures() == 0, "Show shows it");
  const QImage with = picture();
  const double ratio = view->devicePixelRatioF();
  const QRect at = scale_place(instance, with.size(), ratio, painter->place(), false);
  const int made = painter->pictures();
  picture();
  mbvq_c_view(instance, MBVQ_VIEW_SHADE_SLOPE, true);
  picture();
  const int kept = painter->pictures();
  mbvq_c_view(instance, MBVQ_VIEW_COLORTABLE_BRIGHT, true);
  const QImage bright = picture();
  check(made == 1 && kept == 1 && painter->pictures() == 2 && bright.copy(at) != with.copy(at),
        "its picture is made once, not again for another shading, and again for another colour table");
  struct mbvq_scale again;
  mbvq_c_scale(instance, &again);
  const auto fits = [&](int width, int height, bool horizontal) {
    return !mbvq::scale_picture(again, QSize(static_cast<int>(width * ratio), static_cast<int>(height * ratio)), ratio, {horizontal}).isNull();
  };
  check(!fits(150, 400, false) && !fits(400, 80, false) && fits(300, 200, false) && !fits(100, 400, true) && !fits(400, 90, true) &&
            fits(300, 200, true),
        "a view too narrow or too low for it draws none");
  /* its sizes: the bar half or twice as long and wide, the letters no smaller
     than 8 pixels; in a view without room for a size the next smaller one, and
     the bar no longer than the view has room for */
  {
    const auto layout_in = [&again](double width, double height, bool horizontal, int percent) {
      mbvq::ScaleLayout layout;
      if (!mbvq::scale_layout(again, QSizeF(width, height), {horizontal, mbvq::ScaleCorner::UpperRight, percent}, &layout))
        layout.percent = 0;
      return layout;
    };
    bool grow = true;
    std::string sizes;
    for (const bool horizontal : {false, true}) {
      const mbvq::ScaleLayout half = layout_in(1000, 700, horizontal, 50), full = layout_in(1000, 700, horizontal, 100),
                              twice = layout_in(1000, 700, horizontal, 200);
      grow = grow && half.percent == 50 && full.percent == 100 && twice.percent == 200 && half.bar.size() * 2.0 == full.bar.size() &&
             twice.bar.size() == full.bar.size() * 2.0 && half.panel.width() < 0.85 * full.panel.width() &&
             half.panel.height() < 0.85 * full.panel.height() && twice.panel.width() > 1.6 * full.panel.width() &&
             twice.panel.height() > 1.9 * full.panel.height();
      for (const mbvq::ScaleLayout &layout : {half, full, twice})
        sizes += (sizes.empty() ? "" : ", ") + std::to_string(static_cast<int>(layout.panel.width())) + " x " +
                 std::to_string(static_cast<int>(layout.panel.height()));
    }
    check(grow, "50% and 200% make it half and twice as large: " + sizes);
    const mbvq::ScaleLayout low = layout_in(1000, 460, false, 200);
    check(layout_in(330, 600, false, 200).percent == 100 && layout_in(215, 600, false, 200).percent == 50 &&
              layout_in(215, 600, false, 100).percent == 50 && layout_in(150, 600, false, 200).percent == 0 &&
              layout_in(1000, 240, true, 200).percent == 100 && layout_in(1000, 130, true, 200).percent == 50 &&
              layout_in(1000, 90, true, 200).percent == 0 && low.percent == 200 && low.panel.height() <= 444.0 && low.panel.height() > 442.0,
          "a view without room for a size gets the next smaller one, and a low one a shorter bar (" +
              std::to_string(static_cast<int>(low.bar.height())) + " of 414)");
  }
  /* views larger than those where the bar has its greatest length */
  {
    std::string sizes;
    bool kept_all = true;
    for (const bool horizontal : {false, true}) {
      (horizontal ? lying : upright)->trigger();
      const int before = painter->pictures();
      const QImage first = painter->picture(QSize(800, 600), 1.0, false);
      const QImage larger = painter->picture(QSize(1200, 900), 1.0, false), smaller = painter->picture(QSize(760, 540), 1.0, false);
      const QImage none = painter->picture(horizontal ? QSize(800, 60) : QSize(60, 600), 1.0, false);
      const QImage again_there = painter->picture(QSize(800, 600), 1.0, false);
      const int once = painter->pictures() - before;
      const QImage shorter = painter->picture(QSize(500, 400), 1.0, false);
      kept_all = kept_all && !first.isNull() && first.cacheKey() == larger.cacheKey() && first.cacheKey() == smaller.cacheKey() &&
                 none.isNull() && first.cacheKey() == again_there.cacheKey() && once == 1 && !shorter.isNull() &&
                 shorter.size() != first.size() && painter->pictures() == before + 2;
      sizes += (sizes.empty() ? "" : "; ") + std::to_string(first.width()) + " x " + std::to_string(first.height()) + ", in a small view " +
               std::to_string(shorter.width()) + " x " + std::to_string(shorter.height());
    }
    upright->trigger();
    check(kept_all, "a view of another size takes the same picture while its bar keeps its length: " + sizes);
    /* other colours while the view has no room */
    const QImage first = painter->picture(QSize(800, 600), 1.0, false);
    const bool none = painter->picture(QSize(60, 60), 1.0, false).isNull();
    mbvq_c_view(instance, MBVQ_VIEW_COLORTABLE_GRAY, true);
    const bool still_none = painter->picture(QSize(60, 60), 1.0, false).isNull();
    const QImage gray = painter->picture(QSize(800, 600), 1.0, false);
    mbvq_c_view(instance, MBVQ_VIEW_COLORTABLE_BRIGHT, true);
    check(none && still_none && gray.size() == first.size() && gray != first && painter->picture(QSize(800, 600), 1.0, false) == first,
          "a view that had no room while the colours changed shows the new ones when it has");
  }

  /* every corner, upright and lying, in every size, with the axes and without
     them: in that corner of the view, not over the axes, its colours in order
     along the bar, and nothing changed beside it; chosen while it is hidden, a
     corner shows it */
  {
    mbvq::AxesPainter *axes = mbvq::view_axes(view);
    const bool axes_before = axes->shown();
    const QImage map[2] = {[&] { axes->set_shown(false); painter->set_shown(false); return picture(); }(),
                           [&] { axes->set_shown(true); return picture(); }()};
    std::string places;
    bool right_items = true;
    long beside = 0, off = 0, steps = 0;
    int misplaced = 0;
    for (const int percent : mbvq::kScaleSizes)
      for (const bool horizontal : {false, true})
        for (const bool upper : {true, false})
          for (const bool on_right : {false, true}) {
            item->trigger();
            if (item->isChecked())
              item->trigger();
            QAction *size = scale_action(window, (std::to_string(percent) + "%").c_str());
            size->trigger();
            (horizontal ? lying : upright)->trigger();
            QAction *corner = scale_action(window, upper ? (on_right ? "Upper Right" : "Upper Left") : (on_right ? "Lower Right" : "Lower Left"));
            corner->trigger();
            right_items = right_items && corner->isChecked() && (horizontal ? lying : upright)->isChecked() && size->isChecked() &&
                          item->isChecked() && painter->shown() && painter->place().horizontal == horizontal &&
                          painter->place().percent == percent && mbvq::map_settings().scale_place.corner == painter->place().corner &&
                          mbvq::map_settings().scale_place.percent == percent && mbvq::map_settings().scale_shown;
            for (const bool triad : {false, true}) {
              axes->set_shown(triad);
              const QImage now = picture();
              const QRect place = scale_place(instance, now.size(), ratio, painter->place(), triad);
              const QRect alone = scale_place(instance, now.size(), ratio, painter->place(), false);
              const QRect taken = mbvq::axes_rect(now.size(), ratio);
              const int margin = static_cast<int>(std::lround(8.0 * ratio));
              const QRect room = QRect(QPoint(0, 0), now.size()).adjusted(margin, margin, -margin, -margin);
              misplaced += place.isEmpty() || !room.contains(place) || (on_right ? alone.right() != room.right() : alone.left() != room.left()) ||
                           (upper ? alone.top() != room.top() : alone.bottom() != room.bottom());
              if (triad && alone.intersects(taken)) {
                const bool above = place.bottom() < taken.top() && place.left() == alone.left();
                const bool next_to = place.left() > taken.right() && place.top() == alone.top();
                /* the largest one where it has room */
                misplaced += percent == 200 ? !above && !next_to : horizontal ? !next_to : !above;
              }
              else
                misplaced += place != alone;
              for (int y = 0; y < now.height(); y++)
                for (int x = 0; x < now.width(); x++)
                  beside += !place.contains(x, y) && now.pixel(x, y) != map[triad].pixel(x, y);
              mbvq::ScaleLayout layout;
              mbvq_c_scale(instance, &again);
              mbvq::scale_layout(again, QSizeF(view->size()), painter->place(), &layout);
              const QRect bar(place.topLeft() + QPoint(static_cast<int>(std::lround(ratio * layout.bar.left())),
                                                       static_cast<int>(std::lround(ratio * layout.bar.top()))),
                              QSize(static_cast<int>(std::lround(ratio * layout.bar.width())),
                                    static_cast<int>(std::lround(ratio * layout.bar.height()))));
              const int length = horizontal ? bar.width() : bar.height();
              for (int i = 0; i < length; i++, steps++) {
                const unsigned char *color = again.color[static_cast<int>((i + 0.5) * MBVQ_SCALE_STEPS / length)];
                const QRgb p = horizontal ? now.pixel(bar.left() + i, bar.center().y()) : now.pixel(bar.center().x(), bar.bottom() - i);
                off += std::max({std::abs(qRed(p) - color[0]), std::abs(qGreen(p) - color[1]), std::abs(qBlue(p) - color[2])}) > 1;
              }
              if (triad && percent == 100)
                places += (places.empty() ? "" : ", ") + std::to_string(place.left()) + " " + std::to_string(place.top());
            }
          }
    check(right_items && misplaced == 0 && beside == 0 && off == 0 && steps > 8000,
          "upright and lying, with 50%, 100% and 200%, it stands in each of the four corners beside the axes (" +
          std::to_string(misplaced) + " misplaced; with 100% at " + places + "), the largest value at the "
          "top or the right (" + std::to_string(off) + " of " + std::to_string(steps) + " steps in another colour, " +
          std::to_string(beside) + " pixels changed beside it)");
    axes->set_shown(axes_before);
    upright->trigger();
    right->trigger();
    whole->trigger();
    /* in a low view an upright scale has no room above the axes, but beside
       them, and in a narrow one a lying one has room only above them */
    const QSize small(static_cast<int>(100 * ratio), static_cast<int>(150 * ratio));
    const auto put = [&](int width, int height, QSize size, bool horizontal, mbvq::ScaleCorner corner) {
      const QSize pixels(static_cast<int>(width * ratio), static_cast<int>(height * ratio));
      const QRect result = mbvq::scale_rect(pixels, size, ratio, {horizontal, corner}, true);
      return result.isEmpty() ? 0 : result.intersects(mbvq::axes_rect(pixels, ratio)) ? -1 : result.left() > 104 * ratio ? 2 : 1;
    };
    check(put(400, 400, small, false, mbvq::ScaleCorner::LowerLeft) == 1 && put(400, 240, small, false, mbvq::ScaleCorner::LowerLeft) == 2 &&
              put(120, 240, small, false, mbvq::ScaleCorner::LowerLeft) == 0 &&
              put(400, 400, small.transposed(), true, mbvq::ScaleCorner::LowerLeft) == 2 &&
              put(200, 400, small.transposed(), true, mbvq::ScaleCorner::LowerRight) == 1,
          "a small view moves it above or beside the axes, whichever has room");
  }

  mbvq_c_view(instance, MBVQ_VIEW_COLORTABLE_HAXBY + (table - MBV_COLORTABLE_HAXBY), true);
  data->primary_shade_mode = shade;
  data->slope_shade_mode = slope_shade;
  mbview_qt_test_uncolor(instance);
  item->trigger();
  check(!item->isChecked() && !painter->shown() && !mbvq::map_settings().scale_shown && picture() == without, "the scale hidden again");
}

/* The settings of the View and Mouse menus that a program keeps
   (keep_map_settings()): from one run to the next, and for the next map of the
   same run; a file in place of the user's settings. */
void test_settings() {
  QTemporaryDir folder;
  const QString file = folder.filePath(QStringLiteral("mbview-qt.ini"));
  mbvq::keep_map_settings(true, file);
  const mbvq::MapSettings first = mbvq::map_settings();
  const bool untouched = !QFileInfo::exists(file);
  size_t instance = MBV_NO_WINDOW;
  bool opened = open_view(false, nullptr, &instance);
  QWidget *window = opened ? mbvq::window(instance) : nullptr;
  const bool shown = opened && scale_action(window, "Show")->isChecked() && mbvq::view_scale(mbvq::map_view(instance))->shown();
  check(folder.isValid() && first.scale_shown && !first.scale_place.horizontal && first.scale_place.corner == mbvq::ScaleCorner::UpperRight &&
            first.scale_place.percent == 100 && !first.zoom_to_pointer && untouched && shown,
        "a program's first map shows the colour scale, upright at the upper right with 100%, and nothing is kept before a choice");
  if (!opened)
    return;
  scale_action(window, "Horizontal")->trigger();
  scale_action(window, "Lower Left")->trigger();
  scale_action(window, "200%")->trigger();
  mouse_action(window, QStringLiteral("Wheel: Zoom to Pointer"))->trigger();
  /* the next map, while the first is open, and the wheel in both */
  size_t second = MBV_NO_WINDOW;
  opened = open_view(false, nullptr, &second);
  QWidget *next = opened ? mbvq::window(second) : nullptr;
  bool same = opened && scale_action(next, "Show")->isChecked() && scale_action(next, "Horizontal")->isChecked() &&
              scale_action(next, "Lower Left")->isChecked() && mbvq::view_scale(mbvq::map_view(second))->place().horizontal &&
              mbvq::view_scale(mbvq::map_view(second))->place().corner == mbvq::ScaleCorner::LowerLeft &&
              scale_action(next, "200%")->isChecked() && mbvq::view_scale(mbvq::map_view(second))->place().percent == 200 &&
              mouse_action(next, QStringLiteral("Wheel: Zoom to Pointer"))->isChecked();
  if (opened) {
    mouse_action(next, QStringLiteral("Wheel: Zoom to Center"))->trigger();
    same = same && mouse_action(window, QStringLiteral("Wheel: Zoom to Center"))->isChecked();
    mouse_action(next, QStringLiteral("Wheel: Zoom to Pointer"))->trigger();
    scale_action(next, "Show")->trigger();
    same = same && !scale_action(next, "Show")->isChecked() && scale_action(window, "Show")->isChecked();
    next->close();
  }
  window->close();
  spin(100);
  check(same, "the next map starts as the last choice; the wheel zooms the same way in all maps, the scale is each map's own");
  /* the next run */
  mbvq::keep_map_settings(true, file);
  const mbvq::MapSettings kept = mbvq::map_settings();
  {
    QSettings damaged(file, QSettings::IniFormat);
    damaged.setValue(QStringLiteral("color_scale_corner"), 17);
    damaged.setValue(QStringLiteral("color_scale_size"), 75);
  }
  mbvq::keep_map_settings(true, file);
  check(!kept.scale_shown && kept.scale_place.horizontal && kept.scale_place.corner == mbvq::ScaleCorner::LowerLeft &&
            kept.scale_place.percent == 200 && kept.zoom_to_pointer &&
            mbvq::map_settings().scale_place.corner == mbvq::ScaleCorner::UpperRight && mbvq::map_settings().scale_place.percent == 100,
        "the next run starts with what the last one kept, and without a corner or a size that there is not");
  mbvq::set_map_settings(mbvq::MapSettings());
}

/* A map before its first drawing, which the null backend never makes: the tracks,
   sites and routes a program adds then need its projections, and the background
   work needs its slopes */
void test_opened_map() {
  size_t instance = MBV_NO_WINDOW;
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  check(open_view(false, nullptr, &instance, true) && mbview_getdataptr(0, instance, &data, &error) == MB_SUCCESS,
        "a map of a grid in UTM coordinates opens");
  if (data == nullptr)
    return;

  double time_d[] = {0.0, 1.0, 2.0}, lon[] = {10.02, 10.08, 10.14}, lat[] = {54.02, 54.06, 54.10}, zero[] = {0.0, 0.0, 0.0};
  unsigned int number[] = {0, 1, 2};
  mb_path name = "track";
  int track = 0, pings = 0, points = 0;
  mbview_getnavcount(0, instance, &track, &error);
  mbview_addnav(0, instance, 3, time_d, lon, lat, zero, zero, zero, lon, lat, lon, lat, number, number, number,
                MBV_COLOR_BLACK, 2, name, 0, name, name, 0, false, false, false, false, 1, &error);
  mbview_getnavpointcount(0, instance, track, &pings, &points, &error);
  check(pings == 3 && points > 200,
        "a track of 3 pings has its line on the seafloor, with " + std::to_string(points) + " points between them");

  const auto colours = [instance, data]() {
    QElapsedTimer timer;
    timer.start();
    while (!mbview_qt_test_colored(instance) && timer.elapsed() < 10000)
      spin(10);
    std::vector<float> values;
    for (const float *array : {data->primary_r, data->primary_g, data->primary_b})
      values.insert(values.end(), array, array + data->primary_nxy);
    return values;
  };
  const std::vector<float> first = colours();
  mbview_qt_test_project(instance);
  mbview_qt_test_uncolor(instance);
  check(first == colours() && mbview_qt_test_colored(instance),
        "the background work gives the nodes the colours they have after a drawing");

  check(mbview_qt_test_unprojected_position(instance),
        "a point has a position without the projections too, not a leftover of the memory");
  if (QWidget *window = mbvq::window(instance))
    window->close();
  spin(100);
}

/* A map with an overlay grid: the program's name for it in the View menu, as
   in the Motif window, and over the colour scale */
void test_overlay_name() {
  size_t instance = MBV_NO_WINDOW;
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  check(open_view(false, nullptr, &instance) && mbview_getdataptr(0, instance, &data, &error) == MB_SUCCESS,
        "a map for an overlay opens");
  if (data == nullptr)
    return;
  QWidget *window = mbvq::window(instance);
  QAction *item = mouse_action(window, QStringLiteral("Overlay"));
  QAction *shading = mouse_action(window, QStringLiteral("Shading by Overlay"));
  std::vector<float> values(data->primary_nxy);
  for (size_t k = 0; k < values.size(); k++)
    values[k] = 0.25f + 0.01f * static_cast<float>(k % 176);
  char name[] = "Standard Deviation";
  const bool set = mbview_setsecondarygrid(0, instance, data->primary_grid_projection_mode, data->primary_grid_projection_id,
                                           -1.0f, data->primary_n_columns, data->primary_n_rows, 0.25, 2.0, data->primary_xmin,
                                           data->primary_xmax, data->primary_ymin, data->primary_ymax, data->primary_dx,
                                           data->primary_dy, values.data(), &error) == MB_SUCCESS &&
                   mbview_setsecondaryname(0, instance, name, &error) == MB_SUCCESS &&
                   mbview_update(0, instance, &error) == MB_SUCCESS;
  check(set && item != nullptr && shading != nullptr && item->text() == QStringLiteral("Standard Deviation") &&
            shading->text() == QStringLiteral("Shading by Standard Deviation") && item->isEnabled() && shading->isEnabled(),
        "the overlay's items in View bear the name the program gave it");
  if (item != nullptr)
    item->trigger();
  struct mbvq_scale scale = {};
  check(data->grid_mode == MBV_GRID_VIEW_SECONDARY && mbvq_c_scale(instance, &scale) &&
            std::string(scale.label) == "Standard Deviation" && scale.value[0] == data->secondary_colortable_min &&
            scale.value[MBVQ_SCALE_STEPS] == data->secondary_colortable_max,
        "and the colour scale of the overlay too, from " + std::to_string(scale.value[0]) + " to " +
            std::to_string(scale.value[MBVQ_SCALE_STEPS]));
  /* closed while the wheel turns over it, in 3D: the turn, for which the
     background work of all maps waits, ends with the map, before its time */
  const auto notch = [](size_t map, double modelview[16]) {
    QWidget *view = mbvq::map_view(map);
    struct mbview_struct *shown = nullptr;
    int status = MB_ERROR_NO_ERROR;
    if (view == nullptr || mbview_getdataptr(0, map, &shown, &status) != MB_SUCCESS || !mbview_qt_test_project(map))
      return false;
    shown->display_mode = MBV_DISPLAY_3D;
    wheel(view, QPointF(0.5 * view->width(), 0.5 * view->height()), 1.0);
    double projection[16];
    mbvq_c_camera(map, projection, modelview);
    return true;
  };
  double camera[16] = {}, next_camera[16] = {};
  const bool projected = notch(instance, camera);
  const bool turning = mbvq::MapZoom::turning();
  window->close();
  spin(100);
  check(projected && turning && !mbvq::MapZoom::turning() && mbvq::window(instance) == nullptr,
        "a turn of the wheel ends with the map it is over");
  /* the next map takes its place, and has no overlay */
  size_t next = MBV_NO_WINDOW;
  const bool opened = open_view(false, nullptr, &next);
  item = opened ? mouse_action(mbvq::window(next), QStringLiteral("Overlay")) : nullptr;
  check(opened && next == instance && std::string(mbvq_c_overlay_name(next)) == "Overlay" && item != nullptr &&
            item->text() == QStringLiteral("Overlay"),
        "and the overlay's name too: the next map in its place has none");
  check(projected && opened && notch(next, next_camera) && next_camera[14] == camera[14],
        "nor the distance the wheel zoomed from: its first notch is as long as the first one's (" + std::to_string(camera[14]) +
            " and " + std::to_string(next_camera[14]) + ")");
  if (opened && mbvq::window(next) != nullptr)
    mbvq::window(next)->close();
  spin(100);
}

/* Work shared out over threads (mbv_ui.h): every part done once, by that many
   threads at the same time, and the nodes of a grid at the same positions with
   the same slopes, bit by bit, from several threads as from one */
void test_threads() {
  constexpr int kParts = 200000;
  struct Shared {
    std::vector<std::atomic<int>> times;
    std::atomic<int> waiting{0}, bad{0};
  } shared;
  shared.times = std::vector<std::atomic<int>>(kParts);
  for (std::atomic<int> &times : shared.times)
    times = 0;
  /* the first four parts wait for each other, so each needs a thread of its own */
  const auto part = [](void *context, int i, int thread) {
    Shared &s = *static_cast<Shared *>(context);
    s.times[i]++;
    if (thread < 0 || thread > 3)
      s.bad++;
    if (i < 4) {
      s.waiting++;
      const auto start = std::chrono::steady_clock::now();
      while (s.waiting < 4 && std::chrono::steady_clock::now() - start < std::chrono::seconds(5))
        std::this_thread::yield();
      if (s.waiting < 4)
        s.bad++;
    }
  };
  mbvq_qt_fix_cores(0);
  mbv_ui_run_parts(4, kParts, part, &shared);
  check(shared.bad == 0 && std::all_of(shared.times.begin(), shared.times.end(), [](int n) { return n == 1; }) &&
            mbvq_qt_fix_cores(0) == 4,
        std::to_string(kParts) + " parts of work are done once each by 4 threads at the same time");
  mbv_ui_run_parts(4, 0, part, &shared);
  check(mbvq_qt_fix_cores(0) == 1, "no part of work starts no thread");

  /* some of the cores are left to other programs */
  const struct {
    int cores, used;
  } computers[] = {{1, 1}, {2, 1}, {4, 2}, {8, 4}, {12, 8}, {3, 1}, {11, 5}, {14, 9}, {32, 21}, {1000, MBV_UI_THREADS_MAX}};
  bool as_ruled = true;
  std::string rule;
  for (const auto &computer : computers) {
    mbvq_qt_fix_cores(computer.cores);
    as_ruled = as_ruled && mbv_ui_threads(1, 1) == computer.used;
    rule += (rule.empty() ? "" : ", ") + std::to_string(computer.used) + " of " + std::to_string(computer.cores);
  }
  check(as_ruled, "cores used: " + rule);
  mbvq_qt_fix_cores(QThread::idealThreadCount());
  const int most = mbv_ui_threads(1, 1);
  mbvq_qt_fix_cores(0);
  check(mbv_ui_threads(1000000, 1) == most && mbv_ui_threads(39, 10) == std::min(3, most) && mbv_ui_threads(19, 10) == 1 &&
            mbv_ui_threads(0, 10) == 1,
        "much work is worth " + std::to_string(most) + (most == 1 ? " thread" : " threads") + " on this computer with " +
            std::to_string(QThread::idealThreadCount()) + " cores, little work 1");

  size_t instance = MBV_NO_WINDOW;
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  check(open_view(false, nullptr, &instance) && mbview_getdataptr(0, instance, &data, &error) == MB_SUCCESS,
        "an instance for the threads opens");
  if (data == nullptr)
    return;

  /* nodes without data, some alone and a block of them */
  const size_t nodes = static_cast<size_t>(data->primary_n_columns) * static_cast<size_t>(data->primary_n_rows);
  for (int i = 0; i < data->primary_n_columns; i++)
    for (int j = 0; j < data->primary_n_rows; j++)
      if ((i * 7 + j) % 53 == 0 || (i >= 60 && i < 100 && j >= 40 && j < 90))
        data->primary_data[i * data->primary_n_rows + j] = data->primary_nodatavalue;

  /* an overlay in UTM coordinates: cells of 500 m, each with a value of its own */
  char utm[] = "EPSG:32632";
  const int overlay_columns = 30, overlay_rows = 40;
  const double overlay_x = 565000.0, overlay_y = 5983000.0, cell = 500.0;
  std::vector<float> overlay(overlay_columns * overlay_rows);
  for (int i = 0; i < overlay_columns * overlay_rows; i++)
    overlay[i] = static_cast<float>(i);
  check(mbview_setsecondarygrid(0, instance, MBV_PROJECTION_PROJECTED, utm, -1.0f, overlay_columns, overlay_rows, 0.0,
                                overlay_columns * overlay_rows - 1.0, overlay_x, overlay_x + (overlay_columns - 1) * cell,
                                overlay_y, overlay_y + (overlay_rows - 1) * cell, cell, cell, overlay.data(),
                                &error) == MB_SUCCESS,
        "an overlay grid in UTM coordinates");

  /* the positions and slopes of all nodes on a computer with this many cores */
  float *const arrays[] = {data->primary_x, data->primary_y, data->primary_z, data->primary_dzdx, data->primary_dzdy};
  const auto project = [&](int cores) {
    for (float *array : arrays)
      std::fill(array, array + nodes, std::nanf(""));
    mbvq_qt_fix_cores(cores);
    std::vector<float> values;
    if (mbview_qt_test_project(instance))
      for (const float *array : arrays)
        values.insert(values.end(), array, array + nodes);
    return values;
  };

  /* the grid in geographic and in UTM coordinates in the display projections;
     the last one has nodes without a position in UTM zone 32, 90 degrees from
     its central meridian: PROJ's error for them may not reach other threads */
  struct Bounds {
    int mode;
    const char *id;
    double xmin, ymin, dx, dy;
  };
  const Bounds degrees = {MBV_PROJECTION_GEOGRAPHIC, "EPSG:4326", data->primary_xmin, data->primary_ymin, data->primary_dx,
                          data->primary_dy};
  const Bounds metres = {MBV_PROJECTION_PROJECTED, "EPSG:32632", 566000.0, 5984000.0, 50.0, 80.0};
  const Bounds far_away = {MBV_PROJECTION_GEOGRAPHIC, "EPSG:4326", 63.0, -45.0, 0.3, 0.5};
  const struct {
    const char *what;
    const Bounds &grid;
    int mode;
    const char *id;
    bool all; /* every node has a position */
  } cases[] = {{"a geographic grid in a local projection", degrees, MBV_PROJECTION_PROJECTED, "LTM10.10000/54.07500", true},
               {"a geographic grid in UTM coordinates", degrees, MBV_PROJECTION_PROJECTED, "EPSG:32632", true},
               {"a geographic grid without a projection", degrees, MBV_PROJECTION_GEOGRAPHIC, "EPSG:4326", true},
               {"a geographic grid on the globe", degrees, MBV_PROJECTION_SPHEROID, "SPHEROID", true},
               {"a UTM grid in its own coordinates", metres, MBV_PROJECTION_PROJECTED, "EPSG:32632", true},
               {"a UTM grid in a local projection", metres, MBV_PROJECTION_PROJECTED, "LTM10.10000/54.07500", true},
               {"a grid partly beyond the UTM coordinates", far_away, MBV_PROJECTION_PROJECTED, "EPSG:32632", false}};
  for (const auto &c : cases) {
    data->primary_grid_projection_mode = c.grid.mode;
    std::snprintf(data->primary_grid_projection_id, sizeof(data->primary_grid_projection_id), "%s", c.grid.id);
    data->primary_xmin = c.grid.xmin;
    data->primary_ymin = c.grid.ymin;
    data->primary_dx = c.grid.dx;
    data->primary_dy = c.grid.dy;
    data->primary_xmax = c.grid.xmin + (data->primary_n_columns - 1) * c.grid.dx;
    data->primary_ymax = c.grid.ymin + (data->primary_n_rows - 1) * c.grid.dy;
    data->display_projection_mode = c.mode;
    std::snprintf(data->display_projection_id, sizeof(data->display_projection_id), "%s", c.id);

    const std::vector<float> one = project(1);
    const int by_one = mbvq_qt_fix_cores(0);
    const long missing = std::count_if(one.begin(), one.end(), [](float value) { return !std::isfinite(value); });
    bool same = one.size() == 5 * nodes && by_one <= 1 &&
                (c.all ? missing == 0 : missing > 100 && missing < static_cast<long>(nodes / 2));
    std::string by;
    for (const int cores : {2, 4, 8, 12, 1000}) {
      const std::vector<float> several = project(cores);
      /* 16 columns are the smallest share of a thread; one alone runs the loop as it always was */
      const int used = std::min(mbv_ui_threads(1, 1), (data->primary_n_columns + 15) / 16);
      const int by_several = mbvq_qt_fix_cores(0);
      same = same && several.size() == one.size() && by_several == (used > 1 ? used : 0) &&
             std::memcmp(several.data(), one.data(), sizeof(float) * one.size()) == 0;
      by += ", " + std::to_string(used);
    }
    check(same, std::string("the nodes of ") + c.what + " are the same with 1, 2, 4, 8, 12 and 1000 cores (threads: 1" + by +
                    (missing > 0 ? "; " + std::to_string(missing) + " values missing)" : std::string(")")));
    if (!c.all)
      continue;

    /* the overlay's own projection is set up with those of the grid */
    double x = c.grid.xmin + 120 * c.grid.dx, y = c.grid.ymin + 90 * c.grid.dy;
    void *pjptr = nullptr;
    if (c.grid.mode == MBV_PROJECTION_GEOGRAPHIC && mb_proj_init(0, utm, &pjptr, &error) == MB_SUCCESS) {
      const double lon = x, lat = y;
      mb_proj_forward(0, pjptr, lon, lat, &x, &y, &error);
      mb_proj_free(0, &pjptr, &error);
    }
    const int expected = static_cast<int>((x - overlay_x) / cell) * overlay_rows + static_cast<int>((y - overlay_y) / cell);
    check(mbview_qt_test_overlay_value(instance, 120, 90) == expected,
          "and the overlay in UTM coordinates is found at a node (value " + std::to_string(expected) + ")");
  }
  if (QWidget *window = mbvq::window(instance))
    window->close();
  spin(100);
}

int test_null() {
  size_t instance = MBV_NO_WINDOW;
  check(open_view(false, nullptr, &instance), "mbview_open with the null backend");
  QWidget *window = mbvq::window(instance);
  check(window != nullptr && window->isVisible(), "the instance has a visible window");
  if (window == nullptr)
    return 1;
  check(window->windowTitle() == QStringLiteral("mbview_qt_test"), "window title from mbview_setwindowparms");
  check(mbvq_c_mouse_mode(instance) == MBV_MOUSE_MOVE, "starts in mouse mode Pan and Zoom");

  QAction *rotate = mouse_action(window, QStringLiteral("Rotate Model"));
  QAction *area = mouse_action(window, QStringLiteral("Pick Area"));
  check(rotate != nullptr && !rotate->isEnabled(), "Rotate Model is disabled in the 2D display");
  if (rotate != nullptr)
    rotate->trigger();
  check(mbvq_c_mouse_mode(instance) == MBV_MOUSE_MOVE, "a 2D display stays in Pan and Zoom when asked to rotate");
  if (area != nullptr)
    area->trigger();
  check(mbvq_c_mouse_mode(instance) == MBV_MOUSE_AREA, "menu item Pick Area sets the core mouse mode");
  QRadioButton *move = mouse_button(window, QStringLiteral("Pan && Zoom"));
  if (move != nullptr)
    move->click();
  check(mbvq_c_mouse_mode(instance) == MBV_MOUSE_MOVE, "radio button Pan and Zoom sets the core mouse mode");
  check(area != nullptr && !area->isChecked() && mouse_action(window, QStringLiteral("Pan && Zoom"))->isChecked(),
        "the menu shows the mode set by the radio button");

  check(mbvq::label_text(":::t\"Pick Info:\":t\" Lon: 10.1\"") == QStringLiteral("Pick Info:\n Lon: 10.1"),
        "Motif multiline label strings become plain lines");

  /* View menu: each item changes the core, and the menu shows the core state */
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, instance, &data, &error);
  auto view_item = [window](const char *text) { return mouse_action(window, QString::fromLatin1(text)); };
  check(view_item("Map Display") != nullptr && view_item("Map Display")->isChecked(), "View menu shows Map Display");
  view_item("3D Display")->trigger();
  check(mbvq_c_display_3d(instance) && view_item("3D Display")->isChecked() && rotate->isEnabled(),
        "3D Display sets the 3D display and enables Rotate Model");
  view_item("Map Display")->trigger();
  check(!mbvq_c_display_3d(instance) && !rotate->isEnabled(), "Map Display returns to 2D");
  test_axes(instance, window);
  test_zoom(instance, window);
  test_scale(instance, window);
  view_item("Bright Rainbow Colortable")->trigger();
  check(data->primary_colortable == MBV_COLORTABLE_BRIGHT && view_item("Bright Rainbow Colortable")->isChecked() &&
            !view_item("Haxby Colortable")->isChecked(),
        "a colour table item sets the colour table of the grid shown");
  view_item("Shading by Illumination")->trigger();
  check(data->primary_shade_mode == MBV_SHADE_VIEW_ILLUMINATION, "a shading item sets the shading of the grid shown");
  view_item("Histogram Equalization")->trigger();
  check(data->primary_histogram && view_item("Histogram Equalization")->isChecked(), "Histogram Equalization toggles on");
  view_item("Topography Contours")->trigger();
  check(data->grid_contour_mode == MBV_VIEW_ON, "Topography Contours toggles on");
  view_item("Topography Slope")->trigger();
  check(data->grid_mode == MBV_GRID_VIEW_PRIMARYSLOPE && !view_item("Histogram Equalization")->isChecked() &&
            view_item("Haxby Colortable")->isChecked(),
        "Topography Slope shows the slope grid with its own settings");
  view_item("Topography")->trigger();
  check(data->grid_mode == MBV_GRID_VIEW_PRIMARY && view_item("Bright Rainbow Colortable")->isChecked(),
        "Topography shows the primary grid with its settings kept");
  check(!view_item("Overlay")->isEnabled() && !view_item("Shading by Overlay")->isEnabled(),
        "overlay items are disabled without an overlay grid");
  check(!view_item("Sites")->isEnabled() && !view_item("Navigation")->isEnabled(),
        "Sites and Navigation are disabled when not enabled by the program");
  check(view_item("Profile")->isEnabled() && !view_item("Profile")->isChecked(), "Profile is available with a grid");

  /* Reset button: view defaults, as the Motif Reset button */
  data->exaggeration = 3.0;
  data->modelelevation3d = 30.0;
  for (QPushButton *button : window->findChildren<QPushButton *>())
    if (button->text() == QStringLiteral("Reset"))
      button->click();
  check(data->exaggeration == 1.0 && data->modelelevation3d == 90.0, "Reset restores the view defaults");

  /* Controls dialogs: they show the core values and apply through the core */
  auto *map_window = static_cast<mbvq::MapWindow *>(window);
  mbvq::ControlDialogs *dialogs = map_window->widget()->dialogs();
  view_item("Colors && Contours")->trigger();
  check(dialogs->dialog(MBVQ_DIALOG_COLORBOUNDS)->isVisible() &&
            dialogs->field(MBVQ_F_DATAMIN)->text() == QString::asprintf("%g", data->primary_colortable_min),
        "Colors & Contours shows the colour bounds of the core");
  check(!dialogs->field(MBVQ_F_OVERLAYMIN)->isEnabled(), "overlay bounds are disabled without an overlay grid");
  dialogs->field(MBVQ_F_DATAMAX)->setText(QStringLiteral("-500"));
  dialogs->field(MBVQ_F_CONTOURS)->setText(QStringLiteral("25"));
  dialogs->hot_to_cold(MBVQ_T_DATA_HTOC)->setChecked(true);
  for (QPushButton *b : dialogs->dialog(MBVQ_DIALOG_COLORBOUNDS)->findChildren<QPushButton *>())
    if (b->text() == QStringLiteral("Apply"))
      b->click();
  check(data->primary_colortable_max == -500.0 && data->contour_interval == 25.0 &&
            data->primary_colortable_mode == MBV_COLORTABLE_REVERSED,
        "Apply sets the colour bounds, contour interval and colour mode");

  view_item("3D Controls")->trigger();
  dialogs->field(MBVQ_F_EXAGGERATION)->setText(QStringLiteral("2.5"));
  dialogs->field(MBVQ_F_MODEL_ELEV)->setText(QStringLiteral("not a number"));
  for (QPushButton *b : dialogs->dialog(MBVQ_DIALOG_VIEW3D)->findChildren<QPushButton *>())
    if (b->text() == QStringLiteral("Apply"))
      b->click();
  check(data->exaggeration == 2.5 && data->modelelevation3d == 90.0,
        "3D Apply sets the exaggeration and ignores text that is not a number");
  for (QPushButton *button : window->findChildren<QPushButton *>())
    if (button->text() == QStringLiteral("Reset") && button->window() == window)
      button->click();
  check(dialogs->field(MBVQ_F_EXAGGERATION)->text() == QStringLiteral("1") &&
            dialogs->field(MBVQ_F_MODEL_ELEV)->text() == QStringLiteral("90"),
        "the open 3D dialog shows the values after Reset");

  view_item("Shading")->trigger();
  dialogs->field(MBVQ_F_ILLUM_AZI)->setText(QStringLiteral("45"));
  for (QPushButton *b : dialogs->dialog(MBVQ_DIALOG_SHADE)->findChildren<QPushButton *>())
    if (b->text() == QStringLiteral("Apply"))
      b->click();
  check(data->illuminate_azimuth == 45.0, "Shading Apply sets the illumination azimuth");

  view_item("2D Controls")->trigger();
  dialogs->field(MBVQ_F_ZOOM2D)->setText(QStringLiteral("2"));
  for (QPushButton *b : dialogs->dialog(MBVQ_DIALOG_VIEW2D)->findChildren<QPushButton *>())
    if (b->text() == QStringLiteral("Apply"))
      b->click();
  struct mbvq_controls controls;
  mbvq_c_controls(instance, &controls);
  check(controls.field[MBVQ_F_ZOOM2D] == 2.0, "2D Apply sets the zoom");

  view_item("Resolution")->trigger();
  auto *low = dialogs->dialog(MBVQ_DIALOG_RESOLUTION)->findChildren<QSlider *>().value(0);
  if (low != nullptr)
    low->setValue(112);
  check(data->lorez_dimension == 100 && low != nullptr && low->value() == 100,
        "Resolution rounds the low dimension to 100 and the slider shows it");

  view_item("Projections")->trigger();
  QRadioButton *decimal = nullptr, *spheroid = nullptr;
  for (QRadioButton *b : dialogs->dialog(MBVQ_DIALOG_PROJECTION)->findChildren<QRadioButton *>()) {
    if (b->text() == QStringLiteral("Decimal Degrees"))
      decimal = b;
    if (b->text() == QStringLiteral("Spheroid"))
      spheroid = b;
  }
  QLabel *projection_label = nullptr;
  for (QLabel *l : dialogs->dialog(MBVQ_DIALOG_PROJECTION)->findChildren<QLabel *>())
    if (l->text().startsWith(QStringLiteral("Primary Grid Projection:")))
      projection_label = l;
  check(projection_label != nullptr && projection_label->text().contains(QStringLiteral("Geographic")),
        "Projections shows the projection label of the core");
  if (decimal != nullptr)
    decimal->click();
  if (spheroid != nullptr)
    spheroid->click();
  mbvq_c_controls(instance, &controls);
  check(controls.lonlatstyle == 0 && controls.display_projection == 2 && projection_label != nullptr &&
            projection_label->text().contains(QStringLiteral("Spheroid")),
        "Projections sets the annotation style and the display projection");

  /* List windows: they show the rows of the core and pass the selected rows */
  struct mbview_shareddata_struct *sd = nullptr;
  mbview_getsharedptr(0, &sd, &error);
  auto list_button = [](QWidget *w, const char *text) -> QPushButton * {
    for (QPushButton *b : w->findChildren<QPushButton *>())
      if (b->text() == QString::fromLatin1(text))
        return b;
    return nullptr;
  };
  mbview_enableeditsites(0, instance, &error);
  double slon[3] = {10.05, 10.1, 10.15}, slat[3] = {54.05, 54.075, 54.1};
  double stopo[3] = {surface(slon[0], slat[0]), surface(slon[1], slat[1]), surface(slon[2], slat[2])};
  int scolor[3] = {MBV_COLOR_BLACK, MBV_COLOR_BLUE, MBV_COLOR_GREEN}, ssize[3] = {1, 1, 1};
  mb_path sname[3];
  for (int i = 0; i < 3; i++)
    std::snprintf(sname[i], sizeof(sname[i]), "Site %c", 'A' + i);
  mbview_addsites(0, instance, 3, slon, slat, stopo, scolor, ssize, sname, &error);
  view_item("Site List")->trigger();
  mbvq::ListWindow *sites = mbvq::list_window(MBVQ_LIST_SITE);
  check(sites->isVisible() && sites->view()->count() == 3 && sites->view()->item(1)->text().startsWith(QStringLiteral("  1 | ")) &&
            sites->view()->item(1)->text().endsWith(QStringLiteral("| Site B")),
        "Site List shows a row per site");
  sites->view()->item(1)->setSelected(true);
  spin(50);
  check(sd->site_selected == 1, "selecting a site row selects the site");
  list_button(sites, "Delete Selected Sites")->click();
  check(sd->nsite == 2 && sites->view()->count() == 2, "Delete Selected Sites deletes the selected site");

  mbview_enableeditroutes(0, instance, &error);
  mbview_enableviewpolylines(0, instance, &error);
  double rlon[3] = {10.05, 10.1, 10.15}, rlat[3] = {54.05, 54.06, 54.07};
  int waypoint[3] = {MBV_ROUTE_WAYPOINT_STARTLINE, MBV_ROUTE_WAYPOINT_TRANSIT, MBV_ROUTE_WAYPOINT_ENDLINE};
  mb_path rname;
  std::snprintf(rname, sizeof(rname), "Test Route");
  int iroute = -1;
  mbview_addroute(0, instance, 3, rlon, rlat, waypoint, MBV_COLOR_BLUE, 2, 1, rname, &iroute, &error);
  view_item("Route List")->trigger();
  mbvq::ListWindow *routes = mbvq::list_window(MBVQ_LIST_ROUTE);
  check(routes->view()->count() == 4 && routes->view()->item(0)->text().startsWith(QStringLiteral("Editable Route   0")) &&
            routes->view()->item(2)->text().endsWith(QStringLiteral("-TRANSIT-")),
        "Route List shows the route and its waypoints");
  routes->view()->item(2)->setSelected(true);
  spin(50);
  check(sd->route_selected == 0 && sd->route_point_selected == 1, "selecting a waypoint row selects the waypoint");

  int ilayer = -1;
  mbview_addgislayer(0, instance, MBV_GISLAYER_POLYLINE, false, "Test Layer", &ilayer, &error);
  int partstart[1] = {0};
  double plon[3] = {10.02, 10.1, 10.18}, plat[3] = {54.02, 54.1, 54.03}, pz[3] = {0.0, 0.0, 0.0};
  int ipolyline = -1;
  mbview_addpolyline(0, instance, 1, partstart, 3, plon, plat, pz, MBV_COLOR_BLACK, 1, "Test Polyline", ilayer, &ipolyline,
                     &error);
  view_item("Polyline List")->trigger();
  mbvq::ListWindow *polylines = mbvq::list_window(MBVQ_LIST_POLYLINE);
  check(polylines->view()->count() == 2 && polylines->view()->item(0)->text().startsWith(QStringLiteral("Layer ")) &&
            polylines->view()->item(1)->text().contains(QStringLiteral("| Shown |")),
        "Polyline List shows the layer and its polyline");
  polylines->view()->item(1)->setSelected(true);
  spin(50);
  check(sd->polyline_selected == 0, "selecting a polyline row selects the polyline");
  list_button(polylines, "Show/Hide Selected")->click();
  check(polylines->view()->item(1)->text().contains(QStringLiteral("| Hidden |")) && polylines->view()->item(1)->isSelected(),
        "Show/Hide hides the polyline and keeps the selection");

  QPushButton *topolylines = list_button(routes, "Convert Selected to Polylines");
  check(topolylines != nullptr && topolylines->isVisible(), "the route list offers the conversion when polylines are shown");
  {
    const QSignalBlocker block(routes->view());
    routes->view()->clearSelection();
    routes->view()->item(0)->setSelected(true);
  }
  topolylines->click();
  check(sd->npolyline == 2 && polylines->view()->count() == 4, "Convert Selected to Polylines adds a polyline in a new layer");

  /* the contour segments a view keeps for a renderer that fills batches
     instead of drawing with OpenGL (mbview_contour_segments): the null
     backend never draws, so none are kept; a resolution other than low, high
     or full is refused */
  {
    const float *xyz = nullptr;
    size_t nvertex = 1;
    uint64_t generation = 0;
    int status = mbview_contour_segments(0, instance, MBVQ_REZ_FULL, &xyz, &nvertex, &generation, &error);
    const bool none = status == MB_SUCCESS && error == MB_ERROR_NO_ERROR && xyz == nullptr && nvertex == 0;
    status = mbview_contour_segments(0, instance, MBVQ_REZ_FULL + 1, &xyz, &nvertex, &generation, &error);
    check(none && status == MB_FAILURE && error == MB_ERROR_BAD_PARAMETER && xyz == nullptr && nvertex == 0,
          "a view that kept no contour segments gives none, and an unknown resolution is refused");
    error = MB_ERROR_NO_ERROR;
  }

  /* Profile window: View > Profile, the sliders and Dismiss */
  view_item("Profile")->trigger();
  mbvq::ProfileWindow *profile = map_window->widget()->profile();
  check(profile->isVisible() && mbvq_c_profile_shown(instance) && view_item("Profile")->isChecked(),
        "View > Profile opens the profile window");
  profile->slider(2)->setValue(20);
  profile->slider(1)->setValue(50);
  profile->slider(0)->setValue(3);
  auto *scroll = profile->findChild<QScrollArea *>();
  check(data->profile_exaggeration == 2.0 && data->profile_slopethreshold == 0.5 && data->profile_widthfactor == 3 &&
            scroll != nullptr && profile->view()->width() == 3 * scroll->viewport()->width(),
        "the profile sliders set exaggeration, slope threshold and width multiple");
  for (QPushButton *b : profile->findChildren<QPushButton *>())
    if (b->text() == QStringLiteral("Dismiss"))
      b->click();
  check(!profile->isVisible() && !mbvq_c_profile_shown(instance) && !view_item("Profile")->isChecked(),
        "Dismiss closes the profile window");

  /* About and messages */
  view_item("About MBview...")->trigger();
  bool about = false, qt_author = false, marum = false;
  for (QDialog *d : window->findChildren<QDialog *>())
    if (d->isVisible() && d->windowTitle() == QStringLiteral("About MBview"))
      for (QLabel *l : d->findChildren<QLabel *>()) {
        if (l->text().startsWith(QStringLiteral("MB-System Release ")))
          about = true;
        if (l->text().contains(QStringLiteral("Christian dos Santos Ferreira")))
          qt_author = true;
        if (l->text().startsWith(QStringLiteral("MARUM\n")) && l->text().endsWith(QStringLiteral("University of Bremen")))
          marum = true;
      }
  check(about, "About MBview shows the MB-System release");
  check(qt_author && marum, "About MBview names the author of the Qt6 version and MARUM");
  char message[] = "Reading the grid...";
  do_mbview_message_on(message, instance);
  bool shown = false;
  for (QLabel *l : window->findChildren<QLabel *>())
    if (l->text() == QStringLiteral("Reading the grid...") && l->isVisible())
      shown = true;
  do_mbview_message_off(instance);
  bool hidden = true;
  for (QLabel *l : window->findChildren<QLabel *>())
    if (l->text() == QStringLiteral("Reading the grid...") && l->isVisible())
      hidden = false;
  check(shown && hidden, "do_mbview_message_on and _off show and hide the message");
  check(mbvq::label_text("::#TimesBold24\"MBview\":t\"\"#TimesBold18\"A 2D/3D Visualization API\"") ==
            QStringLiteral("MBview\nA 2D/3D Visualization API"),
        "only :t ends a line in Motif label strings");

  /* Action menu: items added by the program, enabled by the pick masks */
  mbview_addaction(0, instance, count_action, const_cast<char *>("Always"), MBV_PICKMASK_NONE, &error);
  mbview_addactionseparator(0, instance, &error);
  mbview_addaction(0, instance, count_action, const_cast<char *>("Needs One Pick"), MBV_PICKMASK_ONEPOINT, &error);
  QAction *always = mouse_action(window, QStringLiteral("Always"));
  QAction *needs_pick = mouse_action(window, QStringLiteral("Needs One Pick"));
  check(always != nullptr && always->isEnabled(), "an action without a pick mask is enabled");
  check(needs_pick != nullptr && !needs_pick->isEnabled(), "an action that needs a one-point pick is disabled");
  if (always != nullptr)
    always->trigger();
  check(action_calls == 1 && action_instance == instance, "an action calls the program with the instance as client data");

  /* mouse clicks in Pan and Zoom mode pick a point; without drawing, the null
     backend finds it on the CPU (mbvq_pick_cpu.c). In the 3D display, which
     takes no position from the pixel when no terrain is found, every click
     well inside the grid finds the terrain, and the depth is the mean of the
     three grid nodes of the picked triangle, close to the surface */
  QWidget *view = mbvq::map_view(instance);
  view_item("3D Display")->trigger();
  int found = 0, close = 0;
  double max_error = 0.0;
  for (int j = 1; j <= 3; j++)
    for (int i = 1; i <= 3; i++) {
      const QPointF position(view->width() * (0.35 + 0.15 * (i - 1)), view->height() * (0.35 + 0.15 * (j - 1)));
      data->pick_type = MBV_PICK_NONE;
      click(view, position);
      spin(50);
      if (data->pick_type == MBV_PICK_ONEPOINT) {
        found++;
        const struct mbview_point_struct &point = data->pick.endpoints[0];
        const double difference = std::fabs(point.zdata - surface(point.xlon, point.ylat));
        max_error = std::max(max_error, difference);
        if (difference < 2.0)
          close++;
      }
    }
  view_item("Map Display")->trigger();
  check(found == 9, std::to_string(found) + " of 9 clicks in the 3D display picked a point without drawing");
  check(close == found && found > 0,
        "picked depths agree with the surface (largest difference " + std::to_string(max_error) + " m)");

  /* a click, then a quick second press at the same place, which Qt sends as a
     double click in place of the press: the core takes it as a press, as it
     takes every press from X, so its drag to another place makes a two-point
     pick, as the drag of a slower press does */
  {
    const QPointF a(view->width() * 0.4, view->height() * 0.5), b(view->width() * 0.6, view->height() * 0.55);
    data->pick_type = MBV_PICK_NONE;
    click(view, a);
    spin(50);
    const int first = data->pick_type;
    mouse(view, QEvent::MouseButtonDblClick, a, Qt::LeftButton, Qt::LeftButton);
    mouse(view, QEvent::MouseMove, b, Qt::NoButton, Qt::LeftButton);
    mouse(view, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
    spin(50);
    check(first == MBV_PICK_ONEPOINT && data->pick_type == MBV_PICK_TWOPOINT,
          "a click, then a double click at the same place dragged elsewhere: the click picks a point (pick type " +
              std::to_string(first) + ") and the drag two points (" + std::to_string(data->pick_type) + ")");
  }

  /* the change marks tell a user of the node arrays what became invalid
     (src/mbview/mbv_marks.h): a local edit raises the version of its own nodes
     and leaves the whole-view marks alone, while a colour table raises the
     colour mark for the whole view. Reading them changes nothing. */
  {
    uint64_t position = 0, color = 0, mask = 0, drawn = 0;
    mbview_getmarks(0, instance, &position, &color, &mask, &drawn, &error);
    uint64_t position2 = 0, color2 = 0, mask2 = 0, drawn2 = 0;
    mbview_getmarks(0, instance, &position2, &color2, &mask2, &drawn2, &error);
    check(position == position2 && color == color2 && mask == mask2 && drawn == drawn2, "reading the marks changes nothing");

    int block_nodes = 0, nblock_i = 0, nblock_j = 0;
    mbview_getmarkblocks(0, instance, &block_nodes, &nblock_i, &nblock_j, &error);
    const int columns = data->primary_n_columns, rows = data->primary_n_rows;
    check(block_nodes > 0 && nblock_i == (columns + block_nodes - 1) / block_nodes &&
              nblock_j == (rows + block_nodes - 1) / block_nodes,
          "the marks cover the grid in blocks of " + std::to_string(block_nodes) + " nodes (" + std::to_string(nblock_i) +
              " x " + std::to_string(nblock_j) + ")");

    /* one cell of the grid, in the middle, well away from the edges */
    const int edit_i = columns / 2, edit_j = rows / 2;
    uint64_t before = 0, elsewhere_before = 0;
    mbview_getnodeversion(0, instance, edit_i, edit_i, edit_j, edit_j, &before, &error);
    mbview_getnodeversion(0, instance, 0, 0, 0, 0, &elsewhere_before, &error);
    mbview_updateprimarygridcell(0, instance, edit_i, edit_j, static_cast<float>(data->primary_data[edit_i * rows + edit_j] - 5.0),
                                 &error);
    uint64_t after = 0, elsewhere_after = 0, position3 = 0, color3 = 0, mask3 = 0, drawn3 = 0;
    mbview_getnodeversion(0, instance, edit_i, edit_i, edit_j, edit_j, &after, &error);
    mbview_getnodeversion(0, instance, 0, 0, 0, 0, &elsewhere_after, &error);
    mbview_getmarks(0, instance, &position3, &color3, &mask3, &drawn3, &error);
    check(after > before, "an edited cell raises the version of its own nodes");
    check(elsewhere_after == elsewhere_before, "it leaves the version of a far corner alone");
    check(position3 == position && color3 == color && mask3 == mask && drawn3 == drawn,
          "it raises no whole-view mark: the value stayed within the data");

    /* the four neighbours whose slope comes from this node must be covered too */
    uint64_t neighbour = 0;
    mbview_getnodeversion(0, instance, edit_i + 1, edit_i + 1, edit_j, edit_j, &neighbour, &error);
    check(neighbour == after, "the neighbours whose slope the edit changes are covered");

    /* a colour table is a whole-view change */
    mbview_setprimarycolortable(0, instance, data->primary_colortable, data->primary_colortable_mode,
                                data->primary_colortable_min, data->primary_colortable_max, &error);
    uint64_t position4 = 0, color4 = 0, mask4 = 0, drawn4 = 0;
    mbview_getmarks(0, instance, &position4, &color4, &mask4, &drawn4, &error);
    check(color4 > color3 && position4 == position3, "a colour table raises the colour mark and not the positions");

    /* preparing nodes is the answer to a raised mark, not a change of its own */
    mbview_prepare_nodes(0, instance, edit_i - 2, edit_i + 2, edit_j - 2, edit_j + 2, 1, &error);
    uint64_t position5 = 0, color5 = 0, mask5 = 0, drawn5 = 0;
    uint64_t version5 = 0;
    mbview_getmarks(0, instance, &position5, &color5, &mask5, &drawn5, &error);
    mbview_getnodeversion(0, instance, edit_i, edit_i, edit_j, edit_j, &version5, &error);
    check(position5 == position4 && color5 == color4 && mask5 == mask4 && drawn5 == drawn4 && version5 == after,
          "preparing nodes raises no mark");
  }

  /* the background work runs from the Qt timer without errors */
  spin(1500);
  check(mbvq_c_lastdrawrez(instance) == MBVQ_REZ_NONE, "the null backend draws nothing");

  /* the map as data (src/mbview/mbv_draw_batch.h): with a batch as the target
     mbview_drawdata() records the map instead of drawing it - here under the
     null backend, without any OpenGL context, where an OpenGL call would crash
     on macOS (on Linux and Windows a call without a context does nothing). The
     plot that fills a renderer's batch first projects the data and finds the
     view bounds; the null backend never plots, and outside a plot
     mbview_projectdata() projects the first column of nodes only, so the view
     bounds are set within that column (the marker sizes are read from the
     nodes at their corners). No contours were made here, so the batch has no
     contour slot. The view is in 3D on the spheroid by now (the projection set
     above), so the markers are spheres and every command carries the depth
     test. This comes after the check that the null backend draws nothing:
     mbview_drawdata() records the resolution it drew, as with OpenGL. */
  {
    mbview_projectdata(instance);
    data->viewbounds[0] = 0;
    data->viewbounds[1] = 0;
    data->viewbounds[2] = 0;
    data->viewbounds[3] = data->primary_n_rows - 1;
    data->site_view_mode = MBV_VIEW_ON;
    data->route_view_mode = MBV_VIEW_ON;
    struct mbv_draw_batch batch;
    mbv_draw_batch_init(&batch);
    mbv_draw_set_target(&batch);
    mbview_drawdata(instance, MBVQ_REZ_FULL);
    const bool target_kept = mbv_draw_get_target() == &batch;
    mbv_draw_set_target(nullptr);
    std::vector<int> stream; /* the slots as -1 - slot, the groups as their number */
    const bool depth = data->display_mode == MBV_DISPLAY_3D || data->display_projection_mode == MBV_PROJECTION_SPHEROID;
    const int kind = data->display_mode == MBV_DISPLAY_3D ? MBV_DRAW_SHAPE_SPHERE : MBV_DRAW_SHAPE_DISKS;
    int site_markers = 0, route_markers = 0, shapes = 0, kind_shapes = 0, depth_commands = 0, group = -1;
    for (int c = 0; c < batch.num_commands; c++) {
      const struct mbv_draw_command &command = batch.commands[c];
      depth_commands += command.depth_test == depth ? 1 : 0;
      if (command.kind == MBV_DRAW_SLOT) {
        stream.push_back(-1 - command.primitive);
      } else if (command.kind == MBV_DRAW_GROUP) {
        group = command.primitive;
        stream.push_back(group);
      } else if (command.kind == MBV_DRAW_SHAPE) {
        shapes++;
        if (command.primitive >= 0 && command.primitive < batch.num_shapes && batch.shapes[command.primitive].kind == kind)
          kind_shapes++;
      } else if (command.kind == MBV_DRAW_MARKERS && group == MBV_DRAW_GROUP_SITE) {
        site_markers += command.count;
      } else if (command.kind == MBV_DRAW_MARKERS && group == MBV_DRAW_GROUP_ROUTE) {
        route_markers += command.count;
      }
    }
    std::vector<int> expected = {-1 - MBV_DRAW_SLOT_TERRAIN};
    for (int g = MBV_DRAW_GROUP_PICK; g <= MBV_DRAW_GROUP_VECTOR; g++)
      expected.push_back(g);
    int sites_active = 0, route_points = 0;
    for (int i = 0; i < sd->nsite; i++)
      sites_active += sd->sites[i].active ? 1 : 0;
    for (int r = 0; r < sd->nroute; r++)
      route_points += sd->routes[r].active ? sd->routes[r].npoints : 0;
    check(target_kept && !batch.failed && stream == expected && depth_commands == batch.num_commands,
          "the map's batch holds the terrain slot and the eleven overlay groups in their order, with the depth test of "
          "the display");
    check(sites_active > 0 && route_points > 0 && site_markers == sites_active && route_markers == route_points &&
              shapes == 4 && kind_shapes == 4,
          "the sites and the route points are markers of four shapes of the display's kind (" +
              std::to_string(site_markers) + " and " + std::to_string(route_markers) + " markers, " +
              std::string(kind == MBV_DRAW_SHAPE_SPHERE ? "spheres" : "disks") + ")");
    mbv_draw_batch_free(&batch);
  }

  /* Dismiss menu, as in Motif: mbview_destroy() closes the instance */
  mouse_action(window, QStringLiteral("Dismiss"))->trigger();
  spin(100);
  check(dismissed == 1, "Dismiss calls the dismiss notify function once");
  check(mbvq::window(instance) == nullptr && !data->active, "Dismiss removes the window and frees the instance");
  check(!mbvq::list_window(MBVQ_LIST_SITE)->isVisible() && !mbvq::list_window(MBVQ_LIST_ROUTE)->isVisible() &&
            !mbvq::list_window(MBVQ_LIST_POLYLINE)->isVisible(),
        "the list windows close with the last instance");

  /* a second instance closed with the window's close button */
  size_t second = MBV_NO_WINDOW;
  check(open_view(false, nullptr, &second), "a second instance opens after the first was dismissed");
  if (QWidget *window2 = mbvq::window(second))
    window2->close();
  spin(100);
  check(dismissed == 2 && mbvq::window(second) == nullptr, "closing the window dismisses the instance once");

  test_opened_map();
  test_overlay_name();
  test_settings();
  test_threads();
  return failures == 0 ? 0 : 1;
}

/* the drawing with the OpenGL backend, or with the QRhi backend (rhi) */
int test_drawing(bool mode3d, bool rhi) {
  const std::string backend = rhi ? "QRhi" : "OpenGL";
  size_t instance = MBV_NO_WINDOW;
  check(open_view(mode3d, nullptr, &instance), "mbview_open with the " + backend + " backend");
  QWidget *view = mbvq::map_view(instance);
  bool drawing = false;
#ifdef MBVQ_HAVE_RHI
  if (rhi)
    drawing = qobject_cast<QRhiWidget *>(view) != nullptr;
#endif
#ifdef MBVQ_HAVE_GL
  if (!rhi)
    drawing = qobject_cast<QOpenGLWidget *>(view) != nullptr;
#endif
  check(drawing, std::string(rhi ? "the map view is a QRhi widget" : "the map view is an OpenGL widget"));
  if (!drawing)
    return 1;

  /* the background work draws at full resolution after a pause (under QRhi
     every fill is at full resolution) */
  QElapsedTimer timer;
  timer.start();
  while (mbvq_c_lastdrawrez(instance) != MBVQ_REZ_FULL && timer.elapsed() < 20000)
    spin(50);
  check(mbvq_c_lastdrawrez(instance) == MBVQ_REZ_FULL,
        "full resolution drawn by the background work after " + std::to_string(timer.elapsed()) +
            " ms (window exposed: " +
            std::to_string(view->window()->windowHandle() != nullptr && view->window()->windowHandle()->isExposed()) +
            ")");
  const QImage image = grab(view);
  int distinct = 0;
  {
    std::vector<QRgb> seen;
    for (int y = 0; y < image.height(); y += 7)
      for (int x = 0; x < image.width(); x += 7) {
        const QRgb pixel = image.pixel(x, y);
        if (std::find(seen.begin(), seen.end(), pixel) == seen.end() && seen.size() < 1000)
          seen.push_back(pixel);
      }
    distinct = static_cast<int>(seen.size());
  }
  check(distinct > 50, "the drawn grid has " + std::to_string(distinct) + " colours in a sample");
  if (const char *snapshot = std::getenv("MBVIEW_QT_TEST_SNAPSHOT"))
    image.save(QString::fromLocal8Bit(snapshot));

  /* the axes (3D) or the north arrow (2D), shown for the check: the view
     draws their picture, upright, over the map in its lower left corner and
     changes nothing else (mbvq_axes.h) */
  {
    const mbvq_test::AxesDrawn drawn = mbvq_test::axes_drawn(
        view, grab, mode3d ? (rhi ? "map3d_rhi" : "map3d_gl") : (rhi ? "map2d_rhi" : "map2d_gl"));
    check(drawn.differ == 0 && drawn.axes.display_3d == mode3d && drawn.painted > 200 && drawn.outside == 0 &&
              drawn.changed == 0,
          std::string(mode3d ? "the axes" : "the north arrow") + " drawn by the view over the map: " +
              std::to_string(drawn.painted) + " pixels painted, " + std::to_string(drawn.differ) +
              " pixels off in the corner, " + std::to_string(drawn.outside) + " changed outside it, " +
              std::to_string(drawn.changed) + " changed without them");
  }

  /* picks: mouse clicks in Pan and Zoom mode pick a point; its depth is the
     mean of the three grid nodes of the picked triangle, close to the surface */
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, instance, &data, &error);
  QLabel *pick_info = nullptr;
  for (QLabel *label : mbvq::window(instance)->findChildren<QLabel *>())
    if (label->text().isEmpty() || label->text().startsWith(QStringLiteral("Pick Info")))
      pick_info = label;
  int found = 0, close = 0;
  double max_error = 0.0;
  for (int j = 1; j <= 3; j++)
    for (int i = 1; i <= 3; i++) {
      /* points well inside the drawn grid, in 2D and in the 3D view */
      const QPointF position(view->width() * (0.35 + 0.15 * (i - 1)), view->height() * (0.35 + 0.15 * (j - 1)));
      data->pick_type = MBV_PICK_NONE;
      click(view, position);
      spin(100);
      if (data->pick_type == MBV_PICK_ONEPOINT) {
        found++;
        const struct mbview_point_struct &point = data->pick.endpoints[0];
        const double difference = std::fabs(point.zdata - surface(point.xlon, point.ylat));
        max_error = std::max(max_error, difference);
        if (difference < 2.0)
          close++;
        std::printf("      pick at %.0f,%.0f: lon %.6f lat %.6f depth %.2f, surface %.2f\n", position.x(), position.y(),
                    point.xlon, point.ylat, point.zdata, surface(point.xlon, point.ylat));
      }
    }
  check(found == 9, std::to_string(found) + " of 9 clicks picked a point");
  mbview_addaction(0, instance, count_action, const_cast<char *>("Needs One Pick"), MBV_PICKMASK_ONEPOINT, &error);
  QAction *needs_pick = mouse_action(mbvq::window(instance), QStringLiteral("Needs One Pick"));
  check(needs_pick != nullptr && needs_pick->isEnabled(), "after a pick the one-point action is enabled");
  for (QPushButton *button : mbvq::window(instance)->findChildren<QPushButton *>())
    if (button->text() == QStringLiteral("Clear"))
      button->click();
  check(data->pick_type == MBV_PICK_NONE && needs_pick != nullptr && !needs_pick->isEnabled(),
        "Clear removes the pick and disables the one-point action");
  check(close == found && found > 0, "picked depths agree with the surface (largest difference " +
                                          std::to_string(max_error) + " m)");
  check(pick_info != nullptr && pick_info->text().startsWith(QStringLiteral("Pick Info:")) &&
            pick_info->text().contains(QStringLiteral("Lon:")),
        "the pick information label shows the last pick");
  const QImage after = grab(view);
  check(!after.isNull(), "the view still draws after the picks");

  /* Full: draws at full resolution at once when the last drawing was coarser
     (Reset draws low then high; the background work would take about 1 s).
     Under QRhi every fill is at full resolution, so there is no coarser
     drawing to leave. */
  QPushButton *reset_button = nullptr, *full_button = nullptr;
  for (QPushButton *button : mbvq::window(instance)->findChildren<QPushButton *>()) {
    if (button->text() == QStringLiteral("Reset"))
      reset_button = button;
    if (button->text() == QStringLiteral("Full"))
      full_button = button;
  }
  if (!rhi) {
    reset_button->click();
    {
      /* wait for the low or high drawing of the reset */
      QElapsedTimer wait;
      wait.start();
      while (mbvq_c_lastdrawrez(instance) == MBVQ_REZ_NONE && wait.elapsed() < 2000)
        spin(10);
    }
    const int before_full = mbvq_c_lastdrawrez(instance);
    full_button->click();
    QElapsedTimer full_timer;
    full_timer.start();
    while (mbvq_c_lastdrawrez(instance) != MBVQ_REZ_FULL && full_timer.elapsed() < 3000)
      spin(10);
    /* the background work would need about a second of rest: well before that */
    check(before_full != MBVQ_REZ_NONE && before_full != MBVQ_REZ_FULL &&
              mbvq_c_lastdrawrez(instance) == MBVQ_REZ_FULL && full_timer.elapsed() < 700,
          "Full draws at full resolution at once after a coarser drawing (before: " + std::to_string(before_full) +
              ", " + std::to_string(full_timer.elapsed()) + " ms, window exposed: " +
              std::to_string(view->window()->windowHandle() != nullptr && view->window()->windowHandle()->isExposed()) +
              ")");
  }

  full_button->click();
  QString status_text;
  for (QLabel *label : mbvq::window(instance)->findChildren<QLabel *>())
    if (label->text() == QStringLiteral("Already at full resolution"))
      status_text = label->text();
  check(!status_text.isEmpty(), "Full at full resolution says so in the status line");

  /* the mouse wheel: eight notches enlarge the map almost sixfold about the
     place under the pointer, which is still the one picked at that pixel, to
     within the nodes round it; while the wheel turns the view draws as in a
     drag (coarser with OpenGL), at rest in full detail again; what a notch
     back brings into view is in its first picture; a pan there takes the
     place along with the pointer; and eight notches back give the picture of
     before; then a few notches about the centre of the view */
  {
    mouse_action(mbvq::window(instance), QStringLiteral("Wheel: Zoom to Pointer"))->trigger();
    const QPointF at(view->width() * 0.6, view->height() * 0.4);
    struct Pick {
      bool found;
      double lon, lat;
    };
    const auto pick = [&](QPointF place) {
      data->pick_type = MBV_PICK_NONE;
      click(view, place);
      spin(100);
      const Pick result = {data->pick_type == MBV_PICK_ONEPOINT, data->pick.endpoints[0].xlon, data->pick.endpoints[0].ylat};
      mbvq_c_clearpicks(instance);
      spin(100);
      return result;
    };
    /* the pixels that differ between two pictures, in percent */
    const auto differ = [](const QImage &a, const QImage &b) {
      long n = 0;
      if (a.size() != b.size() || a.isNull())
        return 100.0;
      for (int y = 0; y < a.height(); y++)
        for (int x = 0; x < a.width(); x++) {
          const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
          n += std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))}) > 8;
        }
      return 100.0 * static_cast<double>(n) / (static_cast<double>(a.width()) * a.height());
    };
    /* the resolution drawn last while the wheel turns, or that it turns */
    const auto turning = [&]() {
#ifdef MBVQ_HAVE_RHI
      if (rhi)
        return mbvq::view_state(view).buttons == 8;
#endif
      return mbvq_c_lastdrawrez(instance) == MBVQ_REZ_LOW;
    };
    const auto rest = [&]() {
#ifdef MBVQ_HAVE_RHI
      if (rhi)
        return mbvq::view_state(view).buttons == 0 && !mbvq::view_state(view).fill_due;
#endif
      return mbvq_c_lastdrawrez(instance) >= MBVQ_REZ_HIGH;
    };
    /* how far two picks are apart, in cells of the grid */
    const auto apart = [data](const Pick &a, const Pick &b) {
      return a.found && b.found ? std::hypot((b.lon - a.lon) / data->primary_dx, (b.lat - a.lat) / data->primary_dy) : 1.0e9;
    };
    const Pick pick0 = pick(at);
    spin(1500);
    const QImage picture0 = grab(view);
    /* the background work, which draws a map that has rested for more than a
       second in full detail as soon as it can, has to wait while the wheel
       turns */
    spin(1500);
    int turned = 0, full = 0;
    for (int k = 0; k < 8; k++) {
      wheel(view, at, 1.0);
      spin(60);
      turned += turning();
      full += !rhi && mbvq_c_lastdrawrez(instance) == MBVQ_REZ_FULL;
    }
    QElapsedTimer resting;
    resting.start();
    while (!rest() && resting.elapsed() < 10000)
      spin(50);
    const bool rested = rest();
    const Pick pick1 = pick(at);
    spin(1500);
    const QImage picture1 = grab(view);
    if (const char *snapshot = std::getenv("MBVIEW_QT_TEST_ZOOM"))
      picture1.save(QString::fromLocal8Bit(snapshot));
    /* the part of the view, in percent, that is background in the first
       picture after a notch back and map in the one at rest */
    wheel(view, at, -1.0);
    spin(60);
    const QImage first = grab(view).convertToFormat(QImage::Format_RGB32);
    spin(1500);
    const QImage later = grab(view).convertToFormat(QImage::Format_RGB32);
    long missing = first.size() == later.size() ? 0 : -1;
    for (int y = 0; missing >= 0 && y < first.height(); y++)
      for (int x = 0; x < first.width(); x++)
        missing += first.pixel(x, y) == qRgb(255, 255, 255) && later.pixel(x, y) != qRgb(255, 255, 255);
    const double left_out = 100.0 * static_cast<double>(missing) / (static_cast<double>(first.width()) * first.height());
    wheel(view, at, 1.0);
    spin(400);
    const QPointF to(view->width() * 0.35, view->height() * 0.65);
    const auto drag = [&](QPointF from, QPointF end) {
      mouse(view, QEvent::MouseButtonPress, from, Qt::MiddleButton, Qt::MiddleButton);
      for (int k = 1; k <= 4; k++) {
        mouse(view, QEvent::MouseMove, from + (end - from) * (k / 4.0), Qt::NoButton, Qt::MiddleButton);
        spin(30);
      }
      mouse(view, QEvent::MouseButtonRelease, end, Qt::MiddleButton, Qt::NoButton);
      spin(200);
    };
    drag(at, to);
    const Pick panned = pick(to);
    drag(to, at);
    for (int k = 0; k < 8; k++)
      wheel(view, at, -1.0);
    spin(2000);
    const QImage picture2 = grab(view);
    mouse_action(mbvq::window(instance), QStringLiteral("Wheel: Zoom to Center"))->trigger();
    const QPointF center(0.5 * view->width(), 0.5 * view->height());
    const Pick center0 = pick(center);
    for (int k = 0; k < 8; k++)
      wheel(view, at, 0.5);
    spin(400);
    const Pick center1 = pick(center);
    for (int k = 0; k < 8; k++)
      wheel(view, at, -0.5);
    spin(400);
    check(apart(pick0, pick1) < 1.5, "eight notches of the wheel leave the same place under the pointer (" +
                                         std::to_string(apart(pick0, pick1)) + " cells off)");
    check(apart(pick1, panned) < 1.5, "a pan in the enlarged map takes it along with the pointer (" +
                                          std::to_string(apart(pick1, panned)) + " cells off)");
    check(apart(center0, center1) < 1.5, "zoomed to the centre, the same place stays there (" +
                                             std::to_string(apart(center0, center1)) + " cells off)");
    check(turned > 0 && full == 0 && rested,
          std::string(rhi ? "the view draws as in a drag while the wheel turns" : "the view draws coarser while the wheel turns") + " (" +
              std::to_string(turned) + " of 8 notches, " + std::to_string(full) + " in full detail) and in full detail at rest");
    check(missing >= 0 && left_out < 3.0,
          "what a notch back brings into view is in its first picture (" + std::to_string(left_out) + " % of the view left out)");
    check(differ(picture0, picture1) > 20.0 && differ(picture0, picture2) < 1.0,
          "the enlarged map is another picture (" + std::to_string(differ(picture0, picture1)) +
              " % of its pixels), and eight notches back give the first one again (" +
              std::to_string(differ(picture0, picture2)) + " % differ)");
  }

  /* the colour scale over the corners of the view, upright and lying: its
     picture blended over the map there, nothing changed beside it, and the map
     as before when it is hidden again */
  {
    QWidget *window = mbvq::window(instance);
    const double ratio = view->devicePixelRatioF();
    /* from the map at rest: with OpenGL the background work draws it once more,
       in full detail, after a second */
    QElapsedTimer resting;
    resting.start();
    while (!rhi && mbvq_c_lastdrawrez(instance) != MBVQ_REZ_FULL && resting.elapsed() < 10000)
      spin(50);
    const QImage without = grab(view).convertToFormat(QImage::Format_RGB32);
    long inside = 0, wrong = 0, beside = 0, left = 0;
    std::string sizes;
    for (const char *size : {"50%", "200%", "100%"})
      for (const char *direction : {"Horizontal", "Vertical"})
        for (const char *corner : {"Lower Left", "Lower Right", "Upper Left", "Upper Right"}) {
          /* the other sizes in two of the corners */
          if (std::strcmp(size, "100%") != 0 && (std::strcmp(corner, "Lower Right") == 0 || std::strcmp(corner, "Upper Left") == 0))
            continue;
          scale_action(window, size)->trigger();
          scale_action(window, direction)->trigger();
          scale_action(window, corner)->trigger();
          spin(150);
          const QImage with = grab(view).convertToFormat(QImage::Format_RGB32);
          /* the pictures, in a folder */
          if (const char *folder = std::getenv("MBVIEW_QT_TEST_SCALE"))
            with.save(QStringLiteral("%1/%2 %3 %4.png").arg(QString::fromLocal8Bit(folder), QLatin1String(corner), QLatin1String(direction),
                                                            QLatin1String(size).chopped(1)));
          const mbvq::ScalePlace place = mbvq::view_scale(view)->place();
          struct mbvq_scale scale;
          const QImage drawn = mbvq_c_scale(instance, &scale) ? mbvq::scale_picture(scale, with.size(), ratio, place) : QImage();
          const QRect at = mbvq::scale_rect(with.size(), drawn.size(), ratio, place, false);
          for (int y = 0; y < with.height() && without.size() == with.size(); y++) {
            const uchar *row = at.top() <= y && y <= at.bottom() && !drawn.isNull() ? drawn.constScanLine(y - at.top()) : nullptr;
            for (int x = 0; x < with.width(); x++) {
              const QRgb before = without.pixel(x, y), now = with.pixel(x, y);
              if (row == nullptr || x < at.left() || x > at.right()) {
                beside += now != before;
                continue;
              }
              const uchar *p = row + 4 * (x - at.left());
              const double through = (255 - p[3]) / 255.0;
              inside++;
              wrong += std::fabs(qRed(now) - (p[0] + through * qRed(before))) > 2.0 ||
                       std::fabs(qGreen(now) - (p[1] + through * qGreen(before))) > 2.0 ||
                       std::fabs(qBlue(now) - (p[2] + through * qBlue(before))) > 2.0;
            }
          }
          if (std::strcmp(corner, "Upper Right") == 0)
            sizes += (sizes.empty() ? "" : ", ") + std::string(size) + " " + std::to_string(at.width()) + " x " + std::to_string(at.height());
        }
    scale_action(window, "Show")->trigger();
    spin(500);
    const QImage hidden = grab(view).convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < without.height() && hidden.size() == without.size(); y++)
      for (int x = 0; x < without.width(); x++)
        left += hidden.pixel(x, y) != without.pixel(x, y);
    check(!scale_action(window, "Show")->isChecked() && hidden.size() == without.size() && inside > 80000 && wrong == 0 && beside == 0 &&
              left == 0,
          "the colour scale is drawn over each corner, lying and upright, in every size (" + sizes + " pixels, " + std::to_string(wrong) + " wrong, " +
              std::to_string(beside) + " changed beside it), and hidden again (" + std::to_string(left) + " differ from before)");
  }

  /* a two-point pick (drag) gives a profile, drawn in its own OpenGL view */
  {
    const QPointF a(view->width() * 0.3, view->height() * 0.5), b(view->width() * 0.7, view->height() * 0.5);
    QMouseEvent press(QEvent::MouseButtonPress, a, view->mapToGlobal(a), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    for (int k = 1; k <= 10; k++) {
      const QPointF p = a + (b - a) * (k / 10.0);
      QMouseEvent move(QEvent::MouseMove, p, view->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
      QApplication::sendEvent(view, &move);
    }
    QMouseEvent release(QEvent::MouseButtonRelease, b, view->mapToGlobal(b), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &release);
    spin(200);
  }
  check(data->pick_type == MBV_PICK_TWOPOINT && data->profile.npoints > 1,
        "a drag makes a two-point pick with a profile of " + std::to_string(data->profile.npoints) + " points");
  auto *gl_window = static_cast<mbvq::MapWindow *>(mbvq::window(instance));
  gl_window->widget()->profile()->open();
  spin(300);
  if (!rhi) {
#ifdef MBVQ_HAVE_GL
    if (const char *snapshot = std::getenv("MBVIEW_QT_TEST_PROFILE"))
      qobject_cast<QOpenGLWidget *>(gl_window->widget()->profile()->view())->grabFramebuffer().save(QString::fromLocal8Bit(snapshot));
    auto *profile_view = qobject_cast<QOpenGLWidget *>(gl_window->widget()->profile()->view());
    check(profile_view != nullptr && !profile_view->grabFramebuffer().isNull() && data->prwidth > 0 && data->prheight > 0,
          "the profile view draws (" + std::to_string(data->prwidth) + " x " + std::to_string(data->prheight) + " pixels)");
#endif
  }
  else {
    /* the QRhi profile view: a QRhiWidget, whose grabFramebuffer() draws a
       frame of the profile; more dark pixels than the profile's frame alone
       (2 logical px wide) could have around the whole picture */
    QWidget *profile_view = gl_window->widget()->profile()->view();
    bool rhi_view = false;
#ifdef MBVQ_HAVE_RHI
    rhi_view = qobject_cast<QRhiWidget *>(profile_view) != nullptr;
#endif
    const QImage picture = grab(profile_view);
    int dark = 0;
    for (int y = 0; y < picture.height(); y++)
      for (int x = 0; x < picture.width(); x++)
        dark += qGray(picture.pixel(x, y)) < 128;
    const int frame_px = std::max(1, static_cast<int>(std::floor(2.0 * profile_view->devicePixelRatioF() + 0.25)));
    const int frame_bound = 2 * frame_px * (picture.width() + picture.height());
    check(gl_window->widget()->profile()->isVisible() && rhi_view && dark > frame_bound && data->prwidth > 0 &&
              data->prheight > 0,
          "the profile window opens, its view a QRhi view that draws the profile (" + std::to_string(dark) +
              " dark pixels of " + std::to_string(picture.width()) + " x " + std::to_string(picture.height()) +
              ", more than the " + std::to_string(frame_bound) + " of a " + std::to_string(frame_px) +
              " px frame around the picture; the core's drawing " + std::to_string(data->prwidth) + " x " +
              std::to_string(data->prheight) + " pixels)");
  }

  /* the axes follow the map on screen: after a drag with the middle button,
     which rotates the model in 3D (Rotate Model) and pans in 2D (Pan and
     Zoom: the centre of the view then lies beyond the grid's edge, and the
     north arrow leans as at the nearest place of the grid, 0.1 degree from
     the central meridian of this projected display, by 0.0814 degree), the
     view drew the axes of the moved map last, to within the change that
     makes no new picture (mbvq::axes_still(), about a quarter of a physical
     pixel at a tip); a rotation makes new pictures, a pan of a 2D map may
     not */
  {
    mbvq::AxesPainter *painter = mbvq::view_axes(view);
    if (painter != nullptr)
      painter->set_shown(true);
    const int pictures = painter != nullptr ? painter->pictures() : 0;
    if (mode3d) {
      QAction *rotate = mouse_action(mbvq::window(instance), QStringLiteral("Rotate Model"));
      if (rotate != nullptr)
        rotate->trigger();
    }
    struct mbvq_axes before, after;
    const bool there = mbvq_c_map_axes(instance, &before);
    const double from = mode3d ? 0.4 : 0.1, to = mode3d ? 0.6 : 0.9;
    const QPointF a(view->width() * from, view->height() * 0.5), b(view->width() * to, view->height() * 0.45);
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
    const bool moved = there && mbvq_c_map_axes(instance, &after);
    struct mbvq_axes drawn = {};
    const bool shown = painter != nullptr && painter->drawn(&drawn);
    double change = 0.0, lag = 0.0;
    for (int r = 0; r < 3; r++) {
      if (moved)
        change = std::max(change, std::max(std::fabs(after.east[r] - before.east[r]),
                                           std::fabs(after.north[r] - before.north[r])));
      lag = std::max(lag, std::max(std::fabs(after.east[r] - drawn.east[r]),
                                   std::max(std::fabs(after.north[r] - drawn.north[r]),
                                            std::fabs(after.up[r] - drawn.up[r]))));
    }
    const int made = painter != nullptr ? painter->pictures() - pictures : 0;
    check(moved && change > 1.0e-3 && shown && lag < mbvq::axes_still(drawn, view->devicePixelRatioF()) &&
              (!mode3d || made > 0),
          std::string(mode3d ? "a rotation" : "a pan") + " changes the directions by up to " + std::to_string(change) +
              ", the view made " + std::to_string(made) +
              " pictures of the axes, the last one with the directions of the moved map (difference " +
              std::to_string(lag) + ")");
    if (painter != nullptr)
      painter->set_shown(false);
    if (mode3d) {
      QAction *pan = mouse_action(mbvq::window(instance), QStringLiteral("Pan and Zoom"));
      if (pan != nullptr)
        pan->trigger();
    }
  }

  /* closing the window removes the drawing view and frees the instance */
  mbvq::window(instance)->close();
  spin(300);
  check(mbvq::window(instance) == nullptr && !data->active,
        std::string(rhi ? "closing the QRhi window" : "closing the OpenGL window") + " dismisses the instance");
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char **argv) {
  /* line by line, so that results before a crash are not lost */
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  bool null = false, gl = false, rhi = false, show = false, mode3d = false, edit = false;
  const char *grdfile = nullptr;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--null") == 0)
      null = true;
    else if (std::strcmp(argv[i], "--gl") == 0)
      gl = true;
    else if (std::strcmp(argv[i], "--rhi") == 0)
      rhi = true;
    else if (std::strcmp(argv[i], "--show") == 0)
      show = true;
    else if (std::strcmp(argv[i], "--3d") == 0)
      mode3d = true;
    else if (std::strcmp(argv[i], "--edit") == 0)
      edit = true;
    else
      grdfile = argv[i];
  }
  if (null + gl + rhi + show != 1) {
    std::fprintf(stderr, "usage: mbview_qt_test --null | --gl [--3d] | --rhi [--3d] | --show [--3d] [--edit] [grid]\n");
    return 2;
  }
  /* a build without QRhi would draw with OpenGL instead */
  if (rhi && !mbvq::backend_built(mbvq::Backend::Rhi)) {
    std::printf("skipped: this build has no QRhi drawing\n");
    return 77;
  }
  /* and a build without the legacy OpenGL backend with QRhi */
  if (gl && !mbvq::backend_built(mbvq::Backend::LegacyGL)) {
    std::printf("skipped: this build has no legacy OpenGL drawing\n");
    return 77;
  }
  /* the modes that draw end after 120 s even if they hang */
  if (gl || rhi)
    start_watchdog(120, gl ? "--gl" : "--rhi");

  /* --show draws with the backend the programs choose without --renderer: the
     one MB_RENDERER names, else the build's default, without their start-up
     check */
  if (show)
    mbvq::set_backend_from_environment();
  else
    mbvq::set_backend(null ? mbvq::Backend::Null : rhi ? mbvq::Backend::Rhi : mbvq::Backend::LegacyGL);
  QApplication app(argc, argv);
  int error = MB_ERROR_NO_ERROR;
  mbview_startup(0, nullptr, nullptr, &error);

  if (null)
    return test_null();
  if (gl || rhi)
    return test_drawing(mode3d, rhi);
  size_t instance = MBV_NO_WINDOW;
  if (!open_view(mode3d, grdfile, &instance))
    return 1;
  if (edit) {
    /* sites, routes and polylines as mbgrdviz enables them */
    mbview_enableeditsites(0, instance, &error);
    mbview_enableeditroutes(0, instance, &error);
    mbview_enableviewpolylines(0, instance, &error);
  }
  QObject::connect(&app, &QApplication::lastWindowClosed, &app, &QApplication::quit);
  if (const char *snapshot = std::getenv("MBVIEW_QT_TEST_SNAPSHOT")) {
    /* save the first full resolution drawing and quit */
    auto *poll = new QTimer(&app);
    QElapsedTimer *since = new QElapsedTimer;
    since->start();
    QObject::connect(poll, &QTimer::timeout, &app, [instance, snapshot, since] {
      if (mbvq_c_lastdrawrez(instance) == MBVQ_REZ_FULL) {
        const QImage image = grab(mbvq::map_view(instance));
        if (!image.isNull())
          image.save(QString::fromLocal8Bit(snapshot));
        std::printf("full resolution after %lld ms, saved %s\n", static_cast<long long>(since->elapsed()), snapshot);
        /* with MBVIEW_QT_TEST_CLOSE set, close the window as a user would */
        if (std::getenv("MBVIEW_QT_TEST_CLOSE") != nullptr && mbvq::window(instance) != nullptr) {
          /* pick first: the pick framebuffer must be freed safely at exit */
          QWidget *view = mbvq::map_view(instance);
          click(view, QPointF(view->width() / 2.0, view->height() / 2.0));
          mbvq::window(instance)->close();
          /* MBVIEW_QT_TEST_CLOSE=exit: then leave as the macOS Quit menu does,
             with exit() from inside the event loop */
          if (std::strcmp(std::getenv("MBVIEW_QT_TEST_CLOSE"), "exit") == 0)
            std::exit(0);
        }
        else
          QApplication::quit();
      }
    });
    poll->start(50);
  }
  return app.exec();
}
