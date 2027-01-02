/*--------------------------------------------------------------------
 *    The MB-system:  mbvq.h  11/7/2026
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
 * mbview-qt: the mbview library with a Qt6 user interface.
 *
 * Programs call the mbview API of mbview.h as the Motif programs do
 * (mbview_startup, mbview_init, mbview_setwindowparms, mbview_open, ...).
 * The drawing core is the shared mbview code, built here without Motif.
 * This header adds what only Qt programs need.
 */

#ifndef MBVIEW_QT_MBVQ_H
#define MBVIEW_QT_MBVQ_H

#include <QString>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

class QMainWindow;
class QString;
class QWidget;

namespace mbvq {

class MapWidget;
class SoundingsWidget;

/* The renderer of the program. One backend per process, in two steps. First
   call choose_backend() (after take_renderer_option()),
   set_backend_from_environment() or set_backend() in main() before creating
   the QApplication, because the OpenGL backend sets the default surface
   format there, as QRhi does for its OpenGL on macOS. Then, after the
   QApplication and before the first widget, check_renderer() confirms
   the QRhi API that can draw here or ends the start, and after the
   QApplication's scope finish_renderer_check() makes a restart it
   decided on. The check is optional: a host that skips it draws
   as asked, and one that calls it without the argument copy of
   take_renderer_option() ends with status 14 where a restart would be due.
   Of the tests, mbview_qt_choice_test calls it, with its hooks, and so does
   the window test of mbnavadjust-qt (--display=check). The choice and the
   check without mbview-qt's state are a static library of their own,
   mbrenderer (mbvq_choice.h), which mbview-qt links and which mbwcdview
   uses too; mbview-qt keeps the backend and the API of its views. */
enum class Backend {
  LegacyGL, /* the mbview OpenGL drawing code in a 2.1 compatibility context */
  Null,     /* draws nothing, for tests without a display */
  Rhi       /* QRhi: the drawing the core records, with Metal, Direct3D, Vulkan
               or OpenGL; built with Qt 6.8 or later, its private Gui headers
               and Qt Shader Tools */
};
/* the graphics API of the QRhi backend, as QRhiWidget::Api; Default is Metal
   on Apple, Direct3D 11 on Windows and OpenGL elsewhere */
enum class RhiApi { Default, OpenGL, Metal, Vulkan, Direct3D11, Direct3D12 };
/* a backend this build lacks gives a message and the other one */
void set_backend(Backend backend, RhiApi api = RhiApi::Default);
Backend backend();
/* whether this build has the backend (the null backend always, QRhi where
   MBVQ_HAVE_RHI is defined, the legacy OpenGL backend where MBVQ_HAVE_GL is) */
bool backend_built(Backend backend);
/* the backend that the environment variable MB_RENDERER names (auto, metal,
   d3d11, d3d12, vulkan, opengl, legacy-gl or null), else the default of this
   build: QRhi where it is built, otherwise the legacy OpenGL backend; in
   main() before creating the QApplication. It is choose_backend() without
   --renderer; the programs confirm the QRhi API after the QApplication with
   check_renderer(). */
void set_backend_from_environment();

/* --renderer of the command line, taken out of argv before the program parses
   its options */
struct RendererOption {
  bool given = false; /* a valid --renderer was taken out */
  std::string value;  /* its value: the last one given */
  /* argv as the pre-pass left it, before getopt_long and the QApplication
     change it: for a restart */
  std::vector<std::string> arguments;
  /* the launcher's variables DESKTOP_STARTUP_ID and XDG_ACTIVATION_TOKEN as
     main() found them, those that were set, with their values: a restart
     sets them again */
  std::vector<std::pair<std::string, std::string>> launcher_env;
};
/* first in main(): every --renderer=V and --renderer V with a valid V (a value
   of MB_RENDERER) before "--" leaves argv (argc lowered, argv[argc] stays
   nullptr, the order of the rest kept); a missing or unknown value stays,
   after one line on stderr, for the program's own parser to reject. It also
   keeps the launcher's variables, for a restart. */
RendererOption take_renderer_option(int *argc, char **argv);
/* before the QApplication: --renderer's value, else MB_RENDERER, else this
   build's default. check_follows: check_renderer() follows (the programs
   pass true), so a line about the value that gives QRhi with the platform's
   API says that the views are drawn with the first API that works here. */
void choose_backend(const RendererOption &option, bool check_follows = false);
/* The arguments for the QApplication of a program with maps or 3D windows:
   those given (only argv[0] where argc is 1), and on GNOME's desktop under
   Wayland also -platform "xcb;wayland", so that the windows go through X11
   (window_platform() of mbvq_choice.h: when, and why). It is an argument and
   not QT_QPA_PLATFORM, so that the programs this one starts choose for
   themselves; where that variable is set, it decides. opens_window: false
   where no window follows, which adds nothing. Made before the QApplication,
   which keeps the pointers, and so in the same scope or an outer one. */
class QtArguments {
 public:
  QtArguments(int argc, char **argv, bool opens_window = true);
  QtArguments(const QtArguments &) = delete;
  QtArguments &operator=(const QtArguments &) = delete;
  int &argc() { return argc_; }
  char **argv() { return pointers_.data(); }

 private:
  std::string option_, platform_; /* the two arguments added, where they are */
  std::vector<char *> pointers_;  /* argc_ arguments and a nullptr */
  int argc_ = 0;
};
/* what the program does after check_renderer(): open its windows, or end
   this start with *status */
enum class StartNext { Go, End };
/* After the QApplication and before any widget (not even a menu): where QRhi
   is to draw with the platform's API, the first API of this platform that
   works here (Metal on macOS; Direct3D 11, Direct3D 12, Direct3D 11 on the
   software adapter, then OpenGL on Windows; OpenGL, then Vulkan elsewhere),
   with one line on stderr where it is not the first or is a software
   renderer that QRhi reports as such (not on OpenGL, which reports no
   device type). Where none works: a restart with --renderer=legacy-gl
   where an OpenGL QRhi could be made and the legacy OpenGL drawing is built
   (never on Apple Silicon), else one line and status 14. Nothing for the
   other backends, a named API, a platform that composes without QRhi
   (offscreen) or a call after the first widget. verbose 2 or more writes
   dbg2 lines. */
StartNext check_renderer(const RendererOption &option, int verbose, int *status);
/* after the QApplication's scope: a pending restart (POSIX: the program
   replaces this process, and the call returns only on failure, with a line
   and 14), else status */
int finish_renderer_check(int status);
/* For the QRhi views (built with QRhi only), once a view has a QRhi of its
   own: on Windows the start-up check leaves the Direct3D 11 device it tried
   open until then, or until the QApplication ends, because Windows opens the
   graphics card much faster while the program has it open. Nothing where no
   device is open. */
void release_check_device();
/* the MB_RENDERER value for a program this one starts; empty: the environment
   unchanged */
std::string renderer_for_tools();
/* For the programs, after their main window is made: with a parent, the
   first renderFailed after the call (a QRhi view whose window has no QRhi)
   brings one non-modal message over the parent, once per process and after
   the paint or grab, that says what to do instead (start again with
   --renderer=legacy-gl where the legacy OpenGL drawing is built; otherwise
   that this build has none). The parent is held weakly: nothing is shown
   once it is deleted, and nullptr clears it. Without one (the default: hosts
   and tests) a view that cannot be drawn shows only its label and the one
   line on stderr. */
void set_failure_parent(QWidget *parent);

/* The point size of the 3D soundings view in logical pixels, 0.5 to 8 (3 by
   default; the core draws 3 pixel points), times the screen's pixel ratio:
   the control of the soundings window under the QRhi backend sets it, for
   the whole program; the other backends draw the core's size. Not saved. */
void set_soundings_point_size(double logical_px);
double soundings_point_size();

/* Whether new map and 3D soundings views show the orientation over their
   lower left corner (an axis triad in 3D, a north arrow in a 2D map), which
   their View menus switch: off unless the program turns it on before its
   windows, so that hosts and tests comparing pictures get none. */
void set_axes_default(bool shown);
bool axes_default();
/* For the programs, before the first map: the maps start with what the user
   set last in their View and Mouse menus, in this run or an earlier one of any
   of the programs - the colour scale (mbvq_scale.h) and what the mouse wheel
   zooms about - and each change is kept (QSettings, "MB-System", "mbview-qt").
   scale_shown: whether the scale is shown while nothing is kept about it; file:
   another place to keep them, for the tests. Without this call the maps start
   without the scale and nothing is kept, so that hosts and tests comparing
   pictures get none. */
void keep_map_settings(bool scale_shown, const QString &file = QString());

/* Starts mbview and the 3D soundings view, once however many tools in the
   program call it. mbview_startup() itself resets all maps and shared data. */
void start(int verbose);

/* For a host: called with each new map or 3D soundings widget, to put it
   somewhere. Without a placement each one gets a window of its own. The library
   shows and removes the widget; a host never deletes it. */
void set_map_placement(std::function<void(MapWidget *)> place);
void set_soundings_placement(std::function<void(SoundingsWidget *)> place);

/* For a program without a soundings placement: the main window (as a map
   window of the library) whose dock the 3D soundings window becomes, asked
   when the window is made. The dock opens floating; dragged onto the left,
   right or bottom edge of that main window it docks there, and a double
   click on its title floats it again. Its menus are in a bar of its own.
   Without a function, or where it gives nullptr, the soundings get a window
   of their own. Should the main window be deleted before the soundings
   window, the soundings move to a window of their own, shown if the dock
   was. */
void set_soundings_dock_host(std::function<QMainWindow *()> host);

/* the window of an mbview instance, or its widget if a host placed it;
   nullptr if it has none */
QWidget *window(size_t instance);

/* the widget of an mbview instance, nullptr if it has none */
MapWidget *map_widget(size_t instance);

/* the map view of an mbview instance, nullptr if it has none */
QWidget *map_view(size_t instance);

/* the text of a label in Motif "BX" form (:::t"line":t"line"...) */
QString label_text(const char *bxstring);

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_H */
