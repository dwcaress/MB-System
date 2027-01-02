/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_choice.h  11/29/2026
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
 * The choice library mbrenderer, a second static library of this directory
 * that mbview-qt links: the choice of the backend and the start-up check of
 * the QRhi API (check_renderer() of mbvq.h) without mbview-qt's state, so
 * that another program can use them, as mbwcdview does. A program gives it
 * the facts of its build and the request of its check as parameters, and
 * the texts of its lines and the feature of its OpenGL probe (ProgramTexts,
 * ProbeFeature), where the functions without them give mbview-qt's;
 * mbview-qt's functions of mbvq.h give the facts and the request from its
 * state (mbvq_ui.cc), and start_input(option, verbose) and set_rhi_api()
 * below are mbview-qt's too. The library also holds
 * take_renderer_option(), QtArguments and finish_renderer_check() of mbvq.h
 * and parse_renderer(), rhi_api_possible() and rhi_api_name() of
 * mbvq_backend.h. The start-up check: the decision, which is pure, so that a
 * test can script any platform's probes; the restart; the probes of the QRhi
 * backend (mbvq_rhi_probe.cc); and the hooks the tests replace the platform
 * with. The hosts of mbview-qt use mbvq.h; no drawing file of mbview-qt
 * includes this header.
 */

#ifndef MBVIEW_QT_MBVQ_CHOICE_H
#define MBVIEW_QT_MBVQ_CHOICE_H

#include <functional>
#include <string>
#include <vector>

#include "mbvq.h"

namespace mbvq {

/* the facts of a program's build, which the library takes as parameters
   (mbview-qt's are MBVQ_HAVE_RHI and MBVQ_HAVE_GL, as backend_built() gives
   them) */
struct BuildFacts {
  bool rhi = false;    /* the QRhi drawing is built */
  bool legacy = false; /* the legacy OpenGL drawing is built */
};
/* the texts of a program's lines, whether it has a null drawing, and whether
   the failure list of M7 and M8 names the probes that work too; the
   defaults are mbview-qt's */
struct ProgramTexts {
  const char *name = "mbview-qt";
  const char *drawn = "the views are drawn";
  const char *cannot = "the views cannot be drawn";
  const char *draws = "draws them";
  bool null_drawing = true;
  bool list_working = true;
};
/* what the OpenGL probe asks of a QRhi besides being made: instancing, which
   every view of mbview-qt needs, or 32 bit indices; declared outside the
   probe block, so that every build can name it */
enum class ProbeFeature { Instancing, ElementIndexUint };
/* choose_renderer() and resolve_backend() of mbvq_backend.h for a build with
   these facts: its default is QRhi where it is built, otherwise the legacy
   OpenGL backend. mbview-qt's give its own facts. */
void choose_renderer(const BuildFacts &build, const char *value, Backend *backend, RhiApi *api, std::string *message,
                     const char *source = "MB_RENDERER", bool check_follows = false);
void resolve_backend(const BuildFacts &build, Backend *backend, RhiApi *api, std::string *message);
/* the same with the texts of a program's lines; the two above give
   mbview-qt's. Where the texts have no null drawing, null gives the build's
   default and a line saying so. */
void choose_renderer(const BuildFacts &build, const ProgramTexts &texts, const char *value, Backend *backend,
                     RhiApi *api, std::string *message, const char *source = "MB_RENDERER", bool check_follows = false);
void resolve_backend(const BuildFacts &build, const ProgramTexts &texts, Backend *backend, RhiApi *api,
                     std::string *message);
/* take_renderer_option() of mbvq.h with the program's name in the line
   about a bad element; the one of mbvq.h names mbview-qt */
RendererOption take_renderer_option(int *argc, char **argv, const ProgramTexts &texts);

/* the platforms the chain of APIs differs for; "Linux" stands for every
   platform that is neither macOS nor Windows */
enum class Platform { AppleSilicon, IntelMac, Windows, Linux };

/* one probe: a QRhi of the API made as Qt's window code makes it, and
   deleted (one that works with Direct3D 11 only once a view has its own,
   release_check_device() of mbvq.h). made: a QRhi was made; works: the views
   can draw with it; cpu_device: on a software renderer; device: the device's
   name; reason: why it does not work; ms: the time of the whole probe. api
   and software name the step: the API, and for Direct3D 11 whether it is the
   step on the software adapter (WARP) */
struct ProbeResult {
  bool made = false, works = false, cpu_device = false;
  std::string reason, device;
  double ms = 0;
  RhiApi api = RhiApi::Default;
  bool software = false;
};

struct StartInput {
  Platform platform = Platform::Linux;
  Backend backend = Backend::Rhi; /* after the program's choice (in mbview-qt choose_backend()) */
  RhiApi api = RhiApi::Default;
  bool legacy_built = false;  /* the legacy OpenGL drawing is built */
  bool can_restart = false;   /* the argument copy exists */
  bool rhi_platform = false;  /* the platform composes with QRhi (RhiBasedRendering) */
  bool software_flag = false; /* QSG_RHI_PREFER_SOFTWARE_RENDERER: every probe on a
                                 software renderer, and no separate WARP step */
  std::function<bool(RhiApi)> possible;  /* rhi_api_possible() */
  std::function<bool(RhiApi)> probeable; /* false where the probe is not compiled (Vulkan) */
  std::function<ProbeResult(RhiApi, bool)> probe; /* the real probe, or a script; the
                                                     bool is the WARP step */
};

enum class StartAction { Draw, Restart, Exit };
/* the action, the API to draw with, the line for stderr (empty where there is
   none) and the probes made, in their order */
struct StartDecision {
  StartAction action = StartAction::Draw;
  RhiApi api = RhiApi::Default;
  std::string line;
  std::vector<ProbeResult> probes;
};
/* the decision of the start-up check: rows 1 to 10 of the table in
   mbvq_choice.cc; it probes through input.probe and touches nothing else */
StartDecision decide_start(const StartInput &input);
/* the same with the texts of a program's lines; the one above gives
   mbview-qt's */
StartDecision decide_start(const StartInput &input, const ProgramTexts &texts);

/* the platform this program runs on; on macOS from the sysctl
   hw.optional.arm64, which platform_from_sysctl() reads: Apple Silicon only
   for status 0 and value 1 (also under Rosetta), else an Intel Mac */
Platform this_platform();
Platform platform_from_sysctl(int status, int value);

/* The value of Qt's option -platform for the windows of a program with maps
   and docks (QtArguments of mbvq.h), nullptr for Qt's own choice; variable is
   getenv(), or a test's. On GNOME's desktop under Wayland, the one of Ubuntu,
   it is "xcb;wayland": X11, or Wayland where no X server answers. There
   (Qt 6.10, GNOME 50) a floating dock cannot be moved by its title bar, the
   3D soundings cannot be docked by dragging them, a docked view can be cut
   off, a window gets no more clicks after a dock was dragged out of it, and a
   window drawn with Vulkan has no title bar; through X11 all of this works.
   Qt's own choice on every other platform and desktop, where QT_QPA_PLATFORM
   is set, and where DISPLAY names no X server. */
const char *window_platform(Platform platform, const std::function<const char *(const char *)> &variable);

/* what a program asks the start-up check: the backend and API of its choice
   (in mbview-qt after choose_backend()) and whether its build has the legacy
   OpenGL drawing */
struct StartRequest {
  Backend backend = Backend::Rhi;
  RhiApi api = RhiApi::Default;
  bool legacy_built = false;
};
/* what check_start() decides on: the request, and this process's platform
   and probes, with the test hooks where they are set; the probes are
   counted, and at verbose 2 or more each writes a dbg2 line */
StartInput start_input(const StartRequest &request, const RendererOption &option, int verbose);
/* the same where the OpenGL probe asks for the feature; the one above asks
   for instancing */
StartInput start_input(const StartRequest &request, const RendererOption &option, int verbose, ProbeFeature feature);
/* what check_renderer() decides on: start_input() with mbview-qt's backend,
   API and build as the request (mbvq_ui.cc) */
StartInput start_input(const RendererOption &option, int verbose);

/* the arguments of a restart: --renderer=legacy-gl right after argv[0] of the
   argument copy, the rest in its order; empty for an empty copy */
std::vector<std::string> restart_arguments(const std::vector<std::string> &arguments);

/* Exec: the program replaces this process (execv of path, or execvp of
   arguments[0] where path is empty; POSIX only, Child elsewhere) and the call
   returns only on failure. Child: the program runs as a child with this
   process's standard channels, waited for in an event loop where this process
   has a QCoreApplication. A failure writes the line about it and gives 14; a
   child that ends gives its exit code. path is UTF-8 (on POSIX the bytes Qt 6
   gives a file name); the arguments are argv's. */
enum class RestartMode { Exec, Child };
int restart_program(const std::string &path, const std::vector<std::string> &arguments, RestartMode mode);

/* The test hooks of check_start(), and so of mbview-qt's check_renderer()
   (mbview_qt_choice_test): each replaces what this process would give.
   Unset by default, so the programs never use them. */
struct CheckHooks {
  bool replace_rhi_platform = false, rhi_platform = false;
  bool replace_platform = false;
  Platform platform = Platform::Linux;
  std::function<ProbeResult(RhiApi, bool)> probe; /* empty: the real probe */
  bool withhold_copy = false;                     /* as if there were no argument copy */
};
void set_check_hooks(const CheckHooks &hooks);
/* the probe calls of check_start() (mbview-qt's check_renderer()) and
   start_input() so far, the real probe's too */
int check_probe_calls();

/* The start-up check of check_renderer() (mbvq.h) for a request, without a
   program's state: nothing is checked for the other backends, a named API,
   without a QApplication or after the first widget, and the result is then
   Draw with the request's API; else the decision, with its line on stderr,
   and for Exit and Restart *status (14, or on Windows the status of the
   restart, a waited child), where on POSIX finish_renderer_check() makes the
   restart. check_renderer() is mbview-qt's: the request from its state, and
   on Draw the API of its views (set_rhi_api()). */
StartDecision check_start(const StartRequest &request, const RendererOption &option, int verbose, int *status);
/* the same with the texts of a program's lines and the feature its OpenGL
   probe asks for; the one above gives mbview-qt's, with instancing */
StartDecision check_start(const StartRequest &request, const RendererOption &option, int verbose, int *status,
                          const ProgramTexts &texts, ProbeFeature feature);

/* the API of the QRhi views made from now on, chosen by the check before any
   view exists; the backend stays as it is (mbvq_ui.cc) */
void set_rhi_api(RhiApi api);

/* the probes, in the library where QRhi is built: declared for it (its own
   definition MBRENDERER_HAVE_PROBE) and for the tests of mbview-qt
   (MBVQ_HAVE_RHI) and mbwcdview (MBWCD_HAVE_RHI) */
#if defined(MBRENDERER_HAVE_PROBE) || defined(MBVQ_HAVE_RHI) || defined(MBWCD_HAVE_RHI)
namespace rhi_backend {
/* whether the platform composes its windows with QRhi (RhiBasedRendering, the
   question QRhiWidget asks); false without a platform integration */
bool platform_draws();
/* whether this build has a probe of the API: Vulkan only where its headers
   were found at build time */
bool probe_built(RhiApi api);
/* whether the flags of Qt's window code have PreferSoftwareRenderer */
bool prefer_software();
/* a QRhi of the API made on the GUI thread, as Qt's window code makes it, and
   deleted (ProbeResult); software: Direct3D 11 on the software adapter (WARP) */
ProbeResult probe_api(RhiApi api, bool software = false);
/* the same where the OpenGL probe asks for the feature; the one above asks
   for instancing */
ProbeResult probe_api(RhiApi api, bool software, ProbeFeature feature);
/* whether the QRhi of a probe with Direct3D 11 is still open, for the tests */
bool device_kept();
}  // namespace rhi_backend
#endif

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_CHOICE_H */
