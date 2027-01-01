/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_ui.cc  11/7/2026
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
 * The Qt half of the user interface functions (mbvq_bridge.h) and the
 * public functions of mbvq.h.
 */

#include <QApplication>
#include <QPointer>
#include <QRegularExpression>
#include <QString>
#include <QTimer>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"
#include "mbvq_choice.h"
#include "mbvq_dialogs.h"
#include "mbvq_input.h"
#include "mbvq_lists.h"
#include "mbvq_window.h"

#if !defined(MBVQ_HAVE_RHI) && !defined(MBVQ_HAVE_GL)
#error "mbview-qt needs QRhi (MBVQ_HAVE_RHI) or the legacy OpenGL backend (MBVQ_HAVE_GL) to draw the views"
#endif

namespace mbvq {

namespace {

/* the backend of this build when no --renderer or MB_RENDERER names one:
   QRhi wherever it is built, whose API the programs confirm at the start
   (check_renderer()); otherwise the legacy OpenGL backend. Always a backend
   this build has. */
#ifdef MBVQ_HAVE_RHI
constexpr Backend default_backend = Backend::Rhi;
#else
constexpr Backend default_backend = Backend::LegacyGL;
#endif

Backend current_backend = default_backend;
RhiApi current_api = RhiApi::Default;
bool backend_installed = false;
bool fill_active_flag = false;
double point_size = 3.0; /* the point-size control of the 3D soundings view */
MapWidget *widgets[MBVQ_MAX_WINDOWS] = {};
MapWindow *windows[MBVQ_MAX_WINDOWS] = {}; /* none for a map placed by a host */
std::function<void(MapWidget *)> map_placement;

/* Closed windows or widgets, hidden. They are deleted at a safe point, never by
   a posted deferred deletion: on macOS the Quit menu calls exit() from inside
   the event loop, and a window that held an OpenGL view cannot be deleted then.
   A host may have deleted the parent of a placed widget before that. */
std::vector<QPointer<QWidget>> closed_windows;
bool quit_connected = false;

void delete_closed_windows() {
  for (const QPointer<QWidget> &window : closed_windows)
    delete window.data();
  closed_windows.clear();
}

void install_backend() {
  if (backend_installed)
    return;
  switch (current_backend) {
#ifdef MBVQ_HAVE_GL
  case Backend::LegacyGL:
    gl_backend::install();
    break;
#endif
#ifdef MBVQ_HAVE_RHI
  case Backend::Rhi:
    rhi_backend::install();
    break;
#endif
  default:
    null_backend::install();
    break;
  }
  backend_installed = true;
}

/* --renderer's value as choose_backend() took it, for the programs this one
   starts; empty where the option was not given */
std::string tools_renderer;

/* the facts of this build, which the choice library takes as parameters
   (mbvq_choice.h) */
BuildFacts build_facts() {
  BuildFacts build;
  build.rhi = backend_built(Backend::Rhi);
  build.legacy = backend_built(Backend::LegacyGL);
  return build;
}

/* what this process asks the start-up check: its backend and API, and
   whether this build has the legacy OpenGL drawing */
StartRequest start_request() {
  StartRequest request;
  request.backend = backend();
  request.api = rhi_api();
  request.legacy_built = backend_built(Backend::LegacyGL);
  return request;
}

MapWidget *widget_of(size_t instance) { return instance < MBVQ_MAX_WINDOWS ? widgets[instance] : nullptr; }

/* the standalone window if there is one, otherwise the widget */
QWidget *outermost(size_t instance) {
  if (instance >= MBVQ_MAX_WINDOWS)
    return nullptr;
  return windows[instance] != nullptr ? static_cast<QWidget *>(windows[instance]) : widgets[instance];
}

}  // namespace

void set_backend(Backend backend, RhiApi api) {
  /* a backend this build lacks gives the other one, and a line saying so */
  std::string message;
  resolve_backend(&backend, &api, &message);
  if (!message.empty())
    std::fprintf(stderr, "%s\n", message.c_str());
  current_backend = backend;
  current_api = api;
  backend_installed = false;
  /* the OpenGL backend sets its OpenGL attributes; QRhi sets none, except
     the profile its OpenGL needs on macOS */
#ifdef MBVQ_HAVE_GL
  if (backend == Backend::LegacyGL)
    gl_backend::configure();
#endif
#ifdef MBVQ_HAVE_RHI
  if (backend == Backend::Rhi)
    rhi_backend::configure(api);
#endif
  install_backend();
}

Backend backend() { return current_backend; }

bool backend_built(Backend backend) {
  switch (backend) {
  case Backend::Rhi:
#ifdef MBVQ_HAVE_RHI
    return true;
#else
    return false;
#endif
  case Backend::LegacyGL:
#ifdef MBVQ_HAVE_GL
    return true;
#else
    return false;
#endif
  case Backend::Null:
    return true;
  }
  return false;
}

/* the choice library (mbvq_choice.cc) with this build's facts */
void choose_renderer(const char *value, Backend *backend, RhiApi *api, std::string *message, const char *source,
                     bool check_follows) {
  choose_renderer(build_facts(), value, backend, api, message, source, check_follows);
}

void resolve_backend(Backend *backend, RhiApi *api, std::string *message) {
  resolve_backend(build_facts(), backend, api, message);
}

void choose_backend(const RendererOption &option, bool check_follows) {
  /* the option's value where it was given, and then MB_RENDERER is not read;
     choose_renderer() sets the backend and the API in every case */
  Backend chosen = Backend::Null;
  RhiApi api = RhiApi::Default;
  std::string message;
  if (option.given)
    choose_renderer(option.value.c_str(), &chosen, &api, &message, "--renderer", check_follows);
  else
    choose_renderer(std::getenv("MB_RENDERER"), &chosen, &api, &message, "MB_RENDERER", check_follows);
  if (!message.empty())
    std::fprintf(stderr, "%s\n", message.c_str());
  tools_renderer = option.given ? option.value : std::string();
  set_backend(chosen, api);
}

std::string renderer_for_tools() { return tools_renderer; }

/* for hosts and tests: the choice without --renderer */
void set_backend_from_environment() { choose_backend({}); }

RhiApi rhi_api() { return current_api; }

/* the start-up check: the API of the views made from now on (mbvq_choice.h) */
void set_rhi_api(RhiApi api) { current_api = api; }

StartInput start_input(const RendererOption &option, int verbose) {
  return start_input(start_request(), option, verbose);
}

StartNext check_renderer(const RendererOption &option, int verbose, int *status) {
  /* the check of the choice library for this process's backend and API */
  const StartDecision decision = check_start(start_request(), option, verbose, status);
  if (decision.action != StartAction::Draw)
    return StartNext::End;
  /* before any view exists: the views take it when they are made */
  set_rhi_api(decision.api);
  return StartNext::Go;
}

QWidget *create_map_view(size_t instance, QWidget *parent) {
#ifdef MBVQ_HAVE_GL
  if (current_backend == Backend::LegacyGL)
    return gl_backend::create_map_view(instance, parent);
#endif
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    return rhi_backend::create_map_view(instance, parent);
#endif
  return null_backend::create_map_view(instance, parent);
}

QWidget *create_profile_view(size_t instance, QWidget *parent) {
#ifdef MBVQ_HAVE_GL
  if (current_backend == Backend::LegacyGL)
    return gl_backend::create_profile_view(instance, parent);
#endif
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    return rhi_backend::create_profile_view(instance, parent);
#endif
  return null_backend::create_profile_view(instance, parent);
}

QWidget *create_soundings_view(QWidget *parent) {
#ifdef MBVQ_HAVE_GL
  if (current_backend == Backend::LegacyGL)
    return gl_backend::create_soundings_view(parent);
#endif
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    return rhi_backend::create_soundings_view(parent);
#endif
  return null_backend::create_soundings_view(parent);
}

AxesPainter *view_axes(QWidget *view) {
#ifdef MBVQ_HAVE_GL
  if (current_backend == Backend::LegacyGL)
    return gl_backend::view_axes(view);
#endif
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    return rhi_backend::view_axes(view);
#endif
  return null_backend::view_axes(view);
}

ScalePainter *view_scale(QWidget *view) {
#ifdef MBVQ_HAVE_GL
  if (current_backend == Backend::LegacyGL)
    return gl_backend::view_scale(view);
#endif
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    return rhi_backend::view_scale(view);
#endif
  return null_backend::view_scale(view);
}

void cap_profile_view(QWidget *view) {
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    rhi_backend::cap_profile_view(view);
#else
  (void)view;
#endif
}

void release_soundings_view(QWidget *view) {
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    rhi_backend::release_soundings_view(view);
#else
  (void)view;
#endif
}

void set_soundings_point_size(double logical_px) {
  point_size = logical_px;
#ifdef MBVQ_HAVE_RHI
  if (current_backend == Backend::Rhi)
    rhi_backend::set_soundings_point_size(logical_px);
#endif
}

double soundings_point_size() { return point_size; }

bool fill_active() { return fill_active_flag; }

void set_fill_active(bool active) { fill_active_flag = active; }

void start(int verbose) { mbvq_c_start(verbose); }

void set_map_placement(std::function<void(MapWidget *)> place) { map_placement = std::move(place); }

QWidget *window(size_t instance) { return outermost(instance); }

MapWidget *map_widget(size_t instance) { return widget_of(instance); }

QWidget *map_view(size_t instance) {
  MapWidget *widget = widget_of(instance);
  return widget != nullptr ? widget->map_view() : nullptr;
}

QString label_text(const char *bxstring) {
  /* The quoted parts are the text; ":t" before a part ends the line after
     it, as in the Motif (Builder Xcessory) compound strings. Font tags are
     dropped. */
  QString text;
  static const QRegularExpression part(QStringLiteral("(:t)?\"([^\"]*)\""));
  auto match = part.globalMatch(QString::fromLocal8Bit(bxstring));
  while (match.hasNext()) {
    const QRegularExpressionMatch m = match.next();
    text += m.captured(2);
    if (!m.captured(1).isEmpty())
      text += QLatin1Char('\n');
  }
  while (text.endsWith(QLatin1Char('\n')))
    text.chop(1);
  return text;
}

}  // namespace mbvq

using mbvq::widget_of;

extern "C" {

bool mbvq_qt_drawable(void) {
  mbvq::install_backend();
  /* the core fills the map only where a backend draws: with OpenGL, or with
     QRhi from what the core records (mbv_draw_batch.h) */
  return mbvq::current_backend == mbvq::Backend::LegacyGL || mbvq::current_backend == mbvq::Backend::Rhi;
}

void mbvq_qt_open_window(size_t instance) {
  if (instance >= MBVQ_MAX_WINDOWS)
    return;
  mbvq::install_backend();
  /* a safe point: called by the program, not from an event of a closed window */
  mbvq::delete_closed_windows();
  if (!mbvq::quit_connected) {
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] { mbvq::delete_closed_windows(); });
    mbvq::quit_connected = true;
  }
  if (mbvq::widgets[instance] == nullptr) {
    mbvq::widgets[instance] = new mbvq::MapWidget(instance);
    if (mbvq::map_placement)
      mbvq::map_placement(mbvq::widgets[instance]);
    else
      mbvq::windows[instance] = new mbvq::MapWindow(mbvq::widgets[instance]);
  }
  mbvq::widgets[instance]->refresh_modes();
  mbvq::outermost(instance)->show();
}

void mbvq_qt_close_window(size_t instance) {
  if (instance >= MBVQ_MAX_WINDOWS || mbvq::widgets[instance] == nullptr)
    return;
  /* Called from mbview_destroy(), possibly inside an event of this window: the
     window is hidden now and deleted at a safe point (see closed_windows). Its
     drawing view goes now (an OpenGL map view with its context; a QRhi map
     view lets go of its GPU buffers as it is deleted). */
  mbvq::MapWidget *widget = mbvq::widgets[instance];
  QWidget *top = mbvq::outermost(instance);
  mbvq::widgets[instance] = nullptr;
  mbvq::windows[instance] = nullptr;
  top->hide();
  widget->delete_map_view();
  mbvq::closed_windows.push_back(top);
  emit widget->closed(instance);
}

void mbvq_qt_message(size_t instance, const char *message, bool on) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->show_message(QString::fromLocal8Bit(message), on);
}

void mbvq_qt_status(size_t instance, const char *message) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->set_status(QString::fromLocal8Bit(message));
}

void mbvq_qt_label(size_t instance, int label, const char *bxstring) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->set_label(label, mbvq::label_text(bxstring));
}

void mbvq_qt_modes_changed(size_t instance) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->refresh_modes();
}

void mbvq_qt_sensitivity_changed(size_t instance) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->refresh_modes();
}

void mbvq_qt_list_changed(int list) { mbvq::list_changed(list); }

void mbvq_qt_lists_closed(void) { mbvq::close_lists(); }

void mbvq_qt_add_action(size_t instance, int index, const char *label) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->add_action(index, QString::fromLocal8Bit(label));
}

void mbvq_qt_add_action_separator(size_t instance) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->add_action_separator();
}

void mbvq_qt_action_enabled(size_t instance, int index, bool enabled) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->set_action_enabled(index, enabled);
}

void mbvq_qt_bell(void) { QApplication::beep(); }

void mbvq_qt_cursor(size_t instance, int cursor) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->set_map_cursor(cursor);
}

void mbvq_qt_values_changed(size_t instance, int values) {
  if (mbvq::MapWidget *window = widget_of(instance))
    window->dialogs()->values_changed(values);
}

void mbvq_qt_schedule_work(size_t instance, int delay_ms) {
  QTimer::singleShot(delay_ms, qApp, [instance] { mbvq_c_work(instance, mbvq::MapZoom::turning()); });
}

}  // extern "C"
