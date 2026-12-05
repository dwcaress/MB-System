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
 * The start-up check of the QRhi API (check_renderer() of mbvq.h), private to
 * mbview-qt and its tests: the decision, which is pure, so that a test can
 * script any platform's probes; the restart; the probes of the QRhi backend
 * (mbvq_rhi_probe.cc); and the hooks the tests replace the platform with. No
 * drawing file includes this header.
 */

#ifndef MBVIEW_QT_MBVQ_CHOICE_H
#define MBVIEW_QT_MBVQ_CHOICE_H

#include <functional>
#include <string>
#include <vector>

#include "mbvq.h"

namespace mbvq {

/* the platforms the chain of APIs differs for; "Linux" stands for every
   platform that is neither macOS nor Windows */
enum class Platform { AppleSilicon, IntelMac, Windows, Linux };

/* one probe: a QRhi of the API made as Qt's window code makes it, and
   deleted. made: a QRhi was made; works: the views can draw with it;
   cpu_device: on a software renderer; device: the device's name; reason: why
   it does not work; ms: the time of the whole probe. api and software name
   the step: the API, and for Direct3D 11 whether it is the step on the
   software adapter (WARP) */
struct ProbeResult {
  bool made = false, works = false, cpu_device = false;
  std::string reason, device;
  double ms = 0;
  RhiApi api = RhiApi::Default;
  bool software = false;
};

struct StartInput {
  Platform platform = Platform::Linux;
  Backend backend = Backend::Rhi; /* after choose_backend() */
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

/* the platform this program runs on; on macOS from the sysctl
   hw.optional.arm64, which platform_from_sysctl() reads: Apple Silicon only
   for status 0 and value 1 (also under Rosetta), else an Intel Mac */
Platform this_platform();
Platform platform_from_sysctl(int status, int value);

/* what check_renderer() decides on: this process's platform, backend, build
   and probes, with the test hooks where they are set; the probes are counted,
   and at verbose 2 or more each writes a dbg2 line */
StartInput start_input(const RendererOption &option, int verbose);

/* the arguments of a restart: --renderer=legacy-gl right after argv[0] of the
   argument copy, the rest in its order; empty for an empty copy */
std::vector<std::string> restart_arguments(const std::vector<std::string> &arguments);

/* Exec: the program replaces this process (execv of path, or execvp of
   arguments[0] where path is empty; POSIX only, Child elsewhere) and the call
   returns only on failure. Child: the program runs as a child with this
   process's standard channels, waited for. A failure writes the line about
   it and gives 14; a child that ends gives its exit code. path is UTF-8 (on
   POSIX the bytes Qt 6 gives a file name); the arguments are argv's. */
enum class RestartMode { Exec, Child };
int restart_program(const std::string &path, const std::vector<std::string> &arguments, RestartMode mode);

/* The test hooks of check_renderer() (mbview_qt_choice_test): each replaces
   what this process would give. Unset by default, so the programs never use
   them. */
struct CheckHooks {
  bool replace_rhi_platform = false, rhi_platform = false;
  bool replace_platform = false;
  Platform platform = Platform::Linux;
  std::function<ProbeResult(RhiApi, bool)> probe; /* empty: the real probe */
  bool withhold_copy = false;                     /* as if there were no argument copy */
};
void set_check_hooks(const CheckHooks &hooks);
/* the probe calls of check_renderer() and start_input() so far, the real
   probe's too */
int check_probe_calls();

/* the API of the QRhi views made from now on, chosen by the check before any
   view exists; the backend stays as it is (mbvq_ui.cc) */
void set_rhi_api(RhiApi api);

#ifdef MBVQ_HAVE_RHI
namespace rhi_backend {
/* whether the platform composes its windows with QRhi (RhiBasedRendering, the
   question QRhiWidget asks); false without a platform integration */
bool platform_draws();
/* whether this build has a probe of the API: Vulkan only where its headers
   were found at build time */
bool probe_built(RhiApi api);
/* whether the flags of Qt's window code have PreferSoftwareRenderer */
bool prefer_software();
/* a QRhi of the API made and deleted on the GUI thread, as Qt's window code
   makes it; software: Direct3D 11 on the software adapter (WARP) */
ProbeResult probe_api(RhiApi api, bool software = false);
}  // namespace rhi_backend
#endif

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_CHOICE_H */
