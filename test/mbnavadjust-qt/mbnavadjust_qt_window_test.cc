/*--------------------------------------------------------------------
 *    The MB-system:  mbnavadjust_qt_window_test.cc  10/11/2026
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
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * Drives the mbnavadjust-qt main window, without a display except with --display.
 * usage: mbnavadjust_qt_window_test project.nvh [screenshot.png]
 *        mbnavadjust_qt_window_test --map project.nvh
 *        mbnavadjust_qt_window_test --display=moves|drag-area|drag-tab|drag-back|drag-quit [--legacy-gl] project.nvh
 *        mbnavadjust_qt_window_test --display=check [--hooks | --expect=api] project.nvh
 * The project needs an inversion and crossings. --map checks the map of View >
 * Visualize Survey in its dock with the null backend, without a display;
 * --display=... does it on the display with QRhi (or the legacy OpenGL
 * backend): the dock moved by code (moves), or dragged by its title bar and
 * dropped beside the Project dock, as a tab of the Messages dock, or where Qt
 * refuses the drop, each drop followed by a project close (drag-area,
 * drag-tab, drag-back), or Quit during a drag (drag-quit). --display=check
 * makes the start-up check of the program's main (check_renderer() right
 * after the QApplication), then opens the map and compares the API of its
 * view with the check's: with --hooks on a scripted platform, otherwise on
 * this one, where --expect names the API the check must choose (metal,
 * d3d11, d3d12, vulkan or opengl). It is run by hand (not by ctest). All
 * need the project grids (mbnavadjustmerge --update-grids).
 */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRubberBand>
#include <QScreen>
#include <QStyle>
#include <QTime>
#include <QTableView>
#include <QTimer>
#include <QWindow>

#include <QDockWidget>
#include <QKeyEvent>
#include <QMessageBox>
#ifdef MBVQ_HAVE_RHI
#include <QRhiWidget>
#endif

#include "NavAdjustWindow.h"
#include "mb_define.h"
#include "mb_status.h"
#include "mbnaq_controller.h"
#include "mbnaq_core.h"
#include "mbnaq_plots.h"
#include "mbnaq_terminal.h"
#include "mbnaq_views.h"
#include "mbnaq_widgets.h"
#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_choice.h"
#include "mbvq_window.h"
#ifdef MBVQ_HAVE_RHI
#include "mbvq_rhi.h"
#endif

using namespace mbnaq;

static int failures = 0;

static void check(bool ok, const char *what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok)
    failures++;
}

static void check(bool ok, const std::string &what) { check(ok, what.c_str()); }

static std::string statusLine(Session &session, const char *start) {
  for (const std::string &line : session.statusLines()) {
    if (line.rfind(start, 0) == 0)
      return line;
  }
  return std::string();
}

/* the Offline text is the only grey in the contour plot */
static int greyPixels(const QImage &image) {
  int count = 0;
  for (int y = 0; y < image.height(); y++) {
    for (int x = 0; x < image.width(); x++) {
      const QRgb pixel = image.pixel(x, y);
      if (qRed(pixel) == qGreen(pixel) && qGreen(pixel) == qBlue(pixel) && qRed(pixel) > 110 && qRed(pixel) < 210)
        count++;
    }
  }
  return count;
}

/*--------------------------------------------------------------------*/
/* The map of View > Visualize Survey in the dock "mapDock" (--map and
   --display=...). The map of mbnavadjust-qt is mbview instance 0. */

static void spin(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

/* every mode ends after this even if it hangs; the lines printed so far come out first */
static void startWatchdog(int seconds, const char *mode) {
  std::thread([seconds, mode] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    fflush(stdout);
    fprintf(stderr, "mbnavadjust_qt_window_test %s: watchdog, stopped after %d s\n", mode, seconds);
    /* in the default mode the output goes through the terminal capture, whose thread needs a moment */
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::_Exit(4);
  }).detach();
}

/* the map's windows of its own (MapWindow), all or only those shown */
static int mapWindows(bool shownOnly) {
  int count = 0;
  for (QWidget *top : QApplication::topLevelWidgets()) {
    if (dynamic_cast<mbvq::MapWindow *>(top) != nullptr && (!shownOnly || top->isVisible()))
      count++;
  }
  return count;
}

/* a dock on screen in the window: not hidden, and not a tab behind another
   (Qt moves those out of the window, to negative coordinates) */
static bool shown(const QMainWindow &window, const QDockWidget *dock) {
  return dock->isVisible() && window.rect().intersects(dock->geometry());
}

/* a point in the title bar of a dock without a title bar widget, in the
   dock's coordinates */
static QPoint titlePoint(QDockWidget *dock) {
  const int margin = dock->style()->pixelMetric(QStyle::PM_DockWidgetTitleMargin, nullptr, dock);
  return QPoint(dock->width() / 2, (QFontMetrics(dock->font()).height() + 2 * margin) / 2);
}

static void sendMouse(QWidget *receiver, QEvent::Type type, const QPoint &global, Qt::MouseButton button,
                      Qt::MouseButtons buttons) {
  QMouseEvent event(type, receiver->mapFromGlobal(QPointF(global)), QPointF(global), button, buttons, Qt::NoModifier);
  QApplication::sendEvent(receiver, &event);
}

/* the paint events of a widget (the map view) */
class PaintCounter : public QObject {
 public:
  int paints = 0;

 protected:
  bool eventFilter(QObject *, QEvent *event) override {
    if (event->type() == QEvent::Paint)
      paints++;
    return false;
  }
};

/* the width that the minimum widths of the crossing editor and the Project
   dock leave the map's dock: the three widths now less the two minimums */
static int mapRoom(NavAdjustWindow &window, QDockWidget *projectDock, QDockWidget *dock) {
  return window.editor()->width() + projectDock->width() + dock->width() - window.editor()->minimumSizeHint().width() -
         projectDock->minimumSizeHint().width();
}

/* --map: the first map in its dock, its Dismiss, a second map in the same
   dock, and the project closed with the map open; false where the map is not
   the widget of its dock, which the later steps need */
static bool mapChecks(NavAdjustWindow &window, ProjectController &controller, const char *project) {
  Session &session = controller.session();
  controller.openProject(project);
  controller.waitUntilIdle();
  QApplication::processEvents();
  QAction *visualize = window.action("pushButton_visualize");
  check(session.selection().projectIsOpen && visualize->isEnabled(), "map: Visualize Survey is offered on a project with grids");
  check(window.mapDock() == nullptr && window.findChild<QDockWidget *>("mapDock") == nullptr,
        "map: no map dock before the first map");

  QDockWidget *projectDock = window.findChild<QDockWidget *>("projectDock");
  const int editorWidth = window.editor()->width();
  const int projectWidth = projectDock->width();
  visualize->trigger();
  QApplication::processEvents();
  mbvq::MapWidget *map = mbvq::map_widget(0);
  QDockWidget *dock = window.findChild<QDockWidget *>("mapDock");
  check(session.visualizationOpen() && map != nullptr, "map: Visualize Survey opens the map");
  check(dock != nullptr && dock == window.mapDock() && map != nullptr && dock->widget() == map && mbvq::window(0) == map,
        "map: the map is the widget of the dock mapDock");
  if (dock == nullptr || map == nullptr || dock->widget() != map)
    return false;
  check(mapWindows(false) == 0 && map->window() == &window && map->isVisible(),
        "map: no window of its own, the map shown in the main window");
  auto *bar = map->findChild<QMenuBar *>();
  QStringList menus;
  if (bar != nullptr) {
    for (QAction *action : bar->actions())
      menus << action->text();
  }
  check(bar != nullptr && bar->isVisible() && !bar->isNativeMenuBar() &&
            menus == QStringList({"View", "Controls", "Mouse", "Action", "Dismiss"}),
        "map: its menus View, Controls, Mouse, Action and Dismiss in a bar inside the dock");
  check(!dock->windowTitle().isEmpty() && dock->windowTitle() == map->title().trimmed(), "map: the dock takes the map's title");
  check(window.dockWidgetArea(dock) == Qt::RightDockWidgetArea && dock->x() > window.editor()->geometry().right(),
        "map: the dock is right of the crossing editor");
  printf("note map: before the map the editor %d px wide, the Project dock %d px; with it %d px and %d px, the map's dock "
         "%d px (the editor at least %d px, the Project dock %d px, the map %d px)\n",
         editorWidth, projectWidth, window.editor()->width(), projectDock->width(), dock->width(),
         window.editor()->minimumSizeHint().width(), projectDock->minimumSizeHint().width(), dock->minimumSizeHint().width());
  /* the placement asks for half the editor's width; Qt gives it where the
     minimum widths of the editor and the Project dock leave that much room,
     else the room they leave (on Linux at the window's default size), never
     less than the dock's own minimum */
  const int room = mapRoom(window, projectDock, dock);
  const int expected = std::max(dock->minimumSizeHint().width(), std::min(editorWidth / 2, room));
  printf("note map: the minimum widths leave the map's dock %d px, %d px expected\n", room, expected);
  check(std::abs(dock->width() - expected) <= 8, "map: the dock at half the editor's width, or at what the minimum widths leave");
  const int mapWidth = dock->width();
  const int projectWidthWithMap = projectDock->width();
  const auto *floatButton = dock->findChild<QAbstractButton *>("qt_dockwidget_floatbutton");
  const auto *closeButton = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton");
  check(dock->features() == QDockWidget::DockWidgetMovable && !dock->isFloating() &&
            (floatButton == nullptr || floatButton->isHidden()) && (closeButton == nullptr || closeButton->isHidden()),
        "map: the dock moves, and has neither a float nor a close button");

  /* a double click on its title floats a floatable dock: the Messages dock
     shows that the clicks reach the title */
  QDockWidget *logDock = window.findChild<QDockWidget *>("logDock");
  for (QDockWidget *target : {logDock, dock}) {
    const QPoint at = target->mapToGlobal(titlePoint(target));
    sendMouse(target, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
    sendMouse(target, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
    sendMouse(target, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
    sendMouse(target, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
    QApplication::processEvents();
  }
  check(logDock->isFloating(), "map: a double click on the title of the Messages dock floats it");
  logDock->setFloating(false);
  check(!dock->isFloating() && !dock->isWindow() && dock->parentWidget() == &window,
        "map: the same double click on the title of the map's dock leaves it docked");
  check(!dock->toggleViewAction()->isEnabled(), "map: the dock menu of the window cannot hide the map's dock");
  check(!visualize->isEnabled(), "map: Visualize Survey is not offered while the map is open");
  const QString title = map->title();
  map->setTitle(QStringLiteral("MBnavadjust: renamed\n"));
  check(dock->windowTitle() == QStringLiteral("MBnavadjust: renamed"), "map: the dock's title follows the map's title");
  map->setTitle(title);

  /* the map's Dismiss */
  QPointer<mbvq::MapWidget> first(map);
  QAction *dismiss = nullptr;
  if (!map->menus().isEmpty() && !map->menus().last()->actions().isEmpty())
    dismiss = map->menus().last()->actions().first();
  check(dismiss != nullptr && dismiss->text() == QStringLiteral("Dismiss"), "map: the Dismiss menu has its Dismiss item");
  if (dismiss != nullptr)
    dismiss->trigger();
  QApplication::processEvents();
  check(!session.visualizationOpen() && mbvq::map_widget(0) == nullptr && dock->isHidden() && visualize->isEnabled(),
        "map: Dismiss closes the map, hides its dock and offers Visualize Survey again");

  /* a second map in the same dock */
  const int editorWidth2 = window.editor()->width();
  visualize->trigger();
  QApplication::processEvents();
  mbvq::MapWidget *second = mbvq::map_widget(0);
  check(second != nullptr && first.isNull() && dock->widget() == second && !dock->isHidden() &&
            window.findChildren<QDockWidget *>("mapDock").size() == 1 && mapWindows(false) == 0,
        "map: a second Visualize Survey opens a new map in the same dock, the first map deleted");
  printf("note map: before the second map the editor %d px wide; with it %d px, the Project dock %d px, the map's dock "
         "%d px\n",
         editorWidth2, window.editor()->width(), projectDock->width(), dock->width());
  check(window.dockWidgetArea(dock) == Qt::RightDockWidgetArea && std::abs(dock->width() - mapWidth) <= 2 &&
            std::abs(projectDock->width() - projectWidthWithMap) <= 2,
        "map: the second map comes back at the first map's width, the Project dock as wide as with the first");

  /* closing the project removes the map */
  controller.closeProject();
  QApplication::processEvents();
  check(!session.visualizationOpen() && mbvq::map_widget(0) == nullptr && dock->isHidden(),
        "map: closing the project removes the map and hides its dock");
  return true;
}

static int mapMode(const char *project, char *program) {
  startWatchdog(120, "--map");
  /* the null backend draws nothing and needs no display; chosen before the
     QApplication */
  mbvq::set_backend(mbvq::Backend::Null);
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    qputenv("QT_QPA_PLATFORM", "offscreen");
  int qt_argc = 1;
  char *qt_argv[] = {program, nullptr};
  QApplication app(qt_argc, qt_argv);
  QApplication::setQuitOnLastWindowClosed(false);
  mbvq::start(0);
  ProjectController *controller = ProjectController::create();
  Session &session = controller->session();
  QPointer<mbvq::MapWidget> last;
  {
    NavAdjustWindow window(*controller, false);
    window.show();
    QApplication::processEvents();
    if (!mapChecks(window, *controller, project)) {
      /* the steps below need the map in its dock: with the project still
         open the next open would fail and wait on two message boxes, so the
         mode ends here, as its watchdog does */
      printf("%d failures\n", failures);
      fflush(stdout);
      std::_Exit(1);
    }

    /* a map still open when the window is deleted */
    controller->openProject(project);
    controller->waitUntilIdle();
    QApplication::processEvents();
    window.action("pushButton_visualize")->trigger();
    QApplication::processEvents();
    last = mbvq::map_widget(0);
    check(!last.isNull() && window.mapDock() != nullptr && window.mapDock()->widget() == last,
          "map: a map is open in the dock as the window is deleted");
  }
  check(session.selection().projectIsOpen && !session.visualizationOpen() && mbvq::map_widget(0) == nullptr && last.isNull(),
        "map: the window deleted with the map open dismissed the map first");

  /* the deleted window cleared its placement: a map has a window of its own */
  session.visualize();
  QApplication::processEvents();
  check(session.visualizationOpen() && mapWindows(true) == 1, "map: without the window the map has a window of its own again");
  session.dismissVisualization();
  QApplication::processEvents();
  check(!session.visualizationOpen() && mapWindows(true) == 0, "map: that window closes with Dismiss");

  /* a new window places the next map in its own dock. The window 1900 px
     wide with the Project dock 800 px, where half the editor's width fits
     beside the minimum widths: the first map takes half the editor's width,
     and a map after its Dismiss comes back at its width */
  {
    NavAdjustWindow window(*controller, false);
    QDockWidget *projectDock = window.findChild<QDockWidget *>("projectDock");
    window.resize(1900, 950);
    window.resizeDocks({projectDock}, {800}, Qt::Horizontal);
    window.show();
    QApplication::processEvents();
    const int editorWidth = window.editor()->width();
    const int projectWidth = projectDock->width();
    window.action("pushButton_visualize")->trigger();
    QApplication::processEvents();
    check(window.mapDock() != nullptr && mbvq::map_widget(0) != nullptr && window.mapDock()->widget() == mbvq::map_widget(0),
          "map: a new window places the next map in its own dock");
    QDockWidget *dock = window.mapDock();
    const int room = dock != nullptr ? mapRoom(window, projectDock, dock) : 0;
    const int mapWidth = dock != nullptr ? dock->width() : 0;
    const int projectWidthWithMap = projectDock->width();
    printf("note map: in the window 1900 px wide before the map the editor %d px, the Project dock %d px; with it %d px and "
           "%d px, the map's dock %d px (the minimum widths leave it %d px)\n",
           editorWidth, projectWidth, window.editor()->width(), projectWidthWithMap, mapWidth, room);
    check(dock != nullptr && editorWidth / 2 + 8 <= room && std::abs(mapWidth - editorWidth / 2) <= 8,
          "map: in the window 1900 px wide the first map takes half the editor's width");
    QPointer<mbvq::MapWidget> first(mbvq::map_widget(0));
    if (!first.isNull() && !first->menus().isEmpty() && !first->menus().last()->actions().isEmpty())
      first->menus().last()->actions().first()->trigger();
    QApplication::processEvents();
    window.action("pushButton_visualize")->trigger();
    QApplication::processEvents();
    printf("note map: there the next map's dock %d px, the Project dock %d px\n", dock != nullptr ? dock->width() : 0,
           projectDock->width());
    check(dock != nullptr && first.isNull() && mbvq::map_widget(0) != nullptr && dock->widget() == mbvq::map_widget(0) &&
              std::abs(dock->width() - mapWidth) <= 2 && std::abs(projectDock->width() - projectWidthWithMap) <= 2,
          "map: there the map after a Dismiss comes back at the first map's width, the Project dock as wide as with it");
    window.close();
    QApplication::processEvents();
    check(!session.selection().projectIsOpen && !session.visualizationOpen() && mbvq::map_widget(0) == nullptr,
          "map: closing the window closes the project and the map");
  }
  delete controller;
  printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}

/* --display=...: opens the project if it is closed and the map, and waits
   until the map's view painted in the main window (up to 20 s) */
static QWidget *openMap(NavAdjustWindow &window, ProjectController &controller, const char *project, PaintCounter &counter,
                        const std::string &what) {
  if (!controller.session().selection().projectIsOpen) {
    controller.openProject(project);
    controller.waitUntilIdle();
    QApplication::processEvents();
  }
  window.action("pushButton_visualize")->trigger();
  /* the view is made by the trigger: its paint events are counted from here */
  QWidget *view = mbvq::map_view(0);
  if (view == nullptr) {
    check(false, what + " (no map view)");
    return nullptr;
  }
  counter.paints = 0;
  view->installEventFilter(&counter);
  QElapsedTimer timer;
  timer.start();
  bool drawn = false;
  while (!drawn && timer.elapsed() < 20000) {
    spin(20);
#ifdef MBVQ_HAVE_RHI
    drawn = counter.paints > 0 && (!mbvq::view_state(view).rhi_view || mbvq::view_state(view).drawn);
#else
    drawn = counter.paints > 0;
#endif
  }
  QDockWidget *dock = window.mapDock();
  check(drawn && dock != nullptr && dock->widget() == mbvq::map_widget(0) && view->window() == &window && shown(window, dock),
        what + " (" + std::to_string(counter.paints) + " paint events)");
  return view;
}

/* waits until the view painted again (up to ms) */
static bool paintedAgain(PaintCounter &counter, int before, int ms) {
  QElapsedTimer timer;
  timer.start();
  while (counter.paints <= before && timer.elapsed() < ms)
    spin(20);
  return counter.paints > before;
}

static char areaName(Qt::DockWidgetArea area) {
  switch (area) {
  case Qt::LeftDockWidgetArea:
    return 'L';
  case Qt::RightDockWidgetArea:
    return 'R';
  case Qt::TopDockWidgetArea:
    return 'T';
  case Qt::BottomDockWidgetArea:
    return 'B';
  default:
    return '-';
  }
}

/* where the main window shows the drop gap of a dock drag (its rubber band),
   beside the central widget (L, R, T, B) or over it (C); - while none is
   shown (also while the docks move to make room) */
static char gapArea(const QMainWindow &window) {
  const QRect centre = window.centralWidget()->geometry();
  for (const QRubberBand *band : window.findChildren<QRubberBand *>(Qt::FindDirectChildrenOnly)) {
    if (!band->isVisible())
      continue;
    const QRect gap = band->geometry();
    if (gap.bottom() < centre.top())
      return 'T';
    if (gap.top() > centre.bottom())
      return 'B';
    if (gap.right() < centre.left())
      return 'L';
    if (gap.left() > centre.right())
      return 'R';
    return 'C';
  }
  return '-';
}

/* what a drag of the map's dock by its title bar did, up to the project
   close right after the drop */
struct DragEnd {
  bool started = false;     /* Qt's dock drag began: the dock left the main window */
  bool viewFloated = false; /* the map view was in the dock's own window then */
  int floatPaints = 0;      /* its paint events there */
  QPoint first, last;       /* the dock's top-left (global) after the first and the last move */
  std::string gaps;         /* the drop gap after each move and before the release (gapArea) */
  bool released = false;
  int plugPaints = -1;      /* the view's paint events when the dock was docked again */
  bool closed = false;      /* the project closed after the drop */
  /* at that close */
  bool plugged = false;
  bool viewInWindow = false;
  int paintsBetween = -1;
  Qt::DockWidgetArea area = Qt::NoDockWidgetArea;
  bool tabbedWithLog = false;
  bool aboveProject = false; /* in the same dock area as the Project dock, above it */
  QSize size;
  bool mapShown = false;
  bool logShown = false;
};

/* an application event filter: calls close once, when it is set, at the
   first update request (of any widget or window) or expose or paint event of
   a window, so before any window paints from the event loop */
class CloseBeforePaint : public QObject {
 public:
  std::function<void()> close;

 protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    const QEvent::Type type = event->type();
    const bool beforePaint =
        type == QEvent::UpdateRequest || (watched->isWindowType() && (type == QEvent::Expose || type == QEvent::Paint));
    if (beforePaint && close) {
      const std::function<void()> once = std::move(close);
      close = nullptr;
      once();
    }
    return false;
  }
};

/* press on the dock's title bar, moves beyond the drag distance to target
   (in the main window's coordinates), a pause, the release there; when the
   drop has docked the dock again, the project closes right after it, at the
   first moment the event loop could paint. Qt shows the dock again before it
   reports the docking, and a shown QRhiWidget paints at once (on its Show
   event, again where the drop resizes it), so by then the view has painted
   in the main window: the order that crashed Qt 6 with the docks of
   mbview-qt (a view deleted after its dock was docked again while hidden,
   before it painted again) cannot follow a drop */
static std::shared_ptr<DragEnd> dragAndClose(NavAdjustWindow &window, QDockWidget *dock, QWidget *view, PaintCounter &counter,
                                             const QPoint &target, ProjectController &controller, QDockWidget *logDock) {
  auto end = std::make_shared<DragEnd>();
  const QPoint press = dock->mapToGlobal(titlePoint(dock));
  const QPoint goal = window.mapToGlobal(target);
  const int distance = QApplication::startDragDistance() + 8;
  const QPoint start = press + QPoint(goal.x() < press.x() ? -distance : distance, 0);
  printf("info\tthe drag: press at (%d,%d), first move %d px, release at (%d,%d) (global)\n", press.x(), press.y(), distance,
         goal.x(), goal.y());
  sendMouse(dock, QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton);
  int paints = counter.paints;
  const int steps = 12;
  for (int i = 0; i <= steps; i++) {
    sendMouse(dock, QEvent::MouseMove, start + (goal - start) * i / steps, Qt::NoButton, Qt::LeftButton);
    if (i == 0) {
      end->started = dock->isWindow() && dock->isFloating();
      end->first = dock->pos();
      paints = counter.paints;
    }
    spin(40);
    if (dock->isWindow() && view->window() == dock)
      end->viewFloated = true;
    end->gaps += gapArea(window);
  }
  spin(300);
  end->gaps += gapArea(window);
  end->last = dock->pos();
  end->floatPaints = counter.paints - paints;
  QPointer<QWidget> viewAlive(view);
  CloseBeforePaint closer;
  qApp->installEventFilter(&closer);
  QMetaObject::Connection docked = QObject::connect(
      dock, &QDockWidget::topLevelChanged, &window,
      [&window, dock, viewAlive, &counter, &controller, logDock, end, &closer](bool floating) {
        if (floating || !end->released || end->plugPaints >= 0)
          return;
        end->plugPaints = counter.paints;
        closer.close = [&window, dock, viewAlive, &counter, &controller, logDock, end] {
          end->closed = true;
          end->paintsBetween = counter.paints - end->plugPaints;
          end->plugged = !dock->isWindow() && dock->parentWidget() == &window;
          end->viewInWindow = !viewAlive.isNull() && viewAlive->window() == &window;
          end->area = window.dockWidgetArea(dock);
          end->size = dock->size();
          end->tabbedWithLog = window.tabifiedDockWidgets(dock).contains(logDock);
          QDockWidget *projectDock = window.findChild<QDockWidget *>("projectDock");
          end->aboveProject = projectDock != nullptr && window.dockWidgetArea(projectDock) == end->area &&
                              dock->geometry().bottom() < projectDock->geometry().top();
          end->mapShown = shown(window, dock);
          end->logShown = shown(window, logDock);
          controller.closeProject();
        };
      });
  end->released = true;
  sendMouse(dock, QEvent::MouseButtonRelease, goal, Qt::LeftButton, Qt::NoButton);
  QElapsedTimer timer;
  timer.start();
  while (!end->closed && timer.elapsed() < 5000)
    spin(5);
  QObject::disconnect(docked);
  qApp->removeEventFilter(&closer);
  return end;
}

static int displayMode(int argc, char **argv) {
  const char *mode = argv[1] + std::strlen("--display=");
  const bool moves = std::strcmp(mode, "moves") == 0;
  const bool dragArea = std::strcmp(mode, "drag-area") == 0;
  const bool dragTab = std::strcmp(mode, "drag-tab") == 0;
  const bool dragBack = std::strcmp(mode, "drag-back") == 0;
  const bool dragQuit = std::strcmp(mode, "drag-quit") == 0;
  bool legacy = false;
  const char *project = nullptr;
  for (int i = 2; i < argc; i++) {
    if (std::strcmp(argv[i], "--legacy-gl") == 0)
      legacy = true;
    else
      project = argv[i];
  }
  if (project == nullptr || !(moves || dragArea || dragTab || dragBack || dragQuit)) {
    fprintf(stderr, "usage: %s --display=moves|drag-area|drag-tab|drag-back|drag-quit [--legacy-gl] project.nvh\n", argv[0]);
    return 2;
  }
  const mbvq::Backend backend = legacy ? mbvq::Backend::LegacyGL : mbvq::Backend::Rhi;
  if (!mbvq::backend_built(backend)) {
    printf("skipped: this build has no %s drawing\n", legacy ? "legacy OpenGL" : "QRhi");
    return 77;
  }
  startWatchdog(120, mode);
  mbvq::set_backend(backend);
  int qt_argc = 1;
  QApplication app(qt_argc, argv);
  /* the window's Quit is a step of the test, not its end */
  QApplication::setQuitOnLastWindowClosed(false);
  mbvq::start(0);
  ProjectController *controller = ProjectController::create();
  Session &session = controller->session();
  const std::string m = std::string("display ") + mode + ": ";
  {
    NavAdjustWindow window(*controller, false);
    window.show();
    window.raise();
    window.activateWindow();
    QElapsedTimer timer;
    timer.start();
    while ((window.windowHandle() == nullptr || !window.windowHandle()->isExposed()) && timer.elapsed() < 5000)
      spin(20);
    printf("info\t%s, window exposed %d, pixel ratio %.2f, drag distance %d px\n", legacy ? "legacy OpenGL" : "QRhi",
           window.windowHandle() != nullptr && window.windowHandle()->isExposed() ? 1 : 0, window.devicePixelRatioF(),
           QApplication::startDragDistance());
    QDockWidget *logDock = window.findChild<QDockWidget *>("logDock");
    PaintCounter counter;
    QWidget *view = openMap(window, *controller, project, counter, m + "the map docked, painted in the main window");
    QDockWidget *dock = window.mapDock();
    if (view != nullptr && dock != nullptr && logDock != nullptr) {
      check(window.dockWidgetArea(dock) == Qt::RightDockWidgetArea, m + "the map's dock in the right dock area");
      if (moves) {
        /* moved by code, the dock stays in the main window */
        const int before = counter.paints;
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        const bool painted = paintedAgain(counter, before, 5000);
        check(window.dockWidgetArea(dock) == Qt::LeftDockWidgetArea && view->window() == &window && painted,
              m + "moved to the left dock area by code; its view in the main window paints");
        window.tabifyDockWidget(logDock, dock);
        logDock->raise();
        spin(500);
        check(window.tabifiedDockWidgets(dock).contains(logDock) && shown(window, logDock) && !shown(window, dock) &&
                  view->window() == &window,
              m + "tabbed with Messages and left behind it, its view in the main window");
        printf("info\tthe window %dx%d with the map as a tab of Messages (the screen's free area %dx%d)\n", window.width(),
               window.height(), window.screen()->availableGeometry().width(),
               window.screen()->availableGeometry().height());
        controller->closeProject();
        QApplication::processEvents();
        check(!session.visualizationOpen() && mbvq::map_widget(0) == nullptr && dock->isHidden(),
              m + "the project closed with the map behind Messages: the map removed");
        spin(500);
        check(shown(window, logDock), m + "Messages shown after the map went");
        view = openMap(window, *controller, project, counter, m + "the next map painted in the main window");
        check(window.tabifiedDockWidgets(dock).contains(logDock) && shown(window, dock) && !shown(window, logDock),
              m + "the next map comes back as the shown tab beside Messages");
      }
      else if (dragQuit) {
        /* Quit during a drag (the window's Quit action triggered, as its
           shortcut would; no key is pressed): the project and the map close
           while the dock and its view are out of the main window, then the
           button comes up */
        const QPoint press = dock->mapToGlobal(titlePoint(dock));
        const int distance = QApplication::startDragDistance() + 8;
        sendMouse(dock, QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton);
        const int before = counter.paints;
        for (int i = 1; i <= 4; i++) {
          sendMouse(dock, QEvent::MouseMove, press - QPoint(distance * i, 0), Qt::NoButton, Qt::LeftButton);
          spin(40);
        }
        spin(300);
        check(dock->isWindow() && view->window() == dock && counter.paints > before,
              m + "Qt's dock drag started: the dock and its view in a window of their own, the view painted there");
        window.action("pushButton_quit")->trigger();
        QApplication::processEvents();
        check(!window.isVisible() && !session.selection().projectIsOpen && !session.visualizationOpen() &&
                  mbvq::map_widget(0) == nullptr && dock->isHidden(),
              m + "Quit during the drag closes the window, the project and the map");
        sendMouse(dock, QEvent::MouseButtonRelease, press - QPoint(distance * 4, 0), Qt::LeftButton, Qt::NoButton);
        spin(500);
        check(QWidget::mouseGrabber() == nullptr, m + "the release ends the drag");
      }
      else {
        /* the drop point, from the layout before the drag. Qt refuses a drop
           where the docks would not fit, and the dock goes back: at the
           window's size the crossing editor's minimum height leaves the top
           and bottom dock areas less than the map's, but beside the Project
           dock there is room. So the map goes above the Project dock, in the
           left dock area (drag-area), or onto the Messages dock as a tab,
           Messages moved below the Project dock first (drag-tab); drag-back
           releases it over the top dock area above the editor, where Qt
           refuses it. */
        QDockWidget *projectDock = window.findChild<QDockWidget *>("projectDock");
        printf("info\tthe window %dx%d; minimum sizes: the map's dock %dx%d, the editor %dx%d, Messages %dx%d, "
               "Project %dx%d\n",
               window.width(), window.height(), dock->minimumSizeHint().width(), dock->minimumSizeHint().height(),
               window.editor()->minimumSizeHint().width(), window.editor()->minimumSizeHint().height(),
               logDock->minimumSizeHint().width(), logDock->minimumSizeHint().height(),
               projectDock->minimumSizeHint().width(), projectDock->minimumSizeHint().height());
        if (dragTab) {
          window.splitDockWidget(projectDock, logDock, Qt::Vertical);
          spin(500);
          check(window.dockWidgetArea(logDock) == Qt::LeftDockWidgetArea && shown(window, logDock),
                m + "Messages moved below the Project dock by code");
        }
        const QRect projectRect = projectDock->geometry();
        const QRect editorRect = window.editor()->geometry();
        const QPoint target = dragArea  ? QPoint(projectRect.center().x(), projectRect.top() + projectRect.height() / 12)
                              : dragTab ? logDock->geometry().center()
                                        : QPoint(editorRect.center().x(), editorRect.top() + 20);
        const QSize before = dock->size();
        const std::shared_ptr<DragEnd> end = dragAndClose(window, dock, view, counter, target, *controller, logDock);
        printf("info\tthe dock's top-left (global) at (%d,%d) after the first move, (%d,%d) after the last; the drop "
               "gap after each move and before the release %s; %d paint events of the view in the dock's own window; "
               "at the close the dock in %c, %d paint events of the view after the docking\n",
               end->first.x(), end->first.y(), end->last.x(), end->last.y(), end->gaps.c_str(), end->floatPaints,
               areaName(end->area), end->paintsBetween);
        check(end->started, m + "Qt's dock drag started: the dock left the main window as a window of its own");
        check(end->viewFloated && end->floatPaints > 0, m + "the view painted in the dock's own window during the drag");
        check(end->closed, m + "the drop docked the dock again, and the project closed right after it");
        check(end->plugged && end->viewInWindow, m + "after the drop the dock and its view are in the main window");
        if (dragArea)
          check(end->area == Qt::LeftDockWidgetArea && end->aboveProject && end->mapShown,
                m + "the dock ended in the left dock area above the Project dock, where it was released");
        else if (dragTab)
          check(end->area == Qt::LeftDockWidgetArea && end->tabbedWithLog && end->mapShown && !end->logShown,
                m + "the dock ended as a tab of the Messages dock, the map's tab shown");
        else
          check(end->area == Qt::RightDockWidgetArea && !end->gaps.empty() && end->gaps.back() == '-' &&
                    end->size == before && end->mapShown,
                m + "Qt refused the drop (no drop gap at the release): the dock went back, at its size");
        /* Qt painted the view when it showed the dock, before its docking
           signal (see dragAndClose); the refused drop puts the dock back at
           its size, and the close comes before any paint after that signal
           (after the other drops Qt may paint the view again first) */
        if (dragBack)
          check(end->paintsBetween == 0, m + "no paint of the view between Qt's docking signal and the project close");
        if (!end->closed)
          controller->closeProject();
        QApplication::processEvents();
        check(!session.visualizationOpen() && mbvq::map_widget(0) == nullptr && dock->isHidden(),
              m + "the map removed with the project");
        spin(500);
        view = openMap(window, *controller, project, counter, m + "the next map painted in the main window");
        check(dragArea  ? window.dockWidgetArea(dock) == Qt::LeftDockWidgetArea &&
                             dock->geometry().bottom() < projectDock->geometry().top()
              : dragTab ? window.tabifiedDockWidgets(dock).contains(logDock) && shown(window, dock)
                        : window.dockWidgetArea(dock) == Qt::RightDockWidgetArea && shown(window, dock),
              m + "the next map opens where the drop left the dock");
      }
#ifdef MBVQ_HAVE_RHI
      printf("info\tQRhiWidget callbacks the views removed from QRhis they had left (QTBUG-151834): %d\n",
             mbvq::stale_callbacks_removed());
#endif
    }

    /* the window's Quit with the map docked closes the project and the map */
    if (!dragQuit) {
      window.action("pushButton_quit")->trigger();
      QApplication::processEvents();
      check(!window.isVisible() && !session.selection().projectIsOpen && !session.visualizationOpen() &&
                mbvq::map_widget(0) == nullptr,
            m + "Quit with the map docked closes the window, the project and the map");
    }
    spin(300);
  }
  delete controller;
  printf("%d failures\n", failures);
  fflush(stdout);
  return failures == 0 ? 0 : 1;
}

/*--------------------------------------------------------------------*/
/* --display=check: the start-up check in the order of the program's main
   (mbnavadjust-qt.cc), then the map, whose view must have the API that the
   check chose. */

#ifdef MBVQ_HAVE_RHI
/* --hooks: a Linux platform whose first API, QRhi's OpenGL, works on a
   software renderer, and whose other steps fail: the check chooses OpenGL,
   with its line about the software renderer, where the platform's own API
   is Metal or Direct3D 11 */
static mbvq::ProbeResult scriptedProbe(mbvq::RhiApi api, bool software) {
  mbvq::ProbeResult result;
  result.api = api;
  result.software = software;
  if (api == mbvq::RhiApi::OpenGL) {
    result.made = result.works = result.cpu_device = true;
    result.device = "a scripted software renderer";
  }
  else {
    result.reason = "scripted to fail";
  }
  return result;
}

/* the API of a QRhi view made after the check chose this one (Default: the
   platform's, as mbvq_backend_rhi.cc sets it) */
static QRhiWidget::Api widgetApi(mbvq::RhiApi api) {
  switch (api) {
  case mbvq::RhiApi::OpenGL:
    return QRhiWidget::Api::OpenGL;
  case mbvq::RhiApi::Metal:
    return QRhiWidget::Api::Metal;
  case mbvq::RhiApi::Vulkan:
    return QRhiWidget::Api::Vulkan;
  case mbvq::RhiApi::Direct3D11:
    return QRhiWidget::Api::Direct3D11;
  case mbvq::RhiApi::Direct3D12:
    return QRhiWidget::Api::Direct3D12;
  case mbvq::RhiApi::Default:
    break;
  }
#if defined(__APPLE__)
  return QRhiWidget::Api::Metal;
#elif defined(_WIN32)
  return QRhiWidget::Api::Direct3D11;
#else
  return QRhiWidget::Api::OpenGL;
#endif
}

static const char *widgetApiName(QRhiWidget::Api api) {
  switch (api) {
  case QRhiWidget::Api::OpenGL:
    return "OpenGL";
  case QRhiWidget::Api::Metal:
    return "Metal";
  case QRhiWidget::Api::Vulkan:
    return "Vulkan";
  case QRhiWidget::Api::Direct3D11:
    return "Direct3D 11";
  case QRhiWidget::Api::Direct3D12:
    return "Direct3D 12";
  default:
    return "another API";
  }
}
#endif

static int checkMode(int argc, char **argv) {
  bool hooks = false;
  const char *expect = nullptr;
  const char *project = nullptr;
  for (int i = 2; i < argc; i++) {
    if (std::strcmp(argv[i], "--hooks") == 0)
      hooks = true;
    else if (std::strncmp(argv[i], "--expect=", std::strlen("--expect=")) == 0)
      expect = argv[i] + std::strlen("--expect=");
    else
      project = argv[i];
  }
  /* --expect: a QRhi API, named as --renderer names it */
  mbvq::Backend expectedBackend = mbvq::Backend::Null;
  mbvq::RhiApi expected = mbvq::RhiApi::Default;
  const bool named = expect != nullptr && mbvq::parse_renderer(expect, &expectedBackend, &expected) &&
                     expectedBackend == mbvq::Backend::Rhi && expected != mbvq::RhiApi::Default;
  if (project == nullptr || (hooks && expect != nullptr) || (expect != nullptr && !named)) {
    fprintf(stderr, "usage: %s --display=check [--hooks | --expect=metal|d3d11|d3d12|vulkan|opengl] project.nvh\n",
            argv[0]);
    return 2;
  }
#ifndef MBVQ_HAVE_RHI
  printf("skipped: this build has no QRhi drawing\n");
  return 77;
#else
  startWatchdog(120, "check");
  /* the program's choice without --renderer and MB_RENDERER: QRhi with the
     platform's API, the check to follow. This option has no argument copy:
     where the check would start the program again (with
     --renderer=legacy-gl, which this test has no mode for) it ends with
     status 14 instead (mbvq.h) */
  qunsetenv("MB_RENDERER");
  const mbvq::RendererOption option{};
  mbvq::choose_backend(option, true);
  int status = EXIT_SUCCESS;
  const std::string m = std::string("display check") + (hooks ? " with hooks" : "") + ": ";
  {
    int qt_argc = 1;
    QApplication app(qt_argc, argv);
    /* the window's Quit is a step of the test, not its end */
    QApplication::setQuitOnLastWindowClosed(false);
    mbvq::StartDecision scripted;
    if (hooks) {
      mbvq::CheckHooks replacements;
      replacements.replace_rhi_platform = true;
      replacements.rhi_platform = true;
      replacements.replace_platform = true;
      replacements.platform = mbvq::Platform::Linux;
      replacements.probe = scriptedProbe;
      mbvq::set_check_hooks(replacements);
      /* what the check is to decide with these hooks (decide_start() is pure) */
      mbvq::StartInput input;
      input.platform = replacements.platform;
      input.legacy_built = mbvq::backend_built(mbvq::Backend::LegacyGL);
      input.rhi_platform = true;
      input.possible = mbvq::rhi_api_possible;
      input.probeable = mbvq::rhi_backend::probe_built;
      input.probe = scriptedProbe;
      scripted = mbvq::decide_start(input);
      expected = scripted.api;
      check(scripted.action == mbvq::StartAction::Draw && scripted.api == mbvq::RhiApi::OpenGL,
            m + "the hooks' decision is a draw with QRhi's OpenGL");
    }
    /* right after the QApplication and before any widget, as in the program */
    check(QApplication::topLevelWidgets().isEmpty(), m + "no widget before the check");
    const mbvq::StartNext next = mbvq::check_renderer(option, 0, &status);
    const mbvq::RhiApi chosen = mbvq::rhi_api();
    printf("info\tthe check: %s, status %d, %d probe calls, the views' API %s\n",
           next == mbvq::StartNext::Go ? "go" : "end", status, mbvq::check_probe_calls(), mbvq::rhi_api_name(chosen));
    check(next == mbvq::StartNext::Go && status == EXIT_SUCCESS, m + "the check lets the program open its window");
    if (hooks)
      check(chosen == expected && mbvq::check_probe_calls() == static_cast<int>(scripted.probes.size()),
            m + "the views' API is the hooks' decision, after as many probes");
    else if (named)
      check(chosen == expected, m + "the views' API is " + mbvq::rhi_api_name(expected));
    if (next == mbvq::StartNext::Go) {
      mbvq::start(0);
      ProjectController *controller = ProjectController::create();
      Session &session = controller->session();
      {
        NavAdjustWindow window(*controller, false);
        /* as in the program: a QRhi view whose window has no QRhi brings one
           message over the window */
        mbvq::set_failure_parent(&window);
        window.show();
        window.raise();
        window.activateWindow();
        controller->openProject(project);
        controller->waitUntilIdle();
        QApplication::processEvents();
        window.action("pushButton_visualize")->trigger();
        /* the view is made by the trigger: its paint events are counted from
           here, up to its first frame, or its failure label where its API
           cannot draw here (QRhi's OpenGL on macOS), or 20 s */
        QWidget *view = mbvq::map_view(0);
        auto *rhiView = qobject_cast<QRhiWidget *>(view);
        PaintCounter counter;
        if (view != nullptr)
          view->installEventFilter(&counter);
        QElapsedTimer timer;
        timer.start();
        bool painted = false;
        while (view != nullptr && !painted && timer.elapsed() < 20000) {
          spin(20);
          painted = counter.paints > 0 && (mbvq::view_state(view).drawn || mbvq::view_state(view).failure_shown);
        }
        check(rhiView != nullptr && window.mapDock() != nullptr && window.mapDock()->widget() == mbvq::map_widget(0) &&
                  view->window() == &window,
              m + "the map's view is a QRhi view, docked in the main window");
        if (rhiView != nullptr) {
          const mbvq::ViewState state = mbvq::view_state(view);
          printf("info\tthe map's view: %s, %d paint events in %lld ms, a frame drawn %d, its failure label shown %d\n",
                 widgetApiName(rhiView->api()), counter.paints, static_cast<long long>(timer.elapsed()),
                 state.drawn ? 1 : 0, state.failure_shown ? 1 : 0);
          check(rhiView->api() == widgetApi(chosen), m + "the map's view has the API that the check chose");
          check(painted, m + "the map's view painted: a frame, or its failure label");
          /* the program's message comes only where the window has no QRhi
             for the view (renderFailed, mbvq.h), not for a view whose
             renderer cannot be made in a window that has one (QRhi's OpenGL
             on macOS): counted, not checked, and closed */
          spin(500);
          int boxes = 0;
          for (QMessageBox *box : window.findChildren<QMessageBox *>()) {
            if (box->isVisible()) {
              boxes++;
              box->close();
            }
          }
          printf("info\tmessage windows over the main window: %d\n", boxes);
        }
        window.action("pushButton_quit")->trigger();
        QApplication::processEvents();
        check(!window.isVisible() && !session.selection().projectIsOpen && !session.visualizationOpen() &&
                  mbvq::map_widget(0) == nullptr,
              m + "Quit closes the window, the project and the map");
        spin(300);
      }
      delete controller;
    }
  }
  printf("%d failures\n", failures);
  fflush(stdout);
  return failures == 0 ? 0 : 1;
#endif
}

int main(int argc, char **argv) {
  /* as mbnavadjust-qt's main() */
  int error = MB_ERROR_NO_ERROR;
  mb_mem_list_disable(0, &error);

  if (argc > 2 && std::strcmp(argv[1], "--map") == 0)
    return mapMode(argv[2], argv[0]);
  if (argc > 2 && std::strcmp(argv[1], "--display=check") == 0)
    return checkMode(argc, argv);
  if (argc > 2 && std::strncmp(argv[1], "--display=", std::strlen("--display=")) == 0)
    return displayMode(argc, argv);
  if (argc < 2) {
    fprintf(stderr, "usage: %s project.nvh [screenshot.png]\n", argv[0]);
    fprintf(stderr, "       %s --map project.nvh\n", argv[0]);
    fprintf(stderr, "       %s --display=moves|drag-area|drag-tab|drag-back|drag-quit [--legacy-gl] project.nvh\n", argv[0]);
    fprintf(stderr, "       %s --display=check [--hooks | --expect=api] project.nvh\n", argv[0]);
    return 2;
  }
  startWatchdog(120, "default");
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  check(OutputCapture::instance().start(), "the terminal output is captured");
  ProjectController *controller = ProjectController::create();
  check(controller != nullptr, "the first controller is made");
  check(ProjectController::create() == nullptr, "a second controller is refused");
  Session &session = controller->session();
  {
    NavAdjustWindow window(*controller, false);
    window.show();
    QApplication::processEvents();

    check(window.action("pushButton_open")->isEnabled(), "Open is offered without a project");
    check(!window.action("pushButton_close")->isEnabled(), "Close is not offered without a project");
    check(!window.action("pushButton_invertnav")->isEnabled(), "Invert is not offered without a project");

    /* with no crossing the plots say so */
    check(greyPixels(window.editor()->contourView()->grab().toImage()) > 500, "the contour plot shows Offline without a crossing");

    /* opening runs on a background thread */
    bool sawBusy = false;
    QObject::connect(controller, &ProjectController::busyChanged, [&](bool busy) { sawBusy = sawBusy || busy; });
    controller->openProject(argv[1]);
    check(controller->busy(), "opening runs in the background");
    controller->waitUntilIdle();
    QApplication::processEvents();
    check(sawBusy && !controller->busy(), "busy is reported and ends");
    check(session.selection().projectIsOpen, "the project is open");
    check(window.windowTitle().startsWith("mbnavadjust-qt"), "the window has a title");
    check(!window.action("pushButton_open")->isEnabled() && window.action("pushButton_close")->isEnabled(),
          "the file actions follow the project");

    /* the list as a table */
    window.action("pushButton_showcrossings")->trigger();
    QApplication::processEvents();
    QTableView *table = window.browser()->table();
    check(table->model()->rowCount() == static_cast<int>(session.list().rows.size()), "the table has the rows of the list");
    check(table->model()->columnCount() == 7, "the crossing list has columns");
    int crossingColumn = -1;
    int overlapColumn = -1;
    for (int c = 0; c < table->model()->columnCount(); c++) {
      if (table->model()->headerData(c, Qt::Horizontal).toString() == "Crossing")
        crossingColumn = c;
      if (table->model()->headerData(c, Qt::Horizontal).toString() == "Overlap %")
        overlapColumn = c;
    }
    table->sortByColumn(overlapColumn, Qt::DescendingOrder);
    QApplication::processEvents();
    const int largest = table->model()->index(0, crossingColumn).data().toInt();
    const double overlap0 = table->model()->index(0, overlapColumn).data().toDouble();
    const double overlap1 = table->model()->index(1, overlapColumn).data().toDouble();
    check(overlap0 >= overlap1, "the table sorts by a column as numbers");
    emit table->clicked(table->model()->index(0, 0));
    QApplication::processEvents();
    check(session.crossingLoaded() && session.selection().crossing == largest, "a click in the sorted table loads that crossing");

    /* the crossing editor */
    CrossingEditor *editor = window.editor();
    QPushButton *next = editor->button("pushButton_naverr_next");
    check(next != nullptr && next->isEnabled(), "Next is offered");
    next->click();
    QApplication::processEvents();
    check(session.selection().crossing != largest, "Next loads another crossing");

    /* undo */
    const std::string ties0 = statusLine(session, "Number of Ties Set:");
    const int crossing0 = session.selection().currentCrossing;
    check(!session.canUndo(), "nothing to undo after loading");
    session.moveToMinimumMisfit();
    editor->button("pushButton_naverr_addtie")->click();
    QApplication::processEvents();
    const std::string ties1 = statusLine(session, "Number of Ties Set:");
    check(ties1 != ties0, "Add Tie adds a tie");
    check(session.canUndo() && window.action("pushButton_naverr_addtie") == nullptr, "the edit can be undone");
    controller->undo();
    QApplication::processEvents();
    check(statusLine(session, "Number of Ties Set:") == ties0, "Undo removes the tie");
    check(session.selection().currentCrossing == crossing0, "Undo stays on the crossing");
    check(session.canRedo(), "Redo is offered");
    controller->redo();
    QApplication::processEvents();
    check(statusLine(session, "Number of Ties Set:") == ties1, "Redo adds the tie again");

    /* Enter opens the row the keyboard has moved to */
    window.action("pushButton_showcrossings")->trigger();
    QApplication::processEvents();
    const QModelIndex keyRow = table->model()->index(2, 0);
    table->setCurrentIndex(keyRow);
    const int keyCrossing = table->model()->index(2, crossingColumn).data().toInt();
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(table, &enter);
    QApplication::processEvents();
    check(session.crossingLoaded() && session.selection().crossing == keyCrossing, "Enter on a list row opens it");

    /* the forms */
    ControlValues controls = session.controlValues();
    controls.contourInterval = 2.5;
    session.applyControls(controls);
    check(session.controlValues().contourInterval == 2.5, "Controls Apply changes the project");
    const BiasValues biases = session.biasValues();
    check(biases.available, "the loaded sections have biases");
    session.applyBiases(1.0, 0.5, 1.0, 0.5);
    check(session.biasValues().heading1 == 1.0 && session.biasValues().roll2 == 0.5, "Biases Apply changes the files");
    session.applyBiases(biases.heading1, biases.roll1, biases.heading2, biases.roll2);

    /* the plot shows the crossing, and Offline again after Dismiss */
    check(greyPixels(window.editor()->contourView()->grab().toImage()) < 500, "the contour plot shows the crossing");

    /* steps in the background: as in Motif they are offered when no crossing is loaded */
    check(!window.action("pushButton_invertnav")->isEnabled(), "Invert is not offered with a crossing loaded");
    editor->button("pushButton_naverr_dismiss")->click();
    QApplication::processEvents();
    check(window.action("pushButton_invertnav")->isEnabled(), "Invert is offered after Dismiss");
    check(greyPixels(window.editor()->contourView()->grab().toImage()) > 500, "Dismiss shows Offline again");
    window.action("pushButton_invertnav")->trigger();
    check(controller->busy(), "Invert runs in the background");
    check(!window.action("pushButton_invertnav")->isEnabled(), "actions are not offered while busy");
    controller->waitUntilIdle();
    QApplication::processEvents();
    check(statusLine(session, "Inversion Performed:").find("Current") != std::string::npos, "the inversion is current");

    /* the model plot dock */
    window.action("pushButton_showmodelplot")->trigger();
    QApplication::processEvents();
    check(session.modelPlotOpen(), "Show Modelplot opens the plot");
    QDockWidget *modelDock = window.findChild<QDockWidget *>("modelDock");
    check(modelDock != nullptr && modelDock->isFloating() && modelDock->width() >= 1000, "the model plot opens as a large floating window");
    QDockWidget *logDock = window.findChild<QDockWidget *>("logDock");
    QDockWidget *terminalDock = window.findChild<QDockWidget *>("terminalDock");
    check(logDock != nullptr && terminalDock != nullptr && logDock->isVisible() && terminalDock->isVisible() &&
              logDock->y() == terminalDock->y() && logDock->x() < terminalDock->x(),
          "Messages and Terminal are side by side");
    check(std::abs(logDock->width() - terminalDock->width()) < 40, "Messages and Terminal have equal widths");
    printf("terminal-marker-from-the-test\n");
    fflush(stdout);
    const QTime waitUntil = QTime::currentTime().addMSecs(600);
    while (QTime::currentTime() < waitUntil)
      QApplication::processEvents(QEventLoop::AllEvents, 50);
    check(terminalDock->findChild<TerminalLog *>() != nullptr && terminalDock->findChild<TerminalLog *>()->text().contains("terminal-marker-from-the-test"),
          "the Terminal widget shows the program output");
    if (argc > 2) {
      window.resize(1500, 950);
      QApplication::processEvents();
      window.grab().save(argv[2]);
    }

    /* every list fits a table */
    static const char *const lists[] = {"pushButton_showdata", "pushButton_showsurveys", "pushButton_showblocks", "pushButton_showsections",
                                        "pushButton_showcrossingties", "pushButton_showcrossingtiessortedall", "pushButton_showmediocrecrossings"};
    for (const char *name : lists) {
      window.action(name)->trigger();
      QApplication::processEvents();
      check(table->model()->rowCount() == static_cast<int>(session.list().rows.size()), name);
    }

    /* the view filters are exclusive */
    window.action("pushButton_showdata")->trigger();
    emit table->clicked(table->model()->index(0, 0));
    window.action("toggleButton_showselectedfile")->trigger();
    QApplication::processEvents();
    check(session.selection().mode == ViewFile && window.action("toggleButton_showselectedfile")->isChecked(), "a view filter applies");
    window.action("toggleButton_showallsurveys")->trigger();
    QApplication::processEvents();

    window.close();
    QApplication::processEvents();
    check(!session.selection().projectIsOpen, "closing the window closes the project");
  }

  /* the edits were written when the window closed */
  controller->openProject(argv[1]);
  controller->waitUntilIdle();
  QApplication::processEvents();
  check(session.controlValues().contourInterval == 2.5, "the Controls value is in the project file");
  const std::string saved = statusLine(session, "Number of Ties Set:");
  controller->closeProject();
  printf("note %s\n", saved.c_str());

  delete controller;
  OutputCapture::instance().stop();
  printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
