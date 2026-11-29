/*--------------------------------------------------------------------
 *    The MB-system:	mbr_simekraw.c	29/11/2026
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
 * mbr_simekraw.c contains the functions for reading the water column data
 * of Simrad and Kongsberg single beam echosounders recorded in *.raw files
 * (format MBF_SIMEKRAW, MBIO ID 177): EK60, ES60 and ES70 files (CON0 and
 * RAW0 datagrams) and EK80, ES80, EA640 and EA440 files (XML0 and RAW3
 * datagrams). The format is read only.
 * These functions include:
 *   mbr_alm_simekraw	- allocate read/write memory
 *   mbr_dem_simekraw	- deallocate read/write memory
 *   mbr_rt_simekraw	- read and translate data
 *   mbr_wt_simekraw	- translate and write data (fails: read only)
 * Notes on the format (as read by echopype and pyEcholab):
 *   Each datagram is a little-endian int32 length N, N bytes and the same
 *   length again. The N bytes start with a 4-character type (three letters
 *   and a version digit) and the time as a Windows FILETIME (two uint32,
 *   100 ns steps since 1601-01-01 UTC). There is no file header.
 *   The datagrams used here are:
 *     CON0  EK60 configuration: sounder name and per transceiver the
 *           channel id, frequency, equivalent beam angle and the pulse
 *           length, gain and Sa correction tables (320 bytes each)
 *     RAW0  EK60 samples of one channel (1-based channel number): transducer
 *           depth, transmit power, pulse length, sample interval, sound
 *           speed, absorption, motion, then int16 power samples
 *           (10 log10(2) / 256 dB per step) and angle pairs
 *     XML0  EK80 XML: Configuration (channels, transducers, tables,
 *           impedance), Environment (sound speed, temperature, salinity,
 *           depth, acidity) and Parameter (per channel before its samples:
 *           pulse form, frequencies, pulse duration, sample interval,
 *           transmit power, slope)
 *     RAW3  EK80 samples of one channel (channel id): int16 power samples
 *           and angle pairs, or complex samples (float16 or float32) of
 *           one to four transducer sectors
 *     FIL1  EK80 filter coefficients and decimation (stage 1 WBT filter,
 *           stage 2 pulse compression filter)
 *     NME0, NME1  NMEA sentences: positions (GGA, GLL, RMC), heading
 *           (HDT, HDG), depth (DPT, DBT)
 *     MRU0  heave, roll, pitch and heading
 *     BOT0, DEP0  bottom depth of each transceiver, also read from a *.bot
 *           or *.out file of the same name in the same directory
 *   Other datagrams (TAG0, RAW4 transmit samples, MRU1, IDX0, ...) are
 *   skipped. Before the first ping, the positions, headings, motion and
 *   depths of the whole file (and of its *.bot or *.out file) are read, so
 *   that they can be interpolated at every ping time. The sample datagrams
 *   of one ping time make one ping, one beam per channel.
 *   Positions are those of the navigation sentences: no lever arm is applied.
 *   The transducer depth is that of RAW0 (EK60) or, for EK80 files, the
 *   TransducerOffsetZ of the configuration less the WaterLevelDraft of the
 *   environment (both positive down from the vessel reference point), as in
 *   echopype (consolidate/ek_depth_utils.py), plus the heave at the ping time
 *   (RAW0, else MRU0), which these files record positive down: pyEcholab adds
 *   it to the transducer depth (processed_data.to_depth with heave_correct),
 *   and on an EK60 line the BOT0 depths follow the echo only with it. The
 *   heave is returned positive up, as MBIO defines it.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_simradek.h"

/* datagram layout */
#define MBF_SIMEKRAW_DATAGRAM_MIN 12               /* type and time */
#define MBF_SIMEKRAW_DATAGRAM_MAX (256 * 1024 * 1024)
#define MBF_SIMEKRAW_CON0_HEADER 516               /* payload bytes before the transceivers */
#define MBF_SIMEKRAW_CON0_TRANSCEIVER 320
#define MBF_SIMEKRAW_RAW0_HEADER 72                /* payload bytes before the samples */
#define MBF_SIMEKRAW_RAW3_HEADER 140
#define MBF_SIMEKRAW_FIL1_HEADER 136

/* seconds from 1601-01-01 to 1970-01-01 */
#define MBF_SIMEKRAW_EPOCH_DELTA 11644473600.0

/* power samples: 10 log10(2) / 256 dB per step */
#define MBF_SIMEKRAW_POWER_STEP (10.0 * 0.30102999566398120 / 256.0)

/* the lowest received power (dB re 1 W) returned for empty complex samples */
#define MBF_SIMEKRAW_POWER_MIN -200.0

/* transducer impedance (ohm), and transceiver impedance where not given */
#define MBF_SIMEKRAW_Z_TRANSDUCER 75.0
#define MBF_SIMEKRAW_Z_TRANSCEIVER 1000.0

/* larger heave values (m) are taken as invalid */
#define MBF_SIMEKRAW_HEAVE_MAX 20.0

/* largest time differences (s) for matching bottom depths to pings */
#define MBF_SIMEKRAW_BOTTOM_DT 0.5
#define MBF_SIMEKRAW_NMEA_DEPTH_DT 2.0

/* parameters of the next samples of one channel (EK80 Parameter datagram) */
struct mbf_simekraw_parameter {
	bool valid;
	int pulse_form;
	double frequency;
	double frequency_start;
	double frequency_end;
	double pulse_duration;
	double sample_interval;
	double transmit_power;
	double slope;
	double sound_velocity;
};

/* time series of the whole file, read before the first ping */
struct mbf_simekraw_series {
	int n;
	int alloc;
	int nvalues;     /* values per time */
	double *time_d;
	double *values;  /* n * nvalues */
};

struct mbf_simekraw_struct {
	int kind;

	/* read buffer for one datagram (plus a terminating zero) */
	char *buffer;
	size_t buffer_alloc;

	/* EK80 parameters by channel, and the environment's water level */
	struct mbf_simekraw_parameter parameter[MBSYS_SIMRADEK_MAXCHANNELS];
	double water_level_draft;

	/* time series of the file */
	bool prescanned;
	struct mbf_simekraw_series nav;      /* lon, lat */
	struct mbf_simekraw_series heading;  /* heading (NMEA) */
	struct mbf_simekraw_series motion;   /* heave, roll, pitch, heading (MRU0) */
	struct mbf_simekraw_series depth;    /* bottom depth (NMEA DPT/DBT): depth, offset kind */
	struct mbf_simekraw_series bottom;   /* BOT0/DEP0 depths of each channel */
};

/*--------------------------------------------------------------------*/
int mbr_info_simekraw(int verbose, int *system, int *beams_bath_max, int *beams_amp_max, int *pixels_ss_max, char *format_name,
                      char *system_name, char *format_description, int *numfile, int *filetype, bool *variable_beams,
                      bool *traveltime, bool *beam_flagging, int *platform_source, int *nav_source, int *sensordepth_source,
                      int *heading_source, int *attitude_source, int *svp_source, double *beamwidth_xtrack,
                      double *beamwidth_ltrack, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
	}

	/* set format info parameters */
	*error = MB_ERROR_NO_ERROR;
	*system = MB_SYS_SIMRADEK;
	*beams_bath_max = MBSYS_SIMRADEK_MAXCHANNELS;
	*beams_amp_max = 0;
	*pixels_ss_max = 0;
	strncpy(format_name, "SIMEKRAW", MB_NAME_LENGTH);
	strncpy(system_name, "SIMRADEK", MB_NAME_LENGTH);
	strncpy(format_description,
	        "Format name:          MBF_SIMEKRAW\nInformal Description: Simrad/Kongsberg single beam echosounder *.raw\n"
	        "Attributes:           Simrad EK60, ES60, ES70, EK80, ES80 and\n"
	        "                      Kongsberg EA640, EA440 echosounders,\n"
	        "                      water column of one beam per channel,\n"
	        "                      bottom depth per channel, binary datagrams,\n"
	        "                      single files, read only, Kongsberg.\n",
	        MB_DESCRIPTION_LENGTH);
	*numfile = 1;
	*filetype = MB_FILETYPE_NORMAL;
	*variable_beams = true;
	*traveltime = true;
	*beam_flagging = false;
	*platform_source = MB_DATA_NONE;
	*nav_source = MB_DATA_DATA;
	*sensordepth_source = MB_DATA_DATA;
	*heading_source = MB_DATA_DATA;
	*attitude_source = MB_DATA_DATA;
	*svp_source = MB_DATA_NONE;
	*beamwidth_xtrack = 7.0;
	*beamwidth_ltrack = 7.0;

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       system:             %d\n", *system);
		fprintf(stderr, "dbg2       beams_bath_max:     %d\n", *beams_bath_max);
		fprintf(stderr, "dbg2       beams_amp_max:      %d\n", *beams_amp_max);
		fprintf(stderr, "dbg2       pixels_ss_max:      %d\n", *pixels_ss_max);
		fprintf(stderr, "dbg2       format_name:        %s\n", format_name);
		fprintf(stderr, "dbg2       system_name:        %s\n", system_name);
		fprintf(stderr, "dbg2       format_description: %s\n", format_description);
		fprintf(stderr, "dbg2       numfile:            %d\n", *numfile);
		fprintf(stderr, "dbg2       filetype:           %d\n", *filetype);
		fprintf(stderr, "dbg2       variable_beams:     %d\n", *variable_beams);
		fprintf(stderr, "dbg2       traveltime:         %d\n", *traveltime);
		fprintf(stderr, "dbg2       beam_flagging:      %d\n", *beam_flagging);
		fprintf(stderr, "dbg2       platform_source:    %d\n", *platform_source);
		fprintf(stderr, "dbg2       nav_source:         %d\n", *nav_source);
		fprintf(stderr, "dbg2       sensordepth_source: %d\n", *sensordepth_source);
		fprintf(stderr, "dbg2       heading_source:     %d\n", *heading_source);
		fprintf(stderr, "dbg2       attitude_source:    %d\n", *attitude_source);
		fprintf(stderr, "dbg2       svp_source:         %d\n", *svp_source);
		fprintf(stderr, "dbg2       beamwidth_xtrack:   %f\n", *beamwidth_xtrack);
		fprintf(stderr, "dbg2       beamwidth_ltrack:   %f\n", *beamwidth_ltrack);
		fprintf(stderr, "dbg2       error:              %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:         %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbr_alm_simekraw(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	/* get pointer to mbio descriptor */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* allocate memory for data structure */
	mb_io_ptr->structure_size = sizeof(struct mbf_simekraw_struct);
	mb_io_ptr->data_structure_size = 0;
	int status = mb_mallocd(verbose, __FILE__, __LINE__, mb_io_ptr->structure_size, &mb_io_ptr->raw_data, error);
	if (status == MB_SUCCESS)
		status = mbsys_simradek_alloc(verbose, mbio_ptr, &mb_io_ptr->store_data, error);

	/* initialize the reader state */
	if (status == MB_SUCCESS) {
		struct mbf_simekraw_struct *data = (struct mbf_simekraw_struct *)mb_io_ptr->raw_data;
		memset(data, 0, sizeof(struct mbf_simekraw_struct));
		data->kind = MB_DATA_NONE;
		data->nav.nvalues = 2;
		data->heading.nvalues = 1;
		data->motion.nvalues = 4;
		data->depth.nvalues = 2;
		data->bottom.nvalues = MBSYS_SIMRADEK_MAXCHANNELS;
	}

	/* the water column value: Sv until mbsys_simradek_set_value() is called */
	mb_io_ptr->save1 = MBSYS_SIMRADEK_VALUE_SV;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
static void mbr_simekraw_free_series(int verbose, struct mbf_simekraw_series *series, int *error) {
	if (series->time_d != NULL)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&series->time_d, error);
	if (series->values != NULL)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&series->values, error);
	series->n = 0;
	series->alloc = 0;
}
/*--------------------------------------------------------------------*/
int mbr_dem_simekraw(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	/* get pointers to mbio descriptor */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* free the read buffer and the time series */
	int status = MB_SUCCESS;
	struct mbf_simekraw_struct *data = (struct mbf_simekraw_struct *)mb_io_ptr->raw_data;
	if (data != NULL) {
		if (data->buffer != NULL)
			status &= mb_freed(verbose, __FILE__, __LINE__, (void **)&data->buffer, error);
		mbr_simekraw_free_series(verbose, &data->nav, error);
		mbr_simekraw_free_series(verbose, &data->heading, error);
		mbr_simekraw_free_series(verbose, &data->motion, error);
		mbr_simekraw_free_series(verbose, &data->depth, error);
		mbr_simekraw_free_series(verbose, &data->bottom, error);
	}

	/* deallocate memory for data descriptor */
	status &= mb_freed(verbose, __FILE__, __LINE__, (void **)&mb_io_ptr->raw_data, error);
	status &= mbsys_simradek_deall(verbose, mbio_ptr, &mb_io_ptr->store_data, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* little-endian values from the buffer */
static int mbr_simekraw_int(const char *p) {
	int v = 0;
	mb_get_binary_int(true, (void *)p, &v);
	return v;
}
static short mbr_simekraw_short(const char *p) {
	short v = 0;
	mb_get_binary_short(true, (void *)p, &v);
	return v;
}
static double mbr_simekraw_float(const char *p) {
	float v = 0.0f;
	mb_get_binary_float(true, (void *)p, &v);
	return (double)v;
}
static double mbr_simekraw_double(const char *p) {
	double v = 0.0;
	mb_get_binary_double(true, (void *)p, &v);
	return v;
}
/* IEEE 754 half precision to float */
static float mbr_simekraw_half(const char *p) {
	const unsigned int h = (unsigned int)((unsigned char)p[0]) | ((unsigned int)((unsigned char)p[1]) << 8);
	const unsigned int sign = (h >> 15) & 1;
	const unsigned int exponent = (h >> 10) & 0x1f;
	const unsigned int mantissa = h & 0x3ff;
	float v;
	if (exponent == 0)
		v = ldexpf((float)mantissa, -24);
	else if (exponent == 31)
		v = mantissa == 0 ? INFINITY : NAN;
	else
		v = ldexpf((float)(mantissa | 0x400), (int)exponent - 25);
	return sign ? -v : v;
}
/*--------------------------------------------------------------------*/
/* Datagram time (epoch seconds) from the FILETIME after the type. */
static double mbr_simekraw_time(const char *buffer) {
	const unsigned int low = (unsigned int)mbr_simekraw_int(&buffer[4]);
	const unsigned int high = (unsigned int)mbr_simekraw_int(&buffer[8]);
	const double ticks = (double)high * 4294967296.0 + (double)low;
	return ticks * 1.0e-7 - MBF_SIMEKRAW_EPOCH_DELTA;
}
/*--------------------------------------------------------------------*/
/* A datagram type: three upper-case letters and a digit. */
static bool mbr_simekraw_type_ok(const char *type) {
	return type[0] >= 'A' && type[0] <= 'Z' && type[1] >= 'A' && type[1] <= 'Z' && type[2] >= 'A' && type[2] <= 'Z' &&
	       type[3] >= '0' && type[3] <= '9';
}
/*--------------------------------------------------------------------*/
/* Read the next datagram into the buffer: *size bytes from the type on,
   followed by a zero byte; *start is the file position of its length.
   When the leading and trailing lengths differ or the start is not a
   datagram, the file is scanned forward one byte at a time for the next one.
   Datagrams whose type is not wanted (want returns false) are skipped with
   fseeko and give *size = 0 with their type in *type. Returns MB_FAILURE
   with MB_ERROR_EOF at the end of the file. */
static int mbr_simekraw_read_datagram(int verbose, FILE *fp, struct mbf_simekraw_struct *data, bool (*want)(const char *),
                                      char type[5], size_t *size, off_t *start, int *error) {
	char header[8];
	bool resync = false;
	while (true) {
		*start = ftello(fp);
		if (fread(header, 1, 8, fp) != 8) {
			*error = MB_ERROR_EOF;
			return MB_FAILURE;
		}
		const int length = mbr_simekraw_int(header);
		if (length < MBF_SIMEKRAW_DATAGRAM_MIN || length > MBF_SIMEKRAW_DATAGRAM_MAX || !mbr_simekraw_type_ok(&header[4])) {
			if (!resync && verbose > 0)
				fprintf(stderr, "Simrad raw datagram start not valid at byte %lld - resynchronizing\n", (long long)*start);
			resync = true;
			fseeko(fp, *start + 1, SEEK_SET);
			continue;
		}
		memcpy(type, &header[4], 4);
		type[4] = '\0';

		/* skip unwanted datagrams after checking the trailing length */
		if (want != NULL && !want(type)) {
			char trailer[4];
			if (fseeko(fp, *start + 4 + length, SEEK_SET) != 0 || fread(trailer, 1, 4, fp) != 4) {
				*error = MB_ERROR_EOF;
				return MB_FAILURE;
			}
			if (mbr_simekraw_int(trailer) != length) {
				resync = true;
				fseeko(fp, *start + 1, SEEK_SET);
				continue;
			}
			*size = 0;
			*error = MB_ERROR_NO_ERROR;
			return MB_SUCCESS;
		}

		/* read the datagram whole */
		if ((size_t)length + 5 > data->buffer_alloc) {
			data->buffer_alloc = 0;
			const int status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)length + 5, (void **)&data->buffer, error);
			if (status != MB_SUCCESS)
				return status;
			data->buffer_alloc = (size_t)length + 5;
		}
		memcpy(data->buffer, &header[4], 4);
		if (fread(&data->buffer[4], 1, (size_t)length, fp) != (size_t)length) {
			*error = MB_ERROR_EOF;
			return MB_FAILURE;
		}
		if (mbr_simekraw_int(&data->buffer[length]) != length) {
			if (!resync && verbose > 0)
				fprintf(stderr, "Simrad raw datagram %s at byte %lld has a bad trailing length - resynchronizing\n", type,
				        (long long)*start);
			resync = true;
			fseeko(fp, *start + 1, SEEK_SET);
			continue;
		}
		data->buffer[length] = '\0';
		*size = (size_t)length;
		*error = MB_ERROR_NO_ERROR;
		return MB_SUCCESS;
	}
}
/*--------------------------------------------------------------------*/
static int mbr_simekraw_series_add(int verbose, struct mbf_simekraw_series *series, double time_d, const double *values,
                                   int *error) {
	if (series->n >= series->alloc) {
		const int alloc = series->alloc > 0 ? 2 * series->alloc : 1024;
		int status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)alloc * sizeof(double), (void **)&series->time_d, error);
		if (status == MB_SUCCESS)
			status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)alloc * series->nvalues * sizeof(double),
			                     (void **)&series->values, error);
		if (status != MB_SUCCESS) {
			mbr_simekraw_free_series(verbose, series, error);
			return status;
		}
		series->alloc = alloc;
	}
	series->time_d[series->n] = time_d;
	memcpy(&series->values[(size_t)series->n * series->nvalues], values, (size_t)series->nvalues * sizeof(double));
	series->n++;
	return MB_SUCCESS;
}
/*--------------------------------------------------------------------*/
/* Index of the last time of the series not after time_d (-1 if none);
   the series are in file order, which is time order. */
static int mbr_simekraw_series_find(const struct mbf_simekraw_series *series, double time_d) {
	int lo = 0;
	int hi = series->n - 1;
	if (series->n == 0 || time_d < series->time_d[0])
		return -1;
	while (lo < hi) {
		const int mid = (lo + hi + 1) / 2;
		if (series->time_d[mid] <= time_d)
			lo = mid;
		else
			hi = mid - 1;
	}
	return lo;
}
/* Linear interpolation of value v at time_d (nearest value beyond the ends);
   angle: interpolate in degrees across 360. Returns false for an empty series. */
static bool mbr_simekraw_series_interp(const struct mbf_simekraw_series *series, int v, double time_d, bool angle,
                                       double *value) {
	if (series->n == 0)
		return false;
	const int i = mbr_simekraw_series_find(series, time_d);
	const int nv = series->nvalues;
	if (i < 0) {
		*value = series->values[v];
		return true;
	}
	if (i >= series->n - 1 || series->time_d[i + 1] <= series->time_d[i]) {
		*value = series->values[(size_t)i * nv + v];
		return true;
	}
	const double f = (time_d - series->time_d[i]) / (series->time_d[i + 1] - series->time_d[i]);
	const double a = series->values[(size_t)i * nv + v];
	double b = series->values[(size_t)(i + 1) * nv + v];
	if (angle) {
		if (b - a > 180.0)
			b -= 360.0;
		else if (b - a < -180.0)
			b += 360.0;
		*value = fmod(a + f * (b - a) + 360.0, 360.0);
	}
	else {
		*value = a + f * (b - a);
	}
	return true;
}
/* Index of the time of the series nearest time_d, or -1 if none within dt. */
static int mbr_simekraw_series_nearest(const struct mbf_simekraw_series *series, double time_d, double dt) {
	const int i = mbr_simekraw_series_find(series, time_d);
	int best = -1;
	double best_dt = dt;
	for (int j = i; j <= i + 1; j++) {
		if (j < 0 || j >= series->n)
			continue;
		const double d = fabs(series->time_d[j] - time_d);
		if (d <= best_dt) {
			best_dt = d;
			best = j;
		}
	}
	return best;
}
/*--------------------------------------------------------------------*/
/* NMEA fields: copy field number n (0 = the sentence name) of a sentence
   into field; returns false if the sentence has fewer fields. */
static bool mbr_simekraw_nmea_field(const char *sentence, int n, char *field, size_t size) {
	const char *p = sentence;
	for (int i = 0; i < n; i++) {
		p = strchr(p, ',');
		if (p == NULL)
			return false;
		p++;
	}
	size_t k = 0;
	while (p[k] != '\0' && p[k] != ',' && p[k] != '*' && p[k] != '\r' && p[k] != '\n' && k + 1 < size) {
		field[k] = p[k];
		k++;
	}
	field[k] = '\0';
	return true;
}
static bool mbr_simekraw_nmea_double(const char *sentence, int n, double *value) {
	char field[32];
	if (!mbr_simekraw_nmea_field(sentence, n, field, sizeof(field)) || field[0] == '\0')
		return false;
	char *end;
	*value = strtod(field, &end);
	return end != field;
}
/* latitude or longitude in degrees from ddmm.mmm (or dddmm.mmm) and a hemisphere */
static bool mbr_simekraw_nmea_angle(const char *sentence, int n, double *value) {
	double v;
	char hemisphere[4];
	if (!mbr_simekraw_nmea_double(sentence, n, &v) || !mbr_simekraw_nmea_field(sentence, n + 1, hemisphere, sizeof(hemisphere)))
		return false;
	const double degrees = floor(v / 100.0);
	*value = degrees + (v - 100.0 * degrees) / 60.0;
	if (hemisphere[0] == 'S' || hemisphere[0] == 'W')
		*value = -*value;
	return hemisphere[0] == 'N' || hemisphere[0] == 'S' || hemisphere[0] == 'E' || hemisphere[0] == 'W';
}
/* The checksum of a sentence, if it has one, must be right. */
static bool mbr_simekraw_nmea_checksum_ok(const char *sentence) {
	const char *star = strchr(sentence, '*');
	if (star == NULL)
		return true;
	unsigned int sum = 0;
	for (const char *p = sentence + 1; p < star; p++)
		sum ^= (unsigned char)*p;
	unsigned int given;
	if (sscanf(star + 1, "%2x", &given) != 1)
		return true;
	return given == sum;
}
/*--------------------------------------------------------------------*/
/* Add the position, heading or depth of one NMEA sentence to the series. */
static int mbr_simekraw_parse_nmea(int verbose, struct mbf_simekraw_struct *data, const char *text, double time_d,
                                   int *error) {
	const char *sentence = strchr(text, '$');
	if (sentence == NULL || strlen(sentence) < 7 || sentence[6] != ',' || !mbr_simekraw_nmea_checksum_ok(sentence))
		return MB_SUCCESS;
	const char *kind = &sentence[3];
	double values[2];
	int status = MB_SUCCESS;
	if (strncmp(kind, "GGA", 3) == 0) {
		double quality;
		if (mbr_simekraw_nmea_double(sentence, 6, &quality) && quality > 0.0 && mbr_simekraw_nmea_angle(sentence, 2, &values[1]) &&
		    mbr_simekraw_nmea_angle(sentence, 4, &values[0]))
			status = mbr_simekraw_series_add(verbose, &data->nav, time_d, values, error);
	}
	else if (strncmp(kind, "GLL", 3) == 0) {
		char valid[4] = "A";
		mbr_simekraw_nmea_field(sentence, 6, valid, sizeof(valid));
		if (valid[0] != 'V' && mbr_simekraw_nmea_angle(sentence, 1, &values[1]) && mbr_simekraw_nmea_angle(sentence, 3, &values[0]))
			status = mbr_simekraw_series_add(verbose, &data->nav, time_d, values, error);
	}
	else if (strncmp(kind, "RMC", 3) == 0) {
		char valid[4];
		if (mbr_simekraw_nmea_field(sentence, 2, valid, sizeof(valid)) && valid[0] == 'A' &&
		    mbr_simekraw_nmea_angle(sentence, 3, &values[1]) && mbr_simekraw_nmea_angle(sentence, 5, &values[0]))
			status = mbr_simekraw_series_add(verbose, &data->nav, time_d, values, error);
	}
	else if (strncmp(kind, "HDT", 3) == 0 || strncmp(kind, "HDG", 3) == 0) {
		if (mbr_simekraw_nmea_double(sentence, 1, &values[0]) && values[0] >= 0.0 && values[0] <= 360.0)
			status = mbr_simekraw_series_add(verbose, &data->heading, time_d, values, error);
	}
	else if (strncmp(kind, "DPT", 3) == 0) {
		/* depth below the transducer and the offset: positive from the
		   transducer to the waterline, negative to the keel */
		double offset = 0.0;
		if (mbr_simekraw_nmea_double(sentence, 1, &values[0]) && values[0] > 0.0) {
			mbr_simekraw_nmea_double(sentence, 2, &offset);
			if (offset > 0.0) {
				values[0] += offset;
				values[1] = 1.0; /* below the surface */
			}
			else {
				values[1] = 0.0; /* below the transducer */
			}
			status = mbr_simekraw_series_add(verbose, &data->depth, time_d, values, error);
		}
	}
	else if (strncmp(kind, "DBT", 3) == 0) {
		/* depth below the transducer in metres (field 3) */
		if (mbr_simekraw_nmea_double(sentence, 3, &values[0]) && values[0] > 0.0) {
			values[1] = 0.0;
			status = mbr_simekraw_series_add(verbose, &data->depth, time_d, values, error);
		}
	}
	return status;
}
/*--------------------------------------------------------------------*/
/* Bottom depths of each transceiver (BOT0: double, DEP0: three floats). */
static int mbr_simekraw_parse_bottom(int verbose, struct mbf_simekraw_struct *data, const char *buffer, size_t size,
                                     int *error) {
	const bool bot = strncmp(buffer, "BOT", 3) == 0;
	if (size < 16)
		return MB_SUCCESS;
	const int count = mbr_simekraw_int(&buffer[12]);
	const size_t step = bot ? 8 : 12;
	if (count < 1 || (size_t)count > (size - 16) / step)
		return MB_SUCCESS;
	double values[MBSYS_SIMRADEK_MAXCHANNELS];
	for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++)
		values[i] = 0.0;
	for (int i = 0; i < count && i < MBSYS_SIMRADEK_MAXCHANNELS; i++)
		values[i] = bot ? mbr_simekraw_double(&buffer[16 + 8 * i]) : mbr_simekraw_float(&buffer[16 + 12 * i]);
	return mbr_simekraw_series_add(verbose, &data->bottom, mbr_simekraw_time(buffer), values, error);
}
/*--------------------------------------------------------------------*/
static bool mbr_simekraw_want_prescan(const char *type) {
	return strncmp(type, "NME", 3) == 0 || strcmp(type, "MRU0") == 0 || strncmp(type, "BOT", 3) == 0 ||
	       strncmp(type, "DEP", 3) == 0;
}
/* Read the time series of a file. */
static int mbr_simekraw_prescan_file(int verbose, FILE *fp, struct mbf_simekraw_struct *data, bool bottom_only,
                                     int *error) {
	char type[5];
	size_t size;
	off_t start;
	int status = MB_SUCCESS;
	while (status == MB_SUCCESS) {
		status = mbr_simekraw_read_datagram(verbose, fp, data, mbr_simekraw_want_prescan, type, &size, &start, error);
		if (status != MB_SUCCESS || size == 0)
			continue;
		const char *buffer = data->buffer;
		const double time_d = mbr_simekraw_time(buffer);
		if (strncmp(type, "BOT", 3) == 0 || strncmp(type, "DEP", 3) == 0) {
			status = mbr_simekraw_parse_bottom(verbose, data, buffer, size, error);
		}
		else if (bottom_only) {
			continue;
		}
		else if (strcmp(type, "NME0") == 0) {
			status = mbr_simekraw_parse_nmea(verbose, data, &buffer[12], time_d, error);
		}
		else if (strcmp(type, "NME1") == 0 && size > 44) {
			status = mbr_simekraw_parse_nmea(verbose, data, &buffer[44], time_d, error);
		}
		else if (strcmp(type, "MRU0") == 0 && size >= 28) {
			double values[4];
			for (int i = 0; i < 4; i++)
				values[i] = mbr_simekraw_float(&buffer[12 + 4 * i]);
			status = mbr_simekraw_series_add(verbose, &data->motion, time_d, values, error);
		}
	}
	if (*error == MB_ERROR_EOF) {
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;
	}
	return status;
}
/* Read the time series of the file and of its *.bot or *.out file, then
   return to the start. */
static int mbr_simekraw_prescan(int verbose, struct mb_io_struct *mb_io_ptr, struct mbf_simekraw_struct *data, int *error) {
	data->prescanned = true;
	const off_t start = ftello(mb_io_ptr->mbfp);
	int status = mbr_simekraw_prescan_file(verbose, mb_io_ptr->mbfp, data, false, error);
	fseeko(mb_io_ptr->mbfp, start, SEEK_SET);
	if (status != MB_SUCCESS)
		return status;

	/* bottom depths of a *.bot or *.out file of the same name */
	if (data->bottom.n == 0) {
		char path[MB_PATH_MAXLINE];
		strncpy(path, mb_io_ptr->file, MB_PATH_MAXLINE - 5);
		path[MB_PATH_MAXLINE - 5] = '\0';
		char *dot = strrchr(path, '.');
		char *slash = strrchr(path, '/');
		if (dot != NULL && (slash == NULL || dot > slash)) {
			const char *suffixes[4] = {".bot", ".BOT", ".out", ".OUT"};
			for (int i = 0; i < 4 && data->bottom.n == 0; i++) {
				strcpy(dot, suffixes[i]);
				FILE *fp = fopen(path, "rb");
				if (fp != NULL) {
					status = mbr_simekraw_prescan_file(verbose, fp, data, true, error);
					fclose(fp);
					if (verbose > 0 && data->bottom.n > 0)
						fprintf(stderr, "Read %d bottom depths from %s\n", data->bottom.n, path);
				}
			}
		}
	}
	return status;
}
/*--------------------------------------------------------------------*/
/* Fixed-length string from the buffer, without trailing blanks. */
static void mbr_simekraw_string(const char *from, size_t n, char *to, size_t size) {
	size_t k = 0;
	while (k < n && k + 1 < size && from[k] != '\0') {
		to[k] = from[k];
		k++;
	}
	while (k > 0 && (to[k - 1] == ' ' || to[k - 1] == '\r' || to[k - 1] == '\n'))
		k--;
	to[k] = '\0';
}
/* Transceiver type from a channel id ("WBT HP 730166-1 12-16" gives "WBT HP"):
   the words before the first word that starts with a digit. */
static void mbr_simekraw_type_from_id(const char *channel_id, char *type, size_t size) {
	size_t k = 0;
	const char *p = channel_id;
	while (*p != '\0' && k + 1 < size) {
		while (*p == ' ')
			p++;
		if (*p == '\0' || (*p >= '0' && *p <= '9'))
			break;
		if (k > 0 && k + 1 < size)
			type[k++] = ' ';
		while (*p != '\0' && *p != ' ' && k + 1 < size)
			type[k++] = *p++;
	}
	type[k] = '\0';
}
/*--------------------------------------------------------------------*/
/* EK60 configuration datagram. */
static int mbr_simekraw_parse_con0(int verbose, struct mbsys_simradek_struct *store, const char *buffer, size_t size) {
	if (size < 12 + MBF_SIMEKRAW_CON0_HEADER)
		return MB_FAILURE;
	const char *p = &buffer[12];
	const int count = mbr_simekraw_int(&p[512]);
	if (count < 1 || count > MBSYS_SIMRADEK_MAXCHANNELS ||
	    12 + MBF_SIMEKRAW_CON0_HEADER + (size_t)count * MBF_SIMEKRAW_CON0_TRANSCEIVER > size) {
		if (verbose > 0)
			fprintf(stderr, "Simrad raw CON0 datagram with %d transceivers - not used\n", count);
		return MB_FAILURE;
	}
	store->family = MBSYS_SIMRADEK_FAMILY_EK60;
	mbr_simekraw_string(&p[256], 128, store->sounder_name, MBSYS_SIMRADEK_NAME_LENGTH);
	store->nchannels = count;
	for (int i = 0; i < count; i++) {
		const char *t = &p[MBF_SIMEKRAW_CON0_HEADER + i * MBF_SIMEKRAW_CON0_TRANSCEIVER];
		struct mbsys_simradek_channel *channel = &store->channel[i];
		mbr_simekraw_string(t, 128, channel->channel_id, MBSYS_SIMRADEK_CHANNELID_LENGTH);
		strcpy(channel->transceiver_type, "GPT");
		channel->transducer_name[0] = '\0';
		channel->frequency = mbr_simekraw_float(&t[132]);
		channel->equivalent_beam_angle = mbr_simekraw_float(&t[140]);
		channel->beamwidth_alongship = mbr_simekraw_float(&t[144]);
		channel->beamwidth_athwartship = mbr_simekraw_float(&t[148]);
		channel->beam_type = mbr_simekraw_int(&t[128]);
		channel->angle_sensitivity_alongship = mbr_simekraw_float(&t[152]);
		channel->angle_sensitivity_athwartship = mbr_simekraw_float(&t[156]);
		channel->angle_offset_alongship = mbr_simekraw_float(&t[160]);
		channel->angle_offset_athwartship = mbr_simekraw_float(&t[164]);
		channel->offset_x = mbr_simekraw_float(&t[168]);
		channel->offset_y = mbr_simekraw_float(&t[172]);
		channel->offset_z = mbr_simekraw_float(&t[176]);
		channel->ntable = 5;
		for (int j = 0; j < 5; j++) {
			channel->pulse_table[j] = mbr_simekraw_float(&t[192 + 4 * j]);
			channel->gain_table[j] = mbr_simekraw_float(&t[220 + 4 * j]);
			channel->sa_table[j] = mbr_simekraw_float(&t[248 + 4 * j]);
		}
		channel->impedance_transceiver = 0.0;
		channel->rx_sample_frequency = 0.0;
		channel->nfilter[0] = channel->nfilter[1] = 0;
		channel->tau_cache = 0.0;
	}
	return MB_SUCCESS;
}
/*--------------------------------------------------------------------*/
/* Minimal XML access: the next start tag after *pos, its name and the end
   of its attributes. */
static bool mbr_simekraw_xml_next(const char *text, size_t *pos, char *name, size_t size, const char **tag,
                                  const char **tag_end) {
	const char *p = text + *pos;
	while ((p = strchr(p, '<')) != NULL) {
		if (p[1] == '/' || p[1] == '?' || p[1] == '!') {
			p++;
			continue;
		}
		size_t k = 0;
		const char *q = p + 1;
		while (*q != '\0' && *q != ' ' && *q != '>' && *q != '/' && *q != '\t' && *q != '\r' && *q != '\n') {
			if (k + 1 < size)
				name[k++] = *q;
			q++;
		}
		name[k] = '\0';
		const char *e = strchr(q, '>');
		if (e == NULL)
			return false;
		*tag = q;
		*tag_end = e;
		*pos = (size_t)(e - text) + 1;
		return true;
	}
	return false;
}
/* The value of attribute name of a tag (false if it has none). */
static bool mbr_simekraw_xml_attr(const char *tag, const char *tag_end, const char *name, char *value, size_t size) {
	const size_t n = strlen(name);
	for (const char *p = tag; p + n + 2 <= tag_end; p++) {
		if ((p == tag || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\r' || p[-1] == '\n') && strncmp(p, name, n) == 0 &&
		    p[n] == '=' && p[n + 1] == '"') {
			const char *v = p + n + 2;
			const char *e = v;
			while (e < tag_end && *e != '"')
				e++;
			size_t k = 0;
			while (v + k < e && k + 1 < size) {
				value[k] = v[k];
				k++;
			}
			value[k] = '\0';
			return true;
		}
	}
	return false;
}
static bool mbr_simekraw_xml_double(const char *tag, const char *tag_end, const char *name, double *value) {
	char text[64];
	if (!mbr_simekraw_xml_attr(tag, tag_end, name, text, sizeof(text)))
		return false;
	char *end;
	const double v = strtod(text, &end);
	if (end == text)
		return false;
	*value = v;
	return true;
}
/* A table of values separated by ';' (at most MBSYS_SIMRADEK_MAXTABLE). */
static int mbr_simekraw_xml_table(const char *tag, const char *tag_end, const char *name, double *table) {
	char text[1024];
	if (!mbr_simekraw_xml_attr(tag, tag_end, name, text, sizeof(text)))
		return 0;
	int n = 0;
	char *p = text;
	while (*p != '\0' && n < MBSYS_SIMRADEK_MAXTABLE) {
		char *end;
		const double v = strtod(p, &end);
		if (end == p)
			break;
		table[n++] = v;
		p = end;
		while (*p == ';' || *p == ' ')
			p++;
	}
	return n;
}
/*--------------------------------------------------------------------*/
/* EK80 XML0 configuration. */
static void mbr_simekraw_parse_configuration(int verbose, struct mbsys_simradek_struct *store, const char *text) {
	store->family = MBSYS_SIMRADEK_FAMILY_EK80;
	store->nchannels = 0;
	size_t pos = 0;
	char name[64];
	const char *tag;
	const char *tag_end;
	char transceiver_type[MBSYS_SIMRADEK_NAME_LENGTH] = "";
	double impedance = 0.0;
	double rx_fs = 0.0;
	bool in_transducers = false;
	int current = -1;
	while (mbr_simekraw_xml_next(text, &pos, name, sizeof(name), &tag, &tag_end)) {
		if (strcmp(name, "Header") == 0) {
			mbr_simekraw_xml_attr(tag, tag_end, "ApplicationName", store->sounder_name, MBSYS_SIMRADEK_NAME_LENGTH);
		}
		else if (strcmp(name, "Transceiver") == 0) {
			if (!mbr_simekraw_xml_attr(tag, tag_end, "TransceiverType", transceiver_type, sizeof(transceiver_type)))
				transceiver_type[0] = '\0';
			impedance = 0.0;
			mbr_simekraw_xml_double(tag, tag_end, "Impedance", &impedance);
			rx_fs = 0.0;
			mbr_simekraw_xml_double(tag, tag_end, "RxSampleFrequency", &rx_fs);
			current = -1;
		}
		else if (strcmp(name, "Channel") == 0 && !in_transducers) {
			if (store->nchannels >= MBSYS_SIMRADEK_MAXCHANNELS) {
				if (verbose > 0)
					fprintf(stderr, "Simrad raw configuration with more than %d channels - the others are not used\n",
					        MBSYS_SIMRADEK_MAXCHANNELS);
				current = -1;
				continue;
			}
			current = store->nchannels++;
			struct mbsys_simradek_channel *channel = &store->channel[current];
			/* keep the arrays of the channel for reuse */
			float *filter[2] = {channel->filter[0], channel->filter[1]};
			int filter_alloc[2] = {channel->filter_alloc[0], channel->filter_alloc[1]};
			float *replica = channel->replica;
			const int replica_alloc = channel->replica_alloc;
			double *par = channel->par;
			const int par_alloc = channel->par_alloc;
			memset(channel, 0, sizeof(struct mbsys_simradek_channel));
			channel->filter[0] = filter[0];
			channel->filter[1] = filter[1];
			channel->filter_alloc[0] = filter_alloc[0];
			channel->filter_alloc[1] = filter_alloc[1];
			channel->replica = replica;
			channel->replica_alloc = replica_alloc;
			channel->par = par;
			channel->par_alloc = par_alloc;
			mbr_simekraw_xml_attr(tag, tag_end, "ChannelID", channel->channel_id, MBSYS_SIMRADEK_CHANNELID_LENGTH);
			if (transceiver_type[0] != '\0')
				strncpy(channel->transceiver_type, transceiver_type, MBSYS_SIMRADEK_NAME_LENGTH - 1);
			else
				mbr_simekraw_type_from_id(channel->channel_id, channel->transceiver_type, MBSYS_SIMRADEK_NAME_LENGTH);
			channel->impedance_transceiver = impedance;
			channel->rx_sample_frequency = rx_fs;
			mbr_simekraw_xml_double(tag, tag_end, "RxSampleFrequency", &channel->rx_sample_frequency);
			channel->ntable = mbr_simekraw_xml_table(tag, tag_end, "PulseDuration", channel->pulse_table);
			if (channel->ntable == 0)
				channel->ntable = mbr_simekraw_xml_table(tag, tag_end, "PulseLength", channel->pulse_table);
		}
		else if (strcmp(name, "Transducer") == 0 && !in_transducers && current >= 0) {
			struct mbsys_simradek_channel *channel = &store->channel[current];
			mbr_simekraw_xml_attr(tag, tag_end, "TransducerName", channel->transducer_name, MBSYS_SIMRADEK_NAME_LENGTH);
			mbr_simekraw_xml_double(tag, tag_end, "Frequency", &channel->frequency);
			mbr_simekraw_xml_double(tag, tag_end, "EquivalentBeamAngle", &channel->equivalent_beam_angle);
			mbr_simekraw_xml_double(tag, tag_end, "BeamWidthAlongship", &channel->beamwidth_alongship);
			mbr_simekraw_xml_double(tag, tag_end, "BeamWidthAthwartship", &channel->beamwidth_athwartship);
			double beam_type = 0.0;
			mbr_simekraw_xml_double(tag, tag_end, "BeamType", &beam_type);
			channel->beam_type = (int)beam_type;
			mbr_simekraw_xml_double(tag, tag_end, "AngleSensitivityAlongship", &channel->angle_sensitivity_alongship);
			mbr_simekraw_xml_double(tag, tag_end, "AngleSensitivityAthwartship", &channel->angle_sensitivity_athwartship);
			mbr_simekraw_xml_double(tag, tag_end, "AngleOffsetAlongship", &channel->angle_offset_alongship);
			mbr_simekraw_xml_double(tag, tag_end, "AngleOffsetAthwartship", &channel->angle_offset_athwartship);
			const int ngain = mbr_simekraw_xml_table(tag, tag_end, "Gain", channel->gain_table);
			const int nsa = mbr_simekraw_xml_table(tag, tag_end, "SaCorrection", channel->sa_table);
			if (ngain < channel->ntable || nsa < channel->ntable) {
				if (verbose > 0)
					fprintf(stderr, "Simrad raw channel %s: %d pulse durations, %d gains, %d Sa corrections\n",
					        channel->channel_id, channel->ntable, ngain, nsa);
				channel->ntable = ngain < nsa ? ngain : nsa;
				if (channel->ntable > 0 && ngain < 1)
					channel->ntable = 0;
			}
			mbr_simekraw_xml_double(tag, tag_end, "TransducerOffsetZ", &channel->offset_z);
		}
		else if (strcmp(name, "FrequencyPar") == 0 && !in_transducers && current >= 0) {
			/* broadband calibration of the channel's transducer: a row per frequency */
			struct mbsys_simradek_channel *channel = &store->channel[current];
			const char *names[MBSYS_SIMRADEK_NPAR] = {"Frequency", "Gain", "Impedance", "BeamWidthAlongship",
			                                          "BeamWidthAthwartship", "AngleOffsetAlongship",
			                                          "AngleOffsetAthwartship"};
			double row[MBSYS_SIMRADEK_NPAR];
			bool ok = true;
			for (int k = 0; k < MBSYS_SIMRADEK_NPAR && ok; k++)
				ok = mbr_simekraw_xml_double(tag, tag_end, names[k], &row[k]);
			if (!ok)
				continue;
			const int needed = (channel->npar + 1) * MBSYS_SIMRADEK_NPAR;
			if (channel->par_alloc < needed) {
				const int alloc = needed > 2 * channel->par_alloc ? needed + 64 * MBSYS_SIMRADEK_NPAR : 2 * channel->par_alloc;
				int error = MB_ERROR_NO_ERROR;
				if (mb_reallocd(verbose, __FILE__, __LINE__, (size_t)alloc * sizeof(double), (void **)&channel->par,
				                &error) != MB_SUCCESS) {
					channel->par_alloc = 0;
					channel->npar = 0;
					continue;
				}
				channel->par_alloc = alloc;
			}
			memcpy(&channel->par[(size_t)channel->npar * MBSYS_SIMRADEK_NPAR], row, sizeof(row));
			channel->npar++;
		}
		else if (strcmp(name, "Transducers") == 0) {
			in_transducers = true;
		}
		else if (strcmp(name, "Transducer") == 0 && in_transducers) {
			char transducer_name[MBSYS_SIMRADEK_NAME_LENGTH];
			if (!mbr_simekraw_xml_attr(tag, tag_end, "TransducerName", transducer_name, sizeof(transducer_name)))
				continue;
			for (int i = 0; i < store->nchannels; i++) {
				struct mbsys_simradek_channel *channel = &store->channel[i];
				if (strcmp(channel->transducer_name, transducer_name) == 0) {
					mbr_simekraw_xml_double(tag, tag_end, "TransducerOffsetX", &channel->offset_x);
					mbr_simekraw_xml_double(tag, tag_end, "TransducerOffsetY", &channel->offset_y);
					mbr_simekraw_xml_double(tag, tag_end, "TransducerOffsetZ", &channel->offset_z);
				}
			}
		}
		else if (strcmp(name, "ConfiguredSensors") == 0) {
			in_transducers = false;
		}
	}
}
/* EK80 XML0 environment. */
static void mbr_simekraw_parse_environment(struct mbsys_simradek_struct *store, struct mbf_simekraw_struct *data,
                                           const char *text) {
	size_t pos = 0;
	char name[64];
	const char *tag;
	const char *tag_end;
	while (mbr_simekraw_xml_next(text, &pos, name, sizeof(name), &tag, &tag_end)) {
		if (strcmp(name, "Environment") == 0) {
			mbr_simekraw_xml_double(tag, tag_end, "SoundSpeed", &store->env_sound_speed);
			mbr_simekraw_xml_double(tag, tag_end, "Temperature", &store->env_temperature);
			mbr_simekraw_xml_double(tag, tag_end, "Salinity", &store->env_salinity);
			mbr_simekraw_xml_double(tag, tag_end, "Depth", &store->env_depth);
			mbr_simekraw_xml_double(tag, tag_end, "Acidity", &store->env_acidity);
			mbr_simekraw_xml_double(tag, tag_end, "WaterLevelDraft", &data->water_level_draft);
			return;
		}
	}
}
/* Index of the channel with this id, -1 if none. */
static int mbr_simekraw_channel_index(const struct mbsys_simradek_struct *store, const char *channel_id) {
	for (int i = 0; i < store->nchannels; i++)
		if (strcmp(store->channel[i].channel_id, channel_id) == 0)
			return i;
	return -1;
}
/* EK80 XML0 parameters of the next samples of each channel named. */
static void mbr_simekraw_parse_parameter(const struct mbsys_simradek_struct *store, struct mbf_simekraw_struct *data,
                                         const char *text) {
	size_t pos = 0;
	char name[64];
	const char *tag;
	const char *tag_end;
	while (mbr_simekraw_xml_next(text, &pos, name, sizeof(name), &tag, &tag_end)) {
		if (strcmp(name, "Channel") != 0)
			continue;
		char channel_id[MBSYS_SIMRADEK_CHANNELID_LENGTH];
		if (!mbr_simekraw_xml_attr(tag, tag_end, "ChannelID", channel_id, sizeof(channel_id)))
			continue;
		const int i = mbr_simekraw_channel_index(store, channel_id);
		if (i < 0)
			continue;
		struct mbf_simekraw_parameter *parameter = &data->parameter[i];
		memset(parameter, 0, sizeof(struct mbf_simekraw_parameter));
		double pulse_form = 0.0;
		mbr_simekraw_xml_double(tag, tag_end, "PulseForm", &pulse_form);
		parameter->pulse_form = pulse_form == 0.0 ? MBSYS_SIMRADEK_PULSE_CW : MBSYS_SIMRADEK_PULSE_FM;
		mbr_simekraw_xml_double(tag, tag_end, "Frequency", &parameter->frequency);
		mbr_simekraw_xml_double(tag, tag_end, "FrequencyStart", &parameter->frequency_start);
		mbr_simekraw_xml_double(tag, tag_end, "FrequencyEnd", &parameter->frequency_end);
		if (!mbr_simekraw_xml_double(tag, tag_end, "PulseDuration", &parameter->pulse_duration))
			mbr_simekraw_xml_double(tag, tag_end, "PulseLength", &parameter->pulse_duration);
		mbr_simekraw_xml_double(tag, tag_end, "SampleInterval", &parameter->sample_interval);
		mbr_simekraw_xml_double(tag, tag_end, "TransmitPower", &parameter->transmit_power);
		mbr_simekraw_xml_double(tag, tag_end, "Slope", &parameter->slope);
		mbr_simekraw_xml_double(tag, tag_end, "SoundVelocity", &parameter->sound_velocity);
		parameter->valid = parameter->sample_interval > 0.0;
	}
}
/*--------------------------------------------------------------------*/
/* EK80 FIL1 filter of one channel and stage. */
static int mbr_simekraw_parse_fil1(int verbose, struct mbsys_simradek_struct *store, const char *buffer, size_t size,
                                   int *error) {
	if (size < 12 + MBF_SIMEKRAW_FIL1_HEADER)
		return MB_SUCCESS;
	const char *p = &buffer[12];
	const int stage = mbr_simekraw_short(&p[0]);
	char channel_id[MBSYS_SIMRADEK_CHANNELID_LENGTH];
	mbr_simekraw_string(&p[4], 128, channel_id, sizeof(channel_id));
	const int ncoefficients = mbr_simekraw_short(&p[132]);
	const int decimation = mbr_simekraw_short(&p[134]);
	const int i = mbr_simekraw_channel_index(store, channel_id);
	if (i < 0 || stage < 1 || stage > 2 || ncoefficients < 1 ||
	    12 + MBF_SIMEKRAW_FIL1_HEADER + 8 * (size_t)ncoefficients > size)
		return MB_SUCCESS;
	struct mbsys_simradek_channel *channel = &store->channel[i];
	const int k = stage - 1;
	if (channel->filter_alloc[k] < 2 * ncoefficients) {
		channel->filter_alloc[k] = 0;
		channel->nfilter[k] = 0;
		const int status = mb_reallocd(verbose, __FILE__, __LINE__, 2 * (size_t)ncoefficients * sizeof(float),
		                               (void **)&channel->filter[k], error);
		if (status != MB_SUCCESS)
			return status;
		channel->filter_alloc[k] = 2 * ncoefficients;
	}
	for (int j = 0; j < 2 * ncoefficients; j++)
		channel->filter[k][j] = (float)mbr_simekraw_float(&p[MBF_SIMEKRAW_FIL1_HEADER + 4 * j]);
	channel->nfilter[k] = ncoefficients;
	channel->decimation[k] = decimation;
	channel->tau_cache = 0.0;
	channel->nreplica = 0;
	return MB_SUCCESS;
}
/*--------------------------------------------------------------------*/
/* Sea water absorption (dB/m) after Francois and Garrison (1982), as in
   echopype for EK80 data: frequency in Hz, pressure in dbar. */
static double mbr_simekraw_absorption(double frequency, double temperature, double salinity, double pressure, double pH,
                                      double c) {
	const double f = frequency / 1000.0;
	const double A1 = 8.86 / c * pow(10.0, 0.78 * pH - 5.0);
	const double P1 = 1.0;
	const double f1 = 2.8 * sqrt(salinity / 35.0) * pow(10.0, 4.0 - 1245.0 / (temperature + 273.0));
	const double A2 = 21.44 * salinity / c * (1.0 + 0.025 * temperature);
	const double P2 = 1.0 - 1.37e-4 * pressure + 6.2e-9 * pressure * pressure;
	const double f2 = 8.17 * pow(10.0, 8.0 - 1990.0 / (temperature + 273.0)) / (1.0 + 0.0018 * (salinity - 35.0));
	const double P3 = 1.0 - 3.83e-5 * pressure + 4.9e-10 * pressure * pressure;
	double A3;
	if (temperature < 20.0)
		A3 = 4.937e-4 - 2.59e-5 * temperature + 9.11e-7 * temperature * temperature -
		     1.5e-8 * temperature * temperature * temperature;
	else
		A3 = 3.964e-4 - 1.146e-5 * temperature + 1.45e-7 * temperature * temperature -
		     6.5e-10 * temperature * temperature * temperature;
	const double a =
	    A1 * P1 * f1 * f * f / (f * f + f1 * f1) + A2 * P2 * f2 * f * f / (f * f + f2 * f2) + A3 * P3 * f * f;
	return a / 1000.0;
}
/*--------------------------------------------------------------------*/
/* Make room for count samples of channel i of the ping. */
static int mbr_simekraw_samples_alloc(int verbose, struct mbsys_simradek_ping_channel *ping, int count, int *error) {
	if (ping->power_alloc < count) {
		ping->power_alloc = 0;
		const int status = mb_reallocd(verbose, __FILE__, __LINE__, (size_t)count * sizeof(float), (void **)&ping->power, error);
		if (status != MB_SUCCESS)
			return status;
		ping->power_alloc = count;
	}
	return MB_SUCCESS;
}
/* Keep count pairs of angle bytes (athwartship, alongship) of a ping channel. */
static int mbr_simekraw_angles_copy(int verbose, struct mbsys_simradek_ping_channel *ping, const char *from, int count,
                                    int *error) {
	ping->angle_count = 0;
	if (ping->angles_alloc < 2 * count) {
		ping->angles_alloc = 0;
		const int status = mb_reallocd(verbose, __FILE__, __LINE__, 2 * (size_t)count, (void **)&ping->angles, error);
		if (status != MB_SUCCESS)
			return status;
		ping->angles_alloc = 2 * count;
	}
	memcpy(ping->angles, from, 2 * (size_t)count);
	ping->angle_count = count;
	return MB_SUCCESS;
}
/*--------------------------------------------------------------------*/
/* EK60 RAW0 samples; returns the channel index or -1 if not used. */
static int mbr_simekraw_parse_raw0(int verbose, struct mbsys_simradek_struct *store, const char *buffer, size_t size,
                                   int *error) {
	if (size < 12 + MBF_SIMEKRAW_RAW0_HEADER || store->family != MBSYS_SIMRADEK_FAMILY_EK60)
		return -1;
	const char *p = &buffer[12];
	const int i = mbr_simekraw_short(&p[0]) - 1;
	const int mode = mbr_simekraw_short(&p[2]);
	const int offset = mbr_simekraw_int(&p[64]);
	const int count = mbr_simekraw_int(&p[68]);
	const size_t needed = ((mode & 1) ? 2 * (size_t)count : 0) + ((mode & 2) ? 2 * (size_t)count : 0);
	if (i < 0 || i >= store->nchannels || count < 0 || count > MBSYS_SIMRADEK_MAXSAMPLES || offset < 0 ||
	    12 + MBF_SIMEKRAW_RAW0_HEADER + needed > size) {
		if (verbose > 0)
			fprintf(stderr, "Simrad raw RAW0 datagram of channel %d with %d samples - skipped\n", i + 1, count);
		return -1;
	}
	struct mbsys_simradek_ping_channel *ping = &store->ping[i];
	ping->present = true;
	ping->pulse_form = MBSYS_SIMRADEK_PULSE_CW;
	ping->transducer_depth = mbr_simekraw_float(&p[4]);
	ping->frequency = mbr_simekraw_float(&p[8]);
	ping->frequency_end = ping->frequency;
	ping->transmit_power = mbr_simekraw_float(&p[12]);
	ping->pulse_duration = mbr_simekraw_float(&p[16]);
	ping->sample_interval = mbr_simekraw_float(&p[24]);
	ping->sound_speed = mbr_simekraw_float(&p[28]);
	ping->absorption = mbr_simekraw_float(&p[32]);
	ping->heave = mbr_simekraw_float(&p[36]);
	ping->roll = mbr_simekraw_float(&p[40]);
	ping->pitch = mbr_simekraw_float(&p[44]);
	ping->heading = mbr_simekraw_float(&p[52]);
	ping->slope = 0.0;
	ping->data_type = mode;
	ping->nsectors = 0;
	ping->offset = offset;
	ping->count = (mode & 1) ? count : 0;
	if (mbr_simekraw_samples_alloc(verbose, ping, ping->count, error) != MB_SUCCESS) {
		ping->present = false;
		return -1;
	}
	for (int k = 0; k < ping->count; k++)
		ping->power[k] = (float)(mbr_simekraw_short(&p[MBF_SIMEKRAW_RAW0_HEADER + 2 * k]) * MBF_SIMEKRAW_POWER_STEP);
	ping->angle_count = 0;
	if ((mode & 3) == 3 && mbr_simekraw_angles_copy(verbose, ping, &p[MBF_SIMEKRAW_RAW0_HEADER + 2 * (size_t)count], count,
	                                                error) != MB_SUCCESS) {
		ping->present = false;
		return -1;
	}
	return i;
}
/*--------------------------------------------------------------------*/
/* EK80 RAW3 samples; returns the channel index or -1 if not used. */
static int mbr_simekraw_parse_raw3(int verbose, struct mbsys_simradek_struct *store, struct mbf_simekraw_struct *data,
                                   const char *buffer, size_t size, int *error) {
	if (size < 12 + MBF_SIMEKRAW_RAW3_HEADER || store->family != MBSYS_SIMRADEK_FAMILY_EK80)
		return -1;
	const char *p = &buffer[12];
	char channel_id[MBSYS_SIMRADEK_CHANNELID_LENGTH];
	mbr_simekraw_string(p, 128, channel_id, sizeof(channel_id));
	const int data_type = mbr_simekraw_short(&p[128]) & 0xffff;
	const int offset = mbr_simekraw_int(&p[132]);
	const int count = mbr_simekraw_int(&p[136]);
	const int i = mbr_simekraw_channel_index(store, channel_id);
	const int nsectors = (data_type & 0x0c) ? (data_type >> 8) : 0;
	const size_t component = (data_type & 0x08) ? 4 : 2;
	const size_t needed = nsectors > 0 ? 2 * component * (size_t)nsectors * (size_t)count
	                                   : ((data_type & 1) ? 2 * (size_t)count : 0) + ((data_type & 2) ? 2 * (size_t)count : 0);
	if (i < 0 || !data->parameter[i].valid || count < 0 || count > MBSYS_SIMRADEK_MAXSAMPLES || offset < 0 ||
	    (nsectors == 0 && !(data_type & 1)) || nsectors > 4 || 12 + MBF_SIMEKRAW_RAW3_HEADER + needed > size) {
		if (verbose > 0)
			fprintf(stderr, "Simrad raw RAW3 datagram of channel %s (data type 0x%x, %d samples) - skipped\n", channel_id,
			        data_type, count);
		return -1;
	}
	const struct mbf_simekraw_parameter *parameter = &data->parameter[i];
	struct mbsys_simradek_channel *channel = &store->channel[i];
	struct mbsys_simradek_ping_channel *ping = &store->ping[i];
	ping->present = true;
	ping->pulse_form = parameter->pulse_form;
	if (parameter->pulse_form == MBSYS_SIMRADEK_PULSE_CW) {
		ping->frequency = parameter->frequency > 0.0 ? parameter->frequency : channel->frequency;
		ping->frequency_end = ping->frequency;
	}
	else {
		ping->frequency = parameter->frequency_start;
		ping->frequency_end = parameter->frequency_end;
	}
	ping->pulse_duration = parameter->pulse_duration;
	ping->sample_interval = parameter->sample_interval;
	ping->transmit_power = parameter->transmit_power;
	ping->slope = parameter->slope;
	ping->sound_speed = store->env_sound_speed > 0.0
	                        ? store->env_sound_speed
	                        : (parameter->sound_velocity > 0.0 ? parameter->sound_velocity : 1500.0);
	const double f_cal = ping->pulse_form == MBSYS_SIMRADEK_PULSE_CW ? channel->frequency
	                                                                 : 0.5 * (ping->frequency + ping->frequency_end);
	ping->absorption = mbr_simekraw_absorption(f_cal, store->env_temperature, store->env_salinity, store->env_depth,
	                                           store->env_acidity, ping->sound_speed);
	ping->compressed = false;
	ping->transducer_depth = channel->offset_z - data->water_level_draft;
	ping->heave = ping->roll = ping->pitch = ping->heading = 0.0;
	ping->data_type = data_type;
	ping->nsectors = nsectors;
	ping->offset = offset;
	ping->count = count;
	if (mbr_simekraw_samples_alloc(verbose, ping, count, error) != MB_SUCCESS) {
		ping->present = false;
		return -1;
	}
	const char *s = &p[MBF_SIMEKRAW_RAW3_HEADER];
	ping->angle_count = 0;
	if (nsectors == 0) {
		for (int k = 0; k < count; k++)
			ping->power[k] = (float)(mbr_simekraw_short(&s[2 * k]) * MBF_SIMEKRAW_POWER_STEP);
		if ((data_type & 3) == 3 && mbr_simekraw_angles_copy(verbose, ping, &s[2 * (size_t)count], count, error) != MB_SUCCESS) {
			ping->present = false;
			return -1;
		}
	}
	else {
		/* received power from the mean of the sectors (Kongsberg, echopype):
		   prx = n |mean|^2 / (2 sqrt 2)^2 ((z_er + z_et) / z_er)^2 / z_et */
		/* the transducer impedance of the broadband calibration where there is one (echopype) */
		double z_et = MBF_SIMEKRAW_Z_TRANSDUCER;
		if (!mbsys_simradek_par(channel, MBSYS_SIMRADEK_PAR_IMPEDANCE, f_cal, &z_et) || !(z_et > 0.0))
			z_et = MBF_SIMEKRAW_Z_TRANSDUCER;
		const double z_er = channel->impedance_transceiver > 0.0 ? channel->impedance_transceiver : MBF_SIMEKRAW_Z_TRANSCEIVER;
		const double factor = nsectors / 8.0 * ((z_er + z_et) / z_er) * ((z_er + z_et) / z_er) / z_et;
		/* the samples of each sector are kept for the angles */
		const int nfloats = 2 * nsectors * count;
		if (ping->sectors_alloc < nfloats) {
			ping->sectors_alloc = 0;
			if (mb_reallocd(verbose, __FILE__, __LINE__, (size_t)nfloats * sizeof(float), (void **)&ping->sectors, error) !=
			    MB_SUCCESS) {
				ping->present = false;
				return -1;
			}
			ping->sectors_alloc = nfloats;
		}
		for (int k = 0; k < count; k++) {
			for (int j = 0; j < nsectors; j++) {
				const char *v = &s[((size_t)k * nsectors + j) * 2 * component];
				float *keep = &ping->sectors[((size_t)k * nsectors + j) * 2];
				if (component == 4) {
					keep[0] = (float)mbr_simekraw_float(v);
					keep[1] = (float)mbr_simekraw_float(v + 4);
				}
				else {
					keep[0] = mbr_simekraw_half(v);
					keep[1] = mbr_simekraw_half(v + 2);
				}
			}
		}

		/* FM: pulse compression of each sector with the replica of the transmit pulse, as
		   echopype: y[n] = sum_q x[n + q] conj(r[q]) / sum_q |r[q]|^2 (zero beyond the last
		   sample); in place, since y[n] needs only samples from n on */
		if (ping->pulse_form != MBSYS_SIMRADEK_PULSE_CW) {
			const int m = mbsys_simradek_replica(verbose, channel, ping->pulse_duration, ping->frequency,
			                                     ping->frequency_end, ping->slope, mbsys_simradek_fs(channel));
			const float *r = channel->replica;
			double norm = 0.0;
			for (int q = 0; q < m; q++)
				norm += (double)r[2 * q] * r[2 * q] + (double)r[2 * q + 1] * r[2 * q + 1];
			if (m > 0 && norm > 0.0) {
				for (int j = 0; j < nsectors; j++) {
					for (int k = 0; k < count; k++) {
						double re = 0.0;
						double im = 0.0;
						const int qmax = count - k < m ? count - k : m;
						for (int q = 0; q < qmax; q++) {
							const float *x = &ping->sectors[((size_t)(k + q) * nsectors + j) * 2];
							re += (double)x[0] * r[2 * q] + (double)x[1] * r[2 * q + 1];
							im += (double)x[1] * r[2 * q] - (double)x[0] * r[2 * q + 1];
						}
						float *y = &ping->sectors[((size_t)k * nsectors + j) * 2];
						y[0] = (float)(re / norm);
						y[1] = (float)(im / norm);
					}
				}
				ping->compressed = true;
			}
		}

		for (int k = 0; k < count; k++) {
			double re = 0.0;
			double im = 0.0;
			for (int j = 0; j < nsectors; j++) {
				re += ping->sectors[((size_t)k * nsectors + j) * 2];
				im += ping->sectors[((size_t)k * nsectors + j) * 2 + 1];
			}
			re /= nsectors;
			im /= nsectors;
			const double prx = factor * (re * re + im * im);
			ping->power[k] = prx > 0.0 ? (float)fmax(10.0 * log10(prx), MBF_SIMEKRAW_POWER_MIN)
			                           : (float)MBF_SIMEKRAW_POWER_MIN;
		}
	}
	return i;
}
/*--------------------------------------------------------------------*/
/* Navigation, motion and bottom depths of the assembled ping. */
static void mbr_simekraw_finish_ping(struct mbsys_simradek_struct *store, struct mbf_simekraw_struct *data) {
	const double time_d = store->time_d;

	/* position and speed */
	store->longitude = 0.0;
	store->latitude = 0.0;
	store->speed = 0.0;
	if (mbr_simekraw_series_interp(&data->nav, 0, time_d, false, &store->longitude))
		mbr_simekraw_series_interp(&data->nav, 1, time_d, false, &store->latitude);
	if (data->nav.n > 1) {
		int i = mbr_simekraw_series_find(&data->nav, time_d);
		int i0 = i - 5 > 0 ? i - 5 : 0;
		int i1 = i + 5 < data->nav.n - 1 ? i + 5 : data->nav.n - 1;
		const double dt = data->nav.time_d[i1] - data->nav.time_d[i0];
		if (dt > 0.0) {
			double mtodeglon;
			double mtodeglat;
			mb_coor_scale(0, store->latitude, &mtodeglon, &mtodeglat);
			const double dx = (data->nav.values[2 * i1] - data->nav.values[2 * i0]) / mtodeglon;
			const double dy = (data->nav.values[2 * i1 + 1] - data->nav.values[2 * i0 + 1]) / mtodeglat;
			store->speed = 3.6 * sqrt(dx * dx + dy * dy) / dt;
		}
	}

	/* first channel with samples: the RAW0 motion */
	int first = -1;
	for (int i = 0; i < store->nchannels && first < 0; i++)
		if (store->ping[i].present)
			first = i;
	double heave_down = first >= 0 ? store->ping[first].heave : 0.0;
	store->roll = first >= 0 ? store->ping[first].roll : 0.0;
	store->pitch = first >= 0 ? store->ping[first].pitch : 0.0;
	store->heading = first >= 0 ? store->ping[first].heading : 0.0;

	/* heading from NMEA, else from the motion sensor; motion from the motion sensor */
	double value;
	if (mbr_simekraw_series_interp(&data->heading, 0, time_d, true, &value))
		store->heading = value;
	else if (mbr_simekraw_series_interp(&data->motion, 3, time_d, true, &value))
		store->heading = value;
	if (data->motion.n > 0) {
		mbr_simekraw_series_interp(&data->motion, 0, time_d, false, &heave_down);
		mbr_simekraw_series_interp(&data->motion, 1, time_d, false, &store->roll);
		mbr_simekraw_series_interp(&data->motion, 2, time_d, false, &store->pitch);
	}

	/* the recorded heave is positive down (pyEcholab adds it to the transducer depth, and the
	   echosounder's own BOT0 depths are compensated by it); MBIO heave is positive up. The
	   transducer depth of each channel and the sensor depth are those at the ping time, heave
	   included, as for the multibeam formats */
	if (!isfinite(heave_down) || fabs(heave_down) > MBF_SIMEKRAW_HEAVE_MAX)
		heave_down = 0.0;
	store->heave = -heave_down;
	for (int i = 0; i < store->nchannels; i++)
		if (store->ping[i].present)
			store->ping[i].transducer_depth += heave_down;
	store->sensordepth = first >= 0 ? store->ping[first].transducer_depth : 0.0;

	/* bottom depths: BOT0/DEP0 of the ping, else the echosounder's NMEA depth */
	const int ibottom = mbr_simekraw_series_nearest(&data->bottom, time_d, MBF_SIMEKRAW_BOTTOM_DT);
	const int idepth = mbr_simekraw_series_nearest(&data->depth, time_d, MBF_SIMEKRAW_NMEA_DEPTH_DT);
	for (int i = 0; i < store->nchannels; i++) {
		struct mbsys_simradek_ping_channel *ping = &store->ping[i];
		ping->bottom_depth = 0.0;
		if (ibottom >= 0)
			ping->bottom_depth = data->bottom.values[(size_t)ibottom * data->bottom.nvalues + i];
		if (!(ping->bottom_depth > 0.0) && idepth >= 0) {
			const double depth = data->depth.values[2 * idepth];
			const bool below_surface = data->depth.values[2 * idepth + 1] > 0.0;
			ping->bottom_depth = below_surface ? depth : depth + (ping->present ? ping->transducer_depth : store->sensordepth);
		}
		if (ping->bottom_depth > 0.0 && ping->present) {
			store->bath[i] = ping->bottom_depth;
			store->beamflag[i] = MB_FLAG_NONE;
		}
		else {
			store->bath[i] = 0.0;
			store->beamflag[i] = MB_FLAG_NULL;
		}
	}
}
/*--------------------------------------------------------------------*/
int mbr_rt_simekraw(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* get pointers to mbio descriptor and data structures */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	struct mbf_simekraw_struct *data = (struct mbf_simekraw_struct *)mb_io_ptr->raw_data;
	struct mbsys_simradek_struct *store = (struct mbsys_simradek_struct *)store_ptr;

	/* set file position */
	mb_io_ptr->file_pos = mb_io_ptr->file_bytes;

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	data->kind = MB_DATA_NONE;

	/* the positions, motion and depths of the whole file first */
	if (!data->prescanned)
		status = mbr_simekraw_prescan(verbose, mb_io_ptr, data, error);

	/* read datagrams until a ping is complete: the sample datagrams of one
	   ping time, each channel once; the datagram that starts the next ping
	   is read again by the next call */
	bool started = false;
	bool done = status != MB_SUCCESS;
	if (store != NULL)
		for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++)
			store->ping[i].present = false;
	while (!done && store != NULL) {
		char type[5];
		size_t size;
		off_t start;
		status = mbr_simekraw_read_datagram(verbose, mb_io_ptr->mbfp, data, NULL, type, &size, &start, error);
		if (status == MB_FAILURE) {
			/* the end of the file ends the last ping */
			if (started && *error == MB_ERROR_EOF) {
				status = MB_SUCCESS;
				*error = MB_ERROR_NO_ERROR;
			}
			done = true;
			continue;
		}
		const char *buffer = data->buffer;
		if (strcmp(type, "CON0") == 0 || (strcmp(type, "XML0") == 0 && strstr(&buffer[12], "<Configuration") != NULL)) {
			if (started) {
				fseeko(mb_io_ptr->mbfp, start, SEEK_SET);
				done = true;
				continue;
			}
			if (strcmp(type, "CON0") == 0)
				mbr_simekraw_parse_con0(verbose, store, buffer, size);
			else
				mbr_simekraw_parse_configuration(verbose, store, &buffer[12]);
			for (int i = 0; i < MBSYS_SIMRADEK_MAXCHANNELS; i++)
				data->parameter[i].valid = false;
		}
		else if (strcmp(type, "XML0") == 0) {
			if (strstr(&buffer[12], "<Environment") != NULL)
				mbr_simekraw_parse_environment(store, data, &buffer[12]);
			else if (strstr(&buffer[12], "<Parameter") != NULL) {
				/* a parameter for a channel already in the ping starts the next ping */
				if (started) {
					bool repeat = false;
					for (int i = 0; i < store->nchannels; i++) {
						char key[MBSYS_SIMRADEK_CHANNELID_LENGTH + 16];
						snprintf(key, sizeof(key), "ChannelID=\"%s\"", store->channel[i].channel_id);
						if (store->ping[i].present && strstr(&buffer[12], key) != NULL)
							repeat = true;
					}
					if (repeat) {
						fseeko(mb_io_ptr->mbfp, start, SEEK_SET);
						done = true;
						continue;
					}
				}
				mbr_simekraw_parse_parameter(store, data, &buffer[12]);
			}
		}
		else if (strcmp(type, "FIL1") == 0) {
			status = mbr_simekraw_parse_fil1(verbose, store, buffer, size, error);
			if (status != MB_SUCCESS)
				done = true;
		}
		else if (strcmp(type, "RAW0") == 0 || strcmp(type, "RAW3") == 0) {
			const double time_d = mbr_simekraw_time(buffer);
			int channel = -1;
			if (strcmp(type, "RAW0") == 0 && size >= 14)
				channel = mbr_simekraw_short(&buffer[12]) - 1;
			else if (size >= 12 + 128) {
				char channel_id[MBSYS_SIMRADEK_CHANNELID_LENGTH];
				mbr_simekraw_string(&buffer[12], 128, channel_id, sizeof(channel_id));
				channel = mbr_simekraw_channel_index(store, channel_id);
			}
			/* another ping time, or a channel already in the ping, ends the ping */
			if (started && (fabs(time_d - store->time_d) > 1.0e-6 ||
			                (channel >= 0 && channel < MBSYS_SIMRADEK_MAXCHANNELS && store->ping[channel].present))) {
				fseeko(mb_io_ptr->mbfp, start, SEEK_SET);
				done = true;
				continue;
			}
			const int i = strcmp(type, "RAW0") == 0 ? mbr_simekraw_parse_raw0(verbose, store, buffer, size, error)
			                                        : mbr_simekraw_parse_raw3(verbose, store, data, buffer, size, error);
			if (i >= 0 && !started) {
				started = true;
				store->time_d = time_d;
			}
		}
	}

	if (store != NULL && started) {
		store->kind = MB_DATA_DATA;
		store->value = mb_io_ptr->save1;
		mbr_simekraw_finish_ping(store, data);
		data->kind = MB_DATA_DATA;
	}
	else if (store != NULL) {
		store->kind = MB_DATA_NONE;
	}

	/* get file position */
	mb_io_ptr->file_bytes = ftello(mb_io_ptr->mbfp);

	/* set error and kind in mb_io_ptr */
	mb_io_ptr->new_error = *error;
	mb_io_ptr->new_kind = data->kind;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbr_wt_simekraw(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	/* set error as this is a read only format */
	const int status = MB_FAILURE;
	*error = MB_ERROR_WRITE_FAIL;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:  %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mbr_register_simekraw(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
	}

	/* get mb_io_ptr */
	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* set format info parameters */
	const int status = mbr_info_simekraw(
	    verbose, &mb_io_ptr->system, &mb_io_ptr->beams_bath_max, &mb_io_ptr->beams_amp_max, &mb_io_ptr->pixels_ss_max,
	    mb_io_ptr->format_name, mb_io_ptr->system_name, mb_io_ptr->format_description, &mb_io_ptr->numfile, &mb_io_ptr->filetype,
	    &mb_io_ptr->variable_beams, &mb_io_ptr->traveltime, &mb_io_ptr->beam_flagging, &mb_io_ptr->platform_source,
	    &mb_io_ptr->nav_source, &mb_io_ptr->sensordepth_source, &mb_io_ptr->heading_source, &mb_io_ptr->attitude_source,
	    &mb_io_ptr->svp_source, &mb_io_ptr->beamwidth_xtrack, &mb_io_ptr->beamwidth_ltrack, error);

	/* set format and system specific function pointers */
	mb_io_ptr->mb_io_format_alloc = &mbr_alm_simekraw;
	mb_io_ptr->mb_io_format_free = &mbr_dem_simekraw;
	mb_io_ptr->mb_io_store_alloc = &mbsys_simradek_alloc;
	mb_io_ptr->mb_io_store_free = &mbsys_simradek_deall;
	mb_io_ptr->mb_io_read_ping = &mbr_rt_simekraw;
	mb_io_ptr->mb_io_write_ping = &mbr_wt_simekraw;
	mb_io_ptr->mb_io_dimensions = &mbsys_simradek_dimensions;
	mb_io_ptr->mb_io_sonartype = &mbsys_simradek_sonartype;
	mb_io_ptr->mb_io_extract = &mbsys_simradek_extract;
	mb_io_ptr->mb_io_insert = &mbsys_simradek_insert;
	mb_io_ptr->mb_io_extract_nav = &mbsys_simradek_extract_nav;
	mb_io_ptr->mb_io_insert_nav = &mbsys_simradek_insert_nav;
	mb_io_ptr->mb_io_extract_altitude = &mbsys_simradek_extract_altitude;
	mb_io_ptr->mb_io_insert_altitude = NULL;
	mb_io_ptr->mb_io_extract_svp = NULL;
	mb_io_ptr->mb_io_insert_svp = NULL;
	mb_io_ptr->mb_io_ttimes = &mbsys_simradek_ttimes;
	mb_io_ptr->mb_io_detects = &mbsys_simradek_detects;
	mb_io_ptr->mb_io_extract_wcdimensions = &mbsys_simradek_extract_wcdimensions;
	mb_io_ptr->mb_io_extract_wc = &mbsys_simradek_extract_wc;
	mb_io_ptr->mb_io_copyrecord = &mbsys_simradek_copy;
	mb_io_ptr->mb_io_extract_rawss = NULL;
	mb_io_ptr->mb_io_insert_rawss = NULL;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       system:             %d\n", mb_io_ptr->system);
		fprintf(stderr, "dbg2       beams_bath_max:     %d\n", mb_io_ptr->beams_bath_max);
		fprintf(stderr, "dbg2       beams_amp_max:      %d\n", mb_io_ptr->beams_amp_max);
		fprintf(stderr, "dbg2       pixels_ss_max:      %d\n", mb_io_ptr->pixels_ss_max);
		fprintf(stderr, "dbg2       format_name:        %s\n", mb_io_ptr->format_name);
		fprintf(stderr, "dbg2       system_name:        %s\n", mb_io_ptr->system_name);
		fprintf(stderr, "dbg2       format_description: %s\n", mb_io_ptr->format_description);
		fprintf(stderr, "dbg2       numfile:            %d\n", mb_io_ptr->numfile);
		fprintf(stderr, "dbg2       filetype:           %d\n", mb_io_ptr->filetype);
		fprintf(stderr, "dbg2       variable_beams:     %d\n", mb_io_ptr->variable_beams);
		fprintf(stderr, "dbg2       traveltime:         %d\n", mb_io_ptr->traveltime);
		fprintf(stderr, "dbg2       beam_flagging:      %d\n", mb_io_ptr->beam_flagging);
		fprintf(stderr, "dbg2       platform_source:    %d\n", mb_io_ptr->platform_source);
		fprintf(stderr, "dbg2       nav_source:         %d\n", mb_io_ptr->nav_source);
		fprintf(stderr, "dbg2       sensordepth_source: %d\n", mb_io_ptr->sensordepth_source);
		fprintf(stderr, "dbg2       heading_source:     %d\n", mb_io_ptr->heading_source);
		fprintf(stderr, "dbg2       attitude_source:    %d\n", mb_io_ptr->attitude_source);
		fprintf(stderr, "dbg2       svp_source:         %d\n", mb_io_ptr->svp_source);
		fprintf(stderr, "dbg2       beamwidth_xtrack:   %f\n", mb_io_ptr->beamwidth_xtrack);
		fprintf(stderr, "dbg2       beamwidth_ltrack:   %f\n", mb_io_ptr->beamwidth_ltrack);
		fprintf(stderr, "dbg2       format_alloc:       %p\n", (void *)mb_io_ptr->mb_io_format_alloc);
		fprintf(stderr, "dbg2       format_free:        %p\n", (void *)mb_io_ptr->mb_io_format_free);
		fprintf(stderr, "dbg2       store_alloc:        %p\n", (void *)mb_io_ptr->mb_io_store_alloc);
		fprintf(stderr, "dbg2       store_free:         %p\n", (void *)mb_io_ptr->mb_io_store_free);
		fprintf(stderr, "dbg2       read_ping:          %p\n", (void *)mb_io_ptr->mb_io_read_ping);
		fprintf(stderr, "dbg2       write_ping:         %p\n", (void *)mb_io_ptr->mb_io_write_ping);
		fprintf(stderr, "dbg2       extract:            %p\n", (void *)mb_io_ptr->mb_io_extract);
		fprintf(stderr, "dbg2       insert:             %p\n", (void *)mb_io_ptr->mb_io_insert);
		fprintf(stderr, "dbg2       extract_nav:        %p\n", (void *)mb_io_ptr->mb_io_extract_nav);
		fprintf(stderr, "dbg2       insert_nav:         %p\n", (void *)mb_io_ptr->mb_io_insert_nav);
		fprintf(stderr, "dbg2       extract_altitude:   %p\n", (void *)mb_io_ptr->mb_io_extract_altitude);
		fprintf(stderr, "dbg2       insert_altitude:    %p\n", (void *)mb_io_ptr->mb_io_insert_altitude);
		fprintf(stderr, "dbg2       extract_svp:        %p\n", (void *)mb_io_ptr->mb_io_extract_svp);
		fprintf(stderr, "dbg2       insert_svp:         %p\n", (void *)mb_io_ptr->mb_io_insert_svp);
		fprintf(stderr, "dbg2       ttimes:             %p\n", (void *)mb_io_ptr->mb_io_ttimes);
		fprintf(stderr, "dbg2       extract_wc:         %p\n", (void *)mb_io_ptr->mb_io_extract_wc);
		fprintf(stderr, "dbg2       copyrecord:         %p\n", (void *)mb_io_ptr->mb_io_copyrecord);
		fprintf(stderr, "dbg2       error:              %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:         %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
