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
#include <QImage>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#ifdef MBVQ_HAVE_GL
#include <QOpenGLWidget>
#endif
#include <QPixmap>
#include <QScrollArea>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QThread>
#include <QTimer>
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
#endif

extern "C" {
#include "mb_aux.h"
#include "mb_define.h"
#include "mb_status.h"
#include "mbview.h"
}
#include "mbv_draw_batch.h"
#include "mbv_ui.h"
#include "mbvq.h"
#include "mbvq_axes.h"
#include "mbvq_bridge.h"
#include "mbvq_dialogs.h"
#include "mbvq_lists.h"
#include "mbvq_profile.h"
#include "mbvq_window.h"
#include "mbview_qt_test_axes.h"

/* mbview_qt_test_core.c */
extern "C" bool mbview_qt_test_project(size_t instance);
extern "C" void mbview_qt_test_unproject(size_t instance);
extern "C" bool mbview_qt_test_unprojected_position(size_t instance);
extern "C" void mbview_qt_test_uncolor(size_t instance);
extern "C" bool mbview_qt_test_colored(size_t instance);
extern "C" double mbview_qt_test_overlay_value(size_t instance, int i, int j);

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
