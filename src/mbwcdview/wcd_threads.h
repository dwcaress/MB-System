/*--------------------------------------------------------------------
 *    The MB-system:  wcd_threads.h  22/12/2026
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
 * Loops shared out over threads, for work whose parts do not depend on each other.
 */

#ifndef MBWCDVIEW_WCD_THREADS_H
#define MBWCDVIEW_WCD_THREADS_H

#include <algorithm>
#include <cstddef>
#include <system_error>
#include <thread>
#include <vector>

#include "mbvq_cores.h"

namespace wcd {

constexpr int THREADS_MAX = 8;

/* Threads worth starting for an amount of work of which each is to get least or more: at most THREADS_MAX and the cores
   that are not left to other programs (mbvq_cores.h), at least one */
inline int thread_count(size_t work, size_t least) {
  const size_t cores = mbvq_cores_used(mbvq_cores());
  return (int)std::max<size_t>(1, std::min({work / least, cores, (size_t)THREADS_MAX}));
}

/* Runs part(0) to part(n - 1), each on a thread of its own, the first on the caller's; returns when all are done. Parts
   for which the system gives no thread run on the caller's */
template <class Part> void on_threads(int n, const Part &part) {
  std::vector<std::thread> threads;
  int t = 1;
  try {
    for (; t < n; t++)
      threads.emplace_back([&part, t] { part(t); });
  } catch (const std::system_error &) {
  }
  part(0);
  for (; t < n; t++)
    part(t);
  for (std::thread &thread : threads)
    thread.join();
}

}  // namespace wcd

#endif
