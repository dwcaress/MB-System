/*--------------------------------------------------------------------
 *    The MB-system:  mb_icons_qt.h  12/5/2026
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
 * mbicons-qt: the application icons of the Qt6 tools.
 *
 * A program's CMakeLists.txt calls mb_qt_app_icon(<target> <tool> ...), which
 * embeds the icons of <tool> (src/mbicons-qt/icons) in the program and, on
 * Linux and other freedesktop systems, installs them with a desktop entry.
 * The program calls set_application_icon() right after its QApplication
 * exists.
 */

#ifndef MBICONS_QT_MB_ICONS_QT_H
#define MBICONS_QT_MB_ICONS_QT_H

namespace mbicons {

/* Sets the application icon from the embedded icons of tool (macOS Dock,
   X11 window and task bar) and the desktop file name tool (the Wayland
   application id, which the desktop matches with the installed
   <tool>.desktop and its icon). A tool without embedded icons keeps the
   platform's default icon. */
void set_application_icon(const char *tool);

}  // namespace mbicons

#endif
