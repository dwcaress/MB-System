/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_threads.cc  12/22/2026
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
 * Long work of the core shared out over threads: the Qt versions of
 * mbv_ui_threads() and mbv_ui_run_parts() (mbv_ui.h).
 */

#include <QThread>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <thread>

#include "mbv_ui.h"
#include "mbvq_bridge.h"

namespace {

/* for the tests: the number of cores they asked for, 0 for those of the
   computer, and the most threads that shared work since then */
int fixed_cores = 0;
int most_threads = 0;

}  // namespace

int mbvq_qt_fix_cores(int cores) {
  fixed_cores = std::max(0, cores);
  const int most = most_threads;
  most_threads = 0;
  return most;
}

/* Other programs need cores too: of less than 12 cores half are used, of 12 or
   more two thirds, but one at least and MBV_UI_THREADS_MAX at most. Qt counts
   the cores of the computer, on Linux those that this program may use. */
int mbv_ui_threads(size_t work, size_t least) {
  const int cores = fixed_cores > 0 ? fixed_cores : QThread::idealThreadCount();
  const int used = std::max(1, std::min(cores < 12 ? cores / 2 : cores * 2 / 3, MBV_UI_THREADS_MAX));
  if (fixed_cores > 0)
    return used;
  return static_cast<int>(std::max<size_t>(1, std::min(work / least, static_cast<size_t>(used))));
}

/* a thread that is done with its part takes the next one */
void mbv_ui_run_parts(int threads, int parts, void (*part)(void *context, int i, int thread), void *context) {
  std::atomic<int> next(0);
  const auto run = [&next, parts, part, context](int thread) {
    for (int i = next++; i < parts; i = next++)
      part(context, i, thread);
  };
  std::thread others[MBV_UI_THREADS_MAX];
  int started = 1;
  try {
    for (; started < std::min({threads, parts, MBV_UI_THREADS_MAX}); started++)
      others[started] = std::thread(run, started);
  } catch (const std::exception &) {
    /* the system gives no more threads: those there are do all parts */
  }
  most_threads = std::max(most_threads, started);
  run(0);
  for (std::thread &thread : others)
    if (thread.joinable())
      thread.join();
}
