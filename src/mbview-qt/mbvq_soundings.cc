/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_soundings.cc  11/7/2026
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

#include "mbvq_soundings.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QColor>
#include <QCursor>
#include <QDoubleSpinBox>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPointer>
#include <QPolygonF>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <vector>

#include "mbv_input.h"
#include "mbv_ui.h"
#include "mbvq.h"
#include "mbvq_axes.h"
#include "mbvq_backend.h"
#include "mbvq_input.h"

namespace mbvq {

namespace {

SoundingsWidget *the_widget = nullptr;
SoundingsWindow *the_window = nullptr;
SoundingsDock *the_dock = nullptr;
std::function<void(SoundingsWidget *)> placement;
std::function<QMainWindow *()> dock_host;

/* Destroyed windows or widgets, hidden; deleted at a safe point (the next
   one, or when the program quits), never by a posted deferred deletion, for
   the same reason as the maps (mbvq_ui.cc). */
std::vector<QPointer<QWidget>> closed;
bool quit_connected = false;

void delete_closed() {
  for (const QPointer<QWidget> &widget : closed)
    delete widget.data();
  closed.clear();
}

/* the dock or the standalone window if there is one, otherwise the widget */
QWidget *outermost() {
  if (the_dock != nullptr)
    return the_dock;
  return the_window != nullptr ? static_cast<QWidget *>(the_window) : the_widget;
}

/* the bias sliders in the order of the Motif window */
const int kBiasOrder[MBVQ_SDG_BIASES] = {MBVQ_SDG_BIAS_HEADING, MBVQ_SDG_BIAS_ROLL, MBVQ_SDG_BIAS_PITCH,
                                         MBVQ_SDG_BIAS_TIMELAG, MBVQ_SDG_BIAS_SNELL};
const char *const kBiasLabels[MBVQ_SDG_BIASES] = {"Roll Bias (degrees)", "Pitch Bias (degrees)",
                                                  "Heading Bias (degrees)", "Time Lag (seconds)", "Snell Correction"};

/* the slider value as Motif shows it: hundredths, snell ten-thousandths */
QString bias_text(int bias, int value) {
  return bias == MBVQ_SDG_BIAS_SNELL ? QString::number(value / 10000.0, 'f', 4)
                                     : QString::number(value / 100.0, 'f', 2);
}

/* the range around a value, as the Motif mb3dsoundings_updategui() */
void set_bias_range(QSlider *slider, int value) {
  const QSignalBlocker blocker(slider);
  slider->setRange(100 * (value / 100) - 100, 100 * (value / 100) + 100);
  slider->setValue(value);
}

/* the edit modes in the order of the Motif radio box, then the lasso */
const char *const kEditLabels[MBVQ_SDG_EDIT_MODES] = {"Toggle", "Pick", "Erase", "Restore", "Grab", "Info", "Lasso"};

/* the undo keeps at most this many flag changes (6 bytes each), as
   mbedit-qt: the oldest steps go first, the last one stays */
constexpr size_t kUndoLimit = 20000000;

/* the undo compares the flags of so many soundings at a time, those that the
   core says may have changed (SoundingsWidget::end_step) */
constexpr int kFlagsPart = 4096;

/* the undo step of a key of the core (mb3dsoundings_input), named as in
   mbedit-qt; keys that edit nothing make no step */
const char *key_step_label(int key) {
  switch (key) {
  case 'z':
  case 'Z':
  case 'm':
  case 'M':
    return "Bad Ping";
  case 's':
  case 'S':
  case 'k':
  case 'K':
    return "Good Ping";
  case 'a':
  case 'A':
  case 'j':
  case 'J':
    return "Flag Left";
  case 'd':
  case 'D':
  case 'l':
  case 'L':
    return "Flag Right";
  case '!':
    return "Zero Ping";
  case 'x':
  case 'X':
  case '<':
  case ',':
    return "Flag View";
  case 'c':
  case 'C':
  case '>':
  case '.':
    return "Unflag View";
  default:
    return nullptr;
  }
}

/* the undo step of the left button in the edit mode now */
const char *edit_step_label() {
  int edit_mode = 0;
  int mouse_mode = 0;
  mbvq_c_soundings_modes(&edit_mode, &mouse_mode);
  return edit_mode >= 0 && edit_mode < MBVQ_SDG_EDIT_MODES ? kEditLabels[edit_mode] : nullptr;
}

/* The cursor of the Erase and Restore modes at a pixel ratio of the screen: a
   ring around the soundings that a click changes, those whose pixel is less
   than the core's distance from the pixel under the mouse, with a dot in its
   middle. White edges show both over soundings of any colour. A cursor of the
   system, so that it never lags behind the mouse and draws no frame. */
QCursor reach_cursor(const QColor &color, double ratio) {
  const QString platform = QGuiApplication::platformName();
  const bool wayland = platform.startsWith(QLatin1String("wayland"));

  /* macOS and Wayland do not enlarge a cursor by QT_SCALE_FACTOR, so that its
     ratio is the one without that factor there */
  const double factor = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble();
  if (factor > 0.0 && (wayland || platform == QLatin1String("cocoa")))
    ratio /= factor;

  /* all lengths are logical pixels, but the core counts those of the screen */
  const double reach = mbvq_c_soundings_erase_reach() / ratio;
  const double line = std::max(0.1 * reach, 1.0);
  const double edge = 0.55 * line;
  const double dot = std::max(reach / 12.0, 0.9);

  /* the mouse's position is the upper left corner of the pixel under it; a
     multiple of 4 is a whole number of the screen's pixels at every quarter
     step of the ratio */
  const int hot = 4 * static_cast<int>(std::ceil((reach + 0.5 * line + edge + 1.5 / ratio) / 4.0));
  const QPointF middle(hot + 0.5 / ratio, hot + 0.5 / ratio);

  /* the picture has the screen's pixels, but under Wayland, which takes only
     whole ratios of a cursor, those of the next one, scaled down there */
  const double density = wayland ? std::ceil(ratio) : ratio;
  QPixmap pixmap(QSize(2 * hot, 2 * hot) * density);
  pixmap.setDevicePixelRatio(density);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(QPen(Qt::white, line + 2.0 * edge));
  painter.drawEllipse(middle, reach, reach);
  painter.setPen(QPen(color, line));
  painter.drawEllipse(middle, reach, reach);
  painter.setPen(Qt::NoPen);
  painter.setBrush(Qt::white);
  painter.drawEllipse(middle, dot + edge, dot + edge);
  painter.setBrush(color);
  painter.drawEllipse(middle, dot, dot);
  painter.end();

  /* Qt gives X11 the hot spot as it is, for a picture in the screen's pixels */
  const int spot = platform == QLatin1String("xcb") ? static_cast<int>(std::lround(hot * ratio)) : hot;
  return QCursor(pixmap, spot, spot);
}

/* The lasso's outline over the soundings view: a child widget that QPainter
   paints, as the on-screen labels over the views, so it looks the same over
   every backend's view and adds nothing to the drawing. Yellow and 3 pixels
   wide as the Grab mode's box, with a black line along its middle that shows
   on the white background. */
class LassoOverlay final : public QWidget {
 public:
  LassoOverlay(QWidget *view, const std::vector<QPoint> *points) : QWidget(view), points_(points) {
    setObjectName(QStringLiteral("mbvq_soundings_lasso"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
  }

 protected:
  void paintEvent(QPaintEvent *) override {
    if (points_->size() < 2)
      return;
    /* the points are the view's physical pixels */
    const double ratio = devicePixelRatioF();
    QPolygonF outline;
    for (const QPoint &point : *points_)
      outline << QPointF(point.x() / ratio, point.y() / ratio);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(255, 255, 0), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(outline);
    painter.setPen(QPen(Qt::black, 1.0));
    painter.drawPolyline(outline);
  }

 private:
  const std::vector<QPoint> *points_;
};

}  // namespace

SoundingsWindow *soundings_window() { return the_window; }

SoundingsDock *soundings_dock() { return the_dock; }

SoundingsWidget *soundings_widget() { return the_widget; }

void set_soundings_placement(std::function<void(SoundingsWidget *)> place) { placement = std::move(place); }

void set_soundings_dock_host(std::function<QMainWindow *()> host) { dock_host = std::move(host); }

SoundingsWidget::SoundingsWidget(QWidget *parent) : QWidget(parent), title_(tr("3D Soundings")) {

  /* Edit menu, which Motif does not have: Undo and Redo, with the standard
     keys (Command+Z and Shift+Command+Z on macOS) */
  QMenu *edit_menu = new_menu(tr("Edit"));
  undo_action_ = edit_menu->addAction(tr("Undo"));
  undo_action_->setShortcut(QKeySequence::Undo);
  connect(undo_action_, &QAction::triggered, this, [this] { undo(); });
  redo_action_ = edit_menu->addAction(tr("Redo"));
  redo_action_->setShortcut(QKeySequence::Redo);
  connect(redo_action_, &QAction::triggered, this, [this] { redo(); });
  update_undo_actions();

  /* View menu, as in Motif */
  QMenu *view_menu = new_menu(tr("View"));
  const auto add_view = [this, view_menu](int toggle, const char *label) {
    view_toggle_[toggle] = view_menu->addAction(tr(label));
    view_toggle_[toggle]->setCheckable(true);
    connect(view_toggle_[toggle], &QAction::triggered, this,
            [toggle](bool on) { mbvq_c_soundings_viewtoggle(toggle, on); });
  };
  add_view(MBVQ_SDG_VIEW_BOUNDINGBOX, "Show Bounding Box");
  /* not in Motif: the axes over the view */
  QAction *axes_action = view_menu->addAction(tr("Show Axes"));
  axes_action->setCheckable(true);
  axes_action->setChecked(axes_default());
  connect(axes_action, &QAction::toggled, this, [this](bool shown) {
    AxesPainter *axes = view_axes(view_);
    if (axes == nullptr)
      return;
    axes->set_shown(shown);
    view_->update();
  });
  view_menu->addSeparator();
  add_view(MBVQ_SDG_VIEW_FLAGGED, "Show Flagged Soundings");
  add_view(MBVQ_SDG_VIEW_SECONDARY, "View Secondary Pick Soundings");
  view_menu->addSeparator();
  auto *profile_group = new QActionGroup(this);
  const char *const profile_labels[3] = {"Show No Profiles", "Show Good Profiles", "Show All Profiles"};
  for (int mode = 0; mode < 3; mode++) {
    profiles_[mode] = view_menu->addAction(tr(profile_labels[mode]));
    profiles_[mode]->setCheckable(true);
    profile_group->addAction(profiles_[mode]);
    connect(profiles_[mode], &QAction::triggered, this, [mode] { mbvq_c_soundings_profiles(mode); });
  }
  view_menu->addSeparator();
  add_view(MBVQ_SDG_VIEW_SCALEWITHFLAGGED, "Scale with Flagged Soundings");
  view_menu->addSeparator();
  auto *color_group = new QActionGroup(this);
  const int color_modes[4] = {MBVQ_SDG_COLOR_FLAG, MBVQ_SDG_COLOR_TOPO, MBVQ_SDG_COLOR_SOUNDING, MBVQ_SDG_COLOR_AMP};
  const char *const color_labels[4] = {"Color by Flag State", "Color by Topography", "Color by Soundings",
                                       "Color by Amplitude"};
  for (int i = 0; i < 4; i++) {
    const int mode = color_modes[i];
    color_[mode] = view_menu->addAction(tr(color_labels[i]));
    color_[mode]->setCheckable(true);
    color_group->addAction(color_[mode]);
    connect(color_[mode], &QAction::triggered, this, [mode] { mbvq_c_soundings_color(mode); });
  }

  QMenu *mouse_menu = new_menu(tr("Mouse"));
  auto *mouse_actions = new QActionGroup(this);
  mouse_actions->setExclusive(true);
  const int mouse_modes[2] = {MBVQ_SDG_MOUSE_ROTATE, MBVQ_SDG_MOUSE_PANZOOM};
  const char *const mouse_labels[2] = {"Rotate Soundings", "Pan and Zoom"};
  for (int i = 0; i < 2; i++) {
    const int mode = mouse_modes[i];
    mouse_action_[mode] = mouse_menu->addAction(tr(mouse_labels[i]));
    mouse_action_[mode]->setCheckable(true);
    mouse_actions->addAction(mouse_action_[mode]);
    connect(mouse_action_[mode], &QAction::triggered, this, [mode] { mbvq_c_soundings_mouse_mode(mode); });
  }
  /* Action menu, as in Motif */
  QMenu *action_menu = new_menu(tr("Action"));
  const char *const action_labels[MBVQ_SDG_ACTIONS] = {"Apply Bias Values to Grid",
                                                       "Filter by sparse voxels (1 X cell, n<10)",
                                                       "Filter by sparse voxels (1 X cell, n<2)",
                                                       "Filter by sparse voxels (4 X cell, n<10)",
                                                       "Filter by sparse voxels (4 X cell, n<2)",
                                                       "Filter by sparse voxels (8 X cell, n<10)",
                                                       "Filter by sparse voxels (8 X cell, n<2)",
                                                       "Color Unflagged Soundings Black",
                                                       "Color Unflagged Soundings Red",
                                                       "Color Unflagged Soundings Yellow",
                                                       "Color Unflagged Soundings Green",
                                                       "Color Unflagged Soundings Bluegreen",
                                                       "Color Unflagged Soundings Blue",
                                                       "Color Unflagged Soundings Purple",
                                                       "Optimize Bias Values (roll)",
                                                       "Optimize Bias Values (pitch)",
                                                       "Optimize Bias Values (heading)",
                                                       "Optimize Bias Values (roll-pitch)",
                                                       "Optimize Bias Values (roll-pitch-heading)",
                                                       "Optimize Time Lag Values",
                                                       "Optimize Snell Correction Values"};
  for (int action = 0; action < MBVQ_SDG_ACTIONS; action++) {
    if (action == MBVQ_SDG_ACTION_SPARSEVOXELS || action == MBVQ_SDG_ACTION_COLOR ||
        action == MBVQ_SDG_ACTION_OPTIMIZE)
      action_menu->addSeparator();
    /* a step of the undo: the sparse voxel filters flag soundings */
    const char *label = action_labels[action];
    connect(action_menu->addAction(tr(label)), &QAction::triggered, this, [this, action, label] {
      begin_step(label);
      mbvq_c_soundings_action(action);
      end_step();
    });
  }

  QMenu *dismiss_menu = new_menu(tr("Dismiss"));
  connect(dismiss_menu->addAction(tr("Dismiss")), &QAction::triggered, this, [this] { dismiss(); });

  /* compact: the controls take a few lines, the drawing the rest */
  layout_ = new QVBoxLayout(this);
  auto *layout = layout_;
  layout->setContentsMargins(8, 4, 8, 4);
  layout->setSpacing(2);

  /* first line: the edit modes (the Motif radio box), Reset View and the
     mouse mode buttons */
  auto *edit_row = new QHBoxLayout;
  auto *edit_group = new QButtonGroup(this);
  for (int mode = 0; mode < MBVQ_SDG_EDIT_MODES; mode++) {
    edit_[mode] = new QRadioButton(tr(kEditLabels[mode]));
    edit_group->addButton(edit_[mode], mode);
    edit_row->addWidget(edit_[mode]);
    connect(edit_[mode], &QRadioButton::clicked, this, [mode] { mbvq_c_soundings_edit_mode(mode); });
  }
  edit_row->addStretch();
  /* the size of the soundings' points under QRhi, which draws them that many
     logical pixels big times the screen's pixel ratio (the other backends
     draw the core's 3 pixels); for the whole program, not saved */
  if (backend() == Backend::Rhi) {
    auto *point_size = new QDoubleSpinBox;
    point_size->setRange(0.5, 8.0);
    point_size->setSingleStep(0.5);
    point_size->setDecimals(1);
    point_size->setSuffix(tr(" px"));
    point_size->setValue(soundings_point_size());
    point_size->setToolTip(tr("logical pixels, times the screen's pixel ratio"));
    /* a typed value counts once, on Enter or when the box loses the focus,
       not at every key; the arrows and the wheel set it at once */
    point_size->setKeyboardTracking(false);
    auto *point_label = new QLabel(tr("Point size"));
    point_label->setBuddy(point_size);
    connect(point_size, &QDoubleSpinBox::valueChanged, this, [point_size](double value) {
      /* in steps of 0.5, also when typed */
      const double step = std::round(2.0 * value) / 2.0;
      if (step != value)
        point_size->setValue(step);
      else
        set_soundings_point_size(value);
    });
    edit_row->addWidget(point_label);
    edit_row->addWidget(point_size);
  }
  auto *reset = new QPushButton(tr("Reset View"));
  connect(reset, &QPushButton::clicked, this, [] { mbvq_c_soundings_resetview(); });
  edit_row->addWidget(reset);
  auto *mouse_group = new QButtonGroup(this);
  const char *const button_labels[2] = {"Pan and Zoom", "Rotate Soundings"};
  const int button_modes[2] = {MBVQ_SDG_MOUSE_PANZOOM, MBVQ_SDG_MOUSE_ROTATE};
  for (int i = 0; i < 2; i++) {
    const int mode = button_modes[i];
    mouse_[mode] = new QRadioButton(tr(button_labels[i]));
    mouse_group->addButton(mouse_[mode], mode);
    edit_row->addWidget(mouse_[mode]);
    connect(mouse_[mode], &QRadioButton::clicked, this, [mode] { mbvq_c_soundings_mouse_mode(mode); });
  }
  layout->addLayout(edit_row);

  /* second line: the status and the mouse mode help, each on one line; a
     long status is cut rather than widening the editor */
  auto *info_row = new QHBoxLayout;
  status_ = new QLabel;
  status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  info_row->addWidget(status_, 1);
  /* the default text of the Motif label until the first mode change */
  mousemode_ = new QLabel;
  mousemode_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  set_mousemode(label_text(":::t\"Mouse Mode:\":t\"L: Edit (Toggle)\":t\"M: Rotate Soundings\"\"R: Exageration\""));
  info_row->addWidget(mousemode_);
  layout->addLayout(info_row);

  /* the bias and time lag sliders, released values go to the core */
  sliders_ = new QWidget;
  auto *slider_row = new QHBoxLayout(sliders_);
  slider_row->setContentsMargins(0, 0, 0, 0);
  slider_row->setSpacing(16);
  for (int bias : kBiasOrder) {
    auto *box = new QVBoxLayout;
    box->setSpacing(0);
    box->addWidget(new QLabel(tr(kBiasLabels[bias])));
    bias_[bias] = new QSlider(Qt::Horizontal);
    bias_[bias]->setTracking(false);
    bias_value_[bias] = new QLabel;
    auto *line = new QHBoxLayout;
    line->addWidget(bias_[bias], 1);
    line->addWidget(bias_value_[bias]);
    box->addLayout(line);
    slider_row->addLayout(box);
    QSlider *slider = bias_[bias];
    QLabel *value_label = bias_value_[bias];
    connect(slider, &QSlider::sliderMoved, value_label,
            [bias, value_label](int value) { value_label->setText(bias_text(bias, value)); });
    connect(slider, &QSlider::valueChanged, this, [bias, slider, value_label](int value) {
      value_label->setText(bias_text(bias, value));
      mbvq_c_soundings_bias(bias, value);
      /* at an end of the range, centre the range on the value (Motif) */
      if (value == slider->minimum() || value == slider->maximum()) {
        const QSignalBlocker blocker(slider);
        slider->setRange(value - 100, value + 100);
        slider->setValue(value);
      }
    });
  }
  layout->addWidget(sliders_);

  view_ = create_soundings_view(this);
  view_->setMinimumSize(200, 150);
  view_->installEventFilter(this);
  if (AxesPainter *axes = view_axes(view_)) {
    axes->set_source([](struct mbvq_axes *out) { return mbvq_c_soundings_axes(out); });
    axes->set_shown(axes_default());
  }
  layout->addWidget(view_, 1);
  set_view_cursor(MBV_CURSOR_TARGET_RED);
  refresh();
}

QMenu *SoundingsWidget::new_menu(const QString &title) {
  auto *menu = new QMenu(title, this);
  menus_.append(menu);
  return menu;
}

void SoundingsWidget::setTitle(const QString &title) {
  if (title == title_)
    return;
  title_ = title;
  emit titleChanged(title_);
}

void SoundingsWidget::setMenuBarShown(bool shown) {
  if (menu_bar_ == nullptr && shown) {
    menu_bar_ = new QMenuBar(this);
    /* on macOS a native bar of a widget inside a window would not be seen */
    menu_bar_->setNativeMenuBar(false);
    for (QMenu *menu : menus_)
      menu_bar_->addMenu(menu);
    layout_->insertWidget(0, menu_bar_);
  }
  if (menu_bar_ != nullptr)
    menu_bar_->setVisible(shown);
}

void SoundingsWidget::dismiss() { mbvq_c_soundings_dismiss(); }

bool SoundingsWidget::prepareToClose(std::function<void()> closed_later) {
  (void)closed_later;
  dismiss();
  return true;
}

void SoundingsWidget::refresh() {
  /* new soundings, which mb3dsoundings_open() shows through here: the
     history of those before goes, also from the Edit menu */
  if (flags_ok_) {
    uint64_t color = 0;
    uint64_t mask = 0;
    mbvq_c_soundings_marks(&color, &mask);
    if (mask != flags_mask_)
      clear_undo();
  }
  int edit_mode = 0;
  int mouse_mode = 0;
  mbvq_c_soundings_modes(&edit_mode, &mouse_mode);
  if (edit_mode >= 0 && edit_mode < MBVQ_SDG_EDIT_MODES)
    edit_[edit_mode]->setChecked(true);
  if (mouse_mode == MBVQ_SDG_MOUSE_ROTATE || mouse_mode == MBVQ_SDG_MOUSE_PANZOOM) {
    mouse_[mouse_mode]->setChecked(true);
    mouse_action_[mouse_mode]->setChecked(true);
  }
  struct mbvq_soundings_state state;
  mbvq_c_soundings_state(&state);
  for (int toggle = 0; toggle < 4; toggle++)
    view_toggle_[toggle]->setChecked(state.view[toggle]);
  if (state.profiles >= 0 && state.profiles < 3)
    profiles_[state.profiles]->setChecked(true);
  if (state.color >= 0 && state.color < 4)
    color_[state.color]->setChecked(true);
  for (int bias = 0; bias < MBVQ_SDG_BIASES; bias++) {
    set_bias_range(bias_[bias], state.bias[bias]);
    bias_value_[bias]->setText(bias_text(bias, state.bias[bias]));
  }
}

void SoundingsWidget::set_mousemode(const QString &text) {
  /* the Motif label has a line per button; here they share one line */
  mousemode_->setText(QString(text).replace(QLatin1Char('\n'), QStringLiteral("   ")));
}

void SoundingsWidget::set_status(const QString &text, bool sliders) {
  /* While a QRhi view fills its batch, a slot of the program that processed
     events could draw another view in the middle of the fill, and a label
     that changed repaints in a window frame of its own between two frames
     of the view: the status, the signal and the sliders take the fill's last
     values once, after the fill (one queued call; the label only if its
     text differs), as MapWidget::set_status does. A status set outside a
     fill before the queued call ran wins: the call sends no text of the
     fill after it. The OpenGL backend sets everything at once, as before. */
  status_due_ = text;
  sliders_due_ = sliders;
  if (fill_active()) {
    status_signal_due_ = true;
    if (!status_queued_) {
      status_queued_ = true;
      QMetaObject::invokeMethod(
          this,
          [this] {
            status_queued_ = false;
            if (status_->text() != status_due_)
              status_->setText(status_due_);
            sliders_->setVisible(sliders_due_);
            if (status_signal_due_) {
              status_signal_due_ = false;
              const QString last = status_due_;
              emit statusMessage(last);
            }
          },
          Qt::QueuedConnection);
    }
  }
  else {
    status_signal_due_ = false;
    status_->setText(text);
    emit statusMessage(text);
    /* as in Motif, the sliders give way to the sounding information */
    sliders_->setVisible(sliders);
  }
}

void SoundingsWidget::set_view_cursor(int cursor) {
  cursor_ = cursor;
  if (view_ == nullptr)
    return;

  /* Erase and Restore: how far they reach, red and green as in mbedit-qt */
  if (cursor == MBV_CURSOR_EXCHANGE_RED || cursor == MBV_CURSOR_EXCHANGE_GREEN) {
    const QColor color = cursor == MBV_CURSOR_EXCHANGE_RED ? QColor(220, 0, 0) : QColor(0, 150, 0);
    view_->setCursor(reach_cursor(color, view_->devicePixelRatioF()));
    return;
  }

  /* Qt has no coloured cursors; the shape carries the meaning */
  Qt::CursorShape shape = Qt::CrossCursor;
  switch (cursor) {
  case MBV_CURSOR_FLEUR_BLACK:
  case MBV_CURSOR_FLEUR_RED:
    shape = Qt::SizeAllCursor;
    break;
  case MBV_CURSOR_SIZING_BLACK:
  case MBV_CURSOR_SIZING_RED:
    shape = Qt::SizeFDiagCursor;
    break;
  case MBV_CURSOR_EXCHANGE_BLACK:
    shape = Qt::PointingHandCursor;
    break;
  default:
    shape = Qt::CrossCursor;
    break;
  }
  view_->setCursor(shape);
}

void SoundingsWidget::delete_view() {
  /* the lasso's overlay goes with the view, its child */
  lasso_.clear();
  delete view_;
  view_ = nullptr;
}

bool SoundingsWidget::lasso_input(const struct mbv_input_event &event) {
  int edit_mode = 0;
  int mouse_mode = 0;
  mbvq_c_soundings_modes(&edit_mode, &mouse_mode);
  const bool lasso = edit_mode == MBVQ_SDG_EDIT_LASSO;
  const QPoint point(event.x, event.y);
  switch (event.type) {
  case MBV_INPUT_KEYPRESS:
    /* h chooses the lasso, as in mbedit-qt (the core has no h key) */
    if (event.key != 'h' && event.key != 'H')
      return false;
    mbvq_c_soundings_edit_mode(MBVQ_SDG_EDIT_LASSO);
    return true;
  case MBV_INPUT_PRESS:
    /* a press ends an outline still being drawn: another button's, or the
       next after a left release that the view never got */
    end_lasso();
    if (!lasso || event.button != 1 || view_ == nullptr)
      return false;
    if (lasso_overlay_ == nullptr)
      lasso_overlay_ = new LassoOverlay(view_, &lasso_);
    lasso_.push_back(point);
    lasso_overlay_->setGeometry(view_->rect());
    lasso_overlay_->show();
    lasso_overlay_->raise();
    return true;
  case MBV_INPUT_MOTION: {
    if (lasso_.empty())
      return false;
    /* a point within a few pixels of the last adds nothing to the outline;
       only the new piece of the outline is painted again */
    const QPoint last = lasso_.back();
    if ((point - last).manhattanLength() >= 3) {
      lasso_.push_back(point);
      if (lasso_overlay_ != nullptr) {
        const double ratio = lasso_overlay_->devicePixelRatioF();
        const QRectF piece = QRectF(QPointF(last.x() / ratio, last.y() / ratio),
                                    QPointF(point.x() / ratio, point.y() / ratio))
                                 .normalized();
        lasso_overlay_->update(piece.toAlignedRect().adjusted(-3, -3, 3, 3));
      }
    }
    return true;
  }
  case MBV_INPUT_RELEASE: {
    /* the core gets the other buttons' releases, as it got their presses */
    if (lasso_.empty() || event.button != 1)
      return false;
    lasso_.push_back(point);
    std::vector<int> x;
    std::vector<int> y;
    x.reserve(lasso_.size());
    y.reserve(lasso_.size());
    for (const QPoint &p : lasso_) {
      x.push_back(p.x());
      y.push_back(p.y());
    }
    end_lasso();
    /* a key may have chosen another mode meanwhile: then nothing is flagged */
    if (lasso)
      mbvq_c_soundings_lasso(x.data(), y.data(), static_cast<int>(x.size()));
    return true;
  }
  default:
    return false;
  }
}

void SoundingsWidget::end_lasso() {
  lasso_.clear();
  if (lasso_overlay_ != nullptr)
    lasso_overlay_->hide();
}

/* An edit is a step of the undo: a left press with its drag up to the
   release (a click, an Erase or Restore stroke, a Grab box, a lasso), a key
   outside such a drag, an item of the Action menu. A key inside a drag
   joins the drag's step. Undo during a drag takes back what it edited so
   far (undo), so it is on until the release (update_undo_actions). */
void SoundingsWidget::input(const struct mbv_input_event &event) {
  const bool left = event.button == 1;
  if (event.type == MBV_INPUT_PRESS && left) {
    begin_step(edit_step_label());
    stroke_ = true;
    update_undo_actions();
  }
  else if (event.type == MBV_INPUT_KEYPRESS && !stroke_) {
    begin_step(key_step_label(event.key));
  }
  if (!lasso_input(event))
    mb3dsoundings_input(&event);
  if (event.type == MBV_INPUT_RELEASE && left) {
    /* the release of a drag that already ended as a step (lost_release)
       still goes to the core, which edits at it in Grab mode: what it edits
       is a step named after the edit mode */
    if (!stroke_)
      step_label_ = edit_step_label();
    stroke_ = false;
    end_step();
  }
  else if (event.type == MBV_INPUT_KEYPRESS && !stroke_) {
    end_step();
  }
}

void SoundingsWidget::begin_step(const char *label) {
  /* edits not yet in a step (after a drag whose release was lost) are a step
     of their own */
  stroke_ = false;
  end_step();
  step_label_ = label;
}

void SoundingsWidget::end_step(bool scan) {
  /* a drag still held keeps its label for what it edits after this */
  const char *label = step_label_;
  if (!stroke_)
    step_label_ = nullptr;
  uint64_t color = 0;
  uint64_t mask = 0;
  mbvq_c_soundings_marks(&color, &mask);
  const int count = mbvq_c_soundings_flags(0, 0, nullptr);

  /* other soundings than those of the history (or the first step): a new
     history, from the flags now */
  if (!flags_ok_ || mask != flags_mask_ || count != static_cast<int>(flags_.size())) {
    undo_.clear();
    redo_.clear();
    undo_total_ = 0;
    flags_.assign(static_cast<size_t>(count), 0);
    mbvq_c_soundings_flags(0, count, flags_.data());
    flags_color_ = color;
    flags_mask_ = mask;
    flags_ok_ = true;
  }

  /* every edit raises the colour mark: without it nothing changed */
  else if (color != flags_color_ || scan) {
    UndoStep step;
    char now[kFlagsPart];
    for (int first = 0, n = 0; first < count; first += n) {
      n = std::min(kFlagsPart, count - first);
      if (!scan && mbvq_c_soundings_version(first, n) <= flags_color_)
        continue;
      mbvq_c_soundings_flags(first, n, now);
      char *const held = flags_.data() + first;
      for (int i = 0; i < n; i++)
        if (now[i] != held[i]) {
          step.index.push_back(first + i);
          step.before.push_back(held[i]);
          step.after.push_back(now[i]);
          held[i] = now[i];
        }
    }
    flags_color_ = color;
    if (!step.index.empty()) {
      step.label = label != nullptr ? label : "Edit";
      undo_total_ += step.index.size();
      undo_.push_back(std::move(step));
      redo_.clear();
      while (undo_total_ > kUndoLimit && undo_.size() > 1) {
        undo_total_ -= undo_.front().index.size();
        undo_.erase(undo_.begin());
      }
    }
  }
  update_undo_actions();
}

void SoundingsWidget::undo() {
  end_step(true);
  if (undo_.empty())
    return;
  UndoStep step = std::move(undo_.back());
  undo_.pop_back();
  undo_total_ -= step.index.size();
  apply_step(step, false);
  redo_.push_back(std::move(step));
  update_undo_actions();
}

void SoundingsWidget::redo() {
  end_step(true);
  if (redo_.empty())
    return;
  UndoStep step = std::move(redo_.back());
  redo_.pop_back();
  apply_step(step, true);
  undo_total_ += step.index.size();
  undo_.push_back(std::move(step));
  update_undo_actions();
}

void SoundingsWidget::apply_step(const UndoStep &step, bool forward) {
  const std::vector<char> &from = forward ? step.before : step.after;
  const std::vector<char> &to = forward ? step.after : step.before;
  const int n = static_cast<int>(step.index.size());
  const int set = mbvq_c_soundings_setflags(step.index.data(), from.data(), to.data(), n);

  /* the flags as the core set them, those it left aside as they were, and
     the colour mark it raised, so that this makes no step */
  for (int k = 0; k < n; k++) {
    const size_t i = static_cast<size_t>(step.index[k]);
    if (i < flags_.size() && flags_[i] == from[k])
      flags_[i] = to[k];
  }
  uint64_t mask = 0;
  mbvq_c_soundings_marks(&flags_color_, &mask);

  /* the status line names the step after the counts the core put there */
  if (set > 0) {
    const QString soundings = set == 1 ? tr("1 sounding") : tr("%1 soundings").arg(set);
    const QString note = (forward ? tr("Redone: %1, %2") : tr("Undone: %1, %2")).arg(tr(step.label), soundings);
    set_status(status_due_ + QStringLiteral("   ") + note, sliders_due_);
  }
}

void SoundingsWidget::clear_undo() {
  undo_.clear();
  redo_.clear();
  undo_total_ = 0;
  std::vector<char>().swap(flags_);
  flags_ok_ = false;
  step_label_ = nullptr;
  stroke_ = false;
  update_undo_actions();
}

void SoundingsWidget::update_undo_actions() {
  /* on during a drag, which may have edited since the last step */
  undo_action_->setEnabled(!undo_.empty() || stroke_);
  undo_action_->setText(undo_.empty() ? tr("Undo") : tr("Undo %1").arg(tr(undo_.back().label)));
  redo_action_->setEnabled(!redo_.empty());
  redo_action_->setText(redo_.empty() ? tr("Redo") : tr("Redo %1").arg(tr(redo_.back().label)));
}

/* An outline or a drag whose left release the view will not get ends at
   the events where the QRhi views let go of their buttons
   (RhiView::lost_release), for every backend: the view hidden, its window
   deactivated or blocked, the mouse grab lost, a popup taking the focus.
   The release, if it comes, goes to the core, which never got the press of
   an outline. A key pressed with Control (Command on macOS) or Meta is not
   a key of the core, as under X, where such keys give control characters:
   a shortcut that did not act, such as Undo with nothing to undo, never
   acts as the z key (Bad Ping). On Windows Qt reports AltGr as Control and
   Alt (unless started with -platform windows:altgr): a character typed
   with it, such as [ on a German keyboard, is a key of the core. */
bool SoundingsWidget::eventFilter(QObject *watched, QEvent *event) {
  if (watched == view_) {
    bool lost = false;
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
      const auto *key = static_cast<QKeyEvent *>(event);
      const Qt::KeyboardModifiers modifiers = key->modifiers();
      bool altgr = false;
#ifdef _WIN32
      altgr = (modifiers & Qt::ControlModifier) && (modifiers & Qt::AltModifier) &&
              !(modifiers & Qt::MetaModifier) && !key->text().isEmpty() && key->text().at(0).isPrint();
#endif
      if ((modifiers & (Qt::ControlModifier | Qt::MetaModifier)) && !altgr)
        return true;
      break;
    }
    case QEvent::UngrabMouse:
    case QEvent::Hide:
    case QEvent::WindowDeactivate:
    case QEvent::WindowBlocked:
      lost = true;
      break;
    case QEvent::FocusOut:
      lost = static_cast<QFocusEvent *>(event)->reason() == Qt::PopupFocusReason;
      break;
    case QEvent::Enter:
      /* the window may have moved to a screen of another pixel ratio since
         the ring of Erase or Restore was drawn */
      set_view_cursor(cursor_);
      break;
    default:
      break;
    }
    if (lost && !lasso_.empty())
      end_lasso();
    if (lost && stroke_) {
      stroke_ = false;
      end_step();
    }
  }
  return QWidget::eventFilter(watched, event);
}

void soundings_input(const struct mbv_input_event *event) {
  if (the_widget != nullptr)
    the_widget->input(*event);
  else
    mb3dsoundings_input(event);
}

SoundingsWindow::SoundingsWindow(SoundingsWidget *widget) : widget_(widget) {
  setWindowTitle(widget->title());
  connect(widget, &SoundingsWidget::titleChanged, this, &QWidget::setWindowTitle);
  for (QMenu *menu : widget->menus())
    menuBar()->addMenu(menu);
  setCentralWidget(widget);
  resize(1040, 600);
}

void SoundingsWindow::closeEvent(QCloseEvent *event) {
  /* as Dismiss: hide the window and tell the calling program */
  event->ignore();
  widget_->dismiss();
}

SoundingsDock::SoundingsDock(SoundingsWidget *widget, QMainWindow *host) : QDockWidget(host), widget_(widget) {
  setObjectName(QStringLiteral("mbvq_soundings_dock"));
  setWindowTitle(widget->title());
  connect(widget, &SoundingsWidget::titleChanged, this, &QWidget::setWindowTitle);
  setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
  setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
  /* not in the host's menu of docks (its menu bar's context menu): only the
     core shows the soundings (mbvq_qt_soundings_show), never after the
     program released them */
  toggleViewAction()->setVisible(false);
  /* a dock has no menu bar: the menus go in the widget's own, also on macOS */
  widget->setMenuBarShown(true);
  setWidget(widget);
  /* hidden until mbvq_qt_soundings_show(); floating, with the size of the
     standalone window, over the middle of the host on its screen */
  hide();
  host->addDockWidget(Qt::RightDockWidgetArea, this);
  setFloating(true);
  resize(1040, 600);
  QRect frame(QPoint(0, 0), size());
  frame.moveCenter(host->frameGeometry().center());
  if (const QScreen *screen = host->screen()) {
    const QRect area = screen->availableGeometry();
    frame.moveRight(std::min(frame.right(), area.right()));
    frame.moveBottom(std::min(frame.bottom(), area.bottom()));
    frame.moveLeft(std::max(frame.left(), area.left()));
    frame.moveTop(std::max(frame.top(), area.top()));
  }
  move(frame.topLeft());
}

SoundingsDock::~SoundingsDock() {
  /* the host is deleted before the soundings window (the program had not
     ended it): the soundings move to a window of their own, shown if the
     dock was, so that the program can still show and end them */
  if (the_dock != this)
    return;
  the_dock = nullptr;
  if (the_widget != widget_)
    return;
  const bool shown = !isHidden();
  widget_->setMenuBarShown(false);
  the_window = new SoundingsWindow(widget_);
  if (shown)
    the_window->show();
}

void SoundingsDock::closeEvent(QCloseEvent *event) {
  /* as Dismiss: hide the dock and tell the calling program */
  event->ignore();
  widget_->dismiss();
}

}  // namespace mbvq

extern "C" {

void mbvq_qt_soundings_create(void) {
  /* a safe point: called by the program */
  mbvq::delete_closed();
  if (!mbvq::quit_connected) {
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] { mbvq::delete_closed(); });
    mbvq::quit_connected = true;
  }
  if (mbvq::the_widget != nullptr)
    return;
  mbvq::the_widget = new mbvq::SoundingsWidget;
  QMainWindow *host = nullptr;
  if (mbvq::placement)
    mbvq::placement(mbvq::the_widget);
  else if (mbvq::dock_host && (host = mbvq::dock_host()) != nullptr)
    mbvq::the_dock = new mbvq::SoundingsDock(mbvq::the_widget, host);
  else
    mbvq::the_window = new mbvq::SoundingsWindow(mbvq::the_widget);
}

void mbvq_qt_soundings_show(void) {
  if (mbvq::the_widget == nullptr)
    return;
  QWidget *top = mbvq::outermost();
  top->show();
  top->raise();
  /* a floating dock is a tool window, which showing does not activate */
  if (top == mbvq::the_dock)
    top->activateWindow();
  if (mbvq::the_widget->view() != nullptr)
    mbvq::the_widget->view()->setFocus();
  emit mbvq::the_widget->opened();
}

void mbvq_qt_soundings_hide(void) {
  if (mbvq::the_widget == nullptr)
    return;
  mbvq::outermost()->hide();
  emit mbvq::the_widget->closed();
}

void mbvq_qt_soundings_released(void) {
  if (mbvq::the_widget == nullptr)
    return;
  /* the edits stay with the program; their history goes with the soundings */
  mbvq::the_widget->clear_undo();
  if (mbvq::the_widget->view() != nullptr)
    mbvq::release_soundings_view(mbvq::the_widget->view());
}

void mbvq_qt_soundings_destroy(void) {
  /* possibly inside an event of the window: hide it now, free its drawing
     view now (an OpenGL view with its context; a QRhi view lets go of its
     GPU buffers as it is deleted), delete the window at a safe point */
  mbvq::SoundingsWidget *widget = mbvq::the_widget;
  if (widget == nullptr)
    return;
  QWidget *top = mbvq::outermost();
  mbvq::the_widget = nullptr;
  mbvq::the_window = nullptr;
  mbvq::the_dock = nullptr;
  top->hide();
  widget->clear_undo();
  widget->delete_view();
  mbvq::closed.push_back(top);
  emit widget->closed();
}

void mbvq_qt_soundings_refresh(void) {
  if (mbvq::the_widget != nullptr)
    mbvq::the_widget->refresh();
}

void mbvq_qt_soundings_mousemode(const char *bxstring) {
  if (mbvq::the_widget != nullptr)
    mbvq::the_widget->set_mousemode(mbvq::label_text(bxstring));
}

void mbvq_qt_soundings_status(const char *text, bool sliders) {
  if (mbvq::the_widget != nullptr)
    mbvq::the_widget->set_status(QString::fromLocal8Bit(text), sliders);
}

void mbvq_qt_soundings_cursor(int cursor) {
  if (mbvq::the_widget != nullptr)
    mbvq::the_widget->set_view_cursor(cursor);
}

}  // extern "C"
