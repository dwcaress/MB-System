/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_render_core.c  11/15/2026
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
 * What a renderer that draws the core's arrays without OpenGL (the QRhi
 * backend) needs from the private part of the mbview core: the camera of the
 * map view, the node arrays of the primary grid with the modes they are drawn
 * in, which lattice nodes a triangle of the drawing may use, where nodes lie
 * (their longitude and latitude, and the display place of a longitude,
 * latitude and value, for the spheroid's tile boxes), and which contours are
 * made; the cameras of the profile and 3D soundings views, and the pairs of
 * soundings their profile lines join; and, for the overlays of every
 * backend, the directions of east, north and up in the map and 3D soundings
 * views and the colour scale of a map. Only plain C types cross to the Qt
 * half (mbvq_bridge.h).
 * Compiled in every build, like the CPU pick (mbvq_pick_cpu.c); nothing here
 * draws or changes the core's state, apart from the view extents that
 * mbview_camera() and mb3dsoundings_camera() set as a drawing does, with two
 * exceptions:
 * mbvq_c_pick_size() and mbvq_c_camera_moved() do what a plot does every
 * MBV_BOUNDSFREQUENCY plots, and so change the view-bounds counter,
 * data->viewbounds, the pick marks and the CPU pick's cache of the view
 * bounds (call one of them once per frame, with the batch target set), and
 * mbvq_c_camera_moved() draws the pick marks into that target.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

#include "mbvq_bridge.h"

/* Under MBV_GET_GLX_ERRORS (a switch in mbviewprivate.h, or a -D flag) the
   soundings fill calls mbview_glerrorcheck(), that is glGetError(), without
   asking whether it draws with OpenGL (mbv_soundings_core.c). A QRhi view
   fills its batch without any OpenGL context, so the switch is for builds
   with the OpenGL backend only. */
#if defined(MBV_GET_GLX_ERRORS) && defined(MBVQ_HAVE_RHI)
#error "MBV_GET_GLX_ERRORS calls OpenGL while a QRhi view fills its batch: do not define it in a build with the QRhi backend"
#endif

/*------------------------------------------------------------------------------*/
int mbvq_c_camera(size_t instance, double projection[16], double modelview[16]) {
	return (mbview_camera(instance, projection, modelview));
}
/*------------------------------------------------------------------------------*/
void mbvq_c_grid(size_t instance, struct mbvq_grid *grid) {
	const struct mbview_struct *data = &(mbviews[instance].data);

	memset(grid, 0, sizeof(*grid));
	if (data->primary_data != NULL && data->primary_nxy > 0) {
		grid->n_columns = data->primary_n_columns;
		grid->n_rows = data->primary_n_rows;
		grid->data = data->primary_data;
		grid->x = data->primary_x;
		grid->y = data->primary_y;
		grid->z = data->primary_z;
		grid->r = data->primary_r;
		grid->g = data->primary_g;
		grid->b = data->primary_b;
	}
	grid->nodata = data->primary_nodatavalue;
	grid->grid_mode = data->grid_mode;
	/* the shading the colouring applies, as mbview_setcolorparms() takes it */
	if (data->grid_mode == MBV_GRID_VIEW_PRIMARYSLOPE)
		grid->shade_mode = data->slope_shade_mode;
	else if (data->grid_mode == MBV_GRID_VIEW_SECONDARY)
		grid->shade_mode = data->secondary_shade_mode;
	else
		grid->shade_mode = data->primary_shade_mode;
	grid->display_mode = data->display_mode;
	grid->projection_mode = data->display_projection_mode;
	grid->secondary_sameas_primary = data->secondary_sameas_primary;
	grid->contours = data->grid_contour_mode == MBV_VIEW_ON;
	for (int i = 0; i < 4; i++)
		grid->viewbounds[i] = data->viewbounds[i];
	grid->scale = mbviews[instance].scale;
	grid->exaggeration = data->exaggeration;
	grid->zorigin = mbviews[instance].zorigin;
}
/*------------------------------------------------------------------------------*/
void mbvq_c_node_validity(size_t instance, int i0, int i1, int j0, int j1, int stride, unsigned char *valid) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	struct mbview_struct *data = &(view->data);

	if (stride < 1 || i1 < i0 || j1 < j0)
		return;
	const int nj = (j1 - j0) / stride + 1;
	const bool secondary = data->grid_mode == MBV_GRID_VIEW_SECONDARY;
	int a = 0;
	for (int i = i0; i <= i1; i += stride, a++) {
		int b = 0;
		for (int j = j0; j <= j1; j += stride, b++) {
			unsigned char *v = &valid[(size_t)a * nj + b];
			*v = 0;
			if (data->primary_data == NULL || i < 0 || i >= data->primary_n_columns || j < 0 || j >= data->primary_n_rows)
				continue;
			const int k = i * data->primary_n_rows + j;
			if (data->primary_data[k] == data->primary_nodatavalue)
				continue;

			/* in the secondary grid mode a node needs secondary data too, as in
			   the drawing's secondary loop (mbview_drawdata) */
			if (secondary) {
				if (data->secondary_data == NULL)
					continue;
				double secondary_value;
				if (data->secondary_sameas_primary)
					secondary_value = data->secondary_data[k];
				else
					mbview_getsecondaryvalue(view, data, i, j, &secondary_value);
				if (secondary_value == data->secondary_nodatavalue)
					continue;
			}
			*v = 1;
		}
	}
}
/*------------------------------------------------------------------------------*/
void mbvq_c_node_lonlat(size_t instance, int n, const int *i, const int *j, double *lonlat) {
	const struct mbview_struct *data = &(mbviews[instance].data);

	for (int k = 0; k < n; k++) {
		const double xgrid = data->primary_xmin + i[k] * data->primary_dx;
		const double ygrid = data->primary_ymin + j[k] * data->primary_dy;
		mbview_projectgrid2ll(instance, xgrid, ygrid, &lonlat[2 * k], &lonlat[2 * k + 1]);
	}
}
/*------------------------------------------------------------------------------*/
void mbvq_c_display_points(size_t instance, int n, const double *lonlat, double value, double *xyz) {
	for (int k = 0; k < n; k++)
		mbview_projectll2display(instance, lonlat[2 * k], lonlat[2 * k + 1], value, &xyz[3 * k], &xyz[3 * k + 1],
		                         &xyz[3 * k + 2]);
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_contours_made(size_t instance, int rez) {
	const struct mbview_world_struct *view = &(mbviews[instance]);
	if (rez == MBV_REZ_FULL)
		return (view->contourfullrez);
	if (rez == MBV_REZ_HIGH)
		return (view->contourhirez);
	if (rez == MBV_REZ_LOW)
		return (view->contourlorez);
	return (false);
}
/*------------------------------------------------------------------------------*/
/* the view bounds of the camera as it is now, once the counter is due, and the
   3D pick marks sized from them, as in mbview_plot(); not searched for where
   the drawing takes the whole grid instead (3D at full resolution) and no pick
   marks need them */
static bool mbvq_due_viewbounds(size_t instance, bool whole_grid) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	struct mbview_struct *data = &(view->data);

	if (view->viewboundscount < MBV_BOUNDSFREQUENCY)
		return (false);
	const bool pick_marks = data->pick_type != MBV_PICK_NONE && data->display_mode == MBV_DISPLAY_3D;
	if (pick_marks || !whole_grid)
		mbview_viewbounds(instance);
	view->viewboundscount = 0;
	if (pick_marks)
		mbview_picksize(instance);
	return (true);
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_pick_size(size_t instance) {
	const struct mbview_world_struct *view = &(mbviews[instance]);

	/* outside a plot the projection could stop after one column
	   (mbview_projectdata): the counter waits for a projected view */
	if (!view->glx_init || !view->projected || view->data.display_mode != MBV_DISPLAY_3D)
		return (false);
	return (mbvq_due_viewbounds(instance, true));
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_camera_drag(size_t instance) {
	const struct mbview_world_struct *view = &(mbviews[instance]);
	const int mode = view->data.mouse_mode;

	/* the branches of mbview_input() for a motion, in its order: the left
	   button before the middle one before the right one */
	if (view->button1down)
		return (false);
	if (view->button2down)
		return (mode == MBV_MOUSE_MOVE || mode == MBV_MOUSE_ROTATE || mode == MBV_MOUSE_VIEWPOINT);
	return (view->button3down && (mode == MBV_MOUSE_MOVE || mode == MBV_MOUSE_VIEWPOINT));
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_camera_moved(size_t instance, int rez) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	struct mbview_struct *data = &(view->data);

	/* a plot projects the data first */
	if (!view->glx_init || !view->projected || !view->globalprojected)
		return (false);
	const bool whole_grid = rez == MBV_REZ_FULL && data->display_mode == MBV_DISPLAY_3D;
	mbvq_due_viewbounds(instance, whole_grid);
	if (whole_grid) {
		data->viewbounds[0] = 0;
		data->viewbounds[1] = data->primary_n_columns - 1;
		data->viewbounds[2] = 0;
		data->viewbounds[3] = data->primary_n_rows - 1;
	}
	mbview_drawpick(instance);
	return (true);
}
/*------------------------------------------------------------------------------*/
int mbvq_c_profile_camera(size_t instance, double projection[16], double modelview[16]) {
	return (mbview_profile_camera(instance, projection, modelview));
}
/*------------------------------------------------------------------------------*/
int mbvq_c_soundings_camera(double projection[16], double modelview[16]) {
	int error = MB_ERROR_NO_ERROR;
	return (mb3dsoundings_camera(0, projection, modelview, &error));
}
/*------------------------------------------------------------------------------*/
int mbvq_c_soundings_profile_pairs(unsigned int *black, int *n_black, unsigned int *red, int *n_red) {
	const struct mb3dsoundings_struct *soundingdata = (const struct mb3dsoundings_struct *)mb3dsoundings.soundingdata;

	*n_black = 0;
	*n_red = 0;
	if (soundingdata == NULL || soundingdata->soundings == NULL || soundingdata->num_soundings <= 0)
		return (0);
	if (mb3dsoundings.view_profiles == MBS_VIEW_PROFILES_NONE)
		return (soundingdata->num_soundings);

	/* the loop of the profile lines of mb3dsoundings_plot() */
	for (int i = 0; i < soundingdata->num_soundings - 1; i++) {
		const struct mb3dsoundings_sounding_struct *sounding = &(soundingdata->soundings[i]);
		const struct mb3dsoundings_sounding_struct *sounding2 = &(soundingdata->soundings[i + 1]);

		/* a segment only between soundings of the same ping and profile */
		if (sounding2->ifile == sounding->ifile && sounding->iping == sounding2->iping &&
		    sounding->iprofile == sounding2->iprofile) {
			/* black if both soundings are good */
			if (mb_beam_ok(sounding->beamflag) && mb_beam_ok(sounding2->beamflag)) {
				if (black != NULL) {
					black[*n_black] = (unsigned int)i;
					black[*n_black + 1] = (unsigned int)(i + 1);
				}
				*n_black += 2;
			}

			/* else red if flagged profiles are shown */
			else if (mb3dsoundings.view_profiles == MBS_VIEW_PROFILES_ALL) {
				if (red != NULL) {
					red[*n_red] = (unsigned int)i;
					red[*n_red + 1] = (unsigned int)(i + 1);
				}
				*n_red += 2;
			}
		}
	}
	return (soundingdata->num_soundings);
}
/*------------------------------------------------------------------------------*/
/* the length of a vector */
static double mbvq_axes_length(const double v[3]) {
	return (sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
}
/*------------------------------------------------------------------------------*/
/* c = a x b */
static void mbvq_axes_cross(const double a[3], const double b[3], double c[3]) {
	c[0] = a[1] * b[2] - a[2] * b[1];
	c[1] = a[2] * b[0] - a[0] * b[2];
	c[2] = a[0] * b[1] - a[1] * b[0];
}
/*------------------------------------------------------------------------------*/
/* the inverse of the linear part of a column-major camera matrix, row by row;
   false if it is singular */
static bool mbvq_axes_invert(const double m[16], double inverse[9]) {
	const double a00 = m[0], a01 = m[4], a02 = m[8];
	const double a10 = m[1], a11 = m[5], a12 = m[9];
	const double a20 = m[2], a21 = m[6], a22 = m[10];
	const double c00 = a11 * a22 - a12 * a21;
	const double c01 = a12 * a20 - a10 * a22;
	const double c02 = a10 * a21 - a11 * a20;
	const double det = a00 * c00 + a01 * c01 + a02 * c02;
	if (!isfinite(det) || fabs(det) < 1.0e-12)
		return (false);
	inverse[0] = c00 / det;
	inverse[1] = (a02 * a21 - a01 * a22) / det;
	inverse[2] = (a01 * a12 - a02 * a11) / det;
	inverse[3] = c01 / det;
	inverse[4] = (a00 * a22 - a02 * a20) / det;
	inverse[5] = (a02 * a10 - a00 * a12) / det;
	inverse[6] = c02 / det;
	inverse[7] = (a01 * a20 - a00 * a21) / det;
	inverse[8] = (a00 * a11 - a01 * a10) / det;
	return (true);
}
/*------------------------------------------------------------------------------*/
/* The directions east, north and up of display coordinates turned by the
   linear part of a camera (column-major) into unit eye directions, and the
   pixels an eye unit spans across (width) and up (height) the view from the
   projection, relative to the larger. A direction without length (east at a
   pole, up without exaggeration) is taken square to the other two; false if
   that is not possible or a value is not finite. */
static bool mbvq_axes_finish(const double projection[16], const double modelview[16], const double east[3],
                             const double north[3], const double up[3], double width, double height,
                             struct mbvq_axes *axes) {
	double display[3][3];
	memcpy(display[0], east, sizeof(display[0]));
	memcpy(display[1], north, sizeof(display[1]));
	memcpy(display[2], up, sizeof(display[2]));
	double length[3];
	double longest = 0.0;
	for (int k = 0; k < 3; k++) {
		length[k] = mbvq_axes_length(display[k]);
		if (!isfinite(length[k]))
			return (false);
		longest = fmax(longest, length[k]);
	}
	if (!(longest > 0.0))
		return (false);
	int missing = 0;
	for (int k = 0; k < 3; k++)
		missing += length[k] <= 1.0e-6 * longest ? 1 : 0;
	if (missing > 1)
		return (false);
	for (int k = 0; k < 3; k++) {
		if (length[k] <= 1.0e-6 * longest) {
			/* east = north x up, north = up x east, up = east x north */
			mbvq_axes_cross(display[(k + 1) % 3], display[(k + 2) % 3], display[k]);
			length[k] = mbvq_axes_length(display[k]);
			if (!(length[k] > 0.0))
				return (false);
		}
	}
	double *const eye[3] = {axes->east, axes->north, axes->up};
	for (int k = 0; k < 3; k++) {
		for (int r = 0; r < 3; r++)
			eye[k][r] = modelview[r] * display[k][0] + modelview[4 + r] * display[k][1] + modelview[8 + r] * display[k][2];
		const double turned = mbvq_axes_length(eye[k]);
		if (!isfinite(turned) || !(turned > 0.0))
			return (false);
		for (int r = 0; r < 3; r++)
			eye[k][r] /= turned;
	}
	const double across = projection[0] * width;
	const double upward = projection[5] * height;
	const double larger = fmax(fabs(across), fabs(upward));
	if (!isfinite(larger) || !(larger > 0.0))
		return (false);
	axes->across = across / larger;
	axes->upward = upward / larger;
	return (true);
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_map_axes(size_t instance, struct mbvq_axes *axes) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	struct mbview_struct *data = &(view->data);

	memset(axes, 0, sizeof(*axes));
	if (!view->projected || data->width <= 0 || data->height <= 0 || !(view->aspect_ratio > 0.0) || !(view->size2d > 0.0))
		return (false);
	double projection[16], modelview[16];
	mbview_camera(instance, projection, modelview);
	const bool display_3d = data->display_mode == MBV_DISPLAY_3D;

	/* the line through the centre of the view is the eye's z axis: eye
	   (0, 0, s) is display a + s b, in front of a 3D camera for s < 0 */
	double inverse[9];
	if (!mbvq_axes_invert(modelview, inverse))
		return (false);
	double a[3], b[3];
	for (int r = 0; r < 3; r++) {
		a[r] = -(inverse[3 * r] * modelview[12] + inverse[3 * r + 1] * modelview[13] + inverse[3 * r + 2] * modelview[14]);
		b[r] = inverse[3 * r + 2];
	}

	/* the place seen at the centre, by default the grid's centre (the display
	   origin) */
	double centre[3] = {0.0, 0.0, 0.0};
	const double middle = 0.5 * (data->primary_min + data->primary_max);
	if (data->display_projection_mode == MBV_PROJECTION_SPHEROID && view->sphere_refx == 0.0 && view->sphere_refy == 0.0 &&
	    view->sphere_refz == 0.0) {
		/* an earth-centred globe, centred on the display origin
		   (mbview_projectdata): where the line meets it nearer the viewer (the
		   larger s), else the place of the line nearest to its centre */
		double surface[3];
		mbview_projectll2display(instance, 0.0, 0.0, middle, &surface[0], &surface[1], &surface[2]);
		const double bb = b[0] * b[0] + b[1] * b[1] + b[2] * b[2];
		const double ab = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		const double aa = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
		const double rr = surface[0] * surface[0] + surface[1] * surface[1] + surface[2] * surface[2];
		if (!(bb > 0.0))
			return (false);
		double s = -ab / bb;
		const double discriminant = ab * ab - bb * (aa - rr);
		if (discriminant >= 0.0) {
			const double nearer = (-ab + sqrt(discriminant)) / bb;
			if (!display_3d || nearer < 0.0)
				s = nearer;
		}
		for (int r = 0; r < 3; r++)
			centre[r] = a[r] + s * b[r];
	}
	else {
		/* where the line meets the level of the grid's middle value (display
		   z 0), kept within the grid */
		if (fabs(b[2]) > 1.0e-9) {
			const double s = -a[2] / b[2];
			if (!display_3d || s < 0.0) {
				centre[0] = a[0] + s * b[0];
				centre[1] = a[1] + s * b[1];
			}
		}
		const double x0 = view->scale * (view->xmin - view->xorigin);
		const double x1 = view->scale * (view->xmax - view->xorigin);
		const double y0 = view->scale * (view->ymin - view->yorigin);
		const double y1 = view->scale * (view->ymax - view->yorigin);
		centre[0] = fmin(fmax(centre[0], fmin(x0, x1)), fmax(x0, x1));
		centre[1] = fmin(fmax(centre[1], fmin(y0, y1)), fmax(y0, y1));
	}
	double xlon = 0.0, ylat = 0.0;
	mbview_projectdisplay2ll(instance, centre[0], centre[1], centre[2], &xlon, &ylat);
	if (!isfinite(xlon) || !isfinite(ylat))
		return (false);
	ylat = fmin(fmax(ylat, -90.0), 90.0);

	/* east, north and up there, from places 0.0001 degree and 1 unit of the
	   data away */
	const double step = 0.0001;
	const double north_step = ylat + step <= 90.0 ? step : -step;
	double here[3], east_end[3], north_end[3], up_end[3];
	mbview_projectll2display(instance, xlon, ylat, middle, &here[0], &here[1], &here[2]);
	mbview_projectll2display(instance, xlon + step, ylat, middle, &east_end[0], &east_end[1], &east_end[2]);
	mbview_projectll2display(instance, xlon, ylat + north_step, middle, &north_end[0], &north_end[1], &north_end[2]);
	mbview_projectll2display(instance, xlon, ylat, middle + 1.0, &up_end[0], &up_end[1], &up_end[2]);
	double east[3], north[3], up[3];
	for (int r = 0; r < 3; r++) {
		east[r] = east_end[r] - here[r];
		north[r] = (north_end[r] - here[r]) * (north_step > 0.0 ? 1.0 : -1.0);
		up[r] = up_end[r] - here[r];
	}
	if (!mbvq_axes_finish(projection, modelview, east, north, up, data->width, data->height, axes)) {
		memset(axes, 0, sizeof(*axes));
		return (false);
	}
	axes->display_3d = display_3d;
	return (true);
}
/*------------------------------------------------------------------------------*/
/* Adds the values of a histogram equalization (mbview_make_histogram) between
   two values to the knots of a colour scale, where they rise. */
static int mbvq_scale_knots(const float *histogram, double min, double max, double *knot, int n) {
	for (int i = 0; i < MBV_NUM_COLORS; i++) {
		if (histogram[i] > knot[n - 1] && histogram[i] > min && histogram[i] < max)
			knot[n++] = histogram[i];
	}
	return (n);
}
/* The colour of a value in a map, without shading. */
static void mbvq_scale_color(size_t instance, double value, unsigned char color[3]) {
	float rgb[3] = {0.0f, 0.0f, 0.0f};
	mbview_colorvalue_instance(instance, value, &rgb[0], &rgb[1], &rgb[2]);
	for (int c = 0; c < 3; c++)
		color[c] = (unsigned char)(255.0 * fmin(fmax(rgb[c], 0.0), 1.0) + 0.5);
}
/* Whether two colours differ by more than neighbouring steps of a scale. */
static bool mbvq_scale_differ(const unsigned char a[3], const unsigned char b[3]) {
	return (abs(a[0] - b[0]) > 16 || abs(a[1] - b[1]) > 16 || abs(a[2] - b[2]) > 16);
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_scale(size_t instance, struct mbvq_scale *scale) {
	struct mbview_world_struct *view = &(mbviews[instance]);
	const struct mbview_struct *data = &(view->data);

	memset(scale, 0, sizeof(*scale));
	bool shown = data->active && data->primary_nxy > 0 && data->primary_data != NULL;
	const float *histogram = view->primary_histogram;
	bool histogram_set = view->primary_histogram_set;
	const char *label = "Topography (m)";
	scale->equalized = data->primary_histogram;
	if (data->grid_mode == MBV_GRID_VIEW_PRIMARYSLOPE) {
		histogram = view->primaryslope_histogram;
		histogram_set = view->primaryslope_histogram_set;
		label = "Slope (m/m)";
		scale->equalized = data->primaryslope_histogram;
	}
	else if (data->grid_mode == MBV_GRID_VIEW_SECONDARY) {
		shown = shown && data->secondary_nxy > 0 && data->secondary_data != NULL;
		histogram = view->secondary_histogram;
		histogram_set = view->secondary_histogram_set;
		label = mbvq_c_overlay_name(instance);
		scale->equalized = data->secondary_histogram;
	}
	mbview_setcolorparms(instance);
	const double min = view->min, max = view->max;
	if (!shown || !(max > min) || !isfinite(max - min) || (scale->equalized && !histogram_set))
		return (false);
	snprintf(scale->label, sizeof(scale->label), "%s", label);

	/* the values at equal distances along the scale, linear between them: the
	   ends, and with equalization the values of its colours, for the tables
	   that change at sea level those below and those above it */
	double knot[2 * MBV_NUM_COLORS + 2];
	int nknot = 1;
	knot[0] = min;
	if (scale->equalized && view->colortable < MBV_COLORTABLE_SEALEVEL1)
		nknot = mbvq_scale_knots(histogram, min, max, knot, nknot);
	else if (scale->equalized) {
		nknot = mbvq_scale_knots(&histogram[MBV_NUM_COLORS], min, max, knot, nknot);
		nknot = mbvq_scale_knots(&histogram[2 * MBV_NUM_COLORS], min, max, knot, nknot);
	}
	knot[nknot++] = max;

	for (int i = 0; i <= 2 * MBVQ_SCALE_STEPS; i++) {
		const double at = (double)i * (nknot - 1) / (2 * MBVQ_SCALE_STEPS);
		const int k = at < nknot - 2 ? (int)at : nknot - 2;
		const double value = i < 2 * MBVQ_SCALE_STEPS ? knot[k] + (at - k) * (knot[k + 1] - knot[k]) : max;
		if (i % 2 == 0)
			scale->value[i / 2] = value;
		else
			mbvq_scale_color(instance, value, scale->color[i / 2]);
	}

	/* the values just beyond the range (there is no slope below 0) */
	const double beyond = 1.0e-6 * (max - min);
	mbvq_scale_color(instance, min - beyond, scale->below_color);
	mbvq_scale_color(instance, max + beyond, scale->above_color);
	scale->below = mbvq_scale_differ(scale->below_color, scale->color[0]) &&
	               !(data->grid_mode == MBV_GRID_VIEW_PRIMARYSLOPE && min <= 0.0);
	scale->above = mbvq_scale_differ(scale->above_color, scale->color[MBVQ_SCALE_STEPS - 1]);
	return (true);
}
/*------------------------------------------------------------------------------*/
bool mbvq_c_soundings_axes(struct mbvq_axes *axes) {
	const struct mb3dsoundings_struct *soundingdata = (const struct mb3dsoundings_struct *)mb3dsoundings.soundingdata;

	memset(axes, 0, sizeof(*axes));
	if (soundingdata == NULL || !(mb3dsoundings.gl_size > 0.0) || mb3dsoundings.gl_width == 0 || mb3dsoundings.gl_height == 0)
		return (false);
	double projection[16], modelview[16];
	int error = MB_ERROR_NO_ERROR;
	mb3dsoundings_camera(0, projection, modelview, &error);

	/* mbeditviz turns the soundings by the bearing of the selected area
	   (mbeditviz_prog.c), east and north being those of the UTM grid it
	   projects them in (grid north): x = east sin(bearing) + north cos(bearing),
	   y = -east cos(bearing) + north sin(bearing); z is up, scaled by the
	   exaggeration */
	const double east[3] = {soundingdata->sinbearing, -soundingdata->cosbearing, 0.0};
	const double north[3] = {soundingdata->cosbearing, soundingdata->sinbearing, 0.0};
	const double up[3] = {0.0, 0.0, mb3dsoundings.exaggeration * soundingdata->zscale < 0.0 ? -1.0 : 1.0};
	if (!mbvq_axes_finish(projection, modelview, east, north, up, mb3dsoundings.gl_width, mb3dsoundings.gl_height, axes)) {
		memset(axes, 0, sizeof(*axes));
		return (false);
	}
	axes->display_3d = true;
	return (true);
}
/*------------------------------------------------------------------------------*/
