/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_choice.cc  11/28/2026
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
 * The choice library mbrenderer (mbvq_choice.h), without mbview-qt's state.
 * The choice of the backend from the command line (mbvq.h): the option
 * --renderer, taken out of argv before a program parses its options, comes
 * before MB_RENDERER: the program passes that value (mbview-qt in
 * choose_backend(), mbvq_ui.cc), and the restart with --renderer=legacy-gl
 * relies on it; a value gives a backend and an API in a build with the facts
 * given. Then the start-up check: after the QApplication and before any
 * widget, the QRhi API that can draw here where none was named, else a
 * restart with the legacy OpenGL drawing or the end of the start with
 * status 14. mbview-qt keeps its backend, its API and the value for the
 * programs it starts (mbvq_ui.cc). No QRhi header: the probes are in
 * mbvq_rhi_probe.cc, and the choice is the same in every build. And the
 * choice between X11 and Wayland for the windows, on GNOME's desktop
 * (window_platform(), QtArguments).
 */

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <sys/types.h>
#include <sys/sysctl.h>
#endif
#ifndef _WIN32
#include <unistd.h>
#endif

#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_choice.h"

namespace mbvq {

namespace {

/* the values of --renderer, those of MB_RENDERER, for the line about a bad one */
const char renderer_values[] = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null";

bool valid_renderer(const char *value) {
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Default;
  return parse_renderer(value, &backend, &api);
}

/* the exit status of a start that cannot draw, or whose restart failed:
   MB_ERROR_BAD_SYSTEM (mb_status.h) */
constexpr int status_cannot_draw = 14;

/* the option of a restart */
const char restart_option[] = "--renderer=legacy-gl";

/* the test hooks (mbvq_choice.h) and the probe calls counted */
CheckHooks hooks;
int probe_calls = 0;

#ifndef _WIN32
/* the restart check_start() decided on, for finish_renderer_check() */
struct PendingRestart {
  bool due = false;
  std::string path;
  std::vector<std::string> arguments;
  std::vector<std::pair<std::string, std::string>> launcher_env;
} pending_restart;
#endif

/* wall-clock milliseconds, which compare across an execv */
long long epoch_ms() {
  return static_cast<long long>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count());
}

/* "<API>: <reason>" for each probe, "; " between them, for M7 and M8; the
   probes that work only where the program's texts list them (list_working) */
std::string reasons(const std::vector<ProbeResult> &probes, bool list_working) {
  std::string text;
  for (const ProbeResult &probe : probes) {
    if (probe.works && !list_working)
      continue;
    if (!text.empty())
      text += "; ";
    text += std::string(rhi_api_name(probe.api)) + ": " + probe.reason;
  }
  return text.empty() ? std::string("no API of this platform is possible here") : text;
}

/* " on a software renderer (<device>), which can be slow" for a CPU device */
std::string software_tail(const ProbeResult &probe) {
  return probe.cpu_device ? " on a software renderer (" + probe.device + "), which can be slow" : std::string();
}

/* a step of the chain: the API, and for Direct3D 11 the software adapter */
struct Step {
  RhiApi api;
  bool software;
};

/* whether a build with these facts has the backend (the null backend always) */
bool built(const BuildFacts &build, Backend backend) {
  switch (backend) {
  case Backend::Rhi:
    return build.rhi;
  case Backend::LegacyGL:
    return build.legacy;
  case Backend::Null:
    return true;
  }
  return false;
}

/* the MB_RENDERER names of the QRhi APIs this platform can have */
std::string possible_api_names() {
  const struct {
    RhiApi api;
    const char *name;
  } names[] = {{RhiApi::Metal, "metal"},   {RhiApi::Direct3D11, "d3d11"}, {RhiApi::Direct3D12, "d3d12"},
               {RhiApi::Vulkan, "vulkan"}, {RhiApi::OpenGL, "opengl"}};
  std::string text;
  for (const auto &entry : names) {
    if (!rhi_api_possible(entry.api))
      continue;
    if (!text.empty())
      text += ", ";
    text += entry.name;
  }
  return text;
}

/* the API that Default stands for on this platform */
RhiApi platform_api() {
#if defined(__APPLE__)
  return RhiApi::Metal;
#elif defined(_WIN32)
  return RhiApi::Direct3D11;
#else
  return RhiApi::OpenGL;
#endif
}

/* the end of M1, M2 and M4 where the views are drawn with QRhi and the
   platform's API: that API, or where the start-up check follows
   (check_start(), in mbview-qt check_renderer()) whichever API it finds */
std::string rhi_tail(const ProgramTexts &texts, bool check_follows) {
  return std::string(texts.drawn) + " with QRhi and " +
         (check_follows ? "the first API that works here" : rhi_api_name(RhiApi::Default));
}

}  // namespace

RendererOption take_renderer_option(int *argc, char **argv, const ProgramTexts &texts) {
  RendererOption option;
  /* the launcher's variables as main() found them, for a restart: Qt's xcb
     platform removes DESKTOP_STARTUP_ID */
  for (const char *variable : {"DESKTOP_STARTUP_ID", "XDG_ACTIVATION_TOKEN"}) {
    const char *value = std::getenv(variable);
    if (value != nullptr)
      option.launcher_env.emplace_back(variable, value);
  }
  if (argc == nullptr || argv == nullptr || *argc < 1)
    return option;
  static const char name[] = "--renderer";
  static const char prefix[] = "--renderer=";
  /* the line about the first bad element; the program's parser rejects it */
  std::string line;
  int kept = 1;
  bool look = true; /* nothing after "--" is looked at */
  for (int i = 1; i < *argc; i++) {
    char *element = argv[i];
    if (look && std::strcmp(element, "--") == 0) {
      look = false;
    }
    else if (look && std::strcmp(element, name) == 0) {
      /* the two-element form takes the next element only where it is a
         valid value; otherwise that element is looked at by itself */
      if (i + 1 < *argc && valid_renderer(argv[i + 1])) {
        option.given = true;
        option.value = argv[++i];
        continue;
      }
      if (line.empty())
        line = std::string(texts.name) + ": --renderer needs one of " + renderer_values;
    }
    else if (look && std::strncmp(element, prefix, sizeof(prefix) - 1) == 0) {
      const char *value = element + sizeof(prefix) - 1;
      if (valid_renderer(value)) {
        option.given = true;
        option.value = value;
        continue;
      }
      if (line.empty())
        line = value[0] == '\0'
                   ? std::string(texts.name) + ": --renderer needs one of " + renderer_values
                   : std::string(texts.name) + ": --renderer=" + value + " is not one of " + renderer_values;
    }
    argv[kept++] = element;
  }
  /* argv[argc] is nullptr again, and so are the slots the taken elements
     leave */
  for (int i = kept; i <= *argc; i++)
    argv[i] = nullptr;
  *argc = kept;
  if (!line.empty())
    std::fprintf(stderr, "%s\n", line.c_str());
  /* the copy, taken after the valid elements are gone: the two-element form
     leaves no value behind in it */
  option.arguments.assign(argv, argv + kept);
  return option;
}

RendererOption take_renderer_option(int *argc, char **argv) { return take_renderer_option(argc, argv, ProgramTexts()); }

const char *window_platform(Platform platform, const std::function<const char *(const char *)> &variable) {
  const auto value = [&variable](const char *name) {
    const char *text = variable(name);
    return std::string(text != nullptr ? text : "");
  };
  if (platform != Platform::Linux || !value("QT_QPA_PLATFORM").empty() || value("DISPLAY").empty())
    return nullptr;
  /* Qt takes Wayland where either of these says so */
  if (value("WAYLAND_DISPLAY").empty() && value("XDG_SESSION_TYPE") != "wayland")
    return nullptr;
  /* the desktop's names with colons between them: "ubuntu:GNOME" on Ubuntu */
  if ((":" + value("XDG_CURRENT_DESKTOP") + ":").find(":GNOME:") == std::string::npos)
    return nullptr;
  return "xcb;wayland";
}

QtArguments::QtArguments(int argc, char **argv, bool opens_window) : pointers_(argv, argv + argc) {
  const char *platform = nullptr;
  if (opens_window && argc > 0)
    platform = window_platform(this_platform(), [](const char *name) { return std::getenv(name); });
  if (platform != nullptr) {
    option_ = "-platform";
    platform_ = platform;
    /* right after the program's name: a -platform given by the user comes
       later, and Qt takes the last one */
    pointers_.insert(pointers_.begin() + 1, {option_.data(), platform_.data()});
  }
  argc_ = static_cast<int>(pointers_.size());
  pointers_.push_back(nullptr);
}

void choose_renderer(const BuildFacts &build, const ProgramTexts &texts, const char *value, Backend *backend,
                     RhiApi *api, std::string *message, const char *source, bool check_follows) {
  /* the default of the build and platform, without a line */
  const Backend default_backend = build.rhi ? Backend::Rhi : Backend::LegacyGL;
  *backend = default_backend;
  *api = RhiApi::Default;
  message->clear();
  if (value == nullptr || value[0] == '\0')
    return;
  /* the variable or the option with its value, as the line names it */
  const std::string name = std::string(source != nullptr ? source : "MB_RENDERER") + "=" + value;
  if (!parse_renderer(value, backend, api)) {
    *backend = default_backend;
    *api = RhiApi::Default;
    *message = std::string(texts.name) + ": " + name +
               " is not one of auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null; " +
               (default_backend == Backend::Rhi ? rhi_tail(texts, check_follows)
                                                : std::string(texts.drawn) + " with OpenGL");
  }
  else if (*backend == Backend::Null && !texts.null_drawing) {
    /* a program without a null drawing: the default of the build, and a line
       saying so */
    *backend = default_backend;
    *api = RhiApi::Default;
    *message = std::string(texts.name) + ": " + name + " is not possible here: " + texts.name +
               " has no null drawing; " +
               (default_backend == Backend::Rhi ? rhi_tail(texts, check_follows)
                                                : std::string(texts.drawn) + " with OpenGL");
  }
  else if (!built(build, *backend)) {
    /* the other backend, and a line saying so; where it is QRhi with the
       platform's API and the check follows, the check finds the API */
    resolve_backend(build, texts, backend, api, message);
    const std::string today = rhi_tail(texts, false);
    if (check_follows && *backend == Backend::Rhi && message->size() >= today.size() &&
        message->compare(message->size() - today.size(), today.size(), today) == 0)
      message->replace(message->size() - today.size(), today.size(), rhi_tail(texts, true));
  }
  else if (*backend == Backend::Rhi && !rhi_api_possible(*api)) {
    *api = RhiApi::Default;
    *message = std::string(texts.name) + ": " + name + " is not possible on this platform, which has " +
               possible_api_names() + "; " + rhi_tail(texts, check_follows);
  }
}

void choose_renderer(const BuildFacts &build, const char *value, Backend *backend, RhiApi *api, std::string *message,
                     const char *source, bool check_follows) {
  choose_renderer(build, ProgramTexts(), value, backend, api, message, source, check_follows);
}

void resolve_backend(const BuildFacts &build, const ProgramTexts &texts, Backend *backend, RhiApi *api,
                     std::string *message) {
  message->clear();
  if (built(build, *backend))
    return;
  if (*backend == Backend::Rhi) {
    *backend = Backend::LegacyGL;
    *api = RhiApi::Default;
    *message = std::string(texts.name) +
               ": this build has no QRhi drawing (it needs -DbuildQt6Rhi=ON, Qt 6.8 or later, Qt Shader Tools and "
               "Qt's private Gui headers); " +
               texts.drawn + " with OpenGL";
  }
  else {
    *backend = Backend::Rhi;
    *api = RhiApi::Default;
    *message = std::string(texts.name) +
               ": this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON); " + rhi_tail(texts, false);
  }
}

void resolve_backend(const BuildFacts &build, Backend *backend, RhiApi *api, std::string *message) {
  resolve_backend(build, ProgramTexts(), backend, api, message);
}

bool parse_renderer(const char *value, Backend *backend, RhiApi *api) {
  const struct {
    const char *name;
    Backend backend;
    RhiApi api;
  } names[] = {{"auto", Backend::Rhi, RhiApi::Default},        {"metal", Backend::Rhi, RhiApi::Metal},
               {"d3d11", Backend::Rhi, RhiApi::Direct3D11},    {"d3d12", Backend::Rhi, RhiApi::Direct3D12},
               {"vulkan", Backend::Rhi, RhiApi::Vulkan},       {"opengl", Backend::Rhi, RhiApi::OpenGL},
               {"legacy-gl", Backend::LegacyGL, RhiApi::Default}, {"null", Backend::Null, RhiApi::Default}};
  if (value == nullptr)
    return false;
  for (const auto &entry : names) {
    if (std::strcmp(value, entry.name) == 0) {
      *backend = entry.backend;
      *api = entry.api;
      return true;
    }
  }
  return false;
}

bool rhi_api_possible(RhiApi api) {
  switch (api) {
  case RhiApi::Default:
    return true;
  case RhiApi::Metal:
#if defined(__APPLE__)
    return true;
#else
    return false;
#endif
  case RhiApi::Direct3D11:
  case RhiApi::Direct3D12:
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
  case RhiApi::Vulkan:
#if QT_CONFIG(vulkan)
    return true;
#else
    return false;
#endif
  case RhiApi::OpenGL:
#if QT_CONFIG(opengl)
    return true;
#else
    return false;
#endif
  }
  return false;
}

const char *rhi_api_name(RhiApi api) {
  switch (api == RhiApi::Default ? platform_api() : api) {
  case RhiApi::OpenGL:
    return "OpenGL";
  case RhiApi::Metal:
    return "Metal";
  case RhiApi::Vulkan:
    return "Vulkan";
  case RhiApi::Direct3D11:
    return "Direct3D 11";
  case RhiApi::Direct3D12:
    return "Direct3D 12";
  case RhiApi::Default:
    break;
  }
  return "QRhi";
}

/*--------------------------------------------------------------------*/
/* The start-up check */

Platform platform_from_sysctl(int status, int value) {
  return status == 0 && value == 1 ? Platform::AppleSilicon : Platform::IntelMac;
}

Platform this_platform() {
#if defined(__APPLE__)
  int value = 0;
  size_t size = sizeof(value);
  const int status = sysctlbyname("hw.optional.arm64", &value, &size, nullptr, 0);
  return platform_from_sysctl(status, value);
#elif defined(_WIN32)
  return Platform::Windows;
#else
  return Platform::Linux;
#endif
}

/* The decision, after the program's choice (in mbview-qt choose_backend()):
     row 1   the legacy or null backend: draw as asked
     row 2   QRhi with a named API: draw as asked, no check
     row 3   QRhi with the platform's API, and the platform composes without
             QRhi (offscreen): draw, as without a check
     row 4   the chain's first API works: draw with it (M11 on a software
             renderer)
     row 5   a later API works (Windows, Linux): draw with it, M6
     rows 6 to 9 (Windows, Linux, Intel Mac), none works:
     row 6   an OpenGL QRhi was made and refused, the legacy drawing is
             built, the argument copy exists: restart with legacy-gl, M7
     row 7   no OpenGL QRhi was made, the legacy drawing is built: exit 14,
             M8 (b), since the legacy drawing needs an OpenGL context too
     row 8   the legacy drawing is not built: exit 14, M8 (a)
     row 9   as row 6 without the copy: exit 14, M8 (c)
     row 10  Apple Silicon, Metal fails: exit 14, M9, never an OpenGL probe
   The chains: Metal on a Mac (an Intel Mac with the legacy drawing adds one
   OpenGL probe, which decides only between the restart and the exit);
   Direct3D 11, Direct3D 12, Direct3D 11 on the software adapter where the
   software flag is not set, then OpenGL on Windows; OpenGL, then Vulkan
   elsewhere. A step is probed only where its API is possible and its probe
   compiled; the chain stops at the first API that works. */
StartDecision decide_start(const StartInput &input, const ProgramTexts &texts) {
  StartDecision decision;
  decision.api = input.api;
  /* rows 1 to 3: as asked, without a probe */
  if (input.backend != Backend::Rhi || input.api != RhiApi::Default || !input.rhi_platform)
    return decision;

  /* the chain of this platform, at most four steps */
  Step chain[4] = {};
  size_t steps = 0;
  switch (input.platform) {
  case Platform::AppleSilicon:
  case Platform::IntelMac:
    chain[steps++] = {RhiApi::Metal, false};
    break;
  case Platform::Windows:
    chain[steps++] = {RhiApi::Direct3D11, false};
    chain[steps++] = {RhiApi::Direct3D12, false};
    if (!input.software_flag)
      chain[steps++] = {RhiApi::Direct3D11, true};
    chain[steps++] = {RhiApi::OpenGL, false};
    break;
  case Platform::Linux:
    chain[steps++] = {RhiApi::OpenGL, false};
    chain[steps++] = {RhiApi::Vulkan, false};
    break;
  }
  auto probe_step = [&input, &decision](const Step &step) -> const ProbeResult * {
    if (!input.possible || !input.possible(step.api))
      return nullptr;
    if (!input.probeable || !input.probeable(step.api))
      return nullptr;
    ProbeResult probe = input.probe ? input.probe(step.api, step.software) : ProbeResult();
    /* the step, whatever the probe says */
    probe.api = step.api;
    probe.software = step.software;
    decision.probes.push_back(probe);
    return &decision.probes.back();
  };

  for (size_t i = 0; i < steps; i++) {
    const ProbeResult *probe = probe_step(chain[i]);
    if (probe == nullptr || !probe->works)
      continue;
    /* rows 4 and 5: the first API that works */
    const ProbeResult works = *probe;
    decision.action = StartAction::Draw;
    decision.api = works.api;
    if (decision.probes.size() == 1) {
      if (works.cpu_device)
        decision.line = std::string(texts.name) + ": " + texts.drawn + " with QRhi and " + rhi_api_name(works.api) +
                        software_tail(works);
    }
    else {
      std::string line;
      for (size_t k = 0; k + 1 < decision.probes.size(); k++) {
        const ProbeResult &failed = decision.probes[k];
        line += (k == 0 ? std::string(texts.name) + ": QRhi cannot draw with " + rhi_api_name(failed.api) + " here ("
                        : std::string("; nor with ") + rhi_api_name(failed.api) + " (") +
                failed.reason + ")";
      }
      decision.line =
          line + "; " + texts.drawn + " with QRhi and " + rhi_api_name(works.api) + software_tail(works);
    }
    return decision;
  }

  /* row 10: no fallback on Apple Silicon, in any build */
  decision.action = StartAction::Exit;
  decision.api = RhiApi::Default;
  if (input.platform == Platform::AppleSilicon) {
    decision.line = std::string(texts.name) + ": " + texts.cannot +
                    ": Metal cannot start on this Mac (no Metal device); " +
                    (input.legacy_built ? std::string("--renderer=legacy-gl ") + texts.draws + " with OpenGL"
                                        : std::string("this build has no legacy OpenGL drawing (it needs "
                                                      "-DbuildQt6LegacyGL=ON)"));
    return decision;
  }
  /* an Intel Mac with the legacy drawing: one OpenGL probe, for the rule of
     the restart only */
  if (input.platform == Platform::IntelMac && input.legacy_built)
    probe_step({RhiApi::OpenGL, false});
  bool opengl_made = false;
  for (const ProbeResult &probe : decision.probes)
    opengl_made = opengl_made || (probe.api == RhiApi::OpenGL && probe.made);

  /* row 6, else rows 8, 7 and 9: the first tail that applies */
  if (input.legacy_built && opengl_made && input.can_restart) {
    decision.action = StartAction::Restart;
    decision.api = RhiApi::Default;
    decision.line = std::string(texts.name) + ": QRhi cannot draw here (" +
                    reasons(decision.probes, texts.list_working) +
                    "); the program starts again with --renderer=legacy-gl, which draws with OpenGL";
    return decision;
  }
  const char *tail = !input.legacy_built ? "this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)"
                     : !opengl_made
                         ? "the legacy OpenGL drawing needs an OpenGL context, which cannot be made here"
                         : "this program cannot start again by itself; --renderer=legacy-gl draws with OpenGL";
  decision.line = std::string(texts.name) + ": " + texts.cannot + " here: QRhi cannot draw (" +
                  reasons(decision.probes, texts.list_working) + "), and " + tail +
                  " (--renderer=<api> draws with that API without this check)";
  return decision;
}

StartDecision decide_start(const StartInput &input) { return decide_start(input, ProgramTexts()); }

StartInput start_input(const StartRequest &request, const RendererOption &option, int verbose, ProbeFeature feature) {
  StartInput input;
  input.platform = hooks.replace_platform ? hooks.platform : this_platform();
  input.backend = request.backend;
  input.api = request.api;
  input.legacy_built = request.legacy_built;
  input.can_restart = !option.arguments.empty() && !hooks.withhold_copy;
  input.possible = rhi_api_possible;
  std::function<ProbeResult(RhiApi, bool)> probe = hooks.probe;
#ifdef MBRENDERER_HAVE_PROBE
  input.rhi_platform = hooks.replace_rhi_platform ? hooks.rhi_platform : rhi_backend::platform_draws();
  input.software_flag = rhi_backend::prefer_software();
  /* a lambda: the probe's name has two overloads */
  if (!probe)
    probe = [feature](RhiApi api, bool software) { return rhi_backend::probe_api(api, software, feature); };
  input.probeable = [verbose](RhiApi api) {
    const bool built = rhi_backend::probe_built(api);
    if (!built && verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: %s skipped (this build has no %s probe)\n", rhi_api_name(api),
                   rhi_api_name(api));
    return built;
  };
#else
  /* no probes in this build: nothing is probed, and a QRhi request with the
     platform's API (mbview-qt makes none here) draws as asked (row 3) unless
     a test hook says the platform composes with QRhi */
  input.rhi_platform = hooks.replace_rhi_platform && hooks.rhi_platform;
  input.probeable = [](RhiApi) { return false; };
  (void)feature;
#endif
  input.probe = [probe, verbose](RhiApi api, bool software) {
    probe_calls++;
    const ProbeResult result = probe ? probe(api, software) : ProbeResult();
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: %s %s%s%s%s in %.2f ms\n", rhi_api_name(api),
                   result.works ? "works" : result.made ? "refused" : "failed",
                   result.works ? (result.device.empty() ? "" : " (") : " (",
                   result.works ? result.device.c_str() : result.reason.c_str(),
                   result.works ? (result.device.empty() ? "" : ")") : ")", result.ms);
    return result;
  };
  return input;
}

StartInput start_input(const StartRequest &request, const RendererOption &option, int verbose) {
  return start_input(request, option, verbose, ProbeFeature::Instancing);
}

std::vector<std::string> restart_arguments(const std::vector<std::string> &arguments) {
  std::vector<std::string> list;
  if (arguments.empty())
    return list;
  list.push_back(arguments[0]);
  list.push_back(restart_option);
  list.insert(list.end(), arguments.begin() + 1, arguments.end());
  return list;
}

int restart_program(const std::string &path, const std::vector<std::string> &arguments, RestartMode mode) {
  static const char failed[] = "mbview-qt: the program could not start again with --renderer=legacy-gl (%s)\n";
  if (arguments.empty()) {
    std::fprintf(stderr, failed, "it could not be started");
    return status_cannot_draw;
  }
#ifndef _WIN32
  if (mode == RestartMode::Exec) {
    /* the same process: the alarm, the signal mask and the environment stay */
    std::vector<std::string> strings = arguments;
    std::vector<char *> list;
    for (std::string &argument : strings)
      list.push_back(&argument[0]);
    list.push_back(nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    if (path.empty())
      execvp(list[0], list.data());
    else
      execv(path.c_str(), list.data());
    const int cause = errno;
    std::fprintf(stderr, failed, std::strerror(cause));
    return status_cannot_draw;
  }
#else
  (void)mode;
#endif
  /* a child with this process's standard channels, waited for */
  QProcess process;
  process.setProgram(path.empty() ? QString::fromLocal8Bit(arguments[0].c_str()) : QString::fromUtf8(path.c_str()));
  QStringList list;
  for (size_t i = 1; i < arguments.size(); i++)
    list << QString::fromLocal8Bit(arguments[i].c_str());
  process.setArguments(list);
  process.setProcessChannelMode(QProcess::ForwardedChannels);
  process.setInputChannelMode(QProcess::ForwardedInputChannel);
  process.start();
  if (!process.waitForStarted(-1)) {
    std::fprintf(stderr, failed, "it could not be started");
    return status_cannot_draw;
  }
  /* in an event loop: Qt's hidden windows of this process live on, and on
     Windows a program that sends a message to all windows waits until each
     has answered */
  if (QCoreApplication::instance() != nullptr) {
    QEventLoop loop;
    QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
    loop.exec();
  }
  /* where the loop ended before the child */
  process.waitForFinished(-1);
  if (process.exitStatus() == QProcess::CrashExit) {
    std::fprintf(stderr, failed, "it crashed");
    return status_cannot_draw;
  }
  /* the child's status, whatever its sign */
  return process.exitCode();
}

void set_check_hooks(const CheckHooks &replacements) { hooks = replacements; }

int check_probe_calls() { return probe_calls; }

StartDecision check_start(const StartRequest &request, const RendererOption &option, int verbose, int *status,
                          const ProgramTexts &texts, ProbeFeature feature) {
  /* where nothing is checked: draw as asked */
  StartDecision asked;
  asked.api = request.api;
  /* rows 1 and 2: the legacy or null backend, or a QRhi API named */
  if (request.backend != Backend::Rhi || request.api != RhiApi::Default)
    return asked;
  /* the probes need the QApplication; a host that made a window already has
     views that drew with the API chosen: nothing changes */
  if (qobject_cast<QApplication *>(QCoreApplication::instance()) == nullptr) {
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: no QApplication, nothing checked\n");
    return asked;
  }
  if (!QApplication::topLevelWidgets().isEmpty()) {
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: a window exists already, nothing checked\n");
    return asked;
  }
  if (verbose >= 2)
    std::fprintf(stderr, "dbg2  renderer check started at %lld\n", epoch_ms());
  const StartDecision decision = decide_start(start_input(request, option, verbose, feature), texts);
  if (!decision.line.empty())
    std::fprintf(stderr, "%s\n", decision.line.c_str());
  switch (decision.action) {
  case StartAction::Draw:
    /* the program gives its views this API before any view exists */
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check done at %lld: draw with %s\n", epoch_ms(),
                   rhi_api_name(decision.api));
    return decision;
  case StartAction::Exit:
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check done at %lld: exit %d\n", epoch_ms(), status_cannot_draw);
    *status = status_cannot_draw;
    return decision;
  case StartAction::Restart:
    break;
  }
  if (verbose >= 2)
    std::fprintf(stderr, "dbg2  renderer check done at %lld: restart with %s\n", epoch_ms(), restart_option);
  /* the program's path while the QApplication exists, as UTF-8, so that a
     child on Windows gets it without the local code page; argv[0] with the
     search path where it has none */
  const std::string path = QCoreApplication::applicationFilePath().toUtf8().toStdString();
#ifdef _WIN32
  /* a child, waited for here: its status is the program's */
  *status = restart_program(path, restart_arguments(option.arguments), RestartMode::Child);
#else
  /* the exec follows in finish_renderer_check(), when the QApplication and
     its display connection are gone */
  pending_restart.due = true;
  pending_restart.path = path;
  pending_restart.arguments = restart_arguments(option.arguments);
  pending_restart.launcher_env = option.launcher_env;
  *status = status_cannot_draw;
#endif
  return decision;
}

StartDecision check_start(const StartRequest &request, const RendererOption &option, int verbose, int *status) {
  return check_start(request, option, verbose, status, ProgramTexts(), ProbeFeature::Instancing);
}

int finish_renderer_check(int status) {
#ifndef _WIN32
  if (pending_restart.due) {
    pending_restart.due = false;
    /* the launcher's variables as main() found them, then the new image */
    for (const auto &variable : pending_restart.launcher_env)
      setenv(variable.first.c_str(), variable.second.c_str(), 1);
    return restart_program(pending_restart.path, pending_restart.arguments, RestartMode::Exec);
  }
#endif
  return status;
}

}  // namespace mbvq
