/*--------------------------------------------------------------------
 *    The MB-system:  mbwcdview_window_test.cc  9/11/2026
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
 * Drives the window of mbwcdview: opening files, moving between pings with the
 * slider, keys and wheel, the check boxes, picking and replay. It needs no
 * OpenGL: it reads what is drawn from the data of the plot. Before that it
 * checks the rays and the mesh of a swath, on one thread and on several.
 * Arguments: the .kmall file of a line with its .kmwcd beside it, and a
 * directory to write in.
 */

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QRadioButton>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSemaphore>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextStream>
#include <QThread>
#include <QToolButton>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "WcdView.h"
#include "mb_define.h"
#include "mb_status.h"
#include "wcd_curtain_view.h"
#include "wcd_export3d_dialog.h"
#include "wcd_plot.h"
#include "wcd_raytrace.h"
#include "wcd_scene.h"
#include "wcd_threads.h"
#include "wcd_window.h"

#ifdef MBWCD_HAVE_RHI
#include <QMessageBox>
#include <QRhiWidget>

#include "mbvq_choice.h"
#include "mbvq_rhi_view.h"

namespace wcd {
/* as in wcd_swath_rhi.h, which needs Qt's private headers */
bool render_swath_rhi(const WcdPlot &plot, const QSize &size, double scale, QImage &image);
}  // namespace wcd
#endif

namespace {

int checks = 0, failures = 0;

#define CHECK(condition)                                  \
  do {                                                    \
    checks++;                                             \
    if (!(condition)) {                                   \
      failures++;                                         \
      printf("FAIL line %d: %s\n", __LINE__, #condition); \
    }                                                     \
  } while (0)

/* ends the test when a check makes no progress for 10 s: threads that trace rays in one model can go on for ever */
class Watchdog {
 public:
  explicit Watchdog(const char *what)
      : thread_([this, what] {
          while (rounds_.tryAcquire(1, 10000))
            if (done_)
              return;
          printf("FAIL: %s: no progress for 10 s\n", what);
          fflush(stdout);
          std::_Exit(1);
        }) {}
  ~Watchdog() {
    done_ = true;
    rounds_.release();
    thread_.join();
  }
  void progress() { rounds_.release(); }

 private:
  QSemaphore rounds_;
  std::atomic<bool> done_{false};
  std::thread thread_;
};

void wait(int ms) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms)
    QApplication::processEvents(QEventLoop::AllEvents, 10);
}

/* waits until the condition holds, at most the given time; whether it holds */
template <typename Condition>
bool wait_for(Condition condition, int ms) {
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < ms)
    QApplication::processEvents(QEventLoop::AllEvents, 10);
  return condition();
}

QCheckBox *box(QWidget &w, const QString &text) {
  for (QCheckBox *b : w.findChildren<QCheckBox *>())
    if (b->text() == text)
      return b;
  return nullptr;
}

QPushButton *button(QWidget &w, const QString &text) {
  for (QPushButton *b : w.findChildren<QPushButton *>())
    if (b->text() == text)
      return b;
  return nullptr;
}

bool has_label(QWidget &w, const QString &text) {
  for (QLabel *l : w.findChildren<QLabel *>())
    if (l->text() == text)
      return true;
  return false;
}

/* whether a number box has room at its least width for every number of its range, whose digits can be wider than those
   of the range's ends, which the box's own hint is made for; to a pixel, as a font can set some digits closer together */
bool has_room(const QAbstractSpinBox *box, double minimum, double maximum, int decimals) {
  const QFontMetricsF metrics(box->fontMetrics());
  const auto width = [&](double v) { return metrics.horizontalAdvance(QString::number(v, 'f', decimals)); };
  const double ends = std::max(width(minimum), width(maximum));
  double widest = ends;
  for (double v = minimum; v < maximum; v += decimals > 0 ? 0.1 : 1.0)
    widest = std::max(widest, width(v));
  return box->minimumWidth() + 1 >= box->sizeHint().width() + widest - ends;
}

QString meta_text(QWidget &w) {
  for (QLabel *l : w.findChildren<QLabel *>())
    if (l->wordWrap())
      return l->text();
  return QString();
}

void key(QWidget &w, int code) {
  QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
  QApplication::sendEvent(&w, &event);
}

void mouse(QWidget *target, QEvent::Type type, const QPointF &pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
  const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
  QMouseEvent event(type, pos, target->mapToGlobal(pos), button, buttons, modifiers);
  QApplication::sendEvent(target, &event);
}

/* a left-button drag through the corners, in steps of a few pixels */
void drag(QWidget *target, const std::vector<QPointF> &corners, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  mouse(target, QEvent::MouseButtonPress, corners.front(), modifiers);
  for (size_t i = 1; i < corners.size(); i++)
    for (int k = 1; k <= 10; k++)
      mouse(target, QEvent::MouseMove, corners[i - 1] + (corners[i] - corners[i - 1]) * (k / 10.0), modifiers);
  mouse(target, QEvent::MouseButtonRelease, corners.back(), modifiers);
}

/* corners of a rectangle at fractions fx0 .. fx1, fz0 .. fz1 of a plot area */
std::vector<QPointF> box_corners(const QRectF &r, double fx0, double fx1, double fz0, double fz1) {
  auto at = [&](double fx, double fz) { return QPointF(r.left() + fx * r.width(), r.top() + fz * r.height()); };
  return {at(fx0, fz0), at(fx1, fz0), at(fx1, fz1), at(fx0, fz1)};
}

#ifdef MBWCD_HAVE_RHI
/* the reason of an OpenGL probe refused for 32 bit indices, on a test device */
const std::string refused =
    "Test GPU OpenGL ES 2.0 has no 32 bit indices, which need OpenGL, OpenGL ES 3.0 or OES_element_index_uint";

/* the hooks of the start-up check: the platform composes with QRhi and is the one given; the probes are scripted:
   Metal fails, OpenGL is refused or works, any other API works */
mbvq::CheckHooks hooks_for(mbvq::Platform platform, bool opengl_works) {
  mbvq::CheckHooks hooks;
  hooks.replace_rhi_platform = true;
  hooks.rhi_platform = true;
  hooks.replace_platform = true;
  hooks.platform = platform;
  hooks.probe = [opengl_works](mbvq::RhiApi api, bool) {
    mbvq::ProbeResult result;
    if (api == mbvq::RhiApi::Metal) {
      result.reason = "no Metal device";
    }
    else {
      result.made = true;
      result.works = api != mbvq::RhiApi::OpenGL || opengl_works;
      if (result.works)
        result.device = "Test GPU";
      else
        result.reason = refused;
    }
    return result;
  };
  return hooks;
}

/* a line that the check writes on stderr, printed on stdout too: mbwcdview_test.py counts it on stderr, where it
   must come once */
void expect_stderr(const std::string &line) { printf("stderr line: %s\n", line.c_str()); }

/* the swath of an image for which one of the buffers and textures gets no graphics memory (fail_rhi_memory()): the
   drawing says that it failed, and the next one is right again */
void check_image_memory(const wcd::WcdPlot &plot) {
  const QSize size(600, 400);
  QImage drawn(size, QImage::Format_ARGB32_Premultiplied);
  if (!wcd::render_swath_rhi(plot, size, 1.0, drawn)) {
    /* Linux with the offscreen platform */
    printf("no QRhi without a window: the images without graphics memory are not checked\n");
    return;
  }
  /* the image's texture, the transform, the colours, the vertices and the indices */
  for (int n = 1; n <= 5; n++) {
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    wcd::fail_rhi_memory(n);
    CHECK(!wcd::render_swath_rhi(plot, size, 1.0, image));
    CHECK(wcd::render_swath_rhi(plot, size, 1.0, image) && image == drawn);
  }
  wcd::fail_rhi_memory(0);
}

/* the name of a view's API in the texts of a swath that cannot be drawn (wcd_view_rhi.cc) */
QString api_name(QRhiWidget::Api api) {
  switch (api) {
  case QRhiWidget::Api::Null:
    return "Null";
  case QRhiWidget::Api::OpenGL:
    return "OpenGL";
  case QRhiWidget::Api::Metal:
    return "Metal";
  case QRhiWidget::Api::Vulkan:
    return "Vulkan";
  case QRhiWidget::Api::Direct3D11:
    return "Direct3D 11";
  case QRhiWidget::Api::Direct3D12:
    return "Direct3D 12";
  }
  return "QRhi";
}

/* mbwcdview's start-up check (wcd_plot.h) with the test hooks, before the first widget: once a top-level widget
   exists, the check checks nothing */
void check_start_up(int argc, char **argv) {
  /* the choice --renderer=auto, QRhi with the platform's API, and an argument copy, which the check drops:
     mbwcdview never starts again */
  mbvq::RendererOption option;
  option.given = true;
  option.value = "auto";
  option.arguments.assign(argv, argv + argc);
  wcd::choose_renderer(option, true);
  CHECK(wcd::use_rhi() && wcd::rhi_api() == mbvq::RhiApi::Default);

  /* no API works: the action Exit, status 14 and one line, never a restart */
  struct ExitCase {
    mbvq::Platform platform;
    bool opengl_works;
    std::string line;
  };
  const std::string cannot = "mbwcdview: the swath cannot be drawn here: QRhi cannot draw (";
  const std::string end = " (--renderer=<api> draws with that API without this check)";
#ifdef MBWCD_HAVE_GL
  const std::string tail = "), and this program cannot start again by itself; --renderer=legacy-gl draws with OpenGL";
  const std::string m9 = "mbwcdview: the swath cannot be drawn: Metal cannot start on this Mac (no Metal device); "
                         "--renderer=legacy-gl draws it with OpenGL";
#else
  const std::string tail = "), and this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
  const std::string m9 = "mbwcdview: the swath cannot be drawn: Metal cannot start on this Mac (no Metal device); "
                         "this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
#endif
  std::vector<ExitCase> exits;
  /* an Intel Mac whose Metal fails; with the OpenGL drawing one OpenGL probe follows, whose failure list leaves
     it out where it works; Metal is possible on Apple only */
#if defined(__APPLE__) && defined(MBWCD_HAVE_GL)
  exits.push_back({mbvq::Platform::IntelMac, false, cannot + "Metal: no Metal device; OpenGL: " + refused + tail + end});
  exits.push_back({mbvq::Platform::IntelMac, true, cannot + "Metal: no Metal device" + tail + end});
#elif defined(__APPLE__)
  exits.push_back({mbvq::Platform::IntelMac, false, cannot + "Metal: no Metal device" + tail + end});
#elif defined(MBWCD_HAVE_GL)
  exits.push_back({mbvq::Platform::IntelMac, false, cannot + "OpenGL: " + refused + tail + end});
#else
  exits.push_back({mbvq::Platform::IntelMac, false, cannot + "no API of this platform is possible here" + tail + end});
#endif
  /* Apple Silicon whose Metal fails: never an OpenGL probe */
  exits.push_back({mbvq::Platform::AppleSilicon, true, m9});
  for (const ExitCase &c : exits) {
    mbvq::set_check_hooks(hooks_for(c.platform, c.opengl_works));
    int status = 0;
    const mbvq::StartDecision decision = wcd::check_renderer(option, 0, &status);
    CHECK(decision.action == mbvq::StartAction::Exit && status == 14);
    CHECK(decision.line == c.line);
    if (decision.line != c.line)
      printf("  the line: %s\n  expected: %s\n", decision.line.c_str(), c.line.c_str());
    bool opengl_probed = false;
    for (const mbvq::ProbeResult &probe : decision.probes)
      opengl_probed = opengl_probed || probe.api == mbvq::RhiApi::OpenGL;
    CHECK(c.platform != mbvq::Platform::AppleSilicon || !opengl_probed);
    CHECK(wcd::use_rhi() && wcd::rhi_api() == mbvq::RhiApi::Default);
    expect_stderr(c.line);
  }

  /* an API other than QRhiWidget's default works: the check's API, and a view made then has it (setApi()) */
#if !defined(__APPLE__) && !defined(_WIN32) && QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
  /* OpenGL, the default here, refused, then Vulkan works */
  const bool opengl_works = false;
  const mbvq::RhiApi api = mbvq::RhiApi::Vulkan;
  const QRhiWidget::Api widget_api = QRhiWidget::Api::Vulkan;
  const std::string line = "mbwcdview: QRhi cannot draw with OpenGL here (" + refused +
                           "); the swath is drawn with QRhi and Vulkan";
#else
  /* OpenGL, the first API of the Linux chain, works: on macOS and Windows not the default */
  const bool opengl_works = true;
  const mbvq::RhiApi api = mbvq::RhiApi::OpenGL;
  const QRhiWidget::Api widget_api = QRhiWidget::Api::OpenGL;
  const std::string line;
#endif
  mbvq::set_check_hooks(hooks_for(mbvq::Platform::Linux, opengl_works));
  int status = 0;
  const mbvq::StartDecision decision = wcd::check_renderer(option, 0, &status);
  CHECK(decision.action == mbvq::StartAction::Draw && decision.api == api && status == 0);
  CHECK(decision.line == line);
  CHECK(wcd::rhi_api() == api);
  if (!line.empty())
    expect_stderr(line);
  {
    const std::unique_ptr<wcd::WcdView> made(new wcd::WcdView);
    auto *drawing = qobject_cast<QRhiWidget *>(made->drawingWidget());
    CHECK(made->usesRhi() && drawing != nullptr && drawing->api() == widget_api);
  }

  /* the hooks reset and the choice made again as mbwcdview makes it (MB_RENDERER), then the real check: on the
     offscreen platform, which composes without QRhi, it draws as asked, without a probe and without a line */
  mbvq::set_check_hooks(mbvq::CheckHooks());
  wcd::choose_renderer(mbvq::RendererOption(), true);
  const int calls = mbvq::check_probe_calls();
  status = 0;
  const mbvq::StartDecision real = wcd::check_renderer(mbvq::RendererOption(), 0, &status);
  CHECK(real.action == mbvq::StartAction::Draw && real.line.empty() && status == 0);
  CHECK(mbvq::check_probe_calls() == calls);
#ifdef MBWCD_HAVE_GL
  /* the choice holds: MB_RENDERER set after it changes nothing */
  const bool rhi = wcd::use_rhi();
  const bool set = qEnvironmentVariableIsSet("MB_RENDERER");
  const QByteArray value = qgetenv("MB_RENDERER");
  qputenv("MB_RENDERER", "legacy-gl");
  CHECK(wcd::use_rhi() == rhi);
  if (set)
    qputenv("MB_RENDERER", value);
  else
    qunsetenv("MB_RENDERER");
#endif
}
#endif

/* The rays and the mesh of a swath, which its beams share out over threads. The sound speed rises by 0.1 m/s per m:
   a ray is an arc of a circle, with a known position at any time, and those of the outer beams turn back up */
void check_swath() {
  Watchdog watchdog("the rays and the mesh of a swath");
  std::string message;

  /* the sound speed at a depth, whatever the depth before: 1500 and 1480 m/s in turns every 10 m */
  wcd::Svp zigzag;
  for (int k = 0; k <= 10; k++) {
    zigzag.depth.push_back(10.0 * k);
    zigzag.velocity.push_back(k % 2 == 0 ? 1500.0 : 1480.0);
  }
  wcd::RayModel model;
  CHECK(model.init(zigzag, &message));
  size_t node = 1;
  for (const double depth : {5.0, 65.0, 12.0, 98.0, 44.0, 0.0, 100.0, 31.0}) {
    const double down = std::fmod(depth, 20.0) / 10.0;
    CHECK(std::fabs(model.speed_at(depth, node) - (1480.0 + 20.0 * std::fabs(1.0 - down))) < 1.0e-9);
  }

  const double speed = 1500.0, gradient = 0.1, draft = 100.0, interval = 0.005;
  const int nbeams = 240, nsamples = 400, detection = 100;
  wcd::Svp svp;
  for (int depth = 0; depth <= 3000; depth += 2) {
    svp.depth.push_back(depth);
    svp.velocity.push_back(speed + gradient * depth);
  }
  wcd::WcPing ping;
  std::vector<int> beams;
  for (int b = 0; b < nbeams; b++) {
    beams.push_back(b);
    ping.angle_across.push_back(0.75 * (b - 0.5 * (nbeams - 1)));
    ping.angle_along.push_back(0.0);
    ping.sample_interval.push_back(interval);
    ping.start_sample.push_back(0);
    ping.nsamples.push_back(nsamples);
    ping.detect_sample.push_back(detection);
    ping.soundspeed.push_back(speed + gradient * draft);
  }
  /* part of the cores is left to other programs, and little work gets less threads */
  const int most_threads = std::min(mbvq_cores_used(QThread::idealThreadCount()), wcd::THREADS_MAX);
  CHECK(wcd::thread_count(1000000, 1) == most_threads && wcd::thread_count(39, 10) == std::min(3, most_threads) &&
        wcd::thread_count(0, 10) == 1);
  wcd::RayModels one(1), three(3), eight(8), any;
  wcd::SwathGeometry g, other;
  CHECK(wcd::swath_geometry(ping, beams, nsamples, draft, &svp, one, g, &message) && g.traced);
  double most = 0.0;  // m, from the arc
  for (int b = 0; b < nbeams; b++) {
    const double angle = DTR * ping.angle_across[b];
    const double radius = (speed + gradient * draft) / (gradient * std::sin(std::fabs(angle)));
    const auto distance = [&](double t, double x, double z) {
      const double end = 2.0 * std::atan(std::tan(0.5 * std::fabs(angle)) * std::exp(gradient * t));
      return std::hypot(x - std::copysign(radius * (std::cos(angle) - std::cos(end)), angle),
                        z - draft - radius * (std::sin(end) - std::sin(std::fabs(angle))));
    };
    for (int k = 0; k < nsamples; k++) {
      const size_t i = (size_t)b * nsamples + k;
      const double d = distance(0.5 * k * interval, g.across[i], g.depth[i]);
      most = d <= most ? most : d;  // NaN stays
    }
    const double d = distance(0.5 * detection * interval, g.detect_across[b], g.detect_depth[b]);
    most = d <= most ? most : d;
  }
  printf("rays: at most %.3f m from their arcs\n", most);
  CHECK(most < 0.1);

  /* the same positions with any number of threads, as bytes: NaN marks the samples without a position */
  const auto bytes = [](const auto &v) {
    return QByteArray(reinterpret_cast<const char *>(v.data()), (int)(v.size() * sizeof(v[0])));
  };
  const auto positions = [&](const wcd::SwathGeometry &swath) {
    return bytes(swath.across) + bytes(swath.depth) + bytes(swath.detect_across) + bytes(swath.detect_depth);
  };
  int other_positions = 0;
  for (int round = 0; round < 5; round++) {
    for (wcd::RayModels *models : {&three, &eight, &any}) {
      wcd::swath_geometry(ping, beams, nsamples, draft, &svp, *models, other, &message);
      other_positions += positions(other) != positions(g);
    }
    watchdog.progress();
  }
  CHECK(other_positions == 0);

  /* the mesh: two triangles between every four samples, then with holes; the same with any number of threads */
  wcd::PlotData data;
  data.nbeams = nbeams;
  data.nsamples = nsamples;
  data.across = g.across;
  data.depth = g.depth;
  data.amplitude.assign(g.across.size(), -30.0f);
  int other_meshes = 0;
  for (const bool holes : {false, true}) {
    for (size_t i = 0; holes && i < data.amplitude.size(); i += 7)
      data.amplitude[i] = std::numeric_limits<float>::quiet_NaN();
    wcd::WcdPlot plot;
    plot.setData(data);
    plot.setDepthWindow(0.0, 3000.0);
    std::vector<float> vertices, other_vertices;
    std::vector<unsigned int> indices, other_indices;
    plot.buildMesh(vertices, indices, 1);
    CHECK(holes ? !indices.empty() : indices.size() == (size_t)6 * (nbeams - 1) * (nsamples - 1));
    for (const int nthreads : {3, 8, 0}) {
      plot.buildMesh(other_vertices, other_indices, nthreads);
      other_meshes += other_vertices != vertices || other_indices != indices;
    }
    watchdog.progress();
  }
  CHECK(other_meshes == 0);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 3 || argc > 5) {
    fprintf(stderr, "usage: mbwcdview_window_test file.kmall directory [single_beam.raw [sub_bottom.sgy]]\n");
    return 2;
  }
  QApplication app(argc, argv);
  const QString kmall = argv[1], dir = argv[2], raw = argc >= 4 ? argv[3] : QString();
  const QString segy = argc >= 5 ? argv[4] : QString();  // sub-bottom profiler data

  /* as mbwcdview's main() */
  int error = MB_ERROR_NO_ERROR;
  mb_mem_list_disable(0, &error);

#ifdef MBWCD_HAVE_RHI
  check_start_up(argc, argv);
#endif
  check_swath();

  wcd::WaterColumnWindow window;
  wcd::WaterColumnWidget &w = *window.editor();
  /* never shown: on a platform without OpenGL, such as offscreen, Qt 6.4 crashes showing a window that holds an OpenGL widget */
  wait(100);
  QStatusBar *status = window.statusBar();
  auto *view = window.findChild<wcd::WcdView *>();
  auto *slider = window.findChild<QSlider *>();
  /* depth, amplitude, across-track, replay rate, the slant range window, then the curtain's vertical exaggeration */
  const auto spins = window.findChildren<QDoubleSpinBox *>();
  CHECK(view != nullptr && slider != nullptr && spins.size() == 9);

  /* the swath is drawn as the choice says: with QRhi where it is built, unless MB_RENDERER=legacy-gl asks for
     OpenGL */
  CHECK(view->usesRhi() == wcd::use_rhi());
#if defined(MBWCD_HAVE_RHI) && defined(MBWCD_HAVE_GL)
  CHECK(view->usesRhi() == (qgetenv("MB_RENDERER") != "legacy-gl"));
#elif defined(MBWCD_HAVE_RHI)
  CHECK(view->usesRhi());
#else
  CHECK(!view->usesRhi());
#endif

  /* nothing open */
  CHECK(window.windowTitle().startsWith("mbwcdview"));
  CHECK(status->currentMessage() == "Ready");
  CHECK(has_label(window, "No file loaded"));
  CHECK(!w.busy() && !w.loaded());
  CHECK(!w.saveImage(dir + "/empty.png"));
  CHECK(w.pick(0.0, 100.0).isEmpty());
  CHECK(status->currentMessage().startsWith("Nothing to pick"));

  /* a file that cannot be read */
  CHECK(w.openFile(dir + "/missing.kmall"));
  CHECK(w.busy());
  w.waitUntilIdle();
  CHECK(!w.busy() && !w.loaded());
  CHECK(status->currentMessage().startsWith("Cannot read missing.kmall"));

  /* a line, loaded in the background with the controls off */
  CHECK(w.openFile(kmall));
  CHECK(w.busy());
  CHECK(!slider->isEnabled() && !button(window, "Save Image")->isEnabled());
  CHECK(!w.openFile(kmall));
  w.waitUntilIdle();
  CHECK(!w.busy() && w.loaded());
  CHECK(slider->isEnabled() && button(window, "Save Image")->isEnabled());
  const int last = slider->maximum();
  CHECK(last > 2);
  CHECK(slider->value() == 0);
  const QString name = QFileInfo(kmall).fileName();
  CHECK(has_label(window, name));
  CHECK(has_label(window, QString("0 / %1").arg(last)));
  CHECK(!view->plot().data().across.empty());
  {
    /* the fill value is no data only before the first echo of a beam: synth_kmall starts every
       beam with 2 fill samples (NFILL) and puts one more at sample 12 of beam 1 (INNER_FILL),
       which is drawn with the lowest colour */
    const wcd::PlotData &d = view->plot().data();
    bool leading = d.nbeams > 1 && d.nsamples > 12;
    for (int b = 0; leading && b < d.nbeams; b++)
      leading = !std::isfinite(d.amplitude[(size_t)b * d.nsamples]) &&
                !std::isfinite(d.amplitude[(size_t)b * d.nsamples + 1]) &&
                std::isfinite(d.amplitude[(size_t)b * d.nsamples + 2]);
    CHECK(leading);
    CHECK(d.nsamples > 12 && std::fabs(d.amplitude[(size_t)d.nsamples + 12] + 94.0f) < 0.01f);
  }
  CHECK(box(window, "Ray trace (SVP)")->isEnabled() && box(window, "Ray trace (SVP)")->isChecked());
  CHECK(spins[2]->value() == spins[2]->minimum() && spins[3]->value() == spins[3]->maximum());
  CHECK(spins[0]->value() == 0.0 && spins[1]->value() > 0.0);
  /* depth, amplitude, across-track and slant range */
  for (const int i : {0, 1, 2, 3, 4, 6, 7})
    CHECK(has_room(spins[i], spins[i]->minimum(), spins[i]->maximum(), spins[i]->decimals()));
  wait(1100);
  CHECK(status->currentMessage().startsWith("Nav summary"));

  /* between the pings */
  const QString first_meta = meta_text(window);
  CHECK(!first_meta.isEmpty());
  w.setStep(1);
  CHECK(slider->value() == 1);
  CHECK(has_label(window, QString("1 / %1").arg(last)));
  CHECK(meta_text(window) != first_meta);
  key(w, Qt::Key_Right);
  CHECK(slider->value() == 2);
  key(w, Qt::Key_Left);
  key(w, Qt::Key_Left);
  CHECK(slider->value() == 0);
  key(w, Qt::Key_Left);
  CHECK(slider->value() == 0);
  w.setStep(last);
  key(w, Qt::Key_Right);
  CHECK(slider->value() == last);
  w.setStep(0);
  {
    QWheelEvent up(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(slider, &up);
    CHECK(slider->value() == 1);
    QWheelEvent down(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(slider, &down);
    CHECK(slider->value() == 0);
  }
  w.showPing(2);
  CHECK(slider->value() > 1);

  /* what the check boxes draw */
  w.setStep(0);
  CHECK(view->plot().data().soundings.empty());
  box(window, "Bottom")->click();
  CHECK(!view->plot().data().soundings.empty());
  box(window, "Bottom")->click();
  CHECK(view->plot().data().soundings.empty());
  CHECK(!view->plot().data().show_wc_bottom);
  box(window, "WC bottom")->click();
  CHECK(view->plot().data().show_wc_bottom);
  box(window, "WC bottom")->click();

  /* the wedge view at 1:1 (the default): the same metres per pixel across and down at any size, the data's
     extent inside the image area, the top of the depth window at its top; 1:1 off: each axis fills it */
  {
    CHECK(box(window, "1:1")->isChecked() && view->plot().equalScale());
    const wcd::PlotData &d = view->plot().data();
    double x0 = 1.0e30, x1 = -1.0e30, z1 = -1.0e30;
    for (size_t i = 0; i < d.amplitude.size(); i++)
      if (std::isfinite(d.amplitude[i]) && std::isfinite(d.across[i]) && std::isfinite(d.depth[i])) {
        x0 = std::min(x0, (double)d.across[i]);
        x1 = std::max(x1, (double)d.across[i]);
        z1 = std::max(z1, (double)d.depth[i]);
      }
    CHECK(x1 > x0);
    const double z0 = 0.0;  // the depth window's top (no window set)
    for (const QSize size : {QSize(1200, 400), QSize(400, 1200), QSize(800, 600)}) {
      const wcd::WcdPlot &plot = view->plot();
      const QRectF r = plot.plotRect(size);
      const QPointF a = plot.toPixel(0.5 * (x0 + x1), 0.5 * z1, size);
      const QPointF across = plot.toPixel(0.5 * (x0 + x1) + 10.0, 0.5 * z1, size);
      const QPointF down = plot.toPixel(0.5 * (x0 + x1), 0.5 * z1 + 10.0, size);
      CHECK(std::fabs((across.x() - a.x()) - (down.y() - a.y())) < 1.0e-6 * (across.x() - a.x()));
      CHECK(std::fabs(plot.toPixel(x0, z0, size).y() - r.top()) < 1.0e-6);
      CHECK(plot.toPixel(x0, z0, size).x() >= r.left() - 1.0e-6 && plot.toPixel(x1, z0, size).x() <= r.right() + 1.0e-6);
      CHECK(plot.toPixel(x0, z1, size).y() <= r.bottom() + 1.0e-6);
      /* the axis that limits the scale is filled exactly */
      CHECK(std::fabs(plot.toPixel(x0, z0, size).x() - r.left()) < 1.0e-6 || std::fabs(plot.toPixel(x0, z1, size).y() - r.bottom()) < 1.0e-6);
      double bx, bz;
      CHECK(plot.toData(a, size, bx, bz) && std::fabs(bx - 0.5 * (x0 + x1)) < 1.0e-6 && std::fabs(bz - 0.5 * z1) < 1.0e-6);
      /* the renderers' transform maps the data where the overlays are drawn */
      float sx, ox, sz, oz;
      plot.deviceTransform(size, sx, ox, sz, oz);
      const double nx = (0.5 * (x0 + x1) + 10.0) * sx + ox, nz = (0.5 * z1 + 10.0) * sz + oz;
      CHECK(std::fabs(r.left() + 0.5 * (nx + 1.0) * r.width() - across.x()) < 1.0e-3);
      CHECK(std::fabs(r.top() + 0.5 * (1.0 - nz) * r.height() - down.y()) < 1.0e-3);
    }
    box(window, "1:1")->click();
    CHECK(!view->plot().equalScale());
    {
      const QSize size(1200, 400);
      const wcd::WcdPlot &plot = view->plot();
      const QRectF r = plot.plotRect(size);
      CHECK(std::fabs(plot.toPixel(x0, z1, size).x() - r.left()) < 1.0e-6 && std::fabs(plot.toPixel(x1, z1, size).x() - r.right()) < 1.0e-6);
      CHECK(std::fabs(plot.toPixel(x0, z1, size).y() - r.bottom()) < 1.0e-6);
    }
    box(window, "1:1")->click();
    CHECK(view->plot().equalScale());
  }

  /* the slant range window: all by default; the boxes and the two-handle slider in step; samples outside it not
     drawn; back to all */
  {
    const auto finite = [&]() {
      const wcd::PlotData &d = view->plot().data();
      size_t n = 0;
      for (size_t i = 0; i < d.amplitude.size(); i++)
        n += std::isfinite(d.amplitude[i]) ? 1 : 0;
      return n;
    };
    wcd::RangeSlider *range_slider = nullptr;
    for (wcd::RangeSlider *s : window.findChildren<wcd::RangeSlider *>())
      if (s->toolTip().contains("distance from the transducer"))
        range_slider = s;
    CHECK(range_slider != nullptr);
    /* three rows: the depths with the across-track maximum, the amplitudes with the replay, the range with the beams */
    const auto row_of = [&window](const QString &text) {
      int row = -1, column, rows, columns;
      for (QGridLayout *grid : window.findChildren<QGridLayout *>())
        for (QLabel *label : window.findChildren<QLabel *>())
          if (label->text() == text && grid->indexOf(label) >= 0)
            grid->getItemPosition(grid->indexOf(label), &row, &column, &rows, &columns);
      return row;
    };
    CHECK(row_of("Depth Max (m):") == 0 && row_of("Across-track Max (m):") == 0);
    CHECK(row_of("Amp Max (dB):") == 1 && row_of("Replay (pings/s):") == 1);
    CHECK(row_of("Range Min (m):") == 2 && row_of("Beams:") == 2);
    CHECK(w.slantRangeMin() == 0.0 && std::isinf(w.slantRangeMax()));
    const size_t all = finite();
    w.setSlantRange(400.0, 900.0);
    CHECK(w.slantRangeMin() == 400.0 && w.slantRangeMax() == 900.0);
    CHECK(range_slider != nullptr && range_slider->lower() == 4000 && range_slider->upper() == 9000);
    const size_t kept = finite();
    CHECK(kept > 0 && kept < all);
    /* the curtain is made again from the samples in the window */
    const auto cells = [&]() {
      w.waitUntilIdle();
      size_t n = 0;
      if (w.curtain() != nullptr)
        for (const float v : w.curtain()->mean)
          n += std::isfinite(v) ? 1 : 0;
      return n;
    };
    const size_t cells_kept = cells();
    w.setSlantRange(0.0, 1.0e9);
    const size_t cells_all = cells();
    CHECK(cells_kept > 0 && cells_kept < cells_all);
    w.setSlantRange(400.0, 900.0);
    if (range_slider != nullptr) {
      emit range_slider->valuesChanged(5000, 8000);  // as a drag of the handles
      CHECK(w.slantRangeMin() == 500.0 && w.slantRangeMax() == 800.0);
      CHECK(finite() < kept);
    }
    /* a window before the first sample: nothing drawn, and the view keeps the frame of the wedge (not the
       whole depth window) */
    const QSize frame_size(800, 600);
    const QRectF frame = view->plot().plotRect(frame_size);
    double full_across, full_depth;
    w.setSlantRange(0.0, 1.0e9);
    view->plot().toDataClamped(frame.bottomRight(), frame_size, full_across, full_depth);
    w.setSlantRange(0.0, 50.0);
    CHECK(finite() == 0);
    {
      double across, depth;
      view->plot().toDataClamped(frame.bottomRight(), frame_size, across, depth);
      CHECK(std::fabs(across - full_across) < 1.0e-6 && std::fabs(depth - full_depth) < 1.0e-6);
    }
    w.setSlantRange(0.0, 1.0e9);
    CHECK(w.slantRangeMin() == 0.0 && std::isinf(w.slantRangeMax()) && finite() == all);
  }

  /* picking the cell nearest to a point */
  const wcd::PlotData &data = view->plot().data();
  size_t cell = 0;
  while (cell < data.amplitude.size() && !(std::isfinite(data.amplitude[cell]) && std::isfinite(data.across[cell]) && std::isfinite(data.depth[cell])))
    cell++;
  CHECK(cell < data.amplitude.size());
  const double x = data.across[cell], z = data.depth[cell];
  const QStringList row = w.pick(x, z);
  CHECK(row.size() == wcd::PickTable::columns.size());
  CHECK(row.size() > 3 && std::abs(row[2].toDouble() - x) < 0.01 && std::abs(row[3].toDouble() - z) < 0.01);
  /* the table opens in a floating dock */
  auto *dialog = window.findChild<QDockWidget *>();
  CHECK(dialog != nullptr && dialog->isVisible() && dialog->isFloating());
  CHECK(dialog->features() & QDockWidget::DockWidgetMovable);
  auto *pick_table = dialog->findChild<wcd::PickTable *>();
  CHECK(pick_table != nullptr);
  auto *table = dialog->findChild<QTableWidget *>();
  CHECK(table->rowCount() == 1);
  const QString picks = dir + "/picks.txt";
  CHECK(pick_table->saveText(picks));
  {
    QFile file(picks);
    CHECK(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QStringList lines = QTextStream(&file).readAll().split('\n', Qt::SkipEmptyParts);
    CHECK(lines.size() == 2 && lines[0].startsWith("Ping\tUTC"));
  }

  /* a click picks only with Pick on */
  emit view->clicked(x, z);
  CHECK(table->rowCount() == 1);
  box(window, "Pick")->click();
  emit view->clicked(x, z);
  CHECK(table->rowCount() == 2);

  /* nothing to pick outside of the depth window */
  const double dmin = spins[0]->value();
  spins[0]->setValue(spins[0]->maximum());
  CHECK(w.pick(x, z).isEmpty());
  spins[0]->setValue(dmin);

  /* closing the table empties it and stops picking */
  button(*dialog, "Close")->click();
  CHECK(table->rowCount() == 0 && !dialog->isVisible());
  CHECK(!box(window, "Pick")->isChecked());

  /* the close button of the dock stops picking and keeps the rows */
  CHECK(!w.pick(x, z).isEmpty());
  CHECK(dialog->isVisible() && table->rowCount() == 1);
  box(window, "Pick")->click();
  CHECK(box(window, "Pick")->isChecked());
  dialog->close();
  CHECK(!dialog->isVisible() && table->rowCount() == 1);
  CHECK(!box(window, "Pick")->isChecked());

  /* docked, it still takes the picks */
  dialog->setFloating(false);
  CHECK(!dialog->isFloating());
  CHECK(window.dockWidgetArea(dialog) == Qt::BottomDockWidgetArea);
  CHECK(!w.pick(x, z).isEmpty());
  CHECK(table->rowCount() == 2);
  button(*dialog, "Close")->click();
  CHECK(table->rowCount() == 0);

  /* the curtain: one column per water column ping, all beams, at 1:1 */
  {
    const wcd::Curtain *c = w.curtain();
    CHECK(c != nullptr);
    CHECK(c != nullptr && c->ncols > 2 && c->first_beam == 0 && c->last_beam == c->beams_max - 1);
    CHECK(c != nullptr && c->along_is_distance && c->along.back() > c->along.front());
    auto *curtain_view = w.curtainView();
    CHECK(curtain_view->plot().exaggeration() == 1.0 && spins[8]->value() == 1.0);
    const auto beam_boxes = window.findChildren<QSpinBox *>();
    CHECK(beam_boxes.size() == 2 && c != nullptr && beam_boxes[1]->maximum() == c->beams_max - 1);

    /* a range of beams: the curtain is made again, the swath view dims the others */
    w.setBeamRange(4, 11);
    w.waitUntilIdle();
    c = w.curtain();
    CHECK(c != nullptr && c->first_beam == 4 && c->last_beam == 11);
    CHECK(beam_boxes[0]->value() == 4 && beam_boxes[1]->value() == 11);
    CHECK(!view->plot().inBeamRange(3) && view->plot().inBeamRange(4) && view->plot().inBeamRange(11) &&
          !view->plot().inBeamRange(12));
    /* the first beam never after the last */
    beam_boxes[0]->setValue(13);
    w.waitUntilIdle();
    CHECK(beam_boxes[1]->value() == 13 && w.curtain()->first_beam == 13 && w.curtain()->last_beam == 13);
    w.setBeamRange(0, -1);
    w.waitUntilIdle();
    CHECK(w.curtain()->first_beam == 0 && w.curtain()->last_beam == w.curtain()->beams_max - 1);

    /* a click in the curtain shows that ping, the line follows the ping */
    emit curtain_view->pingClicked(2);
    CHECK(slider->value() > 0 && curtain_view->plot().current() == 2);
    w.setStep(0);
    CHECK(curtain_view->plot().current() == 0);

    /* exaggeration, layout, palette and the strongest value */
    spins[8]->setValue(2.5);
    CHECK(curtain_view->plot().exaggeration() == 2.5);
    button(window, "1:1")->click();
    CHECK(curtain_view->plot().exaggeration() == 1.0);
    auto *splitter = window.findChild<QSplitter *>();
    w.setCurtainLayout(wcd::CurtainLayout::Beside);
    CHECK(splitter->orientation() == Qt::Horizontal && !curtain_view->isHidden());
    w.setCurtainLayout(wcd::CurtainLayout::Off);
    CHECK(curtain_view->isHidden());
    w.setCurtainLayout(wcd::CurtainLayout::Below);
    CHECK(splitter->orientation() == Qt::Vertical && !curtain_view->isHidden());
    w.setPalette(wcd::Palette::Haxby);
    CHECK(view->plot().palette() == wcd::Palette::Haxby);
    w.setPalette(wcd::Palette::Viridis);
    w.setCombineMax(true);
    w.setCombineMax(false);
    CHECK(w.saveCurtainImage(dir + "/curtain.png") && QFile::exists(dir + "/curtain.png"));
  }

  /* the lasso: drawn with the left button in both views while the Lasso button is on */
  {
    auto *lasso_button = window.findChild<QToolButton *>("lasso");
    CHECK(lasso_button != nullptr && lasso_button->isCheckable() && !lasso_button->isChecked());
    CHECK(w.lasso().empty());
    QWidget *drawing = view->drawingWidget();
    auto *curtain_view = w.curtainView();
    /* the window is never shown: give the views the sizes a layout would */
    drawing->resize(800, 600);
    curtain_view->resize(800, 400);
    int clicks = 0, changes = 0;
    QObject counting;  // ends both connections with the counters
    QObject::connect(view, &wcd::WcdView::clicked, &counting, [&clicks](double, double) { clicks++; });
    QObject::connect(&w, &wcd::WaterColumnWidget::lassoChanged, &counting, [&changes]() { changes++; });
    const QRectF r = view->plot().plotRect(drawing->size());
    const std::vector<QPointF> square = box_corners(r, 0.3, 0.7, 0.2, 0.6);

    /* without lasso mode a press is a click, and draws nothing */
    drag(drawing, square);
    CHECK(clicks == 1 && w.lasso().empty());

    lasso_button->click();
    CHECK(w.lassoMode() && view->lassoMode() && curtain_view->lassoMode());
    drag(drawing, square);
    CHECK(clicks == 1);
    CHECK(changes == 1);
    wcd::Lasso lasso = w.lasso();
    CHECK(lasso.polygons.size() == 1 && !lasso.polygons[0].curtain && lasso.polygons[0].x.size() >= 25);
    if (lasso.polygons.size() == 1 && !lasso.polygons[0].x.empty()) {
      double across, depth;
      CHECK(view->plot().toData(square[0], drawing->size(), across, depth));
      CHECK(std::fabs(lasso.polygons[0].x[0] - across) < 1.0e-6 && std::fabs(lasso.polygons[0].z[0] - depth) < 1.0e-6);
      /* the centre of the square is in, a point outside it is out */
      double cx, cz, ox, oz;
      view->plot().toData(QPointF(r.left() + 0.5 * r.width(), r.top() + 0.4 * r.height()), drawing->size(), cx, cz);
      view->plot().toData(QPointF(r.left() + 0.9 * r.width(), r.top() + 0.4 * r.height()), drawing->size(), ox, oz);
      CHECK(lasso.contains(false, cx, cz) && !lasso.contains(false, ox, oz) && !lasso.contains(true, cx, cz));
    }
    /* Shift adds a polygon, a plain drag replaces them, a click draws none */
    drag(drawing, box_corners(r, 0.05, 0.2, 0.7, 0.9), Qt::ShiftModifier);
    CHECK(view->lasso().polygons().size() == 2);
    drag(drawing, box_corners(r, 0.05, 0.2, 0.7, 0.9));
    CHECK(view->lasso().polygons().size() == 1);
    drag(drawing, square, Qt::ShiftModifier);
    CHECK(view->lasso().polygons().size() == 2);
    mouse(drawing, QEvent::MouseButtonPress, square[0]);
    mouse(drawing, QEvent::MouseButtonRelease, square[0]);
    CHECK(view->lasso().polygons().size() == 2 && !view->lasso().drawing());
    /* Alt removes the polygon under the pointer, and nothing elsewhere */
    const QPointF centre(r.left() + 0.5 * r.width(), r.top() + 0.4 * r.height());
    mouse(drawing, QEvent::MouseButtonPress, QPointF(r.left() + 0.95 * r.width(), r.top() + 0.05 * r.height()),
          Qt::AltModifier);
    CHECK(view->lasso().polygons().size() == 2);
    mouse(drawing, QEvent::MouseButtonPress, centre, Qt::AltModifier);
    mouse(drawing, QEvent::MouseButtonRelease, centre, Qt::AltModifier);
    CHECK(view->lasso().polygons().size() == 1);
    /* a press outside of the plot area starts nothing */
    drag(drawing, {QPointF(2, 2), QPointF(r.center()), QPointF(r.right(), r.bottom())});
    CHECK(view->lasso().polygons().size() == 1);

    /* the curtain draws instead of moving */
    const double start = curtain_view->plot().start();
    const QRectF cr = curtain_view->plot().plotRect(curtain_view->size());
    drag(curtain_view, box_corners(cr, 0.1, 0.6, 0.1, 0.5));
    CHECK(curtain_view->plot().start() == start);
    lasso = w.lasso();
    CHECK(lasso.polygons.size() == 2 && lasso.has(false) && lasso.has(true));

    /* saved and loaded */
    const QString path = dir + "/window.lasso";
    CHECK(w.saveLasso(path) && QFile::exists(path));
    w.clearLasso();
    CHECK(w.lasso().empty() && view->lasso().empty() && curtain_view->lasso().empty());
    CHECK(w.loadLasso(path));
    const wcd::Lasso loaded = w.lasso();
    CHECK(loaded.polygons.size() == 2);
    for (size_t i = 0; i < loaded.polygons.size() && i < lasso.polygons.size(); i++) {
      CHECK(loaded.polygons[i].curtain == lasso.polygons[i].curtain &&
            loaded.polygons[i].x.size() == lasso.polygons[i].x.size());
      for (size_t j = 0; j < loaded.polygons[i].x.size() && j < lasso.polygons[i].x.size(); j++)
        CHECK(std::fabs(loaded.polygons[i].x[j] - lasso.polygons[i].x[j]) < 6.0e-4 &&
              std::fabs(loaded.polygons[i].z[j] - lasso.polygons[i].z[j]) < 6.0e-4);
    }
    QString message;
    CHECK(!w.loadLasso(dir + "/missing.lasso", &message) && !message.isEmpty());
    CHECK(w.lasso().polygons.size() == 2);

    /* off: presses click again, and the curtain moves */
    lasso_button->click();
    CHECK(!w.lassoMode() && !view->lassoMode() && !curtain_view->lassoMode());
    mouse(drawing, QEvent::MouseButtonPress, centre);
    mouse(drawing, QEvent::MouseButtonRelease, centre);
    CHECK(clicks == 2);
    CHECK(w.lasso().polygons.size() == 2);

    /* another file keeps the swath view's polygons and clears the curtain's, which belong to a track */
    CHECK(w.openFile(kmall));
    w.waitUntilIdle();
    CHECK(view->lasso().polygons().size() == 1 && curtain_view->lasso().empty());
    w.clearLasso();
  }

  /* the Export 3D dialog: counts and writes in the background with the window's settings */
  {
    QWidget *drawing = view->drawingWidget();
    const QRectF r = view->plot().plotRect(drawing->size());
    w.setLassoMode(true);
    drag(drawing, box_corners(r, 0.0, 0.5, 0.0, 1.0));  // the port half of the fans
    w.setLassoMode(false);
    CHECK(w.lasso().polygons.size() == 1);
    wcd::Export3dDialog *d = w.showExport3dDialog();
    CHECK(d != nullptr);
    if (d != nullptr) {
      d->setConfirmReplace(false);
      CHECK(d->lassoOnly()->isEnabled() && d->lassoOnly()->isChecked());
      CHECK(d->name()->text().endsWith("/0001_20250101_120000"));
      CHECK(d->valueMin()->value() == spins[2]->value() && d->valueMax()->value() == spins[3]->value());
      CHECK(d->currentPing()->isChecked() && d->lastPing()->maximum() == 3);
      CHECK(has_room(d->firstPing(), 0, 3, 0) && has_room(d->lastPing(), 0, 3, 0));
      d->name()->setText(dir + "/dialog");
      d->what()->setCurrentIndex(2);
      d->pingRange()->setChecked(true);
      d->firstPing()->setValue(0);
      d->lastPing()->setValue(3);
      d->lassoOnly()->setChecked(false);
      d->count();
      d->waitUntilIdle();
      CHECK(d->lastOk());
      const size_t all_fan = d->lastResult().fan.points, all_curtain = d->lastResult().curtain.points;
      CHECK(all_fan > 100 && all_curtain > 10 && d->lastResult().fan.pings == 4);
      CHECK(!QFile::exists(dir + "/dialog_fan.vec"));
      CHECK(d->resultLabel()->text().startsWith("Wedges: "));
      /* the lasso: about half of the fans, no curtain cells (no polygon there) */
      d->lassoOnly()->setChecked(true);
      d->count();
      d->waitUntilIdle();
      CHECK(d->lastOk() && d->lastResult().fan.points > all_fan / 4 && d->lastResult().fan.points < all_fan * 3 / 4);
      CHECK(d->lastResult().curtain.points == 0);
      /* written in the three formats; the window refuses another file meanwhile */
      d->formatPly()->setChecked(true);
      CHECK(d->formatVec()->isChecked() && d->formatLas()->isChecked());
      d->exportFiles();
      if (d->running())
        CHECK(!w.openFile(kmall));
      d->waitUntilIdle();
      CHECK(d->lastOk() && !w.exporting());
      for (const char *ext : {"vec", "ply", "las"})
        CHECK(QFile::exists(dir + "/dialog_fan." + ext) && !QFile::exists(dir + "/dialog_curtain." + ext));
      CHECK(d->lastResult().files.size() == 3 && d->resultLabel()->text().contains("Written: dialog_fan.vec"));
      /* the budget thins evenly */
      d->lassoOnly()->setChecked(false);
      d->budgetOn()->setChecked(true);
      d->budget()->setValue(10);
      d->count();
      d->waitUntilIdle();
      CHECK(d->lastOk() && d->lastResult().fan.written <= 10 && d->lastResult().fan.stride > 1);
      d->budgetOn()->setChecked(false);
      /* the current ping only */
      d->currentPing()->setChecked(true);
      d->count();
      d->waitUntilIdle();
      CHECK(d->lastOk() && d->lastResult().fan.pings == 1);
      /* settings that make no export */
      d->pingRange()->setChecked(true);
      d->firstPing()->setValue(3);
      d->lastPing()->setValue(1);
      d->count();
      d->waitUntilIdle();
      CHECK(d->resultLabel()->text() == "The first ping is after the last");
      d->firstPing()->setValue(0);
      d->formatVec()->setChecked(false);
      d->formatPly()->setChecked(false);
      d->formatLas()->setChecked(false);
      d->exportFiles();
      d->waitUntilIdle();
      CHECK(d->resultLabel()->text() == "No format chosen");
      d->close();
    }
    w.clearLasso();
  }

  /* an export while the window steps through the pings (replay, the slider): both trace rays at the same time, and
     what is drawn and written must be as when either runs alone */
  {
    Watchdog watchdog("an export while the window steps through the pings");
    /* as bytes: NaN marks the cells with nothing to draw */
    const auto bytes = [](const std::vector<float> &v) {
      return QByteArray(reinterpret_cast<const char *>(v.data()), (int)(v.size() * sizeof(float)));
    };
    const auto drawn = [&] { return bytes(view->plot().data().across) + bytes(view->plot().data().depth); };
    const auto written = [&] {
      QFile file(dir + "/stepping_fan.vec");
      return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    std::vector<QByteArray> swaths;
    for (int k = 0; k <= last; k++) {
      w.setStep(k);
      swaths.push_back(drawn());
    }
    wcd::Export3dDialog *d = w.showExport3dDialog();
    d->setConfirmReplace(false);
    d->name()->setText(dir + "/stepping");
    d->what()->setCurrentIndex(0);
    d->formatVec()->setChecked(true);
    d->pingRange()->setChecked(true);
    d->firstPing()->setValue(0);
    d->lastPing()->setValue(3);
    d->exportFiles();
    d->waitUntilIdle();
    const QByteArray points = written();
    CHECK(d->lastOk() && points.count('\n') > 100);

    int step = 0, other_swaths = 0, other_points = 0;
    for (int round = 0; round < 100; round++) {
      d->exportFiles();
      while (d->running()) {
        step = (step + 1) % (last + 1);
        w.setStep(step);
        other_swaths += drawn() != swaths[step];
        QApplication::processEvents();
      }
      other_points += !d->lastOk() || written() != points;
      watchdog.progress();
    }
    CHECK(other_swaths == 0);
    CHECK(other_points == 0);
    d->close();
  }

  /* replay goes round the steps */
  spins[5]->setValue(10.0);
  w.setStep(last);
  QPushButton *replay = button(window, "Replay");
  replay->click();
  CHECK(replay->text() == "Stop (10.0 p/s)");
  wait(300);
  CHECK(slider->value() < last);
  replay->click();
  CHECK(replay->text() == "Replay");
  const int stopped = slider->value();
  wait(250);
  CHECK(slider->value() == stopped);

  /* an image of the plot */
  const QString image = dir + "/window.png";
  CHECK(w.saveImage(image));
  CHECK(QFile::exists(image));
#ifdef MBWCD_HAVE_RHI
  if (view->usesRhi())
    check_image_memory(view->plot());
#endif

  /* opening again stops replay and starts at the first step */
  w.setStep(1);
  replay->click();
  CHECK(replay->isChecked());
  CHECK(w.openFile(kmall));
  CHECK(!replay->isChecked());
  w.waitUntilIdle();
  CHECK(slider->value() == 0 && slider->maximum() == last);
  CHECK(has_label(window, QString("0 / %1").arg(last)));

  /* a ping asked for while the file loads is shown when it is in */
  CHECK(w.openFile(kmall));
  w.showPing(2);
  w.waitUntilIdle();
  CHECK(slider->value() > 1);

  /* a datalist: the line listed twice counts once */
  {
    const QString list = dir + "/lines.mb-1";
    QFile file(list);
    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Text));
    QTextStream(&file) << kmall << " 261\n" << kmall << " 261\n";
    file.close();
    CHECK(button(window, "Next file")->isHidden());
    CHECK(w.openFile(list));
    w.waitUntilIdle();
    CHECK(w.fileCount() == 1 && w.fileIndex() == 0 && w.loaded());
    CHECK(!button(window, "Next file")->isHidden() && !button(window, "Next file")->isEnabled());
    CHECK(has_label(window, "File 1 / 1"));
    CHECK(!w.openListedFile(1));
    CHECK(w.openFile(kmall));
    w.waitUntilIdle();
    CHECK(w.fileCount() == 0 && button(window, "Next file")->isHidden());
  }

  /* single beam echosounder data: the curtain alone, a channel and Sv or Pr instead of the beam range */
  if (!raw.isEmpty()) {
    auto *channel = window.findChild<QComboBox *>("channel");
    auto *value = window.findChild<QComboBox *>("value");
    auto *curtain_view = window.findChild<wcd::CurtainView *>();
    QCheckBox *raytrace = box(window, "Ray trace (SVP)");
    QPushButton *save_image = button(window, "Save Image");
    QPushButton *replay_button = button(window, "Replay");
    CHECK(channel != nullptr && value != nullptr && curtain_view != nullptr && raytrace != nullptr);
    const auto shown = [&](QWidget *widget) { return widget != nullptr && widget->isVisibleTo(&window); };
    CHECK(!w.singleBeam() && !shown(channel) && shown(view) && shown(raytrace));
    const double amp_max_multibeam = spins[3]->value();

    CHECK(w.openFile(raw));
    w.waitUntilIdle();
    CHECK(w.loaded() && w.singleBeam());
    CHECK(!shown(view) && shown(curtain_view));
    CHECK(shown(channel) && shown(value) && value->currentText() == "Sv");
    CHECK(!shown(raytrace) && !raytrace->isChecked() && !shown(save_image) && !shown(replay_button));
    CHECK(!shown(spins[4]) && !shown(window.findChild<QSpinBox *>()));  // across-track maximum, beam range
    CHECK(!shown(box(window, "WC bottom")) && shown(box(window, "Pick")) && shown(box(window, "Bottom")));
    CHECK(shown(box(window, "Heave")) && w.heave() && w.curtain() != nullptr);
    /* without the heave (0.1 m, positive down) the samples move up by half a cell: the cells
       of the first column change, and come back with it */
    if (w.curtain() != nullptr) {
      const std::vector<float> with(w.curtain()->mean.begin(), w.curtain()->mean.begin() + w.curtain()->nz);
      const auto same = [&with](const wcd::Curtain *k) {
        for (int z = 0; z < k->nz && z < (int)with.size(); z++)
          if (!(k->mean[z] == with[z] || (std::isnan(k->mean[z]) && std::isnan(with[z]))))
            return false;
        return true;
      };
      box(window, "Heave")->setChecked(false);
      w.waitUntilIdle();
      CHECK(!w.heave() && w.curtain() != nullptr && !same(w.curtain()));
      w.setHeave(true);
      w.waitUntilIdle();
      CHECK(box(window, "Heave")->isChecked() && w.curtain() != nullptr && same(w.curtain()));
    }
    CHECK(channel->count() == 2 && channel->currentIndex() == 0 && w.channel() == 0);
    CHECK(channel->itemText(0).startsWith("38 kHz") && channel->itemText(1).startsWith("120 kHz"));
    /* the usual echogram range of Sv */
    CHECK(spins[2]->value() == -80.0 && spins[3]->value() == -30.0 && spins[3]->value() != amp_max_multibeam);
    const wcd::Curtain *c = w.curtain();
    CHECK(c != nullptr && c->first_beam == 0 && c->last_beam == 0);
    CHECK(c != nullptr && (int)c->bottom.size() == c->ncols && std::isfinite(c->bottom[0]));
    CHECK(c != nullptr && c->dz <= 0.2);  // cells as fine as the samples (0.19 m)

    /* another channel */
    channel->setCurrentIndex(1);
    w.waitUntilIdle();
    c = w.curtain();
    CHECK(w.channel() == 1 && c != nullptr && c->first_beam == 1 && c->last_beam == 1);
    w.setChannel(0);
    w.waitUntilIdle();
    CHECK(channel->currentIndex() == 0 && w.curtain() != nullptr && w.curtain()->first_beam == 0);
    w.setChannel(1);
    w.waitUntilIdle();

    /* Pick in the curtain: the cell under a position, with its value; nothing in an empty cell */
    {
      const wcd::Curtain *k = w.curtain();
      int filled = -1;
      for (int z = k != nullptr ? k->nz - 1 : -1; z >= 0 && filled < 0; z--)
        if (std::isfinite(k->mean[(size_t)2 * k->nz + z]))
          filled = z;
      CHECK(filled >= 0);
      if (filled >= 0) {
        const QStringList row = w.pickCurtain(k->along[2], (filled + 0.5) * k->dz);
        CHECK(row.size() == wcd::PickTable::columns.size() && wcd::PickTable::columns.last() == "Value");
        CHECK(row.size() > 9 && row[0].endsWith("(3)") && row[2] == "0.00" &&
              std::fabs(row[3].toDouble() - (filled + 0.5) * k->dz) < 0.006 &&
              std::fabs(row[9].toDouble() - k->mean[(size_t)2 * k->nz + filled]) < 0.006);
        CHECK(w.pickCurtain(k->along[2], (k->nz + 5) * k->dz).isEmpty());
      }
    }

    /* the curtain's axis: the moving synthetic line has a distance axis; Ping makes it the ping
       index and clears the curtain's lasso polygons */
    {
      auto *axis = window.findChild<QComboBox *>("axis");
      CHECK(axis != nullptr && axis->currentText() == "Auto" && w.curtain() != nullptr &&
            w.curtain()->along_is_distance);
      wcd::Lasso with_curtain;
      wcd::LassoPolygon polygon;
      polygon.curtain = true;
      polygon.x = {0.0, 5.0, 5.0};
      polygon.z = {1.0, 1.0, 30.0};
      with_curtain.polygons.push_back(polygon);
      w.setLasso(with_curtain);
      CHECK(w.lasso().has(true));
      w.setCurtainAxis(wcd::CurtainAxis::Ping);
      w.waitUntilIdle();
      CHECK(axis->currentText() == "Ping" && !w.lasso().has(true) && w.curtain() != nullptr &&
            !w.curtain()->along_is_distance && w.curtain()->along[3] == 3.0);
      axis->setCurrentIndex(0);
      w.waitUntilIdle();
      CHECK(w.curtainAxis() == wcd::CurtainAxis::Auto && w.curtain()->along_is_distance);
    }

    /* the bottom line in the curtain */
    box(window, "Bottom")->setChecked(true);
    CHECK(curtain_view->plot().showBottom());
    const QString curtain_image = dir + "/single_beam_curtain.png";
    CHECK(w.saveCurtainImage(curtain_image) && QFile::exists(curtain_image));

    /* received power: the file is read again, the channel kept */
    value->setCurrentIndex(1);
    CHECK(w.busy());
    w.waitUntilIdle();
    CHECK(w.loaded() && w.singleBeam() && w.singleBeamValue() == wcd::SingleBeamValue::Pr);
    CHECK(value->currentText() == "Pr" && channel->currentIndex() == 1 && w.channel() == 1);
    /* received power levels (5 % and 99.9 % of the samples), not the Sv range */
    CHECK(spins[2]->value() < -100.0 && spins[3]->value() > -65.0 && spins[3]->value() < -55.0);
    /* the alongship angle: degrees, a colour range symmetric about 0; TS: its echogram range */
    CHECK(value->count() == 5 && value->itemText(3) == "Along angle");
    value->setCurrentIndex(3);
    w.waitUntilIdle();
    CHECK(w.singleBeamValue() == wcd::SingleBeamValue::Along && has_label(window, "Amp Min (deg):"));
    CHECK(spins[2]->value() == -spins[3]->value() && spins[3]->value() > 0.0 && w.curtain() != nullptr);
    w.setSingleBeamValue(wcd::SingleBeamValue::Ts);
    w.waitUntilIdle();
    CHECK(value->currentText() == "TS" && has_label(window, "Amp Min (dB):") && spins[3]->value() == -20.0);
    w.setSingleBeamValue(wcd::SingleBeamValue::Sv);
    w.waitUntilIdle();
    CHECK(value->currentText() == "Sv" && spins[3]->value() == -30.0);

    /* the 3D export: the curtain only */
    wcd::Export3dDialog *dialog = w.showExport3dDialog();
    CHECK(dialog != nullptr);
    if (dialog != nullptr) {
      /* by default the curtain and the bottom of all pings */
      CHECK(dialog->what()->currentIndex() == 4 && dialog->what()->currentText() == "Curtain and bottom");
      CHECK(dialog->pingRange()->isChecked() && dialog->firstPing()->value() == 0 &&
            dialog->lastPing()->value() == dialog->lastPing()->maximum());
      dialog->setConfirmReplace(false);
      dialog->name()->setText(dir + "/single_beam");
      dialog->formatVec()->setChecked(true);
      dialog->formatLas()->setChecked(false);
      dialog->formatPly()->setChecked(false);
      dialog->exportFiles();
      dialog->waitUntilIdle();
      CHECK(dialog->lastOk() && dialog->lastResult().curtain.pings == dialog->lastPing()->maximum() + 1);
      CHECK(dialog->lastResult().bottom.written == (size_t)dialog->lastPing()->maximum());  // a ping without channel 1
      CHECK(QFile::exists(dir + "/single_beam_curtain.vec") && QFile::exists(dir + "/single_beam_bottom.vec") &&
            !QFile::exists(dir + "/single_beam_fan.vec"));
      CHECK(dialog->resultLabel()->text().contains("Bottom: "));
      /* no fans, even when asked for */
      dialog->what()->setCurrentIndex(0);
      wcd::Export3dOptions o;
      QString why;
      CHECK(!dialog->options(o, &why) && why.startsWith("Single beam"));
      dialog->close();
    }

    /* sub-bottom profiler data (SEG-Y): the curtain alone, the envelope or amplitude, no heave */
    if (!segy.isEmpty()) {
      CHECK(w.openFile(segy));
      w.waitUntilIdle();
      CHECK(w.loaded() && w.singleBeam() && !shown(view) && shown(curtain_view));
      CHECK(shown(channel) && channel->count() == 1 && channel->currentText() == "SEG-Y traces");
      CHECK(shown(value) && value->count() == 2 && value->itemText(0) == "Envelope" &&
            value->itemText(1) == "Amplitude" && value->currentText() == "Envelope");
      CHECK(w.singleBeamValue() == wcd::SingleBeamValue::Envelope && has_label(window, "Amp Min (dB):"));
      CHECK(!shown(box(window, "Heave")) && shown(box(window, "Pick")) && shown(box(window, "Bottom")));
      CHECK(!shown(raytrace) && !shown(save_image) && w.curtain() != nullptr);
      const double envelope_max = spins[3]->value();
      value->setCurrentIndex(1);
      CHECK(w.busy());
      w.waitUntilIdle();
      CHECK(w.loaded() && w.singleBeamValue() == wcd::SingleBeamValue::Amplitude &&
            value->currentText() == "Amplitude" && value->count() == 2);
      CHECK(spins[3]->value() != envelope_max);
      /* the single beam file again: its own values, Sv as it is read */
      CHECK(w.openFile(raw));
      w.waitUntilIdle();
      CHECK(w.loaded() && w.singleBeam() && value->count() == 5 && value->currentText() == "Sv" &&
            w.singleBeamValue() == wcd::SingleBeamValue::Sv && shown(box(window, "Heave")));
    }

    /* a multibeam file again: the swath view and the beam range are back */
    CHECK(w.openFile(kmall));
    w.waitUntilIdle();
    CHECK(!w.singleBeam() && shown(view) && shown(raytrace) && !shown(channel) && shown(save_image));
    CHECK(w.channel() == -1 && shown(box(window, "Pick")));
    /* a swath file's curtain picks too, without across-track distance */
    if (w.curtain() != nullptr) {
      const wcd::Curtain *k = w.curtain();
      int filled = -1;
      for (int z = 0; z < k->nz && filled < 0; z++)
        if (std::isfinite(k->mean[(size_t)1 * k->nz + z]))
          filled = z;
      const QStringList row = filled >= 0 ? w.pickCurtain(k->along[1], (filled + 0.5) * k->dz) : QStringList();
      CHECK(row.size() == wcd::PickTable::columns.size() && row[2].isEmpty());
    }
    if (dialog != nullptr) {
      /* fans of the current ping again, and no bottom */
      w.showExport3dDialog();
      CHECK(dialog->what()->currentIndex() == 0 && dialog->currentPing()->isChecked());
      wcd::Export3dOptions o;
      CHECK(dialog->options(o) && o.fan && !o.bottom);
      dialog->what()->setCurrentIndex(3);
      QString why;
      CHECK(!dialog->options(o, &why) && why.startsWith("The bottom"));
      dialog->what()->setCurrentIndex(0);
      dialog->close();
    }
  }

#ifdef MBWCD_HAVE_RHI
  /* a swath view that cannot be drawn with QRhi: renderFailed (its window has no QRhi for it; on the offscreen
     platform it comes at every paint, and here it is sent by hand, as this window is never shown) shows a label over
     the view and writes one line on stderr, once per process; the program's message box comes only where a failure
     parent is set, once per process */
  if (view->usesRhi()) {
    auto *drawing = qobject_cast<QRhiWidget *>(view->drawingWidget());
    CHECK(drawing != nullptr);
    if (drawing != nullptr) {
      const QString name = api_name(drawing->api());
#ifdef MBWCD_HAVE_GL
      const QString advice = "--renderer=legacy-gl draws it with OpenGL";
      const QString what = "Quit and start the program again with --renderer=legacy-gl to draw it with OpenGL.";
#else
      const QString advice = "this build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON)";
      const QString what = "This build has no legacy OpenGL drawing (it needs -DbuildQt6LegacyGL=ON).";
#endif
      const QString line = "mbwcdview: the swath could not be drawn with QRhi (" + name + "); " + advice;
      /* the message boxes among the windows */
      auto messages = [] {
        QList<QMessageBox *> list;
        for (QWidget *top : QApplication::topLevelWidgets())
          if (auto *message = qobject_cast<QMessageBox *>(top))
            list.append(message);
        return list;
      };

      /* without a failure parent (hosts and tests): the label with the line's text, and no box */
      emit drawing->renderFailed();
      wait(50);
      QLabel *label = nullptr;
      for (QLabel *l : drawing->findChildren<QLabel *>())
        if (l->text() == line)
          label = l;
      CHECK(label != nullptr && !label->isHidden() && label->geometry() == drawing->rect());
      CHECK(messages().isEmpty());
      expect_stderr(line.toStdString());

      /* a parent deleted before the queued call: no box, and a later failure can still bring it */
      auto *gone = new QWidget;
      wcd::set_failure_parent(gone);
      emit drawing->renderFailed();
      delete gone;
      wait(50);
      CHECK(messages().isEmpty());

      /* the program's window as the parent: one non-modal box over it, queued after the failure; a second failure
         brings no other */
      wcd::set_failure_parent(&window);
      emit drawing->renderFailed();
      CHECK(messages().isEmpty());
      wait(50);
      emit drawing->renderFailed();
      wait(50);
      const QList<QMessageBox *> boxes = messages();
      CHECK(boxes.size() == 1);
      if (boxes.size() == 1) {
        QMessageBox *message = boxes.front();
        CHECK(message->text() == "mbwcdview: the swath could not be drawn with QRhi (" + name + "). " + what);
        CHECK(message->parentWidget() == &window && message->windowModality() == Qt::NonModal &&
              !message->isHidden());
        message->close();
      }
      wcd::set_failure_parent(nullptr);
      CHECK(label != nullptr && !label->isHidden());

      /* no graphics memory for the vertices, then for the indices of the swath, then for the view's own picture, of
         which Qt tells the view nothing (mbvq_rhi_view.h): the label again, naming the memory, and the next frame
         draws it; only where the platform gives the view a QRhi (not offscreen) */
#ifdef _WIN32
      /* the Direct3D 11 device that the start-up check leaves open closes with the view's first QRhi */
      const bool works = mbvq::rhi_backend::probe_api(mbvq::RhiApi::Direct3D11).works;
      CHECK(mbvq::rhi_backend::device_kept() == works);
#endif
      const QImage frame = drawing->grabFramebuffer();
#ifdef _WIN32
      CHECK(frame.isNull() || !mbvq::rhi_backend::device_kept());
#endif
      auto *base = dynamic_cast<mbvq::RhiViewBase *>(drawing);
      CHECK(base != nullptr);
      if (label != nullptr && base != nullptr && !frame.isNull()) {
        const QString no_memory = "mbwcdview: the swath could not be drawn with QRhi (" + name +
                                  "); there is not enough graphics memory\n\nClick here to try again.";
        CHECK(label->isHidden());
        for (int n = 1; n <= 2; n++) {
          view->plot().requestMesh();
          wcd::fail_rhi_memory(n);
          CHECK(drawing->grabFramebuffer() != frame && !label->isHidden() && label->text() == no_memory);
          CHECK(drawing->grabFramebuffer() == frame && label->isHidden());
        }
        base->fail_next_picture();
        label->clear();
        CHECK(drawing->grabFramebuffer().size() == QSize(1, 1) && !label->isHidden() && label->text() == no_memory);
        CHECK(drawing->grabFramebuffer() == frame && label->isHidden());
        /* the same on the screen, where the message must not keep Qt from drawing the view below it: it comes with
           one ping and goes with the next */
        window.show();
        if (wait_for([&] { return window.windowHandle()->isExposed(); }, 5000)) {
          wait(300);
          wcd::fail_rhi_memory(1);
          w.setStep(1);
          CHECK(wait_for([&] { return !label->isHidden(); }, 5000));
          w.setStep(2);
          CHECK(wait_for([&] { return label->isHidden(); }, 5000));
          base->fail_next_picture();
          w.setStep(1);
          CHECK(wait_for([&] { return !label->isHidden(); }, 5000));
          w.setStep(2);
          CHECK(wait_for([&] { return label->isHidden(); }, 5000));
          /* a click on the message draws the view again, too */
          base->fail_next_picture();
          w.setStep(1);
          CHECK(wait_for([&] { return !label->isHidden(); }, 5000));
          for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            const QPointF at = label->rect().center();
            QMouseEvent click(type, at, label->mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(label, &click);
          }
          CHECK(wait_for([&] { return label->isHidden(); }, 5000));
        }
        else
          printf("the window does not come on a screen: its pings without graphics memory are not checked\n");
        window.hide();
        wcd::fail_rhi_memory(0);
      }
      else
        printf("no QRhi for the view: its frames without graphics memory are not checked\n");
    }
  }
#endif

  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
