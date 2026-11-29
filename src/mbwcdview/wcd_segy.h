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

#include "mb_define.h"
#include "mb_segy.h"
#include "wcd_data.h"

namespace wcd {

/* the MBIO format of SEG-Y files */
bool is_segy_format(int format);

/* reads a navigation file (see SegyOptions::nav_file) into nav, sorted by time; false (message set)
   if it cannot be read or holds no positions */
bool read_nav_file(const std::string &path, NavSeries &nav, std::string *message);

/* the envelope of a trace: the modulus of its analytic signal (Hilbert transform by FFT) */
void hilbert_envelope(const std::vector<float> &trace, std::vector<float> &envelope);

/* Sub-bottom traces into a water column file and its survey pings: wc as single beam data with
   sub_bottom set, one beam (the trace) per ping, the value Envelope or Amplitude (any other value
   gives Envelope); survey with one ping per trace for its position, source depth and water depth.
   The trace headers are SEG-Y trace headers, as SEG-Y files and mb_extract_segy() give them. */
class SubBottomBuilder {
 public:
  SubBottomBuilder(const std::string &path, int format, const SegyOptions &options, SingleBeamValue value,
                   WaterColumnFile &wc, SurveyPings &survey);
  ~SubBottomBuilder();
  SubBottomBuilder(const SubBottomBuilder &) = delete;
  SubBottomBuilder &operator=(const SubBottomBuilder &) = delete;
  bool init(std::string *message);  // false (message set) for unknown coordinate options
  /* one trace: hilbert = its envelope is to be made from the samples (else their size is taken);
     fallback_dt = the sample interval (s) where the trace header has none */
  void add(const mb_segytraceheader_struct &header, const float *samples, int nsamples, bool hilbert,
           double fallback_dt);
  bool finish(std::string *message);  // value and colour ranges; false (message set) without traces

 private:
  const SegyOptions options_;
  WaterColumnFile &wc_;
  SurveyPings &survey_;
  void *projection_ = nullptr;
  std::vector<float> trace_, envelope_;
  NavSeries nav_file_;  // the positions of SegyOptions::nav_file, by time
};

/* a PARASOUND *.ps3 file: SEG-Y trace headers without the file headers, little-endian, each followed
   by 16 bit unsigned samples, big-endian */
bool is_ps3_file(const std::string &path);

/* the traces of a PARASOUND *.ps3 file into wc and survey, as load_segy() */
bool load_ps3(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
              SurveyPings &survey, const Progress &progress, std::string *message);

/* the traces of a SEG-Y file into wc (format 160, sub_bottom and single_beam set, value Envelope or
   Amplitude) and survey; options as SegyOptions in wcd_data.h; false with message on failure */
bool load_segy(const std::string &path, const SegyOptions &options, SingleBeamValue value, WaterColumnFile &wc,
               SurveyPings &survey, const Progress &progress, std::string *message);

}  // namespace wcd

#endif
