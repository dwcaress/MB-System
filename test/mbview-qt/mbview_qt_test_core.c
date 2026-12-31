/*--------------------------------------------------------------------
 *    The MB-system:  mbview_qt_test_core.c  12/14/2026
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
 * What mbview_qt_test needs from the private part of the mbview core, whose
 * Motif-shaped headers its C++ does not include: the projection of an
 * instance's data as a plot makes it, the position of a point without the
 * projections, the colours that the background work gives the nodes and their
 * histogram equalization, and the value of the overlay grid at a node.
 */

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "mb_define.h"
#include "mb_status.h"

/* the private headers keep a Windows OpenGL context type (HGLRC) */
#ifdef _WIN32
#include <windows.h>
#endif

#include "mbv_xtypes.h"
#include "MB3DView.h"
#include "MB3DSiteList.h"
#include "MB3DRouteList.h"
#include "MB3DNavList.h"
#include "Mb3dsdg.h"
#include "mb3dsoundingsprivate.h"
#include "mbview.h"
#include "mbviewprivate.h"

/* Projects the data of an instance with the display projection of its
   data, as a plot does (mbview_plot). Outside a plot mbview_projectdata()
   stops after the first column and leaves the data unprojected, since the
   last plot set plot_done; here it runs as within a plot, without handing
   events to the toolkit. True if the data are projected. */
bool mbview_qt_test_project(size_t instance) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	const int plot_done = view->plot_done;
	const int plot_interrupt_allowed = view->plot_interrupt_allowed;
	view->plot_done = false;
	view->plot_interrupt_allowed = false;
	view->projected = false;
	mbview_projectdata(instance);
	view->plot_done = plot_done;
	view->plot_interrupt_allowed = plot_interrupt_allowed;
	return (view->projected);
}

/* Marks the data of an instance as not projected, as a change of the
   display projection does (the next plot projects them). */
void mbview_qt_test_unproject(size_t instance) {
	mbviews[instance].projected = false;
}

/* Leaves "not a number" in the memory where the functions called next keep
   their variables. */
static void leave_nan(void) {
	volatile double memory[4096];
	for (int i = 0; i < 4096; i++)
		memory[i] = NAN;
	(void)memory[0];
}

/* Whether a point gets a position while the instance has no display projection.
   It may not depend on what is left in memory. */
bool mbview_qt_test_unprojected_position(size_t instance) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	void (*volatile leave)(void) = leave_nan; /* called through a variable, it is not made part of this function */
	void *display_pjptr = view->display_pjptr;
	double x = NAN, y = NAN, z = NAN;
	view->display_pjptr = NULL;
	(*leave)();
	mbview_projectll2display(instance, 10.0, 54.0, -1000.0, &x, &y, &z);
	view->display_pjptr = display_pjptr;
	return (isfinite(x) && isfinite(y) && isfinite(z));
}

/* Forgets the colours of the nodes; the background work makes them again. */
void mbview_qt_test_uncolor(size_t instance) {
	mbview_colorclear(instance);
}

/* Forgets the histogram equalizations, as a change of a colour range does. */
void mbview_qt_test_unequalize(size_t instance) {
	mbviews[instance].primary_histogram_set = false;
	mbviews[instance].primaryslope_histogram_set = false;
	mbviews[instance].secondary_histogram_set = false;
}

/* Whether the background work has coloured all nodes. */
bool mbview_qt_test_colored(size_t instance) {
	return (mbviews[instance].colordonecount >= mbviews[instance].data.primary_nxy - 1);
}

/* The value of the overlay grid at a node of the primary grid, looked up with
   the projections of the latest mbview_projectdata(). */
double mbview_qt_test_overlay_value(size_t instance, int i, int j) {
	double value = 0.0;
	mbview_getsecondaryvalue(&(mbviews[instance]), &(mbviews[instance].data), i, j, &value);
	return (value);
}
