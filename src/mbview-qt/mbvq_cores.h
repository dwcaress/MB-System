/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_cores.h  12/25/2026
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
 * How many cores of the computer the Qt6 tools use for long work. Without Qt,
 * so that the parts of the tools that do without it can use this header too.
 */

#ifndef MBVIEW_QT_MBVQ_CORES_H
#define MBVIEW_QT_MBVQ_CORES_H

#include <algorithm>
#include <thread>
#ifdef __linux__
#include <sched.h>
#endif

/* Other programs need cores too: of less than 12 cores half are used, of 12 or
   more two thirds, but one at least */
inline int mbvq_cores_used(int cores) {
  return std::max(1, cores < 12 ? cores / 2 : cores * 2 / 3);
}

/* The cores of the computer, on Linux those that this program may use, as
   QThread::idealThreadCount() counts them; 0 if the system does not tell */
inline int mbvq_cores(void) {
#ifdef __linux__
  cpu_set_t allowed;
  if (sched_getaffinity(0, sizeof(allowed), &allowed) == 0)
    return CPU_COUNT(&allowed);
#endif
  return static_cast<int>(std::thread::hardware_concurrency());
}

#endif
