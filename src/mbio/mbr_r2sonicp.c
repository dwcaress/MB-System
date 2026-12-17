/*--------------------------------------------------------------------
 *    The MB-system:	mbr_r2sonicp.c	12/8/2026
 *
 *    Copyright (c) 2026 by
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
 * mbr_r2sonicp.c contains the functions for reading and writing R2Sonic
 * multibeam data processed by MB-System: the sonar's own uplink packets
 * with the MB-System packets MBS0 (asynchronous navigation and attitude),
 * MBP0 (processed ping) and MBC0 (comment) described in mbsys_r2sonic.h.
 * These functions include:
 *   mbr_alm_r2sonicp	- allocate read/write memory
 *   mbr_dem_r2sonicp	- deallocate read/write memory
 *   mbr_rt_r2sonicp	- read and translate data
 *   mbr_wt_r2sonicp	- translate and write data
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_r2sonic.h"

/* reader and writer state */
struct mbf_r2sonicp_struct {
	int n_skipped; /* BTH0 packets that could not be used */
	char buffer[MBSYS_R2SONIC_MAXPACKET];

	/* time of the last sample written; samples are written once, in time order */
	double last_sample_time;

	/* the last MBP0 packet read, applied to the next BTH0 packet */
	bool mbp0_valid;
	unsigned int mbp0_size;
	char mbp0[MBSYS_R2SONIC_MAXPACKET];
};

/*--------------------------------------------------------------------*/
int mbr_info_r2sonicp(int verbose, int *system, int *beams_bath_max, int *beams_amp_max, int *pixels_ss_max,
                      char *format_name, char *system_name, char *format_description, int *numfile, int *filetype,
                      bool *variable_beams, bool *traveltime, bool *beam_flagging, int *platform_source, int *nav_source,
                      int *sensordepth_source, int *heading_source, int *attitude_source, int *svp_source,
                      double *beamwidth_xtrack, double *beamwidth_ltrack, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
	}

	/* set format info parameters */
	*error = MB_ERROR_NO_ERROR;
	*system = MB_SYS_R2SONIC;
	*beams_bath_max = MBSYS_R2SONIC_MAXBEAMS;
	*beams_amp_max = MBSYS_R2SONIC_MAXBEAMS;
	*pixels_ss_max = 0;
	strncpy(format_name, "R2SONICP", MB_NAME_LENGTH);
	strncpy(system_name, "R2SONIC", MB_NAME_LENGTH);
	strncpy(format_description,
	        "Format name:          MBF_R2SONICP\nInformal Description: R2Sonic multibeam processed by MB-System\n"
	        "Attributes:           R2Sonic Sonic 2020, 2022, 2024, 2026,\n"
	        "                      bathymetry and amplitude, variable beams,\n"
	        "                      binary, R2Sonic packets with MB-System\n"
	        "                      packets holding the navigation, attitude\n"
	        "                      and processed bathymetry, MB-System.\n",
	        MB_DESCRIPTION_LENGTH);
	*numfile = 1;
	*filetype = MB_FILETYPE_NORMAL;
	*variable_beams = true;
	*traveltime = true;
	*beam_flagging = true;
	*platform_source = MB_DATA_NONE;
	*nav_source = MB_DATA_DATA;
	*sensordepth_source = MB_DATA_DATA;
	*heading_source = MB_DATA_DATA;
	*attitude_source = MB_DATA_DATA;
	*svp_source = MB_DATA_NONE;
	*beamwidth_xtrack = 0.5;
	*beamwidth_ltrack = 1.0;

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
int mbr_alm_r2sonicp(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* allocate memory for the reader state and the data structure */
	mb_io_ptr->structure_size = sizeof(struct mbf_r2sonicp_struct);
	mb_io_ptr->data_structure_size = 0;
	int status = mb_mallocd(verbose, __FILE__, __LINE__, mb_io_ptr->structure_size, &mb_io_ptr->raw_data, error);
	if (status == MB_SUCCESS) {
		memset(mb_io_ptr->raw_data, 0, mb_io_ptr->structure_size);
		status = mbsys_r2sonic_alloc(verbose, mbio_ptr, &mb_io_ptr->store_data, error);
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
int mbr_dem_r2sonicp(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	const struct mbf_r2sonicp_struct *data = (struct mbf_r2sonicp_struct *)mb_io_ptr->raw_data;
	if (data != NULL && data->n_skipped > 0)
		fprintf(stderr, "R2Sonic reader skipped %d BTH0 packets that could not be used\n", data->n_skipped);

	/* deallocate memory for the data structures */
	int status = mbsys_r2sonic_deall(verbose, mbio_ptr, &mb_io_ptr->store_data, error);
	status &= mb_freed(verbose, __FILE__, __LINE__, &mb_io_ptr->raw_data, error);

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
/* MBS0: asynchronous samples into the store as an MB_DATA_NAV1 record */
static int mbr_r2sonicp_parse_mbs0(int verbose, struct mbsys_r2sonic_struct *store, const char *buffer, unsigned int size,
                                   int *error) {
	unsigned int n = 0;
	if (size >= MBSYS_R2SONIC_HEADER_SIZE + 4)
		mb_get_binary_int(false, (void *)&buffer[MBSYS_R2SONIC_HEADER_SIZE], (void *)&n);
	if (size < MBSYS_R2SONIC_HEADER_SIZE + 4 || n > MBSYS_R2SONIC_MAXASYNC_PACKET ||
	    size < MBSYS_R2SONIC_HEADER_SIZE + 4 + n * MBSYS_R2SONIC_ASYNC_SAMPLE_SIZE) {
		if (verbose > 0)
			fprintf(stderr, "R2Sonic MBS0 packet of %u bytes with %u samples - skipped\n", size, n);
		*error = MB_ERROR_UNINTELLIGIBLE;
		return (MB_FAILURE);
	}
	int status = mbsys_r2sonic_async_alloc(verbose, store, (int)n, error);
	if (status == MB_SUCCESS) {
		const char *p = &buffer[MBSYS_R2SONIC_HEADER_SIZE + 4];
		for (unsigned int i = 0; i < n; i++, p += MBSYS_R2SONIC_ASYNC_SAMPLE_SIZE) {
			struct mbsys_r2sonic_async_struct *sample = &store->async[i];
			float value = 0.0f;
			mb_get_binary_double(false, (void *)&p[0], (void *)&sample->time_d);
			mb_get_binary_double(false, (void *)&p[8], (void *)&sample->navlon);
			mb_get_binary_double(false, (void *)&p[16], (void *)&sample->navlat);
			mb_get_binary_float(false, (void *)&p[24], (void *)&value);
			sample->speed = value;
			mb_get_binary_float(false, (void *)&p[28], (void *)&value);
			sample->heading = value;
			mb_get_binary_float(false, (void *)&p[32], (void *)&value);
			sample->sensordepth = value;
			mb_get_binary_float(false, (void *)&p[36], (void *)&value);
			sample->roll = value;
			mb_get_binary_float(false, (void *)&p[40], (void *)&value);
			sample->pitch = value;
			mb_get_binary_float(false, (void *)&p[44], (void *)&value);
			sample->heave = value;
		}
		store->n_async = (int)n;
		store->kind = MB_DATA_NAV1;
	}
	return (status);
}
/*--------------------------------------------------------------------*/
/* MBP0: processed values of the ping just read, if the packet is its own */
static bool mbr_r2sonicp_apply_mbp0(int verbose, struct mbsys_r2sonic_struct *store, const char *buffer,
                                    unsigned int size) {
	const char *p = &buffer[MBSYS_R2SONIC_HEADER_SIZE];
	unsigned int ping_number = 0, nbeams = 0;
	if (size >= MBSYS_R2SONIC_HEADER_SIZE + MBSYS_R2SONIC_MBP0_HEAD_SIZE) {
		mb_get_binary_int(false, (void *)&p[0], (void *)&ping_number);
		mb_get_binary_int(false, (void *)&p[56], (void *)&nbeams);
	}
	if (size < MBSYS_R2SONIC_HEADER_SIZE + MBSYS_R2SONIC_MBP0_HEAD_SIZE || ping_number != store->ping_number ||
	    nbeams != (unsigned int)store->nbeams ||
	    size < MBSYS_R2SONIC_HEADER_SIZE + MBSYS_R2SONIC_MBP0_HEAD_SIZE + nbeams * MBSYS_R2SONIC_MBP0_BEAM_SIZE) {
		if (verbose > 0)
			fprintf(stderr, "R2Sonic MBP0 packet for ping %u does not match ping %u with %d beams - not used\n",
			        ping_number, store->ping_number, store->nbeams);
		return (false);
	}

	float value = 0.0f;
	mb_get_binary_double(false, (void *)&p[4], (void *)&store->time_d);
	mb_get_binary_double(false, (void *)&p[12], (void *)&store->navlon);
	mb_get_binary_double(false, (void *)&p[20], (void *)&store->navlat);
	mb_get_binary_float(false, (void *)&p[28], (void *)&value);
	store->speed = value;
	mb_get_binary_float(false, (void *)&p[32], (void *)&value);
	store->heading = value;
	mb_get_binary_float(false, (void *)&p[36], (void *)&value);
	store->sensordepth = value;
	mb_get_binary_float(false, (void *)&p[40], (void *)&value);
	store->roll = value;
	mb_get_binary_float(false, (void *)&p[44], (void *)&value);
	store->pitch = value;
	mb_get_binary_float(false, (void *)&p[48], (void *)&value);
	store->heave = value;
	mb_get_binary_float(false, (void *)&p[52], (void *)&value);
	store->soundspeed_used = value;
	const char *b = &p[MBSYS_R2SONIC_MBP0_HEAD_SIZE];
	for (int i = 0; i < store->nbeams; i++, b += MBSYS_R2SONIC_MBP0_BEAM_SIZE) {
		store->beamflag[i] = b[0];
		mb_get_binary_float(false, (void *)&b[1], (void *)&value);
		store->bath[i] = value;
		mb_get_binary_float(false, (void *)&b[5], (void *)&value);
		store->bathacrosstrack[i] = value;
		mb_get_binary_float(false, (void *)&b[9], (void *)&value);
		store->bathalongtrack[i] = value;
	}
	store->processed = true;
	return (true);
}
/*--------------------------------------------------------------------*/
int mbr_rt_r2sonicp(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	struct mbf_r2sonicp_struct *data = (struct mbf_r2sonicp_struct *)mb_io_ptr->raw_data;
	struct mbsys_r2sonic_struct *store = (struct mbsys_r2sonic_struct *)store_ptr;

	/* set file position */
	mb_io_ptr->file_pos = mb_io_ptr->file_bytes;

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;

	/* read packets until a ping, a sample block or a comment is found */
	bool done = false;
	while (!done) {
		unsigned int name, size;
		bool in_buffer;
		status = mbsys_r2sonic_read_packet(verbose, mbio_ptr, data->buffer, &name, &size, &in_buffer, error);
		if (status == MB_FAILURE) {
			done = true;
		}
		else if (!in_buffer) {
			/* skipped packet */
		}
		else if (name == MBSYS_R2SONIC_BTH0) {
			int parse_error = MB_ERROR_NO_ERROR;
			if (mbsys_r2sonic_parse_bth0(verbose, mbio_ptr, store, data->buffer, size, &parse_error) == MB_SUCCESS) {
				if (!data->mbp0_valid || !mbr_r2sonicp_apply_mbp0(verbose, store, data->mbp0, data->mbp0_size))
					status = mbsys_r2sonic_calc_bathymetry(verbose, store, error);
				done = true;
			}
			else {
				data->n_skipped++;
			}
			data->mbp0_valid = false;
		}
		else if (name == MBSYS_R2SONIC_MBP0) {
			memcpy(data->mbp0, data->buffer, size);
			data->mbp0_size = size;
			data->mbp0_valid = true;
		}
		else if (name == MBSYS_R2SONIC_MBS0 && store->preprocessing) {
			/* preprocessing takes the samples from the merged series */
		}
		else if (name == MBSYS_R2SONIC_MBS0) {
			int parse_error = MB_ERROR_NO_ERROR;
			if (mbr_r2sonicp_parse_mbs0(verbose, store, data->buffer, size, &parse_error) == MB_SUCCESS)
				done = true;
		}
		else if (name == MBSYS_R2SONIC_MBC0) {
			const unsigned int length = MIN(size - MBSYS_R2SONIC_HEADER_SIZE, MBSYS_R2SONIC_COMMENT_LENGTH - 1);
			memcpy(store->comment, &data->buffer[MBSYS_R2SONIC_HEADER_SIZE], length);
			store->comment[length] = '\0';
			store->kind = MB_DATA_COMMENT;
			done = true;
		}
	}

	mb_io_ptr->file_bytes = ftell(mb_io_ptr->mbfp);

	/* set error and kind in mb_io_ptr */
	mb_io_ptr->new_error = *error;
	mb_io_ptr->new_kind = (status == MB_SUCCESS) ? store->kind : MB_DATA_NONE;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       kind:       %d\n", store->kind);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
static void mbr_r2sonicp_put_header(unsigned int name, unsigned int size, char *buffer) {
	mb_put_binary_int(false, (int)name, &buffer[0]);
	mb_put_binary_int(false, (int)size, &buffer[4]);
	mb_put_binary_int(false, 0, &buffer[8]);
}
/*--------------------------------------------------------------------*/
static int mbr_r2sonicp_write_buffer(FILE *fp, const char *buffer, unsigned int size, int *error) {
	if (fwrite(buffer, 1, size, fp) != size) {
		*error = MB_ERROR_WRITE_FAIL;
		return (MB_FAILURE);
	}
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* write the asynchronous samples later than the last sample written as MBS0
    packets of at most 256 samples */
static int mbr_r2sonicp_write_mbs0(struct mbsys_r2sonic_struct *store, struct mbf_r2sonicp_struct *data, FILE *fp,
                                   int *error) {
	char *buffer = data->buffer;
	int first = 0;
	while (first < store->n_async && store->async[first].time_d <= data->last_sample_time)
		first++;
	int status = MB_SUCCESS;
	for (int start = first; status == MB_SUCCESS && start < store->n_async; start += MBSYS_R2SONIC_MAXASYNC_PACKET) {
		const int n = MIN(store->n_async - start, MBSYS_R2SONIC_MAXASYNC_PACKET);
		const unsigned int size = MBSYS_R2SONIC_HEADER_SIZE + 4 + n * MBSYS_R2SONIC_ASYNC_SAMPLE_SIZE;
		mbr_r2sonicp_put_header(MBSYS_R2SONIC_MBS0, size, buffer);
		mb_put_binary_int(false, n, &buffer[MBSYS_R2SONIC_HEADER_SIZE]);
		char *p = &buffer[MBSYS_R2SONIC_HEADER_SIZE + 4];
		for (int i = start; i < start + n; i++, p += MBSYS_R2SONIC_ASYNC_SAMPLE_SIZE) {
			const struct mbsys_r2sonic_async_struct *sample = &store->async[i];
			mb_put_binary_double(false, sample->time_d, &p[0]);
			mb_put_binary_double(false, sample->navlon, &p[8]);
			mb_put_binary_double(false, sample->navlat, &p[16]);
			mb_put_binary_float(false, (float)sample->speed, &p[24]);
			mb_put_binary_float(false, (float)sample->heading, &p[28]);
			mb_put_binary_float(false, (float)sample->sensordepth, &p[32]);
			mb_put_binary_float(false, (float)sample->roll, &p[36]);
			mb_put_binary_float(false, (float)sample->pitch, &p[40]);
			mb_put_binary_float(false, (float)sample->heave, &p[44]);
		}
		status = mbr_r2sonicp_write_buffer(fp, buffer, size, error);
		data->last_sample_time = store->async[start + n - 1].time_d;
	}
	return (status);
}
/*--------------------------------------------------------------------*/
static int mbr_r2sonicp_write_mbp0(struct mbsys_r2sonic_struct *store, char *buffer, FILE *fp, int *error) {
	const unsigned int size =
	    MBSYS_R2SONIC_HEADER_SIZE + MBSYS_R2SONIC_MBP0_HEAD_SIZE + store->nbeams * MBSYS_R2SONIC_MBP0_BEAM_SIZE;
	mbr_r2sonicp_put_header(MBSYS_R2SONIC_MBP0, size, buffer);
	char *p = &buffer[MBSYS_R2SONIC_HEADER_SIZE];
	mb_put_binary_int(false, (int)store->ping_number, &p[0]);
	mb_put_binary_double(false, store->time_d, &p[4]);
	mb_put_binary_double(false, store->navlon, &p[12]);
	mb_put_binary_double(false, store->navlat, &p[20]);
	mb_put_binary_float(false, (float)store->speed, &p[28]);
	mb_put_binary_float(false, (float)store->heading, &p[32]);
	mb_put_binary_float(false, (float)store->sensordepth, &p[36]);
	mb_put_binary_float(false, (float)store->roll, &p[40]);
	mb_put_binary_float(false, (float)store->pitch, &p[44]);
	mb_put_binary_float(false, (float)store->heave, &p[48]);
	mb_put_binary_float(false, (float)store->soundspeed_used, &p[52]);
	mb_put_binary_int(false, store->nbeams, &p[56]);
	char *b = &p[MBSYS_R2SONIC_MBP0_HEAD_SIZE];
	for (int i = 0; i < store->nbeams; i++, b += MBSYS_R2SONIC_MBP0_BEAM_SIZE) {
		b[0] = store->beamflag[i];
		mb_put_binary_float(false, (float)store->bath[i], &b[1]);
		mb_put_binary_float(false, (float)store->bathacrosstrack[i], &b[5]);
		mb_put_binary_float(false, (float)store->bathalongtrack[i], &b[9]);
	}
	return (mbr_r2sonicp_write_buffer(fp, buffer, size, error));
}
/*--------------------------------------------------------------------*/
int mbr_wt_r2sonicp(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	struct mbf_r2sonicp_struct *data = (struct mbf_r2sonicp_struct *)mb_io_ptr->raw_data;
	struct mbsys_r2sonic_struct *store = (struct mbsys_r2sonic_struct *)store_ptr;
	FILE *fp = mb_io_ptr->mbfp;

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;

	if (store->kind == MB_DATA_DATA) {
		/* samples, processed ping, then the BTH0 packet unchanged */
		if (store->bth_size < MBSYS_R2SONIC_HEADER_SIZE || store->nbeams > MBSYS_R2SONIC_MAXBEAMS) {
			status = MB_FAILURE;
			*error = MB_ERROR_WRITE_FAIL;
		}
		if (status == MB_SUCCESS)
			status = mbr_r2sonicp_write_mbs0(store, data, fp, error);
		if (status == MB_SUCCESS)
			status = mbr_r2sonicp_write_mbp0(store, data->buffer, fp, error);
		if (status == MB_SUCCESS)
			status = mbr_r2sonicp_write_buffer(fp, store->bth, store->bth_size, error);
	}
	else if (store->kind == MB_DATA_NAV1) {
		status = mbr_r2sonicp_write_mbs0(store, data, fp, error);
	}
	else if (store->kind == MB_DATA_COMMENT) {
		/* the text zero terminated, padded to a multiple of 4 bytes */
		const unsigned int length = (unsigned int)strnlen(store->comment, MBSYS_R2SONIC_COMMENT_LENGTH - 1);
		const unsigned int size = MBSYS_R2SONIC_HEADER_SIZE + 4 * ((length + 4) / 4);
		memset(data->buffer, 0, size);
		mbr_r2sonicp_put_header(MBSYS_R2SONIC_MBC0, size, data->buffer);
		memcpy(&data->buffer[MBSYS_R2SONIC_HEADER_SIZE], store->comment, length);
		status = mbr_r2sonicp_write_buffer(fp, data->buffer, size, error);
	}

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
int mbr_register_r2sonicp(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* set format info parameters */
	const int status = mbr_info_r2sonicp(
	    verbose, &mb_io_ptr->system, &mb_io_ptr->beams_bath_max, &mb_io_ptr->beams_amp_max, &mb_io_ptr->pixels_ss_max,
	    mb_io_ptr->format_name, mb_io_ptr->system_name, mb_io_ptr->format_description, &mb_io_ptr->numfile, &mb_io_ptr->filetype,
	    &mb_io_ptr->variable_beams, &mb_io_ptr->traveltime, &mb_io_ptr->beam_flagging, &mb_io_ptr->platform_source,
	    &mb_io_ptr->nav_source, &mb_io_ptr->sensordepth_source, &mb_io_ptr->heading_source, &mb_io_ptr->attitude_source,
	    &mb_io_ptr->svp_source, &mb_io_ptr->beamwidth_xtrack, &mb_io_ptr->beamwidth_ltrack, error);

	/* set format and system specific function pointers */
	mb_io_ptr->mb_io_format_alloc = &mbr_alm_r2sonicp;
	mb_io_ptr->mb_io_format_free = &mbr_dem_r2sonicp;
	mb_io_ptr->mb_io_store_alloc = &mbsys_r2sonic_alloc;
	mb_io_ptr->mb_io_store_free = &mbsys_r2sonic_deall;
	mb_io_ptr->mb_io_read_ping = &mbr_rt_r2sonicp;
	mb_io_ptr->mb_io_write_ping = &mbr_wt_r2sonicp;
	mb_io_ptr->mb_io_dimensions = &mbsys_r2sonic_dimensions;
	mb_io_ptr->mb_io_extract = &mbsys_r2sonic_extract;
	mb_io_ptr->mb_io_insert = &mbsys_r2sonic_insert;
	mb_io_ptr->mb_io_extract_nav = &mbsys_r2sonic_extract_nav;
	mb_io_ptr->mb_io_extract_nnav = &mbsys_r2sonic_extract_nnav;
	mb_io_ptr->mb_io_insert_nav = &mbsys_r2sonic_insert_nav;
	mb_io_ptr->mb_io_extract_altitude = &mbsys_r2sonic_extract_altitude;
	mb_io_ptr->mb_io_insert_altitude = NULL;
	mb_io_ptr->mb_io_extract_svp = NULL;
	mb_io_ptr->mb_io_insert_svp = NULL;
	mb_io_ptr->mb_io_ttimes = &mbsys_r2sonic_ttimes;
	mb_io_ptr->mb_io_detects = &mbsys_r2sonic_detects;
	mb_io_ptr->mb_io_gains = &mbsys_r2sonic_gains;
	mb_io_ptr->mb_io_copyrecord = &mbsys_r2sonic_copy;
	mb_io_ptr->mb_io_preprocess = &mbsys_r2sonic_preprocess;
	mb_io_ptr->mb_io_pingnumber = &mbsys_r2sonic_pingnumber;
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
		fprintf(stderr, "dbg2       error:              %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:             %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
