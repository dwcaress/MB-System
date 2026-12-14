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
 * mode that Motif does not have (lasso_input). The
 * content is SoundingsWidget; SoundingsWindow is the window of the standalone
 * programs. One per program, as in Motif.
 */

#ifndef MBVIEW_QT_MBVQ_SOUNDINGS_H
#define MBVIEW_QT_MBVQ_SOUNDINGS_H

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
  /* View, Mouse, Action and Dismiss, to show in the bar of the host */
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
  void set_view_cursor(int cursor);
  QWidget *view() const { return view_; }
  /* free the drawing view now (an OpenGL view with its context; a QRhi view
     lets go of its GPU buffers as it is deleted) */
  void delete_view();
  /* the lasso (MBVQ_SDG_EDIT_LASSO) takes this translated event of the view,
     or the h key that chooses it: true if it did (soundings_input) */
  bool lasso_input(const struct mbv_input_event &event);

 signals:
  void titleChanged(const QString &title);
  void statusMessage(const QString &text);
  /* the core shows the editor, or hides or ends it */
  void opened();
  void closed();

 protected:
  /* the view's events that end an outline whose release it will not get */
  bool eventFilter(QObject *watched, QEvent *event) override;

 private:
  QMenu *new_menu(const QString &title);
  /* drop the outline being drawn and hide it */
  void end_lasso();

  QString title_;
  QList<QMenu *> menus_;
  QVBoxLayout *layout_ = nullptr;
  QMenuBar *menu_bar_ = nullptr;
  QWidget *view_ = nullptr;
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

/* the content of the soundings window, nullptr if there is none */
SoundingsWidget *soundings_widget();

/* the standalone soundings window, nullptr if it has none or a host placed the widget */
SoundingsWindow *soundings_window();

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_SOUNDINGS_H */
