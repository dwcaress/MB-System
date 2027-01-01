/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_qt_threads_test.cc  12/23/2026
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
 * The soundings mbeditviz-qt projects into the coordinates of its grid are at
 * the same positions, and the grid it makes of them with footprints is the same,
 * bit by bit, from several threads as from one (null backend, no drawing). The
 * sparse voxel filter flags the soundings of a region of the map that a simple
 * count of them finds:
 *   mbeditviz_qt_threads_test DATALIST
 *                        with the swath files of the datalist, which need their
 *                        .inf files, in Browse mode: no edit is saved, but
 *                        mbeditviz makes a lock file for each file it loads, so
 *                        it has to be allowed to write next to them
 *   mbeditviz_qt_threads_test --repeat MBINFO FILE FORMAT N
 *                        for ctest: with the pings of FILE N times over in one
 *                        file, made in a temporary directory; the program
 *                        MBINFO makes its .inf file
 */

#include <QApplication>
#include <QDialog>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "mbeditviz_qt_controller.h"
#include "mbeditviz_qt_window.h"
#include "mbvq.h"
#include "mbvq_backend.h"
#include "mbvq_bridge.h"

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mbv_xtypes.h"
#include "mbview.h"
#include "mbv_ui.h"
#include "mbeditviz.h"
/* mbview_region(), the region pick of the mouse */
#include "MB3DView.h"
#include "MB3DSiteList.h"
#include "MB3DRouteList.h"
#include "MB3DNavList.h"
#include "mbviewprivate.h"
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

/* the pings of a file n times over in one file, its .inf file and a datalist of
   it; the name of the datalist, empty if something fails */
std::string repeat_pings(const QTemporaryDir &directory, const char *mbinfo, const char *name, const char *format, int n) {
  QFile from(QString::fromLocal8Bit(name)), to(directory.filePath(QStringLiteral("repeated.mb") + format)),
      list(directory.filePath(QStringLiteral("repeated.mb-1")));
  if (!directory.isValid() || !from.open(QIODevice::ReadOnly) || !to.open(QIODevice::WriteOnly) ||
      !list.open(QIODevice::WriteOnly))
    return std::string();
  const QByteArray pings = from.readAll();
  for (int i = 0; i < n; i++)
    to.write(pings);
  list.write("repeated.mb" + QByteArray(format) + " " + QByteArray(format) + "\n");
  to.close();
  list.close();
  QProcess info;
  info.setProcessChannelMode(QProcess::MergedChannels);
  info.start(QString::fromLocal8Bit(mbinfo), {QStringLiteral("-F") + format, QStringLiteral("-I") + to.fileName(),
                                              QStringLiteral("-G"), QStringLiteral("-N"), QStringLiteral("-O")});
  if (!info.waitForFinished(30000) || info.exitCode() != 0 || !QFile::exists(to.fileName() + QStringLiteral(".inf"))) {
    std::printf("%s\n", info.readAll().constData());
    return std::string();
  }
  return list.fileName().toLocal8Bit().toStdString();
}

/* a number for the bits of values (FNV-1a) */
constexpr uint64_t kNoBits = 14695981039346656037u;

uint64_t add_bits(uint64_t bits, double value) {
  uint64_t word;
  std::memcpy(&word, &value, sizeof(word));
  return (bits ^ word) * 1099511628211u;
}

/* the positions of the pings and of their usable soundings in the coordinates of
   the grid: how many, all there, and their bits */
struct Positions {
  size_t pings = 0, soundings = 0;
  int longest = 0; /* the most pings of a file */
  bool finite = true;
  uint64_t bits = kNoBits;
};

/* reads and erases them, so that the next projection has to write them all */
Positions take_positions() {
  Positions positions;
  const auto take = [&positions](double *value) {
    positions.bits = add_bits(positions.bits, *value);
    positions.finite = positions.finite && std::isfinite(*value);
    *value = std::nan("");
  };
  for (int ifile = 0; ifile < mbev_num_files; ifile++) {
    const struct mbev_file_struct &file = mbev_files[ifile];
    if (!file.load_status)
      continue;
    positions.longest = std::max(positions.longest, file.num_pings);
    for (int iping = 0; iping < file.num_pings; iping++) {
      struct mbev_ping_struct &ping = file.pings[iping];
      positions.pings++;
      take(&ping.navlonx);
      take(&ping.navlaty);
      for (int ibeam = 0; ibeam < ping.beams_bath; ibeam++)
        if (!mb_beam_check_flag_unusable(ping.beamflag[ibeam])) {
          positions.soundings++;
          take(&ping.bathx[ibeam]);
          take(&ping.bathy[ibeam]);
        }
    }
  }
  return positions;
}

/* makes the grid again and gives its bits: the sums, weights and depths of all
   cells; and the number of cells with a depth */
uint64_t make_grid(size_t *filled) {
  uint64_t bits = kNoBits;
  *filled = 0;
  if (mbeditviz_make_grid() != MB_SUCCESS)
    return bits;
  for (size_t k = 0; k < static_cast<size_t>(mbev_grid.n_columns) * static_cast<size_t>(mbev_grid.n_rows); k++) {
    bits = add_bits(add_bits(add_bits(bits, mbev_grid.sum[k]), mbev_grid.wgt[k]), static_cast<double>(mbev_grid.val[k]));
    if (mbev_grid.wgt[k] > 0.0)
      (*filled)++;
  }
  return bits;
}

/* picks a region over nearly the whole map, whose soundings mbeditviz then
   selects for the 3D soundings window; how many */
int select_region() {
  struct mbview_struct *data = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mbview_getdataptr(0, 0, &data, &error);
  const int x0 = data->width * 3 / 100, x1 = data->width - x0, y0 = data->height * 3 / 100, y1 = data->height - y0;
  mbview_region(0, MBV_REGION_DOWN, x0, y0);
  mbview_region(0, MBV_REGION_MOVE, x1, y1);
  mbview_region(0, MBV_REGION_UP, x1, y1);
  spin(100);
  return mbev_selected.num_soundings;
}

/* moves the soundings of the region so that the copies of the pings lie side by
   side, three cells apart, and cover an area as in a survey */
void spread_copies(int copies) {
  const int pings = mbev_files[0].num_pings / copies;
  const double apart = 3.0 * mbev_grid_cellsize;
  for (int i = 0; i < mbev_selected.num_soundings; i++)
    mbev_selected.soundings[i].x += mbev_selected.soundings[i].iping / pings * apart;
  mbev_selected.xmax += (copies - 1) * apart;
}

/* the soundings that the sparse voxel filter has to flag: the good ones in each
   voxel with fewer than threshold good soundings in it and the 26 around it */
std::vector<bool> in_sparse_voxels(int size, int threshold) {
  struct Voxel {
    int good = 0;
    bool sparse = false;
  };
  constexpr int64_t kStep = 1000000;
  const double width = size * mbev_grid_cellsize;
  const auto key = [width](const struct mb3dsoundings_sounding_struct &s) {
    const int64_t i = static_cast<int64_t>((s.x - mbev_selected.xmin) / width);
    const int64_t j = static_cast<int64_t>((s.y - mbev_selected.ymin) / width);
    const int64_t k = static_cast<int64_t>((s.z - mbev_selected.zorigin - mbev_selected.zmin) / width);
    return (i * kStep + j) * kStep + k;
  };
  const size_t n = static_cast<size_t>(mbev_selected.num_soundings);
  std::unordered_map<int64_t, Voxel> voxels;
  for (size_t i = 0; i < n; i++)
    if (mb_beam_ok(mbev_selected.soundings[i].beamflag))
      voxels[key(mbev_selected.soundings[i])].good++;
  for (auto &voxel : voxels) {
    int good = 0;
    for (int64_t di = -1; di <= 1; di++)
      for (int64_t dj = -1; dj <= 1; dj++)
        for (int64_t dk = -1; dk <= 1; dk++) {
          const auto found = voxels.find(voxel.first + (di * kStep + dj) * kStep + dk);
          good += found != voxels.end() ? found->second.good : 0;
        }
    voxel.second.sparse = good < threshold;
  }
  std::vector<bool> sparse(n, false);
  for (size_t i = 0; i < n; i++)
    sparse[i] = mb_beam_ok(mbev_selected.soundings[i].beamflag) && voxels[key(mbev_selected.soundings[i])].sparse;
  return sparse;
}

/* the sparse voxel filter flags these and no others, in the soundings of the region
   and in the files; how many */
int check_filter(int size, int threshold) {
  const std::vector<bool> sparse = in_sparse_voxels(size, threshold);
  const int good = mbev_selected.num_soundings_unflagged;
  std::vector<char> before;
  for (size_t i = 0; i < sparse.size(); i++)
    before.push_back(mbev_selected.soundings[i].beamflag);
  const auto start = std::chrono::steady_clock::now();
  mbeditviz_mb3dsoundings_flagsparsevoxels(size, threshold);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  int flagged = 0, wrong = 0;
  for (size_t i = 0; i < sparse.size(); i++) {
    const struct mb3dsoundings_sounding_struct &s = mbev_selected.soundings[i];
    const char expected = sparse[i] ? static_cast<char>(MB_FLAG_FLAG | MB_FLAG_MANUAL) : before[i];
    flagged += sparse[i] ? 1 : 0;
    wrong += s.beamflag != expected || mbev_files[s.ifile].pings[s.iping].beamflag[s.ibeam] != expected ? 1 : 0;
  }
  check(wrong == 0 && mbev_selected.num_soundings_unflagged == good - flagged,
        "the filter of voxels of " + std::to_string(size) + " cells with fewer than " + std::to_string(threshold) +
            " soundings flags " + std::to_string(flagged) + " of " + std::to_string(good) + " soundings, " +
            std::to_string(wrong) + " wrong (" + std::to_string(std::lround(ms)) + " ms)");
  return flagged;
}

/* loads all files of the datalist in Browse mode and grids them, as with View All
   and Apply */
bool load_and_grid(MbeditvizWindow &window, const char *datalist) {
  char program[] = "mbeditviz-qt";
  char opt_i[] = "-I";
  std::string list = datalist;
  char *args[] = {program, opt_i, list.data(), nullptr};
  window.controller()->init(3, args);
  spin(100);
  window.controller()->setEditMode(false);
  const auto click = [](QWidget *parent, const QString &text) {
    for (QPushButton *button : parent->findChildren<QPushButton *>())
      if (button->text() == text && button->isEnabled()) {
        button->click();
        spin(100);
        return true;
      }
    return false;
  };
  if (mbev_num_files == 0 || !click(&window, mbvq::label_text(":::t\"View\":t\"All\"\"Files\"")))
    return false;
  for (QDialog *dialog : window.findChildren<QDialog *>())
    if (dialog->windowTitle() == QStringLiteral("Grid Parameters") && dialog->isVisible())
      return click(dialog, QStringLiteral("Apply")) && mbev_grid.status == MBEV_GRID_VIEWED &&
             mbev_num_files_loaded == mbev_num_files;
  return false;
}

}  // namespace

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const bool repeat = argc == 6 && std::strcmp(argv[1], "--repeat") == 0;
  if (argc != 2 && !repeat) {
    std::fprintf(stderr, "usage: mbeditviz_qt_threads_test datalist | --repeat mbinfo file format n\n");
    return 2;
  }
  start_watchdog(repeat ? 50 : 280);
  mbvq::set_backend(mbvq::Backend::Null);
  int qt_argc = 1;
  QApplication app(qt_argc, argv);

  QTemporaryDir directory;
  const std::string datalist =
      repeat ? repeat_pings(directory, argv[2], argv[3], argv[4], std::atoi(argv[5])) : std::string(argv[1]);
  check(!datalist.empty(), "the swath files");
  MbeditvizWindow window;
  window.show();
  if (datalist.empty() || !load_and_grid(window, datalist.c_str())) {
    check(false, "the files load and are gridded");
    return 1;
  }

  /* the grid of Apply again, by one thread and by several */
  const int by_apply = mbvq_qt_fix_cores(1);
  size_t filled = 0;
  const uint64_t grid = make_grid(&filled);
  bool footprints = false;
  for (int ifile = 0; ifile < mbev_num_files; ifile++)
    footprints = footprints || mbev_files[ifile].topo_type == MB_TOPOGRAPHY_TYPE_MULTIBEAM;
  check(filled > 0 && mbev_grid_algorithm == MBEV_GRID_ALGORITHM_FOOTPRINT && mbvq_qt_fix_cores(0) == 0,
        "a grid with " + std::to_string(filled) + " cells with depths, made by one thread");
  for (const int cores : {2, 4, 8, 12, 1000}) {
    mbvq_qt_fix_cores(cores);
    const int most = footprints ? mbv_ui_threads(1, 1) : 1;
    size_t cells = 0;
    const auto start = std::chrono::steady_clock::now();
    const uint64_t bits = make_grid(&cells);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const int by = std::max(1, mbvq_qt_fix_cores(0)); /* 0: the work was not shared */
    check(bits == grid && cells == filled && by <= most && (by > 1 || most == 1),
          "the same grid, bit by bit, with " + std::to_string(cores) + " cores by " + std::to_string(by) +
              (by == 1 ? " thread" : " threads") + " (" + std::to_string(std::lround(ms)) + " ms)");
  }

  /* the soundings of a region of the map, and the sparse voxel filter for them: with
     the settings of its menu, and with one that flags many of a small file */
  const int selected = select_region();
  check(selected > 0, "a region of the map with " + std::to_string(selected) + " soundings");
  if (repeat)
    spread_copies(std::atoi(argv[5]));
  const int good = mbev_selected.num_soundings_unflagged;
  int flagged = 0;
  for (const int size : {8, 4, 1})
    for (const int threshold : {2, 10})
      flagged += check_filter(size, threshold);
  flagged += check_filter(4, 100);
  check(flagged > 0 && flagged < good, "the filters flag some of the soundings");

  /* what Apply projected, with the threads the work was worth */
  const Positions applied = take_positions();
  check(applied.pings > 0 && applied.soundings > 0 && applied.finite,
        std::to_string(mbev_num_files) + " files with " + std::to_string(applied.pings) + " pings and " +
            std::to_string(applied.soundings) + " usable soundings, projected and gridded by at most " +
            std::to_string(by_apply) + " threads");
  for (const int cores : {1, 2, 4, 8, 12, 1000}) {
    mbvq_qt_fix_cores(cores);
    const auto start = std::chrono::steady_clock::now();
    const int status = mbeditviz_project_soundings();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    /* 8 pings are the smallest share of a thread */
    const int used = std::min(mbv_ui_threads(1, 1), (applied.longest + 7) / 8);
    const int by = mbvq_qt_fix_cores(0);
    const Positions positions = take_positions();
    check(status == MB_SUCCESS && positions.finite && positions.pings == applied.pings &&
              positions.soundings == applied.soundings && positions.bits == applied.bits &&
              by == used,
          "the same positions, bit by bit, with " + std::to_string(cores) + (cores == 1 ? " core" : " cores") + " by " +
              std::to_string(by) + (by == 1 ? " thread" : " threads") + " (" + std::to_string(std::lround(ms)) + " ms)");
  }

  window.close();
  spin(100);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
