/*--------------------------------------------------------------------
 *    The MB-system:	mb_segy.c	5/25/2004
 *
 *    Copyright (c) 2004-2025 by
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
 * mb_segy.c includes the functions used to read and write segy files.
 *
 * Author:	D. W. Caress
 * Date:	May 25, 2004
 */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mb_define.h"
#include "mb_segy.h"
#include "mb_status.h"
#include "mb_swap.h"


/*--------------------------------------------------------------------*/
/* 	function mb_segy_read_init opens an existing segy file for
    reading. The file headers are returned */
int mb_segy_read_init(int verbose, char *segyfile, void **mbsegyio_ptr, struct mb_segyasciiheader_struct *segyasciiheader,
                      struct mb_segyfileheader_struct *segyfileheader, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       segyfile:            %s\n", segyfile);
		fprintf(stderr, "dbg2       mbsegyio_ptr:        %p\n", (void *)mbsegyio_ptr);
		fprintf(stderr, "dbg2       asciiheader:         %p\n", (void *)segyasciiheader);
		fprintf(stderr, "dbg2       fileheader:          %p\n", (void *)segyfileheader);
	}

	struct mb_segyio_struct *mb_segyio_ptr = NULL;
	struct mb_segyasciiheader_struct *asciiheader;
	struct mb_segyfileheader_struct *fileheader;

	int status = MB_SUCCESS;

	/* allocate memory for mbsegyio descriptor */
	if ((status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mb_segyio_struct), (void **)mbsegyio_ptr, error)) ==
	    MB_SUCCESS) {
		/* get structure */
		mb_segyio_ptr = (struct mb_segyio_struct *)*mbsegyio_ptr;

		/* zero the structure */
		memset(mb_segyio_ptr, 0, sizeof(struct mb_segyio_struct));

		/* allocate buffer memory */
		status = mb_mallocd(verbose, __FILE__, __LINE__, MB_SEGY_FILEHEADER_LENGTH, (void **)&(mb_segyio_ptr->buffer), error);
		if (status == MB_SUCCESS)
			mb_segyio_ptr->bufferalloc = MB_SEGY_FILEHEADER_LENGTH;
		else
			mb_segyio_ptr->bufferalloc = 0;

		/* set local pointers */
		asciiheader = &(mb_segyio_ptr->asciiheader);
		fileheader = &(mb_segyio_ptr->fileheader);
	}

	/* if ok then open the segy file */
	if (status == MB_SUCCESS) {
		/* open the segy file */
		strcpy(mb_segyio_ptr->segyfile, segyfile);
		if ((mb_segyio_ptr->fp = fopen(mb_segyio_ptr->segyfile, "rb")) == NULL) {
			*error = MB_ERROR_OPEN_FAIL;
			status = MB_FAILURE;
			fprintf(stderr, "\nUnable to open segy file %s\n", mb_segyio_ptr->segyfile);
		}

		/* set asciiheader and fileheader flags */
		mb_segyio_ptr->asciiheader_set = false;
		mb_segyio_ptr->fileheader_set = false;
	}

	/* if ok then read file headers */
	if (status == MB_SUCCESS) {
		/* read ascii header */
		if (fread((char *)asciiheader, 1, MB_SEGY_ASCIIHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_ASCIIHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
		else
			mb_segyio_ptr->asciiheader_set = true;

		/* read file header */
		if (fread(mb_segyio_ptr->buffer, 1, MB_SEGY_FILEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_FILEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
		else
			mb_segyio_ptr->fileheader_set = true;

		/* extract file header data */
		if (status == MB_SUCCESS) {
			int index = 0;
			char *buffer = mb_segyio_ptr->buffer;

			/* get the byte order: the SEG-Y rev 2 byte order constant at bytes
			   3297-3300 if it is set, else the sample format code, which is
			   1-16 when read in the right order; files are big-endian unless
			   one of these shows otherwise */
			int byteorder = 0;
			mb_get_binary_int(false, (void *)&(buffer[96]), &byteorder);
			short format_be = 0;
			short format_le = 0;
			mb_get_binary_short(false, (void *)&(buffer[24]), &format_be);
			mb_get_binary_short(true, (void *)&(buffer[24]), &format_le);
			if (byteorder == 0x01020304)
				mb_segyio_ptr->swapped = false;
			else if (byteorder == 0x04030201)
				mb_segyio_ptr->swapped = true;
			else if ((format_be < 1 || format_be > 16) && format_le >= 1 && format_le <= 16)
				mb_segyio_ptr->swapped = true;
			else
				mb_segyio_ptr->swapped = false;
			const bool swapped = mb_segyio_ptr->swapped;

			mb_get_binary_int(swapped, (void *)&(buffer[index]), &(fileheader->jobid));
			index += 4;
			mb_get_binary_int(swapped, (void *)&(buffer[index]), &(fileheader->line));
			index += 4;
			mb_get_binary_int(swapped, (void *)&(buffer[index]), &(fileheader->reel));
			index += 4;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->channels));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->aux_channels));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sample_interval));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sample_interval_org));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->number_samples));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->number_samples_org));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->format));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->cdp_fold));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->trace_sort));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->vertical_sum));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_start));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_end));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_length));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_type));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_trace));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_taper_start));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_taper_end));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->sweep_taper));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->correlated));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->binary_gain));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->amplitude));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->units));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->impulse_polarity));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->vibrate_polarity));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->domain));
			index += 2;
			/* keep bytes 62-399 as they are, so that a file header read here
			   is written back unchanged by mb_segy_write_init() */
			for (int i = 0; i < 338; i++)
				fileheader->extra[i] = buffer[index + i];
			index += 238;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->rev));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->fixed_length));
			index += 2;
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(fileheader->num_ext_headers));
			index += 2;

			/* get the SEG-Y revision: rev 1 writes 0x0100 and rev 2 the major and
			   minor revision in bytes 3501 and 3502, while some programs write
			   1, 2, 100 or 200 */
			const unsigned char rev_byte = (unsigned char)buffer[300];
			if (rev_byte == 1 || rev_byte == 2)
				mb_segyio_ptr->rev_major = rev_byte;
			else if (fileheader->rev == 1 || fileheader->rev == 100)
				mb_segyio_ptr->rev_major = 1;
			else if (fileheader->rev == 2 || fileheader->rev == 200)
				mb_segyio_ptr->rev_major = 2;
			else if (fileheader->rev >= 256)
				mb_segyio_ptr->rev_major = fileheader->rev >= 512 ? 2 : 1;
			else
				mb_segyio_ptr->rev_major = 0;

			/* fixed length traces (rev 1 and later) and additional trace headers (rev 2 and later) */
			mb_segyio_ptr->fixed_length = mb_segyio_ptr->rev_major >= 1 && fileheader->fixed_length == 1;
			unsigned short additional = 0;
			if (mb_segyio_ptr->rev_major >= 2)
				mb_get_binary_short(swapped, (void *)&(buffer[306]), &additional);
			mb_segyio_ptr->additional_headers = additional;
			mb_segyio_ptr->rev2_codes = mb_segyio_ptr->rev_major >= 2;
		}

		/* skip the extended textual file headers (SEG-Y rev 1 and later): a
		   given number of 3200 byte records, or with -1 records up to the one
		   holding the stanza ((SEG: EndText)), in EBCDIC or ASCII */
		if (status == MB_SUCCESS && mb_segyio_ptr->rev_major >= 1 && fileheader->num_ext_headers != 0) {
			const char endtext_ascii[] = "((SEG: EndText))";
			const unsigned char endtext_ebcdic[] = {0x4D, 0x4D, 0xE2, 0xC5, 0xC7, 0x7A, 0x40, 0xC5,
			                                        0x95, 0x84, 0xE3, 0x85, 0xA7, 0xA3, 0x5D, 0x5D};
			const size_t endtext_len = sizeof(endtext_ebcdic);
			const int nmax = fileheader->num_ext_headers > 0 ? fileheader->num_ext_headers : 10000;
			char record[MB_SEGY_ASCIIHEADER_LENGTH];
			bool done = false;
			for (int n = 0; n < nmax && !done && status == MB_SUCCESS; n++) {
				if (fread(record, 1, MB_SEGY_ASCIIHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_ASCIIHEADER_LENGTH) {
					status = MB_FAILURE;
					*error = MB_ERROR_EOF;
				}
				else if (fileheader->num_ext_headers < 0) {
					for (size_t i = 0; i + endtext_len <= MB_SEGY_ASCIIHEADER_LENGTH && !done; i++) {
						if (memcmp(&record[i], endtext_ascii, endtext_len) == 0 ||
						    memcmp(&record[i], endtext_ebcdic, endtext_len) == 0)
							done = true;
					}
				}
			}
			if (status == MB_SUCCESS && fileheader->num_ext_headers < 0 && !done) {
				status = MB_FAILURE;
				*error = MB_ERROR_BAD_FORMAT;
				fprintf(stderr, "\nUnable to find the end of the extended textual headers of segy file %s\n",
				        mb_segyio_ptr->segyfile);
			}
		}

		/* sample format codes 6 and 11 have other sizes in SEG-Y rev 2 than in older files (8 and 2 bytes
		   instead of 4), and files do not always state their revision: where traces of the file header's
		   number of samples fill the file with only one of the two sizes, that size decides */
		if (status == MB_SUCCESS && (fileheader->format == 6 || fileheader->format == 11) &&
		    fileheader->number_samples > 0) {
			const long start = ftell(mb_segyio_ptr->fp);
			if (start >= 0 && fseek(mb_segyio_ptr->fp, 0L, SEEK_END) == 0) {
				const long end = ftell(mb_segyio_ptr->fp);
				const long data = end - start;
				const long headers = MB_SEGY_TRACEHEADER_LENGTH * (1L + mb_segyio_ptr->additional_headers);
				const long trace_old = headers + 4L * fileheader->number_samples;
				const long trace_new = headers + (fileheader->format == 6 ? 8L : 2L) * fileheader->number_samples;
				bool fits_old = data > 0 && data % trace_old == 0;
				bool fits_new = data > 0 && data % trace_new == 0;
				/* both fit: the size after which a second trace header follows with the first's number of
				   samples, sample interval, year and day (bytes 115-118 and 157-160) */
				if (fits_old && fits_new && data >= trace_old + MB_SEGY_TRACEHEADER_LENGTH &&
				    data >= trace_new + MB_SEGY_TRACEHEADER_LENGTH) {
					char first[MB_SEGY_TRACEHEADER_LENGTH], second[MB_SEGY_TRACEHEADER_LENGTH];
					bool same[2] = {false, false};
					for (int k = 0; k < 2; k++) {
						const long next = start + (k == 0 ? trace_old : trace_new);
						if (fseek(mb_segyio_ptr->fp, start, SEEK_SET) == 0 &&
						    fread(first, 1, MB_SEGY_TRACEHEADER_LENGTH, mb_segyio_ptr->fp) == MB_SEGY_TRACEHEADER_LENGTH &&
						    fseek(mb_segyio_ptr->fp, next, SEEK_SET) == 0 &&
						    fread(second, 1, MB_SEGY_TRACEHEADER_LENGTH, mb_segyio_ptr->fp) == MB_SEGY_TRACEHEADER_LENGTH)
							same[k] = memcmp(&first[114], &second[114], 4) == 0 && memcmp(&first[156], &second[156], 4) == 0;
					}
					if (same[0] != same[1]) {
						fits_old = same[0];
						fits_new = same[1];
					}
				}
				if (fits_old != fits_new)
					mb_segyio_ptr->rev2_codes = fits_new;
			}
			if (start < 0 || fseek(mb_segyio_ptr->fp, start, SEEK_SET) != 0) {
				status = MB_FAILURE;
				*error = MB_ERROR_EOF;
			}
		}

		/* copy the output structures if pointers provided */
		if (segyasciiheader != NULL)
			*segyasciiheader = *asciiheader;
		if (segyfileheader != NULL)
			*segyfileheader = *fileheader;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       asciiheader:         %p\n", (void *)asciiheader);
		fprintf(stderr, "dbg2       fileheader:          %p\n", (void *)fileheader);
		for (int j = 0; j < 40; j++) {
			fprintf(stderr, "dbg2       asciiheader[%d]:", j);
			for (int i = 0; i < 80; i++)
				fprintf(stderr, "%c", asciiheader->line[j][i]);
			fprintf(stderr, "\n");
		}
		fprintf(stderr, "dbg2       jobid:               %d\n", fileheader->jobid);
		fprintf(stderr, "dbg2       line:                %d\n", fileheader->line);
		fprintf(stderr, "dbg2       reel:                %d\n", fileheader->reel);
		fprintf(stderr, "dbg2       channels:            %d\n", fileheader->channels);
		fprintf(stderr, "dbg2       aux_channels:        %d\n", fileheader->aux_channels);
		fprintf(stderr, "dbg2       sample_interval:     %d\n", fileheader->sample_interval);
		fprintf(stderr, "dbg2       sample_interval_org: %d\n", fileheader->sample_interval_org);
		fprintf(stderr, "dbg2       number_samples:      %d\n", fileheader->number_samples);
		fprintf(stderr, "dbg2       number_samples_org:  %d\n", fileheader->number_samples_org);
		fprintf(stderr, "dbg2       format:              %d\n", fileheader->format);
		fprintf(stderr, "dbg2       cdp_fold:            %d\n", fileheader->cdp_fold);
		fprintf(stderr, "dbg2       trace_sort:          %d\n", fileheader->trace_sort);
		fprintf(stderr, "dbg2       vertical_sum:        %d\n", fileheader->vertical_sum);
		fprintf(stderr, "dbg2       sweep_start:         %d\n", fileheader->sweep_start);
		fprintf(stderr, "dbg2       sweep_end:           %d\n", fileheader->sweep_end);
		fprintf(stderr, "dbg2       sweep_length:        %d\n", fileheader->sweep_length);
		fprintf(stderr, "dbg2       sweep_type:          %d\n", fileheader->sweep_type);
		fprintf(stderr, "dbg2       sweep_trace:         %d\n", fileheader->sweep_trace);
		fprintf(stderr, "dbg2       sweep_taper_start:   %d\n", fileheader->sweep_taper_start);
		fprintf(stderr, "dbg2       sweep_taper_end:     %d\n", fileheader->sweep_taper_end);
		fprintf(stderr, "dbg2       sweep_taper:         %d\n", fileheader->sweep_taper);
		fprintf(stderr, "dbg2       correlated:          %d\n", fileheader->correlated);
		fprintf(stderr, "dbg2       binary_gain:         %d\n", fileheader->binary_gain);
		fprintf(stderr, "dbg2       amplitude:           %d\n", fileheader->amplitude);
		fprintf(stderr, "dbg2       units:               %d\n", fileheader->units);
		fprintf(stderr, "dbg2       impulse_polarity:    %d\n", fileheader->impulse_polarity);
		fprintf(stderr, "dbg2       vibrate_polarity:    %d\n", fileheader->vibrate_polarity);
		fprintf(stderr, "dbg2       domain:              %d\n", fileheader->domain);
		for (int i = 0; i < 238; i++)
			fprintf(stderr, "dbg2       extra[%d]:          %d\n", i, fileheader->extra[i]);
		fprintf(stderr, "dbg2       SEG Y format rev:     %d\n", fileheader->rev);
		fprintf(stderr, "dbg2       fixed_length flag:    %d\n", fileheader->fixed_length);
		fprintf(stderr, "dbg2       num extended headers: %d\n", fileheader->num_ext_headers);
		for (int i = 238; i < 238 + 94; i++)
			fprintf(stderr, "dbg2       extra[%d]:          %d\n", i, fileheader->extra[i]);
		fprintf(stderr, "dbg2       fp:            %p\n", (void *)mb_segyio_ptr->fp);
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_write_init opens a new segy file for
    writing. The file headers are inserted. */
int mb_segy_write_init(int verbose, char *segyfile, struct mb_segyasciiheader_struct *asciiheader,
                       struct mb_segyfileheader_struct *fileheader, void **mbsegyio_ptr, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       segyfile:            %s\n", segyfile);
		fprintf(stderr, "dbg2       asciiheader:         %p\n", (void *)asciiheader);
		fprintf(stderr, "dbg2       fileheader:          %p\n", (void *)fileheader);
		if (asciiheader != NULL)
			for (int j = 0; j < 40; j++) {
				fprintf(stderr, "dbg2       asciiheader[%d]:", j);
				for (int i = 0; i < 80; i++)
					fprintf(stderr, "%c", asciiheader->line[j][i]);
				fprintf(stderr, "\n");
			}
		if (fileheader != NULL) {
			fprintf(stderr, "dbg2       jobid:               %d\n", fileheader->jobid);
			fprintf(stderr, "dbg2       line:                %d\n", fileheader->line);
			fprintf(stderr, "dbg2       reel:                %d\n", fileheader->reel);
			fprintf(stderr, "dbg2       channels:            %d\n", fileheader->channels);
			fprintf(stderr, "dbg2       aux_channels:        %d\n", fileheader->aux_channels);
			fprintf(stderr, "dbg2       sample_interval:     %d\n", fileheader->sample_interval);
			fprintf(stderr, "dbg2       sample_interval_org: %d\n", fileheader->sample_interval_org);
			fprintf(stderr, "dbg2       number_samples:      %d\n", fileheader->number_samples);
			fprintf(stderr, "dbg2       number_samples_org:  %d\n", fileheader->number_samples_org);
			fprintf(stderr, "dbg2       format:              %d\n", fileheader->format);
			fprintf(stderr, "dbg2       cdp_fold:            %d\n", fileheader->cdp_fold);
			fprintf(stderr, "dbg2       trace_sort:          %d\n", fileheader->trace_sort);
			fprintf(stderr, "dbg2       vertical_sum:        %d\n", fileheader->vertical_sum);
			fprintf(stderr, "dbg2       sweep_start:         %d\n", fileheader->sweep_start);
			fprintf(stderr, "dbg2       sweep_end:           %d\n", fileheader->sweep_end);
			fprintf(stderr, "dbg2       sweep_length:        %d\n", fileheader->sweep_length);
			fprintf(stderr, "dbg2       sweep_type:          %d\n", fileheader->sweep_type);
			fprintf(stderr, "dbg2       sweep_trace:         %d\n", fileheader->sweep_trace);
			fprintf(stderr, "dbg2       sweep_taper_start:   %d\n", fileheader->sweep_taper_start);
			fprintf(stderr, "dbg2       sweep_taper_end:     %d\n", fileheader->sweep_taper_end);
			fprintf(stderr, "dbg2       sweep_taper:         %d\n", fileheader->sweep_taper);
			fprintf(stderr, "dbg2       correlated:          %d\n", fileheader->correlated);
			fprintf(stderr, "dbg2       binary_gain:         %d\n", fileheader->binary_gain);
			fprintf(stderr, "dbg2       amplitude:           %d\n", fileheader->amplitude);
			fprintf(stderr, "dbg2       units:               %d\n", fileheader->units);
			fprintf(stderr, "dbg2       impulse_polarity:    %d\n", fileheader->impulse_polarity);
			fprintf(stderr, "dbg2       vibrate_polarity:    %d\n", fileheader->vibrate_polarity);
			fprintf(stderr, "dbg2       domain:              %d\n", fileheader->domain);
			for (int i = 0; i < 338; i++)
				fprintf(stderr, "dbg2       extra[%d]::          %d", i, fileheader->extra[i]);
		}
		fprintf(stderr, "dbg2       mbsegyio_ptr:        %p\n", (void *)mbsegyio_ptr);
	}

	struct mb_segyio_struct *mb_segyio_ptr = NULL;
	int status = MB_SUCCESS;

	/* allocate memory for mbsegyio descriptor */
	if ((status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mb_segyio_struct), (void **)mbsegyio_ptr, error)) ==
	    MB_SUCCESS) {
		/* get structure */
		mb_segyio_ptr = (struct mb_segyio_struct *)*mbsegyio_ptr;

		/* zero the structure */
		memset(mb_segyio_ptr, 0, sizeof(struct mb_segyio_struct));

		/* allocate buffer memory */
		status = mb_mallocd(verbose, __FILE__, __LINE__, MB_SEGY_FILEHEADER_LENGTH, (void **)&(mb_segyio_ptr->buffer), error);
		if (status == MB_SUCCESS)
			mb_segyio_ptr->bufferalloc = MB_SEGY_FILEHEADER_LENGTH;
		else
			mb_segyio_ptr->bufferalloc = 0;
	}

	/* if ok then open the segy file */
	if (status == MB_SUCCESS) {
		/* open the segy file */
		strcpy(mb_segyio_ptr->segyfile, segyfile);
		if ((mb_segyio_ptr->fp = fopen(mb_segyio_ptr->segyfile, "wb")) == NULL) {
			*error = MB_ERROR_OPEN_FAIL;
			status = MB_FAILURE;
			fprintf(stderr, "\nUnable to open segy file %s\n", mb_segyio_ptr->segyfile);
		}

		/* set asciiheader and fileheader flags */
		mb_segyio_ptr->asciiheader_set = false;
		mb_segyio_ptr->fileheader_set = false;
	}

	/* handle the asciiheader structure */
	if (status == MB_SUCCESS && asciiheader != NULL) {
		/* copy the asciiheader structure */
		mb_segyio_ptr->asciiheader = *asciiheader;

		/* if ok then write ascii header */
		if (fwrite(asciiheader, 1, MB_SEGY_ASCIIHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_ASCIIHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_WRITE_FAIL;
		}
		else
			mb_segyio_ptr->asciiheader_set = true;
	}

	/* handle the fileheader structure */
	if (status == MB_SUCCESS && fileheader != NULL) {
		/* copy the fileheader structure */
		mb_segyio_ptr->fileheader = *fileheader;

		/* insert file header */
		int index = 0;
		char *buffer = mb_segyio_ptr->buffer;
		mb_put_binary_int(false, fileheader->jobid, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_int(false, fileheader->line, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_int(false, fileheader->reel, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_short(false, fileheader->channels, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->aux_channels, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sample_interval, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sample_interval_org, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->number_samples, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->number_samples_org, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->format, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->cdp_fold, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->trace_sort, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->vertical_sum, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_start, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_end, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_length, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_type, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_trace, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper_start, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper_end, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->correlated, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->binary_gain, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->amplitude, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->units, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->impulse_polarity, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->vibrate_polarity, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->domain, (void *)&(buffer[index]));
		index += 2;
		for (int i = 0; i < 338; i++) {
			buffer[index] = fileheader->extra[i];
			index++;
		}

		/* write file header */
		if (fwrite(buffer, 1, MB_SEGY_FILEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_FILEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_WRITE_FAIL;
		}
		else
			mb_segyio_ptr->fileheader_set = true;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_close closes a segy file that was opened
    for either reading or writing. */
int mb_segy_close(int verbose, void **mbsegyio_ptr, int *error) {
	struct mb_segyio_struct *mb_segyio_ptr = (struct mb_segyio_struct *)*mbsegyio_ptr;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:     %d\n", verbose);
		fprintf(stderr, "dbg2       fp:          %p\n", (void *)mb_segyio_ptr->fp);
	}

	/* deallocate memory */
	if (mb_segyio_ptr->bufferalloc > 0)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&(mb_segyio_ptr->buffer), error);
	if (mb_segyio_ptr->tracealloc > 0)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&(mb_segyio_ptr->trace), error);

	/* close the segy file */
	fclose(mb_segyio_ptr->fp);
	mb_segyio_ptr->fp = NULL;

  /* deallocate segyio structure */
	mb_freed(verbose, __FILE__, __LINE__, mbsegyio_ptr, error);

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       fp:            %p\n", (void *)mb_segyio_ptr->fp);
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_sample_bytes returns the size in bytes of one sample
    of the given SEG-Y sample format code; codes 6 and 11 have their SEG-Y
    rev 2 meanings only in files of revision 2 or later */
static size_t mb_segy_sample_bytes(int format, int rev_major) {
	switch (format) {
	case 3:
		return 2;
	case 6:
		return rev_major >= 2 ? 8 : 4;
	case 7:
	case 15:
		return 3;
	case 8:
	case 16:
		return 1;
	case 9:
	case 12:
		return 8;
	case 11:
		return rev_major >= 2 ? 2 : 4;
	default: /* 1, 2, 4, 5, 10 and unknown codes */
		return 4;
	}
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_get_uint assembles an unsigned integer of nbytes bytes
    stored big-endian, or little-endian if swapped */
static uint64_t mb_segy_get_uint(const unsigned char *p, size_t nbytes, bool swapped) {
	uint64_t value = 0;
	for (size_t i = 0; i < nbytes; i++)
		value = (value << 8) | p[swapped ? nbytes - 1 - i : i];
	return value;
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_sample_value decodes one sample of the given SEG-Y
    sample format code; unknown codes (and the obsolete code 4, fixed point
    with gain) give zero */
static double mb_segy_sample_value(const unsigned char *p, int format, int rev_major, bool swapped) {
	double value = 0.0;
	if (format == 1) {
		/* IBM System/360 hexadecimal floating point: sign bit, 7 bit
		   exponent of 16 biased by 64, 24 bit fraction */
		const uint32_t ibm = (uint32_t)mb_segy_get_uint(p, 4, swapped);
		const uint32_t fraction = ibm & 0x00ffffff;
		const int exponent = (int)((ibm >> 24) & 0x7f) - 64;
		value = ldexp((double)fraction, 4 * exponent - 24);
		if (ibm & 0x80000000)
			value = -value;
	}
	else if (format == 2) {
		value = (double)(int32_t)(uint32_t)mb_segy_get_uint(p, 4, swapped);
	}
	else if (format == 3) {
		value = (double)(int16_t)(uint16_t)mb_segy_get_uint(p, 2, swapped);
	}
	else if (format == 5 || (format == 6 && rev_major < 2)) {
		float fvalue;
		mb_get_binary_float(swapped, (void *)p, &fvalue);
		value = fvalue;
	}
	else if (format == 6) {
		mb_get_binary_double(swapped, (void *)p, &value);
	}
	else if (format == 7) {
		const uint32_t u = (uint32_t)mb_segy_get_uint(p, 3, swapped);
		value = (double)((u & 0x800000) ? (int32_t)u - 0x1000000 : (int32_t)u);
	}
	else if (format == 8) {
		value = (double)(int8_t)p[0];
	}
	else if (format == 9) {
		value = (double)(int64_t)mb_segy_get_uint(p, 8, swapped);
	}
	else if (format == 10) {
		value = (double)(uint32_t)mb_segy_get_uint(p, 4, swapped);
	}
	else if (format == 11 && rev_major < 2) {
		/* SIOSEIS convention: little-endian IEEE float whatever the
		   byte order of the headers */
		float fvalue;
		mb_get_binary_float(true, (void *)p, &fvalue);
		value = fvalue;
	}
	else if (format == 11) {
		value = (double)(uint16_t)mb_segy_get_uint(p, 2, swapped);
	}
	else if (format == 12) {
		value = (double)mb_segy_get_uint(p, 8, swapped);
	}
	else if (format == 15) {
		value = (double)mb_segy_get_uint(p, 3, swapped);
	}
	else if (format == 16) {
		value = (double)p[0];
	}
	return value;
}

/*--------------------------------------------------------------------*/
/* 	function mb_segy_read_trace reads a trace header and the trace
    data from an open segy file. The trace data array is passed
    in as a handle along with the allocated memory so that
    additional memory can be allocated if necessary */
int mb_segy_read_trace(int verbose, void *mbsegyio_ptr, struct mb_segytraceheader_struct *traceheaderptr, float **traceptr,
                       int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       mbsegyio_ptr:     %p\n", (void *)mbsegyio_ptr);
		fprintf(stderr, "dbg2       traceheaderptr:   %p\n", (void *)traceheaderptr);
		fprintf(stderr, "dbg2       traceptr:         %p\n", (void *)traceptr);
		fprintf(stderr, "dbg2       *traceptr:        %p\n", (void *)*traceptr);
	}

	/* get segyio pointer */
	struct mb_segyio_struct *mb_segyio_ptr = (struct mb_segyio_struct *)mbsegyio_ptr;
	struct mb_segyfileheader_struct *fileheader = (struct mb_segyfileheader_struct *)&(mb_segyio_ptr->fileheader);
	struct mb_segytraceheader_struct *traceheader = (struct mb_segytraceheader_struct *)&(mb_segyio_ptr->traceheader);

	int status = MB_SUCCESS;

	/* make sure there is adequate memory in the buffer */
	if (mb_segyio_ptr->bufferalloc < MB_SEGY_TRACEHEADER_LENGTH) {
		/* allocate buffer memory */
		status = mb_reallocd(verbose, __FILE__, __LINE__, MB_SEGY_TRACEHEADER_LENGTH, (void **)(void **)&(mb_segyio_ptr->buffer),
		                     error);
		if (status == MB_SUCCESS)
			mb_segyio_ptr->bufferalloc = MB_SEGY_TRACEHEADER_LENGTH;
		else
			mb_segyio_ptr->bufferalloc = 0;
	}

	char *buffer;

	/* read trace header */
	if (status == MB_SUCCESS) {
		buffer = (char *)mb_segyio_ptr->buffer;
		if (fread(buffer, 1, MB_SEGY_TRACEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_TRACEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
	}

	int index = 0;

	/* extract trace header data */
	const bool swapped = mb_segyio_ptr->swapped;
	if (status == MB_SUCCESS) {
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->seq_num));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->seq_reel));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->shot_num));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->shot_tr));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->espn));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->rp_num));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->rp_tr));
		index += 4;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->trc_id));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->num_vstk));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->cdp_fold));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->use));
		index += 2;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->range));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->grp_elev));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_elev));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_depth));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->grp_datum));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_datum));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_wbd));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->grp_wbd));
		index += 4;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->elev_scalar));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->coord_scalar));
		index += 2;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_long));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->src_lat));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->grp_long));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->grp_lat));
		index += 4;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->coord_units));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->wvel));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->sbvel));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->src_up_vel));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->grp_up_vel));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->src_static));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->grp_static));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->tot_static));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->laga));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->lagb));
		if (swapped) {
			/* little-endian files: the delay recording time of bytes 108-109 */
			short delay = 0;
			mb_get_binary_short(swapped, (void *)&(buffer[index + 2]), &delay);
			traceheader->delay_mils = delay;
		}
		else {
			/* big-endian files: bytes 106-109 as one integer, as MB-System writes it */
			mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->delay_mils));
		}
		index += 4;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->smute_mils));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->emute_mils));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->nsamps));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->si_micros));
		index += 2;
		for (int i = 0; i < 19; i++) {
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->other_1[i]));
			index += 2;
		}
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->year));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->day_of_yr));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->hour));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->min));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->sec));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->mils));
		index += 2;
		mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->tr_weight));
		index += 2;
		for (int i = 0; i < 5; i++) {
			mb_get_binary_short(swapped, (void *)&(buffer[index]), &(traceheader->other_2[i]));
			index += 2;
		}
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->delay));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->smute_sec));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->emute_sec));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->si_secs));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->wbt_secs));
		index += 4;
		mb_get_binary_int(swapped, (void *)&(buffer[index]), &(traceheader->end_of_rp));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->dummy1));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->dummy2));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->dummy3));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->sensordepthtime));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->soundspeed));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->distance));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->roll));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->pitch));
		index += 4;
		mb_get_binary_float(swapped, (void *)&(buffer[index]), &(traceheader->heading));
		index += 4;

		/* the number of samples and the sample interval of the file header where the file has fixed
		   length traces, or where the trace header gives none */
		if ((mb_segyio_ptr->fixed_length || traceheader->nsamps == 0) && fileheader->number_samples > 0)
			traceheader->nsamps = fileheader->number_samples;
		if (traceheader->si_micros == 0)
			traceheader->si_micros = fileheader->sample_interval;
	}

	/* skip the additional trace headers (SEG-Y rev 2): their number is in bytes 157-158 of the first
	   of them, or else the file header's maximum */
	if (status == MB_SUCCESS && mb_segyio_ptr->additional_headers > 0) {
		char extension[MB_SEGY_TRACEHEADER_LENGTH];
		if (fread(extension, 1, MB_SEGY_TRACEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_TRACEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
		else {
			unsigned short count = 0;
			mb_get_binary_short(swapped, (void *)&(extension[156]), &count);
			if (count == 0)
				count = (unsigned short)mb_segyio_ptr->additional_headers;
			if (count > 1 && fseek(mb_segyio_ptr->fp, (long)(count - 1) * MB_SEGY_TRACEHEADER_LENGTH, SEEK_CUR) != 0) {
				status = MB_FAILURE;
				*error = MB_ERROR_EOF;
			}
		}
	}

	size_t bytes_per_sample = 4;

	/* make sure there is adequate memory */
	if (status == MB_SUCCESS) {
		/* get bytes per sample */
		bytes_per_sample = mb_segy_sample_bytes(fileheader->format, mb_segyio_ptr->rev2_codes ? 2 : 0);

		/* check buffer memory */
		if (mb_segyio_ptr->bufferalloc < bytes_per_sample * traceheader->nsamps) {
			/* allocate buffer memory */
			status = mb_reallocd(verbose, __FILE__, __LINE__, bytes_per_sample * traceheader->nsamps,
			                     (void **)&(mb_segyio_ptr->buffer), error);
			if (status == MB_SUCCESS)
				mb_segyio_ptr->bufferalloc = bytes_per_sample * traceheader->nsamps;
			else
				mb_segyio_ptr->bufferalloc = 0;
		}

		/* check trace memory */
		if (status == MB_SUCCESS && mb_segyio_ptr->tracealloc < sizeof(float) * traceheader->nsamps) {
			/* allocate trace memory */
			status = mb_reallocd(verbose, __FILE__, __LINE__, sizeof(float) * traceheader->nsamps,
			                     (void **)&(mb_segyio_ptr->trace), error);
			if (status == MB_SUCCESS)
				mb_segyio_ptr->tracealloc = sizeof(float) * traceheader->nsamps;
			else
				mb_segyio_ptr->tracealloc = 0;
		}
	}

	/* read trace */
	if (status == MB_SUCCESS) {
		buffer = mb_segyio_ptr->buffer;
		if (fread(buffer, 1, bytes_per_sample * traceheader->nsamps, mb_segyio_ptr->fp) !=
		    bytes_per_sample * traceheader->nsamps) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
	}

	float *trace = NULL;

	/* extract trace data */
	if (status == MB_SUCCESS) {
		trace = (float *)mb_segyio_ptr->trace;
		const unsigned char *samples = (const unsigned char *)buffer;
		for (int i = 0; i < traceheader->nsamps; i++)
			trace[i] = (float)mb_segy_sample_value(&samples[i * bytes_per_sample], fileheader->format,
			                                       mb_segyio_ptr->rev2_codes ? 2 : 0, swapped);
	}

	/* set return pointers */
	if (status == MB_SUCCESS) {
		*traceheaderptr = *traceheader;
		*traceptr = trace;
	}

	if (verbose >= 2 && *error <= MB_ERROR_NO_ERROR) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       seq_num:           %d\n", traceheader->seq_num);
		fprintf(stderr, "dbg2       seq_reel:          %d\n", traceheader->seq_reel);
		fprintf(stderr, "dbg2       shot_num:          %d\n", traceheader->shot_num);
		fprintf(stderr, "dbg2       shot_tr:           %d\n", traceheader->shot_tr);
		fprintf(stderr, "dbg2       espn:              %d\n", traceheader->espn);
		fprintf(stderr, "dbg2       rp_num:            %d\n", traceheader->rp_num);
		fprintf(stderr, "dbg2       rp_tr:             %d\n", traceheader->rp_tr);
		fprintf(stderr, "dbg2       trc_id:            %d\n", traceheader->trc_id);
		fprintf(stderr, "dbg2       num_vstk:          %d\n", traceheader->num_vstk);
		fprintf(stderr, "dbg2       cdp_fold:          %d\n", traceheader->cdp_fold);
		fprintf(stderr, "dbg2       use:               %d\n", traceheader->use);
		fprintf(stderr, "dbg2       range:             %d\n", traceheader->range);
		fprintf(stderr, "dbg2       grp_elev:          %d\n", traceheader->grp_elev);
		fprintf(stderr, "dbg2       src_elev:          %d\n", traceheader->src_elev);
		fprintf(stderr, "dbg2       src_depth:         %d\n", traceheader->src_depth);
		fprintf(stderr, "dbg2       grp_datum:         %d\n", traceheader->grp_datum);
		fprintf(stderr, "dbg2       src_datum:         %d\n", traceheader->src_datum);
		fprintf(stderr, "dbg2       src_wbd:           %d\n", traceheader->src_wbd);
		fprintf(stderr, "dbg2       grp_wbd:           %d\n", traceheader->grp_wbd);
		fprintf(stderr, "dbg2       elev_scalar:       %d\n", traceheader->elev_scalar);
		fprintf(stderr, "dbg2       coord_scalar:      %d\n", traceheader->coord_scalar);
		fprintf(stderr, "dbg2       src_long:          %d\n", traceheader->src_long);
		fprintf(stderr, "dbg2       src_lat:           %d\n", traceheader->src_lat);
		fprintf(stderr, "dbg2       grp_long:          %d\n", traceheader->grp_long);
		fprintf(stderr, "dbg2       grp_lat:           %d\n", traceheader->grp_lat);
		fprintf(stderr, "dbg2       coord_units:       %d\n", traceheader->coord_units);
		fprintf(stderr, "dbg2       wvel:              %d\n", traceheader->wvel);
		fprintf(stderr, "dbg2       sbvel:             %d\n", traceheader->sbvel);
		fprintf(stderr, "dbg2       src_up_vel:        %d\n", traceheader->src_up_vel);
		fprintf(stderr, "dbg2       grp_up_vel:        %d\n", traceheader->grp_up_vel);
		fprintf(stderr, "dbg2       src_static:        %d\n", traceheader->src_static);
		fprintf(stderr, "dbg2       grp_static:        %d\n", traceheader->grp_static);
		fprintf(stderr, "dbg2       tot_static:        %d\n", traceheader->tot_static);
		fprintf(stderr, "dbg2       laga:              %d\n", traceheader->laga);
		fprintf(stderr, "dbg2       delay_mils:        %d\n", traceheader->delay_mils);
		fprintf(stderr, "dbg2       smute_mils:        %d\n", traceheader->smute_mils);
		fprintf(stderr, "dbg2       emute_mils:        %d\n", traceheader->emute_mils);
		fprintf(stderr, "dbg2       nsamps:            %d\n", traceheader->nsamps);
		fprintf(stderr, "dbg2       si_micros:         %d\n", traceheader->si_micros);
		for (int i = 0; i < 19; i++) {
			fprintf(stderr, "dbg2       other_1[%d]:       %d\n", i, traceheader->other_1[i]);
		}
		fprintf(stderr, "dbg2       year:              %d\n", traceheader->year);
		fprintf(stderr, "dbg2       day_of_yr:         %d\n", traceheader->day_of_yr);
		fprintf(stderr, "dbg2       hour:              %d\n", traceheader->hour);
		fprintf(stderr, "dbg2       min:               %d\n", traceheader->min);
		fprintf(stderr, "dbg2       sec:               %d\n", traceheader->sec);
		fprintf(stderr, "dbg2       mils:              %d\n", traceheader->mils);
		fprintf(stderr, "dbg2       tr_weight:         %d\n", traceheader->tr_weight);
		for (int i = 0; i < 5; i++) {
			fprintf(stderr, "dbg2       other_2[%d]:        %d\n", i, traceheader->other_2[i]);
		}
		fprintf(stderr, "dbg2       delay:             %f\n", traceheader->delay);
		fprintf(stderr, "dbg2       smute_sec:         %f\n", traceheader->smute_sec);
		fprintf(stderr, "dbg2       emute_sec:         %f\n", traceheader->emute_sec);
		fprintf(stderr, "dbg2       si_secs:           %f\n", traceheader->si_secs);
		fprintf(stderr, "dbg2       wbt_secs:          %f\n", traceheader->wbt_secs);
		fprintf(stderr, "dbg2       end_of_rp:         %d\n", traceheader->end_of_rp);
		fprintf(stderr, "dbg2       dummy1:            %f\n", traceheader->dummy1);
		fprintf(stderr, "dbg2       dummy2:            %f\n", traceheader->dummy2);
		fprintf(stderr, "dbg2       dummy3:            %f\n", traceheader->dummy3);
		fprintf(stderr, "dbg2       sensordepthtime:   %f\n", traceheader->sensordepthtime);
		fprintf(stderr, "dbg2       soundspeed:        %f\n", traceheader->soundspeed);
		fprintf(stderr, "dbg2       distance:          %f\n", traceheader->distance);
		fprintf(stderr, "dbg2       roll:              %f\n", traceheader->roll);
		fprintf(stderr, "dbg2       pitch:             %f\n", traceheader->pitch);
		fprintf(stderr, "dbg2       heading:           %f\n", traceheader->heading);
		for (int i = 0; i < traceheader->nsamps; i++)
			fprintf(stderr, "dbg2       trace[%d]:    %f\n", i, trace[i]);
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}
	else if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* 	function mb_segy_write_trace writes a trace header and the trace
    data to an open segy file. The trace data array is passed
    in as a pointer */
int mb_segy_write_trace(int verbose, void *mbsegyio_ptr, struct mb_segytraceheader_struct *traceheader, float *trace,
                        int *error) {
	/* get segyio pointer */
	struct mb_segyio_struct *mb_segyio_ptr = (struct mb_segyio_struct *)mbsegyio_ptr;
	struct mb_segyasciiheader_struct *asciiheader = &(mb_segyio_ptr->asciiheader);
	struct mb_segyfileheader_struct *fileheader = &(mb_segyio_ptr->fileheader);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       mbsegyio_ptr:      %p\n", (void *)mbsegyio_ptr);
		fprintf(stderr, "dbg2       traceheader:       %p\n", (void *)traceheader);
		fprintf(stderr, "dbg2       seq_num:           %d\n", traceheader->seq_num);
		fprintf(stderr, "dbg2       seq_reel:          %d\n", traceheader->seq_reel);
		fprintf(stderr, "dbg2       shot_num:          %d\n", traceheader->shot_num);
		fprintf(stderr, "dbg2       shot_tr:           %d\n", traceheader->shot_tr);
		fprintf(stderr, "dbg2       espn:              %d\n", traceheader->espn);
		fprintf(stderr, "dbg2       rp_num:            %d\n", traceheader->rp_num);
		fprintf(stderr, "dbg2       rp_tr:             %d\n", traceheader->rp_tr);
		fprintf(stderr, "dbg2       trc_id:            %d\n", traceheader->trc_id);
		fprintf(stderr, "dbg2       num_vstk:          %d\n", traceheader->num_vstk);
		fprintf(stderr, "dbg2       cdp_fold:          %d\n", traceheader->cdp_fold);
		fprintf(stderr, "dbg2       use:               %d\n", traceheader->use);
		fprintf(stderr, "dbg2       range:             %d\n", traceheader->range);
		fprintf(stderr, "dbg2       grp_elev:          %d\n", traceheader->grp_elev);
		fprintf(stderr, "dbg2       src_elev:          %d\n", traceheader->src_elev);
		fprintf(stderr, "dbg2       src_depth:         %d\n", traceheader->src_depth);
		fprintf(stderr, "dbg2       grp_datum:         %d\n", traceheader->grp_datum);
		fprintf(stderr, "dbg2       src_datum:         %d\n", traceheader->src_datum);
		fprintf(stderr, "dbg2       src_wbd:           %d\n", traceheader->src_wbd);
		fprintf(stderr, "dbg2       grp_wbd:           %d\n", traceheader->grp_wbd);
		fprintf(stderr, "dbg2       elev_scalar:       %d\n", traceheader->elev_scalar);
		fprintf(stderr, "dbg2       coord_scalar:      %d\n", traceheader->coord_scalar);
		fprintf(stderr, "dbg2       src_long:          %d\n", traceheader->src_long);
		fprintf(stderr, "dbg2       src_lat:           %d\n", traceheader->src_lat);
		fprintf(stderr, "dbg2       grp_long:          %d\n", traceheader->grp_long);
		fprintf(stderr, "dbg2       grp_lat:           %d\n", traceheader->grp_lat);
		fprintf(stderr, "dbg2       coord_units:       %d\n", traceheader->coord_units);
		fprintf(stderr, "dbg2       wvel:              %d\n", traceheader->wvel);
		fprintf(stderr, "dbg2       sbvel:             %d\n", traceheader->sbvel);
		fprintf(stderr, "dbg2       src_up_vel:        %d\n", traceheader->src_up_vel);
		fprintf(stderr, "dbg2       grp_up_vel:        %d\n", traceheader->grp_up_vel);
		fprintf(stderr, "dbg2       src_static:        %d\n", traceheader->src_static);
		fprintf(stderr, "dbg2       grp_static:        %d\n", traceheader->grp_static);
		fprintf(stderr, "dbg2       tot_static:        %d\n", traceheader->tot_static);
		fprintf(stderr, "dbg2       laga:              %d\n", traceheader->laga);
		fprintf(stderr, "dbg2       delay_mils:        %d\n", traceheader->delay_mils);
		fprintf(stderr, "dbg2       smute_mils:        %d\n", traceheader->smute_mils);
		fprintf(stderr, "dbg2       emute_mils:        %d\n", traceheader->emute_mils);
		fprintf(stderr, "dbg2       nsamps:            %d\n", traceheader->nsamps);
		fprintf(stderr, "dbg2       si_micros:         %d\n", traceheader->si_micros);
		for (int i = 0; i < 19; i++) {
			fprintf(stderr, "dbg2       other_1[%d]:       %d\n", i, traceheader->other_1[i]);
		}
		fprintf(stderr, "dbg2       year:              %d\n", traceheader->year);
		fprintf(stderr, "dbg2       day_of_yr:         %d\n", traceheader->day_of_yr);
		fprintf(stderr, "dbg2       hour:              %d\n", traceheader->hour);
		fprintf(stderr, "dbg2       min:               %d\n", traceheader->min);
		fprintf(stderr, "dbg2       sec:               %d\n", traceheader->sec);
		fprintf(stderr, "dbg2       mils:              %d\n", traceheader->mils);
		fprintf(stderr, "dbg2       tr_weight:         %d\n", traceheader->tr_weight);
		for (int i = 0; i < 5; i++) {
			fprintf(stderr, "dbg2       other_2[%d]:       %d\n", i, traceheader->other_2[i]);
		}
		fprintf(stderr, "dbg2       delay:             %f\n", traceheader->delay);
		fprintf(stderr, "dbg2       smute_sec:         %f\n", traceheader->smute_sec);
		fprintf(stderr, "dbg2       emute_sec:         %f\n", traceheader->emute_sec);
		fprintf(stderr, "dbg2       si_secs:           %f\n", traceheader->si_secs);
		fprintf(stderr, "dbg2       wbt_secs:          %f\n", traceheader->wbt_secs);
		fprintf(stderr, "dbg2       end_of_rp:         %d\n", traceheader->end_of_rp);
		fprintf(stderr, "dbg2       dummy1:            %f\n", traceheader->dummy1);
		fprintf(stderr, "dbg2       dummy2:            %f\n", traceheader->dummy2);
		fprintf(stderr, "dbg2       dummy3:            %f\n", traceheader->dummy3);
		fprintf(stderr, "dbg2       sensordepthtime:   %f\n", traceheader->sensordepthtime);
		fprintf(stderr, "dbg2       soundspeed:        %f\n", traceheader->soundspeed);
		fprintf(stderr, "dbg2       distance:          %f\n", traceheader->distance);
		fprintf(stderr, "dbg2       roll:              %f\n", traceheader->roll);
		fprintf(stderr, "dbg2       pitch:             %f\n", traceheader->pitch);
		fprintf(stderr, "dbg2       heading:           %f\n", traceheader->heading);
		for (int i = 0; i < traceheader->nsamps; i++)
			fprintf(stderr, "dbg2       trace[%d]:    %f\n", i, trace[i]);
	}

	int status = MB_SUCCESS;

	/* if asciiheader has not yet been written, write it */
	if (!mb_segyio_ptr->asciiheader_set) {
		if (fwrite(asciiheader, 1, MB_SEGY_ASCIIHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_ASCIIHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_WRITE_FAIL;
		}
		else
			mb_segyio_ptr->asciiheader_set = true;
	}

	char *buffer = NULL;
	int index;

	/* if fileheader has not yet been written, write it */
	if (!mb_segyio_ptr->fileheader_set) {
		/* make sure there is adequate memory in the buffer */
		if (mb_segyio_ptr->bufferalloc < MB_SEGY_FILEHEADER_LENGTH) {
			/* allocate buffer memory */
			status =
			    mb_reallocd(verbose, __FILE__, __LINE__, MB_SEGY_FILEHEADER_LENGTH, (void **)&(mb_segyio_ptr->buffer), error);
			if (status == MB_SUCCESS)
				mb_segyio_ptr->bufferalloc = MB_SEGY_FILEHEADER_LENGTH;
			else
				mb_segyio_ptr->bufferalloc = 0;
		}

		index = 0;
		buffer = mb_segyio_ptr->buffer;
		mb_put_binary_int(false, fileheader->jobid, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_int(false, fileheader->line, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_int(false, fileheader->reel, (void *)&(buffer[index]));
		index += 4;
		mb_put_binary_short(false, fileheader->channels, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->aux_channels, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sample_interval, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sample_interval_org, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->number_samples, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->number_samples_org, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->format, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->cdp_fold, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->trace_sort, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->vertical_sum, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_start, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_end, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_length, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_type, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_trace, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper_start, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper_end, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->sweep_taper, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->correlated, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->binary_gain, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->amplitude, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->units, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->impulse_polarity, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->vibrate_polarity, (void *)&(buffer[index]));
		index += 2;
		mb_put_binary_short(false, fileheader->domain, (void *)&(buffer[index]));
		index += 2;
		for (int i = 0; i < 338; i++) {
			buffer[index] = fileheader->extra[i];
			index++;
		}
		if (fwrite(buffer, 1, MB_SEGY_FILEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_FILEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_WRITE_FAIL;
		}
		else
			mb_segyio_ptr->fileheader_set = true;
	}

	/* make sure there is adequate memory in the buffer */
	if (mb_segyio_ptr->bufferalloc < MB_SEGY_TRACEHEADER_LENGTH) {
		/* allocate buffer memory */
		status = mb_reallocd(verbose, __FILE__, __LINE__, MB_SEGY_TRACEHEADER_LENGTH, (void **)&(mb_segyio_ptr->buffer), error);
		if (status == MB_SUCCESS)
			mb_segyio_ptr->bufferalloc = MB_SEGY_TRACEHEADER_LENGTH;
		else
			mb_segyio_ptr->bufferalloc = 0;
	}

	size_t bytes_per_sample;

	/* make sure there is adequate memory */
	if (status == MB_SUCCESS) {
		/* get bytes per sample */
		if (fileheader->format == 5 || fileheader->format == 6 || fileheader->format == 11 || fileheader->format == 2) {
			bytes_per_sample = 4;
		}
		else if (fileheader->format == 3) {
			bytes_per_sample = 2;
		}
		else if (fileheader->format == 8) {
			bytes_per_sample = 1;
		}
		else {
			bytes_per_sample = 4;
		}

		/* check buffer memory */
		if (mb_segyio_ptr->bufferalloc < bytes_per_sample * traceheader->nsamps) {
			/* allocate buffer memory */
			status = mb_reallocd(verbose, __FILE__, __LINE__, bytes_per_sample * traceheader->nsamps,
			                     (void **)&(mb_segyio_ptr->buffer), error);
			if (status == MB_SUCCESS)
				mb_segyio_ptr->bufferalloc = bytes_per_sample * traceheader->nsamps;
			else
				mb_segyio_ptr->bufferalloc = 0;
		}
	}

	/* insert trace header data */
	if (status == MB_SUCCESS) {
		index = 0;
		buffer = mb_segyio_ptr->buffer;
		mb_put_binary_int(false, traceheader->seq_num, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->seq_reel, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->shot_num, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->shot_tr, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->espn, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->rp_num, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->rp_tr, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_short(false, traceheader->trc_id, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->num_vstk, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->cdp_fold, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->use, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_int(false, traceheader->range, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->grp_elev, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->src_elev, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->src_depth, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->grp_datum, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->src_datum, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->src_wbd, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->grp_wbd, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_short(false, traceheader->elev_scalar, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->coord_scalar, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_int(false, traceheader->src_long, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->src_lat, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->grp_long, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->grp_lat, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_short(false, traceheader->coord_units, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->wvel, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->sbvel, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->src_up_vel, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->grp_up_vel, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->src_static, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->grp_static, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->tot_static, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->laga, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_int(false, traceheader->delay_mils, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_short(false, traceheader->smute_mils, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->emute_mils, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->nsamps, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->si_micros, (void *)&buffer[index]);
		index += 2;
		for (int i = 0; i < 19; i++) {
			mb_put_binary_short(false, traceheader->other_1[i], (void *)&buffer[index]);
			index += 2;
		}
		mb_put_binary_short(false, traceheader->year, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->day_of_yr, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->hour, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->min, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->sec, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->mils, (void *)&buffer[index]);
		index += 2;
		mb_put_binary_short(false, traceheader->tr_weight, (void *)&buffer[index]);
		index += 2;
		for (int i = 0; i < 5; i++) {
			mb_put_binary_short(false, traceheader->other_2[i], (void *)&buffer[index]);
			index += 2;
		}
		mb_put_binary_float(false, traceheader->delay, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->smute_sec, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->emute_sec, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->si_secs, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->wbt_secs, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_int(false, traceheader->end_of_rp, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->dummy1, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->dummy2, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->dummy3, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->sensordepthtime, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->soundspeed, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->distance, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->roll, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->pitch, (void *)&buffer[index]);
		index += 4;
		mb_put_binary_float(false, traceheader->heading, (void *)&buffer[index]);
		index += 4;

		/* write trace header */
		if (fwrite(buffer, 1, MB_SEGY_TRACEHEADER_LENGTH, mb_segyio_ptr->fp) != MB_SEGY_TRACEHEADER_LENGTH) {
			status = MB_FAILURE;
			*error = MB_ERROR_EOF;
		}
	}

	/* insert trace data */
	if (status == MB_SUCCESS) {
		index = 0;
		buffer = mb_segyio_ptr->buffer;
		for (int i = 0; i < traceheader->nsamps; i++) {
			if (fileheader->format == 5 || fileheader->format == 6) {
				mb_put_binary_float(false, trace[i], (void *)&buffer[index]);
				index += bytes_per_sample;
			}
			else if (fileheader->format == 11) {
				mb_put_binary_float(true, trace[i], (void *)&buffer[index]);
				index += bytes_per_sample;
			}
			else if (fileheader->format == 2) {
				int intval;
				intval = (int)trace[i];
				mb_put_binary_int(false, intval, (void *)&buffer[index]);
				index += bytes_per_sample;
			}
			else if (fileheader->format == 3) {
				short shortval = (short)trace[i];
				mb_put_binary_short(false, shortval, (void *)&buffer[index]);
				index += bytes_per_sample;
			}
			else if (fileheader->format == 8) {
				buffer[i] = (char)trace[i];
				index++;
			}
		}
	}

	/* write trace */
	if (status == MB_SUCCESS &&
	    fwrite(buffer, 1, bytes_per_sample * traceheader->nsamps, mb_segyio_ptr->fp) != bytes_per_sample * traceheader->nsamps) {
		status = MB_FAILURE;
		*error = MB_ERROR_WRITE_FAIL;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:         %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* 	function mb_segy_get_position returns the position of a trace: the
    source coordinates, or the receiver group coordinates if both source
    coordinates are zero, scaled by the coordinate scalar (a divisor if
    negative, 1 if zero). For coordinate units 2 (seconds of arc, also
    assumed for 0, which older MB-System files hold), 3 (decimal degrees)
    and 4 (degrees, minutes and seconds as +-DDDMMSS.ss) the coordinate type
    is MB_SEGY_COORDINATES_GEOGRAPHIC and x and y are longitude and latitude
    in decimal degrees; for units 1 (length, in the units of the file
    header) it is MB_SEGY_COORDINATES_PROJECTED and x and y are the
    projected coordinates; with all coordinates zero or other units it is
    MB_SEGY_COORDINATES_NONE and x and y are zero. */
int mb_segy_get_position(int verbose, const struct mb_segytraceheader_struct *traceheader, int *coordinate_type,
                         double *x, double *y, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       traceheader:      %p\n", (void *)traceheader);
		fprintf(stderr, "dbg2       coord_scalar:     %d\n", traceheader->coord_scalar);
		fprintf(stderr, "dbg2       coord_units:      %d\n", traceheader->coord_units);
		fprintf(stderr, "dbg2       src_long:         %d\n", traceheader->src_long);
		fprintf(stderr, "dbg2       src_lat:          %d\n", traceheader->src_lat);
		fprintf(stderr, "dbg2       grp_long:         %d\n", traceheader->grp_long);
		fprintf(stderr, "dbg2       grp_lat:          %d\n", traceheader->grp_lat);
	}

	double factor = 1.0;
	if (traceheader->coord_scalar < 0)
		factor = 1.0 / (-(double)traceheader->coord_scalar);
	else if (traceheader->coord_scalar > 0)
		factor = (double)traceheader->coord_scalar;

	double xvalue;
	double yvalue;
	bool zero = false;
	if (traceheader->src_long != 0 || traceheader->src_lat != 0) {
		xvalue = factor * (double)traceheader->src_long;
		yvalue = factor * (double)traceheader->src_lat;
	}
	else {
		xvalue = factor * (double)traceheader->grp_long;
		yvalue = factor * (double)traceheader->grp_lat;
		zero = traceheader->grp_long == 0 && traceheader->grp_lat == 0;
	}

	*coordinate_type = MB_SEGY_COORDINATES_NONE;
	*x = 0.0;
	*y = 0.0;
	if (zero) {
		/* no position */
	}
	else if (traceheader->coord_units == 0 || traceheader->coord_units == 2) {
		*coordinate_type = MB_SEGY_COORDINATES_GEOGRAPHIC;
		*x = xvalue / 3600.0;
		*y = yvalue / 3600.0;
	}
	else if (traceheader->coord_units == 3) {
		*coordinate_type = MB_SEGY_COORDINATES_GEOGRAPHIC;
		*x = xvalue;
		*y = yvalue;
	}
	else if (traceheader->coord_units == 4) {
		*coordinate_type = MB_SEGY_COORDINATES_GEOGRAPHIC;
		for (int i = 0; i < 2; i++) {
			const double dms = fabs(i == 0 ? xvalue : yvalue);
			const double degrees = floor(dms / 10000.0);
			const double minutes = floor((dms - 10000.0 * degrees) / 100.0);
			const double seconds = dms - 10000.0 * degrees - 100.0 * minutes;
			double value = degrees + minutes / 60.0 + seconds / 3600.0;
			if ((i == 0 ? xvalue : yvalue) < 0.0)
				value = -value;
			if (i == 0)
				*x = value;
			else
				*y = value;
		}
	}
	else if (traceheader->coord_units == 1) {
		*coordinate_type = MB_SEGY_COORDINATES_PROJECTED;
		*x = xvalue;
		*y = yvalue;
	}

	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       coordinate_type:  %d\n", *coordinate_type);
		fprintf(stderr, "dbg2       x:                %f\n", *x);
		fprintf(stderr, "dbg2       y:                %f\n", *y);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}

/*--------------------------------------------------------------------*/
/* Code for numerical Hilbert Transform taken from web pages of
    Per Stoltze:
        http://www.aue.auc.dk/~stoltze/tools/hilbert/hilbert.htm
    on 18 August 2004
   Usage: The input data are in delta and the call
        hilbert(n, delta, kappa)
    will return the Hilbert transform of delta in
    kappa. The values of n and delta are not modified.*/
void hilbert(int n, double delta[], double kappa[]) {
	for (int i1 = 0; i1 < n; i1++) {
		kappa[i1] = 0.;
		for (int i2 = 1; i2 < n; i2++) {
			const double d1 = (i1 + i2 < n) ? delta[i1 + i2] : 0.;
			const double d2 = (i1 - i2 >= 0) ? delta[i1 - i2] : 0.;
			const double d3 = (i1 + i2 + 1 < n) ? delta[i1 + i2 + 1] : 0.;
			const double d4 = (i1 - i2 - 1 >= 0) ? delta[i1 - i2 - 1] : 0.;

			kappa[i1] -= 0.5 * (d1 - d2) / i2 + 0.5 * (d3 - d4) / (i2 + 1);
		}
		kappa[i1] /= M_PI;
	}
}

/*--------------------------------------------------------------------*/
/* Code for numerical Hilbert Transform modified from web pages of
    Per Stoltze:
        http://www.aue.auc.dk/~stoltze/tools/hilbert/hilbert.htm
    on 18 August 2004
   Usage: The input data are in even elements of data
        (data[0], data[2], ...data[n-2])
    and the call
        hilbert2(n, data)
    will return the Hilbert transform of delta in
    the odd elements of data:
        (data[1], data[3], ...data[n-1])
    The values of n and even elements of data are not modified.*/
void hilbert2(int n, double data[]) {
	for (int i1 = 0; i1 < n; i1++) {
		data[2 * i1 + 1] = 0.;
		for (int i2 = 1; i2 < n; i2++) {
			const double d1 = (i1 + i2 < n) ? data[2 * (i1 + i2)] : 0.;
			const double d2 = (i1 - i2 >= 0) ? data[2 * (i1 - i2)] : 0.;
			const double d3 = (i1 + i2 + 1 < n) ? data[2 * (i1 + i2 + 1)] : 0.;
			const double d4 = (i1 - i2 - 1 >= 0) ? data[2 * (i1 - i2 - 1)] : 0.;

			data[2 * i1 + 1] -= 0.5 * (d1 - d2) / i2 + 0.5 * (d3 - d4) / (i2 + 1);
		}
		data[2 * i1 + 1] /= M_PI;
	}
}

/*--------------------------------------------------------------------*/
