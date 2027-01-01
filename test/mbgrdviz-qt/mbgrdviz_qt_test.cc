/*--------------------------------------------------------------------
 *    The MB-system:  mbgrdviz_qt_test.cc  11/7/2026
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
 * Test of mbgrdviz-qt without drawing (null backend):
 *   mbgrdviz_qt_test <directory>
 *     the main window menu sensitivity; two instances of the built-in test
 *     grid; sites and a route saved, cleared, read and saved again (identical
 *     files apart from the date line); quitting.
 *   mbgrdviz_qt_test [--gl | --rhi] <directory> <swath file> <format>
 *     also reads the navigation of 40 copies of the swath file and its .inf
 *     file, made in a temporary directory, with one message for each.
 *   mbgrdviz_qt_test --swath <mbcopy> <swath file> <format> <longitude> <latitude>
 *     only opens the track of the swath file in a small flat grid around that
 *     position: Open Swath Data from the file itself and from its ".fbt" file,
 *     made with mbcopy, and Open Navigation from a copy in the format of the
 *     ".fbt" files. All three give the same track with the same outline of the
 *     swath, also where the pings have more beams than the file reports when it
 *     is opened (none for an ".fbt" file).
 *   mbgrdviz_qt_test [--gl | --rhi] <directory> <grid> <site file> <route file> [<risi script>]
 *     also reads the site and route files into the grid and saves them as
 *     <directory>/site_saved.ste and route_saved.rte, to compare with the
 *     files the Motif mbgrdviz saved: the site file must be identical apart
 *     from the date line. A route read from a file is not the route the user
 *     picked: its waypoints get depths interpolated from the grid instead of
 *     the picked depths, and its segments are densified again. So the route
 *     check is that the waypoint positions are those of the Motif file, and
 *     that the route saved, cleared, read and saved again is identical.
 *     Saved routes hold bearings and distances in display coordinates, which
 *     only drawing sets up (mbview_projectdata in mbview_plot): --gl draws
 *     with the legacy OpenGL backend (needs a display; where it is built,
 *     77, skipped, elsewhere), as the Motif program does, and --rhi with the
 *     QRhi backend (needs a display; where it is built, 77, skipped,
 *     elsewhere), which fills the core's drawing into a batch without
 *     OpenGL. Both have a watchdog.
 *     Without drawing the route checks are skipped. --gl and --rhi also write
 *     all 12 route exports, and compare the RISI script without heading with
 *     <risi script>, saved by the Motif mbgrdviz from the same route. With
 *     --gl or --rhi it also picks an area and generates a survey route through
 *     the survey dialog, and picks a region and opens it as a new view.
 *   All forms also check which programs the Action menu starts: the Qt
 *   versions of mbedit, mbeditviz and mbvelocitytool, found in the CMake build
 *   tree. Without drawing (and not on Windows) a stand-in mbnavedit, first on
 *   PATH in <directory>/launch_path, shows the environment a started tool
 *   gets: the program's own, with MB_RENDERER set to --renderer's value where
 *   the option was given.
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QTimer>
#include <QLabel>
#include <QMenuBar>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>

#include "mbgrdviz_qt_bridge.h"
#include "mbgrdviz_qt_controller.h"
#include "mbgrdviz_qt_dialogs.h"
#include "mbgrdviz_qt_window.h"
#include "mbview_qt_test_messages.h"
#include "mbvq_bridge.h"
#include "mbvq.h"

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mb_aux.h"
#include "mbgrdviz_core.h"
/* mbview_area() and mbview_region(), the area and region picks */
#include "MB3DView.h"
#include "MB3DSiteList.h"
#include "MB3DRouteList.h"
#include "MB3DNavList.h"
#include "mbviewprivate.h"

extern int mbgrdviz_verbose;
extern int mbgrdviz_working_route;
extern bool mbgrdviz_mbview_id[MBV_MAX_WINDOWS];
int mbview_site_delete(size_t instance, int isite);
}

namespace {

int failures = 0;
int checks = 0;

void spin(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

void check(bool ok, const std::string &what) {
  checks++;
  if (!ok)
    failures++;
  std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
}

/* the test ends after seconds even if it hangs */
void start_watchdog(int seconds, const char *mode) {
  std::thread([seconds, mode] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::fprintf(stderr, "mbgrdviz_qt_test %s: watchdog, stopped after %d s\n", mode, seconds);
    std::fflush(stdout);
    std::_Exit(4);
  }).detach();
}

/* an item of the menus shown in the menu bar */
QAction *action(MbgrdvizWindow &window, const char *text) {
  for (QAction *top : window.menuBar()->actions())
    if (top->menu() != nullptr)
      for (QAction *a : top->menu()->actions())
        if (a->text() == QString::fromLatin1(text) && a->menu() == nullptr)
          return a;
  return nullptr;
}

bool enabled(MbgrdvizWindow &window, const char *text) {
  QAction *a = action(window, text);
  return a != nullptr && a->isEnabled();
}

/* a header line that differs between two runs or two versions of the program:
   "## MB-System Version ..." or "## Run by user ... at <date>" */
bool names_run(const std::string &line) {
  return line.rfind("## MB-System Version", 0) == 0 || line.rfind("## Run by user", 0) == 0;
}

/* a file without those lines */
std::string body(const std::string &path) {
  std::ifstream in(path);
  std::ostringstream out;
  std::string line;
  while (std::getline(in, line))
    if (!names_run(line))
      out << line << '\n';
  return out.str();
}

int count_lines(const std::string &text, const char *prefix, bool skip_comments) {
  std::istringstream in(text);
  std::string line;
  int n = 0;
  while (std::getline(in, line)) {
    if (skip_comments && line.rfind("#", 0) == 0)
      continue;
    if (line.rfind(prefix, 0) == 0)
      n++;
  }
  return n;
}

/* the longitude and latitude fields of the waypoint lines of a route file */
std::string waypoints(const std::string &path) {
  std::ifstream in(path);
  std::ostringstream out;
  std::string line;
  while (std::getline(in, line))
    if (line.size() > 11 && line.compare(line.size() - 11, 11, "## WAYPOINT") == 0) {
      const size_t comma = line.find(',', line.find(',') + 1);
      out << line.substr(0, comma) << '\n';
    }
  return out.str();
}

/* sites and routes are shared by all instances: remove them all */
void clear_sites_routes() {
  int error = MB_ERROR_NO_ERROR;
  int nsite = 0;
  mbview_getsitecount(0, 0, &nsite, &error);
  for (int i = nsite - 1; i >= 0; i--)
    mbview_site_delete(0, i);
  mbview_deleteallroutes(0, 0, &error);
}

bool save_and_compare(int save_mode, int open_mode, const std::string &first, const std::string &second) {
  /* save from instance 0, clear, read into instance 1, save from instance 1 */
  std::string a = first, b = second;
  mbgrdviz_openfile(static_cast<size_t>(save_mode), 0, a.data());
  clear_sites_routes();
  mbgrdviz_openfile(static_cast<size_t>(open_mode), 1, a.data());
  mbgrdviz_openfile(static_cast<size_t>(save_mode), 1, b.data());
  const std::string body_a = body(first);
  return !body_a.empty() && body_a == body(second);
}

/* leaves other values than zeros in the memory of the stack, which the variables
   of the next call get, as Qt's libraries do on some systems */
void fill_stack() {
  volatile char memory[65536];
  for (size_t i = 0; i < sizeof(memory); i++)
    memory[i] = 'x';
}

/* a track of the map: its name, whether it has the path of a processed file and
   an outline of the swath, and for each point the longitude and latitude of the
   sonar and of the port and starboard ends of the swath */
struct Track {
  std::string name;
  bool processed = false;
  bool outline = false;
  std::vector<std::array<double, 6>> points;
};

/* the track that Open Navigation or Open Swath Data adds to the first map for
   one file, taken out of the map again; without a name if there is none */
Track open_track(int mode, const QTemporaryDir &dir, const std::string &file, const std::string &format) {
  std::string list = dir.filePath(QStringLiteral("track.mb-1")).toLocal8Bit().toStdString();
  std::ofstream(list) << file << " " << format << "\n";
  int error = MB_ERROR_NO_ERROR, before = 0, after = 0;
  mbview_getnavcount(0, 0, &before, &error);
  void (*volatile fill)() = fill_stack; /* not inlined */
  fill();
  mbgrdviz_openfile(static_cast<size_t>(mode), 0, list.data());
  mbview_getnavcount(0, 0, &after, &error);
  Track track;
  if (after == before + 1) {
    const struct mbview_nav_struct &nav = shared.shareddata.navs[before];
    track.name = nav.name;
    track.processed = nav.pathprocessed[0] != '\0';
    track.outline = nav.swathbounds;
    for (int i = 0; i < nav.npoints; i++) {
      const struct mbview_navpointw_struct &point = nav.navpts[i];
      track.points.push_back({point.point.xlon, point.point.ylat, point.pointport.xlon, point.pointport.ylat,
                              point.pointstbd.xlon, point.pointstbd.ylat});
    }
    mbview_nav_delete(0, before);
  }
  return track;
}

/* whether two tracks have the same points and ends of the swath, within the
   0.00001 degrees (about 1 m) that the rounding of the ".fbt" files stays below */
bool same_track(const Track &a, const Track &b) {
  bool same = !a.points.empty() && a.points.size() == b.points.size() && a.outline == b.outline;
  for (size_t i = 0; same && i < a.points.size(); i++)
    for (size_t k = 0; same && k < a.points[i].size(); k++)
      same = std::fabs(a.points[i][k] - b.points[i][k]) < 0.00001;
  return same;
}

/* the track of a swath file from the file itself, from its ".fbt" file and from
   a copy in the format of the ".fbt" files */
void check_swath(const char *mbcopy, const char *file, const std::string &format, double lon, double lat) {
  QTemporaryDir dir;
  const std::string name = "line.mb" + format, fbt = name + ".fbt", copy = "line.mb71";
  const auto path = [&dir](const std::string &n) { return dir.filePath(QString::fromStdString(n)); };
  const auto run_mbcopy = [&](const QStringList &options, const std::string &output) {
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(QString::fromLocal8Bit(mbcopy),
                  QStringList{QStringLiteral("-F") + QString::fromStdString(format) + QStringLiteral("/71"),
                              QStringLiteral("-I") + path(name), QStringLiteral("-O") + path(output)} +
                      options);
    const bool ok = process.waitForFinished(30000) && process.exitCode() == 0 && QFileInfo(path(output)).size() > 0;
    if (!ok)
      std::printf("%s\n", process.readAll().constData());
    return ok;
  };
  check(dir.isValid() && QFile::copy(QString::fromLocal8Bit(file), path(name)), "copy of the swath file");

  /* pings outside the grid would not be read */
  const int n = 101;
  const double dx = 0.00004, dy = 0.00002;
  std::vector<float> depths(n * n, -4000.0f);
  std::string grid = path("flat.grd").toLocal8Bit().toStdString();
  char program[] = "mbgrdviz_qt_test";
  char *arguments[] = {program, nullptr};
  int error = MB_ERROR_NO_ERROR;
  mb_write_gmt_grd(0, grid.c_str(), depths.data(), MB_DEFAULT_GRID_NODATA, n, n, lon - 50 * dx, lon + 50 * dx, lat - 50 * dy,
                   lat + 50 * dy, -4000.0, -4000.0, dx, dy, "Longitude", "Latitude", "Topography (m)", "Flat grid", "WGS84", 1,
                   arguments, &error);
  do_mbgrdviz_openprimary(grid.data());
  check(mbgrdviz_mbview_id[0], "a small flat grid around the track");
  if (!mbgrdviz_mbview_id[0])
    return;

  const Track track = open_track(MBGRDVIZ_OPENSWATH, dir, name, format);
  bool wide = track.outline;
  for (const std::array<double, 6> &p : track.points)
    wide = wide && std::fabs(p[2] - p[4]) + std::fabs(p[3] - p[5]) > 0.001;
  check(track.name == name && !track.points.empty() && wide,
        "Open Swath Data reads the file: " + std::to_string(track.points.size()) + " point(s) with the ends of the swath");
  check(!track.processed, "a file without a processed file has no path of one");

  check(run_mbcopy({QStringLiteral("-D")}, fbt) && run_mbcopy({}, copy), "mbcopy makes the .fbt file and a copy in its format");
  const Track fbt_track = open_track(MBGRDVIZ_OPENSWATH, dir, name, format);
  check(fbt_track.name == fbt && same_track(fbt_track, track), "Open Swath Data reads the .fbt file: the same track and outline");
  const Track copy_track = open_track(MBGRDVIZ_OPENNAV, dir, copy, "71");
  check(copy_track.name == copy && same_track(copy_track, track),
        "Open Navigation reads a file of the format of the .fbt files: the same track and outline");
}

#ifndef _WIN32
/* a path in single quotes for the shell */
QString quoted(QString path) {
  return QLatin1Char('\'') + path.replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\'');
}

/* the MB_RENDERER and the marker of a tool that launch() starts without a
   host, as the stand-in mbnavedit writes them to seen, waited for up to 5 s */
std::string tool_renderer(mbgvq::Controller *controller, const QString &seen) {
  QFile::remove(seen);
  controller->launch({QStringLiteral("mbnavedit"), QStringLiteral("-Ifile.mb-1")});
  QElapsedTimer timer;
  timer.start();
  while (!QFileInfo::exists(seen) && timer.elapsed() < 5000)
    spin(50);
  QFile file(seen);
  if (!file.open(QIODevice::ReadOnly))
    return "(nothing within 5 s)";
  return file.readAll().trimmed().toStdString();
}

/* the environment of the tools started without a host: the program's own,
   with MB_RENDERER set to --renderer's value where the option was given. A
   stand-in mbnavedit first on PATH writes the MB_RENDERER it gets; findTool()
   gives the -qt name only to mbedit, mbeditviz and mbvelocitytool, so for
   mbnavedit it looks for that name only. launch() is called only where
   findTool() finds the stand-in, so an installed mbnavedit is never started.
   It also writes a marker variable that this program sets: a tool started
   with MB_RENDERER alone, without the rest of the environment, lacks it. */
void check_launch(mbgvq::Controller *controller, const std::string &dir) {
  const QString base = QFileInfo(QString::fromStdString(dir)).absoluteFilePath();
  const QString bin = base + QStringLiteral("/launch_path");
  const QString seen = base + QStringLiteral("/launch_renderer.txt");
  const QString part = seen + QStringLiteral(".part");
  QDir().mkpath(bin);
  QFile script(bin + QStringLiteral("/mbnavedit"));
  const QString command = QStringLiteral("#!/bin/sh\nprintf '%s %s\\n' \"${MB_RENDERER-unset}\" ") +
                          QStringLiteral("\"${MBGRDVIZ_QT_TEST_MARK-unset}\" > ") + quoted(part) +
                          QStringLiteral(" && mv ") + quoted(part) + QStringLiteral(" ") + quoted(seen) +
                          QStringLiteral("\n");
  const QByteArray text = command.toLocal8Bit();
  const bool written = script.open(QIODevice::WriteOnly | QIODevice::Truncate) && script.write(text) == text.size();
  script.close();
  script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                        QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
                        QFileDevice::ExeOther);
  check(written && QFileInfo(script.fileName()).isExecutable(), "a stand-in mbnavedit in " + bin.toStdString());

  /* the stand-in first on PATH, this program's own MB_RENDERER, and the
     marker */
  const QByteArray path = qgetenv("PATH");
  const bool had_renderer = qEnvironmentVariableIsSet("MB_RENDERER");
  const QByteArray old_renderer = qgetenv("MB_RENDERER");
  const QByteArray stand_in_path = QFile::encodeName(bin) + ':' + path;
  qputenv("PATH", stand_in_path);
  qputenv("MB_RENDERER", "opengl");
  qputenv("MBGRDVIZ_QT_TEST_MARK", "kept");

  /* launch() starts what findTool() finds (in this program's directory,
     next to it, then on PATH): only the stand-in may be started */
  const QString found =
      mbgvq::Controller::findTool(QStringLiteral("mbnavedit"), QCoreApplication::applicationDirPath());
  const bool stand_in = written && !found.isEmpty() &&
                        QFileInfo(found).canonicalFilePath() == QFileInfo(script.fileName()).canonicalFilePath();
  check(stand_in, "launch() finds the stand-in, not an installed mbnavedit (" + found.toStdString() + ")");

  check(mbvq::renderer_for_tools().empty(), "before any choice there is no value for the tools");
  if (stand_in) {
    const std::string inherited = tool_renderer(controller, seen);
    check(inherited == "opengl kept",
          "without --renderer a started tool gets the environment as it is (MB_RENDERER, marker: " + inherited + ")");

    /* the null backend again, which this mode draws with: the choice after
       the QApplication sets no OpenGL attribute for it */
    char program[] = "mbgrdviz_qt_test";
    char option[] = "--renderer=null";
    char *option_argv[] = {program, option, nullptr};
    int option_argc = 2;
    mbvq::choose_backend(mbvq::take_renderer_option(&option_argc, option_argv));
    const std::string given = tool_renderer(controller, seen);
    check(mbvq::backend() == mbvq::Backend::Null && mbvq::renderer_for_tools() == "null" && given == "null kept",
          "after --renderer=null a started tool gets MB_RENDERER=null though this program's is opengl, and the rest "
          "of the environment as it is (MB_RENDERER, marker: " +
              given + ")");
  }

  qputenv("PATH", path);
  qunsetenv("MBGRDVIZ_QT_TEST_MARK");
  if (had_renderer)
    qputenv("MB_RENDERER", old_renderer);
  else
    qunsetenv("MB_RENDERER");
}
#endif

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const bool gl = argc > 1 && std::strcmp(argv[1], "--gl") == 0;
  const bool rhi = argc > 1 && std::strcmp(argv[1], "--rhi") == 0;
  /* the checks that need drawing, with either backend that draws */
  const bool draws = gl || rhi;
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
  /* the modes that draw end after 150 s even if they hang (their own waits
     add up to well under that) */
  if (draws) {
    start_watchdog(150, argv[1]);
    argc--;
    argv++;
  }
  const bool swath = argc == 7 && std::strcmp(argv[1], "--swath") == 0;
  if (!swath && argc != 2 && argc != 4 && argc != 5 && argc != 6) {
    std::fprintf(stderr, "usage: mbgrdviz_qt_test [--gl | --rhi] <directory> [<swath file> <format> | <grid> <site file> "
                         "<route file> [<risi script>]]\n"
                         "       mbgrdviz_qt_test --swath <mbcopy> <swath file> <format> <longitude> <latitude>\n");
    return 2;
  }
  if (swath)
    start_watchdog(100, argv[1]);
  const std::string dir = argv[1];

  mbvq::set_backend(gl ? mbvq::Backend::LegacyGL : rhi ? mbvq::Backend::Rhi : mbvq::Backend::Null);
  QApplication app(argc, argv);
  MbgrdvizWindow window;
  window.show();
  int error = MB_ERROR_NO_ERROR;
  mbgrdviz_verbose = 0;
  mbview_startup(0, nullptr, nullptr, &error);
  for (int i = 0; i < MBV_MAX_WINDOWS; i++)
    mbgrdviz_mbview_id[i] = false;
  do_mbgrdviz_sensitivity();

  if (swath) {
    check_swath(argv[2], argv[3], argv[4], std::atof(argv[5]), std::atof(argv[6]));
    std::printf("%d of %d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
  }

  /* before any grid: only Open Primary Grid */
  check(enabled(window, "Open Primary Grid") && !enabled(window, "Open Site") && !enabled(window, "Open Point") &&
            !enabled(window, "Save Site") && !enabled(window, "Save Route"),
        "menus before a grid is open");

  /* the built-in test grid, twice */
  do_mbgrdviz_openprimary(nullptr);
  do_mbgrdviz_openprimary(nullptr);
  check(mbgrdviz_mbview_id[0] && mbgrdviz_mbview_id[1] && mbvq::window(0) != nullptr && mbvq::window(1) != nullptr,
        "two test grid instances open");
  if (draws) {
    QElapsedTimer timer;
    timer.start();
    while ((mbvq_c_lastdrawrez(0) != MBVQ_REZ_FULL || mbvq_c_lastdrawrez(1) != MBVQ_REZ_FULL) && timer.elapsed() < 20000)
      spin(50);
    check(mbvq_c_lastdrawrez(0) == MBVQ_REZ_FULL && mbvq_c_lastdrawrez(1) == MBVQ_REZ_FULL,
          "test grids drawn at full resolution");
  }
  check(enabled(window, "Open Primary Grid") && enabled(window, "Open Site") && enabled(window, "Open Point") &&
            !enabled(window, "Save Site") && !enabled(window, "Save Route"),
        "menus with grids but no sites or routes");

  /* the messages while the program works, and those of reading navigation */
  mbvq_test::check_messages(
      [](const QString &text, bool on) {
        if (on)
          do_mbview_message_on(text.toLocal8Bit().data(), 0);
        else
          do_mbview_message_off(0);
      },
      check);
  if (argc == 4) {
    const int files = 40;
    QTemporaryDir copies;
    std::string list = mbvq_test::make_copies(copies, argv[2], argv[3], files);
    check(!list.empty(), "copies of the swath file");
    mbvq_test::DrawnMessages drawn;
    QElapsedTimer timer;
    timer.start();
    mbgrdviz_openfile(MBGRDVIZ_OPENNAV, 0, list.data());
    const qint64 ms = timer.elapsed();
    const QString last = QStringLiteral("copy039.mb") + QString::fromLatin1(argv[3]);
    check(mbvq_test::message_text().isEmpty() && mbvq_test::message_text(true).endsWith(last),
          "Open Navigation reads them to the last one and hides its message");
    check(drawn.texts.value(0) == QStringLiteral("Reading navigation data...") &&
              drawn.texts.value(1).startsWith(QStringLiteral("Reading navigation: copy000")) &&
              drawn.texts.size() <= 3 + ms / 100,
          "its " + std::to_string(files + 1) + " messages in " + std::to_string(ms) + " ms: " +
              std::to_string(drawn.texts.size()) + " drawn, with the first two");
  }

  /* two sites and a route inside the test grid (-1..1 degrees) */
  double lon[3] = {-0.5, 0.25, 0.5};
  double lat[3] = {-0.25, 0.5, 0.25};
  double topo[3] = {0.0, 0.0, 0.0};
  int color[3] = {MBV_COLOR_GREEN, MBV_COLOR_RED, MBV_COLOR_GREEN};
  int size[3] = {1, 2, 1};
  mb_path name[3] = {"Site A", "Site B", "Site C"};
  mbview_addsites(0, 0, 2, lon, lat, topo, color, size, name, &error);
  int waypoint[3] = {MBV_ROUTE_WAYPOINT_SIMPLE, MBV_ROUTE_WAYPOINT_SIMPLE, MBV_ROUTE_WAYPOINT_SIMPLE};
  mb_path routename = "Route A";
  int iroute = 0;
  mbview_addroute(0, 0, 3, lon, lat, waypoint, MBV_COLOR_BLUE, 1, 0, routename, &iroute, &error);
  do_mbgrdviz_sensitivity();
  check(enabled(window, "Save Site") && enabled(window, "Save Route"), "Save Site and Save Route after adding");

  int nsite = 0, nroute = 0;
  mbview_getsitecount(0, 0, &nsite, &error);
  mbview_getroutecount(0, 0, &nroute, &error);
  check(nsite == 2 && nroute == 1, "two sites and one route added");
  /* the route file first: clearing deletes the sites too */
  check(save_and_compare(MBGRDVIZ_SAVEROUTE, MBGRDVIZ_OPENROUTE, dir + "/test_route_0.rte", dir + "/test_route_1.rte"),
        "route file saved, cleared, read and saved again is identical");
  check(count_lines(body(dir + "/test_route_0.rte"), "> ## STARTROUTE", false) == 1, "route file holds one route");
  mbview_addsites(0, 0, 2, lon, lat, topo, color, size, name, &error);
  check(save_and_compare(MBGRDVIZ_SAVESITE, MBGRDVIZ_OPENSITE, dir + "/test_site_0.ste", dir + "/test_site_1.ste"),
        "site file saved, cleared, read and saved again is identical");
  check(count_lines(body(dir + "/test_site_0.ste"), " ", true) == 2, "site file holds two sites");

  /* the Motif reference files */
  if (argc >= 5) {
    do_mbgrdviz_openprimary(argv[2]);
    size_t instance = MBV_NO_WINDOW;
    for (size_t i = 0; i < MBV_MAX_WINDOWS && instance == MBV_NO_WINDOW; i++)
      if (i > 1 && mbgrdviz_mbview_id[i])
        instance = i;
    check(instance != MBV_NO_WINDOW, "grid opened");
    if (instance != MBV_NO_WINDOW) {
      clear_sites_routes();
      if (draws) {
        QElapsedTimer timer;
        timer.start();
        while (mbvq_c_lastdrawrez(instance) != MBVQ_REZ_FULL && timer.elapsed() < 20000)
          spin(50);
        check(mbvq_c_lastdrawrez(instance) == MBVQ_REZ_FULL, "grid drawn at full resolution");
      }
      std::string site = argv[3], route = argv[4];
      std::string site_out = dir + "/site_saved.ste", route_out = dir + "/route_saved.rte";
      mbgrdviz_openfile(MBGRDVIZ_OPENSITE, instance, site.data());
      mbgrdviz_openfile(MBGRDVIZ_OPENROUTE, instance, route.data());
      mbgrdviz_openfile(MBGRDVIZ_SAVESITE, instance, site_out.data());
      mbgrdviz_openfile(MBGRDVIZ_SAVEROUTE, instance, route_out.data());
      check(body(site_out) == body(site), "site file as the Motif mbgrdviz saved it");
      if (draws) {
        const std::string motif = waypoints(route);
        check(!motif.empty() && waypoints(route_out) == motif, "route waypoints at the positions of the Motif file");
        clear_sites_routes();
        std::string route_again = dir + "/route_saved_again.rte";
        mbgrdviz_openfile(MBGRDVIZ_OPENROUTE, instance, route_out.data());
        mbgrdviz_openfile(MBGRDVIZ_SAVEROUTE, instance, route_again.data());
        check(body(route_again) == body(route_out), "route saved, cleared, read and saved again is identical");

        /* every route export of the Motif File menu of the route list */
        const int exports[] = {MBGRDVIZ_SAVEROUTEREVERSED,     MBGRDVIZ_SAVERISISCRIPTHEADING,
                               MBGRDVIZ_SAVERISISCRIPTNOHEADING, MBGRDVIZ_SAVERISI2SCRIPTHEADING,
                               MBGRDVIZ_SAVERISI2SCRIPTNOHEADING, MBGRDVIZ_SAVEDEGDECMIN,
                               MBGRDVIZ_SAVELNW,               MBGRDVIZ_SAVEGREENSEAYML,
                               MBGRDVIZ_SAVETECDISLST,         MBGRDVIZ_SAVEKONGSBERGDP,
                               MBGRDVIZ_SAVESISASCIIPLAN1,     MBGRDVIZ_SAVESISASCIIPLAN2};
        int written = 0;
        for (int mode : exports) {
          std::string out = dir + "/route_export_" + std::to_string(mode);
          mbgrdviz_openfile(static_cast<size_t>(mode), instance, out.data());
          std::ifstream in(out);
          if (in.peek() != std::ifstream::traits_type::eof())
            written++;
        }
        check(written == 12, "all 12 route exports written (" + std::to_string(written) + ")");

        /* the RISI script without heading, as the Motif mbgrdviz saved it from
           the picked route: equal apart from the version, the date and the
           number of route points (a route read from a file is densified again).
           The route file stores longitude and latitude with 6 decimals (0.11 m),
           so the north and east offsets of the POS lines agree within 0.15 m */
        if (argc == 6) {
          const auto lines = [](const std::string &path) {
            std::ifstream in(path);
            std::vector<std::string> out;
            std::string line;
            while (std::getline(in, line))
              if (!names_run(line) && line.rfind("## ROUTEPOINTS", 0) != 0)
                out.push_back(line);
            return out;
          };
          const std::vector<std::string> mine =
              lines(dir + "/route_export_" + std::to_string(MBGRDVIZ_SAVERISISCRIPTNOHEADING));
          const std::vector<std::string> motif = lines(argv[5]);
          bool same = !mine.empty() && mine.size() == motif.size();
          double largest = 0.0;
          for (size_t i = 0; same && i < mine.size(); i++) {
            if (mine[i] == motif[i])
              continue;
            double a[5], b[5];
            same = mine[i].rfind("POS,", 0) == 0 && motif[i].rfind("POS,", 0) == 0 &&
                   std::sscanf(mine[i].c_str(), "POS, %lf, %lf, %lf, %lf, %lf", &a[0], &a[1], &a[2], &a[3], &a[4]) == 5 &&
                   std::sscanf(motif[i].c_str(), "POS, %lf, %lf, %lf, %lf, %lf", &b[0], &b[1], &b[2], &b[3], &b[4]) == 5 &&
                   a[2] == b[2] && a[3] == b[3] && a[4] == b[4];
            for (int k = 0; same && k < 2; k++)
              largest = std::max(largest, std::fabs(a[k] - b[k]));
          }
          char text[64];
          std::snprintf(text, sizeof(text), "%.3f", largest);
          check(same && largest < 0.15,
                std::string("RISI script as the Motif mbgrdviz saved it (POS offsets within ") + text + " m)");
        }

        /* a survey from an area picked across the middle of the view */
        struct mbview_struct *data = nullptr;
        mbview_getdataptr(0, instance, &data, &error);
        const int x0 = data->width * 2 / 5, x1 = data->width * 3 / 5, y = data->height / 2;
        mbview_area(instance, MBV_AREALENGTH_DOWN, x0, y);
        mbview_area(instance, MBV_AREALENGTH_MOVE, x1, y);
        mbview_area(instance, MBV_AREALENGTH_UP, x1, y);
        check(data->area_type == MBV_AREA_QUAD, "area picked");
        clear_sites_routes();
        do_mbgrdviz_make_survey(nullptr, reinterpret_cast<XtPointer>(instance), nullptr);
        SurveyDialog *dialog = SurveyDialog::instance(nullptr);
        check(dialog->isVisible(), "survey dialog shown");
        QLabel *info = nullptr;
        for (QLabel *label : dialog->findChildren<QLabel *>())
          if (label->text().startsWith(QStringLiteral("Current Area")))
            info = label;
        check(info != nullptr && info->text().contains(QStringLiteral("Length:")), "survey dialog shows the area");
        struct mbgrdviz_qt_survey survey;
        mbgrdviz_qt_survey_get(&survey);
        survey.linespacing = 500;
        survey.crosslines = 1;
        snprintf(survey.name, sizeof(survey.name), "Test survey");
        mbgrdviz_qt_survey_set(&survey);
        mbgrdviz_qt_survey_generate();
        int nsurvey = 0;
        mbview_getroutecount(0, instance, &nsurvey, &error);
        check(nsurvey == 1 && mbgrdviz_working_route == 0, "Generate Route made one route");
        check(info != nullptr && info->text().contains(QStringLiteral("Test survey")), "survey dialog shows the new route");
        std::string survey_out = dir + "/survey_saved.rte";
        mbgrdviz_openfile(MBGRDVIZ_SAVEROUTE, instance, survey_out.data());
        const std::string survey_text = body(survey_out);
        int waypoints_saved = 0;
        {
          std::istringstream in(survey_text);
          std::string line;
          while (std::getline(in, line))
            if (line.size() > 21 && line.compare(line.size() - 21, 21, "## WAYPOINT STARTLINE") == 0)
              waypoints_saved++;
        }
        check(survey_text.find("> ## STARTROUTE") != std::string::npos &&
                  survey_text.find("Test survey") != std::string::npos && waypoints_saved > 0,
              "survey route saved with its name and " + std::to_string(waypoints_saved) + " line waypoints");
        QPushButton *dismiss = nullptr;
        for (QPushButton *button : dialog->findChildren<QPushButton *>())
          if (button->text() == QStringLiteral("Dismiss"))
            dismiss = button;
        if (dismiss != nullptr)
          dismiss->click();
        check(!dialog->isVisible() && mbgrdviz_working_route == -1, "Dismiss closes the dialog and ends the route");

        /* a region opened as a new view */
        mbview_region(instance, MBV_REGION_DOWN, x0, data->height * 2 / 5);
        mbview_region(instance, MBV_REGION_MOVE, x1, data->height * 3 / 5);
        mbview_region(instance, MBV_REGION_UP, x1, data->height * 3 / 5);
        check(data->region_type == MBV_REGION_QUAD, "region picked");
        int before = 0, after = 0;
        for (int i = 0; i < MBV_MAX_WINDOWS; i++)
          before += mbgrdviz_mbview_id[i] ? 1 : 0;
        do_mbgrdviz_open_region(nullptr, reinterpret_cast<XtPointer>(instance), nullptr);
        for (int i = 0; i < MBV_MAX_WINDOWS; i++)
          after += mbgrdviz_mbview_id[i] ? 1 : 0;
        check(after == before + 1, "Open Region as New View opens a new instance");
      }
    }
  }

  /* the tools that the Action menu starts: the Qt versions of mbedit,
     mbeditviz and mbvelocitytool, found beside mbgrdviz-qt in the CMake build
     tree */
  const QString program_dir = QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/mbgrdviz-qt");
  const auto tool_is = [&](const char *tool, const char *expected) {
    const QString found = mbgvq::Controller::findTool(QString::fromLatin1(tool), program_dir);
    return QFileInfo(found).completeBaseName() == QString::fromLatin1(expected);
  };
  check(tool_is("mbedit", "mbedit-qt"), "Open mbedit starts mbedit-qt");
  check(tool_is("mbvelocitytool", "mbvelocitytool-qt"), "Open mbvelocitytool starts mbvelocitytool-qt");
  check(tool_is("mbeditviz", "mbeditviz-qt"), "Open mbeditviz starts mbeditviz-qt");
  check(mbgvq::Controller::findTool(QStringLiteral("mbgrdviz_no_such_tool"), program_dir).isEmpty(),
        "a missing tool is not found");
#ifndef _WIN32
  /* the environment of a started tool (the stand-in is a shell script: not on
     Windows); only without drawing, whose null backend it chooses again */
  if (!draws)
    check_launch(window.controller(), dir);
#endif

  /* Quit closes all instances */
  window.close();
  bool none = true;
  for (int i = 0; i < MBV_MAX_WINDOWS; i++)
    none = none && !mbgrdviz_mbview_id[i];
  check(none, "Quit closes every instance");

  std::printf("%d of %d checks passed\n", checks - failures, checks);
  return failures == 0 ? 0 : 1;
}
