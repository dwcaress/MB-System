/*--------------------------------------------------------------------
 *    The MB-system:  wcd_segy.h  11/29/2026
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
 * Sub-bottom profiler data in SEG-Y files for mbwcdview (no Qt): the traces are
 * read with the MBIO SEG-Y functions (mb_segy.h) and kept like single beam
 * echosounder data, one beam (the trace) per ping, with one survey ping per
 * trace for its position, source depth and water depth.
 */

#ifndef MBWCDVIEW_WCD_SEGY_H
#define MBWCDVIEW_WCD_SEGY_H

#include <string>
#include <vector>

#include "wcd_data.h"

namespace wcd {

/* the MBIO format of SEG-Y files */
bool is_segy_format(int format);

/* the envelope of a trace: the modulus of its analytic signal (Hilbert transform by FFT) */
void hilbert_envelope(const std::vector<float> &trace, std::vector<float> &envelope);

/* the traces of a SEG-Y file into wc (format 160, sub_bottom and single_beam set, value Envelope or
   Amplitude) and survey; options as SegyOptions in wcd_data.h; false with message on failure */
bool load_segy(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
               SurveyPings &survey, const Progress &progress, std::string *message);

}  // namespace wcd

#endif
