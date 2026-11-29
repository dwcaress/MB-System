/*--------------------------------------------------------------------
 *    The MB-system:	mbsys_simradek.c	29/11/2026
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
 * mbsys_simradek.c includes the functions used to insert data into and
 * extract data out of the structures used to store water column data of
 * Simrad and Kongsberg single beam echosounders (EK60, EK80, EA640, EA440,
 * ES60, ES70, ES80) recorded in *.raw files.
 * The formats associated with this i/o module are:
 *      MBF_SIMEKRAW : MBIO ID 177
 *
 * The volume backscattering strength follows the Kongsberg EK60 and EK80
 * reference manuals as implemented in echopype (calibrate_ek.py):
 *   Sv = Pr + 20 log10(r') + 2 alpha r'
 *        - 10 log10(Pt lambda^2 c tau / (32 pi^2)) - 2 G - psi - 2 Sa
 * with lambda = c / f, G and Sa the table values of the pulse duration
 * nearest the ping's, psi the equivalent beam angle and tau the nominal pulse
 * duration (EK60 and GPT channels) or the effective pulse duration of the
 * transmit pulse passed through the file's filters (other EK80 channels,
 * the nominal one if the filters are missing). The range r = n dt c / 2 of
 * sample n is moved for the time-varied gain: r' = r - dt c (two samples)
 * for EK60 and GPT channels, r' = r - c tau_nominal / 4 for the others.
 * Samples with r' below a quarter of a sample range (the first samples)
 * use that range; echopype gives no value where r' <= 0 and pyEcholab a
 * range of 1e-20 m.
 * GPT channels in EK80 files get only the two-sample shift, as in
 * pyEcholab; echopype 0.12 subtracts both shifts there.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_simradek.h"

/* default receiver sampling frequencies (Hz) by transceiver type, as in echopype */
static const struct {
	const char *type;
	double fs;
} mbsys_simradek_default_fs[] = {
    {"GPT", 500000.0},     {"SBT", 50000.0},       {"WBAT", 1500000.0}, {"WBT TUBE", 1500000.0},
    {"WBT MINI", 1500000.0}, {"WBT HP", 187500.0}, {"WBT LF", 93750.0}, {"WBT", 1500000.0},
};

/*--------------------------------------------------------------------*/
static void mbsys_simradek_free_arrays(int verbose, struct mbsys_simradek_struct *store, int *error) {
	for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++) {
		if (store->ping[i].power != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&store->ping[i].power, error);
		store->ping[i].power_alloc = 0;
		if (store->ping[i].angles != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&store->ping[i].angles, error);
		store->ping[i].angles_alloc = 0;
		if (store->ping[i].sectors != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&store->ping[i].sectors, error);
		store->ping[i].sectors_alloc = 0;
		for (int k = 0; k < 2; k++) {
			if (store->channel[i].filter[k] != NULL)
				mb_freed(verbose, __FILE__, __LINE__, (void **)&store->channel[i].filter[k], error);
			store->channel[i].filter_alloc[k] = 0;
		}
		if (store->channel[i].replica != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&store->channel[i].replica, error);
		store->channel[i].replica_alloc = 0;
		store->channel[i].nreplica = 0;
		if (store->channel[i].par != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&store->channel[i].par, error);
		store->channel[i].par_alloc = 0;
		store->channel[i].npar = 0;
	}
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	/* allocate memory for data structure */
	const int status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mbsys_simradek_struct), store_ptr, error);

	/* initialize everything */
	if (status == MB_SUCCESS) {
		struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)*store_ptr;
		memset(store, 0, sizeof(struct mbsys_simradek_struct));
		store->kind = MB_DATA_NONE;
		store->family = MBSYS_SIMRADEK_FAMILY_UNKNOWN;
		store->value = MBSYS_SIMRADEK_VALUE_SV;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)*store_ptr);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)*store_ptr);
	}

	/* deallocate the sample and filter arrays, then the data structure */
	if (*store_ptr != NULL)
		mbsys_simradek_free_arrays(verbose, (struct mbsys_simradek_struct *)*store_ptr, error);
	const int status = mb_freed(verbose, __FILE__, __LINE__, (void **)store_ptr, error);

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
int mbsys_simradek_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss,
                              int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	/* one bathymetry value per channel */
	*nbath = (*kind == MB_DATA_DATA) ? store->nchannels : 0;
	*namp = 0;
	*nss = 0;

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
		fprintf(stderr, "dbg2       nbath:      %d\n", *nbath);
		fprintf(stderr, "dbg2        namp:      %d\n", *namp);
		fprintf(stderr, "dbg2        nss:       %d\n", *nss);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_sonartype(int verbose, void *mbio_ptr, void *store_ptr, int *sonartype, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	*sonartype = MB_TOPOGRAPHY_TYPE_ECHOSOUNDER;
	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       sonartype:  %d\n", *sonartype);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                           double *navlon, double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss,
                           char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack,
                           double *ss, double *ssacrosstrack, double *ssalongtrack, char *comment, int *error) {
	(void)amp;
	(void)ss;
	(void)ssacrosstrack;
	(void)ssalongtrack;
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		*time_d = store->time_d;
		mb_get_date(verbose, *time_d, time_i);
		*navlon = store->longitude;
		*navlat = store->latitude;
		*speed = store->speed;
		*heading = store->heading;

		/* one bottom depth per channel below the transducer */
		*nbath = store->nchannels;
		*namp = 0;
		*nss = 0;
		for (int i = 0; i < *nbath; i++) {
			beamflag[i] = store->beamflag[i];
			bath[i] = store->bath[i];
			bathacrosstrack[i] = 0.0;
			bathalongtrack[i] = 0.0;
		}
		*error = MB_ERROR_NO_ERROR;
	}

	/* extract comment from structure */
	else if (*kind == MB_DATA_COMMENT) {
		strncpy(comment, store->comment, MB_COMMENT_MAXLINE - 1);
		comment[MB_COMMENT_MAXLINE - 1] = '\0';
		*error = MB_ERROR_NO_ERROR;
	}

	/* deal with other record type */
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind == MB_DATA_DATA) {
		fprintf(stderr, "dbg2       time_d:        %f\n", *time_d);
		fprintf(stderr, "dbg2       longitude:     %f\n", *navlon);
		fprintf(stderr, "dbg2       latitude:      %f\n", *navlat);
		fprintf(stderr, "dbg2       speed:         %f\n", *speed);
		fprintf(stderr, "dbg2       heading:       %f\n", *heading);
		fprintf(stderr, "dbg2       nbath:         %d\n", *nbath);
		for (int i = 0; i < *nbath; i++)
			fprintf(stderr, "dbg2       beam:%d  flag:%3d  bath:%f\n", i, beamflag[i], bath[i]);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon,
                          double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag,
                          double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                          double *ssacrosstrack, double *ssalongtrack, char *comment, int *error) {
	(void)time_i;
	(void)namp;
	(void)nss;
	(void)amp;
	(void)bathacrosstrack;
	(void)bathalongtrack;
	(void)ss;
	(void)ssacrosstrack;
	(void)ssalongtrack;
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       kind:       %d\n", kind);
		fprintf(stderr, "dbg2       time_d:     %f\n", time_d);
		fprintf(stderr, "dbg2       nbath:      %d\n", nbath);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* insert data in structure (in memory only: this format is read only) */
	store->kind = kind;
	if (kind == MB_DATA_DATA) {
		store->time_d = time_d;
		store->longitude = navlon;
		store->latitude = navlat;
		store->speed = speed;
		store->heading = heading;
		for (int i = 0; i < nbath && i < store->nchannels; i++) {
			store->beamflag[i] = beamflag[i];
			store->bath[i] = bath[i];
		}
	}
	else if (kind == MB_DATA_COMMENT) {
		strncpy(store->comment, comment, MBSYS_SIMRADEK_COMMENT_LENGTH - 1);
		store->comment[MBSYS_SIMRADEK_COMMENT_LENGTH - 1] = '\0';
	}

	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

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
int mbsys_simradek_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes,
                          double *angles, double *angles_forward, double *angles_null, double *heave,
                          double *alongtrack_offset, double *draft, double *ssv, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* vertical beams: the two-way travel time to the bottom of each channel */
	if (*kind == MB_DATA_DATA) {
		*nbeams = store->nchannels;
		*draft = store->sensordepth;
		*ssv = 0.0;
		for (int i = 0; i < *nbeams; i++) {
			const struct mbsys_simradek_ping_channel *ping = &store->ping[i];
			const double c = ping->sound_speed > 0.0 ? ping->sound_speed : 1500.0;
			if (*ssv == 0.0 && ping->present)
				*ssv = c;
			ttimes[i] = (store->bath[i] > ping->transducer_depth && !mb_beam_check_flag_null(store->beamflag[i]))
			                ? 2.0 * (store->bath[i] - ping->transducer_depth) / c
			                : 0.0;
			angles[i] = 0.0;
			angles_forward[i] = 0.0;
			angles_null[i] = 0.0;
			heave[i] = 0.0;
			alongtrack_offset[i] = 0.0;
		}
		if (*ssv == 0.0)
			*ssv = 1500.0;
		*error = MB_ERROR_NO_ERROR;
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error == MB_ERROR_NO_ERROR) {
		fprintf(stderr, "dbg2       draft:      %f\n", *draft);
		fprintf(stderr, "dbg2       ssv:        %f\n", *ssv);
		fprintf(stderr, "dbg2       nbeams:     %d\n", *nbeams);
		for (int i = 0; i < *nbeams; i++)
			fprintf(stderr, "dbg2       beam %d: tt:%f\n", i, ttimes[i]);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* the bottom depths are amplitude detections of the echosounder */
	if (*kind == MB_DATA_DATA) {
		*nbeams = store->nchannels;
		for (int i = 0; i < *nbeams; i++)
			detects[i] = MB_DETECT_AMPLITUDE;
		*error = MB_ERROR_NO_ERROR;
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth,
                                    double *altitude, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* the altitude is that of the first channel with a bottom depth */
	if (*kind == MB_DATA_DATA) {
		*transducer_depth = store->sensordepth;
		*altitude = 0.0;
		for (int i = 0; i < store->nchannels; i++) {
			if (!mb_beam_check_flag_null(store->beamflag[i]) && store->bath[i] > store->sensordepth) {
				*altitude = store->bath[i] - store->sensordepth;
				break;
			}
		}
		*error = MB_ERROR_NO_ERROR;
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:              %d\n", *kind);
		fprintf(stderr, "dbg2       transducer_depth:  %f\n", *transducer_depth);
		fprintf(stderr, "dbg2       altitude:          %f\n", *altitude);
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                               double *navlon, double *navlat, double *speed, double *heading, double *draft,
                               double *roll, double *pitch, double *heave, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		*time_d = store->time_d;
		mb_get_date(verbose, *time_d, time_i);
		*navlon = store->longitude;
		*navlat = store->latitude;
		*heading = store->heading;
		*speed = store->speed;
		*draft = store->sensordepth;
		*roll = store->roll;
		*pitch = store->pitch;
		*heave = store->heave;
		*error = MB_ERROR_NO_ERROR;
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind == MB_DATA_DATA) {
		fprintf(stderr, "dbg2       time_d:        %f\n", *time_d);
		fprintf(stderr, "dbg2       longitude:     %f\n", *navlon);
		fprintf(stderr, "dbg2       latitude:      %f\n", *navlat);
		fprintf(stderr, "dbg2       speed:         %f\n", *speed);
		fprintf(stderr, "dbg2       heading:       %f\n", *heading);
		fprintf(stderr, "dbg2       draft:         %f\n", *draft);
		fprintf(stderr, "dbg2       roll:          %f\n", *roll);
		fprintf(stderr, "dbg2       pitch:         %f\n", *pitch);
		fprintf(stderr, "dbg2       heave:         %f\n", *heave);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon,
                              double navlat, double speed, double heading, double draft, double roll, double pitch,
                              double heave, int *error) {
	(void)time_i;
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       time_d:     %f\n", time_d);
		fprintf(stderr, "dbg2       navlon:     %f\n", navlon);
		fprintf(stderr, "dbg2       navlat:     %f\n", navlat);
		fprintf(stderr, "dbg2       speed:      %f\n", speed);
		fprintf(stderr, "dbg2       heading:    %f\n", heading);
		fprintf(stderr, "dbg2       draft:      %f\n", draft);
		fprintf(stderr, "dbg2       roll:       %f\n", roll);
		fprintf(stderr, "dbg2       pitch:      %f\n", pitch);
		fprintf(stderr, "dbg2       heave:      %f\n", heave);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* insert data in structure (in memory only: this format is read only) */
	if (store->kind == MB_DATA_DATA) {
		store->time_d = time_d;
		store->longitude = navlon;
		store->latitude = navlat;
		store->speed = speed;
		store->heading = heading;
		store->sensordepth = draft;
		store->roll = roll;
		store->pitch = pitch;
		store->heave = heave;
	}

	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_extract_wcdimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams,
                                        int *nsamples_max, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;
	*nbeams = 0;
	*nsamples_max = 0;

	/* the water column of a ping: one beam per channel */
	if (*kind == MB_DATA_DATA) {
		*nbeams = store->nchannels;
		for (int i = 0; i < store->nchannels; i++)
			if (store->ping[i].present && store->ping[i].count > *nsamples_max)
				*nsamples_max = store->ping[i].count;
		*error = MB_ERROR_NO_ERROR;
	}
	else {
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:         %d\n", *kind);
		fprintf(stderr, "dbg2       nbeams:       %d\n", *nbeams);
		fprintf(stderr, "dbg2       nsamples_max: %d\n", *nsamples_max);
		fprintf(stderr, "dbg2       error:        %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
double mbsys_simradek_fs(const struct mbsys_simradek_channel *channel) {
	if (channel->rx_sample_frequency > 0.0)
		return channel->rx_sample_frequency;
	const int n = (int)(sizeof(mbsys_simradek_default_fs) / sizeof(mbsys_simradek_default_fs[0]));
	for (int i = 0; i < n; i++)
		if (strcmp(channel->transceiver_type, mbsys_simradek_default_fs[i].type) == 0)
			return mbsys_simradek_default_fs[i].fs;
	return 1500000.0;
}
/*--------------------------------------------------------------------*/
/* Full convolution of n complex values x (re, im) with m complex filter
   coefficients h, keeping every decimation-th output from the first:
   returns the number of values written to y (re, im). */
static int mbsys_simradek_filter_decimate(const double *x, int n, const float *h, int m, int decimation, double *y) {
	if (decimation < 1)
		decimation = 1;
	const int nfull = n + m - 1;
	int ny = 0;
	for (int k = 0; k < nfull; k += decimation) {
		double re = 0.0;
		double im = 0.0;
		const int j0 = k - (n - 1) > 0 ? k - (n - 1) : 0;
		const int j1 = k < m - 1 ? k : m - 1;
		for (int j = j0; j <= j1; j++) {
			const double hr = h[2 * j];
			const double hi = h[2 * j + 1];
			const double xr = x[2 * (k - j)];
			const double xi = x[2 * (k - j) + 1];
			re += hr * xr - hi * xi;
			im += hr * xi + hi * xr;
		}
		y[2 * ny] = re;
		y[2 * ny + 1] = im;
		ny++;
	}
	return ny;
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_replica(int verbose, struct mbsys_simradek_channel *channel, double pulse_duration,
                           double frequency_start, double frequency_end, double slope, double fs) {
	if (channel->nfilter[0] < 1 || channel->nfilter[1] < 1 || channel->filter[0] == NULL || channel->filter[1] == NULL ||
	    !(pulse_duration > 0.0) || !(fs > 0.0))
		return 0;
	if (channel->nreplica > 0 && channel->replica_key[0] == pulse_duration && channel->replica_key[1] == frequency_start &&
	    channel->replica_key[2] == frequency_end && channel->replica_key[3] == slope && channel->replica_key[4] == fs)
		return channel->nreplica;
	channel->nreplica = 0;

	/* the transmit pulse as in echopype (tapered_chirp, after Andersen, CRIMAC):
	   floor(tau fs) samples of cos(a t^2 + b t) with Hann tapers of
	   round(2 tau fs slope) samples in all, normalised to a maximum of 1 */
	const int nsamples = (int)floor(pulse_duration * (double)(float)fs);
	if (nsamples < 2 || nsamples > 10000000)
		return 0;
	int error = MB_ERROR_NO_ERROR;
	double *y = NULL;
	double *y1 = NULL;
	double *y2 = NULL;
	const int n1 = (nsamples + channel->nfilter[0] - 1) / (channel->decimation[0] > 0 ? channel->decimation[0] : 1) + 1;
	const int n2 = (n1 + channel->nfilter[1] - 1) / (channel->decimation[1] > 0 ? channel->decimation[1] : 1) + 1;
	if (mb_mallocd(verbose, __FILE__, __LINE__, 2 * (size_t)nsamples * sizeof(double), (void **)&y, &error) != MB_SUCCESS ||
	    mb_mallocd(verbose, __FILE__, __LINE__, 2 * (size_t)n1 * sizeof(double), (void **)&y1, &error) != MB_SUCCESS ||
	    mb_mallocd(verbose, __FILE__, __LINE__, 2 * (size_t)n2 * sizeof(double), (void **)&y2, &error) != MB_SUCCESS) {
		if (y != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&y, &error);
		if (y1 != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&y1, &error);
		return 0;
	}
	const double a = M_PI * (frequency_end - frequency_start) / pulse_duration;
	const double b = 2.0 * M_PI * frequency_start;
	for (int i = 0; i < nsamples; i++) {
		const double t = i / fs;
		y[2 * i] = cos(a * t * t + b * t);
		y[2 * i + 1] = 0.0;
	}
	const int L = (int)round(pulse_duration * fs * slope * 2.0);
	if (L > 1) {
		const int nw1 = L / 2;
		const int nw2 = L - nw1;
		for (int j = 0; j < nw1 && j < nsamples; j++)
			y[2 * j] *= 0.5 * (1.0 - cos(2.0 * M_PI * j / (L - 1)));
		for (int j = 0; j < nw2 && nsamples - nw2 + j >= 0; j++)
			y[2 * (nsamples - nw2 + j)] *= 0.5 * (1.0 - cos(2.0 * M_PI * (nw1 + j) / (L - 1)));
	}
	double ymax = y[0];
	for (int i = 1; i < nsamples; i++)
		if (y[2 * i] > ymax)
			ymax = y[2 * i];
	if (ymax > 0.0)
		for (int i = 0; i < nsamples; i++)
			y[2 * i] /= ymax;

	/* WBT filter and pulse compression filter, each with its decimation */
	const int m1 = mbsys_simradek_filter_decimate(y, nsamples, channel->filter[0], channel->nfilter[0],
	                                              channel->decimation[0], y1);
	const int m2 = mbsys_simradek_filter_decimate(y1, m1, channel->filter[1], channel->nfilter[1],
	                                              channel->decimation[1], y2);
	int n = 0;
	if (m2 > 0 && (channel->replica_alloc >= 2 * m2 ||
	               mb_reallocd(verbose, __FILE__, __LINE__, 2 * (size_t)m2 * sizeof(float), (void **)&channel->replica,
	                           &error) == MB_SUCCESS)) {
		if (channel->replica_alloc < 2 * m2)
			channel->replica_alloc = 2 * m2;
		for (int i = 0; i < 2 * m2; i++)
			channel->replica[i] = (float)y2[i];
		n = m2;
	}
	else {
		channel->replica_alloc = 0;
	}
	mb_freed(verbose, __FILE__, __LINE__, (void **)&y, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&y1, &error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&y2, &error);
	channel->nreplica = n;
	channel->replica_fs = fs / ((channel->decimation[0] > 0 ? channel->decimation[0] : 1) *
	                            (double)(channel->decimation[1] > 0 ? channel->decimation[1] : 1));
	channel->replica_key[0] = pulse_duration;
	channel->replica_key[1] = frequency_start;
	channel->replica_key[2] = frequency_end;
	channel->replica_key[3] = slope;
	channel->replica_key[4] = fs;
	return n;
}
/*--------------------------------------------------------------------*/
double mbsys_simradek_tau_effective(int verbose, struct mbsys_simradek_channel *channel, double pulse_duration,
                                    double frequency_start, double frequency_end, double slope, double fs) {
	if (channel->tau_cache > 0.0 && channel->tau_cache_key[0] == pulse_duration &&
	    channel->tau_cache_key[1] == frequency_start && channel->tau_cache_key[2] == frequency_end &&
	    channel->tau_cache_key[3] == slope && channel->tau_cache_key[4] == fs)
		return channel->tau_cache;
	const int m2 = mbsys_simradek_replica(verbose, channel, pulse_duration, frequency_start, frequency_end, slope, fs);
	if (m2 < 1)
		return 0.0;
	const float *y2 = channel->replica;

	/* CW: energy of the transmit signal; FM: of its normalised autocorrelation */
	double sum = 0.0;
	double pmax = 0.0;
	if (frequency_end == frequency_start) {
		for (int i = 0; i < m2; i++) {
			const double p = (double)y2[2 * i] * y2[2 * i] + (double)y2[2 * i + 1] * y2[2 * i + 1];
			sum += p;
			if (p > pmax)
				pmax = p;
		}
	}
	else {
		double norm = 0.0;
		for (int i = 0; i < m2; i++)
			norm += (double)y2[2 * i] * y2[2 * i] + (double)y2[2 * i + 1] * y2[2 * i + 1];
		for (int lag = -(m2 - 1); lag <= m2 - 1 && norm > 0.0; lag++) {
			double re = 0.0;
			double im = 0.0;
			for (int i = 0; i < m2; i++) {
				const int j = i - lag;
				if (j < 0 || j >= m2)
					continue;
				/* y[i] conj(y[j]) */
				re += (double)y2[2 * i] * y2[2 * j] + (double)y2[2 * i + 1] * y2[2 * j + 1];
				im += (double)y2[2 * i + 1] * y2[2 * j] - (double)y2[2 * i] * y2[2 * j + 1];
			}
			const double p = (re * re + im * im) / (norm * norm);
			sum += p;
			if (p > pmax)
				pmax = p;
		}
	}
	const double tau = (pmax > 0.0 && channel->replica_fs > 0.0) ? sum / (pmax * channel->replica_fs) : 0.0;
	channel->tau_cache = tau;
	channel->tau_cache_key[0] = pulse_duration;
	channel->tau_cache_key[1] = frequency_start;
	channel->tau_cache_key[2] = frequency_end;
	channel->tau_cache_key[3] = slope;
	channel->tau_cache_key[4] = fs;
	return tau;
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_par(const struct mbsys_simradek_channel *channel, int column, double f, double *value) {
	const int n = channel->npar;
	const double *par = channel->par;
	if (n < 1 || par == NULL || column < 1 || column >= MBSYS_SIMRADEK_NPAR)
		return false;
	for (int i = 0; i + 1 < n; i++) {
		const double f0 = par[i * MBSYS_SIMRADEK_NPAR], f1 = par[(i + 1) * MBSYS_SIMRADEK_NPAR];
		if (f >= f0 && f <= f1 && f1 > f0) {
			const double w = (f - f0) / (f1 - f0);
			*value = par[i * MBSYS_SIMRADEK_NPAR + column] * (1.0 - w) + par[(i + 1) * MBSYS_SIMRADEK_NPAR + column] * w;
			return true;
		}
	}
	if (n == 1 && f == par[0]) {
		*value = par[column];
		return true;
	}
	return false;
}
/*--------------------------------------------------------------------*/
/* True for channels with EK60 style hardware (EK60 files, GPT transceivers). */
static bool mbsys_simradek_is_gpt(const struct mbsys_simradek_struct *store, const struct mbsys_simradek_channel *channel) {
	return store->family == MBSYS_SIMRADEK_FAMILY_EK60 || strncmp(channel->transceiver_type, "GPT", 3) == 0;
}
/*--------------------------------------------------------------------*/
/* Phase of a times the conjugate of b, in degrees. */
static double mbsys_simradek_phase(double ar, double ai, double br, double bi) {
	return atan2(ai * br - ar * bi, ar * br + ai * bi) * 180.0 / M_PI;
}
/* The physical split-beam angles (deg) of the samples of a CW ping channel, as echopype and
   pyEcholab compute them: from the angle bytes of power data (electrical angle = byte x 180 / 128),
   or from the phases between the halves of a 4-sector transducer, or between the sectors of a
   3-sector one (with or without a centre element); then electrical / sensitivity - offset.
   False when the channel has no angles. */
static bool mbsys_simradek_angles(const struct mbsys_simradek_channel *channel,
                                  const struct mbsys_simradek_ping_channel *ping, bool along, float *out) {
	double sensitivity = along ? channel->angle_sensitivity_alongship : channel->angle_sensitivity_athwartship;
	double offset = along ? channel->angle_offset_alongship : channel->angle_offset_athwartship;
	if (ping->pulse_form != MBSYS_SIMRADEK_PULSE_CW) {
		/* FM: the compressed sectors; the sensitivity scaled to the centre frequency, the offset
		   from the broadband calibration there if the transducer has one (echopype) */
		const double fc = 0.5 * (ping->frequency + ping->frequency_end);
		if (!ping->compressed || !(fc > 0.0) || !(channel->frequency > 0.0))
			return false;
		sensitivity *= fc / channel->frequency;
		double value;
		if (mbsys_simradek_par(channel, along ? MBSYS_SIMRADEK_PAR_OFFSET_ALONG : MBSYS_SIMRADEK_PAR_OFFSET_ATHWART, fc,
		                       &value))
			offset = value;
	}
	if (!(sensitivity > 0.0) || ping->count <= 0)
		return false;
	if (ping->angle_count == ping->count && ping->angles != NULL) {
		for (int k = 0; k < ping->count; k++)
			out[k] = (float)(ping->angles[2 * k + (along ? 1 : 0)] * (180.0 / 128.0) / sensitivity - offset);
		return true;
	}
	const int n = ping->nsectors;
	const int type = channel->beam_type;
	const bool four = type == 1 && n == 4;
	const bool three = (type == 17 && n >= 3) || ((type == 49 || type == 65 || type == 81) && n >= 4);
	if (ping->sectors == NULL || (!four && !three))
		return false;
	for (int k = 0; k < ping->count; k++) {
		const float *s = &ping->sectors[(size_t)k * n * 2];
		double e;
		if (four) {
			/* sectors 0 to 3: fore = 2 + 3, aft = 0 + 1, starboard = 0 + 3, port = 1 + 2 */
			e = along ? mbsys_simradek_phase(s[4] + s[6], s[5] + s[7], s[0] + s[2], s[1] + s[3])
			          : mbsys_simradek_phase(s[0] + s[6], s[1] + s[7], s[2] + s[4], s[3] + s[5]);
		}
		else {
			/* starboard, port, fore; with a centre element (sector 3) added to each */
			const double c_re = type == 17 ? 0.0 : s[6], c_im = type == 17 ? 0.0 : s[7];
			const double fac1 = mbsys_simradek_phase(s[4] + c_re, s[5] + c_im, s[0] + c_re, s[1] + c_im);
			const double fac2 = mbsys_simradek_phase(s[4] + c_re, s[5] + c_im, s[2] + c_re, s[3] + c_im);
			e = along ? (fac1 + fac2) / sqrt(3.0) : fac2 - fac1;
		}
		out[k] = (float)(e / sensitivity - offset);
	}
	return true;
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_extract_wc(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int nsamples_alloc, int *kind,
                              int time_i[7], double *time_d, int *nbeams, int *nsamples_max, int *swath,
                              double *angle_across, double *angle_along, double *sample_interval, double *soundspeed,
                              int *start_sample, int *nsamples, double *detect_sample, float *amplitude, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:        %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:         %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:      %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       nbeams_alloc:   %d\n", nbeams_alloc);
		fprintf(stderr, "dbg2       nsamples_alloc: %d\n", nsamples_alloc);
	}

	/* get data structure pointer */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	if (*kind == MB_DATA_DATA) {
		*time_d = store->time_d;
		mb_get_date(verbose, *time_d, time_i);
		*nbeams = store->nchannels;
		*nsamples_max = 0;
		for (int i = 0; i < store->nchannels; i++)
			if (store->ping[i].present && store->ping[i].count > *nsamples_max)
				*nsamples_max = store->ping[i].count;

		/* the caller's arrays must be large enough */
		if (*nbeams > nbeams_alloc || *nsamples_max > nsamples_alloc) {
			status = MB_FAILURE;
			*error = MB_ERROR_BAD_PARAMETER;
		}
		else {
			for (int i = 0; i < store->nchannels; i++) {
				struct mbsys_simradek_channel *channel = &store->channel[i];
				const struct mbsys_simradek_ping_channel *ping = &store->ping[i];
				const double c = ping->sound_speed > 0.0 ? ping->sound_speed : 1500.0;
				const double dt = ping->sample_interval;
				swath[i] = 0;
				angle_across[i] = 0.0;
				angle_along[i] = 0.0;
				sample_interval[i] = dt;
				soundspeed[i] = c;
				start_sample[i] = ping->present ? ping->offset : 0;
				nsamples[i] = ping->present ? ping->count : 0;
				detect_sample[i] = 0.0;
				if (!ping->present || ping->count <= 0)
					continue;
				if (store->bath[i] > ping->transducer_depth && !mb_beam_check_flag_null(store->beamflag[i]) && dt > 0.0)
					detect_sample[i] = (store->bath[i] - ping->transducer_depth) / (0.5 * dt * c);
				float *beam_amplitude = &amplitude[(size_t)i * (size_t)nsamples_alloc];

				/* split-beam angles, where the data have them */
				if (store->value == MBSYS_SIMRADEK_VALUE_ALONG || store->value == MBSYS_SIMRADEK_VALUE_ATHWART) {
					if (!mbsys_simradek_angles(channel, ping, store->value == MBSYS_SIMRADEK_VALUE_ALONG, beam_amplitude))
						nsamples[i] = 0;
					continue;
				}

				/* received power, or Sv or TS of CW and pulse compressed FM pulses */
				const bool fm = ping->pulse_form != MBSYS_SIMRADEK_PULSE_CW;
				if (store->value == MBSYS_SIMRADEK_VALUE_PR || (fm && !ping->compressed) || !(dt > 0.0) ||
				    !(ping->transmit_power > 0.0) || !(channel->frequency > 0.0)) {
					for (int k = 0; k < ping->count; k++)
						beam_amplitude[k] = ping->power[k];
					continue;
				}
				if (fm) {
					/* FM at the centre frequency, as echopype: the gain from the broadband calibration
					   (else the table), less the beam pattern term B of the angle offsets and beam widths;
					   the equivalent beam angle scaled to it; the effective pulse duration of the
					   replica's autocorrelation; no Sa */
					const double fc = 0.5 * (ping->frequency + ping->frequency_end);
					double gain = 0.0;
					if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_GAIN, fc, &gain)) {
						double dmin = 0.0;
						for (int j = 0; j < channel->ntable; j++) {
							const double d = fabs(channel->pulse_table[j] - ping->pulse_duration);
							if (j == 0 || d < dmin) {
								dmin = d;
								gain = channel->gain_table[j];
							}
						}
					}
					double bw_along, bw_athwart, off_along, off_athwart;
					if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_BEAMWIDTH_ALONG, fc, &bw_along))
						bw_along = channel->beamwidth_alongship * channel->frequency / fc;
					if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_BEAMWIDTH_ATHWART, fc, &bw_athwart))
						bw_athwart = channel->beamwidth_athwartship * channel->frequency / fc;
					if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_OFFSET_ALONG, fc, &off_along))
						off_along = channel->angle_offset_alongship;
					if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_OFFSET_ATHWART, fc, &off_athwart))
						off_athwart = channel->angle_offset_athwartship;
					const double fa = bw_along > 0.0 ? pow(fabs(off_along) / (0.5 * bw_along), 2.0) : 0.0;
					const double fb = bw_athwart > 0.0 ? pow(fabs(off_athwart) / (0.5 * bw_athwart), 2.0) : 0.0;
					const double B = 0.5 * 6.0206 * (fa + fb - 0.18 * fa * fb);
					const double tau = mbsys_simradek_tau_effective(verbose, channel, ping->pulse_duration, ping->frequency,
					                                                ping->frequency_end, ping->slope,
					                                                mbsys_simradek_fs(channel));
					if (!(tau > 0.0)) {
						for (int k = 0; k < ping->count; k++)
							beam_amplitude[k] = ping->power[k];
						continue;
					}
					const double lambda = c / fc;
					const double psi = channel->equivalent_beam_angle + 20.0 * log10(channel->frequency / fc);
					const bool ts = store->value == MBSYS_SIMRADEK_VALUE_TS;
					const double constant =
					    ts ? 10.0 * log10(ping->transmit_power * lambda * lambda / (16.0 * M_PI * M_PI)) + 2.0 * (gain - B)
					       : 10.0 * log10(ping->transmit_power * lambda * lambda * c / (32.0 * M_PI * M_PI)) +
					             2.0 * (gain - B) + 10.0 * log10(tau) + psi;
					const double spreading = ts ? 40.0 : 20.0;
					const double tvg_shift = 0.25 * c * ping->pulse_duration;
					const double rmin = 0.25 * dt * c;
					for (int k = 0; k < ping->count; k++) {
						double r = (ping->offset + k) * 0.5 * dt * c - tvg_shift;
						if (r < rmin)
							r = rmin;
						beam_amplitude[k] =
						    (float)(ping->power[k] + spreading * log10(r) + 2.0 * ping->absorption * r - constant);
					}
					continue;
				}

				/* gain and Sa correction of the nearest pulse duration of the tables */
				double gain = 0.0;
				double sa = 0.0;
				double dmin = 0.0;
				for (int j = 0; j < channel->ntable; j++) {
					const double d = fabs(channel->pulse_table[j] - ping->pulse_duration);
					if (j == 0 || d < dmin) {
						dmin = d;
						gain = channel->gain_table[j];
						sa = channel->sa_table[j];
					}
				}

				/* nominal pulse duration for EK60 style hardware, else the effective one */
				const bool gpt = mbsys_simradek_is_gpt(store, channel);
				double tau = ping->pulse_duration;
				if (!gpt) {
					const double tau_eff = mbsys_simradek_tau_effective(verbose, channel, ping->pulse_duration,
					                                                    channel->frequency, channel->frequency, ping->slope,
					                                                    mbsys_simradek_fs(channel));
					if (tau_eff > 0.0)
						tau = tau_eff;
				}
				const double lambda = c / channel->frequency;
				const bool ts = store->value == MBSYS_SIMRADEK_VALUE_TS;
				/* Sv: 20 log r and the volume terms; TS: 40 log r, no pulse duration, beam angle or Sa */
				const double constant =
				    ts ? 10.0 * log10(ping->transmit_power * lambda * lambda / (16.0 * M_PI * M_PI)) + 2.0 * gain
				       : 10.0 * log10(ping->transmit_power * lambda * lambda * c * tau / (32.0 * M_PI * M_PI)) +
				             2.0 * gain + channel->equivalent_beam_angle + 2.0 * sa;
				const double spreading = ts ? 40.0 : 20.0;
				const double tvg_shift = gpt ? dt * c : 0.25 * c * ping->pulse_duration;
				const double rmin = 0.25 * dt * c;
				for (int k = 0; k < ping->count; k++) {
					double r = (ping->offset + k) * 0.5 * dt * c - tvg_shift;
					if (r < rmin)
						r = rmin;
					beam_amplitude[k] =
					    (float)(ping->power[k] + spreading * log10(r) + 2.0 * ping->absorption * r - constant);
				}
			}
			*error = MB_ERROR_NO_ERROR;
		}
	}
	else if (*kind == MB_DATA_COMMENT) {
		status = MB_FAILURE;
		*error = MB_ERROR_COMMENT;
	}
	else {
		status = MB_FAILURE;
		*error = MB_ERROR_OTHER;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:         %d\n", *kind);
		fprintf(stderr, "dbg2       nbeams:       %d\n", *nbeams);
		fprintf(stderr, "dbg2       nsamples_max: %d\n", *nsamples_max);
	}
	if (verbose >= 2 && status == MB_SUCCESS) {
		fprintf(stderr, "dbg2       time_d:       %f\n", *time_d);
		for (int i = 0; i < *nbeams; i++)
			fprintf(stderr, "dbg2       beam:%d sample_interval:%g soundspeed:%f start_sample:%d nsamples:%d detect_sample:%f\n",
			        i, sample_interval[i], soundspeed[i], start_sample[i], nsamples[i], detect_sample[i]);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:        %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Copy n floats (n2 for filters: 2 per coefficient) into an array of copy,
   reallocated as needed. */
static int mbsys_simradek_copy_floats(int verbose, const float *from, int n, float **to, int *alloc, int *error) {
	if (n <= 0 || from == NULL)
		return MB_SUCCESS;
	if (*alloc < n) {
		*alloc = 0;
		const int status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)n * sizeof(float), (void **)to, error);
		if (status != MB_SUCCESS)
			return status;
		*alloc = n;
	}
	memcpy(*to, from, (size_t)n * sizeof(float));
	return MB_SUCCESS;
}
/*--------------------------------------------------------------------*/
int mbsys_simradek_copy(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       copy_ptr:   %p\n", (void *)copy_ptr);
	}

	/* get data structure pointers */
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;
	struct mbsys_simradek_struct *copy = (struct mbsys_simradek_struct *)copy_ptr;

	/* copy everything but the arrays, keeping the copy's own arrays */
	float *power[MBSYS_SIMRADEK_MAXCHANNELS];
	int power_alloc[MBSYS_SIMRADEK_MAXCHANNELS];
	signed char *angles[MBSYS_SIMRADEK_MAXCHANNELS];
	int angles_alloc[MBSYS_SIMRADEK_MAXCHANNELS];
	float *sectors[MBSYS_SIMRADEK_MAXCHANNELS];
	int sectors_alloc[MBSYS_SIMRADEK_MAXCHANNELS];
	float *filter[MBSYS_SIMRADEK_MAXCHANNELS][2];
	int filter_alloc[MBSYS_SIMRADEK_MAXCHANNELS][2];
	float *replica[MBSYS_SIMRADEK_MAXCHANNELS];
	int replica_alloc[MBSYS_SIMRADEK_MAXCHANNELS];
	double *par[MBSYS_SIMRADEK_MAXCHANNELS];
	int par_alloc[MBSYS_SIMRADEK_MAXCHANNELS];
	for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++) {
		power[i] = copy->ping[i].power;
		power_alloc[i] = copy->ping[i].power_alloc;
		angles[i] = copy->ping[i].angles;
		angles_alloc[i] = copy->ping[i].angles_alloc;
		sectors[i] = copy->ping[i].sectors;
		sectors_alloc[i] = copy->ping[i].sectors_alloc;
		for (int k = 0; k < 2; k++) {
			filter[i][k] = copy->channel[i].filter[k];
			filter_alloc[i][k] = copy->channel[i].filter_alloc[k];
		}
		replica[i] = copy->channel[i].replica;
		replica_alloc[i] = copy->channel[i].replica_alloc;
		par[i] = copy->channel[i].par;
		par_alloc[i] = copy->channel[i].par_alloc;
	}
	*copy = *store;
	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++) {
		copy->ping[i].power = power[i];
		copy->ping[i].power_alloc = power_alloc[i];
		copy->ping[i].angles = angles[i];
		copy->ping[i].angles_alloc = angles_alloc[i];
		copy->ping[i].sectors = sectors[i];
		copy->ping[i].sectors_alloc = sectors_alloc[i];
		for (int k = 0; k < 2; k++) {
			copy->channel[i].filter[k] = filter[i][k];
			copy->channel[i].filter_alloc[k] = filter_alloc[i][k];
		}
		/* the copy makes its own replica when it needs one */
		copy->channel[i].replica = replica[i];
		copy->channel[i].replica_alloc = replica_alloc[i];
		copy->channel[i].nreplica = 0;
		copy->channel[i].par = par[i];
		copy->channel[i].par_alloc = par_alloc[i];
	}
	for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS && status == MB_SUCCESS; i++) {
		if (store->ping[i].present)
			status = mbsys_simradek_copy_floats(verbose, store->ping[i].power, store->ping[i].count, &copy->ping[i].power,
			                                    &copy->ping[i].power_alloc, error);
		if (status == MB_SUCCESS && store->ping[i].present && store->ping[i].nsectors > 0)
			status = mbsys_simradek_copy_floats(verbose, store->ping[i].sectors,
			                                    2 * store->ping[i].nsectors * store->ping[i].count, &copy->ping[i].sectors,
			                                    &copy->ping[i].sectors_alloc, error);
		if (status == MB_SUCCESS && store->ping[i].present && store->ping[i].angle_count > 0) {
			if (copy->ping[i].angles_alloc < 2 * store->ping[i].angle_count) {
				copy->ping[i].angles_alloc = 0;
				status = mb_reallocd(verbose, __FILE__, __LINE__, 2 * (size_t)store->ping[i].angle_count,
				                     (void **)&copy->ping[i].angles, error);
				if (status == MB_SUCCESS)
					copy->ping[i].angles_alloc = 2 * store->ping[i].angle_count;
			}
			if (status == MB_SUCCESS)
				memcpy(copy->ping[i].angles, store->ping[i].angles, 2 * (size_t)store->ping[i].angle_count);
		}
		for (int k = 0; k < 2 && status == MB_SUCCESS; k++)
			status = mbsys_simradek_copy_floats(verbose, store->channel[i].filter[k], 2 * store->channel[i].nfilter[k],
			                                    &copy->channel[i].filter[k], &copy->channel[i].filter_alloc[k], error);
		const int npar = store->channel[i].npar * MBSYS_SIMRADEK_NPAR;
		if (status == MB_SUCCESS && npar > 0) {
			if (copy->channel[i].par_alloc < npar) {
				copy->channel[i].par_alloc = 0;
				status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)npar * sizeof(double),
				                     (void **)&copy->channel[i].par, error);
				if (status == MB_SUCCESS)
					copy->channel[i].par_alloc = npar;
			}
			if (status == MB_SUCCESS)
				memcpy(copy->channel[i].par, store->channel[i].par, (size_t)npar * sizeof(double));
		}
	}
	if (status != MB_SUCCESS)
		copy->kind = MB_DATA_NONE;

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
int mbsys_simradek_set_value(int verbose, void *mbio_ptr, int value, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       value:      %d\n", value);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	int status = MB_SUCCESS;
	if (mb_io_ptr == NULL || mb_io_ptr->format != MBF_SIMEKRAW || value < MBSYS_SIMRADEK_VALUE_SV ||
	    value > MBSYS_SIMRADEK_VALUE_ATHWART) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_PARAMETER;
	}
	else {
		/* the reader copies save1 into each ping it reads */
		mb_io_ptr->save1 = value;
		*error = MB_ERROR_NO_ERROR;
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
int mbsys_simradek_channels(int verbose, void *mbio_ptr, void *store_ptr, int nchannels_alloc, int *nchannels,
                            char *channel_id, double *frequency, int *pulse_form, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:         %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:        %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       nchannels_alloc:  %d\n", nchannels_alloc);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;
	int status = MB_SUCCESS;
	*nchannels = 0;
	if (mb_io_ptr == NULL || mb_io_ptr->format != MBF_SIMEKRAW || store == NULL) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_PARAMETER;
	}
	else {
		*nchannels = store->nchannels;
		for (int i = 0; i < store->nchannels && i < nchannels_alloc; i++) {
			if (channel_id != NULL) {
				char *id = &channel_id[(size_t)i * MBSYS_SIMRADEK_CHANNELID_LENGTH];
				strncpy(id, store->channel[i].channel_id, MBSYS_SIMRADEK_CHANNELID_LENGTH - 1);
				id[MBSYS_SIMRADEK_CHANNELID_LENGTH - 1] = '\0';
			}
			if (frequency != NULL)
				frequency[i] = store->channel[i].frequency;
			if (pulse_form != NULL)
				pulse_form[i] = store->ping[i].pulse_form;
		}
		*error = MB_ERROR_NO_ERROR;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       nchannels:  %d\n", *nchannels);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
