/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_backend.h  11/7/2026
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
 * The backends of mbview-qt. A backend installs the mbview renderer
 * operations (mbv_render.h) and creates the views. The legacy OpenGL backend
 * (mbvq_backend_gl.cc; built with -DbuildQt6LegacyGL=ON, the default except
 * on macOS, and always without QRhi, where MBVQ_HAVE_GL is defined) holds all
 * OpenGL code of the Qt half and runs the core's OpenGL drawing. The QRhi
 * backend (mbvq_backend_rhi.cc and the mbvq_rhi_* files, the start-up probe
 * in mbrenderer; built with Qt 6.8 or later, its private Gui headers and Qt
 * Shader Tools, where MBVQ_HAVE_RHI is defined) draws what the core records
 * in a batch (mbv_draw_batch.h) with Metal, Direct3D, Vulkan or OpenGL,
 * without any OpenGL call of the core. The null backend
 * (mbvq_backend_null.cc) draws nothing. One backend per process, chosen in
 * main() before the QApplication exists (mbvq.h); the programs confirm its
 * QRhi API after the QApplication, before any widget (check_renderer()). The
 * views come from the backend chosen.
 */

#ifndef MBVIEW_QT_MBVQ_BACKEND_H
#define MBVIEW_QT_MBVQ_BACKEND_H

#include <cstddef>
#include <string>

#include "mbvq.h"

class QWidget;

namespace mbvq {

class AxesPainter;
class ScalePainter;

/* the backend and API that a value of MB_RENDERER names: auto, metal, d3d11,
   d3d12, vulkan and opengl (QRhi with that API; auto with the platform's),
   legacy-gl (the OpenGL backend) and null (the null backend); false for
   anything else */
bool parse_renderer(const char *value, Backend *backend, RhiApi *api);
/* whether this platform can have a QRhi API: Metal on Apple, Direct3D on
   Windows, Vulkan and OpenGL where Qt has them (Default always) */
bool rhi_api_possible(RhiApi api);
/* the backend and API that a value of MB_RENDERER chooses (null or empty when
   it is not set), and the line to write to stderr (empty if none): no value
   gives the default of this build without a line (where QRhi is built, QRhi
   with the platform's API, which the programs confirm with check_renderer();
   else the legacy OpenGL backend), an unknown value the default too, a
   backend this build lacks what resolve_backend() makes of it, an API this
   platform cannot have QRhi with the platform's API. Never a backend this
   build lacks. What choose_backend() asks before set_backend(), also for the
   value of --renderer: the line names the value as source=value. With
   check_follows (the start-up check follows), a line whose result is QRhi
   with the platform's API ends "the first API that works here" instead of
   naming that API. */
void choose_renderer(const char *value, Backend *backend, RhiApi *api, std::string *message,
                     const char *source = "MB_RENDERER", bool check_follows = false);
/* the backend and API that a request becomes in this build, and the line to
   write to stderr (empty if none): a backend this build has stays as asked;
   QRhi where this build has none gives the legacy OpenGL backend, and the
   legacy OpenGL backend where it has none QRhi with the platform's API. What
   set_backend() and choose_renderer() do with a request; no side effects. */
void resolve_backend(Backend *backend, RhiApi *api, std::string *message);
/* the API chosen for the QRhi backend */
RhiApi rhi_api();
/* the name of an API, for messages ("Metal", "Direct3D 11", ...) */
const char *rhi_api_name(RhiApi api);

/* the views of the backend chosen */
QWidget *create_map_view(size_t instance, QWidget *parent);
QWidget *create_profile_view(size_t instance, QWidget *parent);
QWidget *create_soundings_view(QWidget *parent);
/* the axes of a map or 3D soundings view (mbvq_axes.h), which the view
   draws over its lower left corner at the end of each frame; null for any
   other widget */
AxesPainter *view_axes(QWidget *view);
/* the colour scale of a map view (mbvq_scale.h), which the view draws over
   one of its corners at the end of each frame; null for any other widget */
ScalePainter *view_scale(QWidget *view);
/* the profile window sizes its view: a QRhi profile view takes again the
   largest size its QRhi can draw at its pixel ratio; nothing for the other
   backends */
void cap_profile_view(QWidget *view);
/* the program released the soundings in its dismiss notification: a hidden
   QRhi soundings view, which draws no frame that would drop them, lets go of
   its copies of them; nothing for the other backends */
void release_soundings_view(QWidget *view);

/* true while a QRhi view fills its batch (mbv_draw_batch.h): the widgets then
   send their status signals after the fill, so that a slot of the program
   cannot draw another view in the middle of it. The OpenGL backend never
   sets it. */
bool fill_active();
void set_fill_active(bool active);

/* The programs' failure message (mbvq_dialogs.cc; set_failure_parent(),
   mbvq.h): a box, not the stderr line that failure_messages() (mbvq_rhi.h)
   counts, for a QRhi view whose window has no QRhi (renderFailed).
   claim_failure_message() is true while a failure parent is set and no
   message was shown or is queued: the view then queues
   show_failure_message(), so that it never opens inside the paint. That
   call shows the message over the parent set by then, with api, the name of
   the view's QRhi API as the failure line gives it; where none is set by
   then (deleted or cleared), it shows nothing and a later failure may claim
   again. At most one message is shown per process. */
bool claim_failure_message();
void show_failure_message(const QString &api);

#ifdef MBVQ_HAVE_GL
namespace gl_backend {
/* set the default surface format; before QApplication exists */
void configure();
/* install the renderer operations */
void install();
QWidget *create_map_view(size_t instance, QWidget *parent);
QWidget *create_profile_view(size_t instance, QWidget *parent);
QWidget *create_soundings_view(QWidget *parent);
AxesPainter *view_axes(QWidget *view);
ScalePainter *view_scale(QWidget *view);
}  // namespace gl_backend
#endif

namespace null_backend {
void install();
QWidget *create_map_view(size_t instance, QWidget *parent);
QWidget *create_profile_view(size_t instance, QWidget *parent);
QWidget *create_soundings_view(QWidget *parent);
AxesPainter *view_axes(QWidget *view);
ScalePainter *view_scale(QWidget *view);
}  // namespace null_backend

#ifdef MBVQ_HAVE_RHI
namespace rhi_backend {
/* on macOS with the OpenGL API: set the default surface format to the 4.1
   core profile, since the legacy 2.1 context there has no instancing;
   nothing otherwise. Before QApplication exists */
void configure(RhiApi api);
void install();
QWidget *create_map_view(size_t instance, QWidget *parent);
QWidget *create_profile_view(size_t instance, QWidget *parent);
QWidget *create_soundings_view(QWidget *parent);
AxesPainter *view_axes(QWidget *view);
ScalePainter *view_scale(QWidget *view);
void cap_profile_view(QWidget *view);
void release_soundings_view(QWidget *view);
/* the point-size control of the 3D soundings view: the view draws again */
void set_soundings_point_size(double logical_px);
}  // namespace rhi_backend
#endif

}  // namespace mbvq

#endif /* MBVIEW_QT_MBVQ_BACKEND_H */
