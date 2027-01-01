/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_qt_footprint_test.cc  12/25/2026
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
 * Footprint gridding in mbeditviz-qt with a real multibeam file that is read
 * through its .fbt file (null backend, no drawing):
 *   mbeditviz_qt_footprint_test MBINFO MBCOPY FILE FORMAT XTRACK LTRACK
 *                        for ctest: with a copy of FILE in a temporary
 *                        directory, whose .inf and .fbt files the programs
 *                        MBINFO and MBCOPY make; XTRACK and LTRACK are the
 *                        beam widths of its sonar in degrees
 * mbeditviz has to know the type of the sonar and these beam widths. Then the grid
 * is made with five cell sizes, and its weights, depths and standard deviations have to
 * be those worked out cell by cell from the footprints, also after every third sounding
 * is flagged. With three of them all soundings are flagged,
 * which has to leave an empty grid. A sounding of a file with impossible beam widths has to be
 * gridded as if they were unknown, the altitude of the ping must not matter, and a
 * sounding of a beam with a nearly endless footprint has to be gridded without
 * footprint. Then each sounding is unflagged and flagged again alone. Its
 * weights in the cells are the parts of its footprint inside them: on average their
 * center has to be at the sounding, and they have to add up to about 1 with large
 * cells and to no less than 1 - 1/e with small ones, the part inside the 1/e
 * distance of the footprint, which the method always uses. At last another
 * algorithm is chosen for the next grid, which must not matter for flagging in
 * this one. No cell, also not one many times as large as the footprints, may have so
 * small a weight that it would count as empty as soon as a sounding is flagged.
 */

#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "mbeditviz_qt_bridge.h"
#include "mbeditviz_qt_controller.h"
#include "mbeditviz_qt_window.h"
#include "mbvq.h"
#include "mbvq_backend.h"

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mbv_xtypes.h"
#include "mbview.h"
#include "mbeditviz.h"
}

namespace {

int failures = 0;

void check(bool ok, const std::string &what) {
  std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
    failures++;
}

void spin(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

/* a stuck run ends itself */
void start_watchdog(int seconds) {
  std::thread([seconds] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::printf("FAIL: no end after %d s\n", seconds);
    std::fflush(stdout);
    std::_Exit(4);
  }).detach();
}

bool run(const char *program, const QStringList &arguments) {
  QProcess process;
  process.setProcessChannelMode(QProcess::MergedChannels);
  process.start(QString::fromLocal8Bit(program), arguments);
  if (process.waitForFinished(30000) && process.exitCode() == 0)
    return true;
  std::printf("%s\n", process.readAll().constData());
  return false;
}

/* a copy of the file with its .inf and .fbt files and a datalist of it; the name
   of the datalist, empty if something fails */
std::string copy_with_fbt(const QTemporaryDir &directory, char **argv) {
  const QString format = QString::fromLocal8Bit(argv[4]), copy = directory.filePath(QStringLiteral("copy.mb") + format),
                fbt = copy + QStringLiteral(".fbt");
  if (!directory.isValid() || !QFile::copy(QString::fromLocal8Bit(argv[3]), copy) ||
      !run(argv[1], {QStringLiteral("-F") + format, QStringLiteral("-I") + copy, QStringLiteral("-G"), QStringLiteral("-N"),
                     QStringLiteral("-O")}) ||
      !run(argv[2], {QStringLiteral("-F") + format + QStringLiteral("/71"), QStringLiteral("-I") + copy, QStringLiteral("-D"),
                     QStringLiteral("-O") + fbt}) ||
      !QFile::exists(copy + QStringLiteral(".inf")) || !QFile::exists(fbt))
    return std::string();
  QFile list(directory.filePath(QStringLiteral("copy.mb-1")));
  if (!list.open(QIODevice::WriteOnly))
    return std::string();
  list.write("copy.mb" + QByteArray(argv[4]) + " " + QByteArray(argv[4]) + "\n");
  list.close();
  return list.fileName().toLocal8Bit().toStdString();
}

/* what is in the grid: the sum of the weights, their center (in cells), and the
   number of cells with a depth and the smallest weight of one */
struct Cells {
  double weight = 0.0, column = 0.0, row = 0.0, smallest = std::numeric_limits<double>::infinity();
  size_t filled = 0;
};

Cells cells_of_grid() {
  Cells cells;
  for (int i = 0; i < mbev_grid.n_columns; i++)
    for (int j = 0; j < mbev_grid.n_rows; j++) {
      const size_t k = static_cast<size_t>(i) * static_cast<size_t>(mbev_grid.n_rows) + static_cast<size_t>(j);
      cells.weight += mbev_grid.wgt[k];
      cells.column += mbev_grid.wgt[k] * i;
      cells.row += mbev_grid.wgt[k] * j;
      if (mbev_grid.val[k] != mbev_grid.nodatavalue) {
        cells.smallest = std::min<double>(cells.smallest, mbev_grid.wgt[k]);
        cells.filled++;
      }
    }
  if (cells.weight > 0.0) {
    cells.column /= cells.weight;
    cells.row /= cells.weight;
  }
  return cells;
}

/* flags or unflags soundings as the 3D soundings window does */
struct Sounding {
  int ping, beam;
};

void edit(const Sounding &sounding, bool flagged) {
  mbeditviz_mb3dsoundings_edit(0, sounding.ping, sounding.beam,
                               static_cast<char>(flagged ? MB_FLAG_FLAG | MB_FLAG_MANUAL : MB_FLAG_NONE),
                               MB3DSDG_EDIT_FLUSH);
}

/* the part of a footprint inside its 1/e distance, and the smallest part of it in
   a cell for which the method uses the cell in any case */
constexpr double kInsidePart = 0.632;
constexpr double kUsedPart = 0.05;

/* the grid of the soundings worked out cell by cell: the weight of a sounding in a cell
   is the part of its footprint inside the cell, and it counts if it is large or if a
   corner of the cell is inside the 1/e distance of the footprint. mbeditviz looks for
   these cells up to one beyond the box around the footprint, and leaves out soundings
   outside the grid */
void check_weights(const std::vector<Sounding> &soundings, const std::string &what) {
  const struct mbev_file_struct &file = mbev_files[0];
  const size_t n = static_cast<size_t>(mbev_grid.n_columns) * static_cast<size_t>(mbev_grid.n_rows);
  std::vector<double> weights(n, 0.0), sums(n, 0.0), squares(n, 0.0), counts(n, 0.0);
  const double dx = 0.5 * mbev_grid.dx, dy = 0.5 * mbev_grid.dy;
  int most_rows = 0;
  for (const Sounding &sounding : soundings) {
    const struct mbev_ping_struct &ping = file.pings[sounding.ping];
    const double depth = ping.bathcorr[sounding.beam], altitude = depth - ping.sensordepth;
    const double x = ping.bathx[sounding.beam] - mbev_grid.boundsutm[0], y = ping.bathy[sounding.beam] - mbev_grid.boundsutm[2];
    const double east = ping.bathx[sounding.beam] - ping.navlonx, north = ping.bathy[sounding.beam] - ping.navlaty;
    const double lateral = std::hypot(east, north), ux = east / lateral, uy = north / lateral;
    /* half of the footprint in the direction of the beam and across it */
    const double a = altitude * std::tan(std::atan2(lateral, altitude) + 0.5 * DTR * file.beamwidth_xtrack) - lateral;
    const double b = std::hypot(lateral, altitude) * std::tan(0.5 * DTR * file.beamwidth_ltrack);
    const int column = static_cast<int>(x / mbev_grid.dx + 0.5), row = static_cast<int>(y / mbev_grid.dy + 0.5);
    const int columns = static_cast<int>(std::hypot(a * ux, b * uy) / mbev_grid.dx) + 1;
    const int rows = static_cast<int>(std::hypot(a * uy, b * ux) / mbev_grid.dy) + 1;
    if (column >= mbev_grid.n_columns || row >= mbev_grid.n_rows)
      continue;
    most_rows = std::max(most_rows, 2 * rows + 1);
    for (int i = std::max(column - columns, 0); i <= std::min(column + columns, mbev_grid.n_columns - 1); i++)
      for (int j = std::max(row - rows, 0); j <= std::min(row + rows, mbev_grid.n_rows - 1); j++) {
        const double cx = i * mbev_grid.dx - x, cy = j * mbev_grid.dy - y, along = cx * ux + cy * uy, across = cy * ux - cx * uy;
        bool inside = false;
        for (const double ex : {cx - dx, cx + dx})
          for (const double ny : {cy - dy, cy + dy})
            inside = inside || std::hypot((ex * ux + ny * uy) / a, (ny * ux - ex * uy) / b) <= 1.0;
        const double weight = 0.25 * (std::erf((along + dx) / a) - std::erf((along - dx) / a)) *
                              (std::erf((across + dy) / b) - std::erf((across - dy) / b));
        if (inside || weight > kUsedPart) {
          const size_t k = static_cast<size_t>(i) * static_cast<size_t>(mbev_grid.n_rows) + static_cast<size_t>(j);
          weights[k] += std::max(weight, MBEV_FOOT_WEIGHT_MIN);
          sums[k] -= std::max(weight, MBEV_FOOT_WEIGHT_MIN) * depth;
          squares[k] += std::max(weight, MBEV_FOOT_WEIGHT_MIN) * depth * depth;
          counts[k] += 1.0;
        }
      }
  }
  double worst_weight = 0.0, worst_depth = 0.0, worst_deviation = 0.0;
  size_t different = 0;
  for (size_t k = 0; k < n; k++)
    if ((weights[k] > 0.0) != (mbev_grid.wgt[k] > 0.0))
      different++;
    else if (weights[k] > 0.0) {
      worst_weight = std::max(worst_weight, std::fabs(mbev_grid.wgt[k] - weights[k]) / counts[k]);
      const double depth = sums[k] / weights[k], deviation = std::sqrt(std::fabs(squares[k] / weights[k] - depth * depth));
      worst_depth = std::max(worst_depth, std::fabs(mbev_grid.sum[k] / mbev_grid.wgt[k] - depth));
      worst_deviation = std::max(worst_deviation, std::fabs(mbev_grid.sgm[k] - deviation));
    }
  char text[256];
  std::snprintf(text, sizeof(text),
                "cells of %.1f m, %s: footprints in up to %d rows fill %zu cells otherwise, the weights differ by %.1e, the depths by "
                "%.1e m and the standard deviations by %.1e m",
                mbev_grid.dx, what.c_str(), most_rows, different, worst_weight, worst_depth, worst_deviation);
  /* mbeditviz approximates the error function */
  check(different == 0 && worst_weight < 5.0e-8 && worst_depth < 0.001 && worst_deviation < 0.01, text);
}

/* chooses an algorithm in the grid parameters window, without Apply */
void choose(int algorithm) {
  struct mbeditviz_qt_grid grid;
  mbeditviz_qt_grid_get(&grid);
  grid.algorithm = algorithm;
  mbeditviz_qt_grid_set(&grid);
}

/* the grid as it was applied, then empty, then with one sounding after the other,
   then with all of them again, then empty with another algorithm chosen */
void check_grid(const std::vector<Sounding> &soundings) {
  const size_t n = static_cast<size_t>(mbev_grid.n_columns) * static_cast<size_t>(mbev_grid.n_rows);
  const std::vector<float> applied(mbev_grid.val, mbev_grid.val + n);
  const Cells all = cells_of_grid();
  char cell[64], text[256];
  std::snprintf(cell, sizeof(cell), "cells of %.1f m: ", mbev_grid.dx);
  const double count = static_cast<double>(soundings.size());
  std::snprintf(text, sizeof(text), "%sthe weights of all soundings add up to %.0f %% of their number in %zu cells", cell,
                100.0 * all.weight / count, all.filled);
  check(all.weight > kInsidePart * count && all.weight < 1.05 * count, text);

  for (const Sounding &sounding : soundings)
    edit(sounding, true);
  const Cells none = cells_of_grid();
  std::snprintf(text, sizeof(text), "%sall soundings flagged leave %zu cells with a depth and a weight of %g", cell, none.filled,
                none.weight);
  check(none.filled == 0 && none.weight == 0.0, text);

  /* the outermost sounding of the last ping with wrong beam widths, with a wrong
     altitude of the ping, and as that of a beam that reaches more than 85 degrees
     from the vertical */
  const Sounding &last = soundings.back();
  struct mbev_file_struct &file = mbev_files[0];
  struct mbev_ping_struct &last_ping = file.pings[last.ping];
  const auto last_alone = [&](double beamwidth, double sensordepth, double altitude) {
    const double kept[] = {file.beamwidth_xtrack, file.beamwidth_ltrack, last_ping.sensordepth, last_ping.altitude};
    file.beamwidth_xtrack = file.beamwidth_ltrack = beamwidth;
    last_ping.sensordepth = sensordepth;
    last_ping.altitude = altitude;
    edit(last, false);
    const Cells cells = cells_of_grid();
    edit(last, true);
    file.beamwidth_xtrack = kept[0];
    file.beamwidth_ltrack = kept[1];
    last_ping.sensordepth = kept[2];
    last_ping.altitude = kept[3];
    return cells;
  };
  const Cells unknown = last_alone(0.0, last_ping.sensordepth, last_ping.altitude);
  const Cells wide = last_alone(17.6, last_ping.sensordepth, last_ping.altitude);
  std::snprintf(text, sizeof(text), "%sa sounding fills %zu cells if the beam widths are unknown, %zu if they are 17.6 degrees",
                cell, unknown.filled, wide.filled);
  check(unknown.filled > 0 && wide.filled == unknown.filled && wide.weight == unknown.weight, text);
  const Cells high = last_alone(0.0, last_ping.sensordepth, 10.0 * last_ping.altitude);
  std::snprintf(text, sizeof(text), "%s%zu cells if the altitude of the ping is ten times too large", cell, high.filled);
  check(high.filled == unknown.filled && high.weight == unknown.weight, text);
  const double lateral = std::hypot(last_ping.bathx[last.beam] - last_ping.navlonx, last_ping.bathy[last.beam] - last_ping.navlaty);
  const Cells flat = last_alone(2.0, last_ping.bathcorr[last.beam] - lateral / std::tan(DTR * 84.5), last_ping.altitude);
  std::snprintf(text, sizeof(text), "%sthat of a beam at 83.5 to 85.5 degrees has a weight of %g in %zu cell", cell, flat.weight,
                flat.filled);
  check(flat.filled == 1 && flat.weight == 1.0, text);

  double east = 0.0, north = 0.0, least = 1.0;
  size_t missing = 0, left = 0;
  for (const Sounding &sounding : soundings) {
    const struct mbev_ping_struct &ping = mbev_files[0].pings[sounding.ping];
    edit(sounding, false);
    const Cells one = cells_of_grid();
    edit(sounding, true);
    left += cells_of_grid().filled;
    if (one.weight > 0.0) {
      east += one.column - (ping.bathx[sounding.beam] - mbev_grid.boundsutm[0]) / mbev_grid.dx;
      north += one.row - (ping.bathy[sounding.beam] - mbev_grid.boundsutm[2]) / mbev_grid.dy;
    }
    else
      missing++;
    least = std::min(least, one.weight);
  }
  east /= count;
  north /= count;
  std::snprintf(text, sizeof(text), "%salone each sounding has a weight of at least %.2f, %zu are missing in the grid", cell, least,
                missing);
  check(missing == 0 && least > kUsedPart, text);
  std::snprintf(text, sizeof(text), "%sthey are %+.3f cells east and %+.3f cells north of their positions on average", cell, east,
                north);
  check(std::fabs(east) < 0.05 && std::fabs(north) < 0.05, text);

  for (const Sounding &sounding : soundings)
    edit(sounding, false);
  size_t different = 0;
  for (size_t k = 0; k < n; k++)
    if (std::fabs(mbev_grid.val[k] - applied[k]) > 0.001)
      different++;
  std::snprintf(text, sizeof(text), "%s%zu cells left by flagging, %zu cells different with all soundings unflagged again", cell,
                left, different);
  check(left == 0 && different == 0, text);

  choose(MBEV_GRID_ALGORITHM_SIMPLEMEAN);
  for (const Sounding &sounding : soundings)
    edit(sounding, true);
  const Cells other = cells_of_grid();
  choose(MBEV_GRID_ALGORITHM_FOOTPRINT);
  for (const Sounding &sounding : soundings)
    edit(sounding, false);
  std::snprintf(text, sizeof(text), "%sall flagged leave %zu cells and a weight of %g also if another algorithm is chosen",
                cell, other.filled, other.weight);
  check(other.filled == 0 && other.weight == 0.0, text);
}

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc != 7) {
    std::fprintf(stderr, "usage: mbeditviz_qt_footprint_test mbinfo mbcopy file format xtrack ltrack\n");
    return 2;
  }
  start_watchdog(50);
  mbvq::set_backend(mbvq::Backend::Null);
  int qt_argc = 1;
  QApplication app(qt_argc, argv);

  QTemporaryDir directory;
  std::string datalist = copy_with_fbt(directory, argv);
  check(!datalist.empty(), "a copy of the swath file with its .inf and .fbt files");
  if (datalist.empty())
    return 1;

  /* load the file in Browse mode: no edit is saved */
  MbeditvizWindow window;
  window.show();
  char program[] = "mbeditviz-qt", opt_i[] = "-I";
  char *args[] = {program, opt_i, datalist.data(), nullptr};
  window.controller()->init(3, args);
  spin(100);
  window.controller()->setEditMode(false);
  mbeditviz_qt_view_all();
  spin(100);
  check(mbev_num_files_loaded == 1, "the file is loaded");
  if (mbev_num_files_loaded != 1)
    return 1;
  const struct mbev_file_struct &file = mbev_files[0];
  char text[128];
  std::snprintf(text, sizeof(text), "topography type %d (multibeam: %d), beam widths %.2f by %.2f degrees", file.topo_type,
                MB_TOPOGRAPHY_TYPE_MULTIBEAM, file.beamwidth_xtrack, file.beamwidth_ltrack);
  check(file.topo_type == MB_TOPOGRAPHY_TYPE_MULTIBEAM && std::fabs(file.beamwidth_xtrack - std::atof(argv[5])) < 0.01 &&
            std::fabs(file.beamwidth_ltrack - std::atof(argv[6])) < 0.01,
        text);
  std::vector<Sounding> soundings;
  for (int iping = 0; iping < file.num_pings; iping++)
    for (int ibeam = 0; ibeam < file.pings[iping].beams_bath; ibeam++)
      if (mb_beam_ok(file.pings[iping].beamflag[ibeam]))
        soundings.push_back({iping, ibeam});
  check(soundings.size() > 100, std::to_string(soundings.size()) + " soundings in " + std::to_string(file.num_pings) + " pings");

  /* the suggested cell size, a quarter of it and four times it, much smaller cells, so
     that footprints reach more rows than mbeditviz works out at once, and much larger
     ones, one of which has only soundings close to a corner */
  struct mbeditviz_qt_grid grid;
  mbeditviz_qt_grid_get(&grid);
  check(grid.algorithm == MBEV_GRID_ALGORITHM_FOOTPRINT, "footprint gridding is the default");
  const int suggested = grid.cellsize;
  for (const int cellsize : {suggested, suggested / 4, 4 * suggested, suggested / 10, 163 * (suggested / 10)}) {
    if (cellsize != suggested)
      mbeditviz_qt_regrid();
    grid.cellsize = cellsize;
    mbeditviz_qt_grid_set(&grid);
    mbeditviz_qt_grid_apply();
    spin(100);
    check(mbev_grid.status == MBEV_GRID_VIEWED, "a grid of " + std::to_string(mbev_grid.n_columns) + " by " +
                                                    std::to_string(mbev_grid.n_rows) + " cells");
    if (mbev_grid.status != MBEV_GRID_VIEWED)
      continue;
    const double smallest = cells_of_grid().smallest;
    std::snprintf(text, sizeof(text), "cells of %.1f m: the smallest weight of a cell with a depth is %.2g", mbev_grid.dx, smallest);
    check(smallest >= MBEV_FOOT_WEIGHT_MIN, text);
    check_weights(soundings, "all soundings");
    std::vector<Sounding> flagged, good;
    for (size_t k = 0; k < soundings.size(); k++)
      (k % 3 == 0 ? flagged : good).push_back(soundings[k]);
    for (const Sounding &sounding : flagged)
      edit(sounding, true);
    check_weights(good, "every third flagged");
    for (const Sounding &sounding : flagged)
      edit(sounding, false);
    if (cellsize >= suggested / 4 && cellsize <= 4 * suggested)
      check_grid(soundings);
  }

  window.close();
  spin(100);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
