/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_qt_cells_test.cc  1/1/2027
 *
 *    Copyright (c) 2027 by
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
 * The depth and the standard deviation of each cell of the grid of mbeditviz-qt, with
 * the simple mean and with shoal bias, compared with the good soundings in the cell
 * (null backend, no drawing):
 *   mbeditviz_qt_cells_test FILE FORMAT
 *                        for ctest: with three copies of FILE and its .inf file,
 *                        made in a temporary directory
 * One copy is made a little deeper and one a little shoaler, as if the seafloor had
 * been surveyed three times, so that the next shoalest sounding of a cell is often in
 * another file. A new grid has to be right, and so has the grid after edits: with the
 * shoalest soundings of the cells flagged, with some flagged and others unflagged
 * together, with no good sounding left in a cell, and with all unflagged again. The
 * edits are made as in the Motif mbeditviz and as in mbeditviz-qt. The map has to show
 * the depths of the grid. At last a grid with too many cells has to be refused, which
 * must leave nothing of it in memory, and the next grid has to be right again.
 */

#include <QApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "mbeditviz_qt_bridge.h"
#include "mbeditviz_qt_controller.h"
#include "mbeditviz_qt_window.h"
#include "mbview_qt_test_messages.h"
#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"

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

struct Sounding {
  int file, ping, beam;
  double topo;
};
using Cell = std::vector<Sounding>;

/* the good soundings in each cell of the grid, the shoalest first */
std::vector<Cell> cells_of_grid() {
  std::vector<Cell> cells(static_cast<size_t>(mbev_grid.n_columns) * static_cast<size_t>(mbev_grid.n_rows));
  for (int ifile = 0; ifile < mbev_num_files; ifile++)
    for (int iping = 0; iping < mbev_files[ifile].num_pings; iping++) {
      const struct mbev_ping_struct &ping = mbev_files[ifile].pings[iping];
      for (int ibeam = 0; ibeam < ping.beams_bath; ibeam++) {
        const int i = static_cast<int>((ping.bathx[ibeam] - mbev_grid.boundsutm[0]) / mbev_grid.dx + 0.5);
        const int j = static_cast<int>((ping.bathy[ibeam] - mbev_grid.boundsutm[2]) / mbev_grid.dy + 0.5);
        if (mb_beam_ok(ping.beamflag[ibeam]) && i >= 0 && i < mbev_grid.n_columns && j >= 0 && j < mbev_grid.n_rows)
          cells[static_cast<size_t>(i) * static_cast<size_t>(mbev_grid.n_rows) + static_cast<size_t>(j)].push_back(
              {ifile, iping, ibeam, -ping.bathcorr[ibeam]});
      }
    }
  for (Cell &cell : cells)
    std::stable_sort(cell.begin(), cell.end(), [](const Sounding &a, const Sounding &b) { return a.topo > b.topo; });
  return cells;
}

/* the depth of a cell with good soundings, and their standard deviation */
double depth_of(const Cell &cell, double *deviation) {
  double mean = 0.0, variance = 0.0;
  for (const Sounding &sounding : cell)
    mean += sounding.topo / static_cast<double>(cell.size());
  for (const Sounding &sounding : cell)
    variance += (sounding.topo - mean) * (sounding.topo - mean) / static_cast<double>(cell.size());
  *deviation = std::sqrt(variance);
  return mbev_grid.algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS ? cell.front().topo : mean;
}

/* compares the grid with the soundings, and the map with the grid: its depths, and for
   a new grid also its overlay with the standard deviations. In meters the grid, which
   is made of floats, has steps of 0.0002 at these depths */
void check_cells(const std::string &when, bool new_grid = false) {
  constexpr double kTolerance = 0.002;
  const std::vector<Cell> cells = cells_of_grid();
  struct mbview_struct *map = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, 0, &map, &error);
  size_t filled = 0, wrong = 0, stale = 0;
  double worst_depth = 0.0, worst_deviation = 0.0;
  for (size_t k = 0; k < cells.size(); k++) {
    const double depth = mbev_grid.val[k], deviation = mbev_grid.sgm[k];
    stale += map->primary_data[k] != mbev_grid.val[k] || (new_grid && map->secondary_data[k] != mbev_grid.sgm[k]) ? 1 : 0;
    if (cells[k].empty()) {
      wrong += depth != mbev_grid.nodatavalue || deviation != mbev_grid.nodatavalue ? 1 : 0;
      continue;
    }
    double right_deviation = 0.0;
    const double right_depth = depth_of(cells[k], &right_deviation);
    worst_depth = std::max(worst_depth, std::fabs(depth - right_depth));
    worst_deviation = std::max(worst_deviation, std::fabs(deviation - right_deviation));
    wrong += std::fabs(depth - right_depth) > kTolerance || std::fabs(deviation - right_deviation) > kTolerance ? 1 : 0;
    filled++;
  }
  char text[256];
  std::snprintf(text, sizeof(text),
                "%s: %zu cells with soundings, %zu cells wrong (depths by up to %.4f m, standard deviations %.4f m), %zu of the map",
                when.c_str(), filled, wrong, worst_depth, worst_deviation, stale);
  check(filled > 0 && wrong == 0 && stale == 0, text);
}

/* flags or unflags a sounding as the 3D soundings window does */
void edit(const Sounding &sounding, bool flagged) {
  mbeditviz_mb3dsoundings_edit(sounding.file, sounding.ping, sounding.beam,
                               static_cast<char>(flagged ? MB_FLAG_FLAG | MB_FLAG_MANUAL : MB_FLAG_NONE),
                               MB3DSDG_EDIT_NOFLUSH);
}

void end_of_edit() { mbeditviz_mb3dsoundings_edit(0, 0, 0, MB_FLAG_NULL, MB3DSDG_EDIT_FLUSHPREVIOUS); }

/* edits of the grid, which leave all soundings as they were */
void check_edits(const std::string &name) {
  const std::vector<Cell> cells = cells_of_grid();
  for (const Cell &cell : cells)
    if (cell.size() > 1)
      edit(cell[0], true);
  end_of_edit();
  check_cells(name + "the shoalest sounding of each cell flagged");

  /* in every second cell the shoalest is good again, in the others the next one is flagged too */
  for (size_t k = 0; k < cells.size(); k++)
    if (cells[k].size() > 1)
      edit(cells[k][k % 2], k % 2 == 1);
  end_of_edit();
  check_cells(name + "some flagged and others unflagged together");

  for (size_t k = 0; k < cells.size(); k += 3)
    for (const Sounding &sounding : cells[k])
      edit(sounding, true);
  end_of_edit();
  check_cells(name + "no good sounding left in every third cell");

  for (const Cell &cell : cells)
    for (const Sounding &sounding : cell)
      edit(sounding, false);
  end_of_edit();
  check_cells(name + "all unflagged again");

  /* the soundings of the fullest cell one by one, each of them an edit */
  const Cell &fullest = *std::max_element(cells.begin(), cells.end(),
                                          [](const Cell &a, const Cell &b) { return a.size() < b.size(); });
  for (const bool flagged : {true, false})
    for (size_t n = 0; n < fullest.size(); n++) {
      edit(fullest[n], flagged);
      end_of_edit();
      check_cells(name + "sounding " + std::to_string(n + 1) + " of a cell with " + std::to_string(fullest.size()) +
                  (flagged ? " flagged" : " unflagged"));
    }
}

/* a new grid, as with Update Grid, these settings in the Grid Parameters window and Apply */
bool new_grid(const struct mbeditviz_qt_grid &grid) {
  mbeditviz_qt_regrid();
  mbeditviz_qt_grid_set(&grid);
  mbeditviz_qt_grid_apply();
  spin(100);
  return mbev_grid.status == MBEV_GRID_VIEWED;
}

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc != 3) {
    std::fprintf(stderr, "usage: mbeditviz_qt_cells_test file format\n");
    return 2;
  }
  start_watchdog(50);
  mbvq::set_backend(mbvq::Backend::Null);
  int qt_argc = 1;
  QApplication app(qt_argc, argv);

  QTemporaryDir directory;
  std::string datalist = mbvq_test::make_copies(directory, argv[1], argv[2], 3);
  check(!datalist.empty(), "three copies of the swath file with their .inf files");
  if (datalist.empty())
    return 1;

  /* load the files in Browse mode: no edit is saved */
  MbeditvizWindow window;
  window.show();
  char program[] = "mbeditviz-qt", opt_i[] = "-I";
  char *args[] = {program, opt_i, datalist.data(), nullptr};
  window.controller()->init(3, args);
  spin(100);
  window.controller()->setEditMode(false);
  mbeditviz_qt_view_all();
  spin(100);
  check(mbev_num_files_loaded == 3, "the files are loaded");
  if (mbev_num_files_loaded != 3)
    return 1;
  const double deeper[] = {0.0, 1.3, -0.7};
  for (int ifile = 0; ifile < mbev_num_files; ifile++)
    for (int iping = 0; iping < mbev_files[ifile].num_pings; iping++)
      for (int ibeam = 0; ibeam < mbev_files[ifile].pings[iping].beams_bath; ibeam++)
        mbev_files[ifile].pings[iping].bathcorr[ibeam] += deeper[ifile];

  struct mbeditviz_qt_grid grid;
  mbeditviz_qt_grid_get(&grid);
  for (const int algorithm : {MBEV_GRID_ALGORITHM_SIMPLEMEAN, MBEV_GRID_ALGORITHM_SHOALBIAS}) {
    const std::string name = algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS ? "shoal bias, " : "simple mean, ";
    grid.algorithm = algorithm;
    const bool made = new_grid(grid);
    check(made, name + "a grid of " + std::to_string(mbev_grid.n_columns) + " by " + std::to_string(mbev_grid.n_rows) + " cells");
    if (!made)
      continue;
    check_cells(name + "new grid", true);
    mbev_collect_edits = false;
    mbvq_qt_fix_cores(1);
    check_edits(name + "as in mbeditviz, ");
    mbev_collect_edits = true;
    mbvq_qt_fix_cores(8);
    check_edits(name + "as in mbeditviz-qt, ");
    mbvq_qt_fix_cores(0);
  }

  /* cells so small that there would be about four times as many as allowed */
  const int cellsize = grid.cellsize;
  const double cells = static_cast<double>(mbev_grid.n_columns) * mbev_grid.n_rows;
  grid.cellsize = static_cast<int>(cellsize * std::sqrt(0.25 * cells / MBEV_GRID_MAX_CELLS));
  check(!new_grid(grid) && mbev_grid.sum == nullptr && mbev_grid.pjptr == nullptr,
        "a grid of " + std::to_string(mbev_grid_n_columns) + " by " + std::to_string(mbev_grid_n_rows) +
            " cells is refused and leaves nothing in memory");
  grid.cellsize = cellsize;
  check(new_grid(grid), "the next grid is made");
  check_cells("shoal bias, new grid after the refused one", true);

  window.close();
  spin(100);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
