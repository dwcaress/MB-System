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
 * The choice of the backend from the command line (mbvq.h): the option
 * --renderer, taken out of argv before a program parses its options, comes
 * before MB_RENDERER, and the programs a program starts get its value. Then
 * the start-up check (mbvq_choice.h): after the QApplication and before any
 * widget, the QRhi API that can draw here where none was named, else a
 * restart with the legacy OpenGL drawing or the end of the start with status
 * 14. No QRhi header: the probes are in mbvq_rhi_probe.cc, and the choice is
 * the same in every build.
 */

#include <QApplication>
#include <QCoreApplication>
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

/* --renderer's value as choose_backend() took it, for the programs this one
   starts; empty where the option was not given */
std::string tools_renderer;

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
/* the restart check_renderer() decided on, for finish_renderer_check() */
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

/* "<API>: <reason>" for each probe, "; " between them, for M7 and M8 */
std::string reasons(const std::vector<ProbeResult> &probes) {
  std::string text;
  for (const ProbeResult &probe : probes) {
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

}  // namespace

RendererOption take_renderer_option(int *argc, char **argv) {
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
        line = std::string("mbview-qt: --renderer needs one of ") + renderer_values;
    }
    else if (look && std::strncmp(element, prefix, sizeof(prefix) - 1) == 0) {
      const char *value = element + sizeof(prefix) - 1;
      if (valid_renderer(value)) {
        option.given = true;
        option.value = value;
        continue;
      }
      if (line.empty())
        line = value[0] == '\0' ? std::string("mbview-qt: --renderer needs one of ") + renderer_values
                                : std::string("mbview-qt: --renderer=") + value + " is not one of " + renderer_values;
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

/* The decision, after choose_backend():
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
StartDecision decide_start(const StartInput &input) {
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
        decision.line = std::string("mbview-qt: the views are drawn with QRhi and ") + rhi_api_name(works.api) +
                        software_tail(works);
    }
    else {
      std::string line;
      for (size_t k = 0; k + 1 < decision.probes.size(); k++) {
        const ProbeResult &failed = decision.probes[k];
        line += (k == 0 ? std::string("mbview-qt: QRhi cannot draw with ") + rhi_api_name(failed.api) + " here ("
                        : std::string("; nor with ") + rhi_api_name(failed.api) + " (") +
                failed.reason + ")";
      }
      decision.line =
          line + "; the views are drawn with QRhi and " + rhi_api_name(works.api) + software_tail(works);
    }
    return decision;
  }

  /* row 10: no fallback on Apple Silicon, in any build */
  decision.action = StartAction::Exit;
  decision.api = RhiApi::Default;
  if (input.platform == Platform::AppleSilicon) {
    decision.line = std::string("mbview-qt: the views cannot be drawn: Metal cannot start on this Mac (no Metal "
                                "device); ") +
                    (input.legacy_built ? "--renderer=legacy-gl draws them with OpenGL"
                                        : "this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)");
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
    decision.line = "mbview-qt: QRhi cannot draw here (" + reasons(decision.probes) +
                    "); the program starts again with --renderer=legacy-gl, which draws with OpenGL";
    return decision;
  }
  const char *tail = !input.legacy_built ? "this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)"
                     : !opengl_made
                         ? "the legacy OpenGL drawing needs an OpenGL context, which cannot be made here"
                         : "this program cannot start again by itself; --renderer=legacy-gl draws with OpenGL";
  decision.line = "mbview-qt: the views cannot be drawn here: QRhi cannot draw (" + reasons(decision.probes) +
                  "), and " + tail + " (--renderer=<api> draws with that API without this check)";
  return decision;
}

StartInput start_input(const RendererOption &option, int verbose) {
  StartInput input;
  input.platform = hooks.replace_platform ? hooks.platform : this_platform();
  input.backend = backend();
  input.api = rhi_api();
  input.legacy_built = backend_built(Backend::LegacyGL);
  input.can_restart = !option.arguments.empty() && !hooks.withhold_copy;
  input.possible = rhi_api_possible;
  std::function<ProbeResult(RhiApi, bool)> probe = hooks.probe;
#ifdef MBVQ_HAVE_RHI
  input.rhi_platform = hooks.replace_rhi_platform ? hooks.rhi_platform : rhi_backend::platform_draws();
  input.software_flag = rhi_backend::prefer_software();
  if (!probe)
    probe = rhi_backend::probe_api;
  input.probeable = [verbose](RhiApi api) {
    const bool built = rhi_backend::probe_built(api);
    if (!built && verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: %s skipped (this build has no %s probe)\n", rhi_api_name(api),
                   rhi_api_name(api));
    return built;
  };
#else
  /* without QRhi the backend is never QRhi, and nothing is probed */
  input.rhi_platform = hooks.replace_rhi_platform && hooks.rhi_platform;
  input.probeable = [](RhiApi) { return false; };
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

StartNext check_renderer(const RendererOption &option, int verbose, int *status) {
  /* rows 1 and 2: the legacy or null backend, or a QRhi API named */
  if (backend() != Backend::Rhi || rhi_api() != RhiApi::Default)
    return StartNext::Go;
  /* the probes need the QApplication; a host that made a window already has
     views that drew with the API chosen: nothing changes */
  if (qobject_cast<QApplication *>(QCoreApplication::instance()) == nullptr) {
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: no QApplication, nothing checked\n");
    return StartNext::Go;
  }
  if (!QApplication::topLevelWidgets().isEmpty()) {
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check: a window exists already, nothing checked\n");
    return StartNext::Go;
  }
  if (verbose >= 2)
    std::fprintf(stderr, "dbg2  renderer check started at %lld\n", epoch_ms());
  const StartDecision decision = decide_start(start_input(option, verbose));
  if (!decision.line.empty())
    std::fprintf(stderr, "%s\n", decision.line.c_str());
  switch (decision.action) {
  case StartAction::Draw:
    /* before any view exists: the views take it when they are made */
    set_rhi_api(decision.api);
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check done at %lld: draw with %s\n", epoch_ms(),
                   rhi_api_name(decision.api));
    return StartNext::Go;
  case StartAction::Exit:
    if (verbose >= 2)
      std::fprintf(stderr, "dbg2  renderer check done at %lld: exit %d\n", epoch_ms(), status_cannot_draw);
    *status = status_cannot_draw;
    return StartNext::End;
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
  return StartNext::End;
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
