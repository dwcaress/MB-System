/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_choice_test.cc  11/28/2026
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
 * Test program of the choice of the mbview-qt backend from the command line,
 * built in every build (with QRhi, with the legacy OpenGL backend, or both).
 * Every mode has a watchdog and exits by itself; none opens a window.
 *
 *   mbview_qt_choice_test --option   the option --renderer of mbgrdviz-qt
 *        and mbeditviz-qt (take_renderer_option) on argument lists: both
 *        forms, repeats, "--", unknown, empty and missing values, case, no
 *        abbreviations, the order of the rest, argv[argc] and the copy of
 *        the arguments; the lines that name the option (choose_renderer);
 *        its precedence over MB_RENDERER and the value for the programs a
 *        program starts (choose_backend, renderer_for_tools); then, in a
 *        process of its own per case (--choose), the lines on stderr of a
 *        start
 *   mbview_qt_choice_test --choose [argument ...]   a start as the programs
 *        make it, without a window and without the start-up check: the option
 *        taken out of this command line, then the choice; the result on
 *        stdout, for --option
 *   mbview_qt_choice_test --decide   the start-up check's decision
 *        (decide_start) on the four platforms with scripted probes: rows 1 to
 *        10, the probes made and their order, the exact lines M6 to M11 and
 *        the tails of M1, M2 and M4 where a check follows (P1 is --option's);
 *        the arguments of a restart (restart_arguments), the launcher's
 *        variables it sets again (take_renderer_option) and the platform
 *        from the sysctl (platform_from_sysctl; this_platform() of an arm64
 *        build); the choice library with the facts of both kinds of build
 *        (M3, M4) and with this build's, the request of the check
 *        (start_input) and the check without a QApplication (check_start);
 *        the library with mbwcdview's texts and its OpenGL probe's feature
 *        (ProgramTexts, ProbeFeature): its lines, P1 too where stderr can be
 *        read through a pipe (POSIX), null not possible, and the failure list
 *        without the probes that work, against mbview-qt's, which names them;
 *        the windows through X11 on GNOME's desktop under Wayland and nowhere
 *        else (window_platform), and the arguments for the QApplication
 *        (QtArguments)
 *   mbview_qt_choice_test --restart   the restart (restart_program), in
 *        processes of their own: this program replaces itself by exec with
 *        --renderer=legacy-gl second, the same process ID and the arguments
 *        kept (POSIX only); a child (--restart-end) that exits 3 while this
 *        process handles its events, one that exits 4 after the event loops
 *        of this process ended, one that crashes and one that cannot start;
 *        an exec of a missing file, which is a child too on Windows
 *   mbview_qt_choice_test --check   the programs' path through the check
 *        (check_renderer, then finish_renderer_check after the
 *        QApplication's scope) with the test hooks, each row in a process of
 *        its own: row 1; row 6 with a real exec, whose image does nothing in
 *        its own check, and the launcher's variables set again (POSIX only:
 *        on Windows the restart is a waited child, and row 6 is skipped);
 *        rows 8 and 9;
 *        a draw, with the API set for the views; the late call after a
 *        widget. A row this build cannot reach is skipped (its process exits
 *        77)
 *   mbview_qt_choice_test --check --row10   on a Mac with a display (not run
 *        by ctest): Metal's failure scripted on the real platform; exit 14
 *        and no OpenGL probe; an arm64 build fails, not skips, where
 *        this_platform() is not Apple Silicon
 *   mbview_qt_choice_test --platform   the real platform and probe: on the
 *        offscreen platform, which composes without QRhi, nothing is probed
 *        (QRhi builds; 77 elsewhere)
 *   mbview_qt_choice_test --probe all|metal|d3d11|d3d12|warp|vulkan|opengl
 *        [--repeat n]   the real probes, printed (needs a display; not run by
 *        ctest; -NSAppSleepDisabled YES is accepted)
 *   mbview_qt_choice_test --chain [--widget-first] [--renderer=...]   the
 *        decision with the real probes, printed, never restarting; with
 *        --widget-first the check after a widget does nothing (needs a
 *        display; not run by ctest)
 */

#include <QApplication>
#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_choice.h"

namespace {

using mbvq::Backend;
using mbvq::RhiApi;

int failures = 0;
int checks = 0;

void check(bool ok, const std::string &what) {
  checks++;
  std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
    failures++;
}

int result() {
  std::printf("%d of %d checks passed\n", checks - failures, checks);
  return failures == 0 ? 0 : 1;
}

/* the test ends after seconds even if it hangs */
void start_watchdog(int seconds, const char *mode) {
  std::thread([seconds, mode] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::fprintf(stderr, "mbview_qt_choice_test %s: watchdog, stopped after %d s\n", mode, seconds);
    std::fflush(stdout);
    std::_Exit(4);
  }).detach();
}

/* the images of an exec chain: each starts its own watchdog thread, which
   bounds that image and ends at its exec. An alarm cannot bound the chain:
   macOS starts it again from its full value at each exec, and alarm()
   rounds the time left. So the images count themselves in the environment,
   which the exec keeps (the parents start each run at 0): a third image,
   which only a fault that makes exec again and again starts, ends the chain
   with a FAIL line. On Windows a restart is a waited child, with a watchdog
   of its own, and ctest makes none there. */
void count_exec_image() {
#ifndef _WIN32
  const char *text = std::getenv("MBVQ_CHOICE_TEST_IMAGE");
  const int image = (text != nullptr ? std::atoi(text) : 0) + 1;
  if (image >= 3) {
    std::printf("FAIL: an exec loop: image %d\n", image);
    std::fflush(stdout);
    std::_Exit(4);
  }
  setenv("MBVQ_CHOICE_TEST_IMAGE", std::to_string(image).c_str(), 1);
#endif
}

/* the values of --renderer and MB_RENDERER, as the lines about a bad one
   list them */
const std::string values = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null";

/* the default of this build, as mbvq_ui.cc has it: QRhi wherever it is
   built, on every platform, whose API the programs confirm at the start
   (check_renderer()); otherwise the legacy OpenGL backend */
#ifdef MBVQ_HAVE_RHI
const Backend default_backend = Backend::Rhi;
#else
const Backend default_backend = Backend::LegacyGL;
#endif

/* a QRhi API this platform cannot have, and one it has */
#if defined(__APPLE__)
const std::string impossible = "d3d11";
const std::string named = "metal";
const RhiApi named_api = RhiApi::Metal;
#else
const std::string impossible = "metal";
const std::string named = "opengl";
const RhiApi named_api = RhiApi::OpenGL;
#endif

const char *backend_name(Backend backend) {
  switch (backend) {
  case Backend::LegacyGL:
    return "legacy-gl";
  case Backend::Null:
    return "null";
  case Backend::Rhi:
    return "rhi";
  }
  return "?";
}

const char *api_name(RhiApi api) {
  switch (api) {
  case RhiApi::Default:
    return "default";
  case RhiApi::OpenGL:
    return "opengl";
  case RhiApi::Metal:
    return "metal";
  case RhiApi::Vulkan:
    return "vulkan";
  case RhiApi::Direct3D11:
    return "d3d11";
  case RhiApi::Direct3D12:
    return "d3d12";
  }
  return "?";
}

std::string joined(const std::vector<std::string> &list) {
  std::string text;
  for (const std::string &item : list)
    text += (text.empty() ? "" : " ") + (item.empty() ? std::string("''") : item);
  return text.empty() ? std::string("(nothing)") : text;
}

/* the MB_RENDERER names of the QRhi APIs this platform can have, as the line
   of an impossible one lists them */
std::string possible_names() {
  const struct {
    RhiApi api;
    const char *name;
  } names[] = {{RhiApi::Metal, "metal"},   {RhiApi::Direct3D11, "d3d11"}, {RhiApi::Direct3D12, "d3d12"},
               {RhiApi::Vulkan, "vulkan"}, {RhiApi::OpenGL, "opengl"}};
  std::string text;
  for (const auto &entry : names) {
    if (!mbvq::rhi_api_possible(entry.api))
      continue;
    if (!text.empty())
      text += ", ";
    text += entry.name;
  }
  return text;
}

/* what the build makes of a backend it lacks (M3, M4); empty where it has it */
std::string lacking_line(Backend backend) {
  RhiApi api = RhiApi::Default;
  std::string line;
  mbvq::resolve_backend(&backend, &api, &line);
  return line;
}

/* an argument list as main() gets it: the program, the arguments and a
   nullptr after them */
class Arguments {
 public:
  explicit Arguments(const std::vector<std::string> &arguments) {
    strings_.push_back("mbview_qt_choice_test");
    strings_.insert(strings_.end(), arguments.begin(), arguments.end());
    for (std::string &argument : strings_)
      pointers_.push_back(argument.data());
    pointers_.push_back(nullptr);
  }
  Arguments(const Arguments &) = delete;
  Arguments &operator=(const Arguments &) = delete;

  int argc() const { return static_cast<int>(strings_.size()); }
  char **argv() { return pointers_.data(); }

 private:
  std::vector<std::string> strings_;
  std::vector<char *> pointers_;
};

/* the option taken out of an argument list */
mbvq::RendererOption option_of(const std::vector<std::string> &list) {
  Arguments arguments(list);
  int argc = arguments.argc();
  return mbvq::take_renderer_option(&argc, arguments.argv());
}

/*--------------------------------------------------------------------*/
/* the pre-pass on argument lists (the syntax of the option) */
struct Case {
  const char *what;
  std::vector<std::string> in;  /* the arguments after argv[0] */
  std::vector<std::string> out; /* what the program's parser gets after argv[0] */
  const char *value;            /* the value taken; nullptr: none */
};

void check_case(const Case &c) {
  Arguments arguments(c.in);
  const int size = arguments.argc();
  const std::vector<char *> before(arguments.argv(), arguments.argv() + size);
  int argc = size;
  char **argv = arguments.argv();
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  /* argc lowered, argv[argc] still nullptr, argv[0] unchanged, and every
     element left one of the given ones, in their order */
  bool ok = argc >= 1 && argc <= size && argv[argc] == nullptr && argv[0] == before[0];
  std::vector<std::string> rest;
  int next = 1;
  for (int i = 1; ok && i < argc; i++) {
    while (next < size && before[next] != argv[i])
      next++;
    ok = next < size;
    if (ok) {
      rest.push_back(argv[i]);
      next++;
    }
  }
  /* the copy is the argument list as the program's parser gets it */
  std::vector<std::string> copy(1, "mbview_qt_choice_test");
  copy.insert(copy.end(), c.out.begin(), c.out.end());
  ok = ok && rest == c.out && option.given == (c.value != nullptr) &&
       option.value == std::string(c.value != nullptr ? c.value : "") && option.arguments == copy;
  check(ok, std::string(c.what) + ": " + joined(c.in) + " leaves " + joined(rest) +
                (option.given ? ", --renderer " + option.value : std::string(", no value")));
}

void check_syntax() {
  const Case cases[] = {
      {"--renderer=V is taken out", {"--renderer=metal"}, {}, "metal"},
      {"--renderer V: both elements are taken out, no value is left behind", {"--renderer", "metal"}, {}, "metal"},
      {"the order of the rest is kept",
       {"-I", "map.grd", "--renderer=null", "-V", "--test"},
       {"-I", "map.grd", "-V", "--test"},
       "null"},
      {"the two-element form among other arguments",
       {"-V", "--renderer", "opengl", "-I", "map.grd"},
       {"-V", "-I", "map.grd"},
       "opengl"},
      {"repeated: all are taken out, the last one counts",
       {"--renderer=auto", "-V", "--renderer", "legacy-gl", "--renderer=vulkan"},
       {"-V"},
       "vulkan"},
      {"every value of MB_RENDERER is taken",
       {"--renderer=auto", "--renderer=metal", "--renderer=d3d11", "--renderer=d3d12", "--renderer=vulkan",
        "--renderer=opengl", "--renderer=legacy-gl", "--renderer", "null"},
       {},
       "null"},
      {"nothing after -- is looked at",
       {"--renderer=d3d12", "--", "--renderer=null", "--renderer", "auto"},
       {"--", "--renderer=null", "--renderer", "auto"},
       "d3d12"},
      {"-- first: nothing is taken", {"--", "--renderer=metal"}, {"--", "--renderer=metal"}, nullptr},
      {"an unknown value stays for the program's parser",
       {"--renderer=bogus", "-V"},
       {"--renderer=bogus", "-V"},
       nullptr},
      {"case counts", {"--renderer=Metal"}, {"--renderer=Metal"}, nullptr},
      {"an empty value stays", {"--renderer="}, {"--renderer="}, nullptr},
      {"a missing value stays", {"-V", "--renderer"}, {"-V", "--renderer"}, nullptr},
      {"--renderer before an element that is no value: both stay",
       {"--renderer", "bogus", "-H"},
       {"--renderer", "bogus", "-H"},
       nullptr},
      {"--renderer before an empty element: both stay", {"--renderer", ""}, {"--renderer", ""}, nullptr},
      {"--renderer before --: both stay, and -- still ends the search",
       {"--renderer", "--", "--renderer=metal"},
       {"--renderer", "--", "--renderer=metal"},
       nullptr},
      {"--renderer before another --renderer form: that one is looked at by itself",
       {"--renderer", "--renderer=metal"},
       {"--renderer"},
       "metal"},
      {"a valid value, then an unknown one: the unknown one stays",
       {"--renderer=null", "--renderer=bogus"},
       {"--renderer=bogus"},
       "null"},
      {"no abbreviations", {"--rend=metal", "--render", "metal"}, {"--rend=metal", "--render", "metal"}, nullptr},
      {"no other spelling",
       {"-renderer=metal", "--Renderer=metal", "--renderers=metal", "--renderer-gl", "metal"},
       {"-renderer=metal", "--Renderer=metal", "--renderers=metal", "--renderer-gl", "metal"},
       nullptr},
      {"another separator after --renderer is no form of the option",
       {"--renderer:metal", "--renderer_null"},
       {"--renderer:metal", "--renderer_null"},
       nullptr},
      {"a valid value with -H is taken", {"--renderer=metal", "-H"}, {"-H"}, "metal"},
      {"an unknown value with -H stays", {"--renderer=bogus", "-H"}, {"--renderer=bogus", "-H"}, nullptr},
      {"an API this platform may lack is taken (the choice says so)", {"--renderer=d3d11"}, {}, "d3d11"},
      {"the known limit: an option's value spelled as the option is taken", {"-I", "--renderer=null"}, {"-I"}, "null"},
      {"no arguments", {}, {}, nullptr},
  };
  for (const Case &c : cases)
    check_case(c);

  /* no argument list at all: nothing taken, no copy */
  const mbvq::RendererOption none = mbvq::take_renderer_option(nullptr, nullptr);
  check(!none.given && none.value.empty() && none.arguments.empty(), "no argument list: nothing is taken");

  /* argc 0, as a program started with an empty argv gets it: nothing taken,
     argc and argv as they were, no copy (argv[0] is set here, so that a
     weaker guard gives a FAIL line rather than a crash) */
  char program[] = "mbview_qt_choice_test";
  char *list[] = {program, nullptr};
  int zero = 0;
  const mbvq::RendererOption empty = mbvq::take_renderer_option(&zero, list);
  check(zero == 0 && !empty.given && empty.value.empty() && empty.arguments.empty() && list[0] == program &&
            list[1] == nullptr,
        "argc 0: nothing is taken, argc and argv stay as they are, no copy");
}

/*--------------------------------------------------------------------*/
/* the lines that name the option, M1 to M4 (choose_renderer with a source) */
void check_lines() {
  const bool rhi = mbvq::backend_built(Backend::Rhi);
  const bool legacy = mbvq::backend_built(Backend::LegacyGL);
  const std::string platform = mbvq::rhi_api_name(RhiApi::Default);
  const std::string drawn = default_backend == Backend::Rhi ? "QRhi and " + platform : std::string("OpenGL");
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Default;
  std::string option_line = "before", variable_line = "before";

  /* an unknown value (M1): the option never passes one, a host might */
  const std::string m1_tail = " is not one of " + values + "; the views are drawn with " + drawn;
  mbvq::choose_renderer("Metal", &backend, &api, &option_line, "--renderer");
  mbvq::choose_renderer("Metal", &backend, &api, &variable_line);
  check(option_line == "mbview-qt: --renderer=Metal" + m1_tail &&
            variable_line == "mbview-qt: MB_RENDERER=Metal" + m1_tail && backend == default_backend,
        "an unknown value: M1 names --renderer=<value> for the option, MB_RENDERER=<value> by default (" +
            option_line + ")");

  /* an API this platform cannot have (M2); without QRhi M3, which names neither */
  mbvq::choose_renderer(impossible.c_str(), &backend, &api, &option_line, "--renderer");
  const Backend option_backend = backend;
  mbvq::choose_renderer(impossible.c_str(), &backend, &api, &variable_line);
  if (rhi) {
    const std::string tail = " is not possible on this platform, which has " + possible_names() +
                             "; the views are drawn with QRhi and " + platform;
    check(option_line == "mbview-qt: --renderer=" + impossible + tail &&
              variable_line == "mbview-qt: MB_RENDERER=" + impossible + tail && option_backend == Backend::Rhi &&
              backend == Backend::Rhi && api == RhiApi::Default,
          "an API this platform cannot have: M2 names --renderer=" + impossible + " for the option (" + option_line +
              ")");
  }
  else {
    const std::string m3 = lacking_line(Backend::Rhi);
    /* M3's text, pinned here: the test that pins M4's is built only with QRhi */
    check(m3 == "mbview-qt: this build has no QRhi drawing (it needs -DbuildQt6Rhi=ON, Qt 6.8 or later, Qt Shader "
                "Tools and Qt's private Gui headers); the views are drawn with OpenGL",
          "M3's text (" + m3 + ")");
    check(!m3.empty() && option_line == m3 && variable_line == m3 && option_backend == Backend::LegacyGL &&
              backend == Backend::LegacyGL,
          "an API in a build without QRhi: M3, as from MB_RENDERER (" + option_line + ")");
  }

  /* a backend this build lacks (M3, M4) names no source; a valid value gives
     no line */
  mbvq::choose_renderer("legacy-gl", &backend, &api, &option_line, "--renderer");
  if (legacy)
    check(option_line.empty() && backend == Backend::LegacyGL, "--renderer=legacy-gl where it is built: no line");
  else
    check(!option_line.empty() && option_line == lacking_line(Backend::LegacyGL) && backend == Backend::Rhi,
          "--renderer=legacy-gl in a build without it: M4, as from MB_RENDERER (" + option_line + ")");
  mbvq::choose_renderer("auto", &backend, &api, &option_line, "--renderer");
  if (rhi)
    check(option_line.empty() && backend == Backend::Rhi && api == RhiApi::Default, "--renderer=auto: no line");
  else
    check(!option_line.empty() && option_line == lacking_line(Backend::Rhi) && backend == Backend::LegacyGL,
          "--renderer=auto in a build without QRhi: M3, as from MB_RENDERER (" + option_line + ")");
  mbvq::choose_renderer("null", &backend, &api, &option_line, "--renderer");
  check(option_line.empty() && backend == Backend::Null, "--renderer=null: no line");
}

/*--------------------------------------------------------------------*/
/* the precedence over MB_RENDERER and the value for the programs started
   (before any QCoreApplication: the legacy OpenGL backend sets its
   attributes in choose_backend) */
void check_precedence() {
  const Backend rhi_or_legacy = mbvq::backend_built(Backend::Rhi) ? Backend::Rhi : Backend::LegacyGL;
  const bool legacy = mbvq::backend_built(Backend::LegacyGL);

  check(mbvq::renderer_for_tools().empty(), "before any choice: the programs started get the environment as it is");

  qputenv("MB_RENDERER", "null");
  mbvq::choose_backend(option_of({"--renderer=auto"}));
  check(mbvq::backend() == rhi_or_legacy && mbvq::rhi_api() == RhiApi::Default && mbvq::renderer_for_tools() == "auto",
        "--renderer=auto with MB_RENDERER=null: auto, MB_RENDERER is not read (" +
            std::string(backend_name(mbvq::backend())) + "); the programs started get auto");

  qputenv("MB_RENDERER", "auto");
  mbvq::choose_backend(option_of({"--renderer", "null"}));
  check(mbvq::backend() == Backend::Null && mbvq::renderer_for_tools() == "null",
        "--renderer null with MB_RENDERER=auto: the null backend (" + std::string(backend_name(mbvq::backend())) +
            "); the programs started get null");

  qputenv("MB_RENDERER", "null");
  mbvq::choose_backend(option_of({"--renderer=" + named}));
  check(mbvq::backend() == rhi_or_legacy &&
            mbvq::rhi_api() == (rhi_or_legacy == Backend::Rhi ? named_api : RhiApi::Default) &&
            mbvq::renderer_for_tools() == named,
        "--renderer=" + named + " with MB_RENDERER=null: " + backend_name(mbvq::backend()) + " with " +
            api_name(mbvq::rhi_api()) + "; the programs started get " + named);

  mbvq::choose_backend(option_of({"-V"}));
  check(mbvq::backend() == Backend::Null && mbvq::renderer_for_tools().empty(),
        "without --renderer MB_RENDERER=null is read (" + std::string(backend_name(mbvq::backend())) +
            "); the programs started get the environment as it is");

  qputenv("MB_RENDERER", "auto");
  mbvq::choose_backend(option_of({"--renderer=null"}));
  mbvq::set_backend_from_environment();
  check(mbvq::backend() == rhi_or_legacy && mbvq::renderer_for_tools().empty(),
        "set_backend_from_environment() is the choice without --renderer: MB_RENDERER=auto (" +
            std::string(backend_name(mbvq::backend())) + "), the programs started get the environment as it is");

  /* the next two start from another backend, so that a choice that leaves
     the backend as it was (none named, or a line printed) cannot pass */
  qunsetenv("MB_RENDERER");
  mbvq::choose_backend(option_of({"--renderer=null"}));
  mbvq::choose_backend({});
  check(mbvq::backend() == default_backend && mbvq::rhi_api() == RhiApi::Default && mbvq::renderer_for_tools().empty(),
        std::string("neither --renderer nor MB_RENDERER: the default of this build (") +
            backend_name(mbvq::backend()) + ")");

  mbvq::choose_backend(option_of({"--renderer=null"}));
  qputenv("MB_RENDERER", "bogus");
  mbvq::choose_backend(option_of({"-V"}));
  check(mbvq::backend() == default_backend && mbvq::rhi_api() == RhiApi::Default && mbvq::renderer_for_tools().empty(),
        std::string("MB_RENDERER=bogus, with its line: the default of this build all the same (") +
            backend_name(mbvq::backend()) + ")");
  qunsetenv("MB_RENDERER");

  mbvq::choose_backend(option_of({"--renderer=legacy-gl"}));
  check(mbvq::backend() == (legacy ? Backend::LegacyGL : Backend::Rhi) && mbvq::renderer_for_tools() == "legacy-gl",
        std::string("--renderer=legacy-gl: ") + backend_name(mbvq::backend()) + "; the programs started get legacy-gl");
}

/*--------------------------------------------------------------------*/
/* starts in processes of their own (--choose): the lines on stderr */
struct Start {
  const char *what;
  std::vector<std::string> arguments; /* after --choose */
  const char *variable;               /* MB_RENDERER; nullptr: unset */
  std::vector<std::string> lines;     /* the lines of mbview-qt on stderr, in order */
  Backend backend;
  RhiApi api;
  std::string tools;                  /* renderer_for_tools() */
  std::vector<std::string> rest;      /* what the program's parser gets after --choose */
};

void check_start(const Start &start) {
  QProcess process;
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.remove(QStringLiteral("MB_RENDERER"));
  if (start.variable != nullptr)
    environment.insert(QStringLiteral("MB_RENDERER"), QString::fromLatin1(start.variable));
  process.setProcessEnvironment(environment);
  QStringList arguments{QStringLiteral("--choose")};
  for (const std::string &argument : start.arguments)
    arguments << QString::fromStdString(argument);
  process.start(QCoreApplication::applicationFilePath(), arguments);
  const bool ended = process.waitForStarted(5000) && process.waitForFinished(5000);
  if (!ended) {
    process.kill();
    process.waitForFinished(1000);
  }
  const std::string out = process.readAllStandardOutput().toStdString();
  const std::string err = process.readAllStandardError().toStdString();

  std::vector<std::string> lines;
  std::string backend, api, tools, errors;
  std::vector<std::string> rest;
  std::istringstream err_in(err);
  for (std::string line; std::getline(err_in, line);) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.rfind("mbview-qt:", 0) == 0)
      lines.push_back(line);
    errors += (errors.empty() ? "" : " | ") + line;
  }
  /* the result, one "key value" per line */
  std::istringstream out_in(out);
  for (std::string line; std::getline(out_in, line);) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t space = line.find(' ');
    const std::string key = line.substr(0, space);
    const std::string value = space == std::string::npos ? std::string() : line.substr(space + 1);
    if (key == "backend")
      backend = value;
    else if (key == "api")
      api = value;
    else if (key == "tools")
      tools = value;
    else if (key == "argument")
      rest.push_back(value);
  }
  const bool ok = ended && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 &&
                  lines == start.lines && backend == backend_name(start.backend) && api == api_name(start.api) &&
                  tools == start.tools && rest == start.rest;
  check(ok, std::string(start.what) + ": " + joined(start.arguments) +
                (start.variable != nullptr ? std::string(" with MB_RENDERER=") + start.variable : std::string()) +
                " gives " + std::to_string(lines.size()) + " line(s), " + backend + " " + api + ", tools '" + tools +
                "'" + (ok ? std::string() : " (stderr: " + errors + ")"));
}

void check_starts() {
  const bool rhi = mbvq::backend_built(Backend::Rhi);
  const bool legacy = mbvq::backend_built(Backend::LegacyGL);
  const Backend rhi_or_legacy = rhi ? Backend::Rhi : Backend::LegacyGL;
  const std::string platform = mbvq::rhi_api_name(RhiApi::Default);
  const std::string drawn = default_backend == Backend::Rhi ? "QRhi and " + platform : std::string("OpenGL");
  const std::string m3 = lacking_line(Backend::Rhi);
  const std::string m4 = lacking_line(Backend::LegacyGL);
  const std::string tail = " is not possible on this platform, which has " + possible_names() +
                           "; the views are drawn with QRhi and " + platform;
  /* P1, the line of the pre-pass */
  const std::string unknown = "mbview-qt: --renderer=bogus is not one of " + values;
  const std::string missing = "mbview-qt: --renderer needs one of " + values;
  using Lines = std::vector<std::string>;

  const Start starts[] = {
      {"an unknown value: P1, and the element stays",
       {"--renderer=bogus"},
       nullptr,
       {unknown},
       default_backend,
       RhiApi::Default,
       "",
       {"--renderer=bogus"}},
      {"a missing value: P1", {"--renderer"}, nullptr, {missing}, default_backend, RhiApi::Default, "", {"--renderer"}},
      {"an empty value: P1",
       {"--renderer="},
       nullptr,
       {missing},
       default_backend,
       RhiApi::Default,
       "",
       {"--renderer="}},
      {"an element that is no value: P1, and both stay",
       {"--renderer", "Metal", "-V"},
       nullptr,
       {missing},
       default_backend,
       RhiApi::Default,
       "",
       {"--renderer", "Metal", "-V"}},
      {"P1 once, about the first bad element",
       {"--renderer=Metal", "--renderer=bogus", "--renderer"},
       nullptr,
       {"mbview-qt: --renderer=Metal is not one of " + values},
       default_backend,
       RhiApi::Default,
       "",
       {"--renderer=Metal", "--renderer=bogus", "--renderer"}},
      {"an API this platform cannot have: M2 names --renderer=<value>",
       {"--renderer", impossible},
       nullptr,
       rhi ? Lines{"mbview-qt: --renderer=" + impossible + tail} : Lines{m3},
       rhi_or_legacy,
       RhiApi::Default,
       impossible,
       {}},
      {"the option comes first: no line about MB_RENDERER",
       {"--renderer=null"},
       "bogus",
       {},
       Backend::Null,
       RhiApi::Default,
       "null",
       {}},
      {"without the option MB_RENDERER is read: M1 names it",
       {},
       "bogus",
       {"mbview-qt: MB_RENDERER=bogus is not one of " + values + "; the views are drawn with " + drawn},
       default_backend,
       RhiApi::Default,
       "",
       {}},
      {"without the option, an API this platform cannot have: M2 names MB_RENDERER=<value>",
       {"-V"},
       impossible.c_str(),
       rhi ? Lines{"mbview-qt: MB_RENDERER=" + impossible + tail} : Lines{m3},
       rhi_or_legacy,
       RhiApi::Default,
       "",
       {"-V"}},
      {"a possible API with MB_RENDERER=null: as named, no line",
       {"--renderer=" + named, "-I", "map.grd"},
       "null",
       rhi ? Lines{} : Lines{m3},
       rhi_or_legacy,
       rhi ? named_api : RhiApi::Default,
       named,
       {"-I", "map.grd"}},
      {"repeated: the last one counts, no line",
       {"--renderer=metal", "--renderer", "null"},
       "auto",
       {},
       Backend::Null,
       RhiApi::Default,
       "null",
       {}},
      {"legacy-gl: M4 where this build lacks it",
       {"--renderer=legacy-gl"},
       nullptr,
       legacy ? Lines{} : Lines{m4},
       legacy ? Backend::LegacyGL : Backend::Rhi,
       RhiApi::Default,
       "legacy-gl",
       {}},
  };
  for (const Start &start : starts)
    check_start(start);
}

/* a start as the programs make it, without the start-up check: --renderer
   first, then the choice */
int choose(int argc, char **argv) {
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  mbvq::choose_backend(option);
  std::printf("backend %s\n", backend_name(mbvq::backend()));
  std::printf("api %s\n", api_name(mbvq::rhi_api()));
  std::printf("tools %s\n", mbvq::renderer_for_tools().c_str());
  /* what the program's own parser would get, after --choose */
  for (int i = 2; i < argc; i++)
    std::printf("argument %s\n", argv[i]);
  return 0;
}

/*--------------------------------------------------------------------*/
/* the start-up check (mbvq_choice.h) */

using mbvq::Platform;
using mbvq::ProbeResult;
using mbvq::StartAction;
using mbvq::StartNext;

/* the line of a restart that failed (M10) */
std::string restart_failed(const std::string &cause) {
  return "mbview-qt: the program could not start again with --renderer=legacy-gl (" + cause + ")";
}

/* a step's name in the call log of a probe */
std::string step_name(RhiApi api, bool software) {
  return software && api == RhiApi::Direct3D11 ? std::string("warp") : std::string(api_name(api));
}

const char *platform_name(Platform platform) {
  switch (platform) {
  case Platform::AppleSilicon:
    return "Apple Silicon";
  case Platform::IntelMac:
    return "an Intel Mac";
  case Platform::Windows:
    return "Windows";
  case Platform::Linux:
    return "Linux";
  }
  return "?";
}

const char *action_name(StartAction action) {
  switch (action) {
  case StartAction::Draw:
    return "draw";
  case StartAction::Restart:
    return "restart";
  case StartAction::Exit:
    return "exit";
  }
  return "?";
}

/* what a scripted probe gives */
enum class Outcome {
  Works,    /* a QRhi that draws */
  WorksCpu, /* the same on a software renderer */
  Refused,  /* a QRhi without instancing (OpenGL) */
  Indices,  /* a QRhi without 32 bit indices (OpenGL, asked for them) */
  Fails     /* no QRhi */
};

/* the reasons of the real probe (mbvq_rhi_probe.cc) */
std::string failure_reason(RhiApi api, bool software) {
  switch (api) {
  case RhiApi::Metal:
    return "no Metal device";
  case RhiApi::Direct3D11:
    return software ? "no Direct3D 11 software device" : "no Direct3D 11 device";
  case RhiApi::Direct3D12:
    return "no Direct3D 12 device";
  case RhiApi::OpenGL:
    return "no OpenGL context";
  case RhiApi::Vulkan:
    return "no Vulkan instance";
  case RhiApi::Default:
    break;
  }
  return "no API";
}

const std::string refused = "Mesa llvmpipe (LLVM 21.1.8, 128 bits) 2.1 Mesa 26.0.8 has no instancing, which needs "
                            "OpenGL 3.3 or OpenGL ES 3.0";
const std::string refused_indices = "Test GPU OpenGL ES 2.0 has no 32 bit indices, which need OpenGL, OpenGL ES 3.0 or "
                                    "OES_element_index_uint";
const std::string cpu_device = "llvmpipe (LLVM 21.1.8, 128 bits)";
const std::string warp_device = "Microsoft Basic Render Driver";

ProbeResult scripted(RhiApi api, bool software, Outcome outcome) {
  ProbeResult result;
  switch (outcome) {
  case Outcome::Works:
    result.made = result.works = true;
    result.device = "Test GPU";
    break;
  case Outcome::WorksCpu:
    result.made = result.works = result.cpu_device = true;
    result.device = api == RhiApi::Direct3D11 || api == RhiApi::Direct3D12 ? warp_device : cpu_device;
    break;
  case Outcome::Refused:
    result.made = true;
    result.reason = refused;
    break;
  case Outcome::Indices:
    result.made = true;
    result.reason = refused_indices;
    break;
  case Outcome::Fails:
    result.reason = failure_reason(api, software);
    break;
  }
  return result;
}

/* the APIs a platform can have, as rhi_api_possible() gives them there */
bool possible_on(Platform platform, RhiApi api) {
  switch (platform) {
  case Platform::AppleSilicon:
  case Platform::IntelMac:
    return api == RhiApi::Metal || api == RhiApi::OpenGL;
  case Platform::Windows:
    return api != RhiApi::Metal;
  case Platform::Linux:
    return api == RhiApi::OpenGL || api == RhiApi::Vulkan;
  }
  return false;
}

/* a case of decide_start() */
struct Decide {
  const char *what;
  Platform platform;
  Backend backend;
  RhiApi api;
  bool rhi_platform, legacy, copy, software_flag;
  std::vector<std::pair<std::string, Outcome>> outcomes; /* by step name; a step not named fails */
  std::vector<std::string> impossible;                   /* APIs not possible here, by name */
  std::vector<std::string> unprobeable;                  /* APIs whose probe is not compiled */
  StartAction action;
  RhiApi draw;
  std::string line;
  std::vector<std::string> calls; /* the probes made, in order */
};

/* with a program's texts where texts is not nullptr, named in the check's
   line; else decide_start() without them */
void check_decide(const Decide &c, const mbvq::ProgramTexts *texts = nullptr, const char *program = nullptr) {
  std::vector<std::string> calls;
  mbvq::StartInput input;
  input.platform = c.platform;
  input.backend = c.backend;
  input.api = c.api;
  input.rhi_platform = c.rhi_platform;
  input.legacy_built = c.legacy;
  input.can_restart = c.copy;
  input.software_flag = c.software_flag;
  input.possible = [&c](RhiApi api) {
    for (const std::string &name : c.impossible)
      if (name == api_name(api))
        return false;
    return possible_on(c.platform, api);
  };
  input.probeable = [&c](RhiApi api) {
    for (const std::string &name : c.unprobeable)
      if (name == api_name(api))
        return false;
    return true;
  };
  input.probe = [&c, &calls](RhiApi api, bool software) {
    const std::string name = step_name(api, software);
    calls.push_back(name);
    Outcome outcome = Outcome::Fails;
    for (const auto &entry : c.outcomes)
      if (entry.first == name)
        outcome = entry.second;
    return scripted(api, software, outcome);
  };
  const mbvq::StartDecision decision = texts != nullptr ? mbvq::decide_start(input, *texts) : mbvq::decide_start(input);
  /* the probes recorded are the calls, each with its step */
  bool steps = decision.probes.size() == calls.size();
  for (size_t i = 0; steps && i < calls.size(); i++)
    steps = step_name(decision.probes[i].api, decision.probes[i].software) == calls[i];
  const bool ok = decision.action == c.action && decision.api == c.draw && decision.line == c.line &&
                  calls == c.calls && steps;
  const std::string texts_named = program != nullptr ? std::string(" with ") + program + "'s texts" : std::string();
  check(ok, std::string("row ") + c.what + texts_named + " on " + platform_name(c.platform) + ": " +
                action_name(decision.action) + " with " + api_name(decision.api) + ", probes " + joined(calls) +
                (ok ? std::string()
                    : " (expected " + std::string(action_name(c.action)) + " with " + api_name(c.draw) + ", probes " +
                          joined(c.calls) + ", line '" + c.line + "'; line '" + decision.line + "')"));
}

void check_decisions() {
  const Platform as = Platform::AppleSilicon, im = Platform::IntelMac, win = Platform::Windows,
                 lin = Platform::Linux;
  const Backend rhi = Backend::Rhi;
  const RhiApi def = RhiApi::Default;
  const StartAction draw = StartAction::Draw, restart = StartAction::Restart, exit = StartAction::Exit;
  const Outcome works = Outcome::Works, cpu = Outcome::WorksCpu, refuse = Outcome::Refused;
  const std::vector<std::pair<std::string, Outcome>> all_work = {{"metal", works}, {"d3d11", works},
                                                                 {"d3d12", works}, {"warp", works},
                                                                 {"opengl", works}, {"vulkan", works}};
  /* M7, M8 and M9 with the reasons of the probes made */
  const std::string m7_end = "); the program starts again with --renderer=legacy-gl, which draws with OpenGL";
  const std::string m8 = "mbview-qt: the views cannot be drawn here: QRhi cannot draw (";
  const std::string m8_end = " (--renderer=<api> draws with that API without this check)";
  const std::string tail_a = "), and this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
  const std::string tail_b = "), and the legacy OpenGL drawing needs an OpenGL context, which cannot be made here";
  const std::string tail_c = "), and this program cannot start again by itself; --renderer=legacy-gl draws with OpenGL";
  const std::string windows_failed = "Direct3D 11: no Direct3D 11 device; Direct3D 12: no Direct3D 12 device; "
                                     "Direct3D 11: no Direct3D 11 software device; ";

  const Decide cases[] = {
      /* row 1: the legacy or null backend, as asked, never a probe */
      {"1 (legacy-gl)", as, Backend::LegacyGL, def, true, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"1 (legacy-gl)", im, Backend::LegacyGL, def, true, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"1 (null)", win, Backend::Null, def, true, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"1 (legacy-gl)", lin, Backend::LegacyGL, def, true, true, true, false, all_work, {}, {}, draw, def, "", {}},
      /* row 2: an API named, as asked, never a probe */
      {"2 (metal)", as, rhi, RhiApi::Metal, true, true, true, false, {}, {}, {}, draw, RhiApi::Metal, "", {}},
      {"2 (opengl)", im, rhi, RhiApi::OpenGL, true, true, true, false, {}, {}, {}, draw, RhiApi::OpenGL, "", {}},
      {"2 (d3d12)", win, rhi, RhiApi::Direct3D12, true, true, true, false, {}, {}, {}, draw, RhiApi::Direct3D12, "",
       {}},
      {"2 (vulkan)", lin, rhi, RhiApi::Vulkan, true, true, true, false, {}, {}, {}, draw, RhiApi::Vulkan, "", {}},
      /* row 3: the platform composes without QRhi (offscreen): no probe */
      {"3", as, rhi, def, false, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"3", im, rhi, def, false, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"3", win, rhi, def, false, true, true, false, all_work, {}, {}, draw, def, "", {}},
      {"3", lin, rhi, def, false, true, true, false, all_work, {}, {}, draw, def, "", {}},
      /* row 4: the first API works, and nothing after it is probed */
      {"4", as, rhi, def, true, true, true, false, all_work, {}, {}, draw, RhiApi::Metal, "", {"metal"}},
      {"4", im, rhi, def, true, true, true, false, all_work, {}, {}, draw, RhiApi::Metal, "", {"metal"}},
      {"4", win, rhi, def, true, true, true, false, all_work, {}, {}, draw, RhiApi::Direct3D11, "", {"d3d11"}},
      {"4 (Vulkan not probed where OpenGL works)", lin, rhi, def, true, true, true, false, all_work, {}, {}, draw,
       RhiApi::OpenGL, "", {"opengl"}},
      /* row 4 on a software renderer: M11; with the software flag the
         hardware steps are on the software adapter */
      {"4 (M11, the software flag)", win, rhi, def, true, true, true, true, {{"d3d11", cpu}}, {}, {}, draw,
       RhiApi::Direct3D11,
       "mbview-qt: the views are drawn with QRhi and Direct3D 11 on a software renderer (Microsoft Basic Render "
       "Driver), which can be slow",
       {"d3d11"}},
      {"4 (M11, no OpenGL in this Qt)", lin, rhi, def, true, true, true, false, {{"vulkan", cpu}}, {"opengl"}, {},
       draw, RhiApi::Vulkan,
       "mbview-qt: the views are drawn with QRhi and Vulkan on a software renderer (llvmpipe (LLVM 21.1.8, 128 "
       "bits)), which can be slow",
       {"vulkan"}},
      /* row 5: a later API works: M6 */
      {"5", win, rhi, def, true, true, true, false, {{"d3d12", works}, {"opengl", works}}, {}, {}, draw,
       RhiApi::Direct3D12,
       "mbview-qt: QRhi cannot draw with Direct3D 11 here (no Direct3D 11 device); the views are drawn with QRhi and "
       "Direct3D 12",
       {"d3d11", "d3d12"}},
      {"5 (WARP after Direct3D 12)", win, rhi, def, true, true, true, false, {{"warp", cpu}, {"opengl", works}}, {},
       {}, draw, RhiApi::Direct3D11,
       "mbview-qt: QRhi cannot draw with Direct3D 11 here (no Direct3D 11 device); nor with Direct3D 12 (no Direct3D "
       "12 device); the views are drawn with QRhi and Direct3D 11 on a software renderer (Microsoft Basic Render "
       "Driver), which can be slow",
       {"d3d11", "d3d12", "warp"}},
      {"5 (three failed)", win, rhi, def, true, true, true, false, {{"opengl", works}}, {}, {}, draw, RhiApi::OpenGL,
       "mbview-qt: QRhi cannot draw with Direct3D 11 here (no Direct3D 11 device); nor with Direct3D 12 (no Direct3D "
       "12 device); nor with Direct3D 11 (no Direct3D 11 software device); the views are drawn with QRhi and OpenGL",
       {"d3d11", "d3d12", "warp", "opengl"}},
      {"5 (no WARP step with the software flag)", win, rhi, def, true, true, true, true, {{"opengl", works}}, {}, {},
       draw, RhiApi::OpenGL,
       "mbview-qt: QRhi cannot draw with Direct3D 11 here (no Direct3D 11 device); nor with Direct3D 12 (no Direct3D "
       "12 device); the views are drawn with QRhi and OpenGL",
       {"d3d11", "d3d12", "opengl"}},
      {"5 (OpenGL refused, before Vulkan)", lin, rhi, def, true, true, true, false,
       {{"opengl", refuse}, {"vulkan", cpu}}, {}, {}, draw, RhiApi::Vulkan,
       "mbview-qt: QRhi cannot draw with OpenGL here (" + refused +
           "); the views are drawn with QRhi and Vulkan on a software renderer (llvmpipe (LLVM 21.1.8, 128 bits)), "
           "which can be slow",
       {"opengl", "vulkan"}},
      {"5 (no OpenGL context)", lin, rhi, def, true, false, true, false, {{"vulkan", works}}, {}, {}, draw,
       RhiApi::Vulkan,
       "mbview-qt: QRhi cannot draw with OpenGL here (no OpenGL context); the views are drawn with QRhi and Vulkan",
       {"opengl", "vulkan"}},
      /* row 6: none works, an OpenGL QRhi was made and refused: M7 */
      {"6", win, rhi, def, true, true, true, false, {{"opengl", refuse}}, {}, {}, restart, def,
       "mbview-qt: QRhi cannot draw here (Direct3D 11: no Direct3D 11 device; Direct3D 12: no Direct3D 12 device; "
       "Direct3D 11: no Direct3D 11 software device; OpenGL: " +
           refused + "); the program starts again with --renderer=legacy-gl, which draws with OpenGL",
       {"d3d11", "d3d12", "warp", "opengl"}},
      {"6", lin, rhi, def, true, true, true, false, {{"opengl", refuse}}, {}, {}, restart, def,
       "mbview-qt: QRhi cannot draw here (OpenGL: " + refused + "; Vulkan: no Vulkan instance" + m7_end,
       {"opengl", "vulkan"}},
      {"6 (Vulkan skipped, its probe not compiled)", lin, rhi, def, true, true, true, false, {{"opengl", refuse}}, {},
       {"vulkan"}, restart, def, "mbview-qt: QRhi cannot draw here (OpenGL: " + refused + m7_end, {"opengl"}},
      {"6 (the OpenGL probe after Metal)", im, rhi, def, true, true, true, false, {{"opengl", refuse}}, {}, {},
       restart, def, "mbview-qt: QRhi cannot draw here (Metal: no Metal device; OpenGL: " + refused + m7_end,
       {"metal", "opengl"}},
      /* row 7: no OpenGL QRhi was made: exit, M8 (b), with or without the copy */
      {"7", lin, rhi, def, true, true, true, false, {}, {}, {}, exit, def,
       "mbview-qt: the views cannot be drawn here: QRhi cannot draw (OpenGL: no OpenGL context; Vulkan: no Vulkan "
       "instance), and the legacy OpenGL drawing needs an OpenGL context, which cannot be made here "
       "(--renderer=<api> draws with that API without this check)",
       {"opengl", "vulkan"}},
      {"7 (without the copy)", lin, rhi, def, true, true, false, false, {}, {}, {}, exit, def,
       m8 + "OpenGL: no OpenGL context; Vulkan: no Vulkan instance" + tail_b + m8_end, {"opengl", "vulkan"}},
      {"7", win, rhi, def, true, true, true, false, {}, {}, {}, exit, def,
       m8 + windows_failed + "OpenGL: no OpenGL context" + tail_b + m8_end, {"d3d11", "d3d12", "warp", "opengl"}},
      {"7", im, rhi, def, true, true, true, false, {}, {}, {}, exit, def,
       m8 + "Metal: no Metal device; OpenGL: no OpenGL context" + tail_b + m8_end, {"metal", "opengl"}},
      /* row 8: the legacy drawing is not built: M8 (a), first of the tails */
      {"8", lin, rhi, def, true, false, true, false, {{"opengl", refuse}}, {}, {}, exit, def,
       "mbview-qt: the views cannot be drawn here: QRhi cannot draw (OpenGL: " + refused +
           "; Vulkan: no Vulkan instance), and this build has no legacy OpenGL drawing (it needs "
           "-DbuildQt6LegacyGL=ON) (--renderer=<api> draws with that API without this check)",
       {"opengl", "vulkan"}},
      {"8 (no OpenGL context either, no copy)", win, rhi, def, true, false, false, false, {}, {}, {}, exit, def,
       m8 + windows_failed + "OpenGL: no OpenGL context" + tail_a + m8_end, {"d3d11", "d3d12", "warp", "opengl"}},
      {"8 (no OpenGL probe)", im, rhi, def, true, false, true, false, {{"opengl", refuse}}, {}, {}, exit, def,
       m8 + "Metal: no Metal device" + tail_a + m8_end, {"metal"}},
      /* row 9: a restart is due, but there is no copy: M8 (c) */
      {"9", lin, rhi, def, true, true, false, false, {{"opengl", refuse}}, {}, {}, exit, def,
       "mbview-qt: the views cannot be drawn here: QRhi cannot draw (OpenGL: " + refused +
           "; Vulkan: no Vulkan instance), and this program cannot start again by itself; --renderer=legacy-gl draws "
           "with OpenGL (--renderer=<api> draws with that API without this check)",
       {"opengl", "vulkan"}},
      {"9", win, rhi, def, true, true, false, false, {{"opengl", refuse}}, {}, {}, exit, def,
       m8 + windows_failed + "OpenGL: " + refused + tail_c + m8_end, {"d3d11", "d3d12", "warp", "opengl"}},
      {"9", im, rhi, def, true, true, false, false, {{"opengl", refuse}}, {}, {}, exit, def,
       m8 + "Metal: no Metal device; OpenGL: " + refused + tail_c + m8_end, {"metal", "opengl"}},
      /* row 10: Metal fails on Apple Silicon: M9, never an OpenGL probe */
      {"10 (the legacy drawing built)", as, rhi, def, true, true, true, false, {{"opengl", works}}, {}, {}, exit, def,
       "mbview-qt: the views cannot be drawn: Metal cannot start on this Mac (no Metal device); --renderer=legacy-gl "
       "draws them with OpenGL",
       {"metal"}},
      {"10 (without it)", as, rhi, def, true, false, true, false, {{"opengl", works}}, {}, {}, exit, def,
       "mbview-qt: the views cannot be drawn: Metal cannot start on this Mac (no Metal device); this build has no "
       "legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)",
       {"metal"}},
  };
  for (const Decide &c : cases)
    check_decide(c);

  /* the platform from the sysctl hw.optional.arm64: Apple Silicon only for
     status 0 and value 1 */
  check(mbvq::platform_from_sysctl(0, 1) == as && mbvq::platform_from_sysctl(0, 0) == im &&
            mbvq::platform_from_sysctl(-1, 0) == im && mbvq::platform_from_sysctl(-1, 1) == im,
        "platform_from_sysctl: (0, 1) Apple Silicon; (0, 0), (-1, 0) and (-1, 1) an Intel Mac");
#if defined(__APPLE__)
  check(mbvq::this_platform() == as || mbvq::this_platform() == im,
        std::string("this_platform() on macOS: ") + platform_name(mbvq::this_platform()));
#endif
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
  /* an arm64 binary runs only on Apple Silicon; an x86_64 one also runs
     there, under Rosetta, so only the check above is made for it */
  check(mbvq::this_platform() == as, "this_platform() of an arm64 build is Apple Silicon");
#endif
}

/* the arguments of a restart */
void check_restart_arguments() {
  using List = std::vector<std::string>;
  check(mbvq::restart_arguments({"prog", "-I", "a b", "--", "--renderer=metal", "x"}) ==
            List{"prog", "--renderer=legacy-gl", "-I", "a b", "--", "--renderer=metal", "x"},
        "restart_arguments: --renderer=legacy-gl second, the rest in its order, \"--\" and what follows it kept");
  check(mbvq::restart_arguments(option_of({"--renderer", "auto", "-V", "a file"}).arguments) ==
            List{"mbview_qt_choice_test", "--renderer=legacy-gl", "-V", "a file"},
        "restart_arguments of the copy after --renderer auto: no value left behind");
  check(mbvq::restart_arguments({"prog"}) == List{"prog", "--renderer=legacy-gl"} &&
            mbvq::restart_arguments({}).empty(),
        "restart_arguments: argv[0] alone; nothing for an empty copy");
}

/* the tails of M1, M2 and M4 where a check follows: QRhi with the platform's
   API names the first API that works; every other line as without a check */
void check_follow_tails() {
  const bool rhi = mbvq::backend_built(Backend::Rhi);
  const bool legacy = mbvq::backend_built(Backend::LegacyGL);
  const std::string platform = mbvq::rhi_api_name(RhiApi::Default);
  const std::string first = "; the views are drawn with QRhi and the first API that works here";
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Default;
  std::string without = "before", with = "before";

  mbvq::choose_renderer("bogus", &backend, &api, &without, "MB_RENDERER", false);
  mbvq::choose_renderer("bogus", &backend, &api, &with, "MB_RENDERER", true);
  const std::string m1 = "mbview-qt: MB_RENDERER=bogus is not one of " + values;
  if (default_backend == Backend::Rhi)
    check(without == m1 + "; the views are drawn with QRhi and " + platform && with == m1 + first,
          "M1 where the default is QRhi: the platform's API, or with a check the first API that works (" + with + ")");
  else
    check(without == m1 + "; the views are drawn with OpenGL" && with == without,
          "M1 where the default is the legacy OpenGL backend: the same line with a check (" + with + ")");

  mbvq::choose_renderer(impossible.c_str(), &backend, &api, &without, "--renderer", false);
  mbvq::choose_renderer(impossible.c_str(), &backend, &api, &with, "--renderer", true);
  if (rhi) {
    const std::string m2 = "mbview-qt: --renderer=" + impossible + " is not possible on this platform, which has " +
                           possible_names();
    check(without == m2 + "; the views are drawn with QRhi and " + platform && with == m2 + first &&
              backend == Backend::Rhi && api == RhiApi::Default,
          "M2: the platform's API, or with a check the first API that works (" + with + ")");
  }
  else {
    check(without == lacking_line(Backend::Rhi) && with == without,
          "M3 in a build without QRhi: the same line with a check (" + with + ")");
  }

  mbvq::choose_renderer("legacy-gl", &backend, &api, &without, "--renderer", false);
  mbvq::choose_renderer("legacy-gl", &backend, &api, &with, "--renderer", true);
  if (!legacy) {
    const std::string m4 = "mbview-qt: this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
    check(without == lacking_line(Backend::LegacyGL) && without == m4 + "; the views are drawn with QRhi and " +
                                                                         platform &&
              with == m4 + first && backend == Backend::Rhi,
          "M4: the platform's API, or with a check the first API that works (" + with + ")");
  }
  else {
    check(without.empty() && with.empty() && backend == Backend::LegacyGL,
          "legacy-gl where it is built: no line, with or without a check");
  }
  mbvq::choose_renderer("auto", &backend, &api, &with, "--renderer", true);
  check(rhi ? with.empty() : with == lacking_line(Backend::Rhi),
        "auto with a check: no line where QRhi is built, else M3 as without a check");
}

/* the restart's line for each failure */
void check_restart_lines() {
  check(restart_failed("it crashed") ==
            "mbview-qt: the program could not start again with --renderer=legacy-gl (it crashed)",
        "M10's text, for --restart");
}

/* a restart only with the argument copy of take_renderer_option(): a host
   that calls check_renderer() without it gets row 9 (mbvq.h); no
   QApplication exists here, so start_input() asks no probe */
void check_restart_copy() {
  const bool without = mbvq::start_input(mbvq::RendererOption(), 0).can_restart;
  const bool with = mbvq::start_input(option_of({"-V"}), 0).can_restart;
  check(!without && with, "start_input(): a restart only with the argument copy (a host without it gets row 9)");
}

/* the launcher's variables that a restart sets again: take_renderer_option()
   records those set, with their values, before it looks at the command line */
void check_launcher_env() {
  using Env = std::vector<std::pair<std::string, std::string>>;
  qputenv("DESKTOP_STARTUP_ID", "a");
  qputenv("XDG_ACTIVATION_TOKEN", "b");
  const Env both = mbvq::take_renderer_option(nullptr, nullptr).launcher_env;
  qunsetenv("DESKTOP_STARTUP_ID");
  const Env one = mbvq::take_renderer_option(nullptr, nullptr).launcher_env;
  qunsetenv("XDG_ACTIVATION_TOKEN");
  const Env none = mbvq::take_renderer_option(nullptr, nullptr).launcher_env;
  check(both == Env{{"DESKTOP_STARTUP_ID", "a"}, {"XDG_ACTIVATION_TOKEN", "b"}} &&
            one == Env{{"XDG_ACTIVATION_TOKEN", "b"}} && none.empty(),
        "take_renderer_option(): launcher_env holds DESKTOP_STARTUP_ID and XDG_ACTIVATION_TOKEN where set, nothing "
        "else");
}

/* the choice of a value by the choice library (mbvq_choice.h) for a build
   with the facts given, or by mbview-qt's functions where build is nullptr:
   the backend, the API and the line, as one text */
std::string chosen(const mbvq::BuildFacts *build, const char *value, bool check_follows) {
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Metal;
  std::string line = "before";
  if (build != nullptr)
    mbvq::choose_renderer(*build, value, &backend, &api, &line, "--renderer", check_follows);
  else
    mbvq::choose_renderer(value, &backend, &api, &line, "--renderer", check_follows);
  return std::string(backend_name(backend)) + " " + api_name(api) + (line.empty() ? "" : ": " + line);
}

/* the same for a backend that resolve_backend() resolves, asked with Vulkan */
std::string resolved(const mbvq::BuildFacts *build, Backend backend) {
  RhiApi api = RhiApi::Vulkan;
  std::string line = "before";
  if (build != nullptr)
    mbvq::resolve_backend(*build, &backend, &api, &line);
  else
    mbvq::resolve_backend(&backend, &api, &line);
  return std::string(backend_name(backend)) + " " + api_name(api) + (line.empty() ? "" : ": " + line);
}

/* the choice library with a build's facts as parameters: both kinds of build
   in this binary, whatever it is (M3, M4), and mbview-qt's functions with
   this build's facts; the request of the start-up check */
void check_build_facts() {
  const std::string platform = mbvq::rhi_api_name(RhiApi::Default);
  const std::string m3 = "mbview-qt: this build has no QRhi drawing (it needs -DbuildQt6Rhi=ON, Qt 6.8 or later, Qt "
                         "Shader Tools and Qt's private Gui headers); the views are drawn with OpenGL";
  const std::string m4 = "mbview-qt: this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
  const std::string qrhi = "; the views are drawn with QRhi and " + platform;
  const std::string first = "; the views are drawn with QRhi and the first API that works here";
  const std::string m1 = "mbview-qt: --renderer=bogus is not one of " + values;
  mbvq::BuildFacts without_rhi, without_legacy, both;
  without_rhi.legacy = true;
  without_legacy.rhi = true;
  both.rhi = both.legacy = true;

  /* M3 and M4 of the builds that lack a backend, with and without a check */
  check(resolved(&without_rhi, Backend::Rhi) == "legacy-gl default: " + m3 &&
            chosen(&without_rhi, "auto", false) == "legacy-gl default: " + m3 &&
            chosen(&without_rhi, "vulkan", true) == "legacy-gl default: " + m3,
        "facts of a build without QRhi: M3, the same with a check (" + chosen(&without_rhi, "vulkan", true) + ")");
  check(resolved(&without_legacy, Backend::LegacyGL) == "rhi default: " + m4 + qrhi &&
            chosen(&without_legacy, "legacy-gl", false) == "rhi default: " + m4 + qrhi &&
            chosen(&without_legacy, "legacy-gl", true) == "rhi default: " + m4 + first,
        "facts of a build without the legacy OpenGL drawing: M4, with a check the first API that works (" +
            chosen(&without_legacy, "legacy-gl", true) + ")");
  check(resolved(&both, Backend::Rhi) == "rhi vulkan" && resolved(&both, Backend::LegacyGL) == "legacy-gl vulkan" &&
            resolved(&without_rhi, Backend::Null) == "null vulkan" &&
            chosen(&both, "legacy-gl", true) == "legacy-gl default" && chosen(&both, "auto", true) == "rhi default",
        "a backend the build has, by its facts: no line, the request as it was");
  /* the default of each build, and M1's tail after it */
  check(chosen(&without_rhi, nullptr, true) == "legacy-gl default" &&
            chosen(&without_legacy, nullptr, true) == "rhi default" &&
            chosen(&without_rhi, "bogus", true) == "legacy-gl default: " + m1 + "; the views are drawn with OpenGL" &&
            chosen(&without_legacy, "bogus", false) == "rhi default: " + m1 + qrhi &&
            chosen(&without_legacy, "bogus", true) == "rhi default: " + m1 + first,
        "the default of each build by its facts, without a line, and M1's tail after it");

  /* mbview-qt's functions are the library's with this build's facts, taken
     here from its definitions */
  mbvq::BuildFacts this_build;
#ifdef MBVQ_HAVE_RHI
  this_build.rhi = true;
#endif
#ifdef MBVQ_HAVE_GL
  this_build.legacy = true;
#endif
  const char *const list[] = {nullptr,  "",       "auto",      "metal", "d3d11", "d3d12",
                              "vulkan", "opengl", "legacy-gl", "null",  "Metal"};
  std::string differ;
  for (const char *value : list) {
    for (const bool follows : {false, true})
      if (chosen(nullptr, value, follows) != chosen(&this_build, value, follows))
        differ += std::string(differ.empty() ? "" : ", ") + (value != nullptr ? value : "(none)");
  }
  for (const Backend backend : {Backend::Rhi, Backend::LegacyGL, Backend::Null}) {
    if (resolved(nullptr, backend) != resolved(&this_build, backend))
      differ += std::string(differ.empty() ? "" : ", ") + backend_name(backend);
  }
  check(differ.empty(), std::string("mbview-qt's choose_renderer() and resolve_backend() are the library's with this "
                                    "build's facts (") +
                            (this_build.rhi ? "QRhi" : "no QRhi") +
                            (this_build.legacy ? ", legacy OpenGL" : ", no legacy OpenGL") +
                            (differ.empty() ? ")" : "; they differ for " + differ + ")"));

  /* the request of the check: start_input() takes it whatever this build
     has, and mbview-qt's from its state: as it is, and with another backend
     and a named API set by set_backend(), which its check_renderer() keeps
     without a QApplication; then the state is set back */
  const mbvq::RendererOption option = option_of({"-V"});
  const mbvq::StartInput legacy = mbvq::start_input({Backend::LegacyGL, RhiApi::Vulkan, true}, option, 0);
  const mbvq::StartInput rhi = mbvq::start_input({Backend::Rhi, RhiApi::Default, false}, option, 0);
  const mbvq::StartInput own = mbvq::start_input(option, 0);
  const Backend state_backend = mbvq::backend();
  const RhiApi state_api = mbvq::rhi_api();
  mbvq::set_backend(Backend::Null, RhiApi::Vulkan);
  const mbvq::StartInput named = mbvq::start_input(option, 0);
  int named_status = 7;
  const StartNext next = mbvq::check_renderer(option, 0, &named_status);
  const bool kept = mbvq::backend() == Backend::Null && mbvq::rhi_api() == RhiApi::Vulkan;
  mbvq::set_backend(state_backend, state_api);
  check(legacy.backend == Backend::LegacyGL && legacy.api == RhiApi::Vulkan && legacy.legacy_built &&
            legacy.can_restart && rhi.backend == Backend::Rhi && rhi.api == RhiApi::Default && !rhi.legacy_built &&
            own.backend == state_backend && own.api == state_api &&
            own.legacy_built == mbvq::backend_built(Backend::LegacyGL) && named.backend == Backend::Null &&
            named.api == RhiApi::Vulkan && named.legacy_built == own.legacy_built && next == StartNext::Go &&
            named_status == 7 && kept && mbvq::backend() == state_backend && mbvq::rhi_api() == state_api,
        "start_input(): the request's backend, API and legacy OpenGL drawing, whatever this build has; mbview-qt's "
        "from its state, also with the null backend and Vulkan set, which its check_renderer() keeps");

  /* the check without a QApplication, for the other backends and for a
     named API: nothing is checked, and the result is Draw with the request's
     API */
  const int calls = mbvq::check_probe_calls();
  const mbvq::StartRequest requests[] = {{Backend::Rhi, RhiApi::Default, true},
                                         {Backend::LegacyGL, RhiApi::Default, true},
                                         {Backend::Null, RhiApi::Default, false},
                                         {Backend::Rhi, RhiApi::Vulkan, false}};
  bool as_asked = true;
  std::string drawn;
  for (const mbvq::StartRequest &request : requests) {
    int status = 7;
    const mbvq::StartDecision decision = mbvq::check_start(request, option, 0, &status);
    as_asked = as_asked && decision.action == StartAction::Draw && decision.api == request.api &&
               decision.line.empty() && decision.probes.empty() && status == 7;
    drawn += std::string(drawn.empty() ? "" : ", ") + action_name(decision.action) + " with " + api_name(decision.api);
  }
  check(as_asked && mbvq::check_probe_calls() == calls,
        "check_start() without a QApplication, for the other backends and a named API: draw as asked, no line, "
        "no probe, the status as it was (" +
            drawn + ")");
}

/*--------------------------------------------------------------------*/
/* the library with a program's texts and the feature of its OpenGL probe
   (ProgramTexts, ProbeFeature), as mbwcdview gives them */

/* mbwcdview's texts: its swath, no null drawing, and a failure list without
   the probes that work */
mbvq::ProgramTexts wcdview_texts() {
  mbvq::ProgramTexts texts;
  texts.name = "mbwcdview";
  texts.drawn = "the swath is drawn";
  texts.cannot = "the swath cannot be drawn";
  texts.draws = "draws it";
  texts.null_drawing = false;
  texts.list_working = false;
  return texts;
}

/* decide_start() with mbwcdview's texts: M11, M6 with its OpenGL probe
   refused for 32 bit indices, M8 (a) to (c) and M9 (it never restarts, so
   never M7); and an Intel Mac whose OpenGL probe after Metal works, whose
   failure list leaves that probe out with these texts and names it with an
   empty reason with mbview-qt's, given or by default */
void check_decisions_texts() {
  const Platform as = Platform::AppleSilicon, im = Platform::IntelMac, win = Platform::Windows,
                 lin = Platform::Linux;
  const Backend rhi = Backend::Rhi;
  const RhiApi def = RhiApi::Default;
  const StartAction draw = StartAction::Draw, exit = StartAction::Exit;
  const Outcome works = Outcome::Works, cpu = Outcome::WorksCpu, indices = Outcome::Indices;
  const std::string w8 = "mbwcdview: the swath cannot be drawn here: QRhi cannot draw (";
  const std::string m8_end = " (--renderer=<api> draws with that API without this check)";
  const std::string tail_a = "), and this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
  const std::string tail_b = "), and the legacy OpenGL drawing needs an OpenGL context, which cannot be made here";
  const std::string tail_c = "), and this program cannot start again by itself; --renderer=legacy-gl draws with OpenGL";
  const mbvq::ProgramTexts wcd = wcdview_texts();

  const Decide cases[] = {
      {"4", as, rhi, def, true, false, false, false, {{"metal", works}}, {}, {}, draw, RhiApi::Metal, "", {"metal"}},
      {"4 (M11, the software flag)", win, rhi, def, true, false, false, true, {{"d3d11", cpu}}, {}, {}, draw,
       RhiApi::Direct3D11,
       "mbwcdview: the swath is drawn with QRhi and Direct3D 11 on a software renderer (Microsoft Basic Render "
       "Driver), which can be slow",
       {"d3d11"}},
      {"5 (OpenGL without 32 bit indices, before Vulkan)", lin, rhi, def, true, true, false, false,
       {{"opengl", indices}, {"vulkan", works}}, {}, {}, draw, RhiApi::Vulkan,
       "mbwcdview: QRhi cannot draw with OpenGL here (" + refused_indices +
           "); the swath is drawn with QRhi and Vulkan",
       {"opengl", "vulkan"}},
      {"7", lin, rhi, def, true, true, false, false, {}, {}, {}, exit, def,
       w8 + "OpenGL: no OpenGL context; Vulkan: no Vulkan instance" + tail_b + m8_end, {"opengl", "vulkan"}},
      {"8", lin, rhi, def, true, false, false, false, {{"opengl", indices}}, {}, {}, exit, def,
       w8 + "OpenGL: " + refused_indices + "; Vulkan: no Vulkan instance" + tail_a + m8_end, {"opengl", "vulkan"}},
      {"9", lin, rhi, def, true, true, false, false, {{"opengl", indices}}, {}, {}, exit, def,
       w8 + "OpenGL: " + refused_indices + "; Vulkan: no Vulkan instance" + tail_c + m8_end, {"opengl", "vulkan"}},
      {"9 (the OpenGL probe after Metal works)", im, rhi, def, true, true, false, false, {{"opengl", works}}, {}, {},
       exit, def, w8 + "Metal: no Metal device" + tail_c + m8_end, {"metal", "opengl"}},
      {"10 (the legacy drawing built)", as, rhi, def, true, true, false, false, {{"opengl", works}}, {}, {}, exit, def,
       "mbwcdview: the swath cannot be drawn: Metal cannot start on this Mac (no Metal device); --renderer=legacy-gl "
       "draws it with OpenGL",
       {"metal"}},
      {"10 (without it)", as, rhi, def, true, false, false, false, {{"opengl", works}}, {}, {}, exit, def,
       "mbwcdview: the swath cannot be drawn: Metal cannot start on this Mac (no Metal device); this build has no "
       "legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)",
       {"metal"}},
  };
  for (const Decide &c : cases)
    check_decide(c, &wcd, "mbwcdview");

  /* the same Intel Mac with mbview-qt's texts: the line as before the
     texts, the OpenGL probe that works with its empty reason included */
  const Decide listed = {"9 (the OpenGL probe after Metal works)", im, rhi, def, true, true, false, false,
                         {{"opengl", works}}, {}, {}, exit, def,
                         "mbview-qt: the views cannot be drawn here: QRhi cannot draw (Metal: no Metal device; "
                         "OpenGL: " +
                             tail_c + m8_end,
                         {"metal", "opengl"}};
  const mbvq::ProgramTexts own{};
  check_decide(listed);
  check_decide(listed, &own, "mbview-qt");
}

/* the choice by the library with a program's texts, for a build with the
   facts given: the backend, the API and the line, as chosen() gives them */
std::string chosen_with(const mbvq::BuildFacts &build, const mbvq::ProgramTexts &texts, const char *value,
                        bool check_follows, const char *source = "--renderer") {
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Metal;
  std::string line = "before";
  mbvq::choose_renderer(build, texts, value, &backend, &api, &line, source, check_follows);
  return std::string(backend_name(backend)) + " " + api_name(api) + (line.empty() ? "" : ": " + line);
}

/* the same for a backend that resolve_backend() resolves, asked with Vulkan */
std::string resolved_with(const mbvq::BuildFacts &build, const mbvq::ProgramTexts &texts, Backend backend) {
  RhiApi api = RhiApi::Vulkan;
  std::string line = "before";
  mbvq::resolve_backend(build, texts, &backend, &api, &line);
  return std::string(backend_name(backend)) + " " + api_name(api) + (line.empty() ? "" : ": " + line);
}

/* the choice with mbwcdview's texts for the facts of each kind of build: M1
   (from MB_RENDERER, as the option leaves a bad value to the program's
   parser after P1), M2, M3 and M4 in its words, with their tails where a
   check follows; null not possible: the build's default with a line;
   null kept with mbview-qt's texts; and the functions without texts are
   those with mbview-qt's */
void check_choice_texts() {
  const mbvq::ProgramTexts wcd = wcdview_texts();
  const mbvq::ProgramTexts own{};
  const std::string platform = mbvq::rhi_api_name(RhiApi::Default);
  const std::string qrhi = "; the swath is drawn with QRhi and " + platform;
  const std::string first = "; the swath is drawn with QRhi and the first API that works here";
  const std::string opengl = "; the swath is drawn with OpenGL";
  mbvq::BuildFacts without_rhi, without_legacy, both;
  without_rhi.legacy = true;
  without_legacy.rhi = true;
  both.rhi = both.legacy = true;

  const std::string m1 = "mbwcdview: MB_RENDERER=bogus is not one of " + values;
  check(chosen_with(without_legacy, wcd, "bogus", false, "MB_RENDERER") == "rhi default: " + m1 + qrhi &&
            chosen_with(without_legacy, wcd, "bogus", true, "MB_RENDERER") == "rhi default: " + m1 + first &&
            chosen_with(without_rhi, wcd, "bogus", true, "MB_RENDERER") == "legacy-gl default: " + m1 + opengl,
        "M1 with mbwcdview's texts: the QRhi tails, and the OpenGL drawing without QRhi (" +
            chosen_with(without_legacy, wcd, "bogus", true, "MB_RENDERER") + ")");
  const std::string m2 =
      "mbwcdview: --renderer=" + impossible + " is not possible on this platform, which has " + possible_names();
  check(chosen_with(both, wcd, impossible.c_str(), false) == "rhi default: " + m2 + qrhi &&
            chosen_with(both, wcd, impossible.c_str(), true) == "rhi default: " + m2 + first,
        "M2 with mbwcdview's texts: the platform's API, or with a check the first API that works (" +
            chosen_with(both, wcd, impossible.c_str(), true) + ")");
  const std::string m3 = "mbwcdview: this build has no QRhi drawing (it needs -DbuildQt6Rhi=ON, Qt 6.8 or later, Qt "
                         "Shader Tools and Qt's private Gui headers); the swath is drawn with OpenGL";
  check(resolved_with(without_rhi, wcd, Backend::Rhi) == "legacy-gl default: " + m3 &&
            chosen_with(without_rhi, wcd, "auto", false) == "legacy-gl default: " + m3 &&
            chosen_with(without_rhi, wcd, "vulkan", true) == "legacy-gl default: " + m3,
        "M3 with mbwcdview's texts, the same with a check (" + chosen_with(without_rhi, wcd, "vulkan", true) + ")");
  const std::string m4 = "mbwcdview: this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
  check(resolved_with(without_legacy, wcd, Backend::LegacyGL) == "rhi default: " + m4 + qrhi &&
            chosen_with(without_legacy, wcd, "legacy-gl", false) == "rhi default: " + m4 + qrhi &&
            chosen_with(without_legacy, wcd, "legacy-gl", true) == "rhi default: " + m4 + first,
        "M4 with mbwcdview's texts: its own end replaced where a check follows (" +
            chosen_with(without_legacy, wcd, "legacy-gl", true) + ")");

  const std::string e3 = " is not possible here: mbwcdview has no null drawing";
  check(chosen_with(without_legacy, wcd, "null", true) == "rhi default: mbwcdview: --renderer=null" + e3 + first &&
            chosen_with(both, wcd, "null", false) == "rhi default: mbwcdview: --renderer=null" + e3 + qrhi &&
            chosen_with(without_rhi, wcd, "null", true) ==
                "legacy-gl default: mbwcdview: --renderer=null" + e3 + opengl &&
            chosen_with(both, wcd, "null", true, "MB_RENDERER") ==
                "rhi default: mbwcdview: MB_RENDERER=null" + e3 + first,
        "null with mbwcdview's texts: not possible, the build's default with a line (" +
            chosen_with(both, wcd, "null", true) + ")");
  check(chosen_with(both, own, "null", true) == "null default" &&
            chosen_with(without_rhi, own, "null", false) == "null default" &&
            chosen(&both, "null", true) == "null default",
        "null with mbview-qt's texts, given or by default: the null backend, no line");

  /* the functions without texts against those with mbview-qt's */
  const char *const list[] = {nullptr,  "",       "auto",      "metal", "d3d11", "d3d12",
                              "vulkan", "opengl", "legacy-gl", "null",  "Metal", "bogus"};
  const struct {
    const char *name;
    const mbvq::BuildFacts *facts;
  } builds[] = {{"without QRhi", &without_rhi}, {"without the legacy drawing", &without_legacy}, {"with both", &both}};
  std::string differ;
  for (const auto &build : builds) {
    for (const char *value : list) {
      for (const bool follows : {false, true})
        if (chosen(build.facts, value, follows) != chosen_with(*build.facts, own, value, follows))
          differ += std::string(differ.empty() ? "" : ", ") + build.name + " " + (value != nullptr ? value : "(none)");
    }
    for (const Backend backend : {Backend::Rhi, Backend::LegacyGL, Backend::Null}) {
      if (resolved(build.facts, backend) != resolved_with(*build.facts, own, backend))
        differ += std::string(differ.empty() ? "" : ", ") + build.name + " " + backend_name(backend);
    }
  }
  check(differ.empty(), std::string("choose_renderer() and resolve_backend() without texts are those with mbview-qt's "
                                    "texts, for the facts of each kind of build") +
                            (differ.empty() ? std::string() : " (they differ for " + differ + ")"));
}

/* take_renderer_option() on an argument list, with a program's texts or
   without them: the option, what the program's parser gets after argv[0],
   and on POSIX the line on stderr, read through a pipe for the call (one
   short line at most, which the pipe holds) */
struct Taken {
  mbvq::RendererOption option;
  std::vector<std::string> left;
  std::string line;
};

Taken taken(const std::vector<std::string> &list, const mbvq::ProgramTexts *texts) {
  Taken result;
  Arguments arguments(list);
  int argc = arguments.argc();
#ifndef _WIN32
  int ends[2] = {-1, -1};
  int saved = -1;
  bool piped = pipe(ends) == 0;
  if (!piped)
    ends[0] = ends[1] = -1;
  if (piped) {
    std::fflush(stderr);
    saved = dup(STDERR_FILENO);
    piped = saved >= 0 && dup2(ends[1], STDERR_FILENO) >= 0;
    close(ends[1]);
  }
  if (!piped)
    result.line = "(stderr not read through a pipe)";
#endif
  result.option = texts != nullptr ? mbvq::take_renderer_option(&argc, arguments.argv(), *texts)
                                   : mbvq::take_renderer_option(&argc, arguments.argv());
#ifndef _WIN32
  if (piped) {
    std::fflush(stderr);
    dup2(saved, STDERR_FILENO);
    char buffer[512];
    ssize_t got = 0;
    while ((got = read(ends[0], buffer, sizeof(buffer))) > 0)
      result.line.append(buffer, static_cast<size_t>(got));
  }
  if (saved >= 0)
    close(saved);
  if (ends[0] >= 0)
    close(ends[0]);
#endif
  for (int i = 1; i < argc; i++)
    result.left.push_back(arguments.argv()[i]);
  return result;
}

/* take_renderer_option() with mbwcdview's texts: the same option and
   arguments as without them, and P1 in its words where stderr can be read
   here (POSIX), against mbview-qt's without texts */
void check_option_texts() {
  const mbvq::ProgramTexts wcd = wcdview_texts();
  const std::vector<std::vector<std::string>> lists = {{"--renderer=metal", "-I", "a file"},
                                                       {"--renderer", "null", "-V"},
                                                       {"--renderer"},
                                                       {"--renderer=", "-V"},
                                                       {"--renderer=bogus", "--renderer", "x"},
                                                       {"--", "--renderer=bogus"}};
  bool same = true;
  std::vector<std::string> lines, own_lines;
  for (const std::vector<std::string> &list : lists) {
    const Taken with = taken(list, &wcd);
    const Taken without = taken(list, nullptr);
    same = same && with.option.given == without.option.given && with.option.value == without.option.value &&
           with.option.arguments == without.option.arguments && with.left == without.left;
    lines.push_back(with.line);
    own_lines.push_back(without.line);
  }
  check(same, "take_renderer_option() with mbwcdview's texts: the option, its value, the argument copy and what the "
              "program's parser gets as without texts");
#ifndef _WIN32
  const std::string missing = ": --renderer needs one of " + values + "\n";
  const std::string unknown = ": --renderer=bogus is not one of " + values + "\n";
  const std::vector<std::string> expected = {"", "", "mbwcdview" + missing, "mbwcdview" + missing,
                                             "mbwcdview" + unknown, ""};
  const std::vector<std::string> own_expected = {"", "", "mbview-qt" + missing, "mbview-qt" + missing,
                                                 "mbview-qt" + unknown, ""};
  const bool ok = lines == expected && own_lines == own_expected;
  std::string seen;
  for (const std::vector<std::string> *got : {&lines, &own_lines})
    for (const std::string &line : *got)
      seen += std::string(seen.empty() ? "" : " | ") +
              (line.empty() ? std::string("(none)") : line.substr(0, line.find('\n')));
  check(ok, "P1 with mbwcdview's texts in its words, and without texts in mbview-qt's" +
                (ok ? std::string() : " (lines: " + seen + ")"));
#endif
}

/* start_input() and check_start() with the feature of mbwcdview's OpenGL
   probe and its texts: the request as with instancing; without a
   QApplication nothing is probed or checked */
void check_feature_texts() {
  const mbvq::ProgramTexts wcd = wcdview_texts();
  const mbvq::RendererOption option = option_of({"-V"});
  const mbvq::StartRequest request = {Backend::Rhi, RhiApi::Default, true};
  const mbvq::StartInput with = mbvq::start_input(request, option, 0, mbvq::ProbeFeature::ElementIndexUint);
  const mbvq::StartInput without = mbvq::start_input(request, option, 0);
  check(with.platform == without.platform && with.backend == without.backend && with.api == without.api &&
            with.legacy_built == without.legacy_built && with.can_restart == without.can_restart &&
            with.rhi_platform == without.rhi_platform && with.software_flag == without.software_flag &&
            with.possible && with.probeable && with.probe,
        "start_input() with 32 bit indices for the OpenGL probe: the request, the platform and the flags as with "
        "instancing, and a probe");

  const int calls = mbvq::check_probe_calls();
  const mbvq::StartRequest requests[] = {{Backend::Rhi, RhiApi::Default, true},
                                         {Backend::LegacyGL, RhiApi::Default, true},
                                         {Backend::Rhi, RhiApi::Vulkan, false}};
  bool as_asked = true;
  for (const mbvq::StartRequest &asked : requests) {
    int status = 7;
    const mbvq::StartDecision decision =
        mbvq::check_start(asked, option, 0, &status, wcd, mbvq::ProbeFeature::ElementIndexUint);
    as_asked = as_asked && decision.action == StartAction::Draw && decision.api == asked.api &&
               decision.line.empty() && decision.probes.empty() && status == 7;
  }
  check(as_asked && mbvq::check_probe_calls() == calls,
        "check_start() with mbwcdview's texts and 32 bit indices, without a QApplication: draw as asked, no line, no "
        "probe, the status as it was");
}

/* whether a program's windows go through X11 (window_platform): on GNOME's
   desktop under Wayland only, for Ubuntu's session with one thing changed at a
   time */
void check_window_platform() {
  using Platform = mbvq::Platform;
  struct Session {
    const char *what;
    Platform platform;
    std::vector<std::pair<std::string, const char *>> changes; /* nullptr: the variable is not set */
    bool through_x11;
  };
  const Session sessions[] = {
      {"Ubuntu's desktop", Platform::Linux, {}, true},
      {"GNOME's own session", Platform::Linux, {{"XDG_CURRENT_DESKTOP", "GNOME"}}, true},
      {"GNOME Classic", Platform::Linux, {{"XDG_CURRENT_DESKTOP", "GNOME-Classic:GNOME"}}, true},
      {"no XDG_SESSION_TYPE", Platform::Linux, {{"XDG_SESSION_TYPE", nullptr}}, true},
      {"no WAYLAND_DISPLAY", Platform::Linux, {{"WAYLAND_DISPLAY", nullptr}}, true},
      {"QT_QPA_PLATFORM empty, which Qt takes as not set", Platform::Linux, {{"QT_QPA_PLATFORM", ""}}, true},
      {"QT_QPA_PLATFORM=wayland", Platform::Linux, {{"QT_QPA_PLATFORM", "wayland"}}, false},
      {"QT_QPA_PLATFORM=offscreen", Platform::Linux, {{"QT_QPA_PLATFORM", "offscreen"}}, false},
      {"no DISPLAY", Platform::Linux, {{"DISPLAY", nullptr}}, false},
      {"DISPLAY empty", Platform::Linux, {{"DISPLAY", ""}}, false},
      {"GNOME's X11 session", Platform::Linux, {{"XDG_SESSION_TYPE", "x11"}, {"WAYLAND_DISPLAY", nullptr}}, false},
      {"a login from another computer",
       Platform::Linux,
       {{"XDG_SESSION_TYPE", "tty"}, {"WAYLAND_DISPLAY", nullptr}, {"XDG_CURRENT_DESKTOP", nullptr}},
       false},
      {"KDE Plasma", Platform::Linux, {{"XDG_CURRENT_DESKTOP", "KDE"}}, false},
      {"a desktop with GNOME in a longer name", Platform::Linux, {{"XDG_CURRENT_DESKTOP", "GNOME-Like:X-GNOME"}}, false},
      {"no XDG_CURRENT_DESKTOP", Platform::Linux, {{"XDG_CURRENT_DESKTOP", nullptr}}, false},
      {"Ubuntu's variables on an Intel Mac", Platform::IntelMac, {}, false},
      {"Ubuntu's variables on Apple Silicon", Platform::AppleSilicon, {}, false},
      {"Ubuntu's variables on Windows", Platform::Windows, {}, false},
  };
  for (const Session &session : sessions) {
    std::map<std::string, const char *> variables = {{"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"},
                                                     {"XDG_SESSION_TYPE", "wayland"},
                                                     {"WAYLAND_DISPLAY", "wayland-0"},
                                                     {"DISPLAY", ":0"}};
    for (const auto &change : session.changes)
      variables[change.first] = change.second;
    const char *platform = mbvq::window_platform(session.platform, [&variables](const char *name) {
      const auto found = variables.find(name);
      return found == variables.end() ? nullptr : found->second;
    });
    check(session.through_x11 ? platform != nullptr && std::strcmp(platform, "xcb;wayland") == 0 : platform == nullptr,
          std::string("window_platform(), ") + session.what + ": " +
              (session.through_x11 ? "X11, else Wayland" : "Qt's own choice"));
  }
}

/* the arguments for the QApplication (QtArguments) with the variables of this
   process, set to Ubuntu's and put back at the end */
void check_qt_arguments() {
  const std::pair<const char *, const char *> ubuntu[] = {{"QT_QPA_PLATFORM", nullptr},
                                                          {"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"},
                                                          {"XDG_SESSION_TYPE", "wayland"},
                                                          {"WAYLAND_DISPLAY", "wayland-0"},
                                                          {"DISPLAY", ":0"}};
  std::vector<std::pair<const char *, QByteArray>> before;
  for (const auto &variable : ubuntu) {
    if (qEnvironmentVariableIsSet(variable.first))
      before.emplace_back(variable.first, qgetenv(variable.first));
    if (variable.second != nullptr)
      qputenv(variable.first, variable.second);
    else
      qunsetenv(variable.first);
  }

  char program[] = "program", option[] = "-option", file[] = "file";
  char *argv[] = {program, option, file, nullptr};
  const auto text = [&argv](int argc, bool opens_window) {
    mbvq::QtArguments qt(argc, argv, opens_window);
    std::string all;
    for (int i = 0; i < qt.argc(); i++)
      all += std::string(i > 0 ? " " : "") + qt.argv()[i];
    return all + (qt.argv()[qt.argc()] == nullptr ? "" : " and no nullptr");
  };
  const mbvq::Platform platform = mbvq::this_platform();
  const std::string added = platform == mbvq::Platform::Linux ? " -platform xcb;wayland" : "";
  const std::string here = added.empty() ? "nothing added on this platform" : "the platform after the program's name";
  check(text(3, true) == "program" + added + " -option file", "QtArguments with all arguments: " + here);
  check(text(1, true) == "program" + added, "QtArguments with the program's name alone: " + here);
  check(text(3, false) == "program -option file", "QtArguments without a window: nothing added");
  check(text(0, true).empty(), "QtArguments without arguments: nothing added");
  qputenv("QT_QPA_PLATFORM", "offscreen");
  check(text(3, true) == "program -option file", "QtArguments with QT_QPA_PLATFORM set: nothing added");

  for (const auto &variable : ubuntu)
    qunsetenv(variable.first);
  for (const auto &variable : before)
    qputenv(variable.first, variable.second);
}

int decide() {
  check_decisions();
  check_restart_arguments();
  check_follow_tails();
  check_restart_lines();
  check_restart_copy();
  check_launcher_env();
  check_build_facts();
  check_decisions_texts();
  check_choice_texts();
  check_option_texts();
  check_feature_texts();
  check_window_platform();
  check_qt_arguments();
  return result();
}

/*--------------------------------------------------------------------*/
/* runs of this program in processes of their own, for --restart, --check and
   --platform */
struct Run {
  bool ended = false;
  int code = -1;                  /* -1: no normal exit */
  long long pid = 0;              /* the process ID of the run */
  std::vector<std::string> out;   /* the lines on stdout */
  std::vector<std::string> lines; /* the lines of mbview-qt on stderr */
  std::string errors;             /* stderr, for the FAIL lines */
};

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> lines;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    lines.push_back(line);
  }
  return lines;
}

Run run_image(const std::vector<std::string> &arguments, const QProcessEnvironment &environment) {
  QProcess process;
  process.setProcessEnvironment(environment);
  QStringList list;
  for (const std::string &argument : arguments)
    list << QString::fromStdString(argument);
  process.start(QCoreApplication::applicationFilePath(), list);
  Run run;
  /* 2 s to start and 6 s to end, so that a hung child ends with its row's
     FAIL line within the parent's 10 s */
  const bool started = process.waitForStarted(2000);
  run.pid = static_cast<long long>(process.processId());
  run.ended = started && process.waitForFinished(6000);
  if (!run.ended) {
    process.kill();
    process.waitForFinished(1000);
  }
  if (run.ended && process.exitStatus() == QProcess::NormalExit)
    run.code = process.exitCode();
  run.out = lines_of(process.readAllStandardOutput().toStdString());
  for (const std::string &line : lines_of(process.readAllStandardError().toStdString())) {
    if (line.rfind("mbview-qt:", 0) == 0)
      run.lines.push_back(line);
    run.errors += (run.errors.empty() ? "" : " | ") + line;
  }
  return run;
}

/* the values of "key value" lines of a run, in order */
std::vector<std::string> values_of(const Run &run, const std::string &key) {
  std::vector<std::string> found;
  for (const std::string &line : run.out)
    if (line.rfind(key + " ", 0) == 0)
      found.push_back(line.substr(key.size() + 1));
  return found;
}

std::string value_of(const Run &run, const std::string &key) {
  const std::vector<std::string> found = values_of(run, key);
  return found.size() == 1 ? found[0] : std::string("(") + std::to_string(found.size()) + " lines)";
}

/* the checks a run made, as checks of this one */
void take_checks(const Run &run, const std::string &prefix) {
  for (const std::string &line : run.out) {
    if (line.rfind("ok  : ", 0) == 0)
      check(true, prefix + line.substr(6));
    else if (line.rfind("FAIL: ", 0) == 0)
      check(false, prefix + line.substr(6));
  }
}

std::string described(const Run &run) {
  return "exit " + std::to_string(run.code) + (run.ended ? "" : ", stopped") + ", " +
         std::to_string(run.lines.size()) + " line(s) of mbview-qt; stderr: " + run.errors;
}

long long this_pid() { return static_cast<long long>(QCoreApplication::applicationPid()); }

/*--------------------------------------------------------------------*/
/* --restart */

/* the arguments of the exec case, after the mode: --renderer auto is taken
   out by the pre-pass; the --renderer after "--" stays */
const std::vector<std::string> exec_tail = {"an argument with spaces", "-x", "--", "--renderer=metal", "last"};

/* image 1: this program again, by exec, with --renderer=legacy-gl second */
int restart_exec_image(int argc, char **argv) {
  count_exec_image();
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  std::printf("pid %lld\n", this_pid());
  std::string path;
  {
    int qt_argc = 1;
    QApplication app(qt_argc, argv);
    path = QCoreApplication::applicationFilePath().toUtf8().toStdString();
  }
  std::printf("path %s\n", path.c_str());
  const int status = mbvq::restart_program(path, mbvq::restart_arguments(option.arguments), mbvq::RestartMode::Exec);
  std::printf("returned %d\n", status);
  return 1;
}

/* image 2 of the exec case */
int restart_exec_image2(int argc, char **argv) {
  count_exec_image();
  std::printf("image 2\n");
  std::printf("pid %lld\n", this_pid());
  std::vector<std::string> expected = {"--renderer=legacy-gl", "--restart-exec"};
  expected.insert(expected.end(), exec_tail.begin(), exec_tail.end());
  const std::vector<std::string> got(argv + 1, argv + argc);
  check(got == expected, "--renderer=legacy-gl second, the arguments kept in their order with their spaces, the "
                         "--renderer taken out by the pre-pass gone: " +
                             joined(got));
  return result();
}

/* a child of the child mode: its process ID, then a crash, or half a second
   later the exit code asked for */
int restart_child_end(const char *end) {
  std::printf("child %lld\n", this_pid());
  std::fflush(stdout);
  if (std::strcmp(end, "crash") == 0) {
#ifdef _WIN32
    /* the exit code of an access violation, without the system's error box */
    std::_Exit(static_cast<int>(0xC0000005u));
#else
    std::raise(SIGKILL);
#endif
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  return std::atoi(end);
}

/* the child mode and the failures, in one process */
int restart_child_image(char **argv) {
  std::printf("pid %lld\n", this_pid());
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  using Mode = mbvq::RestartMode;
  const std::string self = QCoreApplication::applicationFilePath().toUtf8().toStdString();
  /* the events this process handles while it waits for its child */
  int events = 0;
  QTimer timer;
  QObject::connect(&timer, &QTimer::timeout, [&events] { events++; });
  timer.start(20);
  std::printf("exited %d\n", mbvq::restart_program(self, {self, "--restart-end", "3"}, Mode::Child));
  std::printf("events %d\n", events);
  /* every event loop of this process ends while the child runs, and those
     after it at once */
  QTimer::singleShot(50, &app, [] { QCoreApplication::exit(5); });
  std::printf("ended %d\n", mbvq::restart_program(self, {self, "--restart-end", "4"}, Mode::Child));
  std::printf("crashed %d\n", mbvq::restart_program(self, {self, "--restart-end", "crash"}, Mode::Child));
  const std::string missing = "/nonexistent-mbview-qt-choice-test/program";
  std::printf("unstarted %d\n", mbvq::restart_program(missing, {missing}, Mode::Child));
  std::printf("exec %d\n", mbvq::restart_program(missing, {missing, "--renderer=legacy-gl"}, Mode::Exec));
  return 0;
}

int restart_test(char **argv) {
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.remove(QStringLiteral("MB_RENDERER"));
  environment.remove(QStringLiteral("MBVQ_CHOICE_TEST_IMAGE"));

#ifndef _WIN32
  /* the exec: the same process, --renderer=legacy-gl second */
  const std::string self = QCoreApplication::applicationFilePath().toLocal8Bit().toStdString();
  std::vector<std::string> arguments = {"--restart-exec", "--renderer", "auto"};
  arguments.insert(arguments.end(), exec_tail.begin(), exec_tail.end());
  const Run exec = run_image(arguments, environment);
  const std::vector<std::string> pids = values_of(exec, "pid");
  check(exec.ended && exec.code == 0 && exec.lines.empty() &&
            values_of(exec, "image") == std::vector<std::string>{"2"} && values_of(exec, "returned").empty(),
        "exec: image 1 is replaced by image 2, which exits 0, without a line of mbview-qt (" + described(exec) + ")");
  check(pids.size() == 2 && pids[0] == pids[1] && pids[0] == std::to_string(exec.pid),
        "exec: the same process ID in both images (" + joined(pids) + ", started as " + std::to_string(exec.pid) +
            ")");
  check(value_of(exec, "path") == self && !self.empty(),
        "exec: applicationFilePath() of this program, which has no bundle: " + value_of(exec, "path"));
  take_checks(exec, "exec, image 2: ");
  const std::string missing_exec = std::strerror(ENOENT);
#else
  /* no exec on Windows: a child there too */
  const std::string missing_exec = "it could not be started";
#endif

  /* the child mode, the exec of a missing file */
  const Run child = run_image({"--restart-child"}, environment);
  const std::vector<std::string> grandchild = values_of(child, "child");
  check(child.ended && child.code == 0 && value_of(child, "exited") == "3" && grandchild.size() == 3 &&
            grandchild[0] != value_of(child, "pid"),
        "child: a child that exits 3 gives 3, with a process ID of its own (" + joined(grandchild) + " after " +
            value_of(child, "pid") + ")");
  check(std::atoi(value_of(child, "events").c_str()) > 0,
        "child: this process handles its events while the child runs (a timer of 20 ms came " +
            value_of(child, "events") + " times)");
  check(value_of(child, "ended") == "4",
        "child: the child's exit code also where the event loops of this process end before it (" +
            value_of(child, "ended") + ", 4 expected)");
  const std::vector<std::string> expected = {restart_failed("it crashed"), restart_failed("it could not be started"),
                                             restart_failed(missing_exec)};
  check(value_of(child, "crashed") == "14" && value_of(child, "unstarted") == "14" &&
            value_of(child, "exec") == "14" && child.lines == expected,
        "child: a child that crashes gives \"it crashed\", one that cannot start \"it could not be started\", the "
        "exec of a missing file \"" + missing_exec + "\", each with status 14 (" + described(child) + ")");
  return result();
}

/*--------------------------------------------------------------------*/
/* --check */

const char startup_id[] = "mbview-qt-choice-test-startup-id";

/* the scripts of the rows: every API fails, OpenGL made and refused (rows
   6, 8 and 9); every API works on a software renderer (the draw and the
   late call); OpenGL without a context and Vulkan works (row 5) */
ProbeResult script_refused(RhiApi api, bool software) {
  return scripted(api, software, api == RhiApi::OpenGL ? Outcome::Refused : Outcome::Fails);
}
ProbeResult script_works(RhiApi api, bool software) { return scripted(api, software, Outcome::WorksCpu); }
ProbeResult script_vulkan(RhiApi api, bool software) {
  return scripted(api, software, api == RhiApi::Vulkan ? Outcome::Works : Outcome::Fails);
}

/* the hooks of a row */
mbvq::CheckHooks hooks_of(const std::string &row) {
  mbvq::CheckHooks hooks;
  hooks.replace_rhi_platform = true;
  hooks.rhi_platform = true;
  hooks.replace_platform = true;
  hooks.platform = row == "draw" || row == "guard" ? mbvq::this_platform() : Platform::Linux;
  hooks.probe = row == "draw" || row == "guard" ? script_works : row == "row5" ? script_vulkan : script_refused;
  hooks.withhold_copy = row == "row9";
  return hooks;
}

/* whether this build can reach a row */
bool reachable(const std::string &row) {
  const bool rhi = mbvq::backend_built(Backend::Rhi);
  const bool legacy = mbvq::backend_built(Backend::LegacyGL);
  if (row == "row1")
    return true;
#ifdef _WIN32
  /* the restart is a waited child there, not an exec: row 6's checks are POSIX ones */
  if (row == "row6")
    return false;
#endif
  if (row == "row6" || row == "row9")
    return rhi && legacy;
  if (row == "row8")
    return rhi && !legacy;
#ifdef MBVQ_HAVE_RHI
  if (row == "row5")
    return mbvq::rhi_api_possible(RhiApi::Vulkan) && mbvq::rhi_backend::probe_built(RhiApi::Vulkan);
#endif
  if (row == "draw" || row == "guard")
    return rhi;
  return false;
}

/* the decision the hooks of a row give, for its expected line and API */
mbvq::StartDecision expected_decision(const std::string &row, bool copy) {
  const mbvq::CheckHooks hooks = hooks_of(row);
  mbvq::StartInput input;
  input.platform = hooks.platform;
  input.legacy_built = mbvq::backend_built(Backend::LegacyGL);
  input.can_restart = copy && !hooks.withhold_copy;
  input.rhi_platform = true;
  input.possible = mbvq::rhi_api_possible;
#ifdef MBVQ_HAVE_RHI
  input.probeable = mbvq::rhi_backend::probe_built;
#else
  input.probeable = [](RhiApi) { return false; };
#endif
  input.probe = hooks.probe;
  return mbvq::decide_start(input);
}

/* image 1 of a row: the programs' path, with the hooks */
int check_row_image(int argc, char **argv) {
  count_exec_image();
  const std::string row = argc > 2 ? argv[2] : "";
  if (!reachable(row)) {
    std::printf("skipped: this build cannot reach %s\n", row.c_str());
    return 77;
  }
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  std::printf("pid %lld\n", this_pid());
  /* Qt's xcb platform removes it in the first image */
  qunsetenv("DESKTOP_STARTUP_ID");
  mbvq::choose_backend(option, true);
  int status = 7;
  StartNext next = StartNext::Go;
  {
    int qt_argc = 1;
    QApplication app(qt_argc, argv);
    mbvq::set_check_hooks(hooks_of(row));
    std::unique_ptr<QWidget> widget;
    if (row == "guard")
      widget.reset(new QWidget);
    next = mbvq::check_renderer(option, 0, &status);
    std::printf("next %s\n", next == StartNext::Go ? "go" : "end");
    std::printf("status %d\n", status);
    std::printf("probes %d\n", mbvq::check_probe_calls());
    std::printf("api %s\n", api_name(mbvq::rhi_api()));
  }
  const int finished = mbvq::finish_renderer_check(status);
  std::printf("finished %d\n", finished);
  return next == StartNext::Go ? 0 : finished;
}

/* image 2 of row 6, after the exec */
int check_row_image2(int argc, char **argv) {
  count_exec_image();
  std::printf("image 2\n");
  std::printf("pid %lld\n", this_pid());
  const char *id = std::getenv("DESKTOP_STARTUP_ID");
  check(id != nullptr && std::strcmp(id, startup_id) == 0 && std::getenv("XDG_ACTIVATION_TOKEN") == nullptr,
        "the launcher's DESKTOP_STARTUP_ID set again, the unset XDG_ACTIVATION_TOKEN still unset");
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  bool other = false;
  for (const std::string &argument : option.arguments)
    other = other || argument.rfind("--renderer", 0) == 0;
  check(option.given && option.value == "legacy-gl" && !other,
        "--renderer=legacy-gl and no other --renderer: " + joined(option.arguments));
  mbvq::choose_backend(option, true);
  int status = 7;
  StartNext next = StartNext::End;
  {
    int qt_argc = 1;
    QApplication app(qt_argc, argv);
    /* the hooks again: a check that missed row 1 would probe */
    mbvq::set_check_hooks(hooks_of("row6"));
    next = mbvq::check_renderer(option, 0, &status);
  }
  check(next == StartNext::Go && mbvq::check_probe_calls() == 0 && status == 7 && mbvq::finish_renderer_check(7) == 7,
        "its own check does nothing (row 1): go, no probe call, the status as it was, nothing pending");
  return result();
}

struct Row {
  const char *name;
  const char *what;
  std::vector<std::string> arguments; /* after the row's name */
};

int check_test(char **argv) {
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.remove(QStringLiteral("MB_RENDERER"));
  environment.remove(QStringLiteral("MBVQ_CHOICE_TEST_IMAGE"));
  environment.insert(QStringLiteral("DESKTOP_STARTUP_ID"), QString::fromLatin1(startup_id));
  environment.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
  const Row rows[] = {{"row1", "row 1, --renderer=null", {"--renderer=null"}},
                      {"row6", "row 6, a restart by exec", {"--renderer=auto", "two words", "-x"}},
                      {"row8", "row 8, no legacy OpenGL drawing", {"--renderer=auto"}},
                      {"row9", "row 9, the copy withheld", {"--renderer=auto"}},
                      {"draw", "a draw with the first API", {"--renderer=auto"}},
                      {"row5", "row 5, Vulkan after OpenGL", {"--renderer=auto"}},
                      {"guard", "the late call, after a widget", {"--renderer=auto"}}};
  for (const Row &row : rows) {
    std::vector<std::string> arguments = {"--check-row", row.name};
    arguments.insert(arguments.end(), row.arguments.begin(), row.arguments.end());
    const Run run = run_image(arguments, environment);
    const std::string name = row.name;
    if (!reachable(name)) {
      check(run.ended && run.code == 77,
            std::string(row.what) + ": this build cannot reach it, the process exits 77 (" + described(run) + ")");
      std::printf("skipped: %s\n", row.what);
      continue;
    }
    const std::vector<std::string> pids = values_of(run, "pid");
    const bool once = pids.size() == 1 && pids[0] == std::to_string(run.pid);
    if (name == "row1") {
      check(run.ended && run.code == 0 && once && value_of(run, "next") == "go" && value_of(run, "status") == "7" &&
                value_of(run, "probes") == "0" && run.lines.empty(),
            std::string(row.what) + ": go at once, no probe call, the status as it was, no line (" + described(run) +
                ")");
    }
    else if (name == "row6") {
      const mbvq::StartDecision decision = expected_decision(name, true);
      const std::vector<std::string> images = values_of(run, "image");
      check(decision.action == StartAction::Restart && run.ended && run.code == 0 && pids.size() == 2 &&
                pids[0] == pids[1] && pids[0] == std::to_string(run.pid) && images == std::vector<std::string>{"2"} &&
                value_of(run, "next") == "end" && value_of(run, "status") == "14" &&
                values_of(run, "finished").empty() && run.lines == std::vector<std::string>{decision.line},
            std::string(row.what) + ": M7 once, the exec in finish_renderer_check(), the same process ID (" +
                joined(pids) + "), image 2 exits 0 (" + described(run) + ")");
      take_checks(run, "row 6, image 2: ");
    }
    else if (name == "row8" || name == "row9") {
      const mbvq::StartDecision decision = expected_decision(name, true);
      check(decision.action == StartAction::Exit && run.ended && run.code == 14 && once &&
                value_of(run, "next") == "end" && value_of(run, "status") == "14" &&
                value_of(run, "finished") == "14" && run.lines == std::vector<std::string>{decision.line},
            std::string(row.what) + ": exit 14, " + (name == "row8" ? "M8 (a)" : "M8 (c)") + " once, no exec (" +
                described(run) + ")");
    }
    else if (name == "draw" || name == "row5") {
      const mbvq::StartDecision decision = expected_decision(name, true);
      check(decision.action == StartAction::Draw && decision.api != RhiApi::Default && run.ended && run.code == 0 &&
                once && value_of(run, "next") == "go" && value_of(run, "status") == "7" &&
                value_of(run, "probes") == std::to_string(decision.probes.size()) &&
                value_of(run, "api") == api_name(decision.api) && run.lines == std::vector<std::string>{decision.line},
            std::string(row.what) + ": go, the views' API set to " + api_name(decision.api) + ", its line once (" +
                described(run) + ")");
    }
    else if (name == "guard") {
      check(run.ended && run.code == 0 && once && value_of(run, "next") == "go" && value_of(run, "status") == "7" &&
                value_of(run, "probes") == "0" && value_of(run, "api") == "default" && run.lines.empty(),
            std::string(row.what) + ": go, no probe call, the API as it was, no line (" + described(run) + ")");
    }
  }
  return result();
}

/* --check --row10: Metal's failure on the real platform, on a display */
int check_row10(int argc, char **argv) {
#ifdef MBVQ_HAVE_RHI
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  mbvq::choose_backend(option, true);
  int status = 0;
  StartNext next = StartNext::Go;
  std::vector<std::string> calls;
  {
    int qt_argc = 1;
    QApplication app(qt_argc, argv);
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
    /* an arm64 build runs only on Apple Silicon: no skip for its platform */
    if (mbvq::this_platform() != Platform::AppleSilicon) {
      std::printf("FAIL: row 10: this arm64 build runs on Apple Silicon, but this_platform() gives %s\n",
                  platform_name(mbvq::this_platform()));
      return 1;
    }
#endif
    if (mbvq::backend() != Backend::Rhi || mbvq::rhi_api() != RhiApi::Default ||
        mbvq::this_platform() != Platform::AppleSilicon || !mbvq::rhi_backend::platform_draws()) {
      std::printf("skipped: --check --row10 needs QRhi with the platform's API on Apple Silicon with a display\n");
      return 77;
    }
    mbvq::CheckHooks hooks;
    hooks.probe = [&calls](RhiApi api, bool software) {
      calls.push_back(step_name(api, software));
      return scripted(api, software, Outcome::Fails);
    };
    mbvq::set_check_hooks(hooks);
    next = mbvq::check_renderer(option, 0, &status);
  }
  std::printf("calls %s\n", joined(calls).c_str());
  std::printf("next %s\n", next == StartNext::Go ? "go" : "end");
  if (next != StartNext::End || calls != std::vector<std::string>{"metal"}) {
    std::printf("FAIL: row 10: the end of the start after the Metal probe alone\n");
    return 1;
  }
  return mbvq::finish_renderer_check(status);
#else
  (void)argc;
  (void)argv;
  std::printf("skipped: this build has no QRhi drawing\n");
  return 77;
#endif
}

/*--------------------------------------------------------------------*/
/* --platform: the real platform and probe on the offscreen platform */
int platform_image(char **argv) {
#ifdef MBVQ_HAVE_RHI
  char program[] = "mbview_qt_choice_test";
  char option_text[] = "--renderer=auto";
  char *option_argv[] = {program, option_text, nullptr};
  int option_argc = 2;
  const mbvq::RendererOption option = mbvq::take_renderer_option(&option_argc, option_argv);
  mbvq::choose_backend(option, true);
  int status = 7;
  int qt_argc = 1;
  QApplication app(qt_argc, argv);
  const bool draws = mbvq::rhi_backend::platform_draws();
  std::printf("draws %d\n", draws ? 1 : 0);
  if (draws) {
    std::printf("skipped: this platform composes with QRhi; --platform is for one that does not\n");
    return 77;
  }
  const StartNext next = mbvq::check_renderer(option, 0, &status);
  std::printf("next %s\n", next == StartNext::Go ? "go" : "end");
  std::printf("status %d\n", status);
  std::printf("probes %d\n", mbvq::check_probe_calls());
  std::printf("api %s\n", api_name(mbvq::rhi_api()));
  return 0;
#else
  (void)argv;
  std::printf("skipped: this build has no QRhi drawing\n");
  return 77;
#endif
}

int platform_test(char **argv) {
#ifdef MBVQ_HAVE_RHI
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.remove(QStringLiteral("MB_RENDERER"));
  const Run run = run_image({"--platform-image"}, environment);
  if (run.code == 77) {
    std::printf("skipped: the platform composes with QRhi (%s)\n", run.errors.c_str());
    return 77;
  }
  check(run.ended && run.code == 0 && value_of(run, "draws") == "0" && value_of(run, "next") == "go" &&
            value_of(run, "status") == "7" && value_of(run, "probes") == "0" && value_of(run, "api") == "default" &&
            run.lines.empty(),
        "the real platform (" + qEnvironmentVariable("QT_QPA_PLATFORM", QStringLiteral("default")).toStdString() +
            ") composes without QRhi: go, no QRhi made, the API, the status and stderr as they were (" +
            described(run) + ")");
  return result();
#else
  (void)argv;
  std::printf("skipped: this build has no QRhi drawing\n");
  return 77;
#endif
}

/*--------------------------------------------------------------------*/
/* --probe and --chain: the real probes, for a display */
int probe_mode(int argc, char **argv) {
#ifdef MBVQ_HAVE_RHI
  std::string which;
  int repeat = 1;
  for (int i = 2; i < argc; i++) {
    const std::string argument = argv[i];
    if (argument == "--repeat" && i + 1 < argc)
      repeat = std::max(1, std::atoi(argv[++i]));
    else if (argument == "-NSAppSleepDisabled" && i + 1 < argc)
      i++;
    else if (which.empty())
      which = argument;
    else
      which = "?";
  }
  struct Named {
    const char *name;
    RhiApi api;
    bool software;
  };
  const Named names[] = {{"metal", RhiApi::Metal, false},       {"d3d11", RhiApi::Direct3D11, false},
                         {"d3d12", RhiApi::Direct3D12, false},  {"warp", RhiApi::Direct3D11, true},
                         {"opengl", RhiApi::OpenGL, false},     {"vulkan", RhiApi::Vulkan, false}};
  std::vector<Named> steps;
  for (const Named &named_step : names) {
    if (which == named_step.name)
      steps.push_back(named_step);
    else if (which == "all") {
      /* this platform's chain, every step */
      const Platform platform = mbvq::this_platform();
      const RhiApi api = named_step.api;
      const bool apple = platform == Platform::AppleSilicon || platform == Platform::IntelMac;
      if ((apple && (api == RhiApi::Metal || (platform == Platform::IntelMac && api == RhiApi::OpenGL))) ||
          (platform == Platform::Windows && api != RhiApi::Metal && api != RhiApi::Vulkan) ||
          (platform == Platform::Linux && (api == RhiApi::OpenGL || api == RhiApi::Vulkan)))
        steps.push_back(named_step);
    }
  }
  if (steps.empty()) {
    std::fprintf(stderr,
                 "usage: mbview_qt_choice_test --probe all|metal|d3d11|d3d12|warp|vulkan|opengl [--repeat n]\n");
    return 2;
  }
  int qt_argc = 1;
  QApplication app(qt_argc, argv);
  std::printf("platform %s, composes with QRhi %d, software flag %d\n", platform_name(mbvq::this_platform()),
              mbvq::rhi_backend::platform_draws() ? 1 : 0, mbvq::rhi_backend::prefer_software() ? 1 : 0);
  for (const Named &step : steps) {
    if (!mbvq::rhi_backend::probe_built(step.api)) {
      std::printf("probe %s: not built\n", step.name);
      continue;
    }
    for (int i = 0; i < repeat; i++) {
      const ProbeResult probe = mbvq::rhi_backend::probe_api(step.api, step.software);
      std::printf("probe %s i=%d made=%d works=%d cpu=%d device=\"%s\" reason=\"%s\" ms=%.3f\n", step.name, i,
                  probe.made ? 1 : 0, probe.works ? 1 : 0, probe.cpu_device ? 1 : 0, probe.device.c_str(),
                  probe.reason.c_str(), probe.ms);
    }
  }
  return 0;
#else
  (void)argc;
  (void)argv;
  std::printf("skipped: this build has no QRhi drawing\n");
  return 77;
#endif
}

int chain_mode(int argc, char **argv) {
#ifdef MBVQ_HAVE_RHI
  const bool widget_first = argc > 2 && std::strcmp(argv[2], "--widget-first") == 0;
  const mbvq::RendererOption option = mbvq::take_renderer_option(&argc, argv);
  mbvq::choose_backend(option, true);
  int qt_argc = 1;
  QApplication app(qt_argc, argv);
  if (widget_first) {
    QWidget widget;
    int status = 7;
    const StartNext next = mbvq::check_renderer(option, 2, &status);
    std::printf("widget first: %s, %d probe call(s), status %d, api %s\n", next == StartNext::Go ? "go" : "end",
                mbvq::check_probe_calls(), status, api_name(mbvq::rhi_api()));
    return 0;
  }
  /* the decision alone: nothing restarts or exits */
  const mbvq::StartDecision decision = mbvq::decide_start(mbvq::start_input(option, 2));
  std::printf("platform %s: %s with %s\n", platform_name(mbvq::this_platform()), action_name(decision.action),
              api_name(decision.api));
  for (const ProbeResult &probe : decision.probes)
    std::printf("probe %s made=%d works=%d cpu=%d device=\"%s\" reason=\"%s\" ms=%.3f\n",
                step_name(probe.api, probe.software).c_str(), probe.made ? 1 : 0, probe.works ? 1 : 0,
                probe.cpu_device ? 1 : 0, probe.device.c_str(), probe.reason.c_str(), probe.ms);
  std::printf("line %s\n", decision.line.empty() ? "(none)" : decision.line.c_str());
  return 0;
#else
  (void)argc;
  (void)argv;
  std::printf("skipped: this build has no QRhi drawing\n");
  return 77;
#endif
}

/* whether this run has no display */
bool headless() {
  const char *platform = std::getenv("QT_QPA_PLATFORM");
  return platform != nullptr &&
         (std::strncmp(platform, "offscreen", 9) == 0 || std::strncmp(platform, "minimal", 7) == 0);
}

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const std::string mode = argc > 1 ? argv[1] : "";
  /* image 2 of a restart: --renderer=legacy-gl second, then the mode of
     image 1 */
  const std::string after = argc > 2 ? argv[2] : "";
  const bool image2 = mode == "--renderer=legacy-gl" && (after == "--restart-exec" || after == "--check-row");
  const bool option = mode == "--option" && argc == 2;
  const bool choosing = mode == "--choose";
  const bool row10 = mode == "--check" && argc == 3 && after == "--row10";
  const bool alone = argc == 2 && (mode == "--decide" || mode == "--restart" || mode == "--restart-child" ||
                                   mode == "--check" || mode == "--platform" || mode == "--platform-image");
  const bool child_end = mode == "--restart-end" && argc == 3;
  const bool known = option || choosing || image2 || row10 || alone || mode == "--restart-exec" || child_end ||
                     (mode == "--check-row" && argc > 2) || (mode == "--probe" && argc > 2) || mode == "--chain";
  if (!known) {
    std::fprintf(stderr, "usage: mbview_qt_choice_test --option | --choose [argument ...] | --decide | --restart | "
                         "--check [--row10] | --platform | --probe all|<api> [--repeat n] | --chain "
                         "[--widget-first]\n");
    return 2;
  }
  /* no mode opens a window: 10 s (ctest gives 60 s), 60 s for the modes
     that need a display, and for the restart on one; each image of a
     restart starts its own */
  const bool restart = mode == "--restart" || mode == "--restart-exec" || (image2 && after == "--restart-exec");
  const bool display = mode == "--probe" || mode == "--chain" || row10 || (restart && !headless());
  start_watchdog(display ? 60 : 10, image2 ? "image 2" : argv[1]);
  if (choosing)
    return choose(argc, argv);
  if (image2)
    return after == "--restart-exec" ? restart_exec_image2(argc, argv) : check_row_image2(argc, argv);
  if (mode == "--decide")
    return decide();
  if (mode == "--restart")
    return restart_test(argv);
  if (mode == "--restart-exec")
    return restart_exec_image(argc, argv);
  if (mode == "--restart-child")
    return restart_child_image(argv);
  if (child_end)
    return restart_child_end(argv[2]);
  if (row10)
    return check_row10(argc, argv);
  if (mode == "--check")
    return check_test(argv);
  if (mode == "--check-row")
    return check_row_image(argc, argv);
  if (mode == "--platform")
    return platform_test(argv);
  if (mode == "--platform-image")
    return platform_image(argv);
  if (mode == "--probe")
    return probe_mode(argc, argv);
  if (mode == "--chain")
    return chain_mode(argc, argv);

  check_syntax();
  check_lines();
  check_precedence();
  /* the starts in processes of their own, through QProcess */
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  check_starts();
  return result();
}
