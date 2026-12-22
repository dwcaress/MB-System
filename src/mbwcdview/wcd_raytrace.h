/*--------------------------------------------------------------------
 *    The MB-system:  wcd_raytrace.h  1/11/2026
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
 * Positions of water column samples: straight rays with the sound speed at the
 * transducer, or ray traced through a sound velocity profile with MB-System's
 * mb_rt() (as mbprocess traces soundings). No motion during the ping is applied.
 */

#ifndef MBWCDVIEW_WCD_RAYTRACE_H
#define MBWCDVIEW_WCD_RAYTRACE_H

#include <string>
#include <vector>

#include "wcd_data.h"
#include "wcd_threads.h"

namespace wcd {

/* Positions of the cells of some beams of a ping (rows = beams, nsamples_max columns):
   across (m, positive starboard) and depth (m below the waterline when draft is the
   transducer depth); NaN where a sample has no position (ray turned back) */
struct SwathGeometry {
  int nbeams = 0, nsamples_max = 0;
  std::vector<float> across, depth;
  std::vector<double> detect_across, detect_depth;  // per beam, NaN if no detection
  bool traced = false;
};

class RayModels;

/* svp == nullptr: straight rays. The beams are shared out over threads; the positions do not depend on their number */
bool swath_geometry(const WcPing &ping, const std::vector<int> &beams, int nsamples_max, double draft,
                    const Svp *svp, RayModels &models, SwathGeometry &geometry, std::string *message);

/* Ray tracing model of one sound velocity profile (wraps mb_rt_init/mb_rt_deall). mb_rt() keeps the ray being
   traced in it: a model serves one thread only */
class RayModel {
 public:
  RayModel() = default;
  RayModel(const RayModel &) = delete;
  RayModel &operator=(const RayModel &) = delete;
  ~RayModel();
  bool init(const Svp &svp, std::string *message);
  bool same_profile(const Svp &svp) const {
    return model_ != nullptr && svp.depth == source_.depth && svp.velocity == source_.velocity;
  }
  size_t nodes() const { return depth_.size(); }
  void *model() const { return model_; }
  /* sound speed of the (extended) profile at depth; k (1 at first) is the node below the depth of the call before,
     where the search starts: the points of a ray come in order, so it is the same node or one beside it */
  double speed_at(double depth, size_t &k) const;

 private:
  void *model_ = nullptr;
  Svp source_;  // copy of the profile the model was built from
  std::vector<double> depth_, velocity_;  // profile extended to the surface and to depth
};

/* The models of the threads of one caller of swath_geometry(), which keeps them between calls: they are set up again
   only when the profile changes */
class RayModels {
 public:
  /* nthreads: that many threads, or as many as the work is worth (0) */
  explicit RayModels(int nthreads = 0) : nthreads_(std::min(nthreads, THREADS_MAX)) {}
  int threads(size_t work, size_t least) const { return nthreads_ > 0 ? nthreads_ : thread_count(work, least); }
  bool init(const Svp &svp, int n, std::string *message);  // the first n models
  RayModel &operator[](int i) { return models_[i]; }

 private:
  int nthreads_;
  RayModel models_[THREADS_MAX];
};

}  // namespace wcd

#endif
