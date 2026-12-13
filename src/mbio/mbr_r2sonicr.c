/*--------------------------------------------------------------------
 *    The MB-system:	mbr_r2sonicr.c	12/8/2026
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
 * mbr_r2sonicr.c contains the functions for reading R2Sonic multibeam
 * data logged as the sonar's own uplink packets (*.bath, *.r2sc files).
 * These functions include:
 *   mbr_alm_r2sonicr	- allocate read/write memory
 *   mbr_dem_r2sonicr	- deallocate read/write memory
 *   mbr_rt_r2sonicr	- read and translate data
 *   mbr_wt_r2sonicr	- translate and write data (not supported)
 *
 * The format is read only: mbpreprocess writes format 272 (MBF_R2SONICP).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_r2sonic.h"

/* reader state */
struct mbf_r2sonicr_struct {
	int n_skipped; /* BTH0 packets that could not be used */
	char buffer[MBSYS_R2SONIC_MAXPACKET];

	/* the packet in buffer is the first of the next record */
	bool pending;
	unsigned int pending_name;
	unsigned int pending_size;

	/* water column ping being assembled from WCD0 packets */
	bool wc_active; /* H0 read */
	bool wc_has_a1; /* A1 read */
	int n_wc_fragments; /* WCD0 packets of pings without H0 or A1 in the file */
};

/*--------------------------------------------------------------------*/
int mbr_info_r2sonicr(int verbose, int *system, int *beams_bath_max, int *beams_amp_max, int *pixels_ss_max,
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
	strncpy(format_name, "R2SONICR", MB_NAME_LENGTH);
	strncpy(system_name, "R2SONIC", MB_NAME_LENGTH);
	strncpy(format_description,
	        "Format name:          MBF_R2SONICR\nInformal Description: R2Sonic multibeam packets as logged\n"
	        "Attributes:           R2Sonic Sonic 2020, 2022, 2024, 2026,\n"
	        "                      bathymetry and amplitude (BTH0 packets),\n"
	        "                      water column (WCD0 packets, *.wc files),\n"
	        "                      variable beams, binary, *.bath and *.r2sc\n"
	        "                      files, no navigation or attitude (merge\n"
	        "                      them with mbpreprocess), read only, R2Sonic.\n",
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
int mbr_alm_r2sonicr(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* allocate memory for the reader state and the data structure */
	mb_io_ptr->structure_size = sizeof(struct mbf_r2sonicr_struct);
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
int mbr_dem_r2sonicr(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	const struct mbf_r2sonicr_struct *data = (struct mbf_r2sonicr_struct *)mb_io_ptr->raw_data;
	if (data != NULL && data->n_skipped > 0)
		fprintf(stderr, "R2Sonic reader skipped %d BTH0 packets that could not be used\n", data->n_skipped);
	if (verbose > 0 && data != NULL && data->n_wc_fragments > 0)
		fprintf(stderr, "R2Sonic reader skipped %d WCD0 packets of pings without header in the file\n",
		        data->n_wc_fragments);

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
int mbr_rt_r2sonicr(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       mbio_ptr:   %p\n", (void *)mbio_ptr);
		fprintf(stderr, "dbg2       store_ptr:  %p\n", (void *)store_ptr);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;
	struct mbf_r2sonicr_struct *data = (struct mbf_r2sonicr_struct *)mb_io_ptr->raw_data;
	struct mbsys_r2sonic_struct *store = (struct mbsys_r2sonic_struct *)store_ptr;

	/* set file position */
	mb_io_ptr->file_pos = mb_io_ptr->file_bytes;

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;

	/* read packets until a usable BTH0 packet or a whole water column ping
	    (WCD0 packets, ended by a packet of another ping, a BTH0 packet or
	    the end of the file) is found */
	bool done = false;
	while (!done) {
		unsigned int name, size;
		bool in_buffer;
		if (data->pending) {
			name = data->pending_name;
			size = data->pending_size;
			in_buffer = true;
			data->pending = false;
		}
		else {
			status = mbsys_r2sonic_read_packet(verbose, mbio_ptr, data->buffer, &name, &size, &in_buffer, error);
		}

		/* the water column ping read so far ends here */
		bool wc_ends = false;
		if (data->wc_active) {
			if (status == MB_FAILURE || (in_buffer && name == MBSYS_R2SONIC_BTH0)) {
				wc_ends = true;
			}
			else if (in_buffer && name == MBSYS_R2SONIC_WCD0) {
				unsigned int ping_number;
				bool has_h0;
				if (mbsys_r2sonic_wcd0_ping(data->buffer, size, &ping_number, &has_h0) == MB_SUCCESS &&
				    (has_h0 || ping_number != store->wc_ping_number))
					wc_ends = true;
			}
		}
		if (wc_ends) {
			data->wc_active = false;
			if (status == MB_SUCCESS) {
				data->pending = true;
				data->pending_name = name;
				data->pending_size = size;
			}
			if (data->wc_has_a1 && store->wc_total_samples > 0) {
				store->kind = MB_DATA_WATER_COLUMN;
				status = MB_SUCCESS;
				*error = MB_ERROR_NO_ERROR;
				done = true;
			}
			else {
				data->n_wc_fragments++;
				done = (status == MB_FAILURE);
			}
		}
		else if (status == MB_FAILURE) {
			done = true;
		}
		else if (in_buffer && name == MBSYS_R2SONIC_BTH0) {
			int parse_error = MB_ERROR_NO_ERROR;
			if (mbsys_r2sonic_parse_bth0(verbose, mbio_ptr, store, data->buffer, size, &parse_error) == MB_SUCCESS) {
				status = mbsys_r2sonic_calc_bathymetry(verbose, store, error);
				done = true;
			}
			else {
				data->n_skipped++;
			}
		}
		else if (in_buffer && name == MBSYS_R2SONIC_WCD0) {
			unsigned int ping_number;
			bool has_h0;
			mbsys_r2sonic_wcd0_ping(data->buffer, size, &ping_number, &has_h0);
			if (data->wc_active || has_h0) {
				int wc_error = MB_ERROR_NO_ERROR;
				status = mbsys_r2sonic_parse_wcd0(verbose, store, data->buffer, size, &data->wc_active,
				                                  &data->wc_has_a1, &wc_error);
				if (status == MB_FAILURE) {
					*error = wc_error;
					done = true;
				}
			}
			else {
				data->n_wc_fragments++;
			}
		}
	}

	mb_io_ptr->file_bytes = ftell(mb_io_ptr->mbfp);

	/* set error and kind in mb_io_ptr */
	mb_io_ptr->new_error = *error;
	mb_io_ptr->new_kind = (status == MB_SUCCESS) ? store->kind : MB_DATA_NONE;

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
int mbr_wt_r2sonicr(int verbose, void *mbio_ptr, void *store_ptr, int *error) {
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
int mbr_register_r2sonicr(int verbose, void *mbio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
	}

	struct mb_io_struct *mb_io_ptr = (struct mb_io_struct *)mbio_ptr;

	/* set format info parameters */
	const int status = mbr_info_r2sonicr(
	    verbose, &mb_io_ptr->system, &mb_io_ptr->beams_bath_max, &mb_io_ptr->beams_amp_max, &mb_io_ptr->pixels_ss_max,
	    mb_io_ptr->format_name, mb_io_ptr->system_name, mb_io_ptr->format_description, &mb_io_ptr->numfile, &mb_io_ptr->filetype,
	    &mb_io_ptr->variable_beams, &mb_io_ptr->traveltime, &mb_io_ptr->beam_flagging, &mb_io_ptr->platform_source,
	    &mb_io_ptr->nav_source, &mb_io_ptr->sensordepth_source, &mb_io_ptr->heading_source, &mb_io_ptr->attitude_source,
	    &mb_io_ptr->svp_source, &mb_io_ptr->beamwidth_xtrack, &mb_io_ptr->beamwidth_ltrack, error);

	/* set format and system specific function pointers */
	mb_io_ptr->mb_io_format_alloc = &mbr_alm_r2sonicr;
	mb_io_ptr->mb_io_format_free = &mbr_dem_r2sonicr;
	mb_io_ptr->mb_io_store_alloc = &mbsys_r2sonic_alloc;
	mb_io_ptr->mb_io_store_free = &mbsys_r2sonic_deall;
	mb_io_ptr->mb_io_read_ping = &mbr_rt_r2sonicr;
	mb_io_ptr->mb_io_write_ping = &mbr_wt_r2sonicr;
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
	mb_io_ptr->mb_io_extract_wcdimensions = &mbsys_r2sonic_extract_wcdimensions;
	mb_io_ptr->mb_io_extract_wc = &mbsys_r2sonic_extract_wc;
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
