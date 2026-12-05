/*--------------------------------------------------------------------
 *    The MB-system:  mb_icons_qt.cc  12/5/2026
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

#include "mb_icons_qt.h"

#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QSize>
#include <QString>

namespace mbicons {

/* the sizes rendered by render_icons.sh (the freedesktop hicolor sizes) */
static const int icon_sizes[] = {16, 22, 24, 32, 48, 64, 128, 256, 512};

void set_application_icon(const char *tool) {
  const QString name = QString::fromUtf8(tool);
  QIcon icon;
  for (const int size : icon_sizes) {
    /* resource path set by mb_qt_app_icon() in CMakeLists.txt */
    const QString file =
        QStringLiteral(":/mbicons/") + name + QStringLiteral("/%1x%1/").arg(size) + name + QStringLiteral(".png");
    if (QFile::exists(file))
      icon.addFile(file, QSize(size, size));
  }
  if (!icon.isNull())
    QGuiApplication::setWindowIcon(icon);
  QGuiApplication::setDesktopFileName(name);
}

}  // namespace mbicons
