/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_qt_main.cc  11/8/2026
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
 * mbeditviz-qt: the Qt6 version of mbeditviz. As the Motif mbeditviz_main.c
 * it creates the main window, whose controller starts mbview and the 3D
 * soundings view, and passes the command line to mbeditviz_init() of the
 * unchanged mbeditviz_prog.c, which reads the options and opens the input.
 * Before the window the program checks that its QRhi API can draw here, and
 * where nothing can, starts again with the legacy OpenGL drawing or ends;
 * a command line that asks for the help skips the check.
 */

#include <QApplication>

#include "mb_icons_qt.h"
#include "mbeditviz_qt_controller.h"
#include "mbeditviz_qt_window.h"
#include "mbvq.h"

int main(int argc, char **argv) {
  /* --renderer first: a valid one leaves argv, so mbeditviz_init() sees the
     options it knows; a bad one stays for it to reject (mbvq.h) */
  const mbvq::RendererOption renderer = mbvq::take_renderer_option(&argc, argv);

  /* the help needs no view: it skips the check */
  const bool help = mbevq::asks_for_help(argc, argv);

  /* one renderer per process, chosen before the QApplication exists: the one
     --renderer names, else the one MB_RENDERER names, else the build's
     default (QRhi where it is built, else the legacy OpenGL backend); the
     check follows */
  mbvq::choose_backend(renderer, !help);
  int status = 0;
  {
    /* the options are for mbeditviz_init(), not for Qt; on GNOME's desktop
       under Wayland the windows go through X11 (mbvq.h) */
    mbvq::QtArguments qt(1, argv);
    QApplication app(qt.argc(), qt.argv());
    QApplication::setApplicationName(QStringLiteral("mbeditviz-qt"));
    mbicons::set_application_icon("mbeditviz-qt");

    /* before any widget: the QRhi API that can draw here, or the end of this
       start (a restart with the legacy OpenGL drawing, or status 14); the
       verbose level of mbeditviz is read only in init() */
    if (help || mbvq::check_renderer(renderer, 0, &status) == mbvq::StartNext::Go) {
      /* the map and the 3D soundings show their axes or north arrow, the map
         its colour scale (their View menus switch them) */
      mbvq::set_axes_default(true);
      mbvq::keep_map_settings(true);
      MbeditvizWindow window;
      /* a QRhi view whose window has no QRhi brings one message over this
         window, once per run (mbvq.h) */
      mbvq::set_failure_parent(&window);
      /* the 3D soundings window is a dock of the map window, floating at
         first (mbvq.h) */
      mbevq::SwathController *controller = window.controller();
      mbvq::set_soundings_dock_host([controller] { return controller->mapWindow(); });
      QObject::connect(&window, &MbeditvizWindow::closed, &app, &QApplication::quit);
      window.show();

      /* show the window before reading the input, as do_wait_until_viewed */
      QApplication::processEvents();

      window.controller()->init(argc, argv);

      return app.exec();
    }
  }

  /* no widget was made, and the QApplication is gone: a pending restart,
     else the status */
  return mbvq::finish_renderer_check(status);
}
