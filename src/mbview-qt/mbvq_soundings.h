/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_soundings.h  11/7/2026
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
 * The 3D soundings window of mbview-qt, as the Motif "3D Soundings" window
 * (Mb3dsdg): the edit mode buttons, the status line, the bias and time lag
 * sliders, Reset View, the mouse mode buttons and label, the View, Mouse,
 * Action and Dismiss menus, and the soundings drawing of the backend (under
 * QRhi with a point-size control, set_soundings_point_size), and a Lasso edit
 * mode and an Edit menu with Undo and Redo that Motif does not have
 * (lasso_input, undo), and axes over the view (mbvq_axes.h). The
 * content is SoundingsWidget; SoundingsWindow is the window of the standalone
 * programs, or SoundingsDock, a dock of a program's main window
 * (set_soundings_dock_host). One per program, as in Motif.
 */

#ifndef MBVIEW_QT_MBVQ_SOUNDINGS_H
#define MBVIEW_QT_MBVQ_SOUNDINGS_H

#include <QDockWidget>
#include <QList>
#include <QMainWindow>
#include <QPoint>
#include <QPointer>
#include <functional>
#include <vector>

#include "mbvq_bridge.h"

struct mbv_input_event;
class QAction;
class QLabel;
class QMenu;
class QMenuBar;
class QRadioButton;
class QSlider;
class QVBoxLayout;

namespace mbvq {

class SoundingsWidget final : public QWidget {
  Q_OBJECT

 public:
  explicit SoundingsWidget(QWidget *parent = nullptr);

  QSize sizeHint() const override { return QSize(1040, 600); }

  /* for the program around the editor, the same calls as mbe::EditorWidget */
  QString title() const { return title_; }
  void setTitle(const QString &title);
  /* Edit, View, Mouse, Action and Dismiss, to show in the bar of the host */
  QList<QMenu *> menus() const { return menus_; }
  /* the menus in a bar inside this widget */
  void setMenuBarShown(bool shown);
  /* as the Dismiss menu; the program is told through its dismiss function */
  void dismiss();
  /* True: the edits go to the program as they are made, so nothing has to wait */
  bool prepareToClose(std::function<void()> closed_later = {});

  /* for the library: show the modes of the core */
  void refresh();
  void set_mousemode(const QString &text);
  void set_status(const QString &text, bool sliders);
  /* a cursor of the core (MBV_CURSOR_*); that of the Erase and Restore modes
     is a ring that shows their reach */
  void set_view_cursor(int cursor);
  QWidget *view() const { return view_; }
  /* free the drawing view now (an OpenGL view with its context; a QRhi view
     lets go of its GPU buffers as it is deleted) */
  void delete_view();
  /* the lasso (MBVQ_SDG_EDIT_LASSO) takes this translated event of the view,
     or the h key that chooses it: true if it did (soundings_input) */
  bool lasso_input(const struct mbv_input_event &event);
  /* a translated event of the view for the lasso, else the core, with the
     undo's steps around it (soundings_input) */
  void input(const struct mbv_input_event &event);
  /* the Edit menu: take back the last edit, or make again the last one
     taken back; edits not yet in a step (a drag still held) become one first */
  void undo();
  void redo();
  /* forget the history: the program released the soundings */
  void clear_undo();

 signals:
  void titleChanged(const QString &title);
  void statusMessage(const QString &text);
  /* the core shows the editor, or hides or ends it */
  void opened();
  void closed();

 protected:
  /* the view's events that end an outline or a drag whose release it will
     not get, and its keys pressed with Control (Command on macOS) or Meta */
  bool eventFilter(QObject *watched, QEvent *event) override;

 private:
  /* An undo step: the soundings whose flags an edit changed (indexes into
     the core's array), with their flags before and after it. */
  struct UndoStep {
    const char *label = nullptr;
    std::vector<int> index;
    std::vector<char> before;
    std::vector<char> after;
  };

  QMenu *new_menu(const QString &title);
  /* drop the outline being drawn and hide it */
  void end_lasso();
  /* An edit's step: begun with its label before its events go to the core,
     ended after them. The end compares the flags with those at the end of
     the step before (flags_), where the core's colour mark rose since then
     or scan is set, so every edit is found, the program's own (sparse
     voxels) too; edits made between steps join the next one. New soundings
     start a new history. */
  void begin_step(const char *label);
  void end_step(bool scan = false);
  /* set a step's flags back (forward false) or again, through the core */
  void apply_step(const UndoStep &step, bool forward);
  void update_undo_actions();

  QString title_;
  QList<QMenu *> menus_;
  QVBoxLayout *layout_ = nullptr;
  QMenuBar *menu_bar_ = nullptr;
  QWidget *view_ = nullptr;
  /* the cursor the core set last */
  int cursor_ = 0;
  QLabel *status_ = nullptr;
  QLabel *mousemode_ = nullptr;
  QRadioButton *edit_[MBVQ_SDG_EDIT_MODES] = {};
  QRadioButton *mouse_[2] = {};
  QAction *mouse_action_[2] = {};
  QAction *view_toggle_[4] = {};
  QAction *profiles_[3] = {};
  QAction *color_[4] = {};
  QWidget *sliders_ = nullptr;
  QSlider *bias_[MBVQ_SDG_BIASES] = {};
  QLabel *bias_value_[MBVQ_SDG_BIASES] = {};
  /* the lasso's outline while it is drawn, in physical pixels from the top
     left as the core's input, and the child widget of the view that shows it */
  std::vector<QPoint> lasso_;
  QPointer<QWidget> lasso_overlay_;
  /* the status of a QRhi fill, shown once after it (set_status) */
  QString status_due_;
  bool sliders_due_ = true;
  bool status_queued_ = false;
  bool status_signal_due_ = false;
  /* the undo: its steps, the changes they hold, the Edit menu's items; the
     flags at the end of the last step and the core's marks then (flags_ok_
     false until they are read for the soundings shown); the label of the
     step being made, and whether a left button drag is held */
  std::vector<UndoStep> undo_;
  std::vector<UndoStep> redo_;
  size_t undo_total_ = 0;
  QAction *undo_action_ = nullptr;
  QAction *redo_action_ = nullptr;
  std::vector<char> flags_;
  std::vector<char> flags_now_;
  uint64_t flags_color_ = 0;
  uint64_t flags_mask_ = 0;
  bool flags_ok_ = false;
  const char *step_label_ = nullptr;
  bool stroke_ = false;
};

class SoundingsWindow final : public QMainWindow {
 public:
  explicit SoundingsWindow(SoundingsWidget *widget);

  SoundingsWidget *widget() const { return widget_; }

 protected:
  void closeEvent(QCloseEvent *event) override;

 private:
  SoundingsWidget *widget_;
};

/* the soundings window as a dock of the program's main window
   (set_soundings_dock_host), floating at first */
class SoundingsDock final : public QDockWidget {
 public:
  SoundingsDock(SoundingsWidget *widget, QMainWindow *host);
  ~SoundingsDock() override;

  SoundingsWidget *soundings() const { return widget_; }

 protected:
  void closeEvent(QCloseEvent *event) override;

 private:
  SoundingsWidget *widget_;
};

/* the content of the soundings window, nullptr if there is none */
SoundingsWidget *soundings_widget();

/* the standalone soundings window, nullptr if it has none, is a dock or a host placed the widget */
SoundingsWindow *soundings_window();

/* the soundings window as a dock, nullptr if it is none */
SoundingsDock *soundings_dock();

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_SOUNDINGS_H */
