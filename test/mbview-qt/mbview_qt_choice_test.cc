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
 *        make it, without a window: the option taken out of this command
 *        line, then the choice; the result on stdout, for --option
 */

#include <QCoreApplication>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "mbvq.h"
#include "mbvq_backend.h"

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

/* the values of --renderer and MB_RENDERER, as the lines about a bad one
   list them */
const std::string values = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null";

/* the default of this build and platform, as mbvq_ui.cc has it */
#if defined(__APPLE__) && defined(MBVQ_HAVE_RHI)
const Backend default_backend = Backend::Rhi;
#elif defined(MBVQ_HAVE_GL)
const Backend default_backend = Backend::LegacyGL;
#else
const Backend default_backend = Backend::Rhi;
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

/* a start as the programs make it: --renderer first, then the choice */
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

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const char *mode = argc > 1 ? argv[1] : "";
  const bool option = std::strcmp(mode, "--option") == 0 && argc == 2;
  const bool choosing = std::strcmp(mode, "--choose") == 0;
  if (!option && !choosing) {
    std::fprintf(stderr, "usage: mbview_qt_choice_test --option | --choose [argument ...]\n");
    return 2;
  }
  /* no mode opens a window: 10 s (ctest gives 60 s) */
  start_watchdog(10, mode);
  if (choosing)
    return choose(argc, argv);

  check_syntax();
  check_lines();
  check_precedence();
  /* the starts in processes of their own, through QProcess */
  int qt_argc = 1;
  QCoreApplication app(qt_argc, argv);
  check_starts();
  return result();
}
