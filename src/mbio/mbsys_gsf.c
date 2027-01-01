/*--------------------------------------------------------------------
 *    The MB-system:	mbsys_gsf.c	3.00	8/20/94
 *
 *    Copyright (c) 1994-2025 by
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
 * mbsys_gsf.c contains the functions for handling the data structure
 * used by MBIO functions to store data
 * from Gsf BottomChart Mark II multibeam sonar systems.
 * The data formats which are commonly used to store Gsf
 * data in files include
 *      MBF_ELUNB : MBIO ID 92
 *
 * Author:	D. W. Caress
 * Date:	March 5, 1998
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_gsf.h"

/*--------------------------------------------------------------------*/
/* largest value a GSF snippet sample of the record can hold */
static double mbsys_gsf_snippet_max(const gsfBRBIntensity *brb) {
	if (brb->bits_per_sample >= 32)
		return (double)UINT_MAX;
	if (brb->bits_per_sample == 0)
		return 0.0;
	return (double)((1u << brb->bits_per_sample) - 1u);
}
/*--------------------------------------------------------------------*/
/* true if the snippets of the record hold dB values (MBSYS_GSF_INTENSITY_DB) */
static bool mbsys_gsf_snippet_db(const gsfBRBIntensity *brb) {
	return brb != NULL && (brb->applied_corrections & MBSYS_GSF_INTENSITY_DB) != 0;
}
/*--------------------------------------------------------------------*/
/* true if the ping carries one of the R2Sonic sensor specific subrecords */
static bool mbsys_gsf_is_r2sonic(const gsfSwathBathyPing *mb_ping) {
	return mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2020_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2022_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC;
}
/*--------------------------------------------------------------------*/
/* true if the snippets of the ping hold linear magnitudes, although GSF asks for dB: the
    file marks them so (GSF_INTENSITY_LINEAR: Reson 8101 files of NOAA), or they come from an
    R2Sonic sonar (Qimera writes the samples of the sonar without that mark), and mbcopy
    --amplitude-to-db has not converted them */
static bool mbsys_gsf_snippet_linear(const gsfSwathBathyPing *mb_ping) {
	const gsfBRBIntensity *brb = mb_ping->brb_inten;
	return brb != NULL && !mbsys_gsf_snippet_db(brb)
	    && ((brb->applied_corrections & GSF_INTENSITY_LINEAR) != 0 || mbsys_gsf_is_r2sonic(mb_ping));
}
/*--------------------------------------------------------------------*/
/* true if the beam amplitudes of the ping are linear magnitudes, although GSF asks for dB
    and has no mark for them: the numbers of an R2Sonic (files written by Qimera) or Reson
    8101 sonar (files of NOAA), stored as they are (multiplier 1). Amplitudes in dB have
    decimals and with them a larger multiplier (files written by HYPACK, which carry the
    sensor id of the Reson 8101, or by mbcopy --amplitude-to-db). MB-System's own flags are
    read on R2Sonic pings only: other software uses the same bits (Reson 8101 files of NOAA). */
static bool mbsys_gsf_amplitude_linear(const gsfSwathBathyPing *mb_ping) {
	if (mb_ping->mc_amplitude != NULL || mb_ping->mr_amplitude == NULL
	    || mb_ping->scaleFactors.scaleTable[GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY - 1].multiplier != 1.0)
		return false;
	if (mbsys_gsf_is_r2sonic(mb_ping))
		return !(mb_ping->ping_flags & (MBSYS_GSF_PING_AMP_DB | MBSYS_GSF_PING_AMP_REDUCED));
	return mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8101_SPECIFIC;
}
/*--------------------------------------------------------------------*/
/* true if the ping carries the sensor specific subrecord of a Reson 8100 series sonar */
static bool mbsys_gsf_is_reson8100(const gsfSwathBathyPing *mb_ping) {
	return mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8101_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8111_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8124_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8125_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8150_SPECIFIC
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8160_SPECIFIC;
}
/*--------------------------------------------------------------------*/
/* true if the snippets of the ping are longer than the footprints of the beams, so that
    mbsys_gsf_snippet_place() has to choose the samples of each beam */
static bool mbsys_gsf_long_snippets(const gsfSwathBathyPing *mb_ping) {
	return mbsys_gsf_is_r2sonic(mb_ping) || mbsys_gsf_is_reson8100(mb_ping);
}
/*--------------------------------------------------------------------*/
#define MBSYS_GSF_R2SONIC_BEAMWIDTH 0.5              /* acrosstrack beamwidth (degrees) if none is logged */
#define MBSYS_GSF_R2SONIC_BEAMWIDTH_FREQUENCY 400.0e3 /* frequency (Hz) of the logged beamwidth */
#define MBSYS_GSF_RESON8100_BEAMWIDTH 1.5            /* acrosstrack beamwidth (degrees) if none is logged */
/* Place sample j of the snippet of beam i of an R2Sonic or Reson 8100 ping, whose sounding lies at
    across_track (m), on a flat seafloor at the depth of the beam: returns true, and the acrosstrack distance (m) from the
    sounding, if the sample lies in the footprint of the beam, false if it does not
    (water column before the echo near nadir, seafloor of other beams). The bottom
    detection sample always lies in the footprint. The snippets are stored in order of
    time on both sides. Those of R2Sonic sonars have their own sample rate, several times
    lower than the rate of the bottom detection, and the sonar logs the nominal acrosstrack
    beamwidth at 400 kHz whatever the frequency of the ping. The geometry comes from the travel
    time and acrosstrack distance, as the depth can hold a draft and tide the ping
    does not log, and mbprocess changes the draft before it inserts the sidescan. An
    acrosstrack distance measured from a point some meters beside the sonar changes
    the choice only for samples at the edges of the footprints. */
static bool mbsys_gsf_snippet_place(const gsfSwathBathyPing *mb_ping, int i, int j, double across_track, double *offset) {
	const int dj = j - (int)mb_ping->brb_inten->time_series[i].detect_sample;
	*offset = 0.0;
	if (dj == 0)
		return true;

	double sample_rate, beamwidth, c;
	if (mbsys_gsf_is_reson8100(mb_ping)) {
		const t_gsfReson8100Specific *reson = &(mb_ping->sensor_data.gsfReson8100Specific);
		sample_rate = reson->sample_rate;
		beamwidth = reson->athwart_bw > 0.0 ? reson->athwart_bw : MBSYS_GSF_RESON8100_BEAMWIDTH;
		c = reson->surface_velocity;
	}
	else {
		const t_gsfR2SonicSpecific *r2s = &(mb_ping->sensor_data.gsfR2SonicSpecific);
		sample_rate = mb_ping->brb_inten->sensor_imagery.gsfR2SonicImagerySpecific.rx_sample_rate;
		if (!(sample_rate > 0.0))
			sample_rate = r2s->rx_sample_rate;
		beamwidth = r2s->tx_beamwidth_horiz > 0.0 ? r2s->tx_beamwidth_horiz : MBSYS_GSF_R2SONIC_BEAMWIDTH;
		if (r2s->frequency > 0.0)
			beamwidth *= MBSYS_GSF_R2SONIC_BEAMWIDTH_FREQUENCY / r2s->frequency;
		c = r2s->sound_speed;
	}
	if (!(c > 0.0))
		c = 1500.0;

	if (!(sample_rate > 0.0) || mb_ping->travel_time == NULL)
		return false;
	const double range = 0.5 * c * mb_ping->travel_time[i];
	const double across = fabs(across_track);
	if (!(range > across))
		return false;
	const double vertical = sqrt(range * range - across * across);
	const double sample_range = range + 0.5 * c * dj / sample_rate;
	if (sample_range <= vertical)
		return false;
	const double distance = sqrt(sample_range * sample_range - vertical * vertical) - across;
	if (fabs(distance) > 0.5 * DTR * beamwidth * range * range / vertical)
		return false;
	*offset = across_track < 0.0 ? -distance : distance;
	return true;
}

/*--------------------------------------------------------------------*/
/* Direction across the track in which the samples of the snippet of beam i run: 1 to
    starboard, -1 to port. GSF orders the samples by increasing range and the beams from
    port to starboard. So the samples run to port where the travel times decrease from the
    beam before to the next one (on the port side, and on slopes that rise steeply to
    starboard), which is how Kongsberg sonars choose the direction, and away from the ship
    if the travel times are not known. */
static int mbsys_gsf_snippet_direction(const gsfSwathBathyPing *mb_ping, int i) {
	const double *ttime = mb_ping->travel_time;
	if (ttime == NULL || !(ttime[i] > 0.0))
		return mb_ping->across_track[i] < 0.0 ? -1 : 1;
	int before = i - 1;
	while (before >= 0 && !(ttime[before] > 0.0))
		before--;
	int next = i + 1;
	while (next < mb_ping->number_beams && !(ttime[next] > 0.0))
		next++;
	return (before < 0 || ttime[before] > ttime[i]) && (next >= mb_ping->number_beams || ttime[i] > ttime[next]) ? -1 : 1;
}
/*--------------------------------------------------------------------*/
/* Number of beams with soundings: the beam arrays of a GSF ping are optional subrecords,
    and a ping without depths or without their acrosstrack distances has none. */
static int mbsys_gsf_beams(const gsfSwathBathyPing *mb_ping) {
	return mb_ping->depth != NULL && mb_ping->across_track != NULL ? mb_ping->number_beams : 0;
}
/*--------------------------------------------------------------------*/
/* Number of beams whose depths can be recalculated: none without travel times or beam angles.
    Some files hold zeros in place of unknown beam angles: the angles of a ping with several
    beams are never all zero. */
static int mbsys_gsf_beams_with_angles(const gsfSwathBathyPing *mb_ping) {
	const int nbeams = mbsys_gsf_beams(mb_ping);
	if (mb_ping->travel_time == NULL || mb_ping->beam_angle == NULL)
		return 0;
	for (int i = 0; i < nbeams; i++)
		if (mb_ping->beam_angle[i] != 0.0)
			return nbeams;
	return nbeams == 1 ? nbeams : 0;
}
/*--------------------------------------------------------------------*/
/* Flag of a beam as it is read: if the first bit of the ping flags (GSF_IGNORE_PING) is set, the
    ping cannot be used and all of its beams are flagged. The other bits only give the reason or
    the corrections applied to the ping. */
static char mbsys_gsf_beamflag(const gsfSwathBathyPing *mb_ping, int i) {
	const char beamflag = mb_ping->beam_flags[i];
	if ((mb_ping->ping_flags & GSF_IGNORE_PING) && mb_beam_ok(beamflag))
		return mb_beam_set_flag_manual(beamflag);
	return beamflag;
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* allocate memory for data structure */
	const int status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mbsys_gsf_struct), store_ptr, error);
	memset(*store_ptr, 0, sizeof(struct mbsys_gsf_struct));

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
int mbsys_gsf_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)*store_ptr);
	}

	/* deallocate memory for data structure */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)*store_ptr;
	gsfRecords *records = &(store->records);
	gsfFree(records);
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
int mbsys_gsf_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	// gsfDataID *dataID = &(store->dataID);
	gsfRecords *records = &(store->records);

	/* get data kind */
	*kind = store->kind;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		/* get beam and pixel numbers */
		gsfSwathBathyPing *mb_ping = &(records->mb_ping);

		*nbath = mbsys_gsf_beams(mb_ping);
		if (mb_ping->mc_amplitude != NULL || mb_ping->mr_amplitude != NULL)
			*namp = *nbath;
		else
			*namp = 0;
		*nss = 0;
		if (mb_ping->brb_inten != NULL) {
			for (int i = 0; i < *nbath; i++) {
				gsfTimeSeriesIntensity *snippet = &(mb_ping->brb_inten->time_series[i]);
				(*nss) += snippet->sample_count;
			}
		}
	}
	else {
		/* get beam and pixel numbers */
		*nbath = 0;
		*namp = 0;
		*nss = 0;
	}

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
int mbsys_gsf_sonartype(int verbose, void *mbio_ptr, void *store_ptr, int *sonartype, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	// gsfDataID *dataID = &(store->dataID);
	gsfRecords *records = &(store->records);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get sonar type */
	if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_SPECIFIC            /* 102 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM12_SPECIFIC            /* 103 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM100_SPECIFIC           /* 104 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM950_SPECIFIC           /* 105 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121A_SPECIFIC          /* 106 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121_SPECIFIC           /* 107 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SASS_SPECIFIC            /* 108 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEAMAP_SPECIFIC          /* 109 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_SPECIFIC          /* 110 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1000_SPECIFIC          /* 111 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_TYPEIII_SEABEAM_SPECIFIC /* 112 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SB_AMP_SPECIFIC          /* 113 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_II_SPECIFIC       /* 114 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_8101_SPECIFIC     /* 115 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_2112_SPECIFIC    /* 116 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_ELAC_MKII_SPECIFIC       /* 117 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000_SPECIFIC          /* 118 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1002_SPECIFIC          /* 119 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM300_SPECIFIC           /* 120 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_CMP_SASS_SPECIFIC        /* 121 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8101_SPECIFIC      /* 122 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8111_SPECIFIC      /* 123 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8124_SPECIFIC      /* 124 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8125_SPECIFIC      /* 125 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8150_SPECIFIC      /* 126 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8160_SPECIFIC      /* 127 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM120_SPECIFIC           /* 128 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002_SPECIFIC          /* 129 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000D_SPECIFIC         /* 130 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002D_SPECIFIC         /* 131 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121A_SIS_SPECIFIC      /* 132 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM710_SPECIFIC           /* 133 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM302_SPECIFIC           /* 134 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM122_SPECIFIC           /* 135 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_7125_SPECIFIC      /* 138 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM2000_SPECIFIC          /* 139 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM300_RAW_SPECIFIC       /* 140 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1002_RAW_SPECIFIC      /* 141 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM2000_RAW_SPECIFIC      /* 142 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000_RAW_SPECIFIC      /* 143 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM120_RAW_SPECIFIC       /* 144 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002_RAW_SPECIFIC      /* 145 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000D_RAW_SPECIFIC     /* 146 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002D_RAW_SPECIFIC     /* 147 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121A_SIS_RAW_SPECIFIC  /* 148 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM2040_SPECIFIC          /* 149 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_DELTA_T_SPECIFIC         /* 150 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2022_SPECIFIC    /* 151 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC    /* 152 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2020_SPECIFIC    /* 153 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_TSERIES_SPECIFIC   /* 155 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC           /* 156 */
	    || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_ME70BO_SPECIFIC          /* 157 */) {
		*sonartype = MB_TOPOGRAPHY_TYPE_MULTIBEAM;
	}
	else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC /* 136 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KLEIN_5410_BSS_SPECIFIC /* 137 */) {
		*sonartype = MB_TOPOGRAPHY_TYPE_INTERFEROMETRIC;
	}
//	else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC /* 136 */
//	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KLEIN_5410_BSS_SPECIFIC /* 137 */) {
//		*sonartype = MB_TOPOGRAPHY_TYPE_SIDESCAN;
//	}
	else if (mb_ping->sensor_id == GSF_SINGLE_BEAM_SUBRECORD_ECHOTRAC_SPECIFIC        /* 201 */
	         || mb_ping->sensor_id == GSF_SINGLE_BEAM_SUBRECORD_BATHY2000_SPECIFIC    /* 202 */
	         || mb_ping->sensor_id == GSF_SINGLE_BEAM_SUBRECORD_MGD77_SPECIFIC        /* 203 */
	         || mb_ping->sensor_id == GSF_SINGLE_BEAM_SUBRECORD_BDB_SPECIFIC          /* 204 */
	         || mb_ping->sensor_id == GSF_SINGLE_BEAM_SUBRECORD_NOSHDB_SPECIFIC       /* 205 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_ECHOTRAC_SPECIFIC  /* 206 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_BATHY2000_SPECIFIC /* 207 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_MGD77_SPECIFIC     /* 208 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_BDB_SPECIFIC       /* 209 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_NOSHDB_SPECIFIC    /* 210 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_PDD_SPECIFIC       /* 211 */
	         || mb_ping->sensor_id == GSF_SWATH_BATHY_SB_SUBRECORD_NAVISOUND_SPECIFIC /* 212 */) {
		*sonartype = MB_TOPOGRAPHY_TYPE_ECHOSOUNDER;
	}
	else {
		*sonartype = MB_TOPOGRAPHY_TYPE_UNKNOWN;
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       sensor_id:  %d\n", mb_ping->sensor_id);
		fprintf(stderr, "dbg2       sonartype:  %d\n", *sonartype);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_sidescantype(int verbose, void *mbio_ptr, void *store_ptr, int *ss_type, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	// gsfDataID *dataID = &(store->dataID);
	gsfRecords *records = &(store->records);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get sidescan type */
	if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_2112_SPECIFIC || mbsys_gsf_snippet_linear(mb_ping)) {
		*ss_type = MB_SIDESCAN_LINEAR;
	}
	else {
		*ss_type = MB_SIDESCAN_LOGARITHMIC;
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       ss_type:    %d\n", *ss_type);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_amplitudetype(int verbose, void *mbio_ptr, void *store_ptr, int *amp_type, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	// gsfDataID *dataID = &(store->dataID);
	gsfRecords *records = &(store->records);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get amplitude type */
	*amp_type = mbsys_gsf_amplitude_linear(mb_ping) ? MB_AMPLITUDE_LINEAR : MB_AMPLITUDE_LOGARITHMIC;

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       amp_type:    %d\n", *amp_type);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                      double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss, char *beamflag,
                      double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                      double *ssacrosstrack, double *ssalongtrack, char *comment, int *error) {

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	// gsfDataID *dataID = &(store->dataID);
	gsfRecords *records = &(store->records);

	/* get data kind */
	*kind = store->kind;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		gsfSwathBathyPing *mb_ping = &(records->mb_ping);

		/* get time */
		*time_d = mb_ping->ping_time.tv_sec + 0.000000001 * mb_ping->ping_time.tv_nsec;
		mb_get_date(verbose, *time_d, time_i);

		/* get navigation */
		if (mb_ping->longitude != GSF_NULL_LONGITUDE)
			*navlon = mb_ping->longitude;
		else
			*navlon = 0.0;
		if (mb_ping->latitude != GSF_NULL_LATITUDE)
			*navlat = mb_ping->latitude;
		else
			*navlat = 0.0;

		/* get heading */
		if (mb_ping->heading != GSF_NULL_HEADING)
			*heading = mb_ping->heading;
		else
			*heading = 0.0;

		/* get speed */
		if (mb_ping->speed != GSF_NULL_SPEED)
			*speed = 1.852 * mb_ping->speed;
		else
			*speed = 0.0;

		/* set beamwidths in mb_io structure */
		/* const int gsfstatus = */
		gsfGetSwathBathyBeamWidths(records, &(mb_io_ptr->beamwidth_ltrack), &(mb_io_ptr->beamwidth_xtrack));

		/* if not set then use hard coded values */
		if (mb_io_ptr->beamwidth_ltrack <= 0.0 || mb_io_ptr->beamwidth_xtrack <= 0.0) {
			if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 2.67;
				mb_io_ptr->beamwidth_xtrack = 2.67;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM100_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 3.3;
				mb_io_ptr->beamwidth_xtrack = 3.3;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM950_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 3.3;
				mb_io_ptr->beamwidth_xtrack = 3.3;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121A_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.0;
				mb_io_ptr->beamwidth_xtrack = 1.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.0;
				mb_io_ptr->beamwidth_xtrack = 1.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEAMAP_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 2.0;
				mb_io_ptr->beamwidth_xtrack = 2.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.5;
				mb_io_ptr->beamwidth_xtrack = 1.5;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1000_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 3.3;
				mb_io_ptr->beamwidth_xtrack = 3.3;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_TYPEIII_SEABEAM_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 2.67;
				mb_io_ptr->beamwidth_xtrack = 2.67;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SB_AMP_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 2.0;
				mb_io_ptr->beamwidth_xtrack = 2.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_II_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.5;
				mb_io_ptr->beamwidth_xtrack = 1.5;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_8101_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.5;
				mb_io_ptr->beamwidth_xtrack = 1.5;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_2112_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 2.0;
				mb_io_ptr->beamwidth_xtrack = 2.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_ELAC_MKII_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.5;
				mb_io_ptr->beamwidth_xtrack = 2.8;
			}
			// else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_ELAC_MKII_SPECIFIC) {
			// 	mb_io_ptr->beamwidth_ltrack = 1.5;
			// 	mb_io_ptr->beamwidth_xtrack = 2.8;
			// }
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC) {
				mb_io_ptr->beamwidth_ltrack = 1.0;
				mb_io_ptr->beamwidth_xtrack = 0.1;
			}
			else {
				mb_io_ptr->beamwidth_ltrack = 2.0;
				mb_io_ptr->beamwidth_xtrack = 2.0;
			}
		}

		/* get numbers of beams and pixels */
		*nbath = mbsys_gsf_beams(mb_ping);
		if (mb_ping->mc_amplitude != NULL || mb_ping->mr_amplitude != NULL)
			*namp = *nbath;
		else
			*namp = 0;
		*nss = 0;

		/* read depth and beam location values into storage arrays */
		for (int i = 0; i < *nbath; i++) {
			/* set null beam flag if required */
			if (mb_ping->depth[i] == 0.0 && mb_ping->across_track[i] == 0.0 && mb_ping->beam_flags[i] != MB_FLAG_NULL)
				mb_ping->beam_flags[i] = MB_FLAG_NULL;

			beamflag[i] = mbsys_gsf_beamflag(mb_ping, i);
			bath[i] = mb_ping->depth[i];
			bathacrosstrack[i] = mb_ping->across_track[i];
			bathalongtrack[i] = mb_ping->along_track[i];
		}

		/* read amplitude values into storage arrays */
		if (mb_ping->mc_amplitude != NULL)
			for (int i = 0; i < *namp; i++) {
				amp[i] = mb_ping->mc_amplitude[i];
			}
		else if (mb_ping->mr_amplitude != NULL)
			for (int i = 0; i < *namp; i++) {
				amp[i] = mb_ping->mr_amplitude[i];
			}

		/* read multibeam sidescan if available */
	  double ss_spacing = 0.0; /* 0: sample rate unknown, samples placed at the sounding */
	  double ss_spacing_use = 0.0;
	  double vertical, range, beam_foot, sint;
		if (mb_ping->brb_inten != NULL) {
			/* get sample rate and raw sidescan sample size */
			if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1002_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM300_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM120_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3000D_SPECIFIC ||
			    mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM3002D_SPECIFIC) {
				ss_spacing = 750.0 / ((double)mb_ping->sensor_data.gsfEM3Specific.sample_rate);
			}
			else if ((mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM122_SPECIFIC ||
			          mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM302_SPECIFIC ||
			          mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM710_SPECIFIC ||
			          mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM2040_SPECIFIC) &&
			         mb_ping->brb_inten->sensor_imagery.gsfEM4ImagerySpecific.sampling_frequency > 0.0) {
				/* the rate of the snippets, which can be lower than that of the ping */
				ss_spacing = 750.0 / mb_ping->brb_inten->sensor_imagery.gsfEM4ImagerySpecific.sampling_frequency;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC) {
				ss_spacing = 750.0 / ((double)mb_ping->sensor_data.gsfGeoSwathPlusSpecific.sample_rate);
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_DELTA_T_SPECIFIC) {
				double sample_rate = 0.002;
				if (mb_ping->sensor_data.gsfDeltaTSpecific.sample_rate_flag)
					sample_rate = 0.0002;
				ss_spacing = 750.0 / sample_rate;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_TSERIES_SPECIFIC) {
				ss_spacing = 750.0 / ((double)mb_ping->sensor_data.gsfResonTSeriesSpecific.sample_rate);
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC) {
				ss_spacing = 750.0 / ((double)mb_ping->sensor_data.gsfKMALLSpecific.seabedImageSampleRate);
			}
			*nss = 0;
			const bool ss_db = mbsys_gsf_snippet_db(mb_ping->brb_inten);
			const bool long_snippets = mbsys_gsf_long_snippets(mb_ping);
			const double draft = mb_ping->depth_corrector != GSF_NULL_DEPTH_CORRECTOR ? mb_ping->depth_corrector : 0.0;
			for (int i = 0; i < *nbath; i++) {
				/* get pixel sample size, negative if the samples run to port (long snippets:
				    mbsys_gsf_snippet_place()) */
	      		gsfTimeSeriesIntensity *snippet = &(mb_ping->brb_inten->time_series[i]);
				vertical = fabs(mb_ping->depth[i] - draft);
				range = sqrt(vertical * vertical + bathacrosstrack[i] * bathacrosstrack[i]);
				ss_spacing_use = 0.0;
				if (!long_snippets && ss_spacing > 0.0 && range > 0.0) {
					beam_foot = range * sin(DTR * mb_io_ptr->beamwidth_xtrack) * range / vertical;
					sint = fabs(bathacrosstrack[i]) / range;
					if (sint < snippet->sample_count * ss_spacing / beam_foot)
						ss_spacing_use = beam_foot / snippet->sample_count;
					else
						ss_spacing_use = ss_spacing / sint;
					ss_spacing_use *= mbsys_gsf_snippet_direction(mb_ping, i);
				}
				for (int j = 0; j < snippet->sample_count; j++) {
					double ss_offset = 0.0;
					bool ss_placed = true;
					if (long_snippets)
						ss_placed = mbsys_gsf_snippet_place(mb_ping, i, j, bathacrosstrack[i], &ss_offset);
					else
						ss_offset = ss_spacing_use * (j - snippet->detect_sample);
          if (!mb_beam_ok(beamflag[i]) || !ss_placed)
					  ss[*nss] = MB_SIDESCAN_NULL;
          else if (snippet->samples[j] == 0 && (ss_db || long_snippets))
					  ss[*nss] = MB_SIDESCAN_NULL;
          else if (!ss_db)
					  ss[*nss] = snippet->samples[j];
          else
					  ss[*nss] = snippet->samples[j] / MBSYS_GSF_INTENSITY_DB_SCALE - MBSYS_GSF_INTENSITY_DB_OFFSET;
					ssacrosstrack[*nss] = bathacrosstrack[i] + ss_offset;
					ssalongtrack[*nss] = bathalongtrack[i];
					(*nss)++;
        }
			}
		}

		if (verbose >= 5) {
			fprintf(stderr, "\ndbg4  Data extracted by MBIO function <%s>\n", __func__);
			fprintf(stderr, "dbg4  Extracted values:\n");
			fprintf(stderr, "dbg4       kind:       %d\n", *kind);
			fprintf(stderr, "dbg4       error:      %d\n", *error);
			fprintf(stderr, "dbg4       time_i[0]:  %d\n", time_i[0]);
			fprintf(stderr, "dbg4       time_i[1]:  %d\n", time_i[1]);
			fprintf(stderr, "dbg4       time_i[2]:  %d\n", time_i[2]);
			fprintf(stderr, "dbg4       time_i[3]:  %d\n", time_i[3]);
			fprintf(stderr, "dbg4       time_i[4]:  %d\n", time_i[4]);
			fprintf(stderr, "dbg4       time_i[5]:  %d\n", time_i[5]);
			fprintf(stderr, "dbg4       time_i[6]:  %d\n", time_i[6]);
			fprintf(stderr, "dbg4       time_d:     %f\n", *time_d);
			fprintf(stderr, "dbg4       longitude:  %f\n", *navlon);
			fprintf(stderr, "dbg4       latitude:   %f\n", *navlat);
			fprintf(stderr, "dbg4       speed:      %f\n", *speed);
			fprintf(stderr, "dbg4       heading:    %f\n", *heading);
			fprintf(stderr, "dbg4       nbath:      %d\n", *nbath);
			for (int i = 0; i < *nbath; i++)
				fprintf(stderr, "dbg4       beam:%d  flag:%3d  bath:%f  acrosstrack:%f  alongtrack:%f\n", i, beamflag[i], bath[i],
				        bathacrosstrack[i], bathalongtrack[i]);
			fprintf(stderr, "dbg4        namp:     %d\n", *namp);
			for (int i = 0; i < *namp; i++)
				fprintf(stderr, "dbg4        beam:%d   amp:%f  acrosstrack:%f  alongtrack:%f\n", i, amp[i], bathacrosstrack[i],
				        bathalongtrack[i]);
		}

		/* done translating values */
	}

	/* extract comment from structure */
	else if (*kind == MB_DATA_COMMENT) {
		/* copy comment */
		if (records->comment.comment_length > 0 && records->comment.comment != NULL) {
      memset((void *)comment, 0, MB_COMMENT_MAXLINE);
		  strncpy(comment, records->comment.comment, MIN(MB_COMMENT_MAXLINE, records->comment.comment_length) - 1);
    }
		else
			comment[0] = '\0';

		if (verbose >= 4) {
			fprintf(stderr, "\ndbg4  Comment extracted by MBIO function <%s>\n", __func__);
			fprintf(stderr, "dbg4  New ping values:\n");
			fprintf(stderr, "dbg4       error:      %d\n", *error);
			fprintf(stderr, "dbg4       comment:    %s\n", comment);
		}
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind == MB_DATA_COMMENT) {
		fprintf(stderr, "dbg2       comment:     \ndbg2       %s\n", comment);
	}
	else if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind != MB_DATA_COMMENT) {
		fprintf(stderr, "dbg2       time_i[0]:     %d\n", time_i[0]);
		fprintf(stderr, "dbg2       time_i[1]:     %d\n", time_i[1]);
		fprintf(stderr, "dbg2       time_i[2]:     %d\n", time_i[2]);
		fprintf(stderr, "dbg2       time_i[3]:     %d\n", time_i[3]);
		fprintf(stderr, "dbg2       time_i[4]:     %d\n", time_i[4]);
		fprintf(stderr, "dbg2       time_i[5]:     %d\n", time_i[5]);
		fprintf(stderr, "dbg2       time_i[6]:     %d\n", time_i[6]);
		fprintf(stderr, "dbg2       time_d:        %f\n", *time_d);
		fprintf(stderr, "dbg2       longitude:     %f\n", *navlon);
		fprintf(stderr, "dbg2       latitude:      %f\n", *navlat);
		fprintf(stderr, "dbg2       speed:         %f\n", *speed);
		fprintf(stderr, "dbg2       heading:       %f\n", *heading);
	}
	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind == MB_DATA_DATA) {
		fprintf(stderr, "dbg2       nbath:      %d\n", *nbath);
		for (int i = 0; i < *nbath; i++)
			fprintf(stderr, "dbg2       beam:%d  flag:%3d  bath:%f  acrosstrack:%f  alongtrack:%f\n", i, beamflag[i], bath[i],
			        bathacrosstrack[i], bathalongtrack[i]);
		fprintf(stderr, "dbg2        namp:     %d\n", *namp);
		for (int i = 0; i < *namp; i++)
			fprintf(stderr, "dbg2       beam:%d   amp:%f  acrosstrack:%f  alongtrack:%f\n", i, amp[i], bathacrosstrack[i],
			        bathalongtrack[i]);
		fprintf(stderr, "dbg2        nss:      %d\n", *nss);
		for (int i = 0; i < *nss; i++)
			fprintf(stderr, "dbg2       pixel:%d   ss:%f  acrosstrack:%f  alongtrack:%f\n", i, ss[i], ssacrosstrack[i],
			        ssalongtrack[i]);
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon,
                     double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag, double *bath,
                     double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack,
                     double *ssalongtrack, char *comment, int *error) {
	(void)nss;  // Unused arg
	(void)ss;  // Unused arg
	(void)ssacrosstrack;  // Unused arg
	(void)ssalongtrack;  // Unused arg
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       kind:       %d\n", kind);
	}
	if (verbose >= 2 && (kind == MB_DATA_DATA || kind == MB_DATA_NAV)) {
		fprintf(stderr, "dbg2       time_i[0]:  %d\n", time_i[0]);
		fprintf(stderr, "dbg2       time_i[1]:  %d\n", time_i[1]);
		fprintf(stderr, "dbg2       time_i[2]:  %d\n", time_i[2]);
		fprintf(stderr, "dbg2       time_i[3]:  %d\n", time_i[3]);
		fprintf(stderr, "dbg2       time_i[4]:  %d\n", time_i[4]);
		fprintf(stderr, "dbg2       time_i[5]:  %d\n", time_i[5]);
		fprintf(stderr, "dbg2       time_i[6]:  %d\n", time_i[6]);
		fprintf(stderr, "dbg2       time_d:     %f\n", time_d);
		fprintf(stderr, "dbg2       navlon:     %f\n", navlon);
		fprintf(stderr, "dbg2       navlat:     %f\n", navlat);
		fprintf(stderr, "dbg2       speed:      %f\n", speed);
		fprintf(stderr, "dbg2       heading:    %f\n", heading);
	}
	if (verbose >= 2 && kind == MB_DATA_DATA) {
		fprintf(stderr, "dbg2       nbath:      %d\n", nbath);
		if (verbose >= 3)
			for (int i = 0; i < nbath; i++)
				fprintf(stderr, "dbg3       beam:%d  flag:%3d  bath:%f  acrosstrack:%f  alongtrack:%f\n", i, beamflag[i], bath[i],
				        bathacrosstrack[i], bathalongtrack[i]);
		fprintf(stderr, "dbg2       namp:       %d\n", namp);
		if (verbose >= 3)
			for (int i = 0; i < namp; i++)
				fprintf(stderr, "dbg3        beam:%d   amp:%f  acrosstrack:%f  alongtrack:%f\n", i, amp[i], bathacrosstrack[i],
				        bathalongtrack[i]);
	}
	if (verbose >= 2 && kind == MB_DATA_COMMENT) {
		fprintf(stderr, "dbg2       comment:     \ndbg2       %s\n", comment);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	gsfDataID *dataID = &(store->dataID);

	/* set data kind */
	store->kind = kind;

	int status = MB_SUCCESS;

	/* the tables of a ping have one value for each of its beams, and no room for more beams */
	if (store->kind == MB_DATA_DATA && MAX(nbath, namp) > mbsys_gsf_beams(&(records->mb_ping))) {
		status = MB_FAILURE;
		*error = MB_ERROR_DATA_NOT_INSERTED;
	}

	/* insert data in structure */
	else if (store->kind == MB_DATA_DATA) {
		dataID->recordID = GSF_RECORD_SWATH_BATHYMETRY_PING;
		gsfSwathBathyPing *mb_ping = &(records->mb_ping);

		/* get time */
		mb_ping->ping_time.tv_sec = (int)time_d;
		mb_ping->ping_time.tv_nsec = (int)(1000000000 * (time_d - mb_ping->ping_time.tv_sec));

		/* get navigation */
		if (navlon != 0.0)
			mb_ping->longitude = navlon;
		else
			mb_ping->longitude = GSF_NULL_LONGITUDE;
		if (navlat != 0.0)
			mb_ping->latitude = navlat;
		else
			mb_ping->latitude = GSF_NULL_LATITUDE;

		/* get heading */
		if (heading != 0.0)
			mb_ping->heading = heading;
		else
			mb_ping->heading = GSF_NULL_HEADING;

		/* get speed */
		if (speed != 0.0)
			mb_ping->speed = speed / 1.852;
		else
			mb_ping->speed = speed;

		/* get numbers of beams: a ping without soundings keeps the number
		    of beams of its other arrays */
		if (nbath > 0)
			mb_ping->number_beams = nbath;

		/* if ping flag set check for any unset
		    beam flags - set or unset ping flag based on whether any
		    unflagged beams are found */
		bool anyunflagged = false;
		for (int i = 0; i < nbath; i++) {
			if (mb_beam_ok(beamflag[i]))
				anyunflagged = true;
		}
		/* the application flags of the ping are kept */
		if (anyunflagged)
			mb_ping->ping_flags &= ~GSF_IGNORE_PING;
		else if (nbath > 0)
			mb_ping->ping_flags |= GSF_IGNORE_PING;

    	/* read multibeam sidescan into storage arrays, before the bathymetry the
    	    samples were placed with is replaced */
    	/* null values of flagged beams leave the stored sample as it is (the
    	    beam may be unflagged again); a null value of a good beam (sidescan
    	    cut, or a beam unflagged after its snippet was read) is stored as 0,
    	    no value, as the sample cannot be known. Samples outside the footprint of
    	    their beam (R2Sonic and Reson 8100 sonars), which are read as null, are left
    	    as they are too, unless the new bathymetry moves them into it: they were not
    	    corrected or cut with the others.
    	    Values outside the range of the samples are clipped to it */
    	if (nss > 0 && mb_ping->brb_inten != NULL) {
			const bool ss_db = mbsys_gsf_snippet_db(mb_ping->brb_inten);
			const bool long_snippets = mbsys_gsf_long_snippets(mb_ping);
			const double sample_max = mbsys_gsf_snippet_max(mb_ping->brb_inten);
			int k = 0;
			for (int i = 0; i < nbath; i++) {
				gsfTimeSeriesIntensity *snippet = &(mb_ping->brb_inten->time_series[i]);
				for (int j = 0; j < snippet->sample_count; j++) {
					if (k < nss) {
						if (!isfinite(ss[k]) || ss[k] <= 0.5 * MB_SIDESCAN_NULL) {
							double ss_offset;
							if (mb_beam_ok(beamflag[i])
							    && (!long_snippets
							        || mbsys_gsf_snippet_place(mb_ping, i, j, mb_ping->across_track[i], &ss_offset)
							        || mbsys_gsf_snippet_place(mb_ping, i, j, bathacrosstrack[i], &ss_offset)))
								snippet->samples[j] = 0;
						}
						else {
							double sample = ss_db ? rint((ss[k] + MBSYS_GSF_INTENSITY_DB_OFFSET) * MBSYS_GSF_INTENSITY_DB_SCALE)
							                      : rint(ss[k]);
							/* a dB value never becomes 0, which means no value */
							sample = MAX(MIN(sample, sample_max), ss_db ? 1.0 : 0.0);
							snippet->samples[j] = (unsigned int)sample;
						}
						k++;
					}
				}
			}
		}

		/* read depth and beam location values into storage arrays */
		for (int i = 0; i < nbath; i++) {
			mb_ping->beam_flags[i] = beamflag[i];
			if (beamflag[i] != MB_FLAG_NULL) {
				mb_ping->depth[i] = bath[i];
				mb_ping->across_track[i] = bathacrosstrack[i];
				mb_ping->along_track[i] = bathalongtrack[i];
			}
			else {
				mb_ping->depth[i] = GSF_NULL_DEPTH;
				mb_ping->across_track[i] = GSF_NULL_ACROSS_TRACK;
				mb_ping->along_track[i] = GSF_NULL_ALONG_TRACK;
			}
		}

		/* read amplitude values into storage arrays */
		if (mb_ping->mc_amplitude != NULL)
			for (int i = 0; i < namp; i++) {
				mb_ping->mc_amplitude[i] = amp[i];
			}
		else if (mb_ping->mr_amplitude != NULL) {
			/* linear amplitudes are stored as they are, in two bytes at most: larger ones are
			    clipped, as the sidescan */
			const bool linear = mbsys_gsf_amplitude_linear(mb_ping);
			for (int i = 0; i < namp; i++) {
				mb_ping->mr_amplitude[i] = linear ? MIN(amp[i], (double)USHRT_MAX) : amp[i];
			}
		}

		/* reset GSF scale factors if needed */
		mbsys_gsf_setscalefactors(verbose, false, mb_ping, error);
	}

	/* insert comment in structure */
	else if (store->kind == MB_DATA_COMMENT) {
		dataID->recordID = GSF_RECORD_COMMENT;
		if ((unsigned int) records->comment.comment_length < strlen(comment) + 1) {
			if ((records->comment.comment = (char *)realloc(records->comment.comment, strlen(comment) + 1)) == NULL) {
				status = MB_FAILURE;
				*error = MB_ERROR_MEMORY_FAIL;
				records->comment.comment_length = 0;
			} else {
        records->comment.comment_length = strlen(comment) + 1;
      }
		}
		if (status == MB_SUCCESS && records->comment.comment != NULL) {
      memset((void *)records->comment.comment, 0, records->comment.comment_length);
      strncpy(records->comment.comment, comment, MIN(records->comment.comment_length, MB_COMMENT_MAXLINE) - 1);
			records->comment.comment_time.tv_sec = (int)time_d;
			records->comment.comment_time.tv_nsec = (int)(1000000000 * (time_d - records->comment.comment_time.tv_sec));
		}
	}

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
/* true if the ping carries one of the R2Sonic sensor specific subrecords (below) */
static bool mbsys_gsf_is_r2sonic(const gsfSwathBathyPing *mb_ping);

static bool mbsys_gsf_beam_azimuth_starboard(double azimuth) {
	return fabs(azimuth) < 90.0 || fabs(azimuth) > 270.0;
}

/* Some GSF files store the azimuth of every beam as starboard and give the side by
    the sign of beam_angle instead. Most of them have negative angles to port, but
    R2Sonic and Kongsberg files written by Qimera have positive angles to port and
    negative angles to starboard. Returns true if the angles of the ping are positive
    to port, as the acrosstrack distances tell. The distances alone do not suffice:
    where the sonar is mounted far to port in shallow water, starboard beams have
    negative distances too. So pings with port azimuths, and pings of other sonars
    without negative angles, follow the GSF specification. */
static bool mbsys_gsf_beam_angles_positive_port(const gsfSwathBathyPing *mb_ping) {
	bool negative_angles = false;
	double sum = 0.0;
	for (int i = 0; i < mb_ping->number_beams; i++) {
		if (!mbsys_gsf_beam_azimuth_starboard(mb_ping->beam_angle_forward[i]))
			return false;
		if (mb_ping->beam_angle[i] < 0.0)
			negative_angles = true;
		sum += mb_ping->beam_angle[i] * mb_ping->across_track[i];
	}
	return sum < 0.0 && (negative_angles || mbsys_gsf_is_r2sonic(mb_ping));
}

/* Roll, pitch and heading of the ship at a given time, from the attitude records of the
    file. Before the first and after the last sample they stay at the values of that sample. */
static void mbsys_gsf_motion(int verbose, const struct mbsys_gsf_attitude_struct *motion, double time_d,
                             mb_3D_orientation *orientation, int *error) {
	int i = 0;
	mb_linear_interp(verbose, motion->time_d - 1, motion->roll - 1, motion->num, time_d, &orientation->roll, &i, error);
	mb_linear_interp(verbose, motion->time_d - 1, motion->pitch - 1, motion->num, time_d, &orientation->pitch, &i, error);
	mb_linear_interp(verbose, motion->time_d - 1, motion->heading - 1, motion->num, time_d, &orientation->heading, &i, error);
}

/* true if the ping carries one of the Kongsberg sensor specific subrecords that hold
    the tilt angles and transmit delays of the transmit sectors */
static bool mbsys_gsf_has_sectors(const gsfSwathBathyPing *mb_ping) {
	return mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM710_SPECIFIC ||
	       mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM302_SPECIFIC ||
	       mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM122_SPECIFIC ||
	       mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM2040_SPECIFIC ||
	       mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC;
}

/* Tilt of the transmit beam (degrees, positive forward) and its delay after the time
    of the ping (seconds) for the transmit sector of a beam */
static void mbsys_gsf_sector(const gsfSwathBathyPing *mb_ping, int beam, double *tilt, double *delay) {
	*tilt = 0.0;
	*delay = 0.0;
	const int sector = mb_ping->sector_number != NULL ? mb_ping->sector_number[beam] : 0;
	if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC) {
		const t_gsfKMALLSpecific *kmall = &mb_ping->sensor_data.gsfKMALLSpecific;
		for (int i = 0; i < MIN(kmall->numTxSectors, GSF_MAX_KMALL_SECTORS); i++) {
			if (kmall->sector[i].txSectorNumb == sector) {
				*tilt = kmall->sector[i].tiltAngleReTx_deg;
				*delay = kmall->sector[i].sectorTransmitDelay_sec;
			}
		}
	}
	else {
		const t_gsfEM4Specific *em4 = &mb_ping->sensor_data.gsfEM4Specific;
		for (int i = 0; i < MIN(em4->transmit_sectors, GSF_MAX_EM4_SECTORS); i++) {
			if (em4->sector[i].sector_number == sector) {
				*tilt = em4->sector[i].tilt_angle;
				*delay = em4->sector[i].transmit_delay;
			}
		}
	}
}

/* The beam angles of files with positive angles to port are relative to the sonar, not
    to the vertical. Calculates the angles that mb_ttimes() returns from them, from the
    steering of the transmit beam, from the angular offsets of the sonar in the processing
    parameters of the file, and from the logged motion of the ship. Files with two sonar
    heads do not tell which head a beam belongs to: for R2Sonic their offsets are left
    out, and Kongsberg angles stay as they are, as the heads are tilted to the sides.
    The ship moves on until the echoes arrive: in rough water it rolls by some degrees,
    and in deep water it turns by some degrees, too. The roll and pitch of the ping are
    those at the time of the ping; the change until the transmit beam of the sector is
    sent and until the echo arrives is added, from the attitude records read so far
    (motion). Without them, or outside of their time, the change is zero. */
static void mbsys_gsf_raw_angles(int verbose, const struct mbsys_gsf_attitude_struct *motion, const gsfRecords *records,
                                 double *angles, double *angles_forward, int *error) {
	const gsfSwathBathyPing *mb_ping = &(records->mb_ping);
	const bool r2sonic = mbsys_gsf_is_r2sonic(mb_ping);
	mb_3D_orientation tx_align = {0.0, 0.0, 0.0};
	mb_3D_orientation rx_align = {0.0, 0.0, 0.0};
	gsfMBParams params;
	int nheads = 0;
	const bool one_head = gsfGetMBParams(records, &params, &nheads) == 0 && nheads == 1;
	if (!r2sonic && (!one_head || params.roll_compensated != GSF_UNCOMPENSATED))
		return;
	if (one_head) {
		/* offsets the file does not give are DBL_MIN, which makes no difference */
		tx_align.roll = params.applied.transducer_roll_offset[0];
		tx_align.pitch = params.applied.transducer_pitch_offset[0];
		tx_align.heading = params.applied.transducer_heading_offset[0];
		rx_align = tx_align;
		if (!r2sonic && params.applied.rx_transducer_roll_offset[0] != GSF_UNKNOWN_PARAM_VALUE) {
			rx_align.roll = params.applied.rx_transducer_roll_offset[0];
			rx_align.pitch = params.applied.rx_transducer_pitch_offset[0];
			rx_align.heading = params.applied.rx_transducer_heading_offset[0];
		}
	}
	mb_3D_orientation attitude = {0.0, 0.0, 0.0};
	if (mb_ping->roll != GSF_NULL_ROLL)
		attitude.roll = mb_ping->roll;
	if (mb_ping->pitch != GSF_NULL_PITCH)
		attitude.pitch = mb_ping->pitch;
	const bool moving = motion != NULL && motion->num > 0;
	const double ping_time_d = mb_ping->ping_time.tv_sec + 1.0e-9 * mb_ping->ping_time.tv_nsec;
	mb_3D_orientation at_ping = {0.0, 0.0, 0.0};
	if (moving)
		mbsys_gsf_motion(verbose, motion, ping_time_d, &at_ping, error);
	for (int i = 0; i < mb_ping->number_beams; i++) {
		double steering = 0.0;
		double delay = 0.0;
		if (r2sonic)
			steering = mb_ping->sensor_data.gsfR2SonicSpecific.tx_steering_vert;
		else
			mbsys_gsf_sector(mb_ping, i, &steering, &delay);
		mb_3D_orientation tx_attitude = attitude;
		mb_3D_orientation rx_attitude = attitude;
		if (moving) {
			mb_3D_orientation at_time = {0.0, 0.0, 0.0};
			mbsys_gsf_motion(verbose, motion, ping_time_d + delay, &at_time, error);
			tx_attitude.roll += at_time.roll - at_ping.roll;
			tx_attitude.pitch += at_time.pitch - at_ping.pitch;
			tx_attitude.heading += at_time.heading - at_ping.heading;
			mbsys_gsf_motion(verbose, motion, ping_time_d + delay + mb_ping->travel_time[i], &at_time, error);
			rx_attitude.roll += at_time.roll - at_ping.roll;
			rx_attitude.pitch += at_time.pitch - at_ping.pitch;
			rx_attitude.heading += at_time.heading - at_ping.heading;
		}
		double azimuth = 0.0;
		double depression = 0.0;
		mb_beaudoin(verbose, tx_align, tx_attitude, steering, rx_align, rx_attitude, mb_ping->beam_angle[i], 0.0, &azimuth,
		            &depression, error);
		angles[i] = 90.0 - depression;
		angles_forward[i] = 90.0 - azimuth;
		if (angles_forward[i] < 0.0)
			angles_forward[i] += 360.0;
	}
}
/*--------------------------------------------------------------------*/
/* Sound speed at the sonar in m/s, with which the beam angles of the ping were
    calculated, from the sensor specific subrecord. Values that cannot be right are
    returned as zero, which means unknown: mbprocess then uses the last good value,
    or the sound speed profile. Sonars that do not store it give 1500 m/s. */
static double mbsys_gsf_sound_speed(const gsfSwathBathyPing *mb_ping) {
	const gsfSensorSpecific *sensor = &mb_ping->sensor_data;
	double sound_speed = 0.0;
	switch (mb_ping->sensor_id) {
	case GSF_SWATH_BATHY_SUBRECORD_EM12_SPECIFIC:
		sound_speed = sensor->gsfEM12Specific.sound_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_EM3000_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM1002_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM300_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM120_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3002_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3000D_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3002D_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM121A_SIS_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM2000_SPECIFIC:
		sound_speed = sensor->gsfEM3Specific.surface_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_EM300_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM1002_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM2000_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3000_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM120_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3002_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3000D_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM3002D_RAW_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM121A_SIS_RAW_SPECIFIC:
		sound_speed = sensor->gsfEM3RawSpecific.surface_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_EM710_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM302_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM122_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_EM2040_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_ME70BO_SPECIFIC:
		sound_speed = sensor->gsfEM4Specific.surface_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_KMALL_SPECIFIC:
		sound_speed = sensor->gsfKMALLSpecific.soundSpeedAtTxDepth_mPerSec;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_RESON_8111_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_RESON_8124_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_RESON_8125_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_RESON_8150_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_RESON_8160_SPECIFIC:
		sound_speed = sensor->gsfReson8100Specific.surface_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_RESON_7125_SPECIFIC:
		sound_speed = sensor->gsfReson7100Specific.sound_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_RESON_TSERIES_SPECIFIC:
		sound_speed = sensor->gsfResonTSeriesSpecific.sound_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2020_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2022_SPECIFIC:
	case GSF_SWATH_BATHY_SUBRECORD_R2SONIC_2024_SPECIFIC:
		sound_speed = sensor->gsfR2SonicSpecific.sound_speed;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_GEOSWATH_PLUS_SPECIFIC:
		sound_speed = sensor->gsfGeoSwathPlusSpecific.surface_velocity;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_KLEIN_5410_BSS_SPECIFIC:
		sound_speed = sensor->gsfKlein5410BssSpecific.sound_speed;
		break;
	case GSF_SWATH_BATHY_SUBRECORD_DELTA_T_SPECIFIC:
		sound_speed = sensor->gsfDeltaTSpecific.sound_velocity;
		break;
	default:
		return 1500.0;
	}
	return sound_speed > 1000.0 && sound_speed < 2000.0 ? sound_speed : 0.0;
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes, double *angles,
                     double *angles_forward, double *angles_null, double *heave, double *alongtrack_offset, double *draft,
                     double *ssv, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       ttimes:     %p\n", (void *)ttimes);
		fprintf(stderr, "dbg2       angles_xtrk:%p\n", (void *)angles);
		fprintf(stderr, "dbg2       angles_ltrk:%p\n", (void *)angles_forward);
		fprintf(stderr, "dbg2       angles_null:%p\n", (void *)angles_null);
		fprintf(stderr, "dbg2       heave:      %p\n", (void *)heave);
		fprintf(stderr, "dbg2       ltrk_off:   %p\n", (void *)alongtrack_offset);
	}

	/* get mbio descriptor */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		/* get nbeams */
		*nbeams = mbsys_gsf_beams_with_angles(mb_ping);

		double alpha;
		double beta;
		/* get travel times, angles */
		if (mb_ping->number_beams > 0) {
			/* no beams to recalculate: the arrays are set all the same, to zero where
			    unknown, so that no values of another ping are left in them */
			if (*nbeams == 0) {
				for (int i = 0; i < mbsys_gsf_beams(mb_ping); i++) {
					ttimes[i] = mb_ping->travel_time != NULL ? mb_ping->travel_time[i] : 0.0;
					angles[i] = 0.0;
					angles_forward[i] = 0.0;
					angles_null[i] = 0.0;
					heave[i] = mb_ping->heave;
					alongtrack_offset[i] = 0.0;
				}
			}
			else if (mb_ping->beam_angle_forward != NULL) {
				const bool positive_port = mb_ping->across_track != NULL && mbsys_gsf_beam_angles_positive_port(mb_ping);
				for (int i = 0; i < *nbeams; i++) {
					const double beam_angle = mb_ping->beam_angle[i];
					ttimes[i] = mb_ping->travel_time[i];
					angles[i] = fabs(beam_angle);
					angles_forward[i] = mb_ping->beam_angle_forward[i];
					if (mbsys_gsf_beam_azimuth_starboard(mb_ping->beam_angle_forward[i]) &&
					    (positive_port ? beam_angle > 0.0 : beam_angle < 0.0 && mb_ping->across_track[i] < 0.0)) {
						angles_forward[i] += 180.0;
					}
					heave[i] = mb_ping->heave;
					alongtrack_offset[i] = 0.0;
				}
				if (positive_port && (mbsys_gsf_is_r2sonic(mb_ping) || mbsys_gsf_has_sectors(mb_ping)))
					mbsys_gsf_raw_angles(verbose, (const struct mbsys_gsf_attitude_struct *)mb_io_ptr->saveptr1, records, angles,
					                     angles_forward, error);
			}
			else {
				for (int i = 0; i < *nbeams; i++) {
					ttimes[i] = mb_ping->travel_time[i];
					angles[i] = fabs(mb_ping->beam_angle[i]);
					if (mb_ping->across_track[i] < 0.0 || mb_ping->beam_angle[i] < 0.0)
						angles_forward[i] = 180.0;
					else
						angles_forward[i] = 0.0;
					heave[i] = mb_ping->heave;
					alongtrack_offset[i] = 0.0;
				}
			}

			/* get surface sound velocity and
			    effective array mount angles */
			if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_SPECIFIC) {
				*ssv = 1500.0;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM100_SPECIFIC) {
				*ssv = 1500.0;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM950_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfEM950Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121A_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfEM121ASpecific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM121_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfEM121Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEAMAP_SPECIFIC) {
				*ssv = 1500.0;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 50.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfSeaBatSpecific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				if (mb_ping->beam_angle_forward == NULL) {
					for (int i = 0; i < *nbeams; i++) {
						if (mb_ping->across_track[i] < 0.0 && mb_ping->beam_angle[i] > 0.0)
							beta = 90.0 + mb_ping->beam_angle[i];
						else
							beta = 90.0 - mb_ping->beam_angle[i];
						const double alpha = mb_ping->pitch;
						mb_rollpitch_to_takeoff(verbose, alpha, beta, &angles[i], &angles_forward[i], error);
					}
				}
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_EM1000_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfEM1000Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_TYPEIII_SEABEAM_SPECIFIC) {
				*ssv = 1500.0;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SB_AMP_SPECIFIC) {
				*ssv = 1500.0;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_II_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfSeaBatIISpecific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				if (mb_ping->beam_angle_forward == NULL) {
					for (int i = 0; i < *nbeams; i++) {
						if (mb_ping->across_track[i] < 0.0 && mb_ping->beam_angle[i] > 0.0)
							beta = 90.0 + mb_ping->beam_angle[i];
						else
							beta = 90.0 - mb_ping->beam_angle[i];
						alpha = mb_ping->pitch;
						mb_rollpitch_to_takeoff(verbose, alpha, beta, &angles[i], &angles_forward[i], error);
					}
				}
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABAT_8101_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfSeaBat8101Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				if (mb_ping->beam_angle_forward == NULL) {
					for (int i = 0; i < *nbeams; i++) {
						if (mb_ping->across_track[i] < 0.0 && mb_ping->beam_angle[i] > 0.0)
							beta = 90.0 + mb_ping->beam_angle[i];
						else
							beta = 90.0 - mb_ping->beam_angle[i];
						alpha = mb_ping->pitch;
						mb_rollpitch_to_takeoff(verbose, alpha, beta, &angles[i], &angles_forward[i], error);
					}
				}
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_RESON_8101_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfReson8100Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = angles[i];
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEABEAM_2112_SPECIFIC) {
				*ssv = mb_ping->sensor_data.gsfSeaBeam2112Specific.surface_velocity;
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
			else if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_ELAC_MKII_SPECIFIC) {
				/* in m/s according to the GSF specification, but in 0.1 m/s according to gsf.h */
				*ssv = mb_ping->sensor_data.gsfElacMkIISpecific.sound_vel;
				if (*ssv > 10000.0)
					*ssv *= 0.1;
				*draft = mb_ping->depth_corrector;
				if (mb_ping->beam_angle_forward == NULL) {
					for (int i = 0; i < *nbeams; i++) {
						beta = 90.0 - mb_ping->beam_angle[i];
						alpha = mb_ping->pitch;
						mb_rollpitch_to_takeoff(verbose, alpha, beta, &angles[i], &angles_forward[i], error);
					}
				}
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 37.5;
			}
			else {
				*ssv = mbsys_gsf_sound_speed(mb_ping);
				*draft = mb_ping->depth_corrector;
				for (int i = 0; i < *nbeams; i++)
					angles_null[i] = 0.0;
			}
		}

		/* set status */
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;

		/* done translating values */
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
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
			fprintf(stderr, "dbg2       beam %d: tt:%f  angle_xtrk:%f  angle_ltrk:%f  angle_null:%f  heave:%f  ltrk_off:%f\n", i,
			        ttimes[i], angles[i], angles_forward[i], angles_null[i], heave[i], alongtrack_offset[i]);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error) {

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       detects:    %p\n", (void *)detects);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		/* get nbeams */
		*nbeams = mbsys_gsf_beams(mb_ping);

		/* get detects */
		for (int i = 0; i < *nbeams; i++) {
			detects[i] = MB_DETECT_UNKNOWN;
		}

		/* set status */
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;

		/* done translating values */
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error == MB_ERROR_NO_ERROR) {
		fprintf(stderr, "dbg2       nbeams:     %d\n", *nbeams);
		for (int i = 0; i < *nbeams; i++)
			fprintf(stderr, "dbg2       beam %d: detects:%d\n", i, detects[i]);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_gains(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transmit_gain, double *pulse_length,
                    double *receive_gain, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfSwathBathyPing *mb_ping = &(store->records.mb_ping);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* the gains are known for R2Sonic pings only: transmit power (dB re 1 uPa at 1 m),
	    pulse length (seconds) and receiver gain as logged by the sonar */
	if (*kind == MB_DATA_DATA) {
		if (mbsys_gsf_is_r2sonic(mb_ping)) {
			*transmit_gain = mb_ping->sensor_data.gsfR2SonicSpecific.tx_power;
			*pulse_length = mb_ping->sensor_data.gsfR2SonicSpecific.tx_pulse_width;
			*receive_gain = mb_ping->sensor_data.gsfR2SonicSpecific.rx_gain;
			*error = MB_ERROR_NO_ERROR;
			status = MB_SUCCESS;
		}
		else {
			*error = MB_ERROR_UNINTELLIGIBLE;
			status = MB_FAILURE;
		}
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
		fprintf(stderr, "dbg2       kind:          %d\n", *kind);
	}
	if (verbose >= 2 && *error == MB_ERROR_NO_ERROR) {
		fprintf(stderr, "dbg2       transmit_gain: %f\n", *transmit_gain);
		fprintf(stderr, "dbg2       pulse_length:  %f\n", *pulse_length);
		fprintf(stderr, "dbg2       receive_gain:  %f\n", *receive_gain);
	}
	if (verbose >= 2) {
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:        %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_sonarsettings(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *frequency,
                            double *sample_rate, double *tx_pulse_width, double *power_selection, double *gain_selection,
                            double *absorption, double *spreading, double *sound_velocity, double *beamwidth_tx,
                            double *beamwidth_rx, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfSwathBathyPing *mb_ping = &(store->records.mb_ping);

	/* get data kind - the store keeps the last ping while other records are read,
	    so the settings are only returned for survey pings */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract the settings the sonar logged in its sensor specific subrecord
	    (R2Sonic pings only; units as decoded by the GSF library) */
	if (*kind == MB_DATA_DATA) {
		if (mbsys_gsf_is_r2sonic(mb_ping)) {
			const t_gsfR2SonicSpecific *r2s = &(mb_ping->sensor_data.gsfR2SonicSpecific);
			*frequency = r2s->frequency;                  /* Hz */
			*sample_rate = r2s->rx_sample_rate;           /* Hz */
			*tx_pulse_width = r2s->tx_pulse_width;        /* seconds */
			*power_selection = r2s->tx_power;             /* dB re 1 uPa at 1 m */
			*gain_selection = r2s->rx_gain;               /* receiver gain setting as logged */
			*absorption = r2s->rx_absorption;             /* dB/km */
			*spreading = r2s->rx_spreading;               /* coefficient N of the N log10(R) spreading */
			*sound_velocity = r2s->sound_speed;           /* m/s */
			*beamwidth_tx = DTR * r2s->tx_beamwidth_vert; /* degrees in GSF, returned in radians */
			*beamwidth_rx = NAN;                          /* not logged by R2Sonic */
			*error = MB_ERROR_NO_ERROR;
			status = MB_SUCCESS;
		}
		else {
			*error = MB_ERROR_UNINTELLIGIBLE;
			status = MB_FAILURE;
		}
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
		fprintf(stderr, "dbg2       kind:            %d\n", *kind);
		if (*error == MB_ERROR_NO_ERROR) {
			fprintf(stderr, "dbg2       frequency:       %f\n", *frequency);
			fprintf(stderr, "dbg2       sample_rate:     %f\n", *sample_rate);
			fprintf(stderr, "dbg2       tx_pulse_width:  %f\n", *tx_pulse_width);
			fprintf(stderr, "dbg2       power_selection: %f\n", *power_selection);
			fprintf(stderr, "dbg2       gain_selection:  %f\n", *gain_selection);
			fprintf(stderr, "dbg2       absorption:      %f\n", *absorption);
			fprintf(stderr, "dbg2       spreading:       %f\n", *spreading);
			fprintf(stderr, "dbg2       sound_velocity:  %f\n", *sound_velocity);
			fprintf(stderr, "dbg2       beamwidth_tx:    %f\n", *beamwidth_tx);
			fprintf(stderr, "dbg2       beamwidth_rx:    %f\n", *beamwidth_rx);
		}
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* R2Sonic time varying gain: TVG = 2 alpha R / 1000 + Sp log10(R) + G (dB), with the
    absorption alpha (dB/km), spreading coefficient Sp and receiver gain G the sonar
    logged in the ping and R the range (m) from the two-way travel time and the logged
    sound speed; G is logged in steps of 2 dB (R2Sonic, December 2026). The sonar never
    applies more than 90 dB (QPS, reported by Campbell et al. for the R2Sonic 2026
    Multispectral Challenge; confirmed on its Bedford Basin surveys of 2016 and 2017). */
#define MBSYS_GSF_R2SONIC_GAIN_STEP 2.0 /* dB per logged receiver gain step */
#define MBSYS_GSF_R2SONIC_TVG_MAX 90.0  /* dB */
/*--------------------------------------------------------------------*/
int mbsys_gsf_extract_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int *kind, int *nbeams,
                                 int *amp_state, int *ss_state, double *bs_normal, double *bs_oblique,
                                 double *crossover_angle, double *range_normal, double *calibration_offset,
                                 double *soundspeed, int *sector, double *frequency, double *pulse_length,
                                 double *absorption, double *source_level, double *receive_sensitivity, double *tvg,
                                 double *ss_mean, double *rx_angle, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:        %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:         %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:      %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       nbeams_alloc:   %d\n", nbeams_alloc);
	}

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfSwathBathyPing *mb_ping = &(store->records.mb_ping);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;
	*nbeams = 0;
	*amp_state = MB_RADIO_UNKNOWN;
	*ss_state = MB_RADIO_UNKNOWN;

	/* the gains are known for R2Sonic pings only */
	if (*kind == MB_DATA_DATA && mbsys_gsf_is_r2sonic(mb_ping)) {
		*nbeams = mbsys_gsf_beams(mb_ping);
		if (*nbeams > nbeams_alloc) {
			status = MB_FAILURE;
			*error = MB_ERROR_BAD_PARAMETER;
		}
		else {
			const t_gsfR2SonicSpecific *r2s = &(mb_ping->sensor_data.gsfR2SonicSpecific);

			/* the beam amplitudes in dB carry the sonar's TVG and source level until
			    mbprocess reduces them; the ping records both in MB-System's flags
			    (MBSYS_GSF_PING_AMP_*, mbsys_gsf.h). Amplitudes not converted by mbcopy
			    and stored with the multiplier 1 are linear magnitudes (R2Sonic data
			    written by Qimera), and mean calibrated amplitudes (mc_amplitude, which
			    MB-System reads in place of mr_amplitude) are not the sonar's levels:
			    neither can be reduced. The snippets carry the same gains once in dB
			    (R2Sonic snippet and beam levels differ by a constant 5 to 6 dB in the
			    2026 Multispectral Challenge data), with their own flags. */
			const unsigned int flags = mb_ping->ping_flags;
			const bool linear = !(flags & MBSYS_GSF_PING_AMP_DB) &&
			    mb_ping->scaleFactors.scaleTable[GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY - 1].multiplier == 1.0;
			if (mb_ping->mc_amplitude != NULL)
				*amp_state = MB_RADIO_UNKNOWN;
			else if (flags & MBSYS_GSF_PING_AMP_REDUCED)
				*amp_state = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_TRUE
				             | ((flags & MBSYS_GSF_PING_AMP_PATTERN) ? MB_RADIO_BEAM_PATTERN : 0);
			else if (linear)
				*amp_state = MB_RADIO_UNKNOWN;
			else
				*amp_state = MB_RADIO_GAIN_RANGE;
			if (mbsys_gsf_snippet_db(mb_ping->brb_inten)) {
				const unsigned int corrections = mb_ping->brb_inten->applied_corrections;
				if (corrections & MBSYS_GSF_INTENSITY_REDUCED)
					*ss_state = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_TRUE
					            | ((corrections & MBSYS_GSF_INTENSITY_PATTERN) ? MB_RADIO_BEAM_PATTERN : 0);
				else
					*ss_state = MB_RADIO_GAIN_RANGE;
			}
			else
				*ss_state = MB_RADIO_UNKNOWN;
			const bool need_gain = (*amp_state & MB_RADIO_GAIN_RANGE) || (*ss_state & MB_RADIO_GAIN_RANGE);

			*bs_normal = NAN;
			*bs_oblique = NAN;
			*crossover_angle = NAN;
			*range_normal = NAN;
			*calibration_offset = NAN;
			*soundspeed = r2s->sound_speed > 0.0 ? r2s->sound_speed : NAN;

			const double c = r2s->sound_speed > 0.0 ? r2s->sound_speed : 1500.0;
			for (int i = 0; i < *nbeams; i++) {
				sector[i] = 0;
				frequency[i] = r2s->frequency;          /* Hz */
				pulse_length[i] = r2s->tx_pulse_width;  /* s */
				absorption[i] = r2s->rx_absorption;     /* dB/km, as applied by the sonar */
				source_level[i] = r2s->tx_power;        /* dB re 1 uPa at 1 m */
				receive_sensitivity[i] = NAN;
				ss_mean[i] = NAN;
				rx_angle[i] = NAN;
				tvg[i] = NAN;
				if (need_gain && mb_ping->travel_time != NULL && mb_ping->travel_time[i] > 0.0) {
					const double range = 0.5 * c * mb_ping->travel_time[i];
					const double gain = 2.0 * r2s->rx_absorption * range / 1000.0 + r2s->rx_spreading * log10(range) +
					                    MBSYS_GSF_R2SONIC_GAIN_STEP * r2s->rx_gain;
					tvg[i] = MIN(gain, MBSYS_GSF_R2SONIC_TVG_MAX) + r2s->tx_power;
				}
			}
			*error = MB_ERROR_NO_ERROR;
		}
	}

	/* survey pings of other sonars record no gains */
	else if (*kind == MB_DATA_DATA) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_SYSTEM;
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		status = MB_FAILURE;
		*error = MB_ERROR_COMMENT;
	}

	/* deal with other record type */
	else {
		status = MB_FAILURE;
		*error = MB_ERROR_OTHER;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:           %d\n", *kind);
		fprintf(stderr, "dbg2       nbeams:         %d\n", *nbeams);
		fprintf(stderr, "dbg2       amp_state:      0x%x\n", *amp_state);
		fprintf(stderr, "dbg2       ss_state:       0x%x\n", *ss_state);
		fprintf(stderr, "dbg2       error:          %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:         %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Record the level states of the beam amplitudes and snippets of an R2Sonic ping
    after mbprocess changed them, in MB-System's flags (mbsys_gsf.h): REDUCED when
    the values have been reduced (MB_RADIO_AREA_TRUE), PATTERN when the residual
    beam pattern was subtracted (MB_RADIO_BEAM_PATTERN). Snippets are flagged only
    when they hold dB values. */
int mbsys_gsf_insert_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int amp_state, int ss_state, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       amp_state:  0x%x\n", amp_state);
		fprintf(stderr, "dbg2       ss_state:   0x%x\n", ss_state);
	}

	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfSwathBathyPing *mb_ping = &(store->records.mb_ping);

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;

	if (store->kind != MB_DATA_DATA || !mbsys_gsf_is_r2sonic(mb_ping)) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_SYSTEM;
	}
	/* nothing was read from, or changed in, a ping without soundings */
	else if (mbsys_gsf_beams(mb_ping) > 0) {
		mb_ping->ping_flags &= ~(MBSYS_GSF_PING_AMP_REDUCED | MBSYS_GSF_PING_AMP_PATTERN);
		if (amp_state & MB_RADIO_AREA_TRUE)
			mb_ping->ping_flags |= MBSYS_GSF_PING_AMP_REDUCED;
		if (amp_state & MB_RADIO_BEAM_PATTERN)
			mb_ping->ping_flags |= MBSYS_GSF_PING_AMP_PATTERN;
		if (mbsys_gsf_snippet_db(mb_ping->brb_inten)) {
			gsfBRBIntensity *brb = mb_ping->brb_inten;
			/* the snippets of beams flagged in the record, and the samples outside the
			    footprint of their beam, were not read (null) and so not reduced: once
			    the others are, they are stored as no value (0) */
			if ((ss_state & MB_RADIO_AREA_TRUE) && !(brb->applied_corrections & MBSYS_GSF_INTENSITY_REDUCED)
			    && mb_ping->beam_flags != NULL) {
				for (int i = 0; i < mb_ping->number_beams; i++) {
					const bool beam_ok = mb_beam_ok(mb_ping->beam_flags[i]);
					gsfTimeSeriesIntensity *snippet = &(brb->time_series[i]);
					for (int j = 0; j < snippet->sample_count; j++) {
						double ss_offset;
						if (!beam_ok || !mbsys_gsf_snippet_place(mb_ping, i, j, mb_ping->across_track[i], &ss_offset))
							snippet->samples[j] = 0;
					}
				}
			}
			brb->applied_corrections &= ~(MBSYS_GSF_INTENSITY_REDUCED | MBSYS_GSF_INTENSITY_PATTERN);
			if (ss_state & MB_RADIO_AREA_TRUE)
				brb->applied_corrections |= MBSYS_GSF_INTENSITY_REDUCED;
			if (ss_state & MB_RADIO_BEAM_PATTERN)
				brb->applied_corrections |= MBSYS_GSF_INTENSITY_PATTERN;
		}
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
/* Convert the mean relative beam amplitudes of a survey ping from linear magnitudes
    to dB (20 log10), for GSF files that hold magnitudes where GSF asks for dB (R2Sonic
    data written by Qimera 1.5.4), and set MBSYS_GSF_PING_AMP_DB. Zero (no amplitude)
    becomes 0 dB, as GSF amplitudes have no null value. The amplitudes are
    then stored in steps of 0.01 dB where the field size allows. A ping whose amplitude
    scale factor multiplier is not 1, or whose flags say it was converted or reduced
    before, holds dB; a ping with mean calibrated amplitudes (mc_amplitude, which
    MB-System reads) is not the sonar's levels: such pings are left as they are and
    MB_ERROR_BAD_DATA returned. Other records are left alone.
    The snippets (BRB intensity) of the ping, linear magnitudes too, are converted
    to dB (20 log10) and stored as MBSYS_GSF_INTENSITY_DB says, where their samples
    have at least 16 bits and were not converted before; 0 (no value) stays 0. */
int mbsys_gsf_amplitude_to_db(int verbose, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfSwathBathyPing *mb_ping = &(store->records.mb_ping);

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;

	if (store->kind == MB_DATA_DATA && mb_ping->mr_amplitude != NULL && mb_ping->number_beams > 0) {
		gsfScaleInfo *scale = &(mb_ping->scaleFactors.scaleTable[GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY - 1]);
		if (scale->multiplier != 1.0 || mb_ping->mc_amplitude != NULL
		    || (mb_ping->ping_flags & (MBSYS_GSF_PING_AMP_DB | MBSYS_GSF_PING_AMP_REDUCED))) {
			status = MB_FAILURE;
			*error = MB_ERROR_BAD_DATA;
		}
		else {
			double max = 0.0;
			for (int i = 0; i < mb_ping->number_beams; i++) {
				if (mb_ping->mr_amplitude[i] > 0.0)
					mb_ping->mr_amplitude[i] = 20.0 * log10(mb_ping->mr_amplitude[i]);
				else
					mb_ping->mr_amplitude[i] = 0.0;
				max = MAX(max, mb_ping->mr_amplitude[i]);
			}
			/* magnitudes of 1 or more give no negative dB values */
			const double field_max = (scale->compressionFlag & 0xF0) == GSF_FIELD_SIZE_TWO ? USHRT_MAX : UCHAR_MAX;
			scale->offset = 0.0;
			scale->multiplier = max > 0.0 ? MAX(MIN(100.0, floor(field_max / max)), 1.0) : 100.0;

			/* the snippets */
			gsfBRBIntensity *brb = mb_ping->brb_inten;
			if (brb != NULL && !mbsys_gsf_snippet_db(brb) && brb->bits_per_sample >= 16) {
				const double sample_max = mbsys_gsf_snippet_max(brb);
				for (int i = 0; i < mb_ping->number_beams; i++) {
					gsfTimeSeriesIntensity *snippet = &(brb->time_series[i]);
					for (int j = 0; j < snippet->sample_count; j++) {
						if (snippet->samples[j] > 0) {
							double sample = rint((20.0 * log10((double)snippet->samples[j]) + MBSYS_GSF_INTENSITY_DB_OFFSET) *
							                     MBSYS_GSF_INTENSITY_DB_SCALE);
							snippet->samples[j] = (unsigned int)MAX(MIN(sample, sample_max), 1.0);
						}
					}
				}
				brb->applied_corrections |= MBSYS_GSF_INTENSITY_DB;
			}
			mb_ping->ping_flags |= MBSYS_GSF_PING_AMP_DB;
		}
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
int mbsys_gsf_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth,
                               double *altitude, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	int status = MB_SUCCESS;
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get data kind */
	*kind = store->kind;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		/* reset depth_corrector to zero if necessary */
		if (mb_ping->depth_corrector == GSF_NULL_DEPTH_CORRECTOR) {
			mb_ping->depth_corrector = 0.0;
		}
		if (mb_ping->heave == GSF_NULL_HEAVE) {
			mb_ping->heave = 0.0;
		}

		/* get transducer_depth */
		*transducer_depth = mb_ping->depth_corrector + mb_ping->heave;

		double bath_best;
                double xtrack_min;

		/* get altitude if available */
		if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEAMAP_SPECIFIC) {
			*altitude = mb_ping->sensor_data.gsfSeamapSpecific.altitude;
		}

		/* else get altitude from depth */
		else if (mbsys_gsf_beams(mb_ping) > 0) {
			bath_best = 0.0;
			if (mb_beam_ok(mb_ping->beam_flags[mb_ping->number_beams / 2])) {
				bath_best = mb_ping->depth[mb_ping->number_beams / 2];
			}
			else {
				xtrack_min = 99999999.9;
				for (int i = 0; i < mb_ping->number_beams; i++) {
					if (mb_beam_ok(mb_ping->beam_flags[i]) && fabs(mb_ping->across_track[i]) < xtrack_min) {
						xtrack_min = fabs(mb_ping->across_track[i]);
						bath_best = mb_ping->depth[i];
					}
				}
			}
			if (bath_best <= 0.0) {
				xtrack_min = 99999999.9;
				for (int i = 0; i < mb_ping->number_beams; i++) {
					if (!mb_beam_check_flag(mb_ping->beam_flags[i]) && fabs(mb_ping->across_track[i]) < xtrack_min) {
						xtrack_min = fabs(mb_ping->across_track[i]);
						bath_best = mb_ping->depth[i];
					}
				}
			}
			*altitude = bath_best - *transducer_depth;
		}

		/* else no info */
		else {
			*altitude = 0.0;
		}

		/* set status */
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;

		/* done translating values */
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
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
		fprintf(stderr, "dbg2       status:            %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_insert_altitude(int verbose, void *mbio_ptr, void *store_ptr, double transducer_depth, double altitude,
                              int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:            %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:         %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       transducer_depth:  %f\n", transducer_depth);
		fprintf(stderr, "dbg2       altitude:          %f\n", altitude);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	int status = MB_SUCCESS;

	/* insert data into structure */
	if (store->kind == MB_DATA_DATA) {
		mb_ping->depth_corrector = transducer_depth - mb_ping->heave;

		/* set altitude if possible */
		if (mb_ping->sensor_id == GSF_SWATH_BATHY_SUBRECORD_SEAMAP_SPECIFIC) {
			mb_ping->sensor_data.gsfSeamapSpecific.altitude = altitude;
		}

		/* get scale factor for bathymetry */
		// gsfSetDefaultScaleFactor(mb_ping);

		/* set status */
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;

		/* done translating values */
	}

	/* deal with comment */
	else if (store->kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:            %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                          double *navlat, double *speed, double *heading, double *draft, double *roll, double *pitch,
                          double *heave, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_DATA) {
		/* get time */
		*time_d = mb_ping->ping_time.tv_sec + 0.000000001 * mb_ping->ping_time.tv_nsec;
		mb_get_date(verbose, *time_d, time_i);

		/* get navigation */
		if (mb_ping->longitude != GSF_NULL_LONGITUDE)
			*navlon = mb_ping->longitude;
		else
			*navlon = 0.0;
		if (mb_ping->latitude != GSF_NULL_LATITUDE)
			*navlat = mb_ping->latitude;
		else
			*navlat = 0.0;

		/* get heading */
		if (mb_ping->heading != GSF_NULL_HEADING)
			*heading = mb_ping->heading;
		else
			*heading = 0.0;

		/* get speed */
		if (mb_ping->speed != GSF_NULL_SPEED)
			*speed = 1.852 * mb_ping->speed;
		else
			*speed = 0.0;

		/* get draft */
		if (mb_ping->depth_corrector != GSF_NULL_DEPTH_CORRECTOR)
			*draft = mb_ping->depth_corrector;
		else
			*draft = 0.0;

		/* get roll pitch and heave */
		*roll = mb_ping->roll;
		*pitch = mb_ping->pitch;
		*heave = mb_ping->heave;

		if (mb_ping->roll != GSF_NULL_ROLL)
			*roll = mb_ping->roll;
		else
			*roll = 0.0;
		if (mb_ping->pitch != GSF_NULL_PITCH)
			*pitch = mb_ping->pitch;
		else
			*pitch = 0.0;
		if (mb_ping->heave != GSF_NULL_HEAVE)
			*heave = mb_ping->heave;
		else
			*heave = 0.0;

		if (verbose >= 5) {
			fprintf(stderr, "\ndbg4  Data extracted by MBIO function <%s>\n", __func__);
			fprintf(stderr, "dbg4  Extracted values:\n");
			fprintf(stderr, "dbg4       kind:       %d\n", *kind);
			fprintf(stderr, "dbg4       error:      %d\n", *error);
			fprintf(stderr, "dbg4       time_i[0]:  %d\n", time_i[0]);
			fprintf(stderr, "dbg4       time_i[1]:  %d\n", time_i[1]);
			fprintf(stderr, "dbg4       time_i[2]:  %d\n", time_i[2]);
			fprintf(stderr, "dbg4       time_i[3]:  %d\n", time_i[3]);
			fprintf(stderr, "dbg4       time_i[4]:  %d\n", time_i[4]);
			fprintf(stderr, "dbg4       time_i[5]:  %d\n", time_i[5]);
			fprintf(stderr, "dbg4       time_i[6]:  %d\n", time_i[6]);
			fprintf(stderr, "dbg4       time_d:     %f\n", *time_d);
			fprintf(stderr, "dbg4       longitude:  %f\n", *navlon);
			fprintf(stderr, "dbg4       latitude:   %f\n", *navlat);
			fprintf(stderr, "dbg4       speed:      %f\n", *speed);
			fprintf(stderr, "dbg4       heading:    %f\n", *heading);
			fprintf(stderr, "dbg4       draft:      %f\n", *draft);
			fprintf(stderr, "dbg4       roll:       %f\n", *roll);
			fprintf(stderr, "dbg4       pitch:      %f\n", *pitch);
			fprintf(stderr, "dbg4       heave:      %f\n", *heave);
		}

		/* done translating values */
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", *kind);
	}
	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR && *kind == MB_DATA_DATA) {
		fprintf(stderr, "dbg2       time_i[0]:     %d\n", time_i[0]);
		fprintf(stderr, "dbg2       time_i[1]:     %d\n", time_i[1]);
		fprintf(stderr, "dbg2       time_i[2]:     %d\n", time_i[2]);
		fprintf(stderr, "dbg2       time_i[3]:     %d\n", time_i[3]);
		fprintf(stderr, "dbg2       time_i[4]:     %d\n", time_i[4]);
		fprintf(stderr, "dbg2       time_i[5]:     %d\n", time_i[5]);
		fprintf(stderr, "dbg2       time_i[6]:     %d\n", time_i[6]);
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
int mbsys_gsf_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon, double navlat,
                         double speed, double heading, double draft, double roll, double pitch, double heave, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       time_i[0]:  %d\n", time_i[0]);
		fprintf(stderr, "dbg2       time_i[1]:  %d\n", time_i[1]);
		fprintf(stderr, "dbg2       time_i[2]:  %d\n", time_i[2]);
		fprintf(stderr, "dbg2       time_i[3]:  %d\n", time_i[3]);
		fprintf(stderr, "dbg2       time_i[4]:  %d\n", time_i[4]);
		fprintf(stderr, "dbg2       time_i[5]:  %d\n", time_i[5]);
		fprintf(stderr, "dbg2       time_i[6]:  %d\n", time_i[6]);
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

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSwathBathyPing *mb_ping = &(records->mb_ping);

	int status = MB_SUCCESS;

	/* insert data in structure */
	if (store->kind == MB_DATA_DATA) {

		/* get time */
		mb_ping->ping_time.tv_sec = (int)time_d;
		mb_ping->ping_time.tv_nsec = (int)(1000000000 * (time_d - mb_ping->ping_time.tv_sec));

		/* get navigation */
		if (navlon != 0.0)
			mb_ping->longitude = navlon;
		else
			mb_ping->longitude = GSF_NULL_LONGITUDE;
		if (navlat != 0.0)
			mb_ping->latitude = navlat;
		else
			mb_ping->latitude = GSF_NULL_LATITUDE;

		/* get heading */
		if (heading != 0.0)
			mb_ping->heading = heading;
		else
			mb_ping->heading = GSF_NULL_HEADING;

		/* get speed */
		if (speed != 0.0)
			mb_ping->speed = speed / 1.852;
		else
			mb_ping->speed = speed;

		/* get draft */
		if (draft != 0.0)
			mb_ping->depth_corrector = draft;
		else
			mb_ping->depth_corrector = GSF_NULL_DEPTH_CORRECTOR;

		/* get roll pitch and heave */
		if (roll != 0.0)
			mb_ping->roll = roll;
		else
			mb_ping->roll = GSF_NULL_ROLL;
		if (pitch != 0.0)
			mb_ping->pitch = pitch;
		else
			mb_ping->pitch = GSF_NULL_PITCH;
		if (heave != 0.0)
			mb_ping->heave = heave;
		else
			mb_ping->heave = GSF_NULL_HEAVE;

		/* get scale factors */
		// gsfSetDefaultScaleFactor(mb_ping);
	}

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
int mbsys_gsf_extract_svp(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nsvp, double *depth, double *velocity,
                          int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mb_ptr:     %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSVP *svp = &(records->svp);

	/* get data kind */
	*kind = store->kind;

	int status = MB_SUCCESS;

	/* extract data from structure */
	if (*kind == MB_DATA_VELOCITY_PROFILE) {
		/* get number of depth-velocity pairs */
		*nsvp = svp->number_points;

		/* get profile */
		for (int i = 0; i < *nsvp; i++) {
			depth[i] = svp->depth[i];
			velocity[i] = svp->sound_speed[i];
		}

		/* done translating values */
	}

	/* deal with comment */
	else if (*kind == MB_DATA_COMMENT) {
		/* set status */
		*error = MB_ERROR_COMMENT;
		status = MB_FAILURE;
	}

	/* deal with other record type */
	else {
		/* set status */
		*error = MB_ERROR_OTHER;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:              %d\n", *kind);
		fprintf(stderr, "dbg2       nsvp:              %d\n", *nsvp);
		for (int i = 0; i < *nsvp; i++)
			fprintf(stderr, "dbg2       depth[%d]: %f   velocity[%d]: %f\n", i, depth[i], i, velocity[i]);
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:            %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbsys_gsf_insert_svp(int verbose, void *mbio_ptr, void *store_ptr, int nsvp, double *depth, double *velocity, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       nsvp:       %d\n", nsvp);
		for (int i = 0; i < nsvp; i++)
			fprintf(stderr, "dbg2       depth[%d]: %f   velocity[%d]: %f\n", i, depth[i], i, velocity[i]);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointer */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	gsfRecords *records = &(store->records);
	// gsfDataID *dataID = &(store->dataID);
	gsfSVP *svp = &(records->svp);

	/* insert data in structure */
	if (store->kind == MB_DATA_VELOCITY_PROFILE) {
		/* allocate memory if required */
		if (nsvp > svp->number_points || svp->depth == NULL || svp->sound_speed == NULL) {
			svp->depth = (double *)realloc(svp->depth, nsvp * sizeof(double));
			svp->sound_speed = (double *)realloc(svp->sound_speed, nsvp * sizeof(double));
		}

		/* get number of depth-velocity pairs */
		svp->number_points = nsvp;

		/* get profile */
		for (int i = 0; i < svp->number_points; i++) {
			svp->depth[i] = depth[i];
			svp->sound_speed[i] = velocity[i];
		}
	}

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
int mbsys_gsf_copy(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
		fprintf(stderr, "dbg2       copy_ptr:   %p\n", (void *)copy_ptr);
	}

	/* get mbio descriptor */
	// struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* get data structure pointers */
	struct mbsys_gsf_struct *store = (struct mbsys_gsf_struct *)store_ptr;
	struct mbsys_gsf_struct *copy = (struct mbsys_gsf_struct *)copy_ptr;

	/* clear copy structure */
	gsfFree(&(copy->records));
	gsfCopyRecords(&(copy->records), &(store->records));
	copy->kind = store->kind;
	copy->dataID = store->dataID;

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
int mbsys_gsf_setscalefactors(int verbose, int reset_all, gsfSwathBathyPing *mb_ping, int *error) {
	int status = MB_SUCCESS;

	const double GSF_DEPTH_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_ACROSS_TRACK_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_ALONG_TRACK_ASSUMED_HIGHEST_PRECISION = 100000;
	const double GSF_TRAVEL_TIME_ASSUMED_HIGHEST_PRECISION = 10e6;
	const double GSF_BEAM_ANGLE_ASSUMED_HIGHEST_PRECISION = 1000;
	const double GSF_MEAN_CAL_AMPLITUDE_ASSUMED_HIGHEST_PRECISION = 10;
	const double GSF_MEAN_REL_AMPLITUDE_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_ECHO_WIDTH_ASSUMED_HIGHEST_PRECISION = 10e5;
	const double GSF_QUALITY_FACTOR_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_RECEIVE_HEAVE_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_DEPTH_ERROR_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_ACROSS_TRACK_ERROR_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_ALONG_TRACK_ERROR_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_NOMINAL_DEPTH_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_QUALITY_FLAGS_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_BEAM_FLAGS_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_SIGNAL_TO_NOISE_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_BEAM_ANGLE_FORWARD_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_VERTICAL_ERROR_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_HORIZONTAL_ERROR_ASSUMED_HIGHEST_PRECISION = 10000;
	const double GSF_SECTOR_NUMBER_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_DETECTION_INFO_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_INCIDENT_BEAM_ADJ_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_SYSTEM_CLEANING_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_DOPPLER_CORRECTION_ASSUMED_HIGHEST_PRECISION = 100;
	const double GSF_SONAR_VERT_UNCERT_ASSUMED_HIGHEST_PRECISION = 10000;

	double *dptr;                              /* pointer to ping array */
	unsigned short *usptr;                     /* pointer to ping array */
	unsigned char *ucptr;                      /* pointer to ping array */
	int id;                                    /* type of ping array subrecord */
	double max, min;                           /* min and max value of each ping array */
	double max_scale_factor, min_scale_factor; /* min and max allowable size of values in ping array */
	double highest_precision;                  /* starting value for multiplier */
	double multiplier, offset;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:     %d\n", verbose);
		fprintf(stderr, "dbg2       reset_all:   %d\n", reset_all);
		fprintf(stderr, "dbg2       mb_ping:     %p\n", (void *)mb_ping);
	}

	for (int i = 1; i <= GSF_MAX_PING_ARRAY_SUBRECORDS; i++) {
		dptr = NULL;
		usptr = NULL;

		switch (i) {
		case GSF_SWATH_BATHY_SUBRECORD_DEPTH_ARRAY:
			dptr = mb_ping->depth;
			highest_precision = GSF_DEPTH_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_DEPTH_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ARRAY:
			dptr = mb_ping->across_track;
			highest_precision = GSF_ACROSS_TRACK_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = INT_MAX;
				min_scale_factor = INT_MIN;
			}
			else {
				max_scale_factor = SHRT_MAX;
				min_scale_factor = SHRT_MIN;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ARRAY:
			dptr = mb_ping->along_track;
			highest_precision = GSF_ALONG_TRACK_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = INT_MAX;
				min_scale_factor = INT_MIN;
			}
			else {
				max_scale_factor = SHRT_MAX;
				min_scale_factor = SHRT_MIN;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_TRAVEL_TIME_ARRAY:
			dptr = mb_ping->travel_time;
			highest_precision = GSF_TRAVEL_TIME_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_TRAVEL_TIME_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR)
				max_scale_factor = UINT_MAX;
			else
				max_scale_factor = USHRT_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_ARRAY:
			dptr = mb_ping->beam_angle;
			highest_precision = GSF_BEAM_ANGLE_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = INT_MAX;
				min_scale_factor = INT_MIN;
			}
			else {
				max_scale_factor = SHRT_MAX;
				min_scale_factor = SHRT_MIN;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_MEAN_CAL_AMPLITUDE_ARRAY:
			dptr = mb_ping->mc_amplitude;
			highest_precision = GSF_MEAN_CAL_AMPLITUDE_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_MEAN_CAL_AMPLITUDE_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_TWO) {
				max_scale_factor = SHRT_MAX;
				min_scale_factor = SHRT_MIN;
			}
			else {
				max_scale_factor = SCHAR_MAX;
				min_scale_factor = SCHAR_MIN;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY:
			dptr = mb_ping->mr_amplitude;
			highest_precision = GSF_MEAN_REL_AMPLITUDE_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_TWO)
				max_scale_factor = USHRT_MAX;
			else
				max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_ECHO_WIDTH_ARRAY:
			dptr = mb_ping->echo_width;
			highest_precision = GSF_ECHO_WIDTH_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_ECHO_WIDTH_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_TWO)
				max_scale_factor = USHRT_MAX;
			else
				max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_QUALITY_FACTOR_ARRAY:
			dptr = mb_ping->quality_factor;
			highest_precision = GSF_QUALITY_FACTOR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_QUALITY_FACTOR_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_RECEIVE_HEAVE_ARRAY:
			dptr = mb_ping->receive_heave;
			highest_precision = GSF_RECEIVE_HEAVE_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_RECEIVE_HEAVE_ARRAY;
			max_scale_factor = SCHAR_MAX;
			min_scale_factor = SCHAR_MIN;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_DEPTH_ERROR_ARRAY:
			dptr = mb_ping->depth_error;
			highest_precision = GSF_DEPTH_ERROR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_DEPTH_ERROR_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ERROR_ARRAY:
			dptr = mb_ping->across_track_error;
			highest_precision = GSF_ACROSS_TRACK_ERROR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_ACROSS_TRACK_ERROR_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ERROR_ARRAY:
			dptr = mb_ping->along_track_error;
			highest_precision = GSF_ALONG_TRACK_ERROR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_ALONG_TRACK_ERROR_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_NOMINAL_DEPTH_ARRAY:
			dptr = mb_ping->nominal_depth;
			highest_precision = GSF_NOMINAL_DEPTH_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_NOMINAL_DEPTH_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_QUALITY_FLAGS_ARRAY:
			ucptr = mb_ping->quality_flags;
			highest_precision = GSF_QUALITY_FLAGS_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_QUALITY_FLAGS_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_BEAM_FLAGS_ARRAY:
			ucptr = mb_ping->beam_flags;
			highest_precision = GSF_BEAM_FLAGS_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_BEAM_FLAGS_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_SIGNAL_TO_NOISE_ARRAY:
			dptr = mb_ping->signal_to_noise;
			highest_precision = GSF_SIGNAL_TO_NOISE_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_SIGNAL_TO_NOISE_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_FORWARD_ARRAY:
			dptr = mb_ping->beam_angle_forward;
			highest_precision = GSF_BEAM_ANGLE_FORWARD_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_BEAM_ANGLE_FORWARD_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_VERTICAL_ERROR_ARRAY:
			dptr = mb_ping->vertical_error;
			highest_precision = GSF_VERTICAL_ERROR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_VERTICAL_ERROR_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_HORIZONTAL_ERROR_ARRAY:
			dptr = mb_ping->horizontal_error;
			highest_precision = GSF_HORIZONTAL_ERROR_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_HORIZONTAL_ERROR_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		case GSF_SWATH_BATHY_SUBRECORD_SECTOR_NUMBER_ARRAY:
			usptr = mb_ping->sector_number;
			highest_precision = GSF_SECTOR_NUMBER_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_SECTOR_NUMBER_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_DETECTION_INFO_ARRAY:
			usptr = mb_ping->detection_info;
			highest_precision = GSF_DETECTION_INFO_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_DETECTION_INFO_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_INCIDENT_BEAM_ADJ_ARRAY:
			dptr = mb_ping->incident_beam_adj;
			highest_precision = GSF_INCIDENT_BEAM_ADJ_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_INCIDENT_BEAM_ADJ_ARRAY;
			max_scale_factor = SCHAR_MAX;
			min_scale_factor = SCHAR_MIN;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_SYSTEM_CLEANING_ARRAY:
			usptr = mb_ping->system_cleaning;
			highest_precision = GSF_SYSTEM_CLEANING_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_SYSTEM_CLEANING_ARRAY;
			max_scale_factor = UCHAR_MAX;
			min_scale_factor = 0;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_DOPPLER_CORRECTION_ARRAY:
			dptr = mb_ping->doppler_corr;
			highest_precision = GSF_DOPPLER_CORRECTION_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_DOPPLER_CORRECTION_ARRAY;
			max_scale_factor = SCHAR_MAX;
			min_scale_factor = SCHAR_MIN;
			break;
		case GSF_SWATH_BATHY_SUBRECORD_SONAR_VERT_UNCERT_ARRAY:
			dptr = mb_ping->sonar_vert_uncert;
			highest_precision = GSF_SONAR_VERT_UNCERT_ASSUMED_HIGHEST_PRECISION;
			id = GSF_SWATH_BATHY_SUBRECORD_SONAR_VERT_UNCERT_ARRAY;
			if ((mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag & 0xF0) == GSF_FIELD_SIZE_FOUR) {
				max_scale_factor = UINT_MAX;
				min_scale_factor = 0;
			}
			else {
				max_scale_factor = USHRT_MAX;
				min_scale_factor = 0;
			}
			break;
		}

		if (dptr != NULL || usptr != NULL) {
			/* the range of the values, without the zeros of null beams, which are no values */
			max = -DBL_MAX;
			min = DBL_MAX;

			if (dptr != NULL) {
				for (int j = 0; j < mb_ping->number_beams; j++) {
					if (!isfinite(dptr[j])
					    || (dptr[j] == 0.0 && mb_ping->beam_flags != NULL && mb_beam_check_flag_null(mb_ping->beam_flags[j])))
						continue;
					if (dptr[j] > max)
						max = dptr[j];
					if (dptr[j] < min)
						min = dptr[j];
				}
			}
			else if (usptr != NULL) {
				for (int j = 0; j < mb_ping->number_beams; j++) {
					if (usptr[j] > max)
						max = (double)usptr[j];
					if (usptr[j] < min)
						min = (double)usptr[j];
				}
			}
			else if (ucptr != NULL) {
				for (int j = 0; j < mb_ping->number_beams; j++) {
					if (ucptr[j] > max)
						max = (double)ucptr[j];
					if (ucptr[j] < min)
						min = (double)ucptr[j];
				}
			}

			/* an array without a scale factor is not in the file */
			gsfScaleInfo *scale = &(mb_ping->scaleFactors.scaleTable[id - 1]);
			if (!reset_all && scale->multiplier <= 0.0)
				continue;

			/* A value is stored as (value + offset) * multiplier, rounded to a whole
			    number, and one outside the range of its field reads back as another
			    value (a depth 2 m less than the offset allows as one 65.536 m too deep).
			    The offset and the multiplier of the file are kept where all values of
			    the ping can be stored with them, and replaced together otherwise */
			if (reset_all
			    || (min <= max
			        && ((min + scale->offset) * scale->multiplier <= min_scale_factor - 0.4
			            || (max + scale->offset) * scale->multiplier >= max_scale_factor + 0.4))) {
				if (max < min)
					max = min = 0.0;
				if (min_scale_factor == 0.0 && min < 0.0)
					offset = floor(-min) + 1.0;
				else if (id == GSF_SWATH_BATHY_SUBRECORD_DEPTH_ARRAY)
					offset = -floor(min);
				else
					offset = 0.0;

				/* one byte per value cannot hold linear amplitudes above 255: use two, and keep
				    the multiplier of 1 that tells them from amplitudes in dB */
				if (id == GSF_SWATH_BATHY_SUBRECORD_MEAN_REL_AMPLITUDE_ARRAY && max + offset > max_scale_factor
				    && max_scale_factor == UCHAR_MAX) {
					scale->compressionFlag = (scale->compressionFlag & 0x0F) | GSF_FIELD_SIZE_TWO;
					max_scale_factor = USHRT_MAX;
					highest_precision = 1.0;
				}

				/* the largest multiplier, up to the highest precision, that fits all values with this offset */
				multiplier = highest_precision;
				if (max + offset > 0.0)
					multiplier = MIN(multiplier, floor(max_scale_factor / (max + offset)));
				if (min + offset < 0.0)
					multiplier = MIN(multiplier, floor(min_scale_factor / (min + offset)));
				scale->multiplier = MAX(multiplier, 1.0);
				scale->offset = offset;
			}

			/* where the zero of a null beam cannot be stored, the nearest value is */
			if (dptr != NULL && mb_ping->beam_flags != NULL) {
				const double lowest = min_scale_factor / scale->multiplier - scale->offset;
				const double highest = max_scale_factor / scale->multiplier - scale->offset;
				for (int j = 0; j < mb_ping->number_beams; j++) {
					if (dptr[j] == 0.0 && mb_beam_check_flag_null(mb_ping->beam_flags[j]))
						dptr[j] = MIN(MAX(dptr[j], lowest), highest);
				}
			}
		}
	}

	if (verbose >= 4) {
		fprintf(stderr, "\ndbg4  GSF Scale Factors Calculated in MBIO function <%s>\n", __func__);
		for (int i = 1; i <= GSF_MAX_PING_ARRAY_SUBRECORDS; i++) {
			fprintf(stderr, "dbg4       Scale Factors %2d of %2d: compressionFlag:%5x offset:%10f multiplier:%10f\n", i,
			        GSF_MAX_PING_ARRAY_SUBRECORDS, mb_ping->scaleFactors.scaleTable[i - 1].compressionFlag,
			        mb_ping->scaleFactors.scaleTable[i - 1].offset, mb_ping->scaleFactors.scaleTable[i - 1].multiplier);
		}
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
