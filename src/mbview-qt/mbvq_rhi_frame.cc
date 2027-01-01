/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_rhi_frame.cc  11/15/2026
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
 * The QRhi backend of mbview-qt, frame layer: the map view's side of the
 * protocol of mbv_draw_batch.h (mbvq_rhi_frame.h).
 */

#include "mbvq_rhi_frame.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

extern "C" {
#include "mb_define.h"
#include "mb_status.h"
#include "mbview.h"
}

#include "mbv_ui.h"
#include "mbvq_backend.h"

namespace mbvq {
namespace rhi {

namespace {

/* the map views with a mouse button down */
std::vector<const void *> button_owners;

/* what the core takes the sizes of its markers from (mbview_drawsite() and
   the drawing of the routes, GIS points and vectors): the distance, in
   display coordinates, of the nodes at the corners of the view bounds. Not a
   number, so equal to nothing, where a corner is no node: the bounds a new
   grid starts with lie one past its last node, until a plot finds them. */
double marker_scale(const struct mbvq_grid &grid) {
  const int *vb = grid.viewbounds;
  for (const int side : {0, 1})
    if (vb[side] < 0 || vb[side] >= grid.n_columns || vb[2 + side] < 0 || vb[2 + side] >= grid.n_rows)
      return std::numeric_limits<double>::quiet_NaN();
  const size_t k0 = static_cast<size_t>(vb[0]) * grid.n_rows + vb[2];
  const size_t k1 = static_cast<size_t>(vb[1]) * grid.n_rows + vb[3];
  /* the differences in single precision, as the core takes them */
  const double xx = grid.x[k1] - grid.x[k0];
  const double yy = grid.y[k1] - grid.y[k0];
  return std::sqrt(xx * xx + yy * yy);
}

}  // namespace

void set_map_buttons(const void *owner, bool down) {
  const auto at = std::find(button_owners.begin(), button_owners.end(), owner);
  if (down && at == button_owners.end())
    button_owners.push_back(owner);
  else if (!down && at != button_owners.end())
    button_owners.erase(at);
}

bool map_buttons_down() { return !button_owners.empty(); }

void multiply(const double a[16], const double b[16], double r[16]) {
  for (int column = 0; column < 4; column++)
    for (int row = 0; row < 4; row++)
      r[4 * column + row] = a[row] * b[4 * column] + a[4 + row] * b[4 * column + 1] + a[8 + row] * b[4 * column + 2] +
                            a[12 + row] * b[4 * column + 3];
}

MapFrame::MapFrame(size_t instance) : instance_(instance) {
  mbv_draw_batch_init(&batch_);
  mbv_draw_batch_init(&pick_);
}

MapFrame::~MapFrame() {
  mbv_draw_batch_free(&batch_);
  mbv_draw_batch_free(&pick_);
}

void MapFrame::request(int rez, bool camera) {
  pending_ = std::max(pending_, rez);
  others_ = others_ || !camera;
}

bool MapFrame::size_core(int width, int height) {
  if (width == width_ && height == height_)
    return false;
  width_ = width;
  height_ = height;
  resized_ = true;
  mbvq_c_resize(instance_, width, height);
  return true;
}

void MapFrame::read_marks(uint64_t marks[5]) const {
  int error = MB_ERROR_NO_ERROR;
  mbview_getmarks(0, instance_, &marks[0], &marks[1], &marks[2], &marks[3], &error);
  struct mbvq_grid grid;
  mbvq_c_grid(instance_, &grid);
  marks[4] = 0;
  if (grid.data != nullptr)
    mbview_getnodeversion(0, instance_, 0, grid.n_columns - 1, 0, grid.n_rows - 1, &marks[4], &error);
}

bool MapFrame::fill(bool again) {
  /* the batch target is one for the whole process: no fill inside another */
  if (mbv_draw_get_target() != nullptr) {
    refusals_++;
    if (!warned_refused_) {
      std::fprintf(stderr, "mbview-qt: map %zu was asked to draw while another map filled its drawing; it draws in "
                           "the next frame\n", instance_);
      warned_refused_ = true;
    }
    return false;
  }
  const Clock::time_point start = Clock::now();

  /* the position mark before the plot: a plot that raises it projected the
     data (a new exaggeration or projection) */
  uint64_t position = 0;
  {
    uint64_t color = 0;
    uint64_t mask = 0;
    uint64_t drawn = 0;
    int error = MB_ERROR_NO_ERROR;
    mbview_getmarks(0, instance_, &position, &color, &mask, &drawn, &error);
  }

  /* The fill policy: full resolution, unless the full-resolution contours
     are due; then the resolution asked for. While a mouse button is down in
     this view or in any other map view (the core redraws this map during
     some drags there), the fallback applies too. A frame is judged by the
     plots it will make: one, or on the spheroid two when the position mark
     rose since the marker nodes were last prepared (refill()), so twice the
     time of one full-resolution plot. */
  struct mbvq_grid grid;
  mbvq_c_grid(instance_, &grid);
  const int lastdrawrez = mbvq_c_lastdrawrez(instance_);
  const bool full_contours = mbvq_c_contours_made(instance_, MBVQ_REZ_FULL);
  int rez = rez_;
  if (!again) {
    const bool down = drag_ || map_buttons_down();
    const bool twice = last_full_ms_ > 0.0 && grid.projection_mode == MBV_PROJECTION_SPHEROID &&
                       grid.data != nullptr && (!refill_known_ || position != refill_position_);
    rez = fill_resolution(pending_, lastdrawrez, grid.contours, full_contours, down,
                          twice ? 2.0 * last_full_ms_ : last_full_ms_, fallback_ms_);
    fell_back_ = rez != fill_resolution(pending_, lastdrawrez, grid.contours, full_contours);
    if (fell_back_)
      fallback_fills_++;
  }
  pending_ = -1;

  /* the core records the map: mbvq_c_plot() also clears the node colours
     before a view's first drawing, projects the data, makes the contours and
     sets the view bounds and extents. In 3D at full resolution the pick
     marks are sized first from the zoomed view's bounds, as the plots of low
     and high resolution do, since that plot takes the whole grid as view
     bounds (for the markers). */
  mbv_draw_batch_clear(&batch_);
  set_fill_active(true);
  mbv_draw_set_target(&batch_);
  const bool sized = rez == MBVQ_REZ_FULL && grid.display_mode == MBV_DISPLAY_3D && mbvq_c_pick_size(instance_);
  if (sized)
    pick_sizings_++;
  /* the plot alone is timed for the fallback */
  const Clock::time_point plot = Clock::now();
  mbvq_c_plot(instance_, rez);
  mbv_draw_set_target(nullptr);
  set_fill_active(false);
  rez_ = rez;
  fills_++;
  resized_ = false;
  others_ = false;
  mbvq_c_grid(instance_, &grid);
  marker_scale_ = marker_scale(grid);
  if (batch_.failed && !warned_failed_) {
    std::fprintf(stderr, "mbview-qt: not enough memory for the drawing of map %zu: it is drawn as far as it goes\n",
                 instance_);
    warned_failed_ = true;
  }
  const Clock::time_point recorded = Clock::now();
  fill_ms_ += milliseconds(start, recorded);
  const double plot_time = milliseconds(plot, recorded);
  plot_ms_ += plot_time;

  /* a fill can project the data and so raise the marks: read them after it */
  read_marks(marks_);
  marks_ms_ += milliseconds(recorded, Clock::now());

  /* The time of one full-resolution plot for the fallback, without the
     one-off costs: a view's first fill, and one that projected the data or
     made the full-resolution contours, keep the time measured before (none
     at first: the first drag after opening a view fills at full resolution,
     and the plot of the fill it makes is measured). The sizing of the 3D
     pick marks before the plot (every MBV_BOUNDSFREQUENCY mouse events, and
     in the frame after most releases) is left out of the time, so that the
     frame after a release measures it again. The spheroid's second fill is
     not timed: a frame that will fill twice is judged by twice this time
     (above). */
  const bool projected = marks_[0] != position;
  const bool contoured = grid.contours && !full_contours && mbvq_c_contours_made(instance_, MBVQ_REZ_FULL);
  const bool timed = rez == MBVQ_REZ_FULL && fills_ > 1 && !projected && !contoured && !again;
  if (timed)
    last_full_ms_ = plot_time;
  return true;
}

void MapFrame::refill() {
  /* On the spheroid the markers take their sizes from the nodes at the
     corners of the view bounds (mbview_site.c), whose x and y move with the
     exaggeration (mbview_zscalegridpoint); OpenGL prepares them while it
     draws the terrain, before the overlays, but a fill draws no terrain.
     After a fill that raised the position mark (an exaggeration change, a
     projection), those two nodes are prepared and the map filled again. */
  struct mbvq_grid grid;
  mbvq_c_grid(instance_, &grid);
  if (grid.projection_mode != MBV_PROJECTION_SPHEROID || grid.data == nullptr) {
    refill_known_ = false;
    return;
  }
  if (refill_known_ && marks_[0] == refill_position_)
    return;
  const int *vb = grid.viewbounds;
  int error = MB_ERROR_NO_ERROR;
  const int corners[2][2] = {{vb[0], vb[2]}, {vb[1], vb[3]}};
  for (const auto &corner : corners)
    if (corner[0] >= 0 && corner[0] < grid.n_columns && corner[1] >= 0 && corner[1] < grid.n_rows)
      mbview_prepare_nodes(0, instance_, corner[0], corner[0], corner[1], corner[1], 1, &error);
  if (fill(true))
    refills_++;
  refill_position_ = marks_[0];
  refill_known_ = true;
}

bool MapFrame::keep() {
  /* a batch that ran out of memory is tried again, and inside another fill
     fill() refuses */
  if (batch_.failed || mbv_draw_get_target() != nullptr)
    return false;
  const Clock::time_point start = Clock::now();
  int group = 0;
  while (group < batch_.num_commands && !(batch_.commands[group].kind == MBV_DRAW_GROUP &&
                                          batch_.commands[group].primitive == MBV_DRAW_GROUP_PICK))
    group++;
  if (group == batch_.num_commands)
    return false;

  /* the view bounds where they are due, then the pick marks alone, drawn in
     the state in which the last fill came to them */
  const struct mbv_draw_command &state = batch_.commands[group];
  mbv_draw_batch_clear(&pick_);
  pick_.line_width = state.line_width;
  pick_.point_size = state.point_size;
  pick_.stipple = state.stipple;
  pick_.stipple_factor = state.stipple_factor;
  pick_.stipple_pattern = state.stipple_pattern;
  pick_.depth_test = state.depth_test;
  pick_.camera = state.camera;
  set_fill_active(true);
  mbv_draw_set_target(&pick_);
  const bool moved = mbvq_c_camera_moved(instance_, rez_);
  mbv_draw_set_target(nullptr);
  set_fill_active(false);

  /* the radii of all markers are parts of one distance: for other view
     bounds those few numbers change, and the batch stays */
  struct mbvq_grid grid;
  mbvq_c_grid(instance_, &grid);
  const double scale = marker_scale(grid);
  bool sized = batch_.num_shapes == 0 || scale == marker_scale_;
  if (!sized && scale > 0.0 && marker_scale_ > 0.0) {
    for (int s = 0; s < batch_.num_shapes; s++) {
      batch_.shapes[s].outer *= scale / marker_scale_;
      batch_.shapes[s].inner *= scale / marker_scale_;
    }
    marker_scale_ = scale;
    sized = true;
  }
  const bool kept = moved && !pick_.failed && sized && replace_pick(group);
  fill_ms_ += milliseconds(start, Clock::now());
  return kept;
}

bool MapFrame::replace_pick(int group) {
  /* the old marks: the commands up to the next group, and their vertices */
  const int first_command = group + 1;
  int next = first_command;
  while (next < batch_.num_commands && batch_.commands[next].kind != MBV_DRAW_GROUP)
    next++;
  const int first_vertex = batch_.commands[group].first;
  const int last_vertex = next < batch_.num_commands ? batch_.commands[next].first : batch_.num_vertices;
  const int more_commands = pick_.num_commands - (next - first_command);
  const int more_vertices = pick_.num_vertices - (last_vertex - first_vertex);
  if (batch_.num_commands + more_commands > batch_.num_commands_alloc ||
      batch_.num_vertices + more_vertices > batch_.num_vertices_alloc)
    return false;

  pick_drawn_ = more_commands != 0 || more_vertices != 0 ||
                (pick_.num_vertices > 0 &&
                 std::memcmp(batch_.vertices + first_vertex, pick_.vertices,
                             static_cast<size_t>(pick_.num_vertices) * sizeof(struct mbv_draw_vertex)) != 0);
  /* draped marks of another length move what follows them; the markers'
     commands count instances, all others vertices */
  if (more_commands != 0)
    std::memmove(batch_.commands + next + more_commands, batch_.commands + next,
                 static_cast<size_t>(batch_.num_commands - next) * sizeof(struct mbv_draw_command));
  batch_.num_commands += more_commands;
  if (more_vertices != 0) {
    std::memmove(batch_.vertices + last_vertex + more_vertices, batch_.vertices + last_vertex,
                 static_cast<size_t>(batch_.num_vertices - last_vertex) * sizeof(struct mbv_draw_vertex));
    for (int c = first_command + pick_.num_commands; c < batch_.num_commands; c++)
      if (batch_.commands[c].kind != MBV_DRAW_MARKERS)
        batch_.commands[c].first += more_vertices;
  }
  batch_.num_vertices += more_vertices;
  std::copy(pick_.vertices, pick_.vertices + pick_.num_vertices, batch_.vertices + first_vertex);
  for (int c = 0; c < pick_.num_commands; c++) {
    batch_.commands[first_command + c] = pick_.commands[c];
    batch_.commands[first_command + c].first += first_vertex;
  }
  if (pick_drawn_)
    pick_draws_++;
  return true;
}

bool MapFrame::begin(bool continued, int width, int height, FrameInput *input) {
  fill_ms_ = 0.0;
  plot_ms_ = 0.0;
  marks_ms_ = 0.0;
  pick_drawn_ = false;
  size_core(width, height);

  /* The marks are read once in a frame (an O(blocks) query of the whole grid):
     before the decision of a frame that continues uploads or that only
     motions of the camera asked for, and after a fill, which can raise them;
     keep() raises none, and nothing else calls the core in between. */
  uint64_t marks[5] = {};
  bool have_marks = false;
  bool reuse = false;
  if ((continued || requested()) && !others_ && !resized_ && fills_ > 0) {
    const Clock::time_point start = Clock::now();
    read_marks(marks);
    marks_ms_ += milliseconds(start, Clock::now());
    have_marks = true;
    reuse = std::equal(marks, marks + 5, marks_);
    if (reuse && requested()) {
      reuse = keep();
      if (reuse) {
        pending_ = -1;
        kept_++;
      }
    }
  }
  bool filled = false;
  if (!reuse) {
    filled = fill();
    if (filled) {
      refill();
      std::copy(marks_, marks_ + 5, marks);
      have_marks = true;
    }
  }
  const Clock::time_point start = Clock::now();
  if (!have_marks)
    read_marks(marks);
  make_input(input, filled, marks);
  marks_ms_ += milliseconds(start, Clock::now());
  return reuse || filled;
}

void MapFrame::input(FrameInput *input, bool filled) {
  uint64_t marks[5];
  read_marks(marks);
  make_input(input, filled, marks);
}

void MapFrame::make_input(FrameInput *input, bool filled, const uint64_t marks[5]) const {
  *input = FrameInput();
  input->batch = &batch_;
  input->filled = filled;
  input->pick_drawn = pick_drawn_ && !filled;
  input->rez = rez_;
  input->drag = drag_;

  TerrainInput &terrain = input->terrain;
  terrain.instance = instance_;
  mbvq_c_grid(instance_, &terrain.grid);
  terrain.position = marks[0];
  terrain.color = marks[1];
  terrain.mask = marks[2];
  terrain.version = marks[4];
  int error = MB_ERROR_NO_ERROR;
  mbview_getmarkblocks(0, instance_, &terrain.block_nodes, &terrain.nblock_i, &terrain.nblock_j, &error);

  /* the camera the core would set with OpenGL, and the size of the drawing
     it was made for, for the culling and the stride of the terrain */
  double projection[16];
  double modelview[16];
  mbvq_c_camera(instance_, projection, modelview);
  multiply(projection, modelview, input->camera);
  std::copy(input->camera, input->camera + 16, terrain.camera);
  terrain.width = width_;
  terrain.height = height_;

  std::copy(projection, projection + 16, input->projection);

  /* where the batch draws the terrain, and with which depth test; whether
     it draws contours */
  bool contour_slot = false;
  for (int c = 0; c < batch_.num_commands; c++) {
    const struct mbv_draw_command &command = batch_.commands[c];
    if (command.kind == MBV_DRAW_SLOT && command.primitive == MBV_DRAW_SLOT_TERRAIN && !input->terrain_slot) {
      input->terrain_slot = true;
      input->depth_test = command.depth_test;
    }
    if (command.kind == MBV_DRAW_SLOT &&
        (command.primitive == MBV_DRAW_SLOT_CONTOURS_LOW || command.primitive == MBV_DRAW_SLOT_CONTOURS_HIGH ||
         command.primitive == MBV_DRAW_SLOT_CONTOURS_FULL))
      contour_slot = true;
  }

  /* the finest contours made, judged by the core's flags: a reset leaves
     the old segments in memory (mbview_contour_segments). A level made
     without segments (an interval above the range of z) is no contours,
     as OpenGL's empty list, not a reason to take a coarser level. */
  if (contour_slot) {
    const int levels[3] = {MBVQ_REZ_FULL, MBVQ_REZ_HIGH, MBVQ_REZ_LOW};
    for (const int rez : levels) {
      if (!mbvq_c_contours_made(instance_, rez))
        continue;
      const float *xyz = nullptr;
      size_t n = 0;
      uint64_t generation = 0;
      if (mbview_contour_segments(0, instance_, rez, &xyz, &n, &generation, &error) == MB_SUCCESS && xyz != nullptr &&
          n >= 2) {
        input->contour_rez = rez;
        input->contours = xyz;
        input->contour_vertices = n;
        input->contour_generation = generation;
      }
      break;
    }
  }
}

/*--------------------------------------------------------------------*/
ProfileFrame::ProfileFrame(size_t instance) : instance_(instance) { mbv_draw_batch_init(&batch_); }

ProfileFrame::~ProfileFrame() { mbv_draw_batch_free(&batch_); }

bool ProfileFrame::size_core(int width, int height) {
  if (width == width_ && height == height_)
    return false;
  width_ = width;
  height_ = height;
  mbvq_c_profile_resize(instance_, width, height);
  return true;
}

bool ProfileFrame::begin(int width, int height, FrameInput *input) {
  fill_ms_ = 0.0;
  size_core(width, height);
  bool filled = false;
  /* the batch target is one for the whole process: no fill inside another */
  if (mbv_draw_get_target() != nullptr) {
    refusals_++;
    if (!warned_refused_) {
      std::fprintf(stderr, "mbview-qt: the profile of map %zu was asked to draw while another view filled its "
                           "drawing; it draws in the next frame\n", instance_);
      warned_refused_ = true;
    }
  }
  else {
    /* the profile records only while it is shown, and writes its label */
    const Clock::time_point start = Clock::now();
    mbv_draw_batch_clear(&batch_);
    set_fill_active(true);
    mbv_draw_set_target(&batch_);
    mbvq_c_plotprofile(instance_);
    mbv_draw_set_target(nullptr);
    set_fill_active(false);
    fills_++;
    filled = true;
    fill_ms_ = milliseconds(start, Clock::now());
  }

  *input = FrameInput();
  input->batch = &batch_;
  input->filled = filled;
  double projection[16];
  double modelview[16];
  mbvq_c_profile_camera(instance_, projection, modelview);
  multiply(projection, modelview, input->camera);
  std::copy(projection, projection + 16, input->projection);
  return filled;
}

/*--------------------------------------------------------------------*/
SoundingsFrame::SoundingsFrame() {
  mbv_draw_batch_init(&batch_);
  mbv_draw_batch_init(&decorations_);
}

SoundingsFrame::~SoundingsFrame() { mbv_draw_batch_free(&batch_); }

bool SoundingsFrame::release() {
  int error = MB_ERROR_NO_ERROR;
  int count = 0;
  mb3dsoundings_getcount(0, &count, &error);
  if (count > 0)
    return false;
  mbv_draw_batch_free(&batch_);
  std::vector<struct mbv_draw_vertex>().swap(decoration_vertices_);
  std::vector<struct mbv_draw_command>().swap(decoration_commands_);
  mbv_draw_batch_init(&decorations_);
  count_ = 0;
  return true;
}

bool SoundingsFrame::size_core(int width, int height) {
  if (width == width_ && height == height_)
    return false;
  width_ = width;
  height_ = height;
  resized_ = true;
  mbvq_c_soundings_resize(width, height);
  return true;
}

bool SoundingsFrame::fill() {
  /* the batch target is one for the whole process: no fill inside another */
  if (mbv_draw_get_target() != nullptr) {
    refusals_++;
    if (!warned_refused_) {
      std::fprintf(stderr, "mbview-qt: the 3D soundings were asked to draw while another view filled its drawing; "
                           "they draw in the next frame\n");
      warned_refused_ = true;
    }
    return false;
  }
  const Clock::time_point start = Clock::now();
  /* The drawing without its profile lines, whose LINES command would hold
     two vertices for every pair of soundings in every fill: the mode is
     read here, mbvq_c_soundings_plot_decorations() hides it from the core
     for the drawing, and decorate() puts in the slot of the lines, which
     the renderer draws itself */
  struct mbvq_soundings_state state;
  mbvq_c_soundings_state(&state);
  mbv_draw_batch_clear(&batch_);
  set_fill_active(true);
  mbv_draw_set_target(&batch_);
  mbvq_c_soundings_plot_decorations();
  mbv_draw_set_target(nullptr);
  set_fill_active(false);
  fills_++;
  resized_ = false;
  requested_ = false;
  if (batch_.failed && !warned_failed_) {
    std::fprintf(stderr, "mbview-qt: not enough memory for the drawing of the 3D soundings: they are drawn as far as "
                         "it goes\n");
    warned_failed_ = true;
  }
  decorate(state.profiles != MBVQ_SDG_PROFILES_NONE);
  fill_ms_ = milliseconds(start, Clock::now());
  return true;
}

void SoundingsFrame::decorate(bool profiles) {
  /* The commands of the batch with their vertices. The fill recorded the
     drawing without its profile lines (mbvq_c_soundings_plot_decorations):
     while they are shown, a slot without vertices stands where the drawing
     records their LINES command, right before the soundings slot, with the
     state that command has there (mb3dsoundings_plot): the soundings slot's
     depth test, camera and stipple, which the drawing does not change
     between the two, the lines' width of 1 and the point size from before
     the soundings set theirs, OpenGL's initial 1. The renderer draws those
     lines from the soundings' positions. */
  decoration_vertices_.clear();
  decoration_commands_.clear();
  bool inserted = false;
  for (int c = 0; c < batch_.num_commands; c++) {
    struct mbv_draw_command command = batch_.commands[c];
    if (profiles && !inserted && command.kind == MBV_DRAW_SLOT && command.primitive == MBV_DRAW_SLOT_SOUNDINGS) {
      struct mbv_draw_command lines = command;
      lines.primitive = kSlotProfileLines;
      lines.first = static_cast<int>(decoration_vertices_.size());
      lines.count = 0;
      lines.line_width = 1.0f;
      lines.point_size = 1.0f;
      decoration_commands_.push_back(lines);
      inserted = true;
    }
    if (command.kind == MBV_DRAW_PRIMITIVE) {
      const int first = command.first;
      command.first = static_cast<int>(decoration_vertices_.size());
      decoration_vertices_.insert(decoration_vertices_.end(), batch_.vertices + first,
                                  batch_.vertices + first + command.count);
    }
    else {
      command.first = command.kind == MBV_DRAW_MARKERS ? command.first : static_cast<int>(decoration_vertices_.size());
    }
    decoration_commands_.push_back(command);
  }
  mbv_draw_batch_init(&decorations_);
  decorations_.vertices = decoration_vertices_.data();
  decorations_.num_vertices = static_cast<int>(decoration_vertices_.size());
  decorations_.commands = decoration_commands_.data();
  decorations_.num_commands = static_cast<int>(decoration_commands_.size());
  /* the drawing has no markers; were there any, their shapes and instances
     are the batch's own */
  decorations_.shapes = batch_.shapes;
  decorations_.num_shapes = batch_.num_shapes;
  decorations_.instances = batch_.instances;
  decorations_.num_instances = batch_.num_instances;
  decorations_.failed = batch_.failed;
}

bool SoundingsFrame::begin(bool continued, int width, int height, SoundingsInput *input) {
  fill_ms_ = 0.0;
  marks_ms_ = 0.0;
  size_core(width, height);
  *input = SoundingsInput();
  input->frame.drag = drag_;

  const Clock::time_point start = Clock::now();
  int error = MB_ERROR_NO_ERROR;
  int count = 0;
  mb3dsoundings_getcount(0, &count, &error);
  uint64_t marks[3] = {};
  mb3dsoundings_getmarks(0, &marks[0], &marks[1], &marks[2], &error);
  marks_ms_ += milliseconds(start, Clock::now());

  /* Nothing is drawn without soundings, and nothing is read: after Dismiss
     the count is 0 while the information highlight of the drawing would
     read the released array. */
  bool ok = true;
  if (count <= 0) {
    requested_ = false;
    mbv_draw_batch_clear(&batch_);
    decorate(false);
    count_ = 0;
    input->position = marks[0];
    input->colour = marks[1];
    input->mask = marks[2];
    return true;
  }

  /* A frame that only continues uploads reuses the batch while nothing
     changed; any other fills, as paintGL() draws in every paint. */
  const bool reuse = continued && !resized_ && !requested_ && fills_ > 0 && count == count_ &&
                     std::equal(marks, marks + 3, marks_);
  bool filled = false;
  if (!reuse) {
    filled = fill();
    ok = filled;
    if (filled) {
      count_ = count;
      std::copy(marks, marks + 3, marks_);
    }
  }

  const Clock::time_point read = Clock::now();
  input->frame.batch = ok || fills_ > 0 ? &decorations_ : nullptr;
  input->frame.filled = filled;
  double projection[16];
  double modelview[16];
  mbvq_c_soundings_camera(projection, modelview);
  multiply(projection, modelview, input->frame.camera);
  std::copy(projection, projection + 16, input->frame.projection);
  input->count = count;
  input->position = marks[0];
  input->colour = marks[1];
  input->mask = marks[2];
  struct mbvq_soundings_state state;
  mbvq_c_soundings_state(&state);
  input->profiles = state.profiles;
  marks_ms_ += milliseconds(read, Clock::now());
  return ok;
}

namespace {

/* the soundings are read in parts of up to kReadPart, which end where the
   renderer's chunks end; kReadThread of them (about 0.5 ms of work) are worth
   a thread */
constexpr int kReadPart = 8192;
constexpr size_t kReadThread = 131072;
struct ReadPart {
  int first;
  int count;
  int chunk;
  bool changed;
};

/* whether the core still has count soundings */
bool have_soundings(int count) {
  int n = 0;
  int error = MB_ERROR_NO_ERROR;
  return count > 0 && mb3dsoundings_getcount(0, &n, &error) == MB_SUCCESS && n == count;
}

/* The parts of count soundings to read again: those with a colour changed
   after the mark since (0: all parts). What is read of a sounding depends on
   its next reach soundings too. */
std::vector<ReadPart> parts_changed(int count, int chunk, uint64_t since, int reach) {
  std::vector<ReadPart> parts;
  for (int first = 0; first < count;) {
    const int n = std::min({kReadPart, chunk - first % chunk, count - first});
    uint64_t version = 0;
    int error = MB_ERROR_NO_ERROR;
    if (since == 0 ||
        mb3dsoundings_getversion(0, first, std::min(n + reach, count - first), &version, &error) != MB_SUCCESS ||
        version > since)
      parts.push_back({first, n, first / chunk, false});
    first += n;
  }
  return parts;
}

/* the parts read by read(first, count, out), Values values of data for a
   sounding; changed for the chunks (SoundingsFrame::positions); returns the
   number of soundings read */
template <int Values, typename Value, typename Read>
int read_parts(std::vector<ReadPart> parts, int count, int chunk, const Read &read, Value *data,
               std::vector<unsigned char> *changed) {
  struct Work {
    ReadPart *parts;
    const Read *read;
    Value *data;
  } work = {parts.data(), &read, data};
  int soundings = 0;
  for (const ReadPart &part : parts)
    soundings += part.count;
  mbv_ui_run_parts(
      mbv_ui_threads(static_cast<size_t>(soundings), kReadThread), static_cast<int>(parts.size()),
      [](void *context, int i, int) {
        const Work &w = *static_cast<const Work *>(context);
        ReadPart &part = w.parts[i];
        Value now[Values * kReadPart];
        (*w.read)(part.first, part.count, now);
        Value *const held = w.data + Values * static_cast<size_t>(part.first);
        const size_t bytes = Values * sizeof(Value) * static_cast<size_t>(part.count);
        part.changed = std::memcmp(held, now, bytes) != 0;
        if (part.changed)
          std::memcpy(held, now, bytes);
      },
      &work);
  changed->assign(static_cast<size_t>((count - 1) / chunk) + 1, 0);
  for (const ReadPart &part : parts)
    if (part.changed)
      (*changed)[static_cast<size_t>(part.chunk)] = 1;
  return soundings;
}

}  // namespace

int SoundingsFrame::positions(int count, int chunk, std::vector<float> *xyz,
                              std::vector<unsigned char> *changed) const {
  if (!have_soundings(count))
    return -1;
  xyz->resize(3 * static_cast<size_t>(count));
  const auto read = [](int first, int n, float *out) { mb3dsoundings_positions_part(first, n, out); };
  return read_parts<3>(parts_changed(count, chunk, 0, 0), count, chunk, read, xyz->data(), changed);
}

int SoundingsFrame::colours(int count, int chunk, uint64_t since, std::vector<unsigned char> *rgba,
                            std::vector<unsigned char> *changed) const {
  double range[2] = {};
  int error = MB_ERROR_NO_ERROR;
  if (!have_soundings(count) || mb3dsoundings_colors_range(0, range, &error) != MB_SUCCESS)
    return -1;
  if (rgba->size() != 4 * static_cast<size_t>(count))
    since = 0;
  rgba->resize(4 * static_cast<size_t>(count));
  const auto read = [&range](int first, int n, unsigned char *out) { mb3dsoundings_colors_part(range, first, n, out); };
  return read_parts<4>(parts_changed(count, chunk, since, 0), count, chunk, read, rgba->data(), changed);
}

int SoundingsFrame::pairs(int count, int chunk, uint64_t since, std::vector<unsigned char> *kinds,
                          std::vector<unsigned char> *changed) const {
  if (!have_soundings(count))
    return -1;
  struct mbvq_soundings_state state;
  mbvq_c_soundings_state(&state);
  if (state.profiles == MBVQ_SDG_PROFILES_NONE) {
    /* none: read from nothing, changed where there were some */
    changed->assign(static_cast<size_t>((count - 1) / chunk) + 1, 0);
    for (size_t c = 0; c < changed->size(); c++) {
      const size_t first = std::min(kinds->size(), c * static_cast<size_t>(chunk));
      const size_t end = std::min(kinds->size(), first + static_cast<size_t>(chunk));
      (*changed)[c] = std::any_of(kinds->begin() + static_cast<std::ptrdiff_t>(first),
                                  kinds->begin() + static_cast<std::ptrdiff_t>(end),
                                  [](unsigned char kind) { return kind != MBVQ_SDG_PAIR_NONE; });
    }
    kinds->clear();
    return 0;
  }
  if (kinds->size() != static_cast<size_t>(count))
    since = 0;
  kinds->resize(static_cast<size_t>(count), MBVQ_SDG_PAIR_NONE);
  const auto read = [](int first, int n, unsigned char *out) { mbvq_c_soundings_pairs(first, n, out); };
  /* the pair of a part's last sounding depends on the next one too */
  return read_parts<1>(parts_changed(count, chunk, since, 1), count, chunk, read, kinds->data(), changed);
}

}  // namespace rhi
}  // namespace mbvq
