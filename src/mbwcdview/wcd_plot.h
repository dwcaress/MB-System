/*--------------------------------------------------------------------
 *    The MB-system:  wcd_plot.h  1/11/2026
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
 * Plot of one water column swath: the amplitude cells are drawn as a triangle mesh
 * on their (ray traced or straight) positions, coloured through a colour map
 * texture, with QRhi (wcd_swath_rhi.h) or with OpenGL (SwathGL); axes, colour bar,
 * soundings and the water column bottom line are drawn with QPainter on top. Used
 * by the window (WcdView) and for image files (render(), also without a window).
 */

#ifndef MBWCDVIEW_WCD_PLOT_H
#define MBWCDVIEW_WCD_PLOT_H

#include <memory>
#include <vector>

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QRect>
#include <QRectF>
#include <QString>

#include "wcd_palette.h"

#ifdef MBWCD_HAVE_GL
#include <QOpenGLFunctions>

class QOpenGLBuffer;
class QOpenGLShaderProgram;
class QOpenGLTexture;
#endif

class QWidget;

/* of the library mbrenderer (src/mbview-qt/mbvq.h, mbvq_choice.h), only declared here, so that a file that includes
   this header needs no include directory of it */
namespace mbvq {
struct RendererOption;
struct StartDecision;
enum class RhiApi;
}  // namespace mbvq

namespace wcd {

class LassoEditor;

/* The renderer of the swath: one choice per process, made with the library mbrenderer (mbvq_choice.h) in the order
   of mbview-qt's (mbvq.h). take_renderer_option() first in main(); choose_renderer() before the QApplication, where
   a swath is drawn: --renderer, else MB_RENDERER, else this build's default (QRhi where it is built), check_follows
   where the window follows; check_renderer() after the QApplication and before any widget: the QRhi API that can
   draw here, else the action Exit with one line and *status 14 (mbwcdview never starts again with
   --renderer=legacy-gl). The views ask use_rhi() and rhi_api(); a host that never chose draws with QRhi where it
   is built, unless MB_RENDERER=legacy-gl (read once) asks for OpenGL where that is built too. The choice is
   mbwcdview's own, so a host with mbwcdview's widgets and mbview-qt's views keeps two process-wide choices
   (mbview-qt's is in mbvq.h), which can differ: Qt composes one window with one API only, so in one window the
   view whose API differs would stay empty; no host does so today. */
mbvq::RendererOption take_renderer_option(int *argc, char **argv);
void choose_renderer(const mbvq::RendererOption &option, bool check_follows);
mbvq::StartDecision check_renderer(const mbvq::RendererOption &option, int verbose, int *status);
bool use_rhi();
/* the API of the QRhi view: the one named or confirmed by the check, else Default (the platform's: Metal on macOS,
   Direct3D 11 on Windows, OpenGL elsewhere) */
mbvq::RhiApi rhi_api();
/* For the program, after its window is made, as mbview-qt's programs do (mbvq.h): with a parent, the first
   renderFailed after the call (the window of a QRhi swath view has no QRhi for it) brings one non-modal message over
   the parent, once per process and after the paint or grab, that says what to do instead (start again with
   --renderer=legacy-gl where the legacy OpenGL drawing is built; otherwise that this build has none). The parent is
   held weakly: nothing is shown once it is deleted, and nullptr clears it. Without one (the default: hosts and tests)
   a view that cannot be drawn shows only its label and the one line on stderr. */
void set_failure_parent(QWidget *parent);
/* the QRhi swath view's side: whether this failure brings the message (a parent is set, and no message was queued or
   shown), and the message itself, queued outside the paint; api names the view's graphics API */
bool claim_failure_message();
void show_failure_message(const QString &api);
#ifdef MBWCD_HAVE_RHI
/* for tests: of the buffers and textures that the QRhi drawing makes after this call, the n-th counts as one that the
   graphics card had no memory for (1: the next one, 0: none) */
void fail_rhi_memory(int n);
#endif

/* axis ticks: spacing 1, 2 or 5 x 10^n giving about n ticks over span, and their labels */
double tick_step(double span, int n);
QString tick_label(double v, double step);

struct Sounding {
  double across, depth;
  QColor color;
  bool filled;
};

/* everything drawn for one swath */
struct PlotData {
  int nbeams = 0, nsamples = 0;
  std::vector<float> across, depth, amplitude;     // nbeams x nsamples, NaN = nothing to draw
  std::vector<double> detect_across, detect_depth;  // water column bottom detections
  std::vector<Sounding> soundings;
  bool show_wc_bottom = false;
  QString ylabel = "Depth (m)";
};

#ifdef MBWCD_HAVE_GL
/* OpenGL resources of the mesh in one context */
class SwathGL : protected QOpenGLFunctions {
 public:
  SwathGL();
  ~SwathGL();
  void init();
  void upload(const std::vector<float> &vertices, const std::vector<unsigned int> &indices);
  void setPalette(Palette palette);  // with the context current
  /* draw into the current viewport; transform maps data (across, depth) to normalized coordinates */
  void draw(float sx, float ox, float sz, float oz, float vmin, float vmax);

 private:
  std::unique_ptr<QOpenGLShaderProgram> program_;
  std::unique_ptr<QOpenGLBuffer> vbo_, ibo_;
  std::unique_ptr<QOpenGLTexture> lut_;
  Palette palette_ = Palette::Viridis;
  int nindices_ = 0;
};
#endif

class WcdPlot {
 public:
  void setData(PlotData data);
  void setColorRange(double vmin, double vmax);
  void setDepthWindow(double dmin, double dmax);
  void setAcrossMax(double xmax);  // 0: from the data
  /* true: the same metres per pixel across and down (1:1), the axis with pixels to spare showing more; false:
     each axis fills the image area */
  void setEqualScale(bool equal) { equal_scale_ = equal; }
  bool equalScale() const { return equal_scale_; }
  void setPalette(Palette palette) { palette_ = palette; }
  Palette palette() const { return palette_; }
  /* beams (rows of the swath) first .. last are in the curtain's range; the others are dimmed and
     the two boundary beams drawn. last -1: to the last beam */
  void setBeamRange(int first, int last);
  bool inBeamRange(int row) const { return row >= first_beam_ && (last_beam_ < 0 || row <= last_beam_); }
  const PlotData &data() const { return data_; }

  /* image area inside a widget/image of the given size (logical pixels) */
  QRectF plotRect(const QSize &size) const;
  bool toData(const QPointF &pixel, const QSize &size, double &across, double &depth) const;
  /* as toData, for a pixel outside of the image area that of the nearest edge */
  void toDataClamped(const QPointF &pixel, const QSize &size, double &across, double &depth) const;
  QPointF toPixel(double across, double depth, const QSize &size) const;
  /* the lasso drawn over the plot, nullptr none */
  void setLasso(const LassoEditor *lasso) { lasso_ = lasso; }

  /* mesh for SwathGL::upload() and SwathRhi::upload(); changes with the data and the depth window */
  bool meshChanged() const { return mesh_dirty_; }
  void requestMesh() { mesh_dirty_ = true; }  // a new OpenGL context or QRhi has no mesh yet
  /* on nthreads threads, or on as many as the work is worth (0) */
  void buildMesh(std::vector<float> &vertices, std::vector<unsigned int> &indices, int nthreads = 0);

  /* the image area in device pixels, from the bottom left corner as OpenGL and QRhi count */
  QRect deviceViewport(const QSize &size, double dpr) const;
  /* data (across, depth) to normalized device coordinates: across * sx + ox, depth * sz + oz */
  void deviceTransform(const QSize &size, float &sx, float &ox, float &sz, float &oz) const;
  double colorMin() const { return vmin_; }
  double colorMax() const { return vmax_; }

#ifdef MBWCD_HAVE_GL
  void drawGL(SwathGL &gl, const QSize &size, double dpr);
#endif
  void drawOverlay(QPainter &painter, const QSize &size, const QString &caption = QString()) const;

  /* image of the plot (no window needed) at size x scale pixels */
  QImage render(const QSize &size, double scale, const QString &caption) const;

 private:
  void updateView();
  /* the across and depth shown in the image area of a widget/image of the given size */
  struct ViewRange {
    double x0, x1, z0, z1;
  };
  ViewRange viewRange(const QSize &size) const;
  PlotData data_;
  double vmin_ = -60.0, vmax_ = 0.0;
  double dmin_ = 0.0, dmax_ = 1.0e5;
  double xmax_ = 0.0;
  Palette palette_ = Palette::Viridis;
  int first_beam_ = 0, last_beam_ = -1;
  double view_x0_ = -1.0, view_x1_ = 1.0, view_z0_ = 0.0, view_z1_ = 1.0;  // the data's extent
  bool equal_scale_ = true;
  bool mesh_dirty_ = true;
  const LassoEditor *lasso_ = nullptr;
};

}  // namespace wcd

#endif
