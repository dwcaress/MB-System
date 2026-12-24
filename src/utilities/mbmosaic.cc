/*--------------------------------------------------------------------
 *    The MB-system:	mbmosaic.c	2/10/97
 *
 *    Copyright (c) 1997-2025 by
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes 
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *     
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * mbmosaic is an utility used to mosaic amplitude or sidescan
 * data contained in a set of swath mapping sonar data files.
 * This program mosaics the data using a prioritization scheme
 * tied to the apparent grazing angle and look azimuth for the
 * pixels/beams. The grazing
 * angle is calculated as arctan(xtrack / depth) where the
 * acrosstrack distance xtrack is positive to starboard.
 *
 * Author:	D. W. Caress
 * Date:	February 10, 1997
 */

#include <algorithm>
#include <getopt.h>
#include <sys/stat.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "mb_aux.h"
#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_process.h"
#include "mb_status.h"

/* One shell word for system() or popen(): the text quoted, or the text itself
   if it cannot be quoted (as before quoting was added) */
static const char *shell_word(const char *text, char *out, size_t size) {
  return mb_shell_quote(text, out, size) != nullptr ? out : text;
}

/* gridding algorithms */
typedef enum {
    MBMOSAIC_SINGLE_BEST = 1,
    MBMOSAIC_AVERAGE = 2,
} grid_mode_t;

/* grid format definitions */
typedef enum {
    MBMOSAIC_ASCII = 1,
    MBMOSAIC_OLDGRD = 2,
    MBMOSAIC_CDFGRD = 3,
    MBMOSAIC_ARCASCII = 4,
    MBMOSAIC_GMTGRD = 100,
} grid_type_t;

/* gridded data type */
typedef enum {
    MBMOSAIC_DATA_AMPLITUDE = 3,
    MBMOSAIC_DATA_SIDESCAN = 4,
    MBMOSAIC_DATA_FLAT_GRAZING = 5,
    MBMOSAIC_DATA_GRAZING = 6,
    MBMOSAIC_DATA_SLOPE = 7,
} datatype_t ;

/* prioritization mode */
// TODO(schwehr): DANGER!  This appears to be a bitmask, not an enum.
typedef enum {
    MBMOSAIC_PRIORITY_NONE = 0,
    MBMOSAIC_PRIORITY_ANGLE = 1,
    MBMOSAIC_PRIORITY_AZIMUTH = 2,
    MBMOSAIC_PRIORITY_HEADING = 4,
} priority_t;

typedef enum {
    MBMOSAIC_PRIORITYTABLE_FILE = 0,
    MBMOSAIC_PRIORITYTABLE_60DEGREESUP = 1,
    MBMOSAIC_PRIORITYTABLE_67DEGREESUP = 2,
    MBMOSAIC_PRIORITYTABLE_75DEGREESUP = 3,
    MBMOSAIC_PRIORITYTABLE_85DEGREESUP = 4,
    MBMOSAIC_PRIORITYTABLE_60DEGREESDN = 5,
    MBMOSAIC_PRIORITYTABLE_67DEGREESDN = 6,
    MBMOSAIC_PRIORITYTABLE_75DEGREESDN = 7,
    MBMOSAIC_PRIORITYTABLE_85DEGREESDN = 8,
} priority_table_t;

constexpr int n_priority_angle_60degreesup = 3;
double priority_angle_60degreesup_angle[] = {-60, 0, 60};
double priority_angle_60degreesup_priority[] = {1.0, 0.0, 1.0};
constexpr int n_priority_angle_67degreesup = 3;
double priority_angle_67degreesup_angle[] = {-67, 0, 67};
double priority_angle_67degreesup_priority[] = {1.0, 0.0, 1.0};
constexpr int n_priority_angle_75degreesup = 3;
double priority_angle_75degreesup_angle[] = {-75, 0, 75};
double priority_angle_75degreesup_priority[] = {1.0, 0.0, 1.0};
constexpr int n_priority_angle_85degreesup = 3;
double priority_angle_85degreesup_angle[] = {-85, 0, 85};
double priority_angle_85degreesup_priority[] = {1.0, 0.0, 1.0};
constexpr int n_priority_angle_60degreesdn = 3;
double priority_angle_60degreesdn_angle[] = {-60, 0, 60};
double priority_angle_60degreesdn_priority[] = {0.0, 1.0, 0.0};
constexpr int n_priority_angle_67degreesdn = 3;
double priority_angle_67degreesdn_angle[] = {-67, 0, 67};
double priority_angle_67degreesdn_priority[] = {0.0, 1.0, 0.0};
constexpr int n_priority_angle_75degreesdn = 3;
double priority_angle_75degreesdn_angle[] = {-75, 0, 75};
double priority_angle_75degreesdn_priority[] = {0.0, 1.0, 0.0};
constexpr int n_priority_angle_85degreesdn = 3;
double priority_angle_85degreesdn_angle[] = {-85, 0, 85};
double priority_angle_85degreesdn_priority[] = {0.0, 1.0, 0.0};

constexpr int MB7K2SS_NUM_ANGLES = 171;
constexpr double MB7K2SS_ANGLE_MAX = 85.0;

/* flag for no data in grid */;
constexpr int NO_DATA_FLAG = 99999;

/* interpolation mode */;
constexpr int MBMOSAIC_INTERP_NONE = 0;
constexpr int MBMOSAIC_INTERP_GAP = 1;
constexpr int MBMOSAIC_INTERP_NEAR = 2;
constexpr int MBMOSAIC_INTERP_ALL = 3;

/* most data points the spline interpolation takes: mb_zgrid() holds three
   floats per point in one array indexed with int */
constexpr int MBMOSAIC_ZGRID_POINTS_MAX = (std::numeric_limits<int>::max() - 3) / 3;

constexpr int MBMOSAIC_FOOTPRINT_REAL = 0;
constexpr int MBMOSAIC_FOOTPRINT_SPACING = 1;

struct footprint {
	double x[4];
	double y[4];
};

constexpr char program_name[] = "mbmosaic";
constexpr char help_message[] =
    "mbmosaic is an utility used to mosaic amplitude or\n"
    "sidescan data contained in a set of swath sonar data files.\n"
    "This program uses one of four algorithms (gaussian weighted mean,\n"
    "median filter, minimum filter, maximum filter) to grid regions\n"
    "covered by multibeam swaths and then fills in gaps between\n"
    "the swaths (to the degree specified by the user) using a minimum\n"
    "curvature algorithm.";
constexpr char usage_message_old[] =
    "mbmosaic -Ifilelist -Oroot\n"
    "    [-Rwest/east/south/north -Rfactor -Adatatype\n"
    "    -Bborder -Cclip/mode/tension -Dxdim/ydim -Edx[/dy][/units][!]\n"
    "    -Fpriority_range -Ggridkind -H -Jprojection -Llonflip -M -N -Ppings\n"
    "    -Sspeed -Ttopogrid -Ubearing/factor[/mode] -V -Wscale -Xextend\n"
    "    -Ypriority_source -Zbathdef]";
constexpr char usage_message[] =
    "mbmosaic\n"
    "\t--altitude-default=bathdef {-Zbathdef}\n"
    "\t--average=db|linear {-Kdb|linear}\n"
    "\t--border=border {-Bborder}\n"
    "\t--bounds=west/east/south/north {-Rwest/east/south/north}\n"
    "\t--bounds=factor {-Rfactor}\n"
    "\t--data-type=datatype {-Adatatype}\n"
    "\t--directional-priority=bearing/factor[/mode] {-Ubearing/factor[/mode]}\n"
    "\t--extend=extend {-Xextend}\n"
    "\t--extra-grids {-M}\n"
    "\t--grid-dimensions=xdim/ydim {-Dxdim/ydim}\n"
    "\t--grid-format=gridkind {-Ggridkind}\n"
    "\t--grid-spacing=dx[/dy][/units][!] {-Edx[/dy][/units][!]}\n"
    "\t--help {-H}\n"
    "\t--input=filelist {-Ifilelist}\n"
    "\t--longitude-domain=lonflip {-Llonflip}\n"
    "\t--output=root {-Oroot}\n"
    "\t--pings=pings {-Ppings}\n"
    "\t--priority-range=priority_range[/weight] {-Fpriority_range[/weight]}\n"
    "\t--priority-source=priority_source {-Ypriority_source}\n"
    "\t--projection=projection {-Jprojection}\n"
    "\t--speed-minimum=speed {-Sspeed}\n"
    "\t--spline-interpolation=clip/mode/tension {-Cclip/mode/tension}\n"
    "\t--topography-grid=topogridfile {-Ttopogridfile}\n"
    "\t--use-nan {-N}\n"
    "\t--verbose {-V}\n"
    "\t--weighting-scale=scale {-Wscale}\n\n";

/*--------------------------------------------------------------------*/
/*
 * function write_ascii writes output grid to an ascii file
 */
int write_ascii(int verbose, char *outfile, float *grid, int nx, int ny, double xmin, double xmax, double ymin, double ymax,
                double dx, double dy, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       outfile:    %s\n", outfile);
		fprintf(stderr, "dbg2       grid:       %p\n", (void *)grid);
		fprintf(stderr, "dbg2       nx:         %d\n", nx);
		fprintf(stderr, "dbg2       ny:         %d\n", ny);
		fprintf(stderr, "dbg2       xmin:       %f\n", xmin);
		fprintf(stderr, "dbg2       xmax:       %f\n", xmax);
		fprintf(stderr, "dbg2       ymin:       %f\n", ymin);
		fprintf(stderr, "dbg2       ymax:       %f\n", ymax);
		fprintf(stderr, "dbg2       dx:         %f\n", dx);
		fprintf(stderr, "dbg2       dy:         %f\n", dy);
	}

	int status = MB_SUCCESS;

	FILE *fp = fopen(outfile, "w");
	if (fp == nullptr) {
		*error = MB_ERROR_OPEN_FAIL;
		status = MB_FAILURE;
	} else {
		fprintf(fp, "grid created by program mbmosaic\n");
    char user[256], host[256], date[32];
    status = mb_user_host_date(verbose, user, host, date, error);
		fprintf(fp, "program run by %s on %s at %s\n", user, host, date);
		fprintf(fp, "%d %d\n%f %f %f %f\n", nx, ny, xmin, xmax, ymin, ymax);
		for (int i = 0; i < nx * ny; i++) {
			fprintf(fp, "%13.5g ", grid[i]);
			if ((i + 1) % 6 == 0)
				fprintf(fp, "\n");
		}
		if ((nx * ny) % 6 != 0)
			fprintf(fp, "\n");
		fclose(fp);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/*
 * function write_arcascii writes output grid to an Arc/Info ascii file
 */
int write_arcascii(int verbose, char *outfile, float *grid, int nx, int ny, double xmin, double xmax, double ymin, double ymax,
                   double dx, double dy, double nodata, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       outfile:    %s\n", outfile);
		fprintf(stderr, "dbg2       grid:       %p\n", (void *)grid);
		fprintf(stderr, "dbg2       nx:         %d\n", nx);
		fprintf(stderr, "dbg2       ny:         %d\n", ny);
		fprintf(stderr, "dbg2       xmin:       %f\n", xmin);
		fprintf(stderr, "dbg2       xmax:       %f\n", xmax);
		fprintf(stderr, "dbg2       ymin:       %f\n", ymin);
		fprintf(stderr, "dbg2       ymax:       %f\n", ymax);
		fprintf(stderr, "dbg2       dx:         %f\n", dx);
		fprintf(stderr, "dbg2       dy:         %f\n", dy);
		fprintf(stderr, "dbg2       nodata:     %f\n", nodata);
	}

	int status = MB_SUCCESS;

	FILE *fp = fopen(outfile, "w");
	if (fp == nullptr) {
		*error = MB_ERROR_OPEN_FAIL;
		status = MB_FAILURE;
	}

	/* output grid */
	else {
		fprintf(fp, "ncols %d\n", nx);
		fprintf(fp, "nrows %d\n", ny);
		fprintf(fp, "xllcorner %.10g\n", xmin);
		fprintf(fp, "yllcorner %.10g\n", ymin);
		fprintf(fp, "cellsize %.10g\n", dx);
		fprintf(fp, "nodata_value -99999\n");
		for (int j = 0; j < ny; j++) {
			for (int i = 0; i < nx; i++) {
				const int k = i * ny + (ny - 1 - j);
				if (grid[k] == nodata)
					fprintf(fp, "-99999 ");
				else
					fprintf(fp, "%f ", grid[k]);
			}
			fprintf(fp, "\n");
		}
		fclose(fp);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/*
 * function write_oldgrd writes output grid to a
 * GMT version 1 binary grd file
 */
int write_oldgrd(int verbose, char *outfile, float *grid, int nx, int ny, double xmin, double xmax, double ymin, double ymax,
                 double dx, double dy, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       outfile:    %s\n", outfile);
		fprintf(stderr, "dbg2       grid:       %p\n", (void *)grid);
		fprintf(stderr, "dbg2       nx:         %d\n", nx);
		fprintf(stderr, "dbg2       ny:         %d\n", ny);
		fprintf(stderr, "dbg2       xmin:       %f\n", xmin);
		fprintf(stderr, "dbg2       xmax:       %f\n", xmax);
		fprintf(stderr, "dbg2       ymin:       %f\n", ymin);
		fprintf(stderr, "dbg2       ymax:       %f\n", ymax);
		fprintf(stderr, "dbg2       dx:         %f\n", dx);
		fprintf(stderr, "dbg2       dy:         %f\n", dy);
	}

	int status = MB_SUCCESS;

	FILE *fp = fopen(outfile, "w");
	if (fp == nullptr) {
		*error = MB_ERROR_OPEN_FAIL;
		status = MB_FAILURE;
	} else {
		/* output grid */
		fwrite((char *)&nx, 1, 4, fp);
		fwrite((char *)&ny, 1, 4, fp);
		fwrite((char *)&xmin, 1, 8, fp);
		fwrite((char *)&xmax, 1, 8, fp);
		fwrite((char *)&ymin, 1, 8, fp);
		fwrite((char *)&ymax, 1, 8, fp);
		fwrite((char *)&dx, 1, 8, fp);
		fwrite((char *)&dy, 1, 8, fp);
		fwrite((char *)grid, nx * ny, 4, fp);
		fclose(fp);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int double_compare(double *a, double *b) {
	return *a > *b ? 1 : -1;
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_footprint(int verbose, int mode, double beamwidth_xtrack, double beamwidth_ltrack, double altitude,
                           double acrosstrack, double alongtrack, double acrosstrack_spacing, struct footprint *footprint,
                           int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       mode:                %d\n", mode);
		fprintf(stderr, "dbg2       beamwidth_xtrack:    %f\n", beamwidth_xtrack);
		fprintf(stderr, "dbg2       beamwidth_ltrack:    %f\n", beamwidth_ltrack);
		fprintf(stderr, "dbg2       altitude:            %f\n", altitude);
		fprintf(stderr, "dbg2       acrosstrack:         %f\n", acrosstrack);
		fprintf(stderr, "dbg2       alongtrack:          %f\n", alongtrack);
		fprintf(stderr, "dbg2       acrosstrack_spacing: %f\n", acrosstrack_spacing);
	}

	/* calculate footprint location in sonar coordinates */
	const double r = sqrt(altitude * altitude + acrosstrack * acrosstrack + alongtrack * alongtrack);
	double theta;
	double phi;
	double thetap;
	double phip;
	mb_xyz_to_takeoff(verbose, acrosstrack, alongtrack, altitude, &theta, &phi, error);

	phip = phi - 0.5 * beamwidth_ltrack;
	thetap = theta - 0.5 * beamwidth_xtrack;
	if (mode == MBMOSAIC_FOOTPRINT_REAL)
		footprint->x[0] = r * sin(DTR * thetap) * cos(DTR * phip);
	else
		footprint->x[0] = acrosstrack - 0.5 * acrosstrack_spacing;
	footprint->y[0] = r * sin(DTR * thetap) * sin(DTR * phip);

	phip = phi - 0.5 * beamwidth_ltrack;
	thetap = theta + 0.5 * beamwidth_xtrack;
	if (mode == MBMOSAIC_FOOTPRINT_REAL)
		footprint->x[1] = r * sin(DTR * thetap) * cos(DTR * phip);
	else
		footprint->x[1] = acrosstrack + 0.5 * acrosstrack_spacing;
	footprint->y[1] = r * sin(DTR * thetap) * sin(DTR * phip);

	phip = phi + 0.5 * beamwidth_ltrack;
	thetap = theta + 0.5 * beamwidth_xtrack;
	if (mode == MBMOSAIC_FOOTPRINT_REAL)
		footprint->x[2] = r * sin(DTR * thetap) * cos(DTR * phip);
	else
		footprint->x[2] = acrosstrack + 0.5 * acrosstrack_spacing;
	footprint->y[2] = r * sin(DTR * thetap) * sin(DTR * phip);

	phip = phi + 0.5 * beamwidth_ltrack;
	thetap = theta - 0.5 * beamwidth_xtrack;
	if (mode == MBMOSAIC_FOOTPRINT_REAL)
		footprint->x[3] = r * sin(DTR * thetap) * cos(DTR * phip);
	else
		footprint->x[3] = acrosstrack - 0.5 * acrosstrack_spacing;
	footprint->y[3] = r * sin(DTR * thetap) * sin(DTR * phip);

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		for (int i = 0; i < 4; i++)
			fprintf(stderr, "dbg2       footprint: x[%d]:%f y[%d]:%f\n", i, footprint->x[i], i, footprint->y[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* A sample contributes to the cells whose centres lie inside its footprint. If no
   cell centre in the candidate range ix1-ix2, iy1-iy2 lies inside the footprint (a
   footprint smaller than a cell), ifall and jfall return the cell that contains the
   sample position xpos, ypos, otherwise (or if that cell is outside the grid) -1. */
int mbmosaic_get_footprint_fallback(int verbose, struct footprint *footprint, double xpos, double ypos, int ix1, int ix2,
                                    int iy1, int iy2, const double *wbnd, double dx, double dy, int gxdim, int gydim,
                                    int *ifall, int *jfall, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		for (int i = 0; i < 4; i++)
			fprintf(stderr, "dbg2       footprint: x[%d]:%f y[%d]:%f\n", i, footprint->x[i], i, footprint->y[i]);
		fprintf(stderr, "dbg2       xpos:            %f\n", xpos);
		fprintf(stderr, "dbg2       ypos:            %f\n", ypos);
		fprintf(stderr, "dbg2       ix1 ix2:         %d %d\n", ix1, ix2);
		fprintf(stderr, "dbg2       iy1 iy2:         %d %d\n", iy1, iy2);
		fprintf(stderr, "dbg2       gxdim gydim:     %d %d\n", gxdim, gydim);
	}

	bool centre_inside = false;
	for (int ii = ix1; ii <= ix2 && !centre_inside; ii++)
		for (int jj = iy1; jj <= iy2 && !centre_inside; jj++)
			if (mb_pr_point_in_quad(verbose, dx * ii + wbnd[0], dy * jj + wbnd[2], footprint->x, footprint->y, error))
				centre_inside = true;

	*ifall = -1;
	*jfall = -1;
	if (!centre_inside) {
		const int ii = (int)floor((xpos - wbnd[0] + 0.5 * dx) / dx);
		const int jj = (int)floor((ypos - wbnd[2] + 0.5 * dy) / dy);
		if (ii >= 0 && ii < gxdim && jj >= 0 && jj < gydim) {
			*ifall = ii;
			*jfall = jj;
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       ifall:           %d\n", *ifall);
		fprintf(stderr, "dbg2       jfall:           %d\n", *jfall);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_beamangles(int verbose, double sensordepth, int beams_bath, char *beamflag, double *bath, double *bathacrosstrack,
                            double *bathalongtrack, double *gangles, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       sensordepth:      %f\n", sensordepth);
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d  bath:%f %f %f\n", i, beamflag[i], bath[i], bathacrosstrack[i],
			        bathalongtrack[i]);
	}

	/* loop over all beams, calculate grazing angles for valid beams */
	for (int i = 0; i < beams_bath; i++) {
		if (mb_beam_ok(beamflag[i])) {
			gangles[i] = RTD * atan(bathacrosstrack[i] / (bath[i] - sensordepth));
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d  bath:%f %f %f  angle:%f\n", i, beamflag[i], bath[i],
			        bathacrosstrack[i], bathalongtrack[i], gangles[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_beampriorities(int verbose, int priority_mode, int n_priority_angle, double *priority_angle_angle,
                                double *priority_angle_priority, double priority_azimuth, double priority_azimuth_factor,
                                double priority_heading, double priority_heading_factor, double heading, int beams_bath,
                                char *beamflag, double *gangles, double *priorities, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                   %d\n", verbose);
		fprintf(stderr, "dbg2       priority_mode:             %d\n", priority_mode);
		fprintf(stderr, "dbg2       n_priority_angle:          %d\n", n_priority_angle);
		fprintf(stderr, "dbg2       priority angle table:\n");
		for (int i = 0; i < n_priority_angle; i++)
			fprintf(stderr, "dbg2         %d  angle:%f  priority:%f\n", i, priority_angle_angle[i], priority_angle_priority[i]);
		fprintf(stderr, "dbg2       priority_azimuth:          %f\n", priority_azimuth);
		fprintf(stderr, "dbg2       priority_azimuth_factor:   %f\n", priority_azimuth_factor);
		fprintf(stderr, "dbg2       heading:         %f\n", heading);
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry grazing angles:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d angle:%f\n", i, beamflag[i], gangles[i]);
	}

	/* initialize priority array */
	for (int i = 0; i < beams_bath; i++) {
		if (mb_beam_ok(beamflag[i])) {
			priorities[i] = 1.0;
		}
		else {
			priorities[i] = 0.0;
		}
	}

	/* get grazing angle priorities */
	if (priority_mode & MBMOSAIC_PRIORITY_ANGLE) {
		/* loop over data getting angle based priorities */
		for (int i = 0; i < beams_bath; i++) {
			if (mb_beam_ok(beamflag[i])) {
				/* priority zero if outside the range of the priority-angle table */
				if (gangles[i] < priority_angle_angle[0] || gangles[i] > priority_angle_angle[n_priority_angle - 1]) {
					priorities[i] = 0.0;
				}

				/* priority set using the priority-angle table */
				else {
					for (int j = 0; j < n_priority_angle - 1; j++) {
						if (gangles[i] >= priority_angle_angle[j] && gangles[i] < priority_angle_angle[j + 1]) {
							priorities[i] *=
							    (priority_angle_priority[j] + (priority_angle_priority[j + 1] - priority_angle_priority[j]) *
							                                      (gangles[i] - priority_angle_angle[j]) /
							                                      (priority_angle_angle[j + 1] - priority_angle_angle[j]));
						}
					}
				}
			}
		}
	}

	double heading_difference;
	double weight_heading;
	/* get look azimuth priorities */

	if (priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) {
		/* get priorities for starboard and port sides of ping */
		double azi_starboard = heading - 90.0 - priority_azimuth;
		if (azi_starboard > 180.0)
			azi_starboard -= 360.0 * ((int)((azi_starboard + 180.0) / 360.0));
		else if (azi_starboard < -180.0)
			azi_starboard += 360.0 * ((int)((-azi_starboard + 180.0) / 360.0));
		double weight_starboard;
		if (priority_azimuth_factor * azi_starboard <= -90.0 || priority_azimuth_factor * azi_starboard >= 90.0)
			weight_starboard = 0.0;
		else
			weight_starboard = std::max(cos(DTR * priority_azimuth_factor * azi_starboard), 0.0);

		double azi_port = heading + 90.0 - priority_azimuth;
		if (azi_port > 180.0)
			azi_port -= 360.0 * ((int)((azi_port + 180.0) / 360.0));
		else if (azi_port < -180.0)
			azi_port += 360.0 * ((int)((-azi_port + 180.0) / 360.0));
		double weight_port;
		if (priority_azimuth_factor * azi_port <= -90.0 || priority_azimuth_factor * azi_port >= 90.0)
			weight_port = 0.0;
		else
			weight_port = std::max(cos(DTR * priority_azimuth_factor * azi_port), 0.0);

		/* apply the look azimuth priorities */
		for (int i = 0; i < beams_bath; i++) {
			if (mb_beam_ok(beamflag[i])) {
				if (gangles[i] < 0.0)
					priorities[i] *= weight_starboard;
				else
					priorities[i] *= weight_port;
			}
		}
	}

	/* get heading priorities */
	if (priority_mode & MBMOSAIC_PRIORITY_HEADING) {
		/* get priorities for ping */
		heading_difference = heading - priority_heading;
		if (heading_difference > 180.0)
			heading_difference -= 360.0;
		else if (heading_difference < -180.0)
			heading_difference += 360.0;
		if (priority_heading_factor * heading_difference <= -90.0 || priority_heading_factor * heading_difference >= 90.0)
			weight_heading = 0.0;
		else
			weight_heading = std::max(cos(DTR * priority_heading_factor * heading_difference), 0.0);

		/* apply the heading priorities */
		for (int i = 0; i < beams_bath; i++) {
			if (mb_beam_ok(beamflag[i])) {
				priorities[i] *= weight_heading;
			}
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry grazing angles and priorities:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d angle:%f  priority:%f\n", i, beamflag[i], gangles[i], priorities[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_beamslopes(int verbose, int beams_bath, char *beamflag, double *bath, double *bathacrosstrack, double *slopes,
                            int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d  bath:%f %f\n", i, beamflag[i], bath[i], bathacrosstrack[i]);
	}

	/* get grazing angle priorities */
	/* loop over data getting angle based priorities */
	for (int i = 0; i < beams_bath; i++) {
		if (mb_beam_ok(beamflag[i])) {
			/* find previous good beam */
			bool found_pre = false;
			int i0;
			if (i > 0) {
				for (int j = i - 1; j >= 0 && !found_pre; j--) {
					if (mb_beam_ok(beamflag[j])) {
						found_pre = true;
						i0 = j;
					}
				}
			}

			/* find post good beam */
			bool found_post = false;
			int i1;
			if (i < beams_bath - 1) {
				for (int j = i + 1; j < beams_bath && !found_post; j++) {
					if (mb_beam_ok(beamflag[j])) {
						found_post = true;
						i1 = j;
					}
				}
			}

			/* calculate slope */
			if (found_pre && found_post) {
				if (bathacrosstrack[i1] != bathacrosstrack[i0])
					slopes[i] = -(bath[i1] - bath[i0]) / (bathacrosstrack[i1] - bathacrosstrack[i0]);
				else
					slopes[i] = 0.0;
			}
			else if (found_pre) {
				if (bathacrosstrack[i] != bathacrosstrack[i0])
					slopes[i] = -(bath[i] - bath[i0]) / (bathacrosstrack[i] - bathacrosstrack[i0]);
				else
					slopes[i] = 0.0;
			}
			else if (found_post) {
				if (bathacrosstrack[i1] != bathacrosstrack[i])
					slopes[i] = -(bath[i1] - bath[i]) / (bathacrosstrack[i1] - bathacrosstrack[i]);
				else
					slopes[i] = 0.0;
			}
			else {
				slopes[i] = 0.0;
			}
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d  bath:%f %f  slope:%f\n", i, beamflag[i], bath[i], bathacrosstrack[i],
			        slopes[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_bath_getangletable(int verbose, double sensordepth, int beams_bath, char *beamflag, double *bath,
                                double *bathacrosstrack, double *bathalongtrack, double angle_min, double angle_max, int nangle,
                                double *table_angle, double *table_xtrack, double *table_ltrack, double *table_altitude,
                                double *table_range, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       sensordepth:      %f\n", sensordepth);
		fprintf(stderr, "dbg2       beams_bath:      %d\n", beams_bath);
		fprintf(stderr, "dbg2       bathymetry:\n");
		for (int i = 0; i < beams_bath; i++)
			fprintf(stderr, "dbg2         beam:%d  flag:%d  bath:%f %f\n", i, beamflag[i], bath[i], bathacrosstrack[i]);
		fprintf(stderr, "dbg2       angle_min:       %f\n", angle_min);
		fprintf(stderr, "dbg2       angle_max:       %f\n", angle_max);
		fprintf(stderr, "dbg2       nangle:          %d\n", nangle);
	}

	double angle1;
	double factor;
	int jstart;
	int jnext;

	/* loop over the angles and figure out the other table values from the bathymetry */
	const double dangle = (angle_max - angle_min) / (nangle - 1);
	jstart = 0;
	*error = MB_ERROR_NO_ERROR;
	int status = MB_SUCCESS;
	for (int i = 0; i < nangle; i++) {
		/* get angles in takeoff coordinates */
		table_angle[i] = angle_min + dangle * i;
		table_xtrack[i] = 0.0;
		table_ltrack[i] = 0.0;
		table_range[i] = 0.0;

		/* estimate the table values for this angle from the bathymetry */
		bool found = false;
		for (int j = jstart; j < beams_bath - 1 && !found; j++) {
			/* check if this beam is valid */
			if (mb_beam_ok(beamflag[j])) {
				/* look for the next valid beam */
				bool foundnext = false;
				jnext = j;
				for (int jj = j + 1; jj < beams_bath && !foundnext; jj++) {
					if (mb_beam_ok(beamflag[jj])) {
						jnext = jj;
						foundnext = true;
					}
				}

				/* get the angle for beam j */
				const double angle0 = RTD * atan(bathacrosstrack[j] / (bath[j] - sensordepth));
				if (foundnext)
					angle1 = RTD * atan(bathacrosstrack[jnext] / (bath[jnext] - sensordepth));

				/* deal with angle to port of swath edge */
				if (table_angle[i] <= angle0) {
					table_altitude[i] = bath[j] - sensordepth;
					table_xtrack[i] = table_altitude[i] * tan(DTR * table_angle[i]);
					table_ltrack[i] = bathalongtrack[j];
					table_range[i] = sqrt(table_altitude[i] * table_altitude[i] + table_xtrack[i] * table_xtrack[i] +
					                      table_ltrack[i] * table_ltrack[i]);
					found = true;
					jstart = j;
				}

				/* deal with angle to starboard of swath edge */
				else if (!foundnext) {
					table_altitude[i] = bath[j] - sensordepth;
					table_xtrack[i] = table_altitude[i] * tan(DTR * table_angle[i]);
					table_ltrack[i] = bathalongtrack[j];
					table_range[i] = sqrt(table_altitude[i] * table_altitude[i] + table_xtrack[i] * table_xtrack[i] +
					                      table_ltrack[i] * table_ltrack[i]);
					found = true;
					jstart = j;
				}

				/* deal with angle to starboard of swath edge */
				else if (foundnext && table_angle[i] > angle1) {
					if (jnext == beams_bath - 1) {
						table_altitude[i] = bath[j] - sensordepth;
						table_xtrack[i] = table_altitude[i] * tan(DTR * table_angle[i]);
						table_ltrack[i] = bathalongtrack[j];
						table_range[i] = sqrt(table_altitude[i] * table_altitude[i] + table_xtrack[i] * table_xtrack[i] +
						                      table_ltrack[i] * table_ltrack[i]);
						found = true;
					}
					jstart = j;
				}

				/* deal with angle between the two valid beams */
				else if (foundnext && table_angle[i] >= angle0 && table_angle[i] <= angle1) {
					factor = (table_angle[i] - angle0) / (angle1 - angle0);
					table_altitude[i] = (bath[j] - sensordepth) + factor * (bath[jnext] - bath[j]);
					table_xtrack[i] = table_altitude[i] * tan(DTR * table_angle[i]);
					table_ltrack[i] = bathalongtrack[j] + factor * (bathalongtrack[jnext] - bathalongtrack[j]);
					table_range[i] = sqrt(table_altitude[i] * table_altitude[i] + table_xtrack[i] * table_xtrack[i] +
					                      table_ltrack[i] * table_ltrack[i]);
					found = true;
					jstart = j;
				}

				/* else skip */
			}
		}

		/* set error if necessary */
		if (!found) {
			status = MB_FAILURE;
			*error = MB_ERROR_NOT_ENOUGH_DATA;
		}
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       nangle:          %d\n", nangle);
		fprintf(stderr, "dbg2       tables:\n");
		for (int i = 0; i < nangle; i++)
			fprintf(stderr, "dbg2         %d angle:%f  xtrack:%f ltrack:%f altitude:%f range:%f\n", i, table_angle[i],
			        table_xtrack[i], table_ltrack[i], table_altitude[i], table_range[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_flatbottom_getangletable(int verbose, double altitude, double angle_min, double angle_max, int nangle,
                                      double *table_angle, double *table_xtrack, double *table_ltrack, double *table_altitude,
                                      double *table_range, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       altitude:        %f\n", altitude);
		fprintf(stderr, "dbg2       angle_min:       %f\n", angle_min);
		fprintf(stderr, "dbg2       angle_max:       %f\n", angle_max);
		fprintf(stderr, "dbg2       nangle:          %d\n", nangle);
	}

	/* loop over the angles and figure out the other table values from the bathymetry */
	const double dangle = (angle_max - angle_min) / (nangle - 1);
	*error = MB_ERROR_NO_ERROR;
	for (int i = 0; i < nangle; i++) {
		/* get angles in takeoff coordinates */
		table_angle[i] = angle_min + dangle * i;
		table_xtrack[i] = altitude * tan(DTR * table_angle[i]);
		table_ltrack[i] = 0.0;
		table_range[i] = sqrt(altitude * altitude + table_xtrack[i] * table_xtrack[i]);
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       nangle:          %d\n", nangle);
		fprintf(stderr, "dbg2       tables:\n");
		for (int i = 0; i < nangle; i++)
			fprintf(stderr, "dbg2         %d angle:%f  xtrack:%f ltrack:%f altitude:%f range:%f\n", i, table_angle[i],
			        table_xtrack[i], table_ltrack[i], table_altitude[i], table_range[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_ssangles(int verbose, int nangle, double *table_angle, double *table_xtrack, double *table_ltrack,
                          double *table_altitude, double *table_range, int pixels_ss, double *ss, double *ssacrosstrack,
                          double *gangles, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                   %d\n", verbose);
		fprintf(stderr, "dbg2       nangle:          %d\n", nangle);
		fprintf(stderr, "dbg2       tables:\n");
		for (int i = 0; i < nangle; i++)
			fprintf(stderr, "dbg2         %d angle:%f  xtrack:%f ltrack:%f altitude:%f range:%f\n", i, table_angle[i],
			        table_xtrack[i], table_ltrack[i], table_altitude[i], table_range[i]);
		fprintf(stderr, "dbg2       pixels_ss:       %d\n", pixels_ss);
		fprintf(stderr, "dbg2       sidescan:\n");
		for (int i = 0; i < pixels_ss; i++)
			fprintf(stderr, "dbg2         pixel:%d  ss:%f %f\n", i, ss[i], ssacrosstrack[i]);
	}

	/* loop over the sidescan interpolating angles from the table on the basis of ssacrosstrack */
	int jstart = 0;
	for (int i = 0; i < pixels_ss; i++) {
		/* get angles only for valid sidescan */
		if (ss[i] > MB_SIDESCAN_NULL) {
			bool found = false;
			for (int j = jstart; j < nangle - 1 && !found; j++) {
				if (ssacrosstrack[i] < table_xtrack[j]) {
					gangles[i] = table_angle[j];
					found = true;
				}
				else if (ssacrosstrack[i] >= table_xtrack[j] && ssacrosstrack[i] <= table_xtrack[j + 1]) {
					gangles[i] = table_angle[j] + (table_angle[j + 1] - table_angle[j]) * (ssacrosstrack[i] - table_xtrack[j]) /
					                                  (table_xtrack[j + 1] - table_xtrack[j]);
					found = true;
					jstart = j;
				}
				else if (ssacrosstrack[i] >= table_xtrack[j + 1] && j == nangle - 2) {
					gangles[i] = table_angle[j + 1];
					found = true;
				}
			}
		}

		/* zero angles for invalid sidescan */
		else {
			gangles[i] = 0.0;
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       pixels_ss:       %d\n", pixels_ss);
		fprintf(stderr, "dbg2       sidescan grazing angles:\n");
		for (int i = 0; i < pixels_ss; i++)
			fprintf(stderr, "dbg2         pixel:%d  ss:%f %f angle:%f\n", i, ss[i], ssacrosstrack[i], gangles[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbmosaic_get_sspriorities(int verbose, int priority_mode, int n_priority_angle, double *priority_angle_angle,
                              double *priority_angle_priority, double priority_azimuth, double priority_azimuth_factor,
                              double priority_heading, double priority_heading_factor, double heading, int pixels_ss, double *ss,
                              double *gangles, double *priorities, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                   %d\n", verbose);
		fprintf(stderr, "dbg2       priority_mode:             %d\n", priority_mode);
		fprintf(stderr, "dbg2       n_priority_angle:          %d\n", n_priority_angle);
		fprintf(stderr, "dbg2       priority angle table:\n");
		for (int i = 0; i < n_priority_angle; i++)
			fprintf(stderr, "dbg2         %d  angle:%f  priority:%f\n", i, priority_angle_angle[i], priority_angle_priority[i]);
		fprintf(stderr, "dbg2       priority_azimuth:          %f\n", priority_azimuth);
		fprintf(stderr, "dbg2       priority_azimuth_factor:   %f\n", priority_azimuth_factor);
		fprintf(stderr, "dbg2       heading:         %f\n", heading);
		fprintf(stderr, "dbg2       pixels_ss:       %d\n", pixels_ss);
		fprintf(stderr, "dbg2       sidescan grazing angles:\n");
		for (int i = 0; i < pixels_ss; i++)
			fprintf(stderr, "dbg2         pixel:%d  ss:%f angle:%f\n", i, ss[i], gangles[i]);
	}

	/* initialize priority array */
	for (int i = 0; i < pixels_ss; i++) {
		if (ss[i] > MB_SIDESCAN_NULL) {
			priorities[i] = 1.0;
		}
		else {
			priorities[i] = 0.0;
		}
	}

	double heading_difference, weight_heading;

	/* get grazing angle priorities */
	if (priority_mode & MBMOSAIC_PRIORITY_ANGLE) {
		/* loop over data getting angle based priorities */
		for (int i = 0; i < pixels_ss; i++) {
			if (ss[i] > MB_SIDESCAN_NULL) {
				/* priority zero if outside the range of the priority-angle table */
				if (gangles[i] < priority_angle_angle[0] || gangles[i] > priority_angle_angle[n_priority_angle - 1]) {
					priorities[i] = 0.0;
				}

				/* priority set using the priority-angle table */
				else {
					for (int j = 0; j < n_priority_angle - 1; j++) {
						if (gangles[i] >= priority_angle_angle[j] && gangles[i] < priority_angle_angle[j + 1]) {
							priorities[i] *=
							    (priority_angle_priority[j] + (priority_angle_priority[j + 1] - priority_angle_priority[j]) *
							                                      (gangles[i] - priority_angle_angle[j]) /
							                                      (priority_angle_angle[j + 1] - priority_angle_angle[j]));
						}
					}
				}
			}
		}
	}

	/* get look azimuth priorities */
	if (priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) {
		/* get priorities for starboard and port sides of ping */
		double azi_starboard = heading - 90.0 - priority_azimuth;
		if (azi_starboard > 180.0)
			azi_starboard -= 360.0 * ((int)((azi_starboard + 180.0) / 360.0));
		else if (azi_starboard < -180.0)
			azi_starboard += 360.0 * ((int)((-azi_starboard + 180.0) / 360.0));
		double weight_starboard;
		if (priority_azimuth_factor * azi_starboard <= -90.0 || priority_azimuth_factor * azi_starboard >= 90.0)
			weight_starboard = 0.0;
		else
			weight_starboard = std::max(cos(DTR * priority_azimuth_factor * azi_starboard), 0.0);

		double azi_port = heading + 90.0 - priority_azimuth;
		if (azi_port > 180.0)
			azi_port -= 360.0 * ((int)((azi_port + 180.0) / 360.0));
		else if (azi_port < -180.0)
			azi_port += 360.0 * ((int)((-azi_port + 180.0) / 360.0));
		double weight_port;
		if (priority_azimuth_factor * azi_port <= -90.0 || priority_azimuth_factor * azi_port >= 90.0)
			weight_port = 0.0;
		else
			weight_port = std::max(cos(DTR * priority_azimuth_factor * azi_port), 0.0);

		/* apply the look azimuth priorities */
		for (int i = 0; i < pixels_ss; i++) {
			if (ss[i] > MB_SIDESCAN_NULL) {
				if (gangles[i] < 0.0)
					priorities[i] *= weight_starboard;
				else
					priorities[i] *= weight_port;
			}
		}
	}

	/* get heading priorities */
	if (priority_mode & MBMOSAIC_PRIORITY_HEADING) {
		/* get priorities for ping */
		heading_difference = heading - priority_heading;
		if (heading_difference > 180.0)
			heading_difference -= 360.0;
		else if (heading_difference < -180.0)
			heading_difference += 360.0;
		if (priority_heading_factor * heading_difference <= -90.0 || priority_heading_factor * heading_difference >= 90.0)
			weight_heading = 0.0;
		else
			weight_heading = std::max(cos(DTR * priority_heading_factor * heading_difference), 0.0);

		/* apply the look azimuth priorities */
		for (int i = 0; i < pixels_ss; i++) {
			if (ss[i] > MB_SIDESCAN_NULL) {
				priorities[i] *= weight_heading;
			}
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBmosaic function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       pixels_ss:       %d\n", pixels_ss);
		fprintf(stderr, "dbg2       sidescan grazing angles and priorities:\n");
		for (int i = 0; i < pixels_ss; i++)
			fprintf(stderr, "dbg2         pixel:%d  angle:%f  priority:%f\n", i, gangles[i], priorities[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}


/*--------------------------------------------------------------------*/
/* backscatter mosaic information (<root>.bsinfo): the level state of the
   amplitude or sidescan values and the processing that made them, for each
   file that contributes to the mosaic, and a summary of the mixture */
struct mbmosaic_bsinfo {
	FILE *fp = nullptr;
	int pass = 0;                    /* gridding pass that records the files */
	int nping = 0;                   /* data pings sampled in the current file */
	std::vector<int> states;         /* distinct level states in the current file */
	std::map<std::string, int> state_count;
	std::map<std::string, int> settings_count;
	std::map<std::string, int> level_count;
	int nfiles = 0;
	std::vector<int> sector;
	std::vector<double> values[9];
};
constexpr int MBMOSAIC_BSINFO_PINGS = 10; /* data pings sampled per file */

static void mbmosaic_bs_state_string(int state, char *string, size_t size) {
	const struct {
		int bit;
		const char *name;
	} terms[] = {{MB_RADIO_SOURCE_LEVEL, "source level"},
	             {MB_RADIO_RX_SENSITIVITY, "receiver sensitivity"},
	             {MB_RADIO_RANGE_LOSS, "range loss"},
	             {MB_RADIO_AREA_FLAT, "flat-seafloor area"},
	             {MB_RADIO_ANGLE_MODEL, "angle model"},
	             {MB_RADIO_CALIBRATION, "calibration"},
	             {MB_RADIO_AREA_TRUE, "true-seafloor area"},
	             {MB_RADIO_UNKNOWN, "unknown"},
	             {MB_RADIO_BEAM_PATTERN, "beam pattern table"},
	             {MB_RADIO_GAIN_RANGE, "gain: range law and source level"}};
	string[0] = '\0';
	for (size_t i = 0; i < sizeof(terms) / sizeof(terms[0]); i++) {
		if (state & terms[i].bit) {
			const size_t len = strlen(string);
			snprintf(&string[len], size - len, "%s%s", len > 0 ? ", " : "", terms[i].name);
		}
	}
	if (string[0] == '\0')
		snprintf(string, size, "none");
}

/* the processing level (Schimel et al. 2018) of a level state, with the angle
   correction of mbprocess applied (correction != 0) or not */
static std::string mbmosaic_bs_level(int state, int correction) {
	if (state & MB_RADIO_UNKNOWN)
		return correction != 0 ? "unknown, angle table applied" : "unknown";
	std::string level = "BL0";
	if ((state & MB_RADIO_RANGE_LOSS) && (state & (MB_RADIO_AREA_FLAT | MB_RADIO_AREA_TRUE))) {
		level = "BL2";
		if ((state & MB_RADIO_SOURCE_LEVEL) && (state & MB_RADIO_RX_SENSITIVITY))
			level = "BL3";
	}
	if (level != "BL0" && (correction != 0 || (state & MB_RADIO_ANGLE_MODEL)))
		level = "BL4";
	else if (correction != 0)
		level += ", angle table applied";
	if (level != "BL0" && level != "BL2" && !(state & MB_RADIO_CALIBRATION))
		level += " uncalibrated";
	return level;
}

/* sample the level state of one data ping */
static void mbmosaic_bsinfo_ping(int verbose, struct mbmosaic_bsinfo *bs, int datatype, void *mbio_ptr, void *store_ptr) {
	if (bs->fp == nullptr || bs->nping >= MBMOSAIC_BSINFO_PINGS)
		return;
	bs->nping++;
	const int nalloc = static_cast<struct mb_io_struct *>(mbio_ptr)->beams_bath_alloc;
	if (nalloc <= 0)
		return;
	if (static_cast<int>(bs->sector.size()) < nalloc) {
		bs->sector.resize(nalloc);
		for (std::vector<double> &v : bs->values)
			v.resize(nalloc);
	}
	int kind = MB_DATA_NONE;
	int nbeams = 0;
	int amp_state = MB_RADIO_UNKNOWN;
	int ss_state = MB_RADIO_UNKNOWN;
	double bs_normal, bs_oblique, crossover_angle, range_normal, calibration_offset, soundspeed;
	int error = MB_ERROR_NO_ERROR;
	int state = MB_RADIO_UNKNOWN;
	if (mb_extract_radiometry(verbose, mbio_ptr, store_ptr, nalloc, &kind, &nbeams, &amp_state, &ss_state, &bs_normal,
	                          &bs_oblique, &crossover_angle, &range_normal, &calibration_offset, &soundspeed, bs->sector.data(),
	                          bs->values[0].data(), bs->values[1].data(), bs->values[2].data(), bs->values[3].data(),
	                          bs->values[4].data(), bs->values[5].data(), bs->values[6].data(), bs->values[7].data(),
	                          &error) == MB_SUCCESS)
		state = datatype == MBMOSAIC_DATA_SIDESCAN ? ss_state : amp_state;
	if (std::find(bs->states.begin(), bs->states.end(), state) == bs->states.end())
		bs->states.push_back(state);
}

/* the averaging line of a correction table ("## Averaging: ...", written by mbbackangle) */
static void mbmosaic_table_averaging(const char *swathfile, const char *table, char *string, size_t size) {
	snprintf(string, size, "db");
	if (table == nullptr || table[0] == '\0') {
		snprintf(string, size, "no table");
		return;
	}
	mb_path tablepath = "";
	if (table[0] == '/')
		snprintf(tablepath, sizeof(tablepath), "%s", table);
	else {
		const char *slash = strrchr(swathfile, '/');
		if (slash != nullptr)
			snprintf(tablepath, sizeof(tablepath), "%.*s/%s", static_cast<int>(slash - swathfile), swathfile, table);
		else
			snprintf(tablepath, sizeof(tablepath), "%s", table);
	}
	FILE *tfp = fopen(tablepath, "r");
	if (tfp == nullptr) {
		snprintf(string, size, "table not found");
		return;
	}
	char line[MB_PATH_MAXLINE];
	for (int i = 0; i < 100 && fgets(line, sizeof(line), tfp) != nullptr && line[0] == '#'; i++) {
		if (strncmp(line, "## Averaging:", 13) == 0) {
			const char *value = &line[13];
			while (*value == ' ')
				value++;
			snprintf(string, size, "%s", value);
			const size_t len = strlen(string);
			if (len > 0 && string[len - 1] == '\n')
				string[len - 1] = '\0';
			break;
		}
	}
	fclose(tfp);
}

/* write the section of one contributing file and count its state and settings */
static void mbmosaic_bsinfo_file(int verbose, struct mbmosaic_bsinfo *bs, int datatype, int pstatus, const char *path,
                                 const char *file) {
	if (bs->fp == nullptr)
		return;
	bs->nfiles++;
	fprintf(bs->fp, "\nfile: %s\n", file);
	if (pstatus == MB_PROCESSED_USE)
		fprintf(bs->fp, "  processed from: %s\n", path);

	/* level states */
	char text[MB_PATH_MAXLINE];
	std::string states;
	for (size_t i = 0; i < bs->states.size(); i++) {
		mbmosaic_bs_state_string(bs->states[i], text, sizeof(text));
		char one[MB_PATH_MAXLINE + 16];
		snprintf(one, sizeof(one), "%s0x%03x (%s)", i > 0 ? "; " : "", bs->states[i], text);
		states += one;
	}
	if (states.empty())
		states = "no data pings sampled";
	fprintf(bs->fp, "  level state: %s%s\n", states.c_str(), bs->states.size() > 1 ? " [varies]" : "");
	bs->state_count[states]++;

	/* processing keywords of the parameter file */
	struct mb_process_struct process;
	int error = MB_ERROR_NO_ERROR;
	char path_par[MB_PATH_MAXLINE];
	snprintf(path_par, sizeof(path_par), "%s", path);
	char parfile[MB_PATH_MAXLINE + 8];
	snprintf(parfile, sizeof(parfile), "%s.par", path_par);
	struct stat file_status;
	if (stat(parfile, &file_status) != 0) {
		/* a processed file listed directly (<root>p.mbXX): use the parameter file of
		   the file it was processed from (<root>.mbXX) */
		const char *suffix = strrchr(path, '.');
		if (suffix != nullptr && suffix > path && *(suffix - 1) == 'p' && strncmp(suffix, ".mb", 3) == 0) {
			snprintf(path_par, sizeof(path_par), "%.*s%s", static_cast<int>(suffix - path - 1), path, suffix);
			snprintf(parfile, sizeof(parfile), "%s.par", path_par);
		}
	}
	std::string settings;
	int correction = 0;
	if (stat(parfile, &file_status) == 0 && mb_pr_readpar(verbose, path_par, false, &process, &error) == MB_SUCCESS) {
		if (strcmp(path_par, path) != 0)
			fprintf(bs->fp, "  parameter file of: %s\n", path_par);
		char line[4 * MB_PATH_MAXLINE];
		snprintf(line, sizeof(line), "BSLEVELMODE %d BSLEVELSLOPE %d BSLEVELLAMBERT %d; BSPATTERNMODE %d BSPATTERNFILE %s",
		         process.mbp_bslevel_mode, process.mbp_bslevel_slope, process.mbp_bslevel_lambert,
		         process.mbp_bspattern_mode, process.mbp_bspattern_mode != 0 ? process.mbp_bspattern_file : "-");
		settings = line;
		fprintf(bs->fp, "  level reduction: %s\n", line);
		const bool sidescan = datatype == MBMOSAIC_DATA_SIDESCAN;
		const int mode = sidescan ? process.mbp_sscorr_mode : process.mbp_ampcorr_mode;
		correction = mode;
		const char *table = sidescan ? process.mbp_sscorrfile : process.mbp_ampcorrfile;
		const double refmin = sidescan ? process.mbp_sscorr_refmin : process.mbp_ampcorr_refmin;
		const double refmax = sidescan ? process.mbp_sscorr_refmax : process.mbp_ampcorr_refmax;
		char reference[64];
		if (refmax > refmin)
			snprintf(reference, sizeof(reference), "%sCORRREFERENCE %g/%g", sidescan ? "SS" : "AMP", refmin, refmax);
		else
			snprintf(reference, sizeof(reference), "%sCORRANGLE %g", sidescan ? "SS" : "AMP",
			         sidescan ? process.mbp_sscorr_angle : process.mbp_ampcorr_angle);
		char averaging[MB_PATH_MAXLINE];
		if (mode != 0)
			mbmosaic_table_averaging(path_par, table, averaging, sizeof(averaging));
		else
			snprintf(averaging, sizeof(averaging), "-");
		snprintf(line, sizeof(line), "%sCORRMODE %d %sCORRTYPE %d %sCORRSLOPE %d %s; table averaging: %s",
		         sidescan ? "SS" : "AMP", mode, sidescan ? "SS" : "AMP",
		         sidescan ? process.mbp_sscorr_type : process.mbp_ampcorr_type, sidescan ? "SS" : "AMP",
		         sidescan ? process.mbp_sscorr_slope : process.mbp_ampcorr_slope, reference, averaging);
		fprintf(bs->fp, "  angle correction: %s\n", line);
		settings += "; ";
		settings += line;
		if (sidescan) {
			snprintf(line, sizeof(line), "SSRECALCMODE %d", process.mbp_ssrecalc_mode);
			fprintf(bs->fp, "  sidescan recalculation: %s\n", line);
			settings += "; ";
			settings += line;
		}
	}
	else {
		settings = "no parameter file";
		fprintf(bs->fp, "  parameter file: none\n");
	}
	bs->settings_count[settings]++;

	/* processing level */
	std::string level;
	for (size_t i = 0; i < bs->states.size(); i++) {
		const std::string one = mbmosaic_bs_level(bs->states[i], correction);
		if (i == 0)
			level = one;
		else if (one != level)
			level = "mixed";
	}
	if (level.empty())
		level = "unknown";
	fprintf(bs->fp, "  processing level: %s\n", level.c_str());
	bs->level_count[level]++;
}

/*--------------------------------------------------------------------*/
/* Read the argument dx[/dy][/units] of -E (without a trailing !): a single
   value sets both dx and dy, and the units, meters if none are given, may
   follow either value, after a slash or right after the value; returns
   false if the argument cannot be read, also with units on both values
   (10m/20m), where the second would be lost. */
static bool mbmosaic_read_spacing(const char *arg, double *dx, double *dy, char *units, size_t units_size) {
	char *end = nullptr;
	const double x = strtod(arg, &end);
	if (end == arg)
		return false;
	double y = x;
	const char *rest = end;
	if (rest[0] == '/') {
		const double y_read = strtod(rest + 1, &end);
		if (end != rest + 1) {
			y = y_read;
			rest = end;
		}
	}
	if (rest[0] == '/')
		rest++;
	const char *slash = strchr(rest, '/');
	if ((rest[0] != '\0' && !isalpha((unsigned char)rest[0])) || (slash != nullptr && slash[1] != '\0'))
		return false;
	*dx = x;
	*dy = y;
	snprintf(units, units_size, "%s", rest[0] != '\0' ? rest : "meters");
	return true;
}

/*--------------------------------------------------------------------*/
/* Set the units of the grid spacing (-E) to "meters", "km", "feet",
   "degrees", "arcmin" or "arcsec", converting spacings in miles, nautical
   miles, centimeters and millimeters to meters; the unit names are matched
   in any case, and any other word is read as before, by its first letter
   (m meters, k km, f feet) or as degrees, with a warning. */
static void mbmosaic_spacing_units(FILE *outfp, char *units, size_t units_size, double *dx, double *dy) {
	/* the unit names, matched in any case, the units they are read as, and the
	   factors that convert miles, nautical miles, cm and mm to meters */
	static const struct {
		const char *name;
		const char *units;
		double factor;
	} unit_names[] = {{"m", "meters", 1.0}, {"meter", "meters", 1.0}, {"meters", "meters", 1.0},
	                  {"metre", "meters", 1.0}, {"metres", "meters", 1.0},
	                  {"km", "km", 1.0}, {"kilometer", "km", 1.0}, {"kilometers", "km", 1.0},
	                  {"kilometre", "km", 1.0}, {"kilometres", "km", 1.0},
	                  {"ft", "feet", 1.0}, {"foot", "feet", 1.0}, {"feet", "feet", 1.0},
	                  {"mi", "meters", 1609.344}, {"mile", "meters", 1609.344}, {"miles", "meters", 1609.344},
	                  {"nmi", "meters", 1852.0}, {"cm", "meters", 0.01}, {"mm", "meters", 0.001},
	                  {"deg", "degrees", 1.0}, {"degree", "degrees", 1.0}, {"degrees", "degrees", 1.0},
	                  {"arcmin", "arcmin", 1.0}, {"arcminute", "arcmin", 1.0}, {"arcminutes", "arcmin", 1.0},
	                  {"min", "arcmin", 1.0}, {"minute", "arcmin", 1.0}, {"minutes", "arcmin", 1.0},
	                  {"arcsec", "arcsec", 1.0}, {"arcsecond", "arcsec", 1.0}, {"arcseconds", "arcsec", 1.0},
	                  {"sec", "arcsec", 1.0}, {"second", "arcsec", 1.0}, {"seconds", "arcsec", 1.0}};

	/* the word in lower case, cut short if longer than any unit name */
	char word[16];
	size_t n = 0;
	for (; n < sizeof(word) - 1 && units[n] != '\0'; n++)
		word[n] = (char)tolower((unsigned char)units[n]);
	word[n] = '\0';

	if (units[n] == '\0') {
		for (const auto &unit_name : unit_names) {
			if (strcmp(word, unit_name.name) == 0) {
				*dx *= unit_name.factor;
				*dy *= unit_name.factor;
				snprintf(units, units_size, "%s", unit_name.units);
				return;
			}
		}
	}

	const char *read_as = "degrees";
	if (word[0] == 'm')
		read_as = "meters";
	else if (word[0] == 'k')
		read_as = "km";
	else if (word[0] == 'f')
		read_as = "feet";
	else if (strncmp(word, "arcmin", 6) == 0)
		read_as = "arcmin";
	else if (strncmp(word, "arcsec", 6) == 0)
		read_as = "arcsec";
	fprintf(outfp, "\nWarning: the grid spacing units \"%s\" (-E) are not known; read as %s\n", units, read_as);
	snprintf(units, units_size, "%s", read_as);
}

/*--------------------------------------------------------------------*/
/* the map projection with eastings and northings in meters whatever the units
   of the projection, which are meters_per_unit meters long */
static void mbmosaic_proj_forward(int verbose, void *pjptr, double meters_per_unit, double lon, double lat, double *easting,
                                  double *northing, int *error) {
	/* geographic coordinates (no units of length): change of datum */
	if (meters_per_unit <= 0.0) {
		*easting = lon;
		*northing = lat;
		/* a position without a transformation is placed outside of any grid */
		if (mb_proj_datum_forward(verbose, pjptr, easting, northing, error) != MB_SUCCESS) {
			*northing = -91.0;
			*error = MB_ERROR_NO_ERROR;
		}
		return;
	}
	mb_proj_forward(verbose, pjptr, lon, lat, easting, northing, error);
	*easting *= meters_per_unit;
	*northing *= meters_per_unit;
}

static void mbmosaic_proj_inverse(int verbose, void *pjptr, double meters_per_unit, double easting, double northing, double *lon,
                                  double *lat, int *error) {
	mb_proj_inverse(verbose, pjptr, easting / meters_per_unit, northing / meters_per_unit, lon, lat, error);
}

/*--------------------------------------------------------------------*/
/* warn if the PROJ library lacks files for the best conversion between WGS84 and
   a coordinate system in an area */
static void mbmosaic_missing_files(FILE *outfp, int verbose, char *projection, void *pjptr, double bounds[4]) {
	char message[MB_COMMENT_MAXLINE] = "";
	int error = MB_ERROR_NO_ERROR;
	mb_proj_missing_files(verbose, projection, pjptr, bounds, message, &error);
	if (strlen(message) > 0)
		fprintf(outfp, "\n%s", message);
}

/*--------------------------------------------------------------------*/

int main(int argc, char **argv) {
	int verbose = 0;
	int format;
	int pings;
	int lonflip;
	double bounds[4];
	int btime_i[7];
	int etime_i[7];
	double speedmin;
	double timegap;
	int status = mb_defaults(verbose, &format, &pings, &lonflip, bounds, btime_i, etime_i, &speedmin, &timegap);

	datatype_t datatype = MBMOSAIC_DATA_SIDESCAN;
	bool usefiltered = false;
	double border = 0.0;
	int clip = 0;
	int clipmode = MBMOSAIC_INTERP_NONE;
	double tension = 0.0;
	int xdim = 101;
	int ydim = 101;
	bool spacing_priority = false;
	bool set_dimensions = false;
	double dx_set = 0.0;
	double dy_set = 0.0;
	mb_path units = "";
	bool set_spacing = false;
	double priority_range = 0.0;
	int weight_priorities = 0;
	grid_mode_t grid_mode = MBMOSAIC_SINGLE_BEST;
	char gridkindstring[MB_PATH_MAXLINE] = "";
	grid_type_t gridkind = MBMOSAIC_GMTGRD;
	bool more = false;
	mb_path filelist = "datalist.mb-1";
	bool projection_pars_f = false;
	mb_path projection_pars = "";
	bool use_NaN = false;
	mb_path fileroot = "grid";
	double boundsfactor = 0.0;
	double gbnd[4] = {0.0, 0.0, 0.0, 0.0};
	bool gbndset = false;
	mb_path topogridfile = "";
	bool usetopogrid = false;
	double priority_heading = 0.0;
	double priority_heading_factor = 1.0;
	int k_mode;  // For option "u"
	priority_t priority_mode = MBMOSAIC_PRIORITY_NONE;
	double priority_azimuth = 0.0;
	double priority_azimuth_factor = 1.0;
	double scale = 1.0;
	bool average_linear = false; /* Gaussian mean of the linear intensities 10^(value/10) */
	double extend = 0.0;
	priority_table_t priority_source = MBMOSAIC_PRIORITYTABLE_FILE;
	char pfile[MB_PATH_MAXLINE] = "";
	int n_priority_angle = 0;
	double *priority_angle_angle = nullptr;
	double *priority_angle_priority = nullptr;
	double altitude_default = 1000.0;
	/* output stream for basic stuff (stdout if verbose <= 1,
	    stderr if verbose > 1) */
	FILE *outfp = nullptr;

	{
		static struct option options[] = {{"verbose", no_argument, nullptr, 0},
		                                  {"help", no_argument, nullptr, 0},
		                                  {"altitude-default", required_argument, nullptr, 0},
		                                  {"average", required_argument, nullptr, 0},
		                                  {"border", required_argument, nullptr, 0},
		                                  {"bounds", required_argument, nullptr, 0},
		                                  {"data-type", required_argument, nullptr, 0},
		                                  {"directional-priority", required_argument, nullptr, 0},
		                                  {"extend", required_argument, nullptr, 0},
		                                  {"extra-grids", no_argument, nullptr, 0},
		                                  {"grid-dimensions", required_argument, nullptr, 0},
		                                  {"grid-format", required_argument, nullptr, 0},
		                                  {"grid-spacing", required_argument, nullptr, 0},
		                                  {"input", required_argument, nullptr, 0},
		                                  {"longitude-domain", required_argument, nullptr, 0},
		                                  {"output", required_argument, nullptr, 0},
		                                  {"pings", required_argument, nullptr, 0},
		                                  {"priority-range", required_argument, nullptr, 0},
		                                  {"priority-source", required_argument, nullptr, 0},
		                                  {"projection", required_argument, nullptr, 0},
		                                  {"speed-minimum", required_argument, nullptr, 0},
		                                  {"spline-interpolation", required_argument, nullptr, 0},
		                                  {"topography-grid", required_argument, nullptr, 0},
		                                  {"use-nan", no_argument, nullptr, 0},
		                                  {"weighting-scale", required_argument, nullptr, 0},
		                                  {nullptr, 0, nullptr, 0}};

		bool errflg = false;
		bool help = false;
		int c;
		int option_index;
		while ((c = getopt_long(argc, argv, "A:a:B:b:C:c:D:d:E:e:F:f:G:g:HhI:i:J:j:K:k:L:l:MmNnO:o:P:p:R:r:S:s:T:t:U:u:VvW:w:X:x:Y:y:Z:z:", options, &option_index)) !=
		       -1)
		{
			switch (c) {
			case 0:
				if (strcmp("verbose", options[option_index].name) == 0) {
					verbose++;
				}
				else if (strcmp("help", options[option_index].name) == 0) {
					help = true;
				}
				else if (strcmp("data-type", options[option_index].name) == 0) {
					int tmp;
					sscanf(optarg, "%d", &tmp);
					datatype = (datatype_t)tmp;
					if (optarg[1] == 'f' || optarg[1] == 'F')
						usefiltered = true;
				}
				else if (strcmp("border", options[option_index].name) == 0) {
					sscanf(optarg, "%lf", &border);
				}
				else if (strcmp("spline-interpolation", options[option_index].name) == 0) {
					const int n = sscanf(optarg, "%d/%d/%lf", &clip, &clipmode, &tension);
					if (n < 1)
						clipmode = MBMOSAIC_INTERP_NONE;
					else if (n == 1 && clip > 0)
						clipmode = MBMOSAIC_INTERP_GAP;
					else if (n == 1)
						clipmode = MBMOSAIC_INTERP_NONE;
					else if (clip > 0 && clipmode < 0)
						clipmode = MBMOSAIC_INTERP_GAP;
					else if (clipmode >= 3)
						clipmode = MBMOSAIC_INTERP_ALL;
					if (n < 3) {
						tension = 0.0;
					}
				}
				else if (strcmp("grid-dimensions", options[option_index].name) == 0) {
					const int n = sscanf(optarg, "%d/%d", &xdim, &ydim);
					if (n == 2)
						set_dimensions = true;
				}
				else if (strcmp("grid-spacing", options[option_index].name) == 0) {
					if (optarg[strlen(optarg) - 1] == '!') {
						spacing_priority = true;
						optarg[strlen(optarg) - 1] = '\0';
					}
					if (mbmosaic_read_spacing(optarg, &dx_set, &dy_set, units, sizeof(units))) {
						set_spacing = true;
					}
					else {
						fprintf(stdout, "Invalid grid spacing option: --grid-spacing=%s\n\n", optarg);
						errflg = true;
					}
				}
				else if (strcmp("priority-range", options[option_index].name) == 0) {
					sscanf(optarg, "%lf/%d", &priority_range, &weight_priorities);
					grid_mode = MBMOSAIC_AVERAGE;
				}
				else if (strcmp("grid-format", options[option_index].name) == 0) {
					if (optarg[0] == '=') {
						gridkind = MBMOSAIC_GMTGRD;
						snprintf(gridkindstring, sizeof(gridkindstring), "%s", optarg);
					}
					else {
						int tmp;
						int nscan = sscanf(optarg, "%d", &tmp);
						// Range check
						if (nscan == 1 && tmp >= 1 && tmp <= 4) {
							gridkind = (grid_type_t)tmp;
							if (gridkind == MBMOSAIC_CDFGRD) {
								gridkind = MBMOSAIC_GMTGRD;
								gridkindstring[0] = '\0';
							}
						} else if (optarg[0] == 'n' || optarg[0] == 'c' || optarg[0] == 'b'
						          || optarg[0] == 'r' || optarg[0] == 's' || optarg[0] == 'a'
						          || optarg[0] == 'e' || optarg[0] == 'g'){
							snprintf(gridkindstring, sizeof(gridkindstring), "=%s", optarg);
							gridkind = MBMOSAIC_GMTGRD;
						} else {
							fprintf(stdout, "Invalid gridkind option: -G%s\n\n", optarg);
							errflg = true;
						}
					}
				}
				else if (strcmp("input", options[option_index].name) == 0) {
					snprintf(filelist, sizeof(filelist), "%s", optarg);
				}
				else if (strcmp("projection", options[option_index].name) == 0) {
					sscanf(optarg, "%1023s", projection_pars);
					projection_pars_f = true;
				}
				else if (strcmp("longitude-domain", options[option_index].name) == 0) {
					sscanf(optarg, "%d", &lonflip);
				}
				else if (strcmp("extra-grids", options[option_index].name) == 0) {
					more = true;
				}
				else if (strcmp("use-nan", options[option_index].name) == 0) {
					use_NaN = true;
				}
				else if (strcmp("output", options[option_index].name) == 0) {
					snprintf(fileroot, sizeof(fileroot), "%s", optarg);
				}
				else if (strcmp("pings", options[option_index].name) == 0) {
					sscanf(optarg, "%d", &pings);
				}
				else if (strcmp("bounds", options[option_index].name) == 0) {
					if (strchr(optarg, '/') == nullptr) {
						sscanf(optarg, "%lf", &boundsfactor);
						if (boundsfactor <= 1.0)
							boundsfactor = 0.0;
					}
					else {
						mb_get_bounds(optarg, gbnd);
						gbndset = true;
					}
				}
				else if (strcmp("speed-minimum", options[option_index].name) == 0) {
					sscanf(optarg, "%lf", &speedmin);
				}
				else if (strcmp("topography-grid", options[option_index].name) == 0) {
					snprintf(topogridfile, sizeof(topogridfile), "%s", optarg);
					usetopogrid = true;
				}
				else if (strcmp("directional-priority", options[option_index].name) == 0) {
					double t1;  // bearing
					double t2;  // factor
					const int n = sscanf(optarg, "%lf/%lf/%d", &t1, &t2, &k_mode);
					if (n == 3 && k_mode == 1) {
						priority_heading = t1;
						priority_heading_factor = t2;
						if ((priority_mode & MBMOSAIC_PRIORITY_HEADING) == 0) {
							priority_mode = static_cast<priority_t>(
								static_cast<int>(priority_mode) +
								static_cast<int>(MBMOSAIC_PRIORITY_HEADING));

						}
					}
					else if (n >= 2) {
						priority_azimuth = t1;
						priority_azimuth_factor = t2;
						if ((priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) == 0) {
							priority_mode = static_cast<priority_t>(
								static_cast<int>(priority_mode) +
								static_cast<int>(MBMOSAIC_PRIORITY_AZIMUTH));
						}
					}
					else if (n >= 1) {
						priority_azimuth = t1;
						priority_azimuth_factor = 1.0;
						if ((priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) == 0) {
							priority_mode = static_cast<priority_t>(
								static_cast<int>(priority_mode) +
								static_cast<int>(MBMOSAIC_PRIORITY_AZIMUTH));
						}
					}
				}
				else if (strcmp("weighting-scale", options[option_index].name) == 0) {
					sscanf(optarg, "%lf", &scale);
				}
				else if (strcmp("extend", options[option_index].name) == 0) {
					sscanf(optarg, "%lf", &extend);
				}
				else if (strcmp("priority-source", options[option_index].name) == 0) {
					int tmp = MBMOSAIC_PRIORITYTABLE_FILE;
					int n = sscanf(optarg, "%d", &tmp);
					if (n == 1) {
						if (tmp > MBMOSAIC_PRIORITYTABLE_FILE && tmp <= MBMOSAIC_PRIORITYTABLE_85DEGREESDN)
							priority_source = (priority_table_t)tmp;
						else {
							fprintf(outfp, "\nInvalid argument to -Ypriority_source option: %s\n", optarg);
							errflg = true;
						}
					}
					if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE) {
						snprintf(pfile, sizeof(pfile), "%s", optarg);
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESUP) {
						n_priority_angle = n_priority_angle_60degreesup;
						priority_angle_angle = priority_angle_60degreesup_angle;
						priority_angle_priority = priority_angle_60degreesup_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESUP) {
						n_priority_angle = n_priority_angle_67degreesup;
						priority_angle_angle = priority_angle_67degreesup_angle;
						priority_angle_priority = priority_angle_67degreesup_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESUP) {
						n_priority_angle = n_priority_angle_75degreesup;
						priority_angle_angle = priority_angle_75degreesup_angle;
						priority_angle_priority = priority_angle_75degreesup_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESUP) {
						n_priority_angle = n_priority_angle_85degreesup;
						priority_angle_angle = priority_angle_85degreesup_angle;
						priority_angle_priority = priority_angle_85degreesup_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESDN) {
						n_priority_angle = n_priority_angle_60degreesdn;
						priority_angle_angle = priority_angle_60degreesdn_angle;
						priority_angle_priority = priority_angle_60degreesdn_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESDN) {
						n_priority_angle = n_priority_angle_67degreesdn;
						priority_angle_angle = priority_angle_67degreesdn_angle;
						priority_angle_priority = priority_angle_67degreesdn_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESDN) {
						n_priority_angle = n_priority_angle_75degreesdn;
						priority_angle_angle = priority_angle_75degreesdn_angle;
						priority_angle_priority = priority_angle_75degreesdn_priority;
					}
					else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESDN) {
						n_priority_angle = n_priority_angle_85degreesdn;
						priority_angle_angle = priority_angle_85degreesdn_angle;
						priority_angle_priority = priority_angle_85degreesdn_priority;
					}
					if ((priority_mode & MBMOSAIC_PRIORITY_ANGLE) == 0) {
						priority_mode = static_cast<priority_t>(
							static_cast<int>(priority_mode) +
							static_cast<int>(MBMOSAIC_PRIORITY_ANGLE));
					}
				}
				else if (strcmp("altitude-default", options[option_index].name) == 0) {
					sscanf(optarg, "%lf", &altitude_default);
				}
				else if (strcmp("average", options[option_index].name) == 0) {
					if (strcmp(optarg, "linear") == 0)
						average_linear = true;
					else if (strcmp(optarg, "db") == 0)
						average_linear = false;
					else {
						fprintf(stderr, "\nInvalid argument to --average: %s (db or linear)\n", optarg);
						errflg = true;
					}
				}

				break;

			/* short options (deprecated) */
			case 'A':
			case 'a':
			{
				int tmp;
				sscanf(optarg, "%d", &tmp);
				datatype = (datatype_t)tmp;
				if (optarg[1] == 'f' || optarg[1] == 'F')
					usefiltered = true;
				break;
			}
			case 'B':
			case 'b':
				sscanf(optarg, "%lf", &border);
				break;
			case 'C':
			case 'c':
			{
				const int n = sscanf(optarg, "%d/%d/%lf", &clip, &clipmode, &tension);
				if (n < 1)
					clipmode = MBMOSAIC_INTERP_NONE;
				else if (n == 1 && clip > 0)
					clipmode = MBMOSAIC_INTERP_GAP;
				else if (n == 1)
					clipmode = MBMOSAIC_INTERP_NONE;
				else if (clip > 0 && clipmode < 0)
					clipmode = MBMOSAIC_INTERP_GAP;
				else if (clipmode >= 3)
					clipmode = MBMOSAIC_INTERP_ALL;
				if (n < 3) {
					tension = 0.0;
				}
				break;
			}
			case 'D':
			case 'd':
			{
				const int n = sscanf(optarg, "%d/%d", &xdim, &ydim);
				if (n == 2)
					set_dimensions = true;
				break;
			}
			case 'E':
			case 'e':
			{
				if (optarg[strlen(optarg) - 1] == '!') {
					spacing_priority = true;
					optarg[strlen(optarg) - 1] = '\0';
				}
				if (mbmosaic_read_spacing(optarg, &dx_set, &dy_set, units, sizeof(units))) {
					set_spacing = true;
				}
				else {
					fprintf(stdout, "Invalid grid spacing option: -E%s\n\n", optarg);
					errflg = true;
				}
				break;
			}
			case 'F':
			case 'f':
				sscanf(optarg, "%lf/%d", &priority_range, &weight_priorities);
				grid_mode = MBMOSAIC_AVERAGE;
				break;
      case 'G':
      case 'g':
        if (optarg[0] == '=') {
          gridkind = MBMOSAIC_GMTGRD;
          snprintf(gridkindstring, sizeof(gridkindstring), "%s", optarg);
        }
        else {
          int tmp;
          int nscan = sscanf(optarg, "%d", &tmp);
          // Range check
          if (nscan == 1 && tmp >= 1 && tmp <= 4) {
            gridkind = (grid_type_t)tmp;
            if (gridkind == MBMOSAIC_CDFGRD) {
              gridkind = MBMOSAIC_GMTGRD;
              gridkindstring[0] = '\0';
            }
          } else if (optarg[0] == 'n' || optarg[0] == 'c' || optarg[0] == 'b'
                    || optarg[0] == 'r' || optarg[0] == 's' || optarg[0] == 'a'
                    || optarg[0] == 'e' || optarg[0] == 'g'){
            snprintf(gridkindstring, sizeof(gridkindstring), "=%s", optarg);
            gridkind = MBMOSAIC_GMTGRD;
          } else {
            fprintf(stdout, "Invalid gridkind option: -G%s\n\n", optarg);
            errflg = true;
          }
        }
        break;
			case 'H':
			case 'h':
				help = true;
				break;
			case 'I':
			case 'i':
				snprintf(filelist, sizeof(filelist), "%s", optarg);
				break;
			case 'J':
			case 'j':
				sscanf(optarg, "%1023s", projection_pars);
				projection_pars_f = true;
				break;
			case 'K':
			case 'k':
				if (strcmp(optarg, "linear") == 0)
					average_linear = true;
				else if (strcmp(optarg, "db") == 0)
					average_linear = false;
				else {
					fprintf(stderr, "\nInvalid argument to -K: %s (db or linear)\n", optarg);
					errflg = true;
				}
				break;
			case 'L':
			case 'l':
				sscanf(optarg, "%d", &lonflip);
				break;
			case 'M':
			case 'm':
				more = true;
				break;
			case 'N':
			case 'n':
				use_NaN = true;
				break;
			case 'O':
			case 'o':
				snprintf(fileroot, sizeof(fileroot), "%s", optarg);
				break;
			case 'P':
			case 'p':
				sscanf(optarg, "%d", &pings);
				break;
			case 'R':
			case 'r':
				if (strchr(optarg, '/') == nullptr) {
					sscanf(optarg, "%lf", &boundsfactor);
					if (boundsfactor <= 1.0)
						boundsfactor = 0.0;
				}
				else {
					mb_get_bounds(optarg, gbnd);
					gbndset = true;
				}
				break;
			case 'S':
			case 's':
				sscanf(optarg, "%lf", &speedmin);
				break;
			case 'T':
			case 't':
				snprintf(topogridfile, sizeof(topogridfile), "%s", optarg);
				usetopogrid = true;
				break;
			case 'U':
			case 'u':
			{
				double t1;  // bearing
				double t2;  // factor
				const int n = sscanf(optarg, "%lf/%lf/%d", &t1, &t2, &k_mode);
				if (n == 3 && k_mode == 1) {
					priority_heading = t1;
					priority_heading_factor = t2;
					if ((priority_mode & MBMOSAIC_PRIORITY_HEADING) == 0) {
						priority_mode = static_cast<priority_t>(
							static_cast<int>(priority_mode) +
							static_cast<int>(MBMOSAIC_PRIORITY_HEADING));

					}
				}
				else if (n >= 2) {
					priority_azimuth = t1;
					priority_azimuth_factor = t2;
					if ((priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) == 0) {
						priority_mode = static_cast<priority_t>(
							static_cast<int>(priority_mode) +
							static_cast<int>(MBMOSAIC_PRIORITY_AZIMUTH));
					}
				}
				else if (n >= 1) {
					priority_azimuth = t1;
					priority_azimuth_factor = 1.0;
					if ((priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) == 0) {
						priority_mode = static_cast<priority_t>(
							static_cast<int>(priority_mode) +
							static_cast<int>(MBMOSAIC_PRIORITY_AZIMUTH));
					}
				}
				break;
			}
			case 'V':
			case 'v':
				verbose++;
				break;
			case 'W':
			case 'w':
				sscanf(optarg, "%lf", &scale);
				break;
			case 'X':
			case 'x':
				sscanf(optarg, "%lf", &extend);
				break;
			case 'Y':
			case 'y':
			{
				int tmp = MBMOSAIC_PRIORITYTABLE_FILE;
				int n = sscanf(optarg, "%d", &tmp);
        if (n == 1) {
          if (tmp > MBMOSAIC_PRIORITYTABLE_FILE && tmp <= MBMOSAIC_PRIORITYTABLE_85DEGREESDN)
				      priority_source = (priority_table_t)tmp;
          else {
            fprintf(outfp, "\nInvalid argument to -Ypriority_source option: %s\n", optarg);
            errflg = true;
          }
        }
				if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE) {
					snprintf(pfile, sizeof(pfile), "%s", optarg);
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESUP) {
					n_priority_angle = n_priority_angle_60degreesup;
					priority_angle_angle = priority_angle_60degreesup_angle;
					priority_angle_priority = priority_angle_60degreesup_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESUP) {
					n_priority_angle = n_priority_angle_67degreesup;
					priority_angle_angle = priority_angle_67degreesup_angle;
					priority_angle_priority = priority_angle_67degreesup_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESUP) {
					n_priority_angle = n_priority_angle_75degreesup;
					priority_angle_angle = priority_angle_75degreesup_angle;
					priority_angle_priority = priority_angle_75degreesup_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESUP) {
					n_priority_angle = n_priority_angle_85degreesup;
					priority_angle_angle = priority_angle_85degreesup_angle;
					priority_angle_priority = priority_angle_85degreesup_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESDN) {
					n_priority_angle = n_priority_angle_60degreesdn;
					priority_angle_angle = priority_angle_60degreesdn_angle;
					priority_angle_priority = priority_angle_60degreesdn_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESDN) {
					n_priority_angle = n_priority_angle_67degreesdn;
					priority_angle_angle = priority_angle_67degreesdn_angle;
					priority_angle_priority = priority_angle_67degreesdn_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESDN) {
					n_priority_angle = n_priority_angle_75degreesdn;
					priority_angle_angle = priority_angle_75degreesdn_angle;
					priority_angle_priority = priority_angle_75degreesdn_priority;
				}
				else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESDN) {
					n_priority_angle = n_priority_angle_85degreesdn;
					priority_angle_angle = priority_angle_85degreesdn_angle;
					priority_angle_priority = priority_angle_85degreesdn_priority;
				}
				if ((priority_mode & MBMOSAIC_PRIORITY_ANGLE) == 0) {
					priority_mode = static_cast<priority_t>(
						static_cast<int>(priority_mode) +
						static_cast<int>(MBMOSAIC_PRIORITY_ANGLE));
				}
				break;
			}
			case 'Z':
			case 'z':
				sscanf(optarg, "%lf", &altitude_default);
				break;
			case '?':
				errflg = true;
			}
		}

		if (verbose >= 2)
			outfp = stderr;
		else
			outfp = stdout;

		if (errflg) {
			fprintf(outfp, "usage: %s\n", usage_message);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_BAD_USAGE);
		}

		if (verbose == 1 || help) {
			fprintf(outfp, "\nProgram %s\n", program_name);
			fprintf(outfp, "MB-system Version %s\n", MB_VERSION);
		}

		if (verbose >= 2) {
			fprintf(outfp, "\ndbg2  Program <%s>\n", program_name);
			fprintf(outfp, "dbg2  MB-system Version %s\n", MB_VERSION);
			fprintf(outfp, "dbg2  Control Parameters:\n");
			fprintf(outfp, "dbg2       verbose:              %d\n", verbose);
			fprintf(outfp, "dbg2       help:                 %d\n", help);
			fprintf(outfp, "dbg2       pings:                %d\n", pings);
			fprintf(outfp, "dbg2       lonflip:              %d\n", lonflip);
			fprintf(outfp, "dbg2       btime_i[0]:           %d\n", btime_i[0]);
			fprintf(outfp, "dbg2       btime_i[1]:           %d\n", btime_i[1]);
			fprintf(outfp, "dbg2       btime_i[2]:           %d\n", btime_i[2]);
			fprintf(outfp, "dbg2       btime_i[3]:           %d\n", btime_i[3]);
			fprintf(outfp, "dbg2       btime_i[4]:           %d\n", btime_i[4]);
			fprintf(outfp, "dbg2       btime_i[5]:           %d\n", btime_i[5]);
			fprintf(outfp, "dbg2       btime_i[6]:           %d\n", btime_i[6]);
			fprintf(outfp, "dbg2       etime_i[0]:           %d\n", etime_i[0]);
			fprintf(outfp, "dbg2       etime_i[1]:           %d\n", etime_i[1]);
			fprintf(outfp, "dbg2       etime_i[2]:           %d\n", etime_i[2]);
			fprintf(outfp, "dbg2       etime_i[3]:           %d\n", etime_i[3]);
			fprintf(outfp, "dbg2       etime_i[4]:           %d\n", etime_i[4]);
			fprintf(outfp, "dbg2       etime_i[5]:           %d\n", etime_i[5]);
			fprintf(outfp, "dbg2       etime_i[6]:           %d\n", etime_i[6]);
			fprintf(outfp, "dbg2       speedmin:             %f\n", speedmin);
			fprintf(outfp, "dbg2       timegap:              %f\n", timegap);
			fprintf(outfp, "dbg2       output file root:     %s\n", fileroot);
			fprintf(outfp, "dbg2       grid x dimension:     %d\n", xdim);
			fprintf(outfp, "dbg2       grid y dimension:     %d\n", ydim);
			fprintf(outfp, "dbg2       grid bounds[0]:       %f\n", gbnd[0]);
			fprintf(outfp, "dbg2       grid bounds[1]:       %f\n", gbnd[1]);
			fprintf(outfp, "dbg2       grid bounds[2]:       %f\n", gbnd[2]);
			fprintf(outfp, "dbg2       grid bounds[3]:       %f\n", gbnd[3]);
			fprintf(outfp, "dbg2       boundsfactor:         %f\n", boundsfactor);
			fprintf(outfp, "dbg2       clipmode:             %d\n", clipmode);
			fprintf(outfp, "dbg2       clip:                 %d\n", clip);
			fprintf(outfp, "dbg2       tension:              %f\n", tension);
			fprintf(outfp, "dbg2       more:                 %d\n", more);
			fprintf(outfp, "dbg2       use_NaN:              %d\n", use_NaN);
			fprintf(outfp, "dbg2       data type:            %d\n", datatype);
			fprintf(outfp, "dbg2       usefiltered:          %d\n", usefiltered);
			fprintf(outfp, "dbg2       grid format:          %d\n", gridkind);
			if (gridkind == MBMOSAIC_GMTGRD)
				fprintf(outfp, "dbg2       gmt grid format id:   %s\n", gridkindstring);
			fprintf(outfp, "dbg2       scale:                %f\n", scale);
			fprintf(outfp, "dbg2       average_linear:       %d\n", average_linear);
			fprintf(outfp, "dbg2       border:               %f\n", border);
			fprintf(outfp, "dbg2       extend:               %f\n", extend);
			fprintf(outfp, "dbg2       tension:              %f\n", tension);
			fprintf(outfp, "dbg2       grid_mode:            %d\n", grid_mode);
			fprintf(outfp, "dbg2       priority_mode:        %d\n", priority_mode);
			fprintf(outfp, "dbg2       priority_range:       %f\n", priority_range);
			fprintf(outfp, "dbg2       weight_priorities:    %d\n", weight_priorities);
			fprintf(outfp, "dbg2       priority_source:      %d\n", priority_source);
			fprintf(outfp, "dbg2       pfile:                %s\n", pfile);
			fprintf(outfp, "dbg2       priority_azimuth:     %f\n", priority_azimuth);
			fprintf(outfp, "dbg2       priority_azimuth_fac: %f\n", priority_azimuth_factor);
			fprintf(outfp, "dbg2       altitude_default:     %f\n", altitude_default);
			fprintf(outfp, "dbg2       projection_pars:      %s\n", projection_pars);
			fprintf(outfp, "dbg2       proj flag 1:          %d\n", projection_pars_f);
			fprintf(stderr, "dbg2      usetopogrid:          %d\n", usetopogrid);
			fprintf(stderr, "dbg2      topogridfile:         %s\n", topogridfile);
		}

		if (help) {
			fprintf(outfp, "\n%s\n", help_message);
			fprintf(outfp, "\nusage: %s\n", usage_message);
			exit(MB_ERROR_NO_ERROR);
		}
	}

	int error = MB_ERROR_NO_ERROR;
	int memclear_error = MB_ERROR_NO_ERROR;

	/* if bounds not set get bounds of input data */
	const bool bounds_from_data = !gbndset;
	if (!gbndset) {
		int formatread = -1;
		int formatmakeinf = formatread;
		struct mb_info_struct mb_info;
		mb_make_info_datalist(verbose, false, filelist, &formatmakeinf, &error);
		status = mb_get_info_datalist(verbose, filelist, &formatread, &mb_info, lonflip, &error);

		gbnd[0] = mb_info.lon_min;
		gbnd[1] = mb_info.lon_max;
		gbnd[2] = mb_info.lat_min;
		gbnd[3] = mb_info.lat_max;
		gbndset = true;

		if (!set_spacing && !set_dimensions) {
			dx_set = 0.02 * mb_info.altitude_max;
			dy_set = 0.02 * mb_info.altitude_max;
			set_spacing = true;
			strcpy(units, "meters");
		}
	}

	/* if requested expand the grid bounds */
	if (boundsfactor > 1.0) {
		const double xx1 = 0.5 * (boundsfactor - 1.0) * (gbnd[1] - gbnd[0]);
		const double yy1 = 0.5 * (boundsfactor - 1.0) * (gbnd[3] - gbnd[2]);
		gbnd[0] -= xx1;
		gbnd[1] += xx1;
		gbnd[2] -= yy1;
		gbnd[3] += yy1;
	}

	/* if bounds not specified then quit */
	if (gbnd[0] >= gbnd[1] || gbnd[2] >= gbnd[3]) {
		fprintf(outfp, "\nGrid bounds not properly specified:\n\t%f %f %f %f\n", gbnd[0], gbnd[1], gbnd[2], gbnd[3]);
		fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_BAD_PARAMETER);
	}

	/* use bathymetry/amplitude beams for types other than sidescan */
	bool use_beams = false;
	if (datatype == MBMOSAIC_DATA_SIDESCAN)
		use_beams = false;
	else
		use_beams = true;

	/* use bathymetry slope for slope and slope corrected grazing angle */
	const bool use_slope = datatype == MBMOSAIC_DATA_GRAZING || datatype == MBMOSAIC_DATA_SLOPE;

	/* more option not available with single best algorithm */
	if (more && grid_mode == MBMOSAIC_SINGLE_BEST)
		more = false;

	/* NaN cannot be used for ASCII grids */
	float NaN;
	if (use_NaN && (gridkind == MBMOSAIC_ASCII || gridkind == MBMOSAIC_ARCASCII))
		use_NaN = false;

	float outclipvalue = NO_DATA_FLAG;
	/* define NaN in case it's needed */
	if (use_NaN) {
		outclipvalue = std::numeric_limits<float>::quiet_NaN();
	}

	double reference_lon;
	double reference_lat;
	mb_path projection_id = "Geographic";
	bool use_projection = false;
	bool use_datum = false; /* output in a geographic datum other than WGS84 */
	double meters_per_unit = 1.0;
	char projection_units[MB_NAME_LENGTH] = "meters";
	void *pjptr = nullptr;
	double obnd[4];
	double mtodeglon = 0.0;
	double mtodeglat = 0.0;
	double deglontokm;
	double deglattokm;

	/* read the units of the grid spacing */
	if (set_spacing)
		mbmosaic_spacing_units(outfp, units, sizeof(units), &dx_set, &dy_set);

	/* a geographic coordinate system given with -J: the grid is in longitude and
		 latitude as without -J, in the datum of that system if it is not WGS84 */
	if (projection_pars_f && strlen(projection_pars) > 3 && strncmp(projection_pars, "UTM", 3) != 0
			&& strncmp(projection_pars, "LTM", 3) != 0 && strncmp(projection_pars, "ltm", 3) != 0) {
		if (mb_proj_units(verbose, projection_pars, &meters_per_unit, projection_units, &error) == MB_SUCCESS
				&& meters_per_unit <= 0.0) {
			projection_pars_f = false;
			mb_path datum_id = "";
			const int datum_status = mb_proj_datum_init(verbose, projection_pars, &pjptr, datum_id, &error);
			mbmosaic_missing_files(outfp, verbose, projection_pars, pjptr, gbnd);
			if (datum_status != MB_SUCCESS) {
				fprintf(outfp, "\nNo transformation from WGS84 to the geographic coordinate system %s is available\n", projection_pars);
				fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
				mb_memory_clear(verbose, &memclear_error);
				exit(MB_ERROR_BAD_PARAMETER);
			}
			use_datum = pjptr != nullptr;
			if (use_datum) {
				snprintf(projection_id, sizeof(projection_id), "%s", datum_id);

				/* bounds taken from the data are in WGS84, those of -R in the output datum */
				if (bounds_from_data && mb_proj_datum_bounds(verbose, pjptr, true, gbnd, &error) != MB_SUCCESS) {
					fprintf(outfp, "\nThe data are not inside the area of use of the geographic coordinate system %s\n", projection_id);
					fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
					mb_memory_clear(verbose, &memclear_error);
					exit(MB_ERROR_BAD_PARAMETER);
				}
			}
			else
				meters_per_unit = 1.0;
		}
		error = MB_ERROR_NO_ERROR;
	}

	/* deal with projected gridding */
	if (projection_pars_f) {
		/* check for UTM with undefined zone */
		if (strcmp(projection_pars, "UTM") == 0 || strcmp(projection_pars, "U") == 0 || strcmp(projection_pars, "utm") == 0 ||
		    strcmp(projection_pars, "u") == 0) {
			double reference_lon = 0.5 * (gbnd[0] + gbnd[1]);
			if (reference_lon < 180.0)
				reference_lon += 360.0;
			if (reference_lon >= 180.0)
				reference_lon -= 360.0;
			const int utm_zone = (int)(((reference_lon + 183.0) / 6.0) + 0.5);
			reference_lat = 0.5 * (gbnd[2] + gbnd[3]);
			if (reference_lat >= 0.0)
				snprintf(projection_id, sizeof(projection_id), "UTM%2.2dN", utm_zone);
			else
				snprintf(projection_id, sizeof(projection_id), "UTM%2.2dS", utm_zone);
		}
		else if (strncmp(projection_pars, "LTM", 3) == 0 || strncmp(projection_pars, "ltm", 3) == 0 
					|| strcmp(projection_pars, "L") == 0 || strcmp(projection_pars, "l") == 0) {
		  double reference_lon;
		  double reference_lat;
		  if (sscanf(projection_pars, "LTM%lf/%lf", &reference_lon, &reference_lat) == 2
				|| sscanf(projection_pars, "ltm%lf/%lf", &reference_lon, &reference_lat) == 2) {
			snprintf(projection_id, sizeof(projection_id), "LTM%s", &projection_pars[3]);
		  }
		  else {
			reference_lon = 0.5 * (gbnd[0] + gbnd[1]);
			reference_lat = 0.5 * (gbnd[2] + gbnd[3]);
			snprintf(projection_id, sizeof(projection_id), "LTM%.5f/%.5f", reference_lon, reference_lat);
		  }
		}
		else
			strcpy(projection_id, projection_pars);

		/* set projection flag */
		use_projection = true;
		const int proj_status = mb_proj_init(verbose, projection_id, &(pjptr), &error);

		/* if projection not successfully initialized then quit */
		if (proj_status != MB_SUCCESS) {
			fprintf(outfp, "\nOutput projection %s not found in database\n", projection_id);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			error = MB_ERROR_BAD_PARAMETER;
			mb_memory_clear(verbose, &memclear_error);
			exit(error);
		}

		/* get the units of the projection: all calculations are done with eastings
		   and northings in meters, and the output grids are in the units of the
		   projection */
		if (mb_proj_units(verbose, projection_id, &meters_per_unit, projection_units, &error) != MB_SUCCESS) {
			fprintf(outfp, "\nOutput projection %s is not a projected coordinate system with units of length\n", projection_id);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_BAD_PARAMETER);
		}

		/* translate lon lat bounds from UTM if required */
		if (gbnd[0] < -360.0 || gbnd[0] > 360.0 || gbnd[1] < -360.0 || gbnd[1] > 360.0 || gbnd[2] < -90.0 || gbnd[2] > 90.0 ||
		    gbnd[3] < -90.0 || gbnd[3] > 90.0) {
			/* bounds given as eastings and northings are in the units of the projection */
			for (int i = 0; i < 4; i++)
				gbnd[i] *= meters_per_unit;

			/* first point */
			double xx = gbnd[0];
			double yy = gbnd[2];
			double xlon;
			double ylat;
			mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
			mb_apply_lonflip(verbose, lonflip, &xlon);
			obnd[0] = xlon;
			obnd[1] = xlon;
			obnd[2] = ylat;
			obnd[3] = ylat;

			/* second point */
			xx = gbnd[1];
			yy = gbnd[2];
			mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
			mb_apply_lonflip(verbose, lonflip, &xlon);
			obnd[0] = std::min(obnd[0], xlon);
			obnd[1] = std::max(obnd[1], xlon);
			obnd[2] = std::min(obnd[2], ylat);
			obnd[3] = std::max(obnd[3], ylat);

			/* third point */
			xx = gbnd[0];
			yy = gbnd[3];
			mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
			mb_apply_lonflip(verbose, lonflip, &xlon);
			obnd[0] = std::min(obnd[0], xlon);
			obnd[1] = std::max(obnd[1], xlon);
			obnd[2] = std::min(obnd[2], ylat);
			obnd[3] = std::max(obnd[3], ylat);

			/* fourth point */
			xx = gbnd[1];
			yy = gbnd[3];
			mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
			mb_apply_lonflip(verbose, lonflip, &xlon);
			obnd[0] = std::min(obnd[0], xlon);
			obnd[1] = std::max(obnd[1], xlon);
			obnd[2] = std::min(obnd[2], ylat);
			obnd[3] = std::max(obnd[3], ylat);
		}

		/* else translate bounds to UTM */
		else {
			/* copy gbnd to obnd */
			obnd[0] = gbnd[0];
			obnd[1] = gbnd[1];
			obnd[2] = gbnd[2];
			obnd[3] = gbnd[3];

			/* first point */
			double xlon = obnd[0];
			double ylat = obnd[2];
			double xx;
			double yy;
			mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, xlon, ylat, &xx, &yy, &error);
			gbnd[0] = xx;
			gbnd[1] = xx;
			gbnd[2] = yy;
			gbnd[3] = yy;

			/* second point */
			xlon = obnd[1];
			ylat = obnd[2];
			mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, xlon, ylat, &xx, &yy, &error);
			gbnd[0] = std::min(gbnd[0], xx);
			gbnd[1] = std::max(gbnd[1], xx);
			gbnd[2] = std::min(gbnd[2], yy);
			gbnd[3] = std::max(gbnd[3], yy);

			/* third point */
			xlon = obnd[0];
			ylat = obnd[3];
			mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, xlon, ylat, &xx, &yy, &error);
			gbnd[0] = std::min(gbnd[0], xx);
			gbnd[1] = std::max(gbnd[1], xx);
			gbnd[2] = std::min(gbnd[2], yy);
			gbnd[3] = std::max(gbnd[3], yy);

			/* fourth point */
			xlon = obnd[1];
			ylat = obnd[3];
			mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, xlon, ylat, &xx, &yy, &error);
			gbnd[0] = std::min(gbnd[0], xx);
			gbnd[1] = std::max(gbnd[1], xx);
			gbnd[2] = std::min(gbnd[2], yy);
			gbnd[3] = std::max(gbnd[3], yy);
		}

		mbmosaic_missing_files(outfp, verbose, projection_id, pjptr, obnd);

		/* calculate grid properties: projected coordinates are used in meters, so the
		   spacing is converted to meters, angles with the lengths of a degree of
		   longitude and of latitude at the central latitude of the grid */
		if (set_spacing) {
			if (strcmp(units, "km") == 0) {
				dx_set = 1000.0 * dx_set;
				dy_set = 1000.0 * dy_set;
			}
			else if (strcmp(units, "feet") == 0) {
				/* the foot of a projection in feet (e.g. the US survey foot), or
				   else the international foot */
				const double foot = meters_per_unit > 0.304 && meters_per_unit < 0.306 ? meters_per_unit : 0.3048;
				dx_set = foot * dx_set;
				dy_set = foot * dy_set;
			}
			else if (strcmp(units, "meters") != 0) {
				double mtodeglon_center;
				double mtodeglat_center;
				mb_coor_scale(verbose, 0.5 * (obnd[2] + obnd[3]), &mtodeglon_center, &mtodeglat_center);
				if (strcmp(units, "arcmin") == 0) {
					dx_set = dx_set / 60.0;
					dy_set = dy_set / 60.0;
				}
				else if (strcmp(units, "arcsec") == 0) {
					dx_set = dx_set / 3600.0;
					dy_set = dy_set / 3600.0;
				}
				dx_set = dx_set / mtodeglon_center;
				dy_set = dy_set / mtodeglat_center;
			}
			strcpy(units, "meters");
			xdim = lrint((gbnd[1] - gbnd[0]) / dx_set + 1);
			if (dy_set <= 0.0)
				dy_set = dx_set;
			ydim = lrint((gbnd[3] - gbnd[2]) / dy_set + 1);
			if (spacing_priority) {
				gbnd[1] = gbnd[0] + dx_set * (xdim - 1);
				gbnd[3] = gbnd[2] + dy_set * (ydim - 1);
			}
		}

		fprintf(stderr, " Projected coordinates on: proj_status:%d  projection:%s\n", proj_status, projection_id);
		fprintf(stderr, " Lon Lat Bounds: %f %f %f %f\n", obnd[0], obnd[1], obnd[2], obnd[3]);
		fprintf(stderr, " XY Bounds: %f %f %f %f\n", gbnd[0], gbnd[1], gbnd[2], gbnd[3]);
	}

	/* deal with no projection */
	else {

		/* calculate grid properties */
		mb_coor_scale(verbose, 0.5 * (gbnd[2] + gbnd[3]), &mtodeglon, &mtodeglat);
		deglontokm = 0.001 / mtodeglon;
		deglattokm = 0.001 / mtodeglat;
		if (set_spacing && (units[0] == 'M' || units[0] == 'm')) {
			xdim = lrint((gbnd[1] - gbnd[0]) / (mtodeglon * dx_set) + 1);
			if (dy_set <= 0.0)
				dy_set = mtodeglon * dx_set / mtodeglat;
			ydim = lrint((gbnd[3] - gbnd[2]) / (mtodeglat * dy_set) + 1);
			if (spacing_priority) {
				gbnd[1] = gbnd[0] + mtodeglon * dx_set * (xdim - 1);
				gbnd[3] = gbnd[2] + mtodeglat * dy_set * (ydim - 1);
			}
			strcpy(units, "meters");
		}
		else if (set_spacing && (units[0] == 'K' || units[0] == 'k')) {
			xdim = lrint((gbnd[1] - gbnd[0]) * deglontokm / dx_set + 1);
			if (dy_set <= 0.0)
				dy_set = deglattokm * dx_set / deglontokm;
			ydim = lrint((gbnd[3] - gbnd[2]) * deglattokm / dy_set + 1);
			if (spacing_priority) {
				gbnd[1] = gbnd[0] + dx_set * (xdim - 1) / deglontokm;
				gbnd[3] = gbnd[2] + dy_set * (ydim - 1) / deglattokm;
			}
			strcpy(units, "km");
		}
		else if (set_spacing && (units[0] == 'F' || units[0] == 'f')) {
			xdim = lrint((gbnd[1] - gbnd[0]) / (mtodeglon * 0.3048 * dx_set) + 1);
			if (dy_set <= 0.0)
				dy_set = mtodeglon * dx_set / mtodeglat;
			ydim = lrint((gbnd[3] - gbnd[2]) / (mtodeglat * 0.3048 * dy_set) + 1);
			if (spacing_priority) {
				gbnd[1] = gbnd[0] + mtodeglon * 0.3048 * dx_set * (xdim - 1);
				gbnd[3] = gbnd[2] + mtodeglat * 0.3048 * dy_set * (ydim - 1);
			}
			strcpy(units, "feet");
		}
		else if (set_spacing) {
			if (strncmp(units, "arcmin", 6) == 0) {
				dx_set = dx_set / 60.0;
				dy_set = dy_set / 60.0;
				strcpy(units, "degrees");
			}
			else if (strncmp(units, "arcsec", 6) == 0) {
				dx_set = dx_set / 3600.0;
				dy_set = dy_set / 3600.0;
				strcpy(units, "degrees");
			}
			else
				strcpy(units, "degrees");
			xdim = lrint((gbnd[1] - gbnd[0]) / dx_set + 1);
			if (dy_set <= 0.0)
				dy_set = dx_set;
			ydim = lrint((gbnd[3] - gbnd[2]) / dy_set + 1);
			if (spacing_priority) {
				gbnd[1] = gbnd[0] + dx_set * (xdim - 1);
				gbnd[3] = gbnd[2] + dy_set * (ydim - 1);
			}
		}
	}

	/* calculate other grid properties */
	double dx = (gbnd[1] - gbnd[0]) / (xdim - 1);
	double dy = (gbnd[3] - gbnd[2]) / (ydim - 1);
	const double gaussian_factor = 4.0 / (scale * scale * dx * dy);
	int offx = 0;
	int offy = 0;
	if (extend > 0.0) {
		offx = (int)(extend * xdim);
		offy = (int)(extend * ydim);
	}
	int gxdim = xdim + 2 * offx;
	int gydim = ydim + 2 * offy;
	const double wbnd[4] = {
		gbnd[0] - offx * dx,
		gbnd[1] + offx * dx,
		gbnd[2] - offy * dy,
		gbnd[3] + offy * dy,
	};

	/* check the grid dimensions: at least two cells in each direction, and no more
	   cells in the working grid than an int index can address */
	if (xdim < 2 || ydim < 2 || (double)gxdim * (double)gydim > (double)std::numeric_limits<int>::max()) {
		fprintf(outfp, "\nGrid dimensions not usable: %d x %d (working grid %d x %d)\n", xdim, ydim, gxdim, gydim);
		fprintf(outfp, "A grid needs at least 2 x 2 cells and at most %d cells\n", std::numeric_limits<int>::max());
		if (set_spacing)
			fprintf(outfp, "Grid spacing: %g/%g %s (-E values without units are in meters)\n", dx_set, dy_set, units);
		fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_BAD_PARAMETER);
	}

	/* get data input bounds in lon lat */
	if (!use_projection) {
		bounds[0] = wbnd[0];
		bounds[1] = wbnd[1];
		bounds[2] = wbnd[2];
		bounds[3] = wbnd[3];
			/* the data are selected in WGS84 */
		if (use_datum && mb_proj_datum_bounds(verbose, pjptr, false, bounds, &error) != MB_SUCCESS) {
			fprintf(outfp, "\nThe grid is not inside the area of use of the geographic coordinate system %s\n", projection_id);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_BAD_PARAMETER);
		}
	}
	/* get min max of lon lat for data input from projected bounds */
	else {
		/* do first point */
		double xx = wbnd[0] - (wbnd[1] - wbnd[0]);
		double yy = wbnd[2] - (wbnd[3] - wbnd[2]);
		double xlon;
		double ylat;
		mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
		mb_apply_lonflip(verbose, lonflip, &xlon);
		bounds[0] = xlon;
		bounds[1] = xlon;
		bounds[2] = ylat;
		bounds[3] = ylat;

		/* do second point */
		xx = wbnd[0] + (wbnd[1] - wbnd[0]);
		yy = wbnd[2] - (wbnd[3] - wbnd[2]);
		mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
		mb_apply_lonflip(verbose, lonflip, &xlon);
		bounds[0] = std::min(bounds[0], xlon);
		bounds[1] = std::max(bounds[1], xlon);
		bounds[2] = std::min(bounds[2], ylat);
		bounds[3] = std::max(bounds[3], ylat);

		/* do third point */
		xx = wbnd[0] - (wbnd[1] - wbnd[0]);
		yy = wbnd[2] + (wbnd[3] - wbnd[2]);
		mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
		mb_apply_lonflip(verbose, lonflip, &xlon);
		bounds[0] = std::min(bounds[0], xlon);
		bounds[1] = std::max(bounds[1], xlon);
		bounds[2] = std::min(bounds[2], ylat);
		bounds[3] = std::max(bounds[3], ylat);

		/* do fourth point */
		xx = wbnd[0] + (wbnd[1] - wbnd[0]);
		yy = wbnd[2] + (wbnd[3] - wbnd[2]);
		mbmosaic_proj_inverse(verbose, pjptr, meters_per_unit, xx, yy, &xlon, &ylat, &error);
		mb_apply_lonflip(verbose, lonflip, &xlon);
		bounds[0] = std::min(bounds[0], xlon);
		bounds[1] = std::max(bounds[1], xlon);
		bounds[2] = std::min(bounds[2], ylat);
		bounds[3] = std::max(bounds[3], ylat);
	}

	/* extend the bounds slightly to be sure no data gets missed */
	double xx = std::min(0.05 * (bounds[1] - bounds[0]), 0.1);
	double yy = std::min(0.05 * (bounds[3] - bounds[2]), 0.1);
	bounds[0] = bounds[0] - xx;
	bounds[1] = bounds[1] + xx;
	bounds[2] = bounds[2] - yy;
	bounds[3] = bounds[3] + yy;

	/* figure out lonflip for data bounds */
	if (bounds[0] < -180.0)
		lonflip = -1;
	else if (bounds[1] > 180.0)
		lonflip = 1;
	else if (lonflip == -1 && bounds[1] > 0.0)
		lonflip = 0;
	else if (lonflip == 1 && bounds[0] < 0.0)
		lonflip = 0;

	/* check interpolation parameters */
	if ((clipmode == MBMOSAIC_INTERP_GAP || clipmode == MBMOSAIC_INTERP_NEAR) && clip > xdim && clip > ydim)
		clipmode = MBMOSAIC_INTERP_ALL;
	if (clipmode == MBMOSAIC_INTERP_ALL)
		clip = std::max(xdim, ydim);

	/* set origin used to reduce data value size before conversion from
	 * double to float when calling the interpolation routines */
	const double bdata_origin_x = 0.5 * (wbnd[0] + wbnd[1]);
	const double bdata_origin_y = 0.5 * (wbnd[2] + wbnd[3]);

	/* if specified get static angle priorities */
	if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE && (priority_mode & MBMOSAIC_PRIORITY_ANGLE)) {
		/* count priorities */
		FILE *fp = fopen(pfile, "r");
		if (fp == nullptr) {
			error = MB_ERROR_OPEN_FAIL;
			fprintf(stderr, "\nUnable to Open Angle Weights File <%s> for reading\n", pfile);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_OPEN_FAIL);
		}
		n_priority_angle = 0;
		mb_path buffer = "";
		while ((/* result = */ fgets(buffer, MB_PATH_MAXLINE, fp)) == buffer) {
			if (buffer[0] != '#') {
				n_priority_angle++;
			}
		}
		fclose(fp);

		/* allocate memory */
		if (error == MB_ERROR_NO_ERROR)
			status = mb_mallocd(verbose, __FILE__, __LINE__, n_priority_angle * sizeof(double), (void **)&priority_angle_angle,
			                    &error);
		if (error == MB_ERROR_NO_ERROR)
			status = mb_mallocd(verbose, __FILE__, __LINE__, n_priority_angle * sizeof(double), (void **)&priority_angle_priority,
			                    &error);
		if (error != MB_ERROR_NO_ERROR) {
			char *message = nullptr;
			mb_error(verbose, error, &message);
			fprintf(stderr, "\nMBIO Error allocating data arrays:\n%s\n", message);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(error);
		}

		/* read in angle priorities */
		fp = fopen(pfile, "r");
		if (fp == nullptr) {
			error = MB_ERROR_OPEN_FAIL;
			fprintf(stderr, "\nUnable to Open Angle Weights File <%s> for reading\n", pfile);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_OPEN_FAIL);
		}
		n_priority_angle = 0;
		while ((/* result = */ fgets(buffer, MB_PATH_MAXLINE, fp)) == buffer) {
			if (buffer[0] != '#') {
				int n = sscanf(buffer, "%lf %lf", &priority_angle_angle[n_priority_angle], &priority_angle_priority[n_priority_angle]);
        if (n == 2)
				  n_priority_angle++;
			}
		}
		fclose(fp);
	}

	void *topogrid_ptr = nullptr;

	/* read topography grid if 3D bottom correction specified */
	if (usetopogrid) {
		status = mb_topogrid_init(verbose, topogridfile, &lonflip, &topogrid_ptr, &error);
		if (error != MB_ERROR_NO_ERROR) {
			char *message = nullptr;
			mb_error(verbose, error, &message);
			fprintf(stderr, "\nMBIO Error loading topography grid: %s\n%s\n", topogridfile, message);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(error);
		}
	}

	/* output info */
	if (verbose >= 0) {
		fprintf(outfp, "\nMBMOSAIC Parameters:\n");
		fprintf(outfp, "List of input files: %s\n", filelist);
		fprintf(outfp, "Output fileroot:     %s\n", fileroot);
		fprintf(outfp, "Input Data Type:     ");
		if (datatype == MBMOSAIC_DATA_AMPLITUDE && !usefiltered)
			fprintf(outfp, "Amplitude (unfiltered)\n");
		else if (datatype == MBMOSAIC_DATA_AMPLITUDE && usefiltered)
			fprintf(outfp, "Amplitude (filtered)\n");
		else if (datatype == MBMOSAIC_DATA_SIDESCAN && !usefiltered)
			fprintf(outfp, "Sidescan (unfiltered)\n");
		else if (datatype == MBMOSAIC_DATA_SIDESCAN && usefiltered)
			fprintf(outfp, "Sidescan (filtered)\n");
		else if (datatype == MBMOSAIC_DATA_FLAT_GRAZING)
			fprintf(outfp, "Flat bottom grazing angle\n");
		else if (datatype == MBMOSAIC_DATA_GRAZING)
			fprintf(outfp, "Grazing angle\n");
		else if (datatype == MBMOSAIC_DATA_SLOPE)
			fprintf(outfp, "Bottom slope\n");
		else
			fprintf(outfp, "Unknown?\n");
		fprintf(outfp, "Grid projection: %s\n", projection_id);
		if (use_projection) {
			fprintf(outfp, "Projection ID: %s\n", projection_id);
			if (meters_per_unit != 1.0)
				fprintf(outfp, "Projection units: %s (%.12g m)\n", projection_units, meters_per_unit);
		}
		fprintf(outfp, "Grid dimensions: %d %d\n", xdim, ydim);
		fprintf(outfp, "Grid bounds:\n");
		if (use_projection) {
			fprintf(outfp, "  Eastings:  %9.4f %9.4f\n", gbnd[0] / meters_per_unit, gbnd[1] / meters_per_unit);
			fprintf(outfp, "  Northings: %9.4f %9.4f\n", gbnd[2] / meters_per_unit, gbnd[3] / meters_per_unit);
			fprintf(outfp, "  Longitude: %9.4f %9.4f\n", obnd[0], obnd[1]);
			fprintf(outfp, "  Latitude:  %9.4f %9.4f\n", obnd[2], obnd[3]);
		}
		else {
			fprintf(outfp, "  Longitude: %9.4f %9.4f\n", gbnd[0], gbnd[1]);
			fprintf(outfp, "  Latitude:  %9.4f %9.4f\n", gbnd[2], gbnd[3]);
		}
		if (boundsfactor > 1.0)
			fprintf(outfp, "  Grid bounds correspond to %f times actual data coverage\n", boundsfactor);
		fprintf(outfp, "Working grid dimensions: %d %d\n", gxdim, gydim);
		if (use_projection) {
			fprintf(outfp, "Working Grid bounds:\n");
			fprintf(outfp, "  Eastings:  %9.4f %9.4f\n", wbnd[0] / meters_per_unit, wbnd[1] / meters_per_unit);
			fprintf(outfp, "  Northings: %9.4f %9.4f\n", wbnd[2] / meters_per_unit, wbnd[3] / meters_per_unit);
			fprintf(outfp, "Easting interval:  %f meters\n", dx);
			fprintf(outfp, "Northing interval: %f meters\n", dy);
			if (meters_per_unit != 1.0) {
				fprintf(outfp, "Output Easting interval:  %f %s\n", dx / meters_per_unit, projection_units);
				fprintf(outfp, "Output Northing interval: %f %s\n", dy / meters_per_unit, projection_units);
			}
			if (set_spacing) {
				fprintf(outfp, "Specified Easting interval:  %f %s\n", dx_set, units);
				fprintf(outfp, "Specified Northing interval: %f %s\n", dy_set, units);
			}
		}
		else {
			fprintf(outfp, "Working Grid bounds:\n");
			fprintf(outfp, "  Longitude: %9.4f %9.4f\n", wbnd[0], wbnd[1]);
			fprintf(outfp, "  Latitude:  %9.4f %9.4f\n", wbnd[2], wbnd[3]);
			fprintf(outfp, "Longitude interval: %f degrees or %f m\n", dx, 1000 * dx * deglontokm);
			fprintf(outfp, "Latitude interval:  %f degrees or %f m\n", dy, 1000 * dy * deglattokm);
			if (set_spacing) {
				fprintf(outfp, "Specified Longitude interval: %f %s\n", dx_set, units);
				fprintf(outfp, "Specified Latitude interval:  %f %s\n", dy_set, units);
			}
		}
		fprintf(outfp, "Input data bounds:\n");
		fprintf(outfp, "  Longitude: %9.4f %9.4f\n", bounds[0], bounds[1]);
		fprintf(outfp, "  Latitude:  %9.4f %9.4f\n", bounds[2], bounds[3]);
		fprintf(outfp, "Mosaicing algorithm:  \n");
		if (grid_mode == MBMOSAIC_SINGLE_BEST)
			fprintf(outfp, "  Single highest weighted pixel\n");
		else if (grid_mode == MBMOSAIC_AVERAGE) {
			fprintf(outfp, "  Average of highest weighted pixels\n");
			fprintf(outfp, "  Pixel weighting range: %f\n", priority_range);
			if (average_linear && (datatype == MBMOSAIC_DATA_AMPLITUDE || datatype == MBMOSAIC_DATA_SIDESCAN))
				fprintf(outfp, "  Averaging: mean of the linear intensities 10^(value/10), given in dB\n");
		}
		if (priority_mode == MBMOSAIC_PRIORITY_NONE)
			fprintf(outfp, "  All pixels weighted evenly\n");
		if (priority_mode & MBMOSAIC_PRIORITY_ANGLE) {
			fprintf(outfp, "  Pixels prioritized by flat bottom grazing angle\n");
			if (usetopogrid)
				fprintf(outfp, "  Pixel depths calculated from topography grid: %s\n", topogridfile);
			else
				fprintf(outfp, "  Pixel depths calculated from topoography in the swath file\n");
			if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE)
				fprintf(outfp, "  Pixel prioritization file: %s\n", pfile);
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESUP)
				fprintf(outfp, "  Pixel prioritization model: default 120 degree swath increasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESUP)
				fprintf(outfp, "  Pixel prioritization model: default 134 degree swath increasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESUP)
				fprintf(outfp, "  Pixel prioritization model: default 150 degree swath increasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESUP)
				fprintf(outfp, "  Pixel prioritization model: default 170 degree swath increasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_60DEGREESDN)
				fprintf(outfp, "  Pixel prioritization model: default 120 degree swath decreasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_67DEGREESDN)
				fprintf(outfp, "  Pixel prioritization model: default 134 degree swath decreasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_75DEGREESDN)
				fprintf(outfp, "  Pixel prioritization model: default 150 degree swath decreasing out\n");
			else if (priority_source == MBMOSAIC_PRIORITYTABLE_85DEGREESDN)
				fprintf(outfp, "  Pixel prioritization model: default 170 degree swath decreasing out\n");
			fprintf(outfp, "  Grazing angle priorities:\n");
			for (int i = 0; i < n_priority_angle; i++) {
				fprintf(outfp, "    %3d  %10.3f  %10.3f\n", i, priority_angle_angle[i], priority_angle_priority[i]);
			}
		}
		if (priority_mode & MBMOSAIC_PRIORITY_AZIMUTH) {
			fprintf(outfp, "  Pixels weighted by look azimuth\n");
			fprintf(outfp, "  Preferred look azimuth: %f\n", priority_azimuth);
			fprintf(outfp, "  Look azimuth factor:    %f\n", priority_azimuth_factor);
		}
		if (priority_mode & MBMOSAIC_PRIORITY_HEADING) {
			fprintf(outfp, "  Pixels weighted by platform heading\n");
			fprintf(outfp, "  Preferred heading:      %f\n", priority_heading);
			fprintf(outfp, "  Heading factor:         %f\n", priority_heading_factor);
		}
		fprintf(outfp, "  Gaussian filter 1/e length: %f grid intervals\n", scale);
		if (clipmode == MBMOSAIC_INTERP_NONE)
			fprintf(outfp, "Spline interpolation not applied\n");
		else if (clipmode == MBMOSAIC_INTERP_GAP) {
			fprintf(outfp, "Spline interpolation applied to fill data gaps\n");
			fprintf(outfp, "Spline interpolation clipping dimension: %d\n", clip);
			fprintf(outfp, "Spline tension (range 0.0 to infinity): %f\n", tension);
		}
		else if (clipmode == MBMOSAIC_INTERP_NEAR) {
			fprintf(outfp, "Spline interpolation applied near data\n");
			fprintf(outfp, "Spline interpolation clipping dimension: %d\n", clip);
			fprintf(outfp, "Spline tension (range 0.0 to infinity): %f\n", tension);
		}
		else if (clipmode == MBMOSAIC_INTERP_ALL) {
			fprintf(outfp, "Spline interpolation applied to fill entire grid\n");
			fprintf(outfp, "Spline tension (range 0.0 to infinity): %f\n", tension);
		}
		if (gridkind == MBMOSAIC_ASCII)
			fprintf(outfp, "Grid format %d:  ascii table\n", gridkind);
		else if (gridkind == MBMOSAIC_CDFGRD)
			fprintf(outfp, "Grid format %d:  GMT version 2 grd (netCDF)\n", gridkind);
		else if (gridkind == MBMOSAIC_OLDGRD)
			fprintf(outfp, "Grid format %d:  GMT version 1 grd (binary)\n", gridkind);
		else if (gridkind == MBMOSAIC_ARCASCII)
			fprintf(outfp, "Grid format %d:  Arc/Info ascii table\n", gridkind);
		else if (gridkind == MBMOSAIC_GMTGRD) {
			fprintf(outfp, "Grid format %d:  GMT grid\n", gridkind);
			if (strlen(gridkindstring) > 0)
				fprintf(outfp, "GMT Grid ID:     %s\n", gridkindstring);
		}
		if (use_NaN)
			fprintf(outfp, "NaN values used to flag regions with no data\n");
		else
			fprintf(outfp, "Real value of %f used to flag regions with no data\n", outclipvalue);
		if (more)
			fprintf(outfp, "Data density and sigma grids also created\n");
		fprintf(outfp, "MBIO parameters:\n");
		fprintf(outfp, "  Ping averaging:       %d\n", pings);
		fprintf(outfp, "  Longitude flipping:   %d\n", lonflip);
		fprintf(outfp, "  Speed minimum:      %4.1f km/hr\n", speedmin);
	}
	if (verbose > 0)
		fprintf(outfp, "\n");

	/* allocate memory for arrays */
	double *grid = nullptr;
	status = mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(double), (void **)&grid, &error);
	double *norm = nullptr;
	status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(double), (void **)&norm, &error);
	double *maxpriority = nullptr;
	status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(double), (void **)&maxpriority, &error);
	int *cnt = nullptr;
	status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(int), (void **)&cnt, &error);
	int *num = nullptr;
	if (clip != 0)
		status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(int), (void **)&num, &error);
	double *sigma = nullptr;
	status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(double), (void **)&sigma, &error);
	/* with linear averaging grid holds the weighted sum of the intensities and
	   griddb that of the dB values, from which the standard deviation (in dB) follows */
	const bool linear = average_linear && grid_mode == MBMOSAIC_AVERAGE &&
	                    (datatype == MBMOSAIC_DATA_AMPLITUDE || datatype == MBMOSAIC_DATA_SIDESCAN);
	double *griddb = nullptr;
	if (linear)
		status &= mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(double), (void **)&griddb, &error);
	float *output = nullptr;
	status &= mb_mallocd(verbose, __FILE__, __LINE__, xdim * ydim * sizeof(float), (void **)&output, &error);

	/* if error initializing memory then quit: each successful mb_mallocd() call
	   resets error, so test the combined status of the allocations */
	if (status != MB_SUCCESS) {
		error = MB_ERROR_MEMORY_FAIL;
		char *message = nullptr;
		mb_error(verbose, error, &message);
		fprintf(outfp, "\nMBIO Error allocating data arrays:\n%s\n", message);
		fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
		mb_memory_clear(verbose, &memclear_error);
		exit(MB_ERROR_MEMORY_FAIL);
	}

	/* initialize arrays */
	for (int i = 0; i < gxdim; i++)
		for (int j = 0; j < gydim; j++) {
			int kgrid = i * gydim + j;
			grid[kgrid] = 0.0;
			norm[kgrid] = 0.0;
			cnt[kgrid] = 0;
			sigma[kgrid] = 0.0;
			maxpriority[kgrid] = 0.0;
		}

	/* open datalist file for list of all files that contribute to the grid */
	mb_path dfile = "";
	snprintf(dfile, sizeof(dfile), "%s.mb-1", fileroot);
	FILE *dfp = fopen(dfile, "w");
	if (dfp == nullptr) {
		error = MB_ERROR_OPEN_FAIL;
		fprintf(outfp, "\nUnable to open datalist file: %s\n", dfile);
	}

	mb_path file = "";
	void *mbio_ptr = nullptr;
	double btime_d;
	double etime_d;
	int beams_bath;
	int beams_amp;
	int pixels_ss;
	struct mb_io_struct *mb_io_ptr = nullptr;
	void *store_ptr = nullptr;
	char *beamflag = nullptr;
	double *bath = nullptr;
	double *amp = nullptr;
	double *bathacrosstrack = nullptr;
	double *bathalongtrack = nullptr;
	double *bathlon = nullptr;
	double *bathlat = nullptr;
	double *ss = nullptr;
	double *ssacrosstrack = nullptr;
	double *ssalongtrack = nullptr;
	double *sslon = nullptr;
	double *sslat = nullptr;
	double *gangles = nullptr;
	double *slopes = nullptr;
	double *priorities = nullptr;
	struct footprint *footprints = nullptr;
	void *work1 = nullptr;
	void *work2 = nullptr;
	int kind;
	int time_i[7];
	double time_d;
	double navlon;
	double navlat;
	double speed;
	double heading;
	double distance;
	double altitude;
	double sensordepth;
	char comment[MB_COMMENT_MAXLINE];
	double draft;
	double roll;
	double pitch;
	double heave;
	double headingx = 0.0;
	double headingy = 0.0;
	double beamwidth_xtrack;
	double beamwidth_ltrack;

	/* bottom layout parameters */
	int nangle = MB7K2SS_NUM_ANGLES;
	double angle_min = -MB7K2SS_ANGLE_MAX;
	double angle_max = MB7K2SS_ANGLE_MAX;
	double table_angle[MB7K2SS_NUM_ANGLES];
	double table_xtrack[MB7K2SS_NUM_ANGLES];
	double table_ltrack[MB7K2SS_NUM_ANGLES];
	double table_altitude[MB7K2SS_NUM_ANGLES];
	double table_range[MB7K2SS_NUM_ANGLES];

	bool file_in_bounds = false;

	/* backscatter mosaic information, recorded in the pass that makes the final grid */
	struct mbmosaic_bsinfo bsinfo;
	if (datatype == MBMOSAIC_DATA_AMPLITUDE || datatype == MBMOSAIC_DATA_SIDESCAN) {
		mb_path bsinfofile = "";
		snprintf(bsinfofile, sizeof(bsinfofile), "%s.%s.bsinfo", fileroot,
		         gridkind == MBMOSAIC_ASCII || gridkind == MBMOSAIC_ARCASCII ? "asc" : (gridkind == MBMOSAIC_OLDGRD ? "grd1" : "grd"));
		bsinfo.fp = fopen(bsinfofile, "w");
		if (bsinfo.fp == nullptr)
			fprintf(outfp, "\nUnable to open backscatter mosaic information file <%s>\n", bsinfofile);
		else {
			bsinfo.pass = grid_mode == MBMOSAIC_AVERAGE ? 2 : 1;
			fprintf(bsinfo.fp, "# Backscatter mosaic information written by program %s\n", program_name);
			fprintf(bsinfo.fp, "# MB-system Version %s\n", MB_VERSION);
			fprintf(bsinfo.fp, "mosaic: %s\n", fileroot);
			fprintf(bsinfo.fp, "data: %s%s, values as stored\n",
			        datatype == MBMOSAIC_DATA_SIDESCAN ? "sidescan" : "beam amplitude", usefiltered ? " (filtered)" : "");
			if (grid_mode == MBMOSAIC_AVERAGE)
				fprintf(bsinfo.fp, "cell value: Gaussian weighted mean (-F%g, priority weight %d, scale %g), averaging %s\n",
				        priority_range, weight_priorities, scale,
				        average_linear ? "linear (mean of 10^(value/10), in dB)" : "db (mean of the dB values)");
			else
				fprintf(bsinfo.fp, "cell value: single highest priority value\n");
			if (priority_mode == MBMOSAIC_PRIORITY_NONE)
				fprintf(bsinfo.fp, "priority: none\n");
			if (priority_mode & MBMOSAIC_PRIORITY_ANGLE) {
				if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE)
					fprintf(bsinfo.fp, "priority: flat-bottom angle table file %s\n", pfile);
				else
					fprintf(bsinfo.fp, "priority: flat-bottom angle table -Y%d\n", priority_source);
			}
			if (priority_mode & MBMOSAIC_PRIORITY_AZIMUTH)
				fprintf(bsinfo.fp, "priority: look azimuth %g, factor %g\n", priority_azimuth, priority_azimuth_factor);
			if (priority_mode & MBMOSAIC_PRIORITY_HEADING)
				fprintf(bsinfo.fp, "priority: heading %g, factor %g\n", priority_azimuth, priority_azimuth_factor);
			fprintf(bsinfo.fp, "level state: sampled from the first %d data pings of each file\n", MBMOSAIC_BSINFO_PINGS);
		}
	}

	/***** do first pass gridding *****/
	if (grid_mode == MBMOSAIC_SINGLE_BEST || priority_mode != MBMOSAIC_PRIORITY_NONE) {

		/* read in data */
		void *datalist = nullptr;
		int ndata = 0;
		const int look_processed = MB_DATALIST_LOOK_UNSET;
		if (mb_datalist_open(verbose, &datalist, filelist, look_processed, &error) != MB_SUCCESS) {
			fprintf(outfp, "\nUnable to open data list file: %s\n", filelist);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_OPEN_FAIL);
		}
		int pstatus;
  		int astatus = MB_ALTNAV_NONE;
		mb_path path = "";
		mb_path ppath = "";
		mb_path apath = "";
		mb_path dpath = "";
		double file_weight = 1.0;
		while (mb_datalist_read3(verbose, datalist, &pstatus, path, ppath, 
									&astatus, apath, dpath, &format, &file_weight, &error) ==
		       MB_SUCCESS) {
			int ndatafile = 0;

			/* if format > 0 then input is multibeam file */
			if (format > 0) {
				/* apply pstatus */
				if (pstatus == MB_PROCESSED_USE)
					strcpy(file, ppath);
				else
					strcpy(file, path);

				/* check for mbinfo file - get file bounds if possible */
				status = mb_check_info(verbose, file, lonflip, bounds, &file_in_bounds, &error);
				if (status == MB_FAILURE) {
					file_in_bounds = true;
					status = MB_SUCCESS;
					error = MB_ERROR_NO_ERROR;
				}

				/* initialize the multibeam file */
				if (file_in_bounds) {
					/* check for filtered amplitude or sidescan file */
					if (usefiltered && datatype == MBMOSAIC_DATA_AMPLITUDE) {
						if ((status = mb_get_ffa(verbose, file, &format, &error)) != MB_SUCCESS) {
							char *message = nullptr;
							mb_error(verbose, error, &message);
							fprintf(stderr, "\nMBIO Error returned from function <mb_get_ffa>:\n%s\n", message);
							fprintf(stderr, "Requested filtered amplitude file missing\n");
							fprintf(stderr, "\nMultibeam File <%s> not initialized for reading\n", file);
							fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
							exit(error);
						}
					}
					else if (usefiltered && datatype == MBMOSAIC_DATA_SIDESCAN) {
						if ((status = mb_get_ffs(verbose, file, &format, &error)) != MB_SUCCESS) {
							char *message = nullptr;
							mb_error(verbose, error, &message);
							fprintf(stderr, "\nMBIO Error returned from function <mb_get_ffs>:\n%s\n", message);
							fprintf(stderr, "Requested filtered sidescan file missing\n");
							fprintf(stderr, "\nMultibeam File <%s> not initialized for reading\n", file);
							fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
							exit(error);
						}
					}

					/* open the file */
					if (mb_read_init_altnav(verbose, file, format, pings, lonflip, bounds, btime_i, etime_i, speedmin, timegap,
					                           astatus, apath, &mbio_ptr, &btime_d, &etime_d, 
					                           &beams_bath, &beams_amp, &pixels_ss, &error) !=
					    MB_SUCCESS) {
						char *message = nullptr;
						mb_error(verbose, error, &message);
						fprintf(outfp, "\nMBIO Error returned from function <mb_read_init_altnav>:\n%s\n", message);
						fprintf(outfp, "\nMultibeam File <%s> not initialized for reading\n", file);
						fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
						mb_memory_clear(verbose, &memclear_error);
						exit(error);
					}

					/* get pointers to data storage */
					mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
					store_ptr = mb_io_ptr->store_data;

					/* allocate memory for reading data arrays */
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
						                           (void **)&bathacrosstrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
						                           (void **)&bathalongtrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathlon,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathlat,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
						                           (void **)&ssacrosstrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
						                           (void **)&ssalongtrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&sslon, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&sslat, &error);
					if (datatype != MBMOSAIC_DATA_SIDESCAN) {
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
							                           (void **)&gangles, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&slopes,
							                           &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
							                           (void **)&priorities, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(struct footprint),
							                           (void **)&footprints, &error);
					}
					else {
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&gangles,
							                           &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
							                           (void **)&priorities, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(struct footprint),
							                           (void **)&footprints, &error);
					}
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&work1, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&work2, &error);

					/* if error initializing memory then quit */
					if (error != MB_ERROR_NO_ERROR) {
						char *message = nullptr;
						mb_error(verbose, error, &message);
						fprintf(outfp, "\nMBIO Error allocating data arrays:\n%s\n", message);
						fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
						mb_memory_clear(verbose, &memclear_error);
						exit(error);
					}

					/* loop over reading */
					while (error <= MB_ERROR_NO_ERROR) {
						status =
						    mb_get_all(verbose, mbio_ptr, &store_ptr, &kind, time_i, &time_d, &navlon, &navlat, &speed, &heading,
						               &distance, &altitude, &sensordepth, &beams_bath, &beams_amp, &pixels_ss, beamflag, bath,
						               amp, bathacrosstrack, bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, &error);

						/* time gaps are not a problem here */
						if (error == MB_ERROR_TIME_GAP) {
							error = MB_ERROR_NO_ERROR;
							status = MB_SUCCESS;
						}

						if (verbose >= 2) {
							fprintf(stderr, "\ndbg2  Ping read in program <%s>\n", program_name);
							fprintf(stderr, "dbg2       kind:           %d\n", kind);
							fprintf(stderr, "dbg2       beams_bath:     %d\n", beams_bath);
							fprintf(stderr, "dbg2       beams_amp:      %d\n", beams_amp);
							fprintf(stderr, "dbg2       pixels_ss:      %d\n", pixels_ss);
							fprintf(stderr, "dbg2       error:          %d\n", error);
							fprintf(stderr, "dbg2       status:         %d\n", status);
						}

						if (status == MB_SUCCESS && kind == MB_DATA_DATA) {
							if (bsinfo.pass == 1)
								mbmosaic_bsinfo_ping(verbose, &bsinfo, datatype, mbio_ptr, store_ptr);
							/* get attitude using mb_extract_nav(), but do not overwrite the navigation that 
								may derive from an alternative navigation source */
							double tnavlon, tnavlat, tspeed, theading;
							status = mb_extract_nav(verbose, mbio_ptr, store_ptr, &kind, time_i, &time_d, &tnavlon, &tnavlat,
							                        &tspeed, &theading, &draft, &roll, &pitch, &heave, &error);

							/* get factors for lon lat calculations */
							if (error == MB_ERROR_NO_ERROR) {
								mb_coor_scale(verbose, navlat, &mtodeglon, &mtodeglat);
								headingx = sin(DTR * heading);
								headingy = cos(DTR * heading);
							}

							/* get beam widths */
							if (error == MB_ERROR_NO_ERROR) {
								status = mb_beamwidths(verbose, mbio_ptr, &beamwidth_xtrack, &beamwidth_ltrack, &error);
							}

							/* mosaic beam based data (amplitude, grazing angle, slope) */
							if (use_beams && error == MB_ERROR_NO_ERROR) {
								/* translate beam locations to lon/lat */
								for (int ib = 0; ib < beams_amp; ib++) {
									if (mb_beam_ok(beamflag[ib])) {
										/* handle regular beams */
										bathlon[ib] = navlon + headingy * mtodeglon * bathacrosstrack[ib] +
										              headingx * mtodeglon * bathalongtrack[ib];
										bathlat[ib] = navlat - headingx * mtodeglat * bathacrosstrack[ib] +
										              headingy * mtodeglat * bathalongtrack[ib];

										/* get footprints */
										mbmosaic_get_footprint(verbose, MBMOSAIC_FOOTPRINT_REAL, beamwidth_xtrack,
										                       beamwidth_ltrack, (bath[ib] - sensordepth), bathacrosstrack[ib],
										                       bathalongtrack[ib], 0.0, &footprints[ib], &error);
										for (int j = 0; j < 4; j++) {
											xx = navlon + headingy * mtodeglon * footprints[ib].x[j] +
											     headingx * mtodeglon * footprints[ib].y[j];
											yy = navlat - headingx * mtodeglat * footprints[ib].x[j] +
											     headingy * mtodeglat * footprints[ib].y[j];
											footprints[ib].x[j] = xx;
											footprints[ib].y[j] = yy;
										}
									}
								}

								/* get beam angles */
								mbmosaic_get_beamangles(verbose, sensordepth, beams_bath, beamflag, bath, bathacrosstrack,
								                        bathalongtrack, gangles, &error);

								/* get priorities */
								mbmosaic_get_beampriorities(verbose, priority_mode, n_priority_angle, priority_angle_angle,
								                            priority_angle_priority, priority_azimuth, priority_azimuth_factor,
								                            priority_heading, priority_heading_factor, heading, beams_bath,
								                            beamflag, gangles, priorities, &error);

								/* get bathymetry slopes if needed */
								if (use_slope)
									mbmosaic_get_beamslopes(verbose, beams_bath, beamflag, bath, bathacrosstrack, slopes, &error);

								/* reproject beam positions if necessary */
								if (use_projection || use_datum) {
									for (int ib = 0; ib < beams_amp; ib++)
										if (mb_beam_ok(beamflag[ib])) {
											mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, bathlon[ib], bathlat[ib], &bathlon[ib], &bathlat[ib],
											                &error);
											for (int j = 0; j < 4; j++) {
												mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, footprints[ib].x[j], footprints[ib].y[j],
												                &footprints[ib].x[j], &footprints[ib].y[j], &error);
											}
										}
								}

								/* deal with data */
								for (int ib = 0; ib < beams_amp; ib++)
									if (mb_beam_ok(beamflag[ib])) {
										int ixx[4];
										int iyy[4];
										/* get position in grid */
										for (int j = 0; j < 4; j++) {
											ixx[j] = (footprints[ib].x[j] - wbnd[0] + 0.5 * dx) / dx;
											iyy[j] = (footprints[ib].y[j] - wbnd[2] + 0.5 * dy) / dy;
										}
										int ix1 = ixx[0];
										int iy1 = iyy[0];
										int ix2 = ixx[0];
										int iy2 = iyy[0];
										for (int j = 1; j < 4; j++) {
											ix1 = std::min(ix1, ixx[j]);
											iy1 = std::min(iy1, iyy[j]);
											ix2 = std::max(ix2, ixx[j]);
											iy2 = std::max(iy2, iyy[j]);
										}
										ix1 = std::max(ix1, 0);
										ix2 = std::min(ix2, gxdim - 1);
										iy1 = std::max(iy1, 0);
										iy2 = std::min(iy2, gydim - 1);

										/* footprint smaller than a cell: use the cell that contains the sample */
										int ifall;
										int jfall;
										mbmosaic_get_footprint_fallback(verbose, &footprints[ib], bathlon[ib], bathlat[ib], ix1,
										                                ix2, iy1, iy2, wbnd, dx, dy, gxdim, gydim, &ifall, &jfall,
										                                &error);
										if (ifall >= 0) {
											ix1 = std::min(ix1, ifall);
											ix2 = std::max(ix2, ifall);
											iy1 = std::min(iy1, jfall);
											iy2 = std::max(iy2, jfall);
										}

										/* process if in region of interest */
										for (int ii = ix1; ii <= ix2; ii++)
											for (int jj = iy1; jj <= iy2; jj++) {
												/* set grid if highest weight */
												const int kgrid = ii * gydim + jj;
												xx = dx * ii + wbnd[0];
												yy = dy * jj + wbnd[2];
												const int inside = mb_pr_point_in_quad(verbose, xx, yy, footprints[ib].x, footprints[ib].y,
												                             &error) || (ii == ifall && jj == jfall);
												if (inside && priorities[ib] > maxpriority[kgrid]) {
													if (datatype == MBMOSAIC_DATA_AMPLITUDE)
														grid[kgrid] = amp[ib];
													else if (datatype == MBMOSAIC_DATA_FLAT_GRAZING) {
														if (gangles[ib] > 0)
															grid[kgrid] = gangles[ib];
														else
															grid[kgrid] = -gangles[ib];
													}
													else if (datatype == MBMOSAIC_DATA_GRAZING) {
														double slope = slopes[ib] + gangles[ib];
														if (slope < 0)
															slope = -slope;
														grid[kgrid] = slope;
													}
													else if (datatype == MBMOSAIC_DATA_SLOPE) {
														double slope = slopes[ib];
														if (slope < 0)
															slope = -slope;
														grid[kgrid] = slope;
													}

													cnt[kgrid] = 1;
													maxpriority[kgrid] = priorities[ib];
												}
											}
										ndata++;
										ndatafile++;
									}
							}

							/* mosaic sidescan */
							else if (datatype == MBMOSAIC_DATA_SIDESCAN && error == MB_ERROR_NO_ERROR) {
								/* get spacing */
								double xsmin = 0.0;
								double xsmax = 0.0;
								int ismin = pixels_ss / 2;
								int ismax = pixels_ss / 2;
								for (int ib = 0; ib < pixels_ss; ib++) {
									if (ss[ib] > MB_SIDESCAN_NULL) {
										if (ssacrosstrack[ib] < xsmin) {
											xsmin = ssacrosstrack[ib];
											ismin = ib;
										}
										if (ssacrosstrack[ib] > xsmax) {
											xsmax = ssacrosstrack[ib];
											ismax = ib;
										}
									}
								}
								int footprint_mode;
								double acrosstrackspacing;
								if (ismax > ismin) {
									footprint_mode = MBMOSAIC_FOOTPRINT_SPACING;
									acrosstrackspacing = (xsmax - xsmin) / (ismax - ismin);
								}
								else {
									footprint_mode = MBMOSAIC_FOOTPRINT_REAL;
									acrosstrackspacing = 0.0;
								}

								/* translate pixel locations to lon/lat */
								for (int ib = 0; ib < pixels_ss; ib++) {
									if (ss[ib] > MB_SIDESCAN_NULL) {
										sslon[ib] = navlon + headingy * mtodeglon * ssacrosstrack[ib] +
										            headingx * mtodeglon * ssalongtrack[ib];
										sslat[ib] = navlat - headingx * mtodeglat * ssacrosstrack[ib] +
										            headingy * mtodeglat * ssalongtrack[ib];

										/* get footprints */
										mbmosaic_get_footprint(verbose, footprint_mode, beamwidth_xtrack, beamwidth_ltrack,
										                       altitude, ssacrosstrack[ib], ssalongtrack[ib], acrosstrackspacing,
										                       &footprints[ib], &error);
										for (int j = 0; j < 4; j++) {
											xx = navlon + headingy * mtodeglon * footprints[ib].x[j] +
											     headingx * mtodeglon * footprints[ib].y[j];
											yy = navlat - headingx * mtodeglat * footprints[ib].x[j] +
											     headingy * mtodeglat * footprints[ib].y[j];
											footprints[ib].x[j] = xx;
											footprints[ib].y[j] = yy;
										}
									}
								}

								/* get angle vs acrosstrack distance table using topographic grid */
								int table_error = MB_ERROR_NO_ERROR;
								int table_status = MB_SUCCESS;
								if (usetopogrid) {
									table_status = mb_topogrid_getangletable(verbose, topogrid_ptr, nangle, angle_min, angle_max,
									                                         navlon, navlat, heading, altitude, sensordepth, pitch,
									                                         table_angle, table_xtrack, table_ltrack,
									                                         table_altitude, table_range, &table_error);
									if (table_status == MB_FAILURE) {
										char *message = nullptr;
										mb_error(verbose, table_error, &message);
										fprintf(outfp, "\nMBIO Error extracting topography from grid for sidescan:\n%s\n",
										        message);
										fprintf(outfp, "\nNonfatal error in program <%s>\n", program_name);
										fprintf(outfp,
										        "Requested angle-distance table extends beyond the bounds of the topography grid "
										        "<%s>\n",
										        topogridfile);
										fprintf(outfp,
										        "used for grazing angle calculation - flat bottom calculation used in places.\n");
										table_status = MB_SUCCESS;
										table_error = MB_ERROR_NO_ERROR;
									}
								}

								/* get angle vs acrosstrack distance table using bathymetry from the swath file with sidescan */
								else {
									table_status = mbmosaic_bath_getangletable(
									    verbose, sensordepth, beams_bath, beamflag, bath, bathacrosstrack, bathalongtrack,
									    angle_min, angle_max, nangle, table_angle, table_xtrack, table_ltrack, table_altitude,
									    table_range, &table_error);
								}

								/* if need be, calculate angles using flat bottom layout and nadir altitude */
								if (table_status == MB_FAILURE) {
									if (altitude <= 0.0)
										altitude = altitude_default;
									table_status = mbmosaic_flatbottom_getangletable(
									    verbose, altitude, angle_min, angle_max, nangle, table_angle, table_xtrack, table_ltrack,
									    table_altitude, table_range, &table_error);
								}

								/* get angles for each pixel */
								mbmosaic_get_ssangles(verbose, nangle, table_angle, table_xtrack, table_ltrack, table_altitude,
								                      table_range, pixels_ss, ss, ssacrosstrack, gangles, &error);

								/* get priorities for each pixel */
								mbmosaic_get_sspriorities(verbose, priority_mode, n_priority_angle, priority_angle_angle,
								                          priority_angle_priority, priority_azimuth, priority_azimuth_factor,
								                          priority_heading, priority_heading_factor, heading, pixels_ss, ss,
								                          gangles, priorities, &error);

								/* reproject pixel positions if necessary */
								if (use_projection || use_datum) {
									for (int ib = 0; ib < pixels_ss; ib++)
										if (ss[ib] > MB_SIDESCAN_NULL) {
											mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, sslon[ib], sslat[ib], &sslon[ib], &sslat[ib], &error);
											for (int j = 0; j < 4; j++) {
												mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, footprints[ib].x[j], footprints[ib].y[j],
												                &footprints[ib].x[j], &footprints[ib].y[j], &error);
											}
										}
								}

								/* deal with data */
								for (int ib = 0; ib < pixels_ss; ib++)
									if (ss[ib] > MB_SIDESCAN_NULL) {
										int ixx[4];
										int iyy[4];
										/* get position in grid */
										for (int j = 0; j < 4; j++) {
											ixx[j] = (footprints[ib].x[j] - wbnd[0] + 0.5 * dx) / dx;
											iyy[j] = (footprints[ib].y[j] - wbnd[2] + 0.5 * dy) / dy;
										}
										int ix1 = ixx[0];
										int iy1 = iyy[0];
										int ix2 = ixx[0];
										int iy2 = iyy[0];
										for (int j = 1; j < 4; j++) {
											ix1 = std::min(ix1, ixx[j]);
											iy1 = std::min(iy1, iyy[j]);
											ix2 = std::max(ix2, ixx[j]);
											iy2 = std::max(iy2, iyy[j]);
										}
										ix1 = std::max(ix1, 0);
										ix2 = std::min(ix2, gxdim - 1);
										iy1 = std::max(iy1, 0);
										iy2 = std::min(iy2, gydim - 1);

										/* footprint smaller than a cell: use the cell that contains the sample */
										int ifall;
										int jfall;
										mbmosaic_get_footprint_fallback(verbose, &footprints[ib], sslon[ib], sslat[ib], ix1, ix2,
										                                iy1, iy2, wbnd, dx, dy, gxdim, gydim, &ifall, &jfall,
										                                &error);
										if (ifall >= 0) {
											ix1 = std::min(ix1, ifall);
											ix2 = std::max(ix2, ifall);
											iy1 = std::min(iy1, jfall);
											iy2 = std::max(iy2, jfall);
										}

										/* process if in region of interest */
										for (int ii = ix1; ii <= ix2; ii++)
											for (int jj = iy1; jj <= iy2; jj++) {
												/* set grid if highest weight */
												const int kgrid = ii * gydim + jj;
												xx = dx * ii + wbnd[0];
												yy = dy * jj + wbnd[2];
												const int inside = mb_pr_point_in_quad(verbose, xx, yy, footprints[ib].x, footprints[ib].y,
												                             &error) || (ii == ifall && jj == jfall);
												if (inside && priorities[ib] > maxpriority[kgrid]) {
													grid[kgrid] = ss[ib];
													cnt[kgrid] = 1;
													maxpriority[kgrid] = priorities[ib];
												}
											}
										ndata++;
										ndatafile++;
									}
							}
						}
					}
					mb_close(verbose, &mbio_ptr, &error);
					if (bsinfo.pass == 1 && ndatafile > 0)
						mbmosaic_bsinfo_file(verbose, &bsinfo, datatype, pstatus, path, file);
					bsinfo.nping = 0;
					bsinfo.states.clear();
					status = MB_SUCCESS;
					error = MB_ERROR_NO_ERROR;
				}
				if (verbose >= 2)
					fprintf(outfp, "\n");
				if (verbose > 0 || file_in_bounds) {
				  if (astatus == MB_ALTNAV_USE)
					fprintf(outfp, "%d data points processed in %s using nav from %s\n", ndatafile, file, apath);
				  else
					fprintf(outfp, "%u data points processed in %s\n", ndatafile, file);
				}

				/* add to datalist if data actually contributed */
				if (grid_mode != MBMOSAIC_AVERAGE && ndatafile > 0 && dfp != nullptr) {
					if (pstatus == MB_PROCESSED_USE && astatus == MB_ALTNAV_USE)
			          	fprintf(dfp, "A:%s %d %f %s\n", path, format, file_weight, apath);
			        else if (pstatus == MB_PROCESSED_USE)
			          	fprintf(dfp, "P:%s %d %f\n", path, format, file_weight);
			        else
			          	fprintf(dfp, "R:%s %d %f\n", path, format, file_weight);
					fflush(dfp);
				}
			} /* end if (format > 0) */
		}
		if (datalist != nullptr)
			mb_datalist_close(verbose, &datalist, &error);
		if (verbose > 0)
			fprintf(outfp, "\n%u total data points processed in highest weight pass\n", ndata);
		if (verbose > 0 && grid_mode == MBMOSAIC_AVERAGE)
			fprintf(outfp, "\n");
	}
	/***** end of first pass gridding *****/

	double clipvalue = NO_DATA_FLAG;
	char ofile[2*MB_PATH_MAXLINE+100] = "";
	char plot_cmd[4*MB_COMMENT_MAXLINE] = "";
	char qpath[4 * MB_PATH_MAXLINE] = "";
	char grdarg[3 * MB_PATH_MAXLINE + 100] = "";
	int plot_status;


	/* grid variables */
	float *sdata = nullptr;
	float *sgrid = nullptr;
	double sxmin, symin;
	float xmin, ymin, ddx, ddy, zflag, cay;
	void *work3 = nullptr;
	double zmin, zmax, zclip;
	int nmax;
	double smin, smax;
	int nbinset, nbinzero, nbinspline;

	/* output char strings */
	char xlabel[1050] = "";
	char ylabel[1050] = "";
	char zlabel[1050] = "";
	mb_path title = "";
	mb_path nlabel = "";
	mb_path sdlabel = "";

	/* other variables */
	double norm_weight;
	// int ir;
	double r;
	int dmask[9];
	// int kint;
	// int ix1, ix2, iy1, iy2;

	/***** do second pass gridding *****/
	if (grid_mode == MBMOSAIC_AVERAGE) {
		/* initialize arrays */
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				grid[kgrid] = 0.0;
				cnt[kgrid] = 0;
				sigma[kgrid] = 0.0;
				if (linear)
					griddb[kgrid] = 0.0;
			}

		/* read in data */
		int ndata = 0;
		void *datalist = nullptr;
		const int look_processed = MB_DATALIST_LOOK_UNSET;
		if (mb_datalist_open(verbose, &datalist, filelist, look_processed, &error) != MB_SUCCESS) {
			error = MB_ERROR_OPEN_FAIL;
			fprintf(outfp, "\nUnable to open data list file: %s\n", filelist);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_OPEN_FAIL);
		}
		int pstatus;
		int astatus;
		mb_path path = "";
		mb_path ppath = "";
		mb_path apath = "";
		mb_path dpath = "";
		double file_weight = 1.0;
		while (mb_datalist_read3(verbose, datalist, &pstatus, path, ppath, 
									&astatus, apath, dpath, &format, &file_weight, &error) ==
		       MB_SUCCESS) {
			int ndatafile = 0;

			/* if format > 0 then input is multibeam file */
			if (format > 0 && file[0] != '#') {
				/* apply pstatus */
				if (pstatus == MB_PROCESSED_USE)
					strcpy(file, ppath);
				else
					strcpy(file, path);

				/* check for mbinfo file - get file bounds if possible */
				status = mb_check_info(verbose, file, lonflip, bounds, &file_in_bounds, &error);
				if (status == MB_FAILURE) {
					file_in_bounds = true;
					status = MB_SUCCESS;
					error = MB_ERROR_NO_ERROR;
				}

				/* initialize the multibeam file */
				if (file_in_bounds) {
					/* check for filtered amplitude or sidescan file */
					if (usefiltered && datatype == MBMOSAIC_DATA_AMPLITUDE) {
						if ((status = mb_get_ffa(verbose, file, &format, &error)) != MB_SUCCESS) {
							char *message = nullptr;
							mb_error(verbose, error, &message);
							fprintf(stderr, "\nMBIO Error returned from function <mb_get_ffa>:\n%s\n", message);
							fprintf(stderr, "Requested filtered amplitude file missing\n");
							fprintf(stderr, "\nMultibeam File <%s> not initialized for reading\n", file);
							fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
							exit(error);
						}
					}
					else if (usefiltered && datatype == MBMOSAIC_DATA_SIDESCAN) {
						if ((status = mb_get_ffs(verbose, file, &format, &error)) != MB_SUCCESS) {
							char *message = nullptr;
							mb_error(verbose, error, &message);
							fprintf(stderr, "\nMBIO Error returned from function <mb_get_ffa>:\n%s\n", message);
							fprintf(stderr, "Requested filtered sidescan file missing\n");
							fprintf(stderr, "\nMultibeam File <%s> not initialized for reading\n", file);
							fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
							exit(error);
						}
					}

					/* open the file */
					if (mb_read_init_altnav(verbose, file, format, pings, lonflip, bounds, btime_i, etime_i, speedmin, timegap,
					                           astatus, apath, &mbio_ptr, &btime_d, &etime_d, 
					                           &beams_bath, &beams_amp, &pixels_ss, &error) !=
					    MB_SUCCESS) {
						char *message = nullptr;
						mb_error(verbose, error, &message);
						fprintf(outfp, "\nMBIO Error returned from function <mb_read_init_altnav>:\n%s\n", message);
						fprintf(outfp, "\nMultibeam File <%s> not initialized for reading\n", file);
						fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
						mb_memory_clear(verbose, &memclear_error);
						exit(error);
					}

					/* get pointers to data storage */
					mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
					store_ptr = mb_io_ptr->store_data;

					/* allocate memory for reading data arrays */
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
						                           (void **)&bathacrosstrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
						                           (void **)&bathalongtrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathlon,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathlat,
						                           &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
						                           (void **)&ssacrosstrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
						                           (void **)&ssalongtrack, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&sslon, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&sslat, &error);
					if (datatype != MBMOSAIC_DATA_SIDESCAN) {
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
							                           (void **)&gangles, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&slopes,
							                           &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
							                           (void **)&priorities, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(struct footprint),
							                           (void **)&footprints, &error);
					}
					else {
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&gangles,
							                           &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
							                           (void **)&priorities, &error);
						if (error == MB_ERROR_NO_ERROR)
							status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(struct footprint),
							                           (void **)&footprints, &error);
					}
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&work1, &error);
					if (error == MB_ERROR_NO_ERROR)
						status =
						    mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&work2, &error);

					/* if error initializing memory then quit */
					if (error != MB_ERROR_NO_ERROR) {
						char *message = nullptr;
						mb_error(verbose, error, &message);
						fprintf(outfp, "\nMBIO Error allocating data arrays:\n%s\n", message);
						fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
						mb_memory_clear(verbose, &memclear_error);
						exit(error);
					}

					/* loop over reading */
					while (error <= MB_ERROR_NO_ERROR) {
						status =
						    mb_get_all(verbose, mbio_ptr, &store_ptr, &kind, time_i, &time_d, &navlon, &navlat, &speed, &heading,
						               &distance, &altitude, &sensordepth, &beams_bath, &beams_amp, &pixels_ss, beamflag, bath,
						               amp, bathacrosstrack, bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, &error);

						/* time gaps are not a problem here */
						if (error == MB_ERROR_TIME_GAP) {
							error = MB_ERROR_NO_ERROR;
							status = MB_SUCCESS;
						}

						if (verbose >= 2) {
							fprintf(stderr, "\ndbg2  Ping read in program <%s>\n", program_name);
							fprintf(stderr, "dbg2       kind:           %d\n", kind);
							fprintf(stderr, "dbg2       beams_bath:     %d\n", beams_bath);
							fprintf(stderr, "dbg2       beams_amp:      %d\n", beams_amp);
							fprintf(stderr, "dbg2       pixels_ss:      %d\n", pixels_ss);
							fprintf(stderr, "dbg2       error:          %d\n", error);
							fprintf(stderr, "dbg2       status:         %d\n", status);
						}

						if (status == MB_SUCCESS && kind == MB_DATA_DATA) {
							if (bsinfo.pass == 2)
								mbmosaic_bsinfo_ping(verbose, &bsinfo, datatype, mbio_ptr, store_ptr);
							/* get attitude using mb_extract_nav(), but do not overwrite the navigation that 
								may derive from an alternative navigation source */
							double tnavlon, tnavlat, tspeed, theading;
							status = mb_extract_nav(verbose, mbio_ptr, store_ptr, &kind, time_i, &time_d, &tnavlon, &tnavlat,
							                        &tspeed, &theading, &draft, &roll, &pitch, &heave, &error);

							/* get factors for lon lat calculations */
							if (error == MB_ERROR_NO_ERROR) {
								mb_coor_scale(verbose, navlat, &mtodeglon, &mtodeglat);
								headingx = sin(DTR * heading);
								headingy = cos(DTR * heading);
							}

							/* get beam widths */
							if (error == MB_ERROR_NO_ERROR) {
								status = mb_beamwidths(verbose, mbio_ptr, &beamwidth_xtrack, &beamwidth_ltrack, &error);
							}

							/* mosaic beam based data (amplitude, grazing angle, slope) */
							if (use_beams && error == MB_ERROR_NO_ERROR) {

								/* translate beam locations to lon/lat */
								for (int ib = 0; ib < beams_amp; ib++) {
									if (mb_beam_ok(beamflag[ib])) {
										bathlon[ib] = navlon + headingy * mtodeglon * bathacrosstrack[ib] +
										              headingx * mtodeglon * bathalongtrack[ib];
										bathlat[ib] = navlat - headingx * mtodeglat * bathacrosstrack[ib] +
										              headingy * mtodeglat * bathalongtrack[ib];

										/* get footprints */
										mbmosaic_get_footprint(verbose, MBMOSAIC_FOOTPRINT_REAL, beamwidth_xtrack,
										                       beamwidth_ltrack, (bath[ib] - sensordepth), bathacrosstrack[ib],
										                       bathalongtrack[ib], 0.0, &footprints[ib], &error);
										for (int j = 0; j < 4; j++) {
											xx = navlon + headingy * mtodeglon * footprints[ib].x[j] +
											     headingx * mtodeglon * footprints[ib].y[j];
											yy = navlat - headingx * mtodeglat * footprints[ib].x[j] +
											     headingy * mtodeglat * footprints[ib].y[j];
											footprints[ib].x[j] = xx;
											footprints[ib].y[j] = yy;
										}
									}
								}

								/* get beam angles */
								mbmosaic_get_beamangles(verbose, sensordepth, beams_bath, beamflag, bath, bathacrosstrack,
								                        bathalongtrack, gangles, &error);

								/* get priorities */
								mbmosaic_get_beampriorities(verbose, priority_mode, n_priority_angle, priority_angle_angle,
								                            priority_angle_priority, priority_azimuth, priority_azimuth_factor,
								                            priority_heading, priority_heading_factor, heading, beams_bath,
								                            beamflag, gangles, priorities, &error);

								/* get bathymetry slopes if needed */
								if (use_slope)
									mbmosaic_get_beamslopes(verbose, beams_bath, beamflag, bath, bathacrosstrack, slopes, &error);

								/* reproject beam positions if necessary */
								if (use_projection || use_datum) {
									for (int ib = 0; ib < beams_amp; ib++)
										if (mb_beam_ok(beamflag[ib])) {
											mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, bathlon[ib], bathlat[ib], &bathlon[ib], &bathlat[ib],
											                &error);
											for (int j = 0; j < 4; j++) {
												mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, footprints[ib].x[j], footprints[ib].y[j],
												                &footprints[ib].x[j], &footprints[ib].y[j], &error);
											}
										}
								}

								/* deal with data */
								for (int ib = 0; ib < beams_amp; ib++)
									if (mb_beam_ok(beamflag[ib])) {
										int ixx[4];
										int iyy[4];
										/* get position in grid */
										for (int j = 0; j < 4; j++) {
											ixx[j] = (footprints[ib].x[j] - wbnd[0] + 0.5 * dx) / dx;
											iyy[j] = (footprints[ib].y[j] - wbnd[2] + 0.5 * dy) / dy;
										}
										int ix1 = ixx[0];
										int iy1 = iyy[0];
										int ix2 = ixx[0];
										int iy2 = iyy[0];
										for (int j = 1; j < 4; j++) {
											ix1 = std::min(ix1, ixx[j]);
											iy1 = std::min(iy1, iyy[j]);
											ix2 = std::max(ix2, ixx[j]);
											iy2 = std::max(iy2, iyy[j]);
										}
										ix1 = std::max(ix1, 0);
										ix2 = std::min(ix2, gxdim - 1);
										iy1 = std::max(iy1, 0);
										iy2 = std::min(iy2, gydim - 1);

										/* footprint smaller than a cell: use the cell that contains the sample */
										int ifall;
										int jfall;
										mbmosaic_get_footprint_fallback(verbose, &footprints[ib], bathlon[ib], bathlat[ib], ix1,
										                                ix2, iy1, iy2, wbnd, dx, dy, gxdim, gydim, &ifall, &jfall,
										                                &error);
										if (ifall >= 0) {
											ix1 = std::min(ix1, ifall);
											ix2 = std::max(ix2, ifall);
											iy1 = std::min(iy1, jfall);
											iy2 = std::max(iy2, jfall);
										}

										/* process if in region of interest */
										for (int ii = ix1; ii <= ix2; ii++)
											for (int jj = iy1; jj <= iy2; jj++) {
												/* add to cell if weight high enough */
												const int kgrid = ii * gydim + jj;
												xx = dx * ii + wbnd[0];
												yy = dy * jj + wbnd[2];
												const int inside = mb_pr_point_in_quad(verbose, xx, yy, footprints[ib].x, footprints[ib].y,
												                             &error) || (ii == ifall && jj == jfall);
												if (inside && priorities[ib] > 0.0 &&
												    priorities[ib] >= maxpriority[kgrid] - priority_range) {
													xx = wbnd[0] + ii * dx - bathlon[ib];
													yy = wbnd[2] + jj * dy - bathlat[ib];
													norm_weight = file_weight * exp(-(xx * xx + yy * yy) * gaussian_factor);
													if (weight_priorities == 1)
														norm_weight *= priorities[ib];
													else if (weight_priorities == 2)
														norm_weight *= priorities[ib] * priorities[ib];
													norm[kgrid] += norm_weight;
													if (datatype == MBMOSAIC_DATA_AMPLITUDE) {
														if (linear) {
															grid[kgrid] += norm_weight * pow(10.0, 0.1 * amp[ib]);
															griddb[kgrid] += norm_weight * amp[ib];
														}
														else
															grid[kgrid] += norm_weight * amp[ib];
														sigma[kgrid] += norm_weight * amp[ib] * amp[ib];
													}
													else if (datatype == MBMOSAIC_DATA_FLAT_GRAZING) {
														if (gangles[ib] > 0)
															grid[kgrid] += norm_weight * gangles[ib];
														else
															grid[kgrid] -= norm_weight * gangles[ib];
														sigma[kgrid] += norm_weight * gangles[ib] * gangles[ib];
													}
													else if (datatype == MBMOSAIC_DATA_GRAZING) {
														double slope = slopes[ib] + gangles[ib];
														if (slope < 0)
															slope = -slope;
														grid[kgrid] += norm_weight * slope;
														sigma[kgrid] += norm_weight * slope * slope;
													}
													else if (datatype == MBMOSAIC_DATA_SLOPE) {
														double slope = slopes[ib];
														if (slope < 0)
															slope = -slope;
														grid[kgrid] += norm_weight * slope;
														sigma[kgrid] += norm_weight * slope * slope;
													}
													cnt[kgrid]++;
												}
											}
										ndata++;
										ndatafile++;
									}
							}

							/* mosaic sidescan */
							else if (datatype == MBMOSAIC_DATA_SIDESCAN && error == MB_ERROR_NO_ERROR) {
								/* get spacing */
								double xsmin = 0.0;
								double xsmax = 0.0;
								int ismin = pixels_ss / 2;
								int ismax = pixels_ss / 2;
								for (int ib = 0; ib < pixels_ss; ib++) {
									if (ss[ib] > MB_SIDESCAN_NULL) {
										if (ssacrosstrack[ib] < xsmin) {
											xsmin = ssacrosstrack[ib];
											ismin = ib;
										}
										if (ssacrosstrack[ib] > xsmax) {
											xsmax = ssacrosstrack[ib];
											ismax = ib;
										}
									}
								}
								int footprint_mode;
								double acrosstrackspacing;
								if (ismax > ismin) {
									footprint_mode = MBMOSAIC_FOOTPRINT_SPACING;
									acrosstrackspacing = (xsmax - xsmin) / (ismax - ismin);
								}
								else {
									footprint_mode = MBMOSAIC_FOOTPRINT_REAL;
									acrosstrackspacing = 0.0;
								}

								/* translate pixel locations to lon/lat */
								for (int ib = 0; ib < pixels_ss; ib++) {
									if (ss[ib] > MB_SIDESCAN_NULL) {
										sslon[ib] = navlon + headingy * mtodeglon * ssacrosstrack[ib] +
										            headingx * mtodeglon * ssalongtrack[ib];
										sslat[ib] = navlat - headingx * mtodeglat * ssacrosstrack[ib] +
										            headingy * mtodeglat * ssalongtrack[ib];

										/* get footprints */
										mbmosaic_get_footprint(verbose, footprint_mode, beamwidth_xtrack, beamwidth_ltrack,
										                       altitude, ssacrosstrack[ib], ssalongtrack[ib], acrosstrackspacing,
										                       &footprints[ib], &error);
										for (int j = 0; j < 4; j++) {
											xx = navlon + headingy * mtodeglon * footprints[ib].x[j] +
											     headingx * mtodeglon * footprints[ib].y[j];
											yy = navlat - headingx * mtodeglat * footprints[ib].x[j] +
											     headingy * mtodeglat * footprints[ib].y[j];
											footprints[ib].x[j] = xx;
											footprints[ib].y[j] = yy;
										}
									}
								}

								/* get angle vs acrosstrack distance table using topographic grid */
								int table_error = MB_ERROR_NO_ERROR;
								int table_status = MB_SUCCESS;
								if (usetopogrid) {
									table_status = mb_topogrid_getangletable(verbose, topogrid_ptr, nangle, angle_min, angle_max,
									                                         navlon, navlat, heading, altitude, sensordepth, pitch,
									                                         table_angle, table_xtrack, table_ltrack,
									                                         table_altitude, table_range, &table_error);
									if (table_status == MB_FAILURE) {
										char *message = nullptr;
										mb_error(verbose, table_error, &message);
										fprintf(outfp, "\nMBIO Error allocating data arrays:\n%s\n", message);
										fprintf(outfp, "\nNonfatal error in program <%s>\n", program_name);
										fprintf(outfp, "Sidescan data extends beyond the bounds of the topography grid <%s>\n",
										        topogridfile);
										fprintf(outfp, "used for grazing angle calculation - the mosaic may be truncated.\n");
										table_status = MB_SUCCESS;
										table_error = MB_ERROR_NO_ERROR;
									}
								}

								/* get angle vs acrosstrack distance table using bathymetry from the swath file with sidescan */
								else {
									table_status = mbmosaic_bath_getangletable(
									    verbose, sensordepth, beams_bath, beamflag, bath, bathacrosstrack, bathalongtrack,
									    angle_min, angle_max, nangle, table_angle, table_xtrack, table_ltrack, table_altitude,
									    table_range, &table_error);
								}

								/* if need be, calculate angles using flat bottom layout and nadir altitude */
								if (table_status == MB_FAILURE) {
									if (altitude <= 0.0)
										altitude = altitude_default;
									table_status = mbmosaic_flatbottom_getangletable(
									    verbose, altitude, angle_min, angle_max, nangle, table_angle, table_xtrack, table_ltrack,
									    table_altitude, table_range, &table_error);
								}

								/* get angles for each pixel */
								mbmosaic_get_ssangles(verbose, nangle, table_angle, table_xtrack, table_ltrack, table_altitude,
								                      table_range, pixels_ss, ss, ssacrosstrack, gangles, &error);

								/* get priorities for each pixel */
								mbmosaic_get_sspriorities(verbose, priority_mode, n_priority_angle, priority_angle_angle,
								                          priority_angle_priority, priority_azimuth, priority_azimuth_factor,
								                          priority_heading, priority_heading_factor, heading, pixels_ss, ss,
								                          gangles, priorities, &error);

								/* reproject pixel positions if necessary */
								if (use_projection || use_datum) {
									for (int ib = 0; ib < pixels_ss; ib++)
										if (ss[ib] > MB_SIDESCAN_NULL) {
											mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, sslon[ib], sslat[ib], &sslon[ib], &sslat[ib], &error);
											for (int j = 0; j < 4; j++) {
												mbmosaic_proj_forward(verbose, pjptr, meters_per_unit, footprints[ib].x[j], footprints[ib].y[j],
												                &footprints[ib].x[j], &footprints[ib].y[j], &error);
											}
										}
								}

								/* deal with data */
								for (int ib = 0; ib < pixels_ss; ib++)
									if (ss[ib] > MB_SIDESCAN_NULL) {
										int ixx[4];
										int iyy[4];
										/* get position in grid */
										for (int j = 0; j < 4; j++) {
											ixx[j] = (footprints[ib].x[j] - wbnd[0] + 0.5 * dx) / dx;
											iyy[j] = (footprints[ib].y[j] - wbnd[2] + 0.5 * dy) / dy;
										}
										int ix1 = ixx[0];
										int iy1 = iyy[0];
										int ix2 = ixx[0];
										int iy2 = iyy[0];
										for (int j = 1; j < 4; j++) {
											ix1 = std::min(ix1, ixx[j]);
											iy1 = std::min(iy1, iyy[j]);
											ix2 = std::max(ix2, ixx[j]);
											iy2 = std::max(iy2, iyy[j]);
										}
										ix1 = std::max(ix1, 0);
										ix2 = std::min(ix2, gxdim - 1);
										iy1 = std::max(iy1, 0);
										iy2 = std::min(iy2, gydim - 1);

										/* footprint smaller than a cell: use the cell that contains the sample */
										int ifall;
										int jfall;
										mbmosaic_get_footprint_fallback(verbose, &footprints[ib], sslon[ib], sslat[ib], ix1, ix2,
										                                iy1, iy2, wbnd, dx, dy, gxdim, gydim, &ifall, &jfall,
										                                &error);
										if (ifall >= 0) {
											ix1 = std::min(ix1, ifall);
											ix2 = std::max(ix2, ifall);
											iy1 = std::min(iy1, jfall);
											iy2 = std::max(iy2, jfall);
										}

										/* process if in region of interest */
										for (int ii = ix1; ii <= ix2; ii++)
											for (int jj = iy1; jj <= iy2; jj++) {
												/* set grid if highest weight */
												const int kgrid = ii * gydim + jj;
												xx = dx * ii + wbnd[0];
												yy = dy * jj + wbnd[2];
												const int inside = mb_pr_point_in_quad(verbose, xx, yy, footprints[ib].x, footprints[ib].y,
												                             &error) || (ii == ifall && jj == jfall);
												if (inside && priorities[ib] > 0.0 &&
												    priorities[ib] >= maxpriority[kgrid] - priority_range) {
													xx = wbnd[0] + ii * dx - sslon[ib];
													yy = wbnd[2] + jj * dy - sslat[ib];
													norm_weight = file_weight * exp(-(xx * xx + yy * yy) * gaussian_factor);
													if (weight_priorities == 1)
														norm_weight *= priorities[ib];
													else if (weight_priorities == 2)
														norm_weight *= priorities[ib] * priorities[ib];
													if (linear) {
														grid[kgrid] += norm_weight * pow(10.0, 0.1 * ss[ib]);
														griddb[kgrid] += norm_weight * ss[ib];
													}
													else
														grid[kgrid] += norm_weight * ss[ib];
													norm[kgrid] += norm_weight;
													sigma[kgrid] += norm_weight * ss[ib] * ss[ib];
													cnt[kgrid]++;
												}
											}
										ndata++;
										ndatafile++;
									}
							}
						}
					}
					mb_close(verbose, &mbio_ptr, &error);
					if (bsinfo.pass == 2 && ndatafile > 0)
						mbmosaic_bsinfo_file(verbose, &bsinfo, datatype, pstatus, path, file);
					bsinfo.nping = 0;
					bsinfo.states.clear();
					status = MB_SUCCESS;
					error = MB_ERROR_NO_ERROR;
				}
				if (verbose >= 2)
					fprintf(outfp, "\n");
				if (verbose > 0 || file_in_bounds) {
				  if (astatus == MB_ALTNAV_USE)
					fprintf(outfp, "%d data points processed in %s using nav from %s\n", ndatafile, file, apath);
				  else
					fprintf(outfp, "%u data points processed in %s\n", ndatafile, file);
				}

				/* add to datalist if data actually contributed */
				if (ndatafile > 0 && dfp != nullptr) {
					if (pstatus == MB_PROCESSED_USE && astatus == MB_ALTNAV_USE)
			          	fprintf(dfp, "A:%s %d %f %s\n", path, format, file_weight, apath);
			        else if (pstatus == MB_PROCESSED_USE)
			          	fprintf(dfp, "P:%s %d %f\n", path, format, file_weight);
			        else
			          	fprintf(dfp, "R:%s %d %f\n", path, format, file_weight);
					fflush(dfp);
				}
			} /* end if (format > 0) */
		}
		if (datalist != nullptr)
			mb_datalist_close(verbose, &datalist, &error);
		if (verbose > 0)
			fprintf(outfp, "\n%u total data points processed in averaging pass\n", ndata);
	}
	/***** end of second pass gridding *****/

	/* close datalist if necessary */
	if (dfp != nullptr)
		fclose(dfp);

	/* deallocate topography grid array if necessary */
	if (usetopogrid)
		status = mb_topogrid_deall(verbose, &topogrid_ptr, &error);

	/* now loop over all points in the output grid */
	if (verbose >= 1)
		fprintf(outfp, "\nMaking raw grid...\n");
	nbinset = 0;
	nbinzero = 0;
	nbinspline = 0;

	/* deal with single best mode */
	if (grid_mode == MBMOSAIC_SINGLE_BEST) {
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				if (cnt[kgrid] > 0) {
					nbinset++;
				}
				else {
					grid[kgrid] = clipvalue;
				}
			}
	}
	else if (grid_mode == MBMOSAIC_AVERAGE) {
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				if (cnt[kgrid] > 0) {
					nbinset++;
					if (linear) {
						const double mean_db = griddb[kgrid] / norm[kgrid];
						sigma[kgrid] = sqrt(fabs(sigma[kgrid] / norm[kgrid] - mean_db * mean_db));
						grid[kgrid] = grid[kgrid] > 0.0 ? 10.0 * log10(grid[kgrid] / norm[kgrid]) : mean_db;
					}
					else {
						grid[kgrid] = grid[kgrid] / norm[kgrid];
						sigma[kgrid] = sqrt(fabs(sigma[kgrid] / norm[kgrid] - grid[kgrid] * grid[kgrid]));
					}
				}
				else {
					grid[kgrid] = clipvalue;
				}
			}
	}

	/* count the points for the spline interpolation: the cells with values below
	   clipvalue, the value that marks cells without data, and the border points;
	   counting in long long as the count may not fit in an int */
	long long npoints = 0;
	if (clipmode != MBMOSAIC_INTERP_NONE && clip > 0 && nbinset > 0) {
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				if (grid[kgrid] < clipvalue)
					npoints++;
			}
		if (npoints == 0)
			fprintf(outfp, "\nSpline interpolation (-C) skipped: no cell has a value below %.0f,\n"
			               "the value that marks cells without data\n", clipvalue);
		else if (border > 0.0)
			npoints += 2LL * gxdim + 2LL * gydim - 2;
	}

	/* if clip set do smooth interpolation */
	if (npoints > 0) {
		/* set up data vector */
		if (npoints > MBMOSAIC_ZGRID_POINTS_MAX) {
			fprintf(outfp, "\nToo many points for the spline interpolation (-C): %lld\n", npoints);
			fprintf(outfp, "The spline interpolation takes at most %d points (filled cells and border points);\n"
			               "use larger cells or leave out -C\n", MBMOSAIC_ZGRID_POINTS_MAX);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_BAD_PARAMETER);
		}
		int ndata = (int)npoints;

		/* allocate and initialize sgrid */
		status = mb_mallocd(verbose, __FILE__, __LINE__, 3 * ndata * sizeof(float), (void **)&sdata, &error);
		if (status == MB_SUCCESS)
			status = mb_mallocd(verbose, __FILE__, __LINE__, gxdim * gydim * sizeof(float), (void **)&sgrid, &error);
		if (status == MB_SUCCESS)
			status = mb_mallocd(verbose, __FILE__, __LINE__, ndata * sizeof(float), (void **)&work1, &error);
		if (status == MB_SUCCESS)
			status = mb_mallocd(verbose, __FILE__, __LINE__, ndata * sizeof(int), (void **)&work2, &error);
		if (status == MB_SUCCESS)
			status = mb_mallocd(verbose, __FILE__, __LINE__, (gxdim + gydim) * sizeof(bool), (void **)&work3, &error);
		if (error != MB_ERROR_NO_ERROR) {
			char *message = nullptr;
			mb_error(verbose, MB_ERROR_MEMORY_FAIL, &message);
			fprintf(outfp, "\nMBIO Error allocating interpolation work arrays:\n%s\n", message);
			fprintf(outfp, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(MB_ERROR_MEMORY_FAIL);
		}
		memset((char *)sgrid, 0, gxdim * gydim * sizeof(float));

		/* get points from grid */
		sxmin = gbnd[0] - offx * dx;
		symin = gbnd[2] - offy * dy;
		ndata = 0;
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				if (grid[kgrid] < clipvalue) {
					sdata[ndata++] = (float)(sxmin + dx * i - bdata_origin_x);
					sdata[ndata++] = (float)(symin + dy * j - bdata_origin_y);
					sdata[ndata++] = (float)grid[kgrid];
				}
			}
		/* if desired set border */
		if (border > 0.0) {
			for (int i = 0; i < gxdim; i++) {
				int j = 0;
				int kgrid = i * gydim + j;
				if (grid[kgrid] == clipvalue) {
					sdata[ndata++] = (float)(sxmin + dx * i - bdata_origin_x);
					sdata[ndata++] = (float)(symin + dy * j - bdata_origin_y);
					sdata[ndata++] = (float)border;
				}
				j = gydim - 1;
				kgrid = i * gydim + j;
				if (grid[kgrid] == clipvalue) {
					sdata[ndata++] = (float)(sxmin + dx * i - bdata_origin_x);
					sdata[ndata++] = (float)(symin + dy * j - bdata_origin_y);
					sdata[ndata++] = (float)border;
				}
			}
			for (int j = 1; j < gydim - 1; j++) {
				int i = 0;
				int kgrid = i * gydim + j;
				if (grid[kgrid] == clipvalue) {
					sdata[ndata++] = (float)(sxmin + dx * i - bdata_origin_x);
					sdata[ndata++] = (float)(symin + dy * j - bdata_origin_y);
					sdata[ndata++] = (float)border;
				}
				i = gxdim - 1;
				kgrid = i * gydim + j;
				if (grid[kgrid] == clipvalue) {
					sdata[ndata++] = (float)(sxmin + dx * i - bdata_origin_x);
					sdata[ndata++] = (float)(symin + dy * j - bdata_origin_y);
					sdata[ndata++] = (float)border;
				}
			}
		}
		ndata = ndata / 3;

		/* do the interpolation */
		if (verbose > 0)
			fprintf(outfp, "\nDoing spline interpolation with %u data points...\n", ndata);
		cay = (float)tension;
		xmin = (float)(sxmin - 0.5 * dx - bdata_origin_x);
		ymin = (float)(symin - 0.5 * dy - bdata_origin_y);
		ddx = (float)dx;
		ddy = (float)dy;
		if (clipmode == MBMOSAIC_INTERP_ALL)
			clip = std::max(gxdim, gydim);
		mb_zgrid2(sgrid, &gxdim, &gydim, &xmin, &ymin, &ddx, &ddy, sdata, &ndata,
                      static_cast<float *>(work1), static_cast<int *>(work2),
                      static_cast<bool *>(work3), &cay, &clip);

		if (clipmode == MBMOSAIC_INTERP_GAP)
			fprintf(outfp, "Applying spline interpolation to fill gaps of %d cells or less...\n", clip);
		else if (clipmode == MBMOSAIC_INTERP_NEAR)
			fprintf(outfp, "Applying spline interpolation to fill %d cells from data...\n", clip);
		else if (clipmode == MBMOSAIC_INTERP_ALL)
			fprintf(outfp, "Applying spline interpolation to fill all undefined cells in the grid...\n");

		/* translate the interpolation into the grid array
		    filling only data gaps */
		zflag = 5.0e34;
		if (clipmode == MBMOSAIC_INTERP_GAP) {
			for (int i = 0; i < gxdim; i++)
				for (int j = 0; j < gydim; j++) {
					const int kgrid = i * gydim + j;
#ifdef USESURFACE
					const int kint = i + (gydim - j - 1) * gxdim;
#else
					const int kint = i + j * gxdim;
#endif
					num[kgrid] = false;
					if (grid[kgrid] >= clipvalue && sgrid[kint] < zflag) {
						/* initialize direction mask of search */
						for (int ii = 0; ii < 9; ii++)
							dmask[ii] = false;

						/* loop over rings around point, starting close */
						for (int ir = 0; ir <= clip && num[kgrid] == false; ir++) {
							/* set bounds of search */
							int i1 = std::max(0, i - ir);
							int i2 = std::min(gxdim - 1, i + ir);
							int j1 = std::max(0, j - ir);
							int j2 = std::min(gydim - 1, j + ir);

							int jj = j1;
							for (int ii = i1; ii <= i2 && num[kgrid] == false; ii++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									r = sqrt((double)((ii - i) * (ii - i) + (jj - j) * (jj - j)));
									const int iii = rint((ii - i) / r) + 1;
									const int jjj = rint((jj - j) / r) + 1;
									k_mode = iii * 3 + jjj;
									dmask[k_mode] = true;
									if ((dmask[0] && dmask[8]) || (dmask[3] && dmask[5]) || (dmask[6] && dmask[2]) ||
									    (dmask[1] && dmask[7]))
										num[kgrid] = true;
								}
							}

							jj = j2;
							for (int ii = i1; ii <= i2 && num[kgrid] == false; ii++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									r = sqrt((double)((ii - i) * (ii - i) + (jj - j) * (jj - j)));
									const int iii = rint((ii - i) / r) + 1;
									const int jjj = rint((jj - j) / r) + 1;
									k_mode = iii * 3 + jjj;
									dmask[k_mode] = true;
									if ((dmask[0] && dmask[8]) || (dmask[3] && dmask[5]) || (dmask[6] && dmask[2]) ||
									    (dmask[1] && dmask[7]))
										num[kgrid] = true;
								}
							}

							int ii = i1;
							for (jj = j1; jj <= j2 && num[kgrid] == false; jj++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									r = sqrt((double)((ii - i) * (ii - i) + (jj - j) * (jj - j)));
									const int iii = rint((ii - i) / r) + 1;
									const int jjj = rint((jj - j) / r) + 1;
									k_mode = iii * 3 + jjj;
									dmask[k_mode] = true;
									if ((dmask[0] && dmask[8]) || (dmask[3] && dmask[5]) || (dmask[6] && dmask[2]) ||
									    (dmask[1] && dmask[7]))
										num[kgrid] = true;
								}
							}

							ii = i2;
							for (jj = j1; jj <= j2 && num[kgrid] == false; jj++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									r = sqrt((double)((ii - i) * (ii - i) + (jj - j) * (jj - j)));
									const int iii = rint((ii - i) / r) + 1;
									const int jjj = rint((jj - j) / r) + 1;
									k_mode = iii * 3 + jjj;
									dmask[k_mode] = true;
									if ((dmask[0] && dmask[8]) || (dmask[3] && dmask[5]) || (dmask[6] && dmask[2]) ||
									    (dmask[1] && dmask[7]))
										num[kgrid] = true;
								}
							}
						}
					}
				}
			for (int i = 0; i < gxdim; i++)
				for (int j = 0; j < gydim; j++) {
					const int kgrid = i * gydim + j;
#ifdef USESURFACE
					const int kint = i + (gydim - j - 1) * gxdim;
#else
					const int kint = i + j * gxdim;
#endif
					if (num[kgrid] == true) {
						grid[kgrid] = sgrid[kint];
						nbinspline++;
					}
				}
		}

		/* translate the interpolation into the grid array
		    filling by proximity */
		else if (clipmode == MBMOSAIC_INTERP_NEAR) {
			for (int i = 0; i < gxdim; i++)
				for (int j = 0; j < gydim; j++) {
					const int kgrid = i * gydim + j;
#ifdef USESURFACE
					const int kint = i + (gydim - j - 1) * gxdim;
#else
					const int kint = i + j * gxdim;
#endif

					num[kgrid] = false;
					if (grid[kgrid] >= clipvalue && sgrid[kint] < zflag) {
						/* loop over rings around point, starting close */
						for (int ir = 0; ir <= clip && num[kgrid] == false; ir++) {
							/* set bounds of search */
							int i1 = std::max(0, i - ir);
							int i2 = std::min(gxdim - 1, i + ir);
							int j1 = std::max(0, j - ir);
							int j2 = std::min(gydim - 1, j + ir);

							int jj = j1;
							for (int ii = i1; ii <= i2 && num[kgrid] == false; ii++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									num[kgrid] = true;
								}
							}

							jj = j2;
							for (int ii = i1; ii <= i2 && num[kgrid] == false; ii++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									num[kgrid] = true;
								}
							}

							int ii = i1;
							for (jj = j1; jj <= j2 && num[kgrid] == false; jj++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									num[kgrid] = true;
								}
							}

							ii = i2;
							for (jj = j1; jj <= j2 && num[kgrid] == false; jj++) {
								if (grid[ii * gydim + jj] < clipvalue) {
									num[kgrid] = true;
								}
							}
						}
					}
				}
			for (int i = 0; i < gxdim; i++)
				for (int j = 0; j < gydim; j++) {
					const int kgrid = i * gydim + j;
#ifdef USESURFACE
					const int kint = i + (gydim - j - 1) * gxdim;
#else
					const int kint = i + j * gxdim;
#endif
					if (num[kgrid] == true) {
						grid[kgrid] = sgrid[kint];
						nbinspline++;
					}
				}
		}

		/* translate the interpolation into the grid array
		    filling all empty bins */
		else {
			for (int i = 0; i < gxdim; i++)
				for (int j = 0; j < gydim; j++) {
					const int kgrid = i * gydim + j;
#ifdef USESURFACE
					const int kint = i + (gydim - j - 1) * gxdim;
#else
					const int kint = i + j * gxdim;
#endif
					if (grid[kgrid] >= clipvalue && sgrid[kint] < zflag) {
						grid[kgrid] = sgrid[kint];
						nbinspline++;
					}
				}
		}

		/* deallocate the interpolation arrays */
		for (int i = 0; i < gxdim; i++)
			for (int j = 0; j < gydim; j++) {
				const int kgrid = i * gydim + j;
				const int kint = i + j * gxdim;
				if (num[kgrid] == true) {
					grid[kgrid] = sgrid[kint];
					nbinspline++;
				}
			}
		mb_freed(verbose, __FILE__, __LINE__, (void **)&sdata, &error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&sgrid, &error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&work1, &error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&work2, &error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&work3, &error);
	}

	/* get min max of data */
	zclip = clipvalue;
	zmin = zclip;
	zmax = zclip;
	for (int i = 0; i < gxdim; i++)
		for (int j = 0; j < gydim; j++) {
			const int kgrid = i * gydim + j;

			if (zmin == zclip && grid[kgrid] < zclip)
				zmin = grid[kgrid];
			if (zmax == zclip && grid[kgrid] < zclip)
				zmax = grid[kgrid];
			if (grid[kgrid] < zmin && grid[kgrid] < zclip)
				zmin = grid[kgrid];
			if (grid[kgrid] > zmax && grid[kgrid] < zclip)
				zmax = grid[kgrid];
		}
	if (zmin == zclip)
		zmin = 0.0;
	if (zmax == zclip)
		zmax = 0.0;

	/* get min max of data distribution */
	nmax = 0;
	for (int i = 0; i < gxdim; i++)
		for (int j = 0; j < gydim; j++) {
			const int kgrid = i * gydim + j;

			if (cnt[kgrid] > nmax)
				nmax = cnt[kgrid];
		}

	/* get min max of standard deviation */
	smin = 0.0;
	smax = 0.0;
	for (int i = 0; i < gxdim; i++)
		for (int j = 0; j < gydim; j++) {
			const int kgrid = i * gydim + j;

			if (smin == 0.0 && cnt[kgrid] > 1)
				smin = sigma[kgrid];
			if (smax == 0.0 && cnt[kgrid] > 1)
				smax = sigma[kgrid];
			if (sigma[kgrid] < smin && cnt[kgrid] > 1)
				smin = sigma[kgrid];
			if (sigma[kgrid] > smax && cnt[kgrid] > 1)
				smax = sigma[kgrid];
		}
	nbinzero = gxdim * gydim - nbinset - nbinspline;
	fprintf(outfp, "\nTotal number of bins:            %d\n", gxdim * gydim);
	fprintf(outfp, "Bins set using data:             %d\n", nbinset);
	fprintf(outfp, "Bins set using interpolation:    %d\n", nbinspline);
	fprintf(outfp, "Bins not set:                    %d\n", nbinzero);
	fprintf(outfp, "Maximum number of data in a bin: %d\n", nmax);
	fprintf(outfp, "Minimum value: %10.2f   Maximum value: %10.2f\n", zmin, zmax);
	fprintf(outfp, "Minimum sigma: %10.5f   Maximum sigma: %10.5f\n", smin, smax);

	/* set plot label strings */
	if (use_projection) {
		snprintf(xlabel, sizeof(xlabel), "Easting (%s)", projection_units);
		snprintf(ylabel, sizeof(ylabel), "Northing (%s)", projection_units);
	}
	else {
		strcpy(xlabel, "Longitude");
		strcpy(ylabel, "Latitude");
	}
	if (datatype == MBMOSAIC_DATA_AMPLITUDE) {
		strcpy(zlabel, "Amplitude");
		strcpy(nlabel, "Number of Amplitude Data Points");
		strcpy(sdlabel, "Amplitude Standard Deviation (m)");
		strcpy(title, "Amplitude Grid");
	}
	else if (datatype == MBMOSAIC_DATA_SIDESCAN) {
		strcpy(zlabel, "Sidescan");
		strcpy(nlabel, "Number of Sidescan Data Points");
		strcpy(sdlabel, "Sidescan Standard Deviation (m)");
		strcpy(title, "Sidescan Grid");
	}

	/* a backscatter mosaic of a known processing level says so in its title */
	if (bsinfo.fp != nullptr && !bsinfo.level_count.empty()) {
		std::string level = bsinfo.level_count.size() == 1 ? bsinfo.level_count.begin()->first : "mixed levels";
		if (level.compare(0, 7, "unknown") != 0) {
			const size_t space = level.find(' ');
			if (space != std::string::npos && level != "mixed levels")
				level = level.substr(0, space);
			snprintf(title, sizeof(title), "%s %s, %s (dB)", datatype == MBMOSAIC_DATA_SIDESCAN ? "Sidescan backscatter" : "Backscatter",
			         level.c_str(), grid_mode != MBMOSAIC_AVERAGE ? "highest priority value" : (average_linear ? "linear mean" : "dB mean"));
		}
		fprintf(bsinfo.fp, "grid title: %s\n", title);
	}
	else if (datatype == MBMOSAIC_DATA_FLAT_GRAZING) {
		strcpy(zlabel, "Degrees");
		strcpy(nlabel, "Number of Bottom Data Points");
		strcpy(sdlabel, "Grazing angle Standard Deviation (m)");
		strcpy(title, "Flat bottom grazing angle Grid");
	}
	else if (datatype == MBMOSAIC_DATA_GRAZING) {
		strcpy(zlabel, "Degrees");
		strcpy(nlabel, "Number of Bottom Data Points");
		strcpy(sdlabel, "Grazing angle Standard Deviation (m)");
		strcpy(title, "Grazing Angle Grid");
	}
	else if (datatype == MBMOSAIC_DATA_SLOPE) {
		strcpy(zlabel, "Degrees");
		strcpy(nlabel, "Number of Slope Data Points");
		strcpy(sdlabel, "Slope Standard Deviation (m)");
		strcpy(title, "Slope Grid");
	}

	/* convert projected bounds and cell sizes from meters to the units of the projection */
	if (use_projection) {
		for (int i = 0; i < 4; i++)
			gbnd[i] /= meters_per_unit;
		dx /= meters_per_unit;
		dy /= meters_per_unit;
	}

	/* write first output file */
	if (verbose > 0)
		fprintf(outfp, "\nOutputting results...\n");
	for (int i = 0; i < xdim; i++)
		for (int j = 0; j < ydim; j++) {
			const int kgrid = (i + offx) * gydim + (j + offy);
			const int kout = i * ydim + j;
			output[kout] = (float)grid[kgrid];
			if (gridkind != MBMOSAIC_ASCII && gridkind != MBMOSAIC_ARCASCII && grid[kgrid] == clipvalue) {
				output[kout] = outclipvalue;
			}
		}
	if (gridkind == MBMOSAIC_ASCII) {
		strcpy(ofile, fileroot);
		strcat(ofile, ".asc");
		status = write_ascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
	}
	else if (gridkind == MBMOSAIC_ARCASCII) {
		strcpy(ofile, fileroot);
		strcat(ofile, ".asc");
		status =
		    write_arcascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, clipvalue, &error);
	}
	else if (gridkind == MBMOSAIC_OLDGRD) {
		strcpy(ofile, fileroot);
		strcat(ofile, ".grd1");
		status = write_oldgrd(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
	}
	else if (gridkind == MBMOSAIC_CDFGRD) {
		strcpy(ofile, fileroot);
		strcat(ofile, ".grd");
		status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
		                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
	}
	else if (gridkind == MBMOSAIC_GMTGRD) {
		snprintf(ofile, sizeof(ofile), "%s.grd%s", fileroot, gridkindstring);
		status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
		                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
	}
	if (status != MB_SUCCESS) {
		char *message = nullptr;
		mb_error(verbose, error, &message);
		fprintf(stderr, "\nError writing output file: %s\n%s\n", ofile, message);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		mb_memory_clear(verbose, &memclear_error);
		exit(error);
	}

	/* write second output file */
	if (more) {
		for (int i = 0; i < xdim; i++)
			for (int j = 0; j < ydim; j++) {
				const int kgrid = (i + offx) * gydim + (j + offy);
				const int kout = i * ydim + j;
				output[kout] = (float)cnt[kgrid];
				if (output[kout] < 0.0)
					output[kout] = 0.0;
				if (gridkind != MBMOSAIC_ASCII && gridkind != MBMOSAIC_ARCASCII && cnt[kgrid] <= 0)
					output[kout] = outclipvalue;
			}
		if (gridkind == MBMOSAIC_ASCII) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_num.asc");
			status = write_ascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
		}
		else if (gridkind == MBMOSAIC_ARCASCII) {
			strcpy(ofile, fileroot);
			strcat(ofile, ".asc");
			status =
			    write_arcascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, clipvalue, &error);
		}
		else if (gridkind == MBMOSAIC_OLDGRD) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_num.grd1");
			status = write_oldgrd(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
		}
		else if (gridkind == MBMOSAIC_CDFGRD) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_num.grd");
			status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
			                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
		}
		else if (gridkind == MBMOSAIC_GMTGRD) {
			snprintf(ofile, sizeof(ofile), "%s_num.grd%s", fileroot, gridkindstring);
			status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
			                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
		}
		if (status != MB_SUCCESS) {
			char *message = nullptr;
			mb_error(verbose, error, &message);
			fprintf(stderr, "\nError writing output file: %s\n%s\n", ofile, message);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(error);
		}

		/* write third output file */
		for (int i = 0; i < xdim; i++)
			for (int j = 0; j < ydim; j++) {
				const int kgrid = (i + offx) * gydim + (j + offy);
				const int kout = i * ydim + j;
				output[kout] = (float)sigma[kgrid];
				if (output[kout] < 0.0)
					output[kout] = 0.0;
				if (gridkind != MBMOSAIC_ASCII && gridkind != MBMOSAIC_ARCASCII && cnt[kgrid] <= 0)
					output[kout] = outclipvalue;
			}
		if (gridkind == MBMOSAIC_ASCII) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_sd.asc");
			status = write_ascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
		}
		else if (gridkind == MBMOSAIC_ARCASCII) {
			strcpy(ofile, fileroot);
			strcat(ofile, ".asc");
			status =
			    write_arcascii(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, clipvalue, &error);
		}
		else if (gridkind == MBMOSAIC_OLDGRD) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_sd.grd1");
			status = write_oldgrd(verbose, ofile, output, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], dx, dy, &error);
		}
		else if (gridkind == MBMOSAIC_CDFGRD) {
			strcpy(ofile, fileroot);
			strcat(ofile, "_sd.grd");
			status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
			                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
		}
		else if (gridkind == MBMOSAIC_GMTGRD) {
			snprintf(ofile, sizeof(ofile), "%s_sd.grd%s", fileroot, gridkindstring);
			status = mb_write_gmt_grd(verbose, ofile, output, outclipvalue, xdim, ydim, gbnd[0], gbnd[1], gbnd[2], gbnd[3], zmin,
			                          zmax, dx, dy, xlabel, ylabel, zlabel, title, projection_id, argc, argv, &error);
		}
		if (status != MB_SUCCESS) {
			char *message = nullptr;
			mb_error(verbose, error, &message);
			fprintf(stderr, "\nError writing output file: %s\n%s\n", ofile, message);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			mb_memory_clear(verbose, &memclear_error);
			exit(error);
		}
	}

	mb_freed(verbose, __FILE__, __LINE__, (void **)&grid, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&norm, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&maxpriority, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&cnt, &error);
	if (clip != 0)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&num, &error);
	/* summary of the backscatter mosaic information */
	if (bsinfo.fp != nullptr) {
		fprintf(bsinfo.fp, "\nsummary: %d files\n", bsinfo.nfiles);
		fprintf(bsinfo.fp, "level states:%s\n", bsinfo.state_count.size() > 1 ? " MIXED" : "");
		for (const auto &entry : bsinfo.state_count)
			fprintf(bsinfo.fp, "  %d files: %s\n", entry.second, entry.first.c_str());
		fprintf(bsinfo.fp, "processing levels:%s\n", bsinfo.level_count.size() > 1 ? " MIXED" : "");
		for (const auto &entry : bsinfo.level_count)
			fprintf(bsinfo.fp, "  %d files: %s\n", entry.second, entry.first.c_str());
		fprintf(bsinfo.fp, "processing:%s\n", bsinfo.settings_count.size() > 1 ? " MIXED" : "");
		for (const auto &entry : bsinfo.settings_count)
			fprintf(bsinfo.fp, "  %d files: %s\n", entry.second, entry.first.c_str());
		fclose(bsinfo.fp);
		bsinfo.fp = nullptr;
	}

	mb_freed(verbose, __FILE__, __LINE__, (void **)&sigma, &error);
	if (griddb != nullptr)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&griddb, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&output, &error);
	if (priority_source == MBMOSAIC_PRIORITYTABLE_FILE && n_priority_angle > 0) {
		mb_freed(verbose, __FILE__, __LINE__, (void **)&priority_angle_angle, &error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&priority_angle_priority, &error);
	}

	if (use_projection || use_datum) {
		/* proj_status = */ mb_proj_free(verbose, &(pjptr), &error);
	}

	/* run mbm_grdplot */
	if (gridkind == MBMOSAIC_GMTGRD) {
		/* execute mbm_grdplot */
		strcpy(ofile, fileroot);
		strcat(ofile, ".grd");
		if (datatype == MBMOSAIC_DATA_AMPLITUDE) {
			snprintf(grdarg, sizeof(grdarg), "%s%s", ofile, gridkindstring);
			snprintf(plot_cmd, sizeof(plot_cmd), "mbm_grdplot -I%s -G1 -W1/4 -S -D -V -L\"File %s - %s:%s\"", shell_word(grdarg, qpath, sizeof(qpath)), ofile, title,
			        zlabel);
		}
		else {
			snprintf(grdarg, sizeof(grdarg), "%s%s", ofile, gridkindstring);
			snprintf(plot_cmd, sizeof(plot_cmd), "mbm_grdplot -I%s -G1 -W1/4 -S -D -V -L\"File %s - %s:%s\"", shell_word(grdarg, qpath, sizeof(qpath)), ofile, title,
			        zlabel);
		}
		if (verbose) {
			fprintf(stderr, "\nexecuting mbm_grdplot...\n%s\n", plot_cmd);
		}
		plot_status = system(plot_cmd);
		if (plot_status == -1) {
			fprintf(stderr, "\nError executing mbm_grdplot on output file %s\n", ofile);
		}
	}
	if (more && gridkind == MBMOSAIC_GMTGRD) {
		/* execute mbm_grdplot */
		strcpy(ofile, fileroot);
		strcat(ofile, "_num.grd");
		snprintf(grdarg, sizeof(grdarg), "%s%s", ofile, gridkindstring);
		snprintf(plot_cmd, sizeof(plot_cmd), "mbm_grdplot -I%s -G1 -W1/2 -V -L\"File %s - %s:%s\"", shell_word(grdarg, qpath, sizeof(qpath)), ofile, title, nlabel);
		if (verbose) {
			fprintf(stderr, "\nexecuting mbm_grdplot...\n%s\n", plot_cmd);
		}
		plot_status = system(plot_cmd);
		if (plot_status == -1) {
			fprintf(stderr, "\nError executing mbm_grdplot on output file grd_%s\n", fileroot);
		}

		/* execute mbm_grdplot */
		strcpy(ofile, fileroot);
		strcat(ofile, "_sd.grd");
		snprintf(grdarg, sizeof(grdarg), "%s%s", ofile, gridkindstring);
		snprintf(plot_cmd, sizeof(plot_cmd), "mbm_grdplot -I%s -G1 -W1/2 -V -L\"File %s - %s:%s\"", shell_word(grdarg, qpath, sizeof(qpath)), ofile, title, sdlabel);
		if (verbose) {
			fprintf(stderr, "\nexecuting mbm_grdplot...\n%s\n", plot_cmd);
		}
		plot_status = system(plot_cmd);
		if (plot_status == -1) {
			fprintf(stderr, "\nError executing mbm_grdplot on output file grd_%s\n", fileroot);
		}
	}

	if (verbose > 0)
		fprintf(outfp, "\nDone.\n\n");

	/* check memory */
	if (verbose >= 4)
		status = mb_memory_list(verbose, &error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  Program <%s> completed\n", program_name);
		fprintf(stderr, "dbg2  Ending status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	exit(error);
}
/*--------------------------------------------------------------------*/
