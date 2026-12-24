/*--------------------------------------------------------------------
 *    The MB-system:  mb_proj.c  7/16/2002
  *
 *    Copyright (c) 2002-2025 by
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
/** @file
 * @brief mb_system functions to initialize and transform between projections and
 * geographic coordinates systems.
 * 
 * @details  Declare mb_system functions used to initialize
 * projections, and then to do forward (mb_proj_forward())
 * and inverse (mb_proj_inverse()) projections
 * between geographic coordinates (longitude and latitude) and
 * projected coordinates (e.g. eastings and northings in meters).
 * One can also tranlate between coordinate systems using mb_proj_transform().
 * This code uses libproj. The code in libproj derives without modification
 * from the PROJ.4 distribution. PROJ was originally developed by
 * Gerard Evandim, and is now maintained and distributed by
 * Frank Warmerdam, <warmerdam@pobox.com>
 *
 * David W. Caress
 * July 16, 2002
 * RVIB Nathaniel B. Palmer
 * Somewhere west of Conception, Chile
 *
 * Author:  D. W. Caress
 * Date:  July 16, 2002
 *
 *
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>

#include "mb_define.h"
#include "mb_status.h"

/*--------------------------------------------------------------------*/
/*--------------------------------------------------------------------*/
// If necessary use the obsolete PROJ 4 API
#ifdef USE_PROJ4_API
#define ACCEPT_USE_OF_DEPRECATED_PROJ_API_H

/*--------------------------------------------------------------------*/

#include "proj_api.h"

#ifndef _WIN32
#include "projections.h"
#else
char *GMT_runtime_bindir_win32(char *result);
#endif

/*--------------------------------------------------------------------*/
int mb_proj_init(int verbose, char *projection, void **pjptr, int *error) {

#ifdef _WIN32
  /* But on Windows get it from the bin dir */
#include <unistd.h>
  char projectionfile[MB_PATH_MAXLINE + 1];

  /* Find the path to the bin directory and from it, the location of the Projections.dat file */
  GMT_runtime_bindir_win32 (projectionfile);
  char *pch = strrchr(projectionfile, '\\');    /* Seek for the last '\' or '/'. One of them must exist. */
  if (pch == NULL)
    pch = strrchr(projectionfile, '/');
  pch[0] = '\0';
  strcat(projectionfile, "\\share\\mbsystem\\Projections.dat");
#endif

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       projection: %s\n", projection);
  }
//fprintf(stderr, "%s:%5.5d:%s(verbose=%d, projection=%s)\n",
//__FILE__, __LINE__, __FUNCTION__, verbose, projection);
/* Normally the header file projections.h sets the location of the
  projections.dat file in a string projectionfile, but on Windows instead
  use GMT constructs to find the path to the bin directory and from it,
  the location of the Projections.dat file.
  This construct has been defined by Joaquim Luis. */
#ifdef _WIN32
  GMT_runtime_bindir_win32(projectionfile);
  pch = strrchr(projectionfile, '\\'); /* Seek for the last '\' or '/'. One of them must exist. */
  if (pch == NULL)
    pch = strrchr(projectionfile, '/');
  pch[0] = '\0';
  strcat(projectionfile, "\\share\\mbsystem\\Projections.dat");
#endif

  int status = MB_SUCCESS;

  /* check the existence of the projection database */
  struct stat file_status;
  int fstat = stat(projectionfile, &file_status);
  if (fstat == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {

    mb_path projection_use;
    if (strncmp("EPSG:", projection, 5) == 0) {
      sprintf(projection_use, "epsg%s", (char *)&(projection[5]));
    } else {
      strcpy(projection_use, projection);
    }

    /* initialize the projection */
    char pj_init_args[MB_PATH_MAXLINE];
    sprintf(pj_init_args, "+init=%s:%s", projectionfile, projection_use);
    projPJ pj = pj_init_plus(pj_init_args);
    *pjptr = (void *)pj;

    /* check success */
    if (*pjptr != NULL) {
      *error = MB_ERROR_NO_ERROR;
      status = MB_SUCCESS;
    }
    else {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
  }
  else {
    /* cannot initialize the projection */
    fprintf(stderr, "\nUnable to open projection database at expected location:\n\t%s\n", projectionfile);
    fprintf(stderr, "Set projection database location using the $MBSYSTEM_HOME and $PROJECTIONS \ntags in the "
                    "install_makefiles script.\n\n");
    *error = MB_ERROR_MISSING_PROJECTIONS;
    status = MB_FAILURE;
  }
//fprintf(stderr, "%s:%5.5d:%s(pjptr=%p, error=%d)\n",
//__FILE__, __LINE__, __FUNCTION__, (void *)*pjptr, *error);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_free(int verbose, void **pjptr, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)*pjptr);
  }
//fprintf(stderr, "%s:%5.5d:%s(pjptr=%p, error=%d)\n",
//__FILE__, __LINE__, __FUNCTION__, (void *)*pjptr, *error);

  /* free the projection */
  if (pjptr != NULL) {
    projPJ pj = (projPJ)*pjptr;
    pj_free(pj);
    *pjptr = NULL;
  }
//fprintf(stderr, "%s:%5.5d:%s(pjptr=%p, error=%d)\n",
//__FILE__, __LINE__, __FUNCTION__, (void *)*pjptr, *error);

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
/* the old PROJ library makes no copies: work with one thread */
int mb_proj_copy(int verbose, void *pjptr, int n, void **contexts, void **copies, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       n:          %d\n", n);
  }

  for (int i = 0; i < n; i++) {
    contexts[i] = NULL;
    copies[i] = NULL;
  }
  *error = pjptr == NULL ? MB_ERROR_NO_ERROR : MB_ERROR_BAD_PROJECTION;
  const int status = pjptr == NULL ? MB_SUCCESS : MB_FAILURE;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_copy_free(int verbose, int n, void **contexts, void **copies, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       n:          %d\n", n);
  }

  for (int i = 0; i < n; i++) {
    contexts[i] = NULL;
    copies[i] = NULL;
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_forward(int verbose, void *pjptr, double lon, double lat, double *easting, double *northing, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       lon:        %f\n", lon);
    fprintf(stderr, "dbg2       lat:        %f\n", lat);
  }
//fprintf(stderr, "%s:%5.5d:%s(pjptr=%p, lon=%f, lat=%f)\n",
//__FILE__, __LINE__, __FUNCTION__, pjptr, lon, lat);

  /* do forward projection */
  if (pjptr != NULL) {
    projPJ pj = (projPJ)pjptr;
    projUV pjll;
    pjll.u = DTR * lon;
    pjll.v = DTR * lat;
    projUV pjxy = pj_fwd(pjll, pj);
    *easting = pjxy.u;
    *northing = pjxy.v;
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;
//fprintf(stderr, "%s:%5.5d:%s(easting=%f, northing=%f, error=%d)\n",
//__FILE__, __LINE__, __FUNCTION__, *easting, *northing, *error);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       easting:         %f\n", *easting);
    fprintf(stderr, "dbg2       northing:        %f\n", *northing);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_inverse(int verbose, void *pjptr, double easting, double northing, double *lon, double *lat, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       easting:    %f\n", easting);
    fprintf(stderr, "dbg2       northing:   %f\n", northing);
  }
//fprintf(stderr, "%s:%5.5d:%s(pjptr=%p, easting=%f, northing=%f)\n",
//__FILE__, __LINE__, __FUNCTION__, pjptr, easting, northing);

  /* do forward projection */
  if (pjptr != NULL) {
    projPJ pj = (projPJ)pjptr;
    projUV pjxy;
    pjxy.u = easting;
    pjxy.v = northing;
    projUV pjll = pj_inv(pjxy, pj);
    *lon = RTD * pjll.u;
    *lat = RTD * pjll.v;
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;
//fprintf(stderr, "%s:%5.5d:%s(lon=%f, lat=%f, error=%d)\n",
//__FILE__, __LINE__, __FUNCTION__, *lon, *lat, *error);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       lon:             %f\n", *lon);
    fprintf(stderr, "dbg2       lat:             %f\n", *lat);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_units(int verbose, char *projection, double *meters_per_unit, char *units, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       projection:      %s\n", projection);
  }

  *meters_per_unit = 1.0;
  snprintf(units, MB_NAME_LENGTH, "meters");
  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  /* the units are in the definition of the projection, meters if not given */
  void *pjptr = NULL;
  status = mb_proj_init(verbose, projection, &pjptr, error);
  if (status == MB_SUCCESS) {
    projPJ pj = (projPJ)pjptr;
    char *definition = pj_get_def(pj, 0);
    const char *to_meter = definition != NULL ? strstr(definition, "+to_meter=") : NULL;
    if (definition != NULL && pj_is_latlong(pj)) {
      *meters_per_unit = 0.0;
      snprintf(units, MB_NAME_LENGTH, "degrees");
    }
    else if (definition == NULL) {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
    else if (to_meter != NULL) {
      /* a number or a fraction, e.g. 1200/3937 */
      char *end = NULL;
      double factor = strtod(to_meter + 10, &end);
      if (*end == '/') {
        const double denominator = strtod(end + 1, NULL);
        factor = denominator > 0.0 ? factor / denominator : 0.0;
      }
      if (factor > 0.0) {
        *meters_per_unit = factor;
        if (factor != 1.0)
          snprintf(units, MB_NAME_LENGTH, "units of %.9g m", factor);
      }
      else {
        *error = MB_ERROR_BAD_PROJECTION;
        status = MB_FAILURE;
      }
    }
    else if (strstr(definition, "+units=us-ft") != NULL) {
      *meters_per_unit = 1200.0 / 3937.0;
      snprintf(units, MB_NAME_LENGTH, "US survey feet");
    }
    else if (strstr(definition, "+units=ft") != NULL) {
      *meters_per_unit = 0.3048;
      snprintf(units, MB_NAME_LENGTH, "feet");
    }
    else if (strstr(definition, "+units=km") != NULL) {
      *meters_per_unit = 1000.0;
      snprintf(units, MB_NAME_LENGTH, "kilometers");
    }
    else if (strstr(definition, "+units=") != NULL && strstr(definition, "+units=m ") == NULL
             && strcmp(strstr(definition, "+units="), "+units=m") != 0) {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
    if (definition != NULL)
      pj_dalloc(definition);
    int free_error = MB_ERROR_NO_ERROR;
    mb_proj_free(verbose, &pjptr, &free_error);
  }

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       meters_per_unit: %.15g\n", *meters_per_unit);
    fprintf(stderr, "dbg2       units:           %s\n", units);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}

/*--------------------------------------------------------------------*/
int mb_proj_datum_init(int verbose, char *datum, void **pjptr, char *datum_id, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       datum:           %s\n", datum);
  }

  *pjptr = NULL;
  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  /* changes of datum are not supported with the obsolete PROJ 4 API */
  snprintf(datum_id, MB_PATH_MAXLINE, "%s", datum);
  *error = MB_ERROR_BAD_PROJECTION;
  status = MB_FAILURE;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       datum_id:        %s\n", datum_id);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}

/*--------------------------------------------------------------------*/
/*--------------------------------------------------------------------*/
// Otherwise use the PROJ 6+ API
#else

#include <proj.h>

/*--------------------------------------------------------------------*/
static int mb_proj6_init(int verbose, char *source_crs, char *target_crs, void **pjptr, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       source_crs: %s\n", source_crs);
    fprintf(stderr, "dbg2       target_crs: %s\n", target_crs);
  }
//fprintf(stderr, "%s:%5.5d:%s(verbose=%d, source_crs=%s, target_crs=%s)\n",
//__FILE__, __LINE__, __FUNCTION__, verbose, source_crs, target_crs);

  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  // Handle some special cases that may arise with MB-System programs
  mb_path source;
  if (source_crs == NULL) {
      strcpy(source, "EPSG:4326");
  }
  else if (strncmp(source_crs, "epsg:", 5) == 0 || strncmp(source_crs, "EPSG:", 5) == 0) {
    strcpy(source, "EPSG:");
    strncpy(&source[5], &source_crs[5], (sizeof(mb_path) - 6));
    source[sizeof(mb_path)-1] = 0;
  }
  else if (strncmp(source_crs, "UTM", 3) == 0) {
    int utm_zone;
    char utm_ns;
    int n = sscanf(source_crs, "UTM%d%c", &utm_zone, &utm_ns);
    if (n == 2 && utm_zone > 0 && utm_zone < 61
      && (utm_ns == 'N' || utm_ns == 'n'
          || utm_ns == 'S' || utm_ns == 's')) {
      int epsg_id;
      if (utm_ns == 'N' || utm_ns == 'n') {
        epsg_id = 32600 + utm_zone;
      }
      else /* if (utm_ns == 'S' || utm_ns == 's') */ {
        epsg_id = 32700 + utm_zone;
      }
      sprintf(source, "EPSG:%4.4d", epsg_id);
    }
    else {
      strncpy(source, source_crs, sizeof(mb_path)-1);
      source[sizeof(mb_path)-1] = 0;
    }
  }
  else if (strncmp(source_crs, "LTM", 3) == 0) {
    double lon_origin, lat_origin;
    int n = sscanf(source_crs, "LTM%lf/%lf", &lon_origin, &lat_origin);
    if (n == 2 && fabs(lon_origin) <= 180.0 && fabs(lat_origin) <= 90.0) {
      sprintf(source, "+proj=tmerc +lon_0=%.9f +lat_0=%.9f +ellps=WGS84", lon_origin, lat_origin);
    }
    else {
      fprintf(stderr, "Bad definition of a local transverse mercator projection: %s\n", source_crs);
      strncpy(source, source_crs, sizeof(mb_path)-1);
      source[sizeof(mb_path)-1] = 0;
    }
  }
  else {
    strncpy(source, source_crs, sizeof(mb_path)-1);
    source[sizeof(mb_path)-1] = 0;
  }
  mb_path target;
  if (strncmp(target_crs, "epsg:", 5) == 0 || strncmp(target_crs, "EPSG:", 5) == 0) {
    strcpy(target, "EPSG:");
    strncpy(&target[5], &target_crs[5], (sizeof(mb_path) - 6));
    target[sizeof(mb_path)-1] = 0;
  }
  else if (strncmp(target_crs, "UTM", 3) == 0) {
    int utm_zone;
    char utm_ns;
    int n = sscanf(target_crs, "UTM%d%c", &utm_zone, &utm_ns);
    if (n == 2 && utm_zone > 0 && utm_zone < 61
      && (utm_ns == 'N' || utm_ns == 'n'
          || utm_ns == 'S' || utm_ns == 's')) {
      int epsg_id;
      if (utm_ns == 'N' || utm_ns == 'n') {
        epsg_id = 32600 + utm_zone;
      }
      else /* if (utm_ns == 'S' || utm_ns == 's') */ {
        epsg_id = 32700 + utm_zone;
      }
      sprintf(target, "EPSG:%4.4d", epsg_id);
    }
    else {
      strncpy(target, target_crs, sizeof(mb_path)-1);
      target[sizeof(mb_path)-1] = 0;
    }
  }
  else if (strncmp(target_crs, "LTM", 3) == 0) {
    double lon_origin, lat_origin;
    int n = sscanf(target_crs, "LTM%lf/%lf", &lon_origin, &lat_origin);
    if (n == 2 && fabs(lon_origin) <= 180.0 && fabs(lat_origin) <= 90.0) {
      sprintf(target, "+proj=tmerc +lon_0=%.9f +lat_0=%.9f +ellps=WGS84", lon_origin, lat_origin);
    }
    else {
      fprintf(stderr, "Bad definition of a local transverse mercator projection: %s\n", target_crs);
      strncpy(target, target_crs, sizeof(mb_path)-1);
      target[sizeof(mb_path)-1] = 0;
    }
  }
  else {
    strncpy(target, target_crs, sizeof(mb_path)-1);
    target[sizeof(mb_path)-1] = 0;
  }

  /* initialize the geodetic operation; an unknown coordinate reference
     system gives no operation */
  PJ *p = proj_create_crs_to_crs(PJ_DEFAULT_CTX, source, target, 0);
  *pjptr = NULL;
  if (p != NULL) {
    *pjptr = (void *) proj_normalize_for_visualization(PJ_DEFAULT_CTX, p);
    proj_destroy(p);
  }

  /* check success */
  if (*pjptr == NULL) {
    *error = MB_ERROR_BAD_PROJECTION;
    status = MB_FAILURE;
  }

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}

/*--------------------------------------------------------------------*/
int mb_proj_init(int verbose, char *target_crs, void **pjptr, int *error) {

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       target_crs: %s\n", target_crs);
  }
//fprintf(stderr, "%s:%5.5d:%s(verbose=%d, target_crs=%s)\n",
//__FILE__, __LINE__, __FUNCTION__, verbose, target_crs);

  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  // The old init function only specified the target CRS as the source CRS is
  // assumed to be longtitude, latitude in the EPSG:4326 / WGS 84 datum.
  // The target CRS is specified by the string target_crs.
  // Here we add the source CRS and call the new init function, which allows
  // transformation between arbritrarily defined CRSs.
  mb_path source_crs = "EPSG:4326";
  status = mb_proj6_init(verbose, source_crs, target_crs, pjptr,  error);

  /* check success */
  if (*pjptr == NULL) {
    *error = MB_ERROR_BAD_PROJECTION;
    status = MB_FAILURE;
  }

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_free(int verbose, void **pjptr, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)*pjptr);
  }

  /* free the projection */
  PJ *p = NULL;
  if (pjptr != NULL) {
    p = (PJ *)*pjptr;
    proj_destroy(p);
    *pjptr = NULL;
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_copy(int verbose, void *pjptr, int n, void **contexts, void **copies, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       n:          %d\n", n);
  }

  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  /* only one thread at a time may use a projection or the PROJ context it
     belongs to, so each copy gets a context of its own */
  for (int i = 0; i < n; i++) {
    contexts[i] = NULL;
    copies[i] = NULL;
    if (pjptr != NULL && status == MB_SUCCESS) {
      contexts[i] = (void *)proj_context_create();
      if (contexts[i] != NULL)
        copies[i] = (void *)proj_clone((PJ_CONTEXT *)contexts[i], (PJ *)pjptr);
      if (copies[i] == NULL)
        status = MB_FAILURE;
    }
  }

  /* all copies or none */
  if (status == MB_FAILURE) {
    mb_proj_copy_free(verbose, n, contexts, copies, error);
    *error = MB_ERROR_BAD_PROJECTION;
  }

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_copy_free(int verbose, int n, void **contexts, void **copies, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       n:          %d\n", n);
  }

  for (int i = 0; i < n; i++) {
    proj_destroy((PJ *)copies[i]);
    proj_context_destroy((PJ_CONTEXT *)contexts[i]);
    contexts[i] = NULL;
    copies[i] = NULL;
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_forward(int verbose, void *pjptr, double u, double v, double *uu, double *vv, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       u:          %f\n", u);
    fprintf(stderr, "dbg2       v:          %f\n", v);
  }

  /* do forward projection - in MB-System this is usually from lon lat in WGS84
      to easting northing in a projected coordinate system like UTM */
  if (pjptr != NULL) {
    PJ *p = (PJ *) pjptr;
    PJ_COORD c = proj_coord(u, v, 0.0, 0.0);
    c = proj_trans(p, PJ_FWD, c);
    *uu = c.v[0];
    *vv = c.v[1];
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       uu:              %f\n", *uu);
    fprintf(stderr, "dbg2       vv:              %f\n", *vv);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_inverse(int verbose, void *pjptr, double u, double v, double *uu, double *vv, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:      %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       u:          %f\n", u);
    fprintf(stderr, "dbg2       v:          %f\n", v);
  }

  /* do inverse projection - in MB-System this is usually from easting northing
      in a projected coordinate system like UTM to lon lat in WGS84 */
  if (pjptr != NULL) {
    PJ *p = (PJ *) pjptr;
    PJ_COORD c = proj_coord(u, v, 0.0, 0.0);
    c = proj_trans(p, PJ_INV, c);
    *uu = c.v[0];
    *vv = c.v[1];
  }

  /* assume success */
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       uu:              %f\n", *uu);
    fprintf(stderr, "dbg2       vv:              %f\n", *vv);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_units(int verbose, char *projection, double *meters_per_unit, char *units, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       projection:      %s\n", projection);
  }

  *meters_per_unit = 1.0;
  snprintf(units, MB_NAME_LENGTH, "meters");
  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

  /* the UTM and LTM projections made by mb_proj_init() are in meters */
  if (strncmp(projection, "UTM", 3) != 0 && strncmp(projection, "LTM", 3) != 0) {
    char definition[MB_PATH_MAXLINE + 16];
    if (strncmp(projection, "epsg:", 5) == 0)
      snprintf(definition, sizeof(definition), "EPSG:%s", &projection[5]);
    /* a PROJ string defines a coordinate reference system only with +type=crs */
    else if (strstr(projection, "proj=") != NULL && strstr(projection, "type=crs") == NULL)
      snprintf(definition, sizeof(definition), "%s +type=crs", projection);
    else
      snprintf(definition, sizeof(definition), "%s", projection);

    /* get the horizontal part of a compound or bound (+towgs84) system */
    PJ *crs = proj_create(PJ_DEFAULT_CTX, definition);
    PJ_TYPE type = crs != NULL ? proj_get_type(crs) : PJ_TYPE_UNKNOWN;
    while (type == PJ_TYPE_COMPOUND_CRS || type == PJ_TYPE_BOUND_CRS) {
      PJ *part = type == PJ_TYPE_COMPOUND_CRS ? proj_crs_get_sub_crs(PJ_DEFAULT_CTX, crs, 0)
                                              : proj_get_source_crs(PJ_DEFAULT_CTX, crs);
      proj_destroy(crs);
      crs = part;
      type = crs != NULL ? proj_get_type(crs) : PJ_TYPE_UNKNOWN;
    }

    /* the easting and northing axes have the same units */
    PJ *cs = type == PJ_TYPE_PROJECTED_CRS ? proj_crs_get_coordinate_system(PJ_DEFAULT_CTX, crs) : NULL;
    double factor = 0.0;
    const char *name = NULL;
    if (type == PJ_TYPE_GEOGRAPHIC_2D_CRS || type == PJ_TYPE_GEOGRAPHIC_3D_CRS) {
      /* longitude and latitude in degrees have no factor to meters */
      *meters_per_unit = 0.0;
      snprintf(units, MB_NAME_LENGTH, "degrees");
    }
    else if (cs != NULL && proj_cs_get_axis_info(PJ_DEFAULT_CTX, cs, 0, NULL, NULL, NULL, &factor, &name, NULL, NULL)
             && factor > 0.0) {
      *meters_per_unit = factor;
      if (factor == 1.0)
        snprintf(units, MB_NAME_LENGTH, "meters");
      else if (name != NULL && strcmp(name, "US survey foot") == 0)
        snprintf(units, MB_NAME_LENGTH, "US survey feet");
      else if (name != NULL && strcmp(name, "foot") == 0)
        snprintf(units, MB_NAME_LENGTH, "feet");
      else if (name != NULL && strlen(name) > 0 && strcmp(name, "unknown") != 0)
        snprintf(units, MB_NAME_LENGTH, "%s", name);
      else
        snprintf(units, MB_NAME_LENGTH, "units of %.9g m", factor);
    }
    else {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
    proj_destroy(cs);
    proj_destroy(crs);
  }

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       meters_per_unit: %.15g\n", *meters_per_unit);
    fprintf(stderr, "dbg2       units:           %s\n", units);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_datum_init(int verbose, char *datum, void **pjptr, char *datum_id, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       datum:           %s\n", datum);
  }

  *pjptr = NULL;
  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;
  snprintf(datum_id, MB_PATH_MAXLINE, "EPSG:4326");

  mb_path definition = "";
  if (strncmp(datum, "epsg:", 5) == 0)
    snprintf(definition, sizeof(definition), "EPSG:%s", &datum[5]);
  else
    snprintf(definition, sizeof(definition), "%s", datum);
  PJ *crs = proj_create(PJ_DEFAULT_CTX, definition);
  const PJ_TYPE type = crs != NULL ? proj_get_type(crs) : PJ_TYPE_UNKNOWN;
  if (type != PJ_TYPE_GEOGRAPHIC_2D_CRS && type != PJ_TYPE_GEOGRAPHIC_3D_CRS) {
    *error = MB_ERROR_BAD_PROJECTION;
    status = MB_FAILURE;
  }

  /* nothing to do for WGS 84, also with height or as one of its realizations */
  else if (proj_get_name(crs) == NULL || strncmp(proj_get_name(crs), "WGS 84", 6) != 0) {
    const char *authority = proj_get_id_auth_name(crs, 0);
    const char *code = proj_get_id_code(crs, 0);
    if (authority != NULL && code != NULL)
      snprintf(datum_id, MB_PATH_MAXLINE, "%s:%s", authority, code);
    else
      snprintf(datum_id, MB_PATH_MAXLINE, "%s", datum);

    /* without a known transformation PROJ would return the positions
       unchanged ("ballpark"), which must not go unnoticed */
#if PROJ_VERSION_MAJOR >= 8
    const char *const options[] = {"ALLOW_BALLPARK=NO", NULL};
#else
    const char *const *options = NULL;
#endif
    PJ *wgs84 = proj_create(PJ_DEFAULT_CTX, "EPSG:4326");
    PJ *p = wgs84 != NULL ? proj_create_crs_to_crs_from_pj(PJ_DEFAULT_CTX, wgs84, crs, NULL, options) : NULL;
    if (p != NULL)
      *pjptr = (void *)proj_normalize_for_visualization(PJ_DEFAULT_CTX, p);
    proj_destroy(p);
    proj_destroy(wgs84);
    if (*pjptr == NULL) {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
  }
  proj_destroy(crs);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)*pjptr);
    fprintf(stderr, "dbg2       datum_id:        %s\n", datum_id);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/

#endif

/*--------------------------------------------------------------------*/
/* changes of datum, with either PROJ API */
static int mb_proj_datum_trans(void *pjptr, bool forward, double *lon, double *lat, int *error) {
  /* PROJ takes longitudes from -180 to 180: the longitude returned is the one
     closest to the longitude given, so that it stays in the same range */
  const double lon_use = *lon - 360.0 * floor((*lon + 180.0) / 360.0);
  double lon_new = lon_use;
  double lat_new = *lat;
  *error = MB_ERROR_NO_ERROR;
  if (forward)
    mb_proj_forward(0, pjptr, lon_use, *lat, &lon_new, &lat_new, error);
  else
    mb_proj_inverse(0, pjptr, lon_use, *lat, &lon_new, &lat_new, error);

  /* the position is not changed where there is no transformation */
  if (!isfinite(lon_new) || !isfinite(lat_new)) {
    *error = MB_ERROR_BAD_PROJECTION;
    return (MB_FAILURE);
  }
  *lon = lon_new + 360.0 * floor((*lon - lon_new) / 360.0 + 0.5);
  *lat = lat_new;
  return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_proj_datum_forward(int verbose, void *pjptr, double *lon, double *lat, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       lon:             %f\n", *lon);
    fprintf(stderr, "dbg2       lat:             %f\n", *lat);
  }

  const int status = mb_proj_datum_trans(pjptr, true, lon, lat, error);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       lon:             %f\n", *lon);
    fprintf(stderr, "dbg2       lat:             %f\n", *lat);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_datum_inverse(int verbose, void *pjptr, double *lon, double *lat, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       lon:             %f\n", *lon);
    fprintf(stderr, "dbg2       lat:             %f\n", *lat);
  }

  const int status = mb_proj_datum_trans(pjptr, false, lon, lat, error);

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       lon:             %f\n", *lon);
    fprintf(stderr, "dbg2       lat:             %f\n", *lat);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_datum_bounds(int verbose, void *pjptr, bool forward, double bounds[4], int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       forward:         %d\n", forward);
    fprintf(stderr, "dbg2       bounds[0]:       %f\n", bounds[0]);
    fprintf(stderr, "dbg2       bounds[1]:       %f\n", bounds[1]);
    fprintf(stderr, "dbg2       bounds[2]:       %f\n", bounds[2]);
    fprintf(stderr, "dbg2       bounds[3]:       %f\n", bounds[3]);
  }

  *error = MB_ERROR_NO_ERROR;
  int status = MB_SUCCESS;

#ifndef USE_PROJ4_API
  /* outside the area of use of the datum PROJ applies a transformation made for
     some other area, so the bounds must be inside the area of use */
  PJ *crs = proj_get_target_crs(PJ_DEFAULT_CTX, (PJ *)pjptr);
  double west = 0.0, south = 0.0, east = 0.0, north = 0.0;
  if (crs != NULL && proj_get_area_of_use(PJ_DEFAULT_CTX, crs, &west, &south, &east, &north, NULL)
      && west > -1000.0) {
    const double width = east - west - 360.0 * floor((east - west) / 360.0);
    const double offset = bounds[0] - west - 360.0 * floor((bounds[0] - west) / 360.0);
    if (bounds[2] < south || bounds[3] > north
        || (width > 0.0 && offset + bounds[1] - bounds[0] > width)) {
      *error = MB_ERROR_BAD_PROJECTION;
      status = MB_FAILURE;
    }
  }
  proj_destroy(crs);
#endif

  /* transform points across the area, not only the corners, because the
     transformation of each point is chosen by its position */
  const int n = 20;
  double bounds_new[4] = {0.0, 0.0, 0.0, 0.0};
  for (int i = 0; i <= n && status == MB_SUCCESS; i++)
    for (int j = 0; j <= n && status == MB_SUCCESS; j++) {
      double lon = bounds[0] + (bounds[1] - bounds[0]) * i / n;
      double lat = bounds[2] + (bounds[3] - bounds[2]) * j / n;
      status = mb_proj_datum_trans(pjptr, forward, &lon, &lat, error);
      if (i == 0 && j == 0) {
        bounds_new[0] = bounds_new[1] = lon;
        bounds_new[2] = bounds_new[3] = lat;
      }
      bounds_new[0] = MIN(bounds_new[0], lon);
      bounds_new[1] = MAX(bounds_new[1], lon);
      bounds_new[2] = MIN(bounds_new[2], lat);
      bounds_new[3] = MAX(bounds_new[3], lat);
    }
  if (status == MB_SUCCESS)
    for (int i = 0; i < 4; i++)
      bounds[i] = bounds_new[i];

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       bounds[0]:       %f\n", bounds[0]);
    fprintf(stderr, "dbg2       bounds[1]:       %f\n", bounds[1]);
    fprintf(stderr, "dbg2       bounds[2]:       %f\n", bounds[2]);
    fprintf(stderr, "dbg2       bounds[3]:       %f\n", bounds[3]);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
int mb_proj_missing_files(int verbose, char *projection, void *pjptr, double bounds[4], char *message, int *error) {
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
    fprintf(stderr, "dbg2       projection:      %s\n", projection);
    fprintf(stderr, "dbg2       pjptr:           %p\n", (void *)pjptr);
    fprintf(stderr, "dbg2       bounds[0]:       %f\n", bounds[0]);
    fprintf(stderr, "dbg2       bounds[1]:       %f\n", bounds[1]);
    fprintf(stderr, "dbg2       bounds[2]:       %f\n", bounds[2]);
    fprintf(stderr, "dbg2       bounds[3]:       %f\n", bounds[3]);
  }

  message[0] = '\0';
  *error = MB_ERROR_NO_ERROR;
  const int status = MB_SUCCESS;

  /* PROJ says nothing if it lacks a file for the best conversion and takes another
     one; the functions that can tell it exist from PROJ 7.1 on. The UTM and LTM
     projections made by mb_proj_init() are in WGS84 */
#if !defined(USE_PROJ4_API) && (PROJ_VERSION_MAJOR > 7 || (PROJ_VERSION_MAJOR == 7 && PROJ_VERSION_MINOR >= 1))
  if (strncmp(projection, "UTM", 3) != 0 && strncmp(projection, "LTM", 3) != 0) {
    /* the coordinate system, defined as in mb_proj_units() */
    char definition[MB_PATH_MAXLINE + 16];
    if (strncmp(projection, "epsg:", 5) == 0)
      snprintf(definition, sizeof(definition), "EPSG:%s", &projection[5]);
    else if (strstr(projection, "proj=") != NULL && strstr(projection, "type=crs") == NULL)
      snprintf(definition, sizeof(definition), "%s +type=crs", projection);
    else
      snprintf(definition, sizeof(definition), "%s", projection);

    /* a context of its own, so that PROJ prints no errors about missing files */
    PJ_CONTEXT *context = proj_context_create();
    proj_log_level(context, PJ_LOG_NONE);
    PJ *wgs84 = proj_create(context, "EPSG:4326");
    PJ *crs = proj_create(context, definition);
    const PJ_TYPE type = crs != NULL ? proj_get_type(crs) : PJ_TYPE_UNKNOWN;

    /* list all conversions, also those that need a missing file; pjptr is NULL if
       mb_proj_datum_init() failed, and only for a geographic system can the
       reason be a missing file */
    PJ_OPERATION_FACTORY_CONTEXT *factory = NULL;
    PJ_OBJ_LIST *list = NULL;
    if (wgs84 != NULL && crs != NULL
        && (pjptr != NULL || type == PJ_TYPE_GEOGRAPHIC_2D_CRS || type == PJ_TYPE_GEOGRAPHIC_3D_CRS))
      factory = proj_create_operation_factory_context(context, NULL);
    if (factory != NULL) {
      proj_operation_factory_context_set_spatial_criterion(context, factory, PROJ_SPATIAL_CRITERION_PARTIAL_INTERSECTION);
      proj_operation_factory_context_set_grid_availability_use(context, factory, PROJ_GRID_AVAILABILITY_KNOWN_AVAILABLE);
      list = proj_create_operations(context, wgs84, crs, factory);
    }

    /* look at points across the area, because the conversion of each point is
       chosen by its position */
    mb_path files = "";
    int num_files = 0;
    bool more_files = false;
    bool converted = false;
    double accuracy = 0.0;
    double accuracy_best = 0.0;
    const int n = 20;
    for (int i = 0; i <= n && list != NULL; i++)
      for (int j = 0; j <= n; j++) {
        double lon = bounds[0] + (bounds[1] - bounds[0]) * i / n;
        lon -= 360.0 * floor((lon + 180.0) / 360.0);
        const double lat = bounds[2] + (bounds[3] - bounds[2]) * j / n;
        const int suggested = proj_get_suggested_operation(context, list, PJ_FWD, proj_coord(lat, lon, 0.0, 0.0));
        PJ *best = suggested >= 0 ? proj_list_get(context, list, suggested) : NULL;
        const int num_grids = best != NULL ? proj_coordoperation_get_grid_used_count(context, best) : 0;
        bool missing = false;
        for (int k = 0; k < num_grids; k++) {
          const char *url = NULL;
          int available = 1;
          proj_coordoperation_get_grid_used(context, best, k, NULL, NULL, NULL, &url, NULL, NULL, &available);

          /* the address of a file ends with its name; a file that projsync does
             not know (one of the user) has no address */
          const char *name = url != NULL && !available ? strrchr(url, '/') : NULL;
          if (name != NULL) {
            missing = true;
            mb_path line = "";
            snprintf(line, sizeof(line), "     projsync --file %s\n", &name[1]);
            if (strstr(files, line) == NULL) {
              if (strlen(files) + strlen(line) < sizeof(files)) {
                strcat(files, line);
                num_files++;
              }
              else
                more_files = true;
            }
          }
        }

        /* the worst accuracy in the area, or -1 if it is not known everywhere */
        if (missing) {
          double x = HUGE_VAL;
          double y = HUGE_VAL;
          double used = -1.0;
          mb_proj_forward(0, pjptr, lon, lat, &x, &y, error);
          if (isfinite(x)) {
            converted = true;
            used = proj_pj_info((PJ *)pjptr).accuracy;
          }
          const double used_best = proj_coordoperation_get_accuracy(context, best);
          accuracy = accuracy < 0.0 || used < 0.0 ? -1.0 : MAX(accuracy, used);
          accuracy_best = accuracy_best < 0.0 || used_best < 0.0 ? -1.0 : MAX(accuracy_best, used_best);
        }
        proj_destroy(best);
      }

    if (num_files > 0) {
      char instead[128] = "There is no other conversion.";
      if (converted) {
        char than[64] = "";
        if (accuracy_best >= 0.0)
          snprintf(than, sizeof(than), accuracy < 0.0 ? ", that of the best one is %g m" : ", the best one to %g m", accuracy_best);
        if (accuracy < 0.0)
          snprintf(instead, sizeof(instead), "The accuracy of the conversion used instead is not known%s.", than);
        else
          snprintf(instead, sizeof(instead), "The conversion used instead is accurate to %g m%s.", accuracy, than);
      }
      snprintf(message, MB_COMMENT_MAXLINE,
               "Warning: The PROJ library lacks %s%d file%s for the best conversion between WGS84 and %s in this area.\n"
               "%s\n"
               "Get the missing file%s with:\n"
               "%s"
               "See PROJ GRID FILES in the manual page of mbgrid.\n",
               more_files ? "more than " : "", num_files, num_files == 1 ? "" : "s", projection, instead,
               num_files == 1 ? "" : "s", files);
    }

    proj_list_destroy(list);
    proj_operation_factory_context_destroy(factory);
    proj_destroy(crs);
    proj_destroy(wgs84);
    proj_context_destroy(context);
  }
#endif

  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       message:         %s\n", message);
    fprintf(stderr, "dbg2       error:           %d\n", *error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       status:          %d\n", status);
  }

  return (status);
}
/*--------------------------------------------------------------------*/
