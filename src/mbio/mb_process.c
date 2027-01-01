/*--------------------------------------------------------------------
 *    The MB-system:	mb_process.c	9/11/00
 *
 *    Copyright (c) 2000-2025 by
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
 * mb_process.c contains functions for reading and writing
 * mbprocess parameter files. The mb_process structure is defined
 * in mb_process.h. A description of mbprocess parameters and
 * parameter file keywords is found in mb_process.h
 *
 * Author:	D. W. Caress
 * Date:	September 11, 2000
 */

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_process.h"
#include "mb_status.h"

/*--------------------------------------------------------------------*/
int mb_pr_checkstatus(int verbose, char *file, int *prstatus, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:   %d\n", verbose);
		fprintf(stderr, "dbg2       file:      %s\n", file);
	}

	/* get started */
	*prstatus = MB_PR_FILE_NEEDS_PROCESSING;
	*error = MB_ERROR_NO_ERROR;

	/* get existence and get mod time for the input file */
	int ifilemodtime = 0;
	struct stat file_status;
	int fstat = stat(file, &file_status);
	if ((fstat = stat(file, &file_status)) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
		ifilemodtime = file_status.st_mtime;
	}
	else {
		*prstatus = MB_PR_FILE_NOT_EXIST;
	}

	/* check for existing parameter file */
	int pfilemodtime = 0;
	if (*prstatus == MB_PR_FILE_NEEDS_PROCESSING) {
		mb_path mbp_pfile;
		sprintf(mbp_pfile, "%s.par", file);
		if ((fstat = stat(mbp_pfile, &file_status)) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
			pfilemodtime = file_status.st_mtime;
		}
		else {
			*prstatus = MB_PR_NO_PARAMETER_FILE;
		}
	}

	/* if input and parameter files found check output and dependencies */
	if (*prstatus == MB_PR_FILE_NEEDS_PROCESSING) {
		/* read the parameter file */
		struct mb_process_struct process;
		mb_pr_readpar(verbose, file, false, &process, error);

		/* get mod time for the output file */
		int ofilemodtime = 0;
		if ((fstat = stat(process.mbp_ofile, &file_status)) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR)
			ofilemodtime = file_status.st_mtime;

		/* get mod time for the navigation file if needed */
		int navfilemodtime = 0;
		if (process.mbp_nav_mode != MBP_NAV_OFF && (fstat = stat(process.mbp_navfile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			navfilemodtime = file_status.st_mtime;

		/* get mod time for the navigation adjustment file if needed */
		int navadjfilemodtime = 0;
		if (process.mbp_navadj_mode != MBP_NAVADJ_OFF && (fstat = stat(process.mbp_navadjfile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			navadjfilemodtime = file_status.st_mtime;

		/* get mod time for the attitude file if needed */
		int attitudefilemodtime = 0;
		if (process.mbp_attitude_mode != MBP_ATTITUDE_OFF && (fstat = stat(process.mbp_attitudefile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			attitudefilemodtime = file_status.st_mtime;

		/* get mod time for the sensordepth file if needed */
		int sensordepthfilemodtime = 0;
		if (process.mbp_sensordepth_mode != MBP_SENSORDEPTH_OFF && (fstat = stat(process.mbp_sensordepthfile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			sensordepthfilemodtime = file_status.st_mtime;

		/* get mod time for the edit save file if needed */
		int esfmodtime = 0;
		if (process.mbp_edit_mode != MBP_EDIT_OFF && (fstat = stat(process.mbp_editfile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			esfmodtime = file_status.st_mtime;

		/* get mod time for the svp file if needed */
		int svpmodtime = 0;
		if (process.mbp_svp_mode != MBP_SVP_OFF && (fstat = stat(process.mbp_svpfile, &file_status)) == 0 &&
		    (file_status.st_mode & S_IFMT) != S_IFDIR)
			svpmodtime = file_status.st_mtime;

		/* now check if processed file is out of date */
		if (ofilemodtime > 0 && ofilemodtime >= ifilemodtime && ofilemodtime >= pfilemodtime && ofilemodtime >= navfilemodtime &&
		    ofilemodtime >= navadjfilemodtime && ofilemodtime >= attitudefilemodtime && ofilemodtime >= sensordepthfilemodtime &&
		    ofilemodtime >= esfmodtime && ofilemodtime >= svpmodtime) {
			*prstatus = MB_PR_FILE_UP_TO_DATE;
		}
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       prstatus:   %d\n", *prstatus);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Last folder separator of a path: '/', or on Windows also '\\'. */
static char *mb_pr_lastslash(const char *path) {
	char *lastslash = strrchr(path, '/');
#ifdef _WIN32
	char *lastbackslash = strrchr(path, '\\');
	if (lastbackslash != NULL && (lastslash == NULL || lastbackslash > lastslash))
		lastslash = lastbackslash;
#endif
	return lastslash;
}
/*--------------------------------------------------------------------*/
/* Copy the value of a "KEYWORD value" parameter line: everything after
 * the keyword and the blanks that follow it, without trailing blanks or
 * line ends, so that file paths containing blanks are read whole.
 * The value is left unchanged if the line holds no value. */
static void mb_pr_read_path(const char *buffer, char *value, size_t size) {
	const char *start = buffer;
	while (*start != '\0' && *start != ' ' && *start != '\t')
		start++;
	while (*start == ' ' || *start == '\t')
		start++;
	size_t len = strlen(start);
	while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t'
	                   || start[len - 1] == '\r' || start[len - 1] == '\n'))
		len--;
	if (len == 0 || value == NULL || size == 0)
		return;
	if (len > size - 1)
		len = size - 1;
	memmove(value, start, len);
	value[len] = '\0';
}
/*--------------------------------------------------------------------*/
int mb_pr_readpar(int verbose, char *file, int lookforfiles, struct mb_process_struct *process, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:      %d\n", verbose);
		fprintf(stderr, "dbg2       file:         %s\n", file);
		fprintf(stderr, "dbg2       lookforfiles: %d\n", lookforfiles);
		fprintf(stderr, "dbg2       process:      %p\n", (void *)process);
	}

	/* get expected process parameter file name */
	char parfile[MBP_FILENAMESIZE];
	strcpy(parfile, file);
	strcat(parfile, ".par");

	/* initialize process parameter structure */

	/* general parameters */
	process->mbp_ifile_specified = false;
	process->mbp_ifile[0] = '\0';
	process->mbp_ofile_specified = false;
	process->mbp_ofile[0] = '\0';
	process->mbp_format_specified = false;
	process->mbp_format = 0;

	/* navigation merging */
	process->mbp_nav_mode = MBP_NAV_OFF;
	process->mbp_navfile[0] = '\0';
	process->mbp_nav_format = 0;
	process->mbp_nav_heading = MBP_NAV_OFF;
	process->mbp_nav_speed = MBP_NAV_OFF;
	process->mbp_nav_draft = MBP_NAV_OFF;
	process->mbp_nav_attitude = MBP_NAV_OFF;
	process->mbp_nav_algorithm = MBP_NAV_LINEAR;
	process->mbp_nav_timeshift = 0.0;
	process->mbp_nav_shift = MBP_NAV_OFF;
	process->mbp_nav_offsetx = 0.0;
	process->mbp_nav_offsety = 0.0;
	process->mbp_nav_offsetz = 0.0;
	process->mbp_nav_shiftlon = 0.0;
	process->mbp_nav_shiftlat = 0.0;
	process->mbp_nav_shiftx = 0.0;
	process->mbp_nav_shifty = 0.0;

	/* adjusted navigation merging */
	process->mbp_navadj_mode = MBP_NAVADJ_OFF;
	process->mbp_navadjfile[0] = '\0';
	process->mbp_navadj_algorithm = MBP_NAV_LINEAR;

	/* attitude merging */
	process->mbp_attitude_mode = 0;
	process->mbp_attitudefile[0] = '\0';
	process->mbp_attitude_format = 1;

	/* sensordepth merging */
	process->mbp_sensordepth_mode = 0;
	process->mbp_sensordepthfile[0] = '\0';
	process->mbp_sensordepth_format = 1;

	/* data cutting */
	process->mbp_cut_num = 0;
	for (int i = 0; i < MBP_CUT_NUM_MAX; i++) {
		process->mbp_cut_kind[i] = MBP_CUT_DATA_BATH;
		process->mbp_cut_mode[i] = MBP_CUT_MODE_NONE;
		process->mbp_cut_min[i] = 0.0;
		process->mbp_cut_max[i] = 0.0;
	}

	/* bathymetry editing */
	process->mbp_edit_mode = MBP_EDIT_OFF;
	process->mbp_editfile[0] = '\0';

	/* bathymetry recalculation */
	process->mbp_bathrecalc_mode = MBP_BATHRECALC_OFF;
	process->mbp_svp_mode = MBP_SVP_OFF;
	process->mbp_svpfile[0] = '\0';
	process->mbp_ssv_mode = MBP_SSV_OFF;
	process->mbp_ssv = 0.0;
	process->mbp_tt_mode = MBP_TT_OFF;
	process->mbp_tt_mult = 1.0;
	process->mbp_angle_mode = MBP_ANGLES_SNELL;
	process->mbp_corrected = true;
	process->mbp_static_mode = MBP_STATIC_OFF;
	process->mbp_staticfile[0] = '\0';

	/* draft correction */
	process->mbp_draft_mode = MBP_DRAFT_OFF;
	process->mbp_draft = 0.0;
	process->mbp_draft_offset = 0.0;
	process->mbp_draft_mult = 1.0;

	/* heave correction */
	process->mbp_heave_mode = MBP_HEAVE_OFF;
	process->mbp_heave = 0.0;
	process->mbp_heave_mult = 1.0;

	/* lever correction */
	process->mbp_lever_mode = MBP_LEVER_OFF;
	process->mbp_vru_offsetx = 0.0;
	process->mbp_vru_offsety = 0.0;
	process->mbp_vru_offsetz = 0.0;
	process->mbp_sonar_offsetx = 0.0;
	process->mbp_sonar_offsety = 0.0;
	process->mbp_sonar_offsetz = 0.0;

	/* roll correction */
	process->mbp_rollbias_mode = MBP_ROLLBIAS_OFF;
	process->mbp_rollbias = 0.0;
	process->mbp_rollbias_port = 0.0;
	process->mbp_rollbias_stbd = 0.0;

	/* pitch correction */
	process->mbp_pitchbias_mode = MBP_PITCHBIAS_OFF;
	process->mbp_pitchbias = 0.0;

	/* heading correction */
	process->mbp_heading_mode = MBP_HEADING_OFF;
	process->mbp_headingbias = 0.0;

	/* tide correction */
	process->mbp_tide_mode = MBP_TIDE_OFF;
	process->mbp_tidefile[0] = '\0';
	process->mbp_tide_format = 1;

	/* amplitude correction */
	process->mbp_ampcorr_mode = MBP_AMPCORR_OFF;
	process->mbp_ampcorrfile[0] = '\0';
	process->mbp_ampcorr_type = MBP_AMPCORR_SUBTRACTION;
	process->mbp_ampcorr_symmetry = MBP_AMPCORR_SYMMETRIC, process->mbp_ampcorr_angle = 30.0;
	process->mbp_ampcorr_slope = MBP_AMPCORR_IGNORESLOPE;
	process->mbp_ampcorr_refmin = 0.0;
	process->mbp_ampcorr_refmax = 0.0;
	process->mbp_ampcorr_themefile[0] = '\0';

	/* sidescan correction */
	process->mbp_sscorr_mode = MBP_SSCORR_OFF;
	process->mbp_sscorrfile[0] = '\0';
	process->mbp_sscorr_type = MBP_SSCORR_SUBTRACTION;
	process->mbp_sscorr_symmetry = MBP_SSCORR_SYMMETRIC, process->mbp_sscorr_angle = 30.0;
	process->mbp_sscorr_slope = MBP_SSCORR_IGNORESLOPE;
	process->mbp_sscorr_refmin = 0.0;
	process->mbp_sscorr_refmax = 0.0;
	process->mbp_sscorr_themefile[0] = '\0';

	/* amplitude and sidescan correction */
	process->mbp_ampsscorr_topofile[0] = '\0';

	/* backscatter level reduction */
	process->mbp_bslevel_mode = MBP_BSLEVEL_OFF;
	process->mbp_bslevel_slope = MBP_AMPCORR_IGNORESLOPE;
	process->mbp_bslevel_beamwidth_along = 0.0;
	process->mbp_bslevel_beamwidth_across = 0.0;
	process->mbp_bslevel_lambert = MBP_BSLEVEL_OFF;
	process->mbp_bslevel_absorption = MBP_BSLEVEL_OFF;
	process->mbp_bslevel_absorptionfile[0] = '\0';

	/* backscatter beam pattern calibration */
	process->mbp_bspattern_mode = MBP_BSPATTERN_OFF;
	process->mbp_bspattern_file[0] = '\0';

	/* sidescan recalculation */
	process->mbp_ssrecalc_mode = MBP_SSRECALC_OFF;
	process->mbp_ssrecalc_pixelsize = 0.0;
	process->mbp_ssrecalc_swathwidth = 0.0;
	process->mbp_ssrecalc_interpolate = 0;

	/* metadata insertion */
	process->mbp_meta_vessel[0] = '\0';
	process->mbp_meta_institution[0] = '\0';
	process->mbp_meta_platform[0] = '\0';
	process->mbp_meta_sonar[0] = '\0';
	process->mbp_meta_sonarversion[0] = '\0';
	process->mbp_meta_cruiseid[0] = '\0';
	process->mbp_meta_cruisename[0] = '\0';
	process->mbp_meta_pi[0] = '\0';
	process->mbp_meta_piinstitution[0] = '\0';
	process->mbp_meta_client[0] = '\0';
	process->mbp_meta_svcorrected = MBP_CORRECTION_UNKNOWN;
	process->mbp_meta_tidecorrected = MBP_CORRECTION_UNKNOWN;
	process->mbp_meta_batheditmanual = MBP_CORRECTION_UNKNOWN;
	process->mbp_meta_batheditauto = MBP_CORRECTION_UNKNOWN;
	process->mbp_meta_rollbias = MBP_METANOVALUE + 1.;
	process->mbp_meta_pitchbias = MBP_METANOVALUE + 1.;
	process->mbp_meta_headingbias = MBP_METANOVALUE + 1.;
	process->mbp_meta_draft = MBP_METANOVALUE + 1.;

	/* processing kluges */
	process->mbp_kluge001 = false;
	process->mbp_kluge002 = false;
	process->mbp_kluge003 = false;
	process->mbp_kluge004 = false;
	process->mbp_kluge005 = false;
	process->mbp_kluge006 = false;
	process->mbp_kluge007 = false;
	process->mbp_kluge008 = false;
	process->mbp_kluge009 = false;
	process->mbp_kluge010 = false;

	char dummy[MBP_FILENAMESIZE];

	/* open and read parameter file */
	FILE *fp = fopen(parfile, "r");
	if (fp != NULL) {
		bool explicit = false;
		char buffer[MBP_FILENAMESIZE];
		// char *result;
		while (/* result = */ fgets(buffer, MBP_FILENAMESIZE, fp) == buffer) {
			if (buffer[0] != '#') {
				const int len = strlen(buffer);
				if (len > 0) {
					if (buffer[len - 1] == '\n')
						buffer[len - 1] = '\0';
					if (buffer[len - 2] == '\r')
						buffer[len - 2] = '\0';
				}

				/* general parameters */
				if (strncmp(buffer, "EXPLICIT", 8) == 0) {
					explicit = true;
				}
				else if (strncmp(buffer, "INFILE", 6) == 0 && !process->mbp_ifile_specified) {
					mb_pr_read_path(buffer, process->mbp_ifile, sizeof(process->mbp_ifile));
					process->mbp_ifile_specified = true;
				}
				else if (strncmp(buffer, "OUTFILE", 7) == 0 && !process->mbp_ofile_specified) {
					mb_pr_read_path(buffer, process->mbp_ofile, sizeof(process->mbp_ofile));
					process->mbp_ofile_specified = true;
				}
				else if (strncmp(buffer, "FORMAT", 6) == 0 && !process->mbp_format_specified) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_format);
					process->mbp_format_specified = true;
				}

				/* navigation merging */
				else if (strncmp(buffer, "NAVMODE", 7) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_mode);
				}
				else if (strncmp(buffer, "NAVFILE", 7) == 0) {
					mb_pr_read_path(buffer, process->mbp_navfile, sizeof(process->mbp_navfile));
					if (!explicit) {
						process->mbp_nav_mode = MBP_NAV_ON;
						process->mbp_nav_heading = MBP_NAV_ON;
						process->mbp_nav_speed = MBP_NAV_ON;
						process->mbp_nav_draft = MBP_NAV_ON;
						process->mbp_nav_attitude = MBP_NAV_ON;
					}
				}
				else if (strncmp(buffer, "NAVFORMAT", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_format);
				}
				else if (strncmp(buffer, "NAVHEADING", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_heading);
				}
				else if (strncmp(buffer, "NAVSPEED", 8) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_speed);
				}
				else if (strncmp(buffer, "NAVDRAFT", 8) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_draft);
				}
				else if (strncmp(buffer, "NAVATTITUDE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_attitude);
				}
				else if (strncmp(buffer, "NAVINTERP", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_algorithm);
				}
				else if (strncmp(buffer, "NAVTIMESHIFT", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_timeshift);
				}

				/* navigation offsets and shifts */
				else if (strncmp(buffer, "NAVOFFSETX", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_offsetx);
				}
				else if (strncmp(buffer, "NAVOFFSETY", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_offsety);
				}
				else if (strncmp(buffer, "NAVOFFSETZ", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_offsetz);
				}
				else if (strncmp(buffer, "NAVSHIFTLON", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_shiftlon);
				}
				else if (strncmp(buffer, "NAVSHIFTLAT", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_shiftlat);
				}
				else if (strncmp(buffer, "NAVSHIFTX", 9) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_shiftx);
				}
				else if (strncmp(buffer, "NAVSHIFTY", 9) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_nav_shifty);
				}
				else if (strncmp(buffer, "NAVSHIFT", 8) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_nav_shift);
				}

				/* adjusted navigation merging */
				else if (strncmp(buffer, "NAVADJMODE", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_navadj_mode);
				}
				else if (strncmp(buffer, "NAVADJFILE", 10) == 0) {
					mb_pr_read_path(buffer, process->mbp_navadjfile, sizeof(process->mbp_navadjfile));
					if (!explicit) {
						process->mbp_navadj_mode = MBP_NAVADJ_LLZ;
					}
				}
				else if (strncmp(buffer, "NAVADJINTERP", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_navadj_algorithm);
				}

				/* attitude merging */
				else if (strncmp(buffer, "ATTITUDEMODE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_attitude_mode);
				}
				else if (strncmp(buffer, "ATTITUDEFILE", 12) == 0) {
					mb_pr_read_path(buffer, process->mbp_attitudefile, sizeof(process->mbp_attitudefile));
					if (!explicit) {
						process->mbp_attitude_mode = MBP_ATTITUDE_ON;
					}
				}
				else if (strncmp(buffer, "ATTITUDEFORMAT", 14) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_attitude_format);
				}

				/* sensordepth merging */
				else if (strncmp(buffer, "sensordepthMODE", 15) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sensordepth_mode);
				}
				else if (strncmp(buffer, "sensordepthFILE", 15) == 0) {
					mb_pr_read_path(buffer, process->mbp_sensordepthfile, sizeof(process->mbp_sensordepthfile));
					if (!explicit) {
						process->mbp_sensordepth_mode = MBP_SENSORDEPTH_ON;
					}
				}
				else if (strncmp(buffer, "sensordepthFORMAT", 17) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sensordepth_format);
				}

				/* data cutting */
				else if (strncmp(buffer, "DATACUTCLEAR", 12) == 0) {
					process->mbp_cut_num = 0;
				}
				else if (strncmp(buffer, "DATACUT", 7) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %d %d %lf %lf", dummy, &process->mbp_cut_kind[process->mbp_cut_num],
							&process->mbp_cut_mode[process->mbp_cut_num],
							&process->mbp_cut_min[process->mbp_cut_num],
							&process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "BATHCUTNUMBER", 13) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_BATH;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_NUMBER;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "BATHCUTDISTANCE", 15) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_BATH;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_DISTANCE;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "BATHCUTSPEED", 12) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_BATH;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_SPEED;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "AMPCUTNUMBER", 12) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_AMP;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_NUMBER;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "AMPCUTDISTANCE", 14) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_AMP;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_DISTANCE;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "AMPCUTSPEED", 11) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_AMP;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_SPEED;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "SSCUTNUMBER", 11) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_SS;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_NUMBER;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "SSCUTDISTANCE", 13) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_SS;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_DISTANCE;
						process->mbp_cut_num++;
					}
				}
				else if (strncmp(buffer, "SSCUTSPEED", 10) == 0) {
					if (process->mbp_cut_num < MBP_CUT_NUM_MAX) {
						sscanf(buffer, "%s %lf %lf", dummy, &process->mbp_cut_min[process->mbp_cut_num],
						       &process->mbp_cut_max[process->mbp_cut_num]);
						process->mbp_cut_kind[process->mbp_cut_num] = MBP_CUT_DATA_SS;
						process->mbp_cut_mode[process->mbp_cut_num] = MBP_CUT_MODE_SPEED;
						process->mbp_cut_num++;
					}
				}

				/* bathymetry editing */
				else if (strncmp(buffer, "EDITSAVEMODE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_edit_mode);
				}
				else if (strncmp(buffer, "EDITSAVEFILE", 12) == 0) {
					mb_pr_read_path(buffer, process->mbp_editfile, sizeof(process->mbp_editfile));
					if (!explicit) {
						process->mbp_edit_mode = MBP_EDIT_ON;
					}
				}

				/* bathymetry recalculation */
				else if (strncmp(buffer, "RAYTRACE", 8) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_svp_mode);
				}
				else if (strncmp(buffer, "SVPMODE", 7) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_svp_mode);
				}
				else if (strncmp(buffer, "SVPFILE", 7) == 0) {
					mb_pr_read_path(buffer, process->mbp_svpfile, sizeof(process->mbp_svpfile));
					if (!explicit) {
						process->mbp_svp_mode = MBP_SVP_ON;
					}
				}
				else if (strncmp(buffer, "SVP", 3) == 0) {
					mb_pr_read_path(buffer, process->mbp_svpfile, sizeof(process->mbp_svpfile));
					if (!explicit) {
						process->mbp_svp_mode = MBP_SVP_ON;
					}
				}
				else if (strncmp(buffer, "SSVMODE", 7) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ssv_mode);
				}
				else if (strncmp(buffer, "SSV", 3) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_ssv);
				}
				else if (strncmp(buffer, "TTMODE", 6) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_tt_mode);
				}
				else if (strncmp(buffer, "TTMULTIPLY", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_tt_mult);
				}
				else if (strncmp(buffer, "ANGLEMODE", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_angle_mode);
				}
				else if (strncmp(buffer, "CORRECTED", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_corrected);
				}
				else if (strncmp(buffer, "SOUNDSPEEDREF", 13) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_corrected);
				}

				/* static beam bathymetry correction */
				else if (strncmp(buffer, "STATICMODE", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_static_mode);
				}
				else if (strncmp(buffer, "STATICFILE", 10) == 0) {
					mb_pr_read_path(buffer, process->mbp_staticfile, sizeof(process->mbp_staticfile));
					if (!explicit) {
						process->mbp_static_mode = MBP_SVP_ON;
					}
				}

				/* draft correction */
				else if (strncmp(buffer, "DRAFTMODE", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_draft_mode);
				}
				else if (strncmp(buffer, "DRAFTOFFSET", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_draft_offset);
				}
				else if (strncmp(buffer, "DRAFTMULTIPLY", 13) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_draft_mult);
				}
				else if (strncmp(buffer, "DRAFT", 5) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_draft);
				}

				/* heave correction */
				else if (strncmp(buffer, "HEAVEMODE", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_heave_mode);
				}
				else if (strncmp(buffer, "HEAVEOFFSET", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_heave);
				}
				else if (strncmp(buffer, "HEAVEMULTIPLY", 13) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_heave_mult);
				}

				/* lever correction */
				else if (strncmp(buffer, "LEVERMODE", 9) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_lever_mode);
				}
				else if (strncmp(buffer, "VRUOFFSETX", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_vru_offsetx);
				}
				else if (strncmp(buffer, "VRUOFFSETY", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_vru_offsety);
				}
				else if (strncmp(buffer, "VRUOFFSETZ", 10) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_vru_offsetz);
				}
				else if (strncmp(buffer, "SONAROFFSETX", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_sonar_offsetx);
				}
				else if (strncmp(buffer, "SONAROFFSETY", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_sonar_offsety);
				}
				else if (strncmp(buffer, "SONAROFFSETZ", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_sonar_offsetz);
				}

				/* roll correction */
				else if (strncmp(buffer, "ROLLBIASMODE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_rollbias_mode);
				}
				else if (strncmp(buffer, "ROLLBIASPORT", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_rollbias_port);
				}
				else if (strncmp(buffer, "ROLLBIASSTBD", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_rollbias_stbd);
				}
				else if (strncmp(buffer, "ROLLBIAS", 8) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_rollbias);
				}

				/* pitch correction */
				else if (strncmp(buffer, "PITCHBIASMODE", 13) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_pitchbias_mode);
				}
				else if (strncmp(buffer, "PITCHBIAS", 9) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_pitchbias);
				}

				/* heading correction */
				else if (strncmp(buffer, "HEADINGMODE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_heading_mode);
				}
				else if (strncmp(buffer, "HEADINGOFFSET", 13) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_headingbias);
				}

				/* tide correction */
				else if (strncmp(buffer, "TIDEMODE", 8) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_tide_mode);
				}
				else if (strncmp(buffer, "TIDEFILE", 8) == 0) {
					mb_pr_read_path(buffer, process->mbp_tidefile, sizeof(process->mbp_tidefile));
					if (!explicit) {
						process->mbp_tide_mode = MBP_TIDE_ON;
					}
				}
				else if (strncmp(buffer, "TIDEFORMAT", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_tide_format);
				}

				/* amplitude correction */
				else if (strncmp(buffer, "AMPCORRMODE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ampcorr_mode);
				}
				else if (strncmp(buffer, "AMPCORRFILE", 11) == 0) {
					mb_pr_read_path(buffer, process->mbp_ampcorrfile, sizeof(process->mbp_ampcorrfile));
					if (!explicit) {
						process->mbp_ampcorr_mode = MBP_AMPCORR_ON;
					}
				}
				else if (strncmp(buffer, "AMPCORRTYPE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ampcorr_type);
				}
				else if (strncmp(buffer, "AMPCORRSYMMETRY", 15) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ampcorr_symmetry);
				}
				else if (strncmp(buffer, "AMPCORRANGLE", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_ampcorr_angle);
				}
				else if (strncmp(buffer, "AMPCORRSLOPE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ampcorr_slope);
				}
				else if (strncmp(buffer, "AMPCORRREFERENCE", 16) == 0) {
					sscanf(buffer, "%s %lf/%lf", dummy, &process->mbp_ampcorr_refmin, &process->mbp_ampcorr_refmax);
				}
				else if (strncmp(buffer, "AMPCORRTHEMEFILE", 16) == 0) {
					sscanf(buffer, "%1023s %1023s", dummy, process->mbp_ampcorr_themefile);
				}

				/* sidescan correction */
				else if (strncmp(buffer, "SSCORRMODE", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sscorr_mode);
				}
				else if (strncmp(buffer, "SSCORRFILE", 10) == 0) {
					mb_pr_read_path(buffer, process->mbp_sscorrfile, sizeof(process->mbp_sscorrfile));
					if (!explicit) {
						process->mbp_sscorr_mode = MBP_SSCORR_ON;
					}
				}
				else if (strncmp(buffer, "SSCORRTYPE", 10) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sscorr_type);
				}
				else if (strncmp(buffer, "SSCORRSYMMETRY", 14) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sscorr_symmetry);
				}
				else if (strncmp(buffer, "SSCORRANGLE", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_sscorr_angle);
				}
				else if (strncmp(buffer, "SSCORRSLOPE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_sscorr_slope);
				}
				else if (strncmp(buffer, "SSCORRREFERENCE", 15) == 0) {
					sscanf(buffer, "%s %lf/%lf", dummy, &process->mbp_sscorr_refmin, &process->mbp_sscorr_refmax);
				}
				else if (strncmp(buffer, "SSCORRTHEMEFILE", 15) == 0) {
					sscanf(buffer, "%1023s %1023s", dummy, process->mbp_sscorr_themefile);
				}

				/* amplitude/sidescan topography correction */
				else if (strncmp(buffer, "AMPSSCORRTOPOFILE", 17) == 0) {
					mb_pr_read_path(buffer, process->mbp_ampsscorr_topofile, sizeof(process->mbp_ampsscorr_topofile));
				}

				/* backscatter level reduction */
				else if (strncmp(buffer, "BSLEVELMODE", 11) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_bslevel_mode);
				}
				else if (strncmp(buffer, "BSLEVELSLOPE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_bslevel_slope);
				}
				else if (strncmp(buffer, "BSLEVELLAMBERT", 14) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_bslevel_lambert);
				}
				/* BSLEVELABSORPTIONFILE before BSLEVELABSORPTION, which is its prefix */
				else if (strncmp(buffer, "BSLEVELABSORPTIONFILE", 21) == 0) {
					mb_pr_read_path(buffer, process->mbp_bslevel_absorptionfile, sizeof(process->mbp_bslevel_absorptionfile));
				}
				else if (strncmp(buffer, "BSLEVELABSORPTION", 17) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_bslevel_absorption);
				}
				else if (strncmp(buffer, "BSPATTERNMODE", 13) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_bspattern_mode);
				}
				else if (strncmp(buffer, "BSPATTERNFILE", 13) == 0) {
					mb_pr_read_path(buffer, process->mbp_bspattern_file, sizeof(process->mbp_bspattern_file));
				}
				else if (strncmp(buffer, "BSLEVELBEAMWIDTH", 16) == 0) {
					sscanf(buffer, "%s %lf/%lf", dummy, &process->mbp_bslevel_beamwidth_along,
					       &process->mbp_bslevel_beamwidth_across);
				}

				/* sidescan recalculation */
				else if (strncmp(buffer, "SSRECALCMODE", 12) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ssrecalc_mode);
				}
				else if (strncmp(buffer, "SSPIXELSIZE", 11) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_ssrecalc_pixelsize);
				}
				else if (strncmp(buffer, "SSSWATHWIDTH", 12) == 0) {
					sscanf(buffer, "%s %lf", dummy, &process->mbp_ssrecalc_swathwidth);
				}
				else if (strncmp(buffer, "SSINTERPOLATE", 13) == 0) {
					sscanf(buffer, "%s %d", dummy, &process->mbp_ssrecalc_interpolate);
				}

				/* metadata strings */
				else if (strncmp(buffer, "METAVESSEL", 10) == 0) {
					strncpy(process->mbp_meta_vessel, &buffer[11], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METAINSTITUTION", 15) == 0) {
					strncpy(process->mbp_meta_institution, &buffer[16], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METAPLATFORM", 12) == 0) {
					strncpy(process->mbp_meta_platform, &buffer[13], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METASONARVERSION", 16) == 0) {
					strncpy(process->mbp_meta_sonarversion, &buffer[17], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METASONAR", 9) == 0) {
					strncpy(process->mbp_meta_sonar, &buffer[10], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METACRUISEID", 12) == 0) {
					strncpy(process->mbp_meta_cruiseid, &buffer[13], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METACRUISENAME", 14) == 0) {
					strncpy(process->mbp_meta_cruisename, &buffer[15], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METAPIINSTITUTION", 17) == 0) {
					strncpy(process->mbp_meta_piinstitution, &buffer[18], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METACLIENT", 10) == 0) {
					strncpy(process->mbp_meta_client, &buffer[11], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METASVCORRECTED", 15) == 0) {
					sscanf(buffer, "METASVCORRECTED %d", &process->mbp_meta_svcorrected);
				}
				else if (strncmp(buffer, "METATIDECORRECTED", 17) == 0) {
					sscanf(buffer, "METATIDECORRECTED %d", &process->mbp_meta_tidecorrected);
				}
				else if (strncmp(buffer, "METABATHEDITMANUAL", 18) == 0) {
					sscanf(buffer, "METABATHEDITMANUAL %d", &process->mbp_meta_batheditmanual);
				}
				else if (strncmp(buffer, "METABATHEDITAUTO", 16) == 0) {
					sscanf(buffer, "METABATHEDITAUTO %d", &process->mbp_meta_batheditauto);
				}
				else if (strncmp(buffer, "METAROLLBIAS", 12) == 0) {
					sscanf(buffer, "METAROLLBIAS %lf", &process->mbp_meta_rollbias);
				}
				else if (strncmp(buffer, "METAPITCHBIAS", 13) == 0) {
					sscanf(buffer, "METAPITCHBIAS %lf", &process->mbp_meta_pitchbias);
				}
				else if (strncmp(buffer, "METAPI", 6) == 0) {
					strncpy(process->mbp_meta_pi, &buffer[7], MBP_FILENAMESIZE);
				}
				else if (strncmp(buffer, "METAHEADINGBIAS", 15) == 0) {
					sscanf(buffer, "METAHEADINGBIAS %lf", &process->mbp_meta_headingbias);
				}
				else if (strncmp(buffer, "METADRAFT", 9) == 0) {
					sscanf(buffer, "METADRAFT %lf", &process->mbp_meta_draft);
				}

				/* processing kluges */
				else if (strncmp(buffer, "KLUGE001", 8) == 0) {
					process->mbp_kluge001 = true;
				}
				else if (strncmp(buffer, "KLUGE002", 8) == 0) {
					process->mbp_kluge002 = true;
				}
				else if (strncmp(buffer, "KLUGE003", 8) == 0) {
					process->mbp_kluge003 = true;
				}
				else if (strncmp(buffer, "KLUGE004", 8) == 0) {
					process->mbp_kluge004 = true;
				}
				else if (strncmp(buffer, "KLUGE005", 8) == 0) {
					process->mbp_kluge005 = true;
				}
				else if (strncmp(buffer, "KLUGE006", 8) == 0) {
					process->mbp_kluge006 = true;
				}
				else if (strncmp(buffer, "KLUGE007", 8) == 0) {
					process->mbp_kluge007 = true;
				}
				else if (strncmp(buffer, "KLUGE008", 8) == 0) {
					process->mbp_kluge008 = true;
				}
				else if (strncmp(buffer, "KLUGE009", 8) == 0) {
					process->mbp_kluge009 = true;
				}
				else if (strncmp(buffer, "KLUGE010", 8) == 0) {
					process->mbp_kluge010 = true;
				}
			}
		}

		fclose(fp);
	}

	/* Now make input file global if local */
	process->mbp_ifile_specified = true;
	if (file[0] != '/' && file[1] != ':') {
    char *getcwd_result = getcwd(process->mbp_ifile, MB_PATH_MAXLINE);
    assert(strlen(process->mbp_ifile) > 0);
    assert(getcwd_result != NULL);
		strcat(process->mbp_ifile, "/");
		strcat(process->mbp_ifile, file);
	} else {
		strcpy(process->mbp_ifile, file);
	}
	mb_get_shortest_path(verbose, process->mbp_ifile, error);
  	assert(strlen(process->mbp_ifile) < MB_PATH_MAXLINE - 8);

	/* figure out data format or output filename if required */
	if (!process->mbp_format_specified || !process->mbp_ofile_specified) {
		mb_pr_default_output(verbose, process, error);
	}

	/* Make output file global if local */
	if (process->mbp_ofile[0] != '/' && process->mbp_ofile[1] != ':') {
		char *lastslash = mb_pr_lastslash(process->mbp_ifile);
		if (lastslash != NULL) {
			strcpy(dummy, process->mbp_ofile);
			strcpy(process->mbp_ofile, process->mbp_ifile);
			process->mbp_ofile[strlen(process->mbp_ifile) - strlen(lastslash)] = '\0';
			strcat(process->mbp_ofile, "/");
			strcat(process->mbp_ofile, dummy);
		}
	}

	/* look for nav and other bath edit files if not specified */
	if (lookforfiles == 1 || lookforfiles == 2) {
		/* look for navadj file */
		if (process->mbp_navadj_mode == MBP_NAVADJ_OFF) {
			for (int i = 9; i >= 0 && process->mbp_navadj_mode == MBP_NAVADJ_OFF; i--) {
				sprintf(process->mbp_navadjfile, "%s.na%d", process->mbp_ifile, i);
				struct stat statbuf;
				if (stat(process->mbp_navadjfile, &statbuf) == 0) {
					process->mbp_navadj_mode = MBP_NAVADJ_LLZ;
				}
			}
			if (process->mbp_navadj_mode == MBP_NAVADJ_OFF) {
				process->mbp_navadjfile[0] = '\0';
			}
		}

		/* look for nav file */
		if (process->mbp_nav_mode == MBP_NAV_OFF) {
			strcpy(process->mbp_navfile, process->mbp_ifile);
			strcat(process->mbp_navfile, ".nve");
			struct stat statbuf;
			if (stat(process->mbp_navfile, &statbuf) == 0) {
				process->mbp_nav_mode = MBP_NAV_ON;
				process->mbp_nav_format = 9;
			}
			else {
				process->mbp_navfile[0] = '\0';
			}
		}

		/* look for edit file */
		if (process->mbp_edit_mode == MBP_EDIT_OFF) {
			strcpy(process->mbp_editfile, process->mbp_ifile);
			strcat(process->mbp_editfile, ".esf");
			struct stat statbuf;
			if (stat(process->mbp_editfile, &statbuf) == 0) {
				process->mbp_edit_mode = MBP_EDIT_ON;
			} else {
				strcpy(process->mbp_editfile, process->mbp_ifile);
				strcat(process->mbp_editfile, ".mbesf");
				if (stat(process->mbp_editfile, &statbuf) == 0) {
					process->mbp_edit_mode = MBP_EDIT_ON;
				} else {
					process->mbp_editfile[0] = '\0';
				}
			}
		}
	}

	/* look for svp files if not specified */
	if (lookforfiles == 2) {
		/* look for svp file */
		if (process->mbp_svp_mode == MBP_SVP_OFF) {
			strcpy(process->mbp_svpfile, process->mbp_ifile);
			strcat(process->mbp_svpfile, ".svp");
			struct stat statbuf;
			if (stat(process->mbp_svpfile, &statbuf) == 0) {
				process->mbp_svp_mode = MBP_SVP_ON;
			} else {
				strcpy(process->mbp_svpfile, process->mbp_ifile);
				strcat(process->mbp_svpfile, "_001.svp");
				if (stat(process->mbp_svpfile, &statbuf) == 0) {
					process->mbp_svp_mode = MBP_SVP_ON;
				} else {
					process->mbp_svpfile[0] = '\0';
				}
			}
		}
	}

	/* reset all output files to local path if possible */
	if (lookforfiles > 2) {
		/* reset output file */
		process->mbp_ofile_specified = false;
		mb_pr_default_output(verbose, process, error);

		/* reset navadj file */
		char *lastslash;
		if ((lastslash = mb_pr_lastslash(process->mbp_navadjfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_navadjfile, dummy);
		}

		/* reset nav file */
		if ((lastslash = mb_pr_lastslash(process->mbp_navfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_navfile, dummy);
		}

		/* reset edit file */
		if ((lastslash = mb_pr_lastslash(process->mbp_editfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_editfile, dummy);
		}

		/* reset static file */
		if ((lastslash = mb_pr_lastslash(process->mbp_staticfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_staticfile, dummy);
		}

		/* reset attitude file */
		if ((lastslash = mb_pr_lastslash(process->mbp_attitudefile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_attitudefile, dummy);
		}

		/* reset sensordepth file */
		if ((lastslash = mb_pr_lastslash(process->mbp_sensordepthfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_sensordepthfile, dummy);
		}

		/* reset tide file */
		if ((lastslash = mb_pr_lastslash(process->mbp_tidefile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_tidefile, dummy);
		}

		/* reset ampcorr file */
		if ((lastslash = mb_pr_lastslash(process->mbp_ampcorrfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_ampcorrfile, dummy);
		}

		/* reset sscorr file */
		if ((lastslash = mb_pr_lastslash(process->mbp_sscorrfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_sscorrfile, dummy);
		}

		/* reset mbp_ampsscorr_topo file */
		if ((lastslash = mb_pr_lastslash(process->mbp_ampsscorr_topofile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_ampsscorr_topofile, dummy);
		}

		/* reset theme correction files */
		if ((lastslash = mb_pr_lastslash(process->mbp_ampcorr_themefile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_ampcorr_themefile, dummy);
		}
		if ((lastslash = mb_pr_lastslash(process->mbp_sscorr_themefile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_sscorr_themefile, dummy);
		}

		/* reset bspattern file */
		if ((lastslash = mb_pr_lastslash(process->mbp_bspattern_file)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_bspattern_file, dummy);
		}

		/* reset CTD cast file */
		if ((lastslash = mb_pr_lastslash(process->mbp_bslevel_absorptionfile)) != NULL && strlen(lastslash) > 1) {
			strcpy(dummy, &(lastslash[1]));
			strcpy(process->mbp_bslevel_absorptionfile, dummy);
		}
	}

	/* Now make filenames global if local */
	char *lastslash = mb_pr_lastslash(process->mbp_ifile);
	const int len = lastslash - process->mbp_ifile + 1;

	/* reset navadj file */
	if (len > 1 && strlen(process->mbp_navadjfile) > 1 && process->mbp_navadjfile[0] != '/' &&
	    process->mbp_navadjfile[1] != ':') {
		strcpy(dummy, process->mbp_navadjfile);
		strncpy(process->mbp_navadjfile, process->mbp_ifile, len);
		process->mbp_navadjfile[len] = '\0';
		strcat(process->mbp_navadjfile, dummy);
	}

	/* reset nav file */
	if (len > 1 && strlen(process->mbp_navfile) > 1 && process->mbp_navfile[0] != '/' && process->mbp_navfile[1] != ':') {
		strcpy(dummy, process->mbp_navfile);
		strncpy(process->mbp_navfile, process->mbp_ifile, len);
		process->mbp_navfile[len] = '\0';
		strcat(process->mbp_navfile, dummy);
	}

	/* reset attitude file */
	if (len > 1 && strlen(process->mbp_attitudefile) > 1 && process->mbp_attitudefile[0] != '/' &&
	    process->mbp_attitudefile[1] != ':') {
		strcpy(dummy, process->mbp_attitudefile);
		strncpy(process->mbp_attitudefile, process->mbp_ifile, len);
		process->mbp_attitudefile[len] = '\0';
		strcat(process->mbp_attitudefile, dummy);
	}

	/* reset sensordepth file */
	if (len > 1 && strlen(process->mbp_sensordepthfile) > 1 && process->mbp_sensordepthfile[0] != '/' &&
	    process->mbp_sensordepthfile[1] != ':') {
		strcpy(dummy, process->mbp_sensordepthfile);
		strncpy(process->mbp_sensordepthfile, process->mbp_ifile, len);
		process->mbp_sensordepthfile[len] = '\0';
		strcat(process->mbp_sensordepthfile, dummy);
	}

	/* reset svp file */
	if (len > 1 && strlen(process->mbp_svpfile) > 1 && process->mbp_svpfile[0] != '/' && process->mbp_svpfile[1] != ':') {
		strcpy(dummy, process->mbp_svpfile);
		strncpy(process->mbp_svpfile, process->mbp_ifile, len);
		process->mbp_svpfile[len] = '\0';
		strcat(process->mbp_svpfile, dummy);
	}

	/* reset edit file */
	if (len > 1 && strlen(process->mbp_editfile) > 1 && process->mbp_editfile[0] != '/' && process->mbp_editfile[1] != ':') {
		strcpy(dummy, process->mbp_editfile);
		strncpy(process->mbp_editfile, process->mbp_ifile, len);
		process->mbp_editfile[len] = '\0';
		strcat(process->mbp_editfile, dummy);
	}

	/* reset static file */
	if (len > 1 && strlen(process->mbp_staticfile) > 1 && process->mbp_staticfile[0] != '/' &&
	    process->mbp_staticfile[1] != ':') {
		strcpy(dummy, process->mbp_staticfile);
		strncpy(process->mbp_staticfile, process->mbp_ifile, len);
		process->mbp_staticfile[len] = '\0';
		strcat(process->mbp_staticfile, dummy);
	}

	/* reset tide file */
	if (len > 1 && strlen(process->mbp_tidefile) > 1 && process->mbp_tidefile[0] != '/' && process->mbp_tidefile[1] != ':') {
		strcpy(dummy, process->mbp_tidefile);
		strncpy(process->mbp_tidefile, process->mbp_ifile, len);
		process->mbp_tidefile[len] = '\0';
		strcat(process->mbp_tidefile, dummy);
	}

	/* reset amplitude correction file */
	if (len > 1 && strlen(process->mbp_ampcorrfile) > 1 && process->mbp_ampcorrfile[0] != '/' &&
	    process->mbp_ampcorrfile[1] != ':') {
		strcpy(dummy, process->mbp_ampcorrfile);
		strncpy(process->mbp_ampcorrfile, process->mbp_ifile, len);
		process->mbp_ampcorrfile[len] = '\0';
		strcat(process->mbp_ampcorrfile, dummy);
	}

	/* reset sidescan correction file */
	if (len > 1 && strlen(process->mbp_sscorrfile) > 1 && process->mbp_sscorrfile[0] != '/' &&
	    process->mbp_sscorrfile[1] != ':') {
		strcpy(dummy, process->mbp_sscorrfile);
		strncpy(process->mbp_sscorrfile, process->mbp_ifile, len);
		process->mbp_sscorrfile[len] = '\0';
		strcat(process->mbp_sscorrfile, dummy);
	}

	/* reset theme correction files */
	if (len > 1 && strlen(process->mbp_ampcorr_themefile) > 1 && process->mbp_ampcorr_themefile[0] != '/' &&
	    process->mbp_ampcorr_themefile[1] != ':') {
		strcpy(dummy, process->mbp_ampcorr_themefile);
		strncpy(process->mbp_ampcorr_themefile, process->mbp_ifile, len);
		process->mbp_ampcorr_themefile[len] = '\0';
		strcat(process->mbp_ampcorr_themefile, dummy);
	}
	if (len > 1 && strlen(process->mbp_sscorr_themefile) > 1 && process->mbp_sscorr_themefile[0] != '/' &&
	    process->mbp_sscorr_themefile[1] != ':') {
		strcpy(dummy, process->mbp_sscorr_themefile);
		strncpy(process->mbp_sscorr_themefile, process->mbp_ifile, len);
		process->mbp_sscorr_themefile[len] = '\0';
		strcat(process->mbp_sscorr_themefile, dummy);
	}

	/* reset mbp_ampsscorr_topo file */
	if (len > 1 && strlen(process->mbp_ampsscorr_topofile) > 1 && process->mbp_ampsscorr_topofile[0] != '/' &&
	    process->mbp_ampsscorr_topofile[1] != ':') {
		strcpy(dummy, process->mbp_ampsscorr_topofile);
		strncpy(process->mbp_ampsscorr_topofile, process->mbp_ifile, len);
		process->mbp_ampsscorr_topofile[len] = '\0';
		strcat(process->mbp_ampsscorr_topofile, dummy);
	}

	/* reset bspattern file */
	if (len > 1 && strlen(process->mbp_bspattern_file) > 1 && process->mbp_bspattern_file[0] != '/' &&
	    process->mbp_bspattern_file[1] != ':') {
		strcpy(dummy, process->mbp_bspattern_file);
		strncpy(process->mbp_bspattern_file, process->mbp_ifile, len);
		process->mbp_bspattern_file[len] = '\0';
		strcat(process->mbp_bspattern_file, dummy);
	}

	/* reset CTD cast file */
	if (len > 1 && strlen(process->mbp_bslevel_absorptionfile) > 1 && process->mbp_bslevel_absorptionfile[0] != '/' &&
	    process->mbp_bslevel_absorptionfile[1] != ':') {
		strcpy(dummy, process->mbp_bslevel_absorptionfile);
		strncpy(process->mbp_bslevel_absorptionfile, process->mbp_ifile, len);
		process->mbp_bslevel_absorptionfile[len] = '\0';
		strcat(process->mbp_bslevel_absorptionfile, dummy);
	}

	/* make sure all global paths are as short as possible */
	mb_get_shortest_path(verbose, process->mbp_navadjfile, error);
	mb_get_shortest_path(verbose, process->mbp_navfile, error);
	mb_get_shortest_path(verbose, process->mbp_attitudefile, error);
	mb_get_shortest_path(verbose, process->mbp_sensordepthfile, error);
	mb_get_shortest_path(verbose, process->mbp_svpfile, error);
	mb_get_shortest_path(verbose, process->mbp_editfile, error);
	mb_get_shortest_path(verbose, process->mbp_staticfile, error);
	mb_get_shortest_path(verbose, process->mbp_tidefile, error);
	mb_get_shortest_path(verbose, process->mbp_ampcorrfile, error);
	mb_get_shortest_path(verbose, process->mbp_sscorrfile, error);
	mb_get_shortest_path(verbose, process->mbp_ampsscorr_topofile, error);
	mb_get_shortest_path(verbose, process->mbp_ampcorr_themefile, error);
	mb_get_shortest_path(verbose, process->mbp_sscorr_themefile, error);
	mb_get_shortest_path(verbose, process->mbp_bspattern_file, error);
	mb_get_shortest_path(verbose, process->mbp_bslevel_absorptionfile, error);

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, process, error);

	int status = MB_SUCCESS;

	/* check for error */
	if (!process->mbp_ifile_specified || !process->mbp_ofile_specified ||
	    !process->mbp_format_specified) {
		status = MB_FAILURE;
		*error = MB_ERROR_OPEN_FAIL;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ifile_specified:    %d\n", process->mbp_ifile_specified);
		fprintf(stderr, "dbg2       mbp_ifile:              %s\n", process->mbp_ifile);
		fprintf(stderr, "dbg2       mbp_ofile_specified:    %d\n", process->mbp_ofile_specified);
		fprintf(stderr, "dbg2       mbp_ofile:              %s\n", process->mbp_ofile);
		fprintf(stderr, "dbg2       mbp_format_specified:   %d\n", process->mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:             %d\n", process->mbp_format);
		fprintf(stderr, "dbg2       mbp_nav_mode:           %d\n", process->mbp_nav_mode);
		fprintf(stderr, "dbg2       mbp_navfile:            %s\n", process->mbp_navfile);
		fprintf(stderr, "dbg2       mbp_nav_format:         %d\n", process->mbp_nav_format);
		fprintf(stderr, "dbg2       mbp_nav_heading:        %d\n", process->mbp_nav_heading);
		fprintf(stderr, "dbg2       mbp_nav_speed:          %d\n", process->mbp_nav_speed);
		fprintf(stderr, "dbg2       mbp_nav_draft:          %d\n", process->mbp_nav_draft);
		fprintf(stderr, "dbg2       mbp_nav_attitude:       %d\n", process->mbp_nav_attitude);
		fprintf(stderr, "dbg2       mbp_nav_algorithm:      %d\n", process->mbp_nav_algorithm);
		fprintf(stderr, "dbg2       mbp_nav_timeshift:      %f\n", process->mbp_nav_timeshift);
		fprintf(stderr, "dbg2       mbp_nav_shift:          %d\n", process->mbp_nav_shift);
		fprintf(stderr, "dbg2       mbp_nav_offsetx:        %f\n", process->mbp_nav_offsetx);
		fprintf(stderr, "dbg2       mbp_nav_offsety:        %f\n", process->mbp_nav_offsety);
		fprintf(stderr, "dbg2       mbp_nav_offsetz:        %f\n", process->mbp_nav_offsetz);
		fprintf(stderr, "dbg2       mbp_nav_shiftlon:       %f\n", process->mbp_nav_shiftlon);
		fprintf(stderr, "dbg2       mbp_nav_shiftlat:       %f\n", process->mbp_nav_shiftlat);
		fprintf(stderr, "dbg2       mbp_nav_shiftx:         %f\n", process->mbp_nav_shiftx);
		fprintf(stderr, "dbg2       mbp_nav_shifty:         %f\n", process->mbp_nav_shifty);
		fprintf(stderr, "dbg2       mbp_navadj_mode:        %d\n", process->mbp_navadj_mode);
		fprintf(stderr, "dbg2       mbp_navadjfile:         %s\n", process->mbp_navadjfile);
		fprintf(stderr, "dbg2       mbp_navadj_algorithm:   %d\n", process->mbp_navadj_algorithm);
		fprintf(stderr, "dbg2       mbp_attitude_mode:      %d\n", process->mbp_attitude_mode);
		fprintf(stderr, "dbg2       mbp_attitudefile:       %s\n", process->mbp_attitudefile);
		fprintf(stderr, "dbg2       mbp_attitude_format:    %d\n", process->mbp_attitude_format);
		fprintf(stderr, "dbg2       mbp_sensordepth_mode:    %d\n", process->mbp_sensordepth_mode);
		fprintf(stderr, "dbg2       mbp_sensordepthfile:     %s\n", process->mbp_sensordepthfile);
		fprintf(stderr, "dbg2       mbp_sensordepth_format:  %d\n", process->mbp_sensordepth_format);
		fprintf(stderr, "dbg2       mbp_cut_num:            %d\n", process->mbp_cut_num);
		for (int i = 0; i < process->mbp_cut_num; i++) {
			fprintf(stderr, "dbg2           cut %d:\n", i);
			fprintf(stderr, "dbg2           mbp_cut_kind[%d]:     %d\n", i, process->mbp_cut_kind[i]);
			fprintf(stderr, "dbg2           mbp_cut_mode[%d]:     %d\n", i, process->mbp_cut_mode[i]);
			fprintf(stderr, "dbg2           mbp_cut_min[%d]:      %f\n", i, process->mbp_cut_min[i]);
			fprintf(stderr, "dbg2           mbp_cut_max[%d]:      %f\n", i, process->mbp_cut_max[i]);
		}
		fprintf(stderr, "dbg2       mbp_bathrecalc_mode:    %d\n", process->mbp_bathrecalc_mode);
		fprintf(stderr, "dbg2       mbp_rollbias_mode:      %d\n", process->mbp_rollbias_mode);
		fprintf(stderr, "dbg2       mbp_rollbias:           %f\n", process->mbp_rollbias);
		fprintf(stderr, "dbg2       mbp_rollbias_port:      %f\n", process->mbp_rollbias_port);
		fprintf(stderr, "dbg2       mbp_rollbias_stbd:      %f\n", process->mbp_rollbias_stbd);
		fprintf(stderr, "dbg2       mbp_pitchbias_mode:     %d\n", process->mbp_pitchbias_mode);
		fprintf(stderr, "dbg2       mbp_pitchbias:          %f\n", process->mbp_pitchbias);
		fprintf(stderr, "dbg2       mbp_draft_mode:         %d\n", process->mbp_draft_mode);
		fprintf(stderr, "dbg2       mbp_draft:              %f\n", process->mbp_draft);
		fprintf(stderr, "dbg2       mbp_draft_offset:       %f\n", process->mbp_draft_offset);
		fprintf(stderr, "dbg2       mbp_draft_mult:         %f\n", process->mbp_draft_mult);
		fprintf(stderr, "dbg2       mbp_heave_mode:         %d\n", process->mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_heave:              %f\n", process->mbp_heave);
		fprintf(stderr, "dbg2       mbp_heave_mult:         %f\n", process->mbp_heave_mult);
		fprintf(stderr, "dbg2       mbp_lever_mode:         %d\n", process->mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_vru_offsetx:        %f\n", process->mbp_vru_offsetx);
		fprintf(stderr, "dbg2       mbp_vru_offsety:        %f\n", process->mbp_vru_offsety);
		fprintf(stderr, "dbg2       mbp_vru_offsetz:        %f\n", process->mbp_vru_offsetz);
		fprintf(stderr, "dbg2       mbp_sonar_offsetx:      %f\n", process->mbp_sonar_offsetx);
		fprintf(stderr, "dbg2       mbp_sonar_offsety:      %f\n", process->mbp_sonar_offsety);
		fprintf(stderr, "dbg2       mbp_sonar_offsetz:      %f\n", process->mbp_sonar_offsetz);
		fprintf(stderr, "dbg2       mbp_ssv_mode:           %d\n", process->mbp_ssv_mode);
		fprintf(stderr, "dbg2       mbp_ssv:                %f\n", process->mbp_ssv);
		fprintf(stderr, "dbg2       mbp_svp_mode:           %d\n", process->mbp_svp_mode);
		fprintf(stderr, "dbg2       mbp_svpfile:            %s\n", process->mbp_svpfile);
		fprintf(stderr, "dbg2       mbp_corrected:          %d\n", process->mbp_corrected);
		fprintf(stderr, "dbg2       mbp_tt_mode:            %d\n", process->mbp_tt_mode);
		fprintf(stderr, "dbg2       mbp_tt_mult:            %f\n", process->mbp_tt_mult);
		fprintf(stderr, "dbg2       mbp_angle_mode:         %d\n", process->mbp_angle_mode);
		fprintf(stderr, "dbg2       mbp_static_mode:        %d\n", process->mbp_static_mode);
		fprintf(stderr, "dbg2       mbp_staticfile:         %s\n", process->mbp_staticfile);
		fprintf(stderr, "dbg2       mbp_heading_mode:       %d\n", process->mbp_heading_mode);
		fprintf(stderr, "dbg2       mbp_headingbias:        %f\n", process->mbp_headingbias);
		fprintf(stderr, "dbg2       mbp_edit_mode:          %d\n", process->mbp_edit_mode);
		fprintf(stderr, "dbg2       mbp_editfile:           %s\n", process->mbp_editfile);
		fprintf(stderr, "dbg2       mbp_tide_mode:          %d\n", process->mbp_tide_mode);
		fprintf(stderr, "dbg2       mbp_tidefile:           %s\n", process->mbp_tidefile);
		fprintf(stderr, "dbg2       mbp_tide_format:        %d\n", process->mbp_tide_format);
		fprintf(stderr, "dbg2       mbp_ampcorr_mode:       %d\n", process->mbp_ampcorr_mode);
		fprintf(stderr, "dbg2       mbp_ampcorrfile:        %s\n", process->mbp_ampcorrfile);
		fprintf(stderr, "dbg2       mbp_ampcorr_type:       %d\n", process->mbp_ampcorr_type);
		fprintf(stderr, "dbg2       mbp_ampcorr_symmetry:   %d\n", process->mbp_ampcorr_symmetry);
		fprintf(stderr, "dbg2       mbp_ampcorr_angle:      %f\n", process->mbp_ampcorr_angle);
		fprintf(stderr, "dbg2       mbp_ampcorr_slope:      %d\n", process->mbp_ampcorr_slope);
		fprintf(stderr, "dbg2       mbp_ampcorr_reference:  %f/%f\n", process->mbp_ampcorr_refmin, process->mbp_ampcorr_refmax);
		fprintf(stderr, "dbg2       mbp_sscorr_mode:        %d\n", process->mbp_sscorr_mode);
		fprintf(stderr, "dbg2       mbp_sscorrfile:         %s\n", process->mbp_sscorrfile);
		fprintf(stderr, "dbg2       mbp_sscorr_type:        %d\n", process->mbp_sscorr_type);
		fprintf(stderr, "dbg2       mbp_sscorr_symmetry:    %d\n", process->mbp_sscorr_symmetry);
		fprintf(stderr, "dbg2       mbp_sscorr_angle:       %f\n", process->mbp_sscorr_angle);
		fprintf(stderr, "dbg2       mbp_sscorr_slope:       %d\n", process->mbp_sscorr_slope);
		fprintf(stderr, "dbg2       mbp_sscorr_reference:   %f/%f\n", process->mbp_sscorr_refmin, process->mbp_sscorr_refmax);
		fprintf(stderr, "dbg2       mbp_bslevel_mode:       %d\n", process->mbp_bslevel_mode);
		fprintf(stderr, "dbg2       mbp_bslevel_slope:      %d\n", process->mbp_bslevel_slope);
		fprintf(stderr, "dbg2       mbp_bslevel_beamwidth:  %f/%f\n", process->mbp_bslevel_beamwidth_along,
		        process->mbp_bslevel_beamwidth_across);
		fprintf(stderr, "dbg2       mbp_bslevel_lambert:    %d\n", process->mbp_bslevel_lambert);
		fprintf(stderr, "dbg2       mbp_bslevel_absorption: %d\n", process->mbp_bslevel_absorption);
		fprintf(stderr, "dbg2       mbp_bslevel_absfile:    %s\n", process->mbp_bslevel_absorptionfile);
		fprintf(stderr, "dbg2       mbp_bspattern_mode:     %d\n", process->mbp_bspattern_mode);
		fprintf(stderr, "dbg2       mbp_bspattern_file:     %s\n", process->mbp_bspattern_file);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile: %s\n", process->mbp_ampsscorr_topofile);
		fprintf(stderr, "dbg2       mbp_ssrecalc_mode:      %d\n", process->mbp_ssrecalc_mode);
		fprintf(stderr, "dbg2       mbp_ssrecalc_pixelsize: %f\n", process->mbp_ssrecalc_pixelsize);
		fprintf(stderr, "dbg2       mbp_ssrecalc_swathwidth:%f\n", process->mbp_ssrecalc_swathwidth);
		fprintf(stderr, "dbg2       mbp_ssrecalc_interp    :%d\n", process->mbp_ssrecalc_interpolate);
		fprintf(stderr, "dbg2       mbp_meta_vessel        :%s\n", process->mbp_meta_vessel);
		fprintf(stderr, "dbg2       mbp_meta_institution   :%s\n", process->mbp_meta_institution);
		fprintf(stderr, "dbg2       mbp_meta_platform      :%s\n", process->mbp_meta_platform);
		fprintf(stderr, "dbg2       mbp_meta_sonar         :%s\n", process->mbp_meta_sonar);
		fprintf(stderr, "dbg2       mbp_meta_sonarversion  :%s\n", process->mbp_meta_sonarversion);
		fprintf(stderr, "dbg2       mbp_meta_cruiseid      :%s\n", process->mbp_meta_cruiseid);
		fprintf(stderr, "dbg2       mbp_meta_cruisename    :%s\n", process->mbp_meta_cruisename);
		fprintf(stderr, "dbg2       mbp_meta_pi            :%s\n", process->mbp_meta_pi);
		fprintf(stderr, "dbg2       mbp_meta_piinstitution :%s\n", process->mbp_meta_piinstitution);
		fprintf(stderr, "dbg2       mbp_meta_client        :%s\n", process->mbp_meta_client);
		fprintf(stderr, "dbg2       mbp_meta_svcorrected   :%d\n", process->mbp_meta_svcorrected);
		fprintf(stderr, "dbg2       mbp_meta_tidecorrected :%d\n", process->mbp_meta_tidecorrected);
		fprintf(stderr, "dbg2       mbp_meta_batheditmanual:%d\n", process->mbp_meta_batheditmanual);
		fprintf(stderr, "dbg2       mbp_meta_batheditauto:  %d\n", process->mbp_meta_batheditauto);
		fprintf(stderr, "dbg2       mbp_meta_rollbias:      %f\n", process->mbp_meta_rollbias);
		fprintf(stderr, "dbg2       mbp_meta_pitchbias:     %f\n", process->mbp_meta_pitchbias);
		fprintf(stderr, "dbg2       mbp_meta_headingbias:   %f\n", process->mbp_meta_headingbias);
		fprintf(stderr, "dbg2       mbp_meta_draft:         %f\n", process->mbp_meta_draft);
		fprintf(stderr, "dbg2       mbp_kluge001:           %d\n", process->mbp_kluge001);
		fprintf(stderr, "dbg2       mbp_kluge002:           %d\n", process->mbp_kluge002);
		fprintf(stderr, "dbg2       mbp_kluge003:           %d\n", process->mbp_kluge003);
		fprintf(stderr, "dbg2       mbp_kluge004:           %d\n", process->mbp_kluge004);
		fprintf(stderr, "dbg2       mbp_kluge005:           %d\n", process->mbp_kluge005);
		fprintf(stderr, "dbg2       mbp_kluge006:           %d\n", process->mbp_kluge006);
		fprintf(stderr, "dbg2       mbp_kluge007:           %d\n", process->mbp_kluge007);
		fprintf(stderr, "dbg2       mbp_kluge008:           %d\n", process->mbp_kluge008);
		fprintf(stderr, "dbg2       mbp_kluge009:           %d\n", process->mbp_kluge009);
		fprintf(stderr, "dbg2       mbp_kluge010:           %d\n", process->mbp_kluge010);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_writepar(int verbose, char *file, struct mb_process_struct *process, int *error) {

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                %d\n", verbose);
		fprintf(stderr, "dbg2       file:                   %s\n", file);
		fprintf(stderr, "dbg2       process:                %p\n", (void *)process);
		fprintf(stderr, "dbg2       mbp_ifile_specified:    %d\n", process->mbp_ifile_specified);
		fprintf(stderr, "dbg2       mbp_ifile:              %s\n", process->mbp_ifile);
		fprintf(stderr, "dbg2       mbp_ofile_specified:    %d\n", process->mbp_ofile_specified);
		fprintf(stderr, "dbg2       mbp_ofile:              %s\n", process->mbp_ofile);
		fprintf(stderr, "dbg2       mbp_format_specified:   %d\n", process->mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:             %d\n", process->mbp_format);
		fprintf(stderr, "dbg2       mbp_nav_mode:           %d\n", process->mbp_nav_mode);
		fprintf(stderr, "dbg2       mbp_navfile:            %s\n", process->mbp_navfile);
		fprintf(stderr, "dbg2       mbp_nav_format:         %d\n", process->mbp_nav_format);
		fprintf(stderr, "dbg2       mbp_nav_heading:        %d\n", process->mbp_nav_heading);
		fprintf(stderr, "dbg2       mbp_nav_speed:          %d\n", process->mbp_nav_speed);
		fprintf(stderr, "dbg2       mbp_nav_draft:          %d\n", process->mbp_nav_draft);
		fprintf(stderr, "dbg2       mbp_nav_attitude:       %d\n", process->mbp_nav_attitude);
		fprintf(stderr, "dbg2       mbp_nav_algorithm:      %d\n", process->mbp_nav_algorithm);
		fprintf(stderr, "dbg2       mbp_nav_timeshift:      %f\n", process->mbp_nav_timeshift);
		fprintf(stderr, "dbg2       mbp_nav_shift:          %d\n", process->mbp_nav_shift);
		fprintf(stderr, "dbg2       mbp_nav_offsetx:        %f\n", process->mbp_nav_offsetx);
		fprintf(stderr, "dbg2       mbp_nav_offsety:        %f\n", process->mbp_nav_offsety);
		fprintf(stderr, "dbg2       mbp_nav_offsetz:        %f\n", process->mbp_nav_offsetz);
		fprintf(stderr, "dbg2       mbp_nav_shiftlon:       %f\n", process->mbp_nav_shiftlon);
		fprintf(stderr, "dbg2       mbp_nav_shiftlat:       %f\n", process->mbp_nav_shiftlat);
		fprintf(stderr, "dbg2       mbp_nav_shiftx:         %f\n", process->mbp_nav_shiftx);
		fprintf(stderr, "dbg2       mbp_nav_shifty:         %f\n", process->mbp_nav_shifty);
		fprintf(stderr, "dbg2       mbp_navadj_mode:        %d\n", process->mbp_navadj_mode);
		fprintf(stderr, "dbg2       mbp_navadjfile:         %s\n", process->mbp_navadjfile);
		fprintf(stderr, "dbg2       mbp_navadj_algorithm:   %d\n", process->mbp_navadj_algorithm);
		fprintf(stderr, "dbg2       mbp_attitude_mode:      %d\n", process->mbp_attitude_mode);
		fprintf(stderr, "dbg2       mbp_attitudefile:       %s\n", process->mbp_attitudefile);
		fprintf(stderr, "dbg2       mbp_attitude_format:    %d\n", process->mbp_attitude_format);
		fprintf(stderr, "dbg2       mbp_cut_num:            %d\n", process->mbp_cut_num);
		fprintf(stderr, "dbg2       mbp_sensordepth_mode:    %d\n", process->mbp_sensordepth_mode);
		fprintf(stderr, "dbg2       mbp_sensordepthfile:     %s\n", process->mbp_sensordepthfile);
		fprintf(stderr, "dbg2       mbp_sensordepth_format:  %d\n", process->mbp_sensordepth_format);
		fprintf(stderr, "dbg2       mbp_cut_num:            %d\n", process->mbp_cut_num);
		for (int i = 0; i < process->mbp_cut_num; i++) {
			fprintf(stderr, "dbg2           cut %d:\n", i);
			fprintf(stderr, "dbg2           mbp_cut_kind[%d]:     %d\n", i, process->mbp_cut_kind[i]);
			fprintf(stderr, "dbg2           mbp_cut_mode[%d]:     %d\n", i, process->mbp_cut_mode[i]);
			fprintf(stderr, "dbg2           mbp_cut_min[%d]:      %f\n", i, process->mbp_cut_min[i]);
			fprintf(stderr, "dbg2           mbp_cut_max[%d]:      %f\n", i, process->mbp_cut_max[i]);
		}
		fprintf(stderr, "dbg2       mbp_bathrecalc_mode:    %d\n", process->mbp_bathrecalc_mode);
		fprintf(stderr, "dbg2       mbp_rollbias_mode:      %d\n", process->mbp_rollbias_mode);
		fprintf(stderr, "dbg2       mbp_rollbias:           %f\n", process->mbp_rollbias);
		fprintf(stderr, "dbg2       mbp_rollbias_port:      %f\n", process->mbp_rollbias_port);
		fprintf(stderr, "dbg2       mbp_rollbias_stbd:      %f\n", process->mbp_rollbias_stbd);
		fprintf(stderr, "dbg2       mbp_pitchbias_mode:     %d\n", process->mbp_pitchbias_mode);
		fprintf(stderr, "dbg2       mbp_pitchbias:          %f\n", process->mbp_pitchbias);
		fprintf(stderr, "dbg2       mbp_draft_mode:         %d\n", process->mbp_draft_mode);
		fprintf(stderr, "dbg2       mbp_draft:              %f\n", process->mbp_draft);
		fprintf(stderr, "dbg2       mbp_draft_offset:       %f\n", process->mbp_draft_offset);
		fprintf(stderr, "dbg2       mbp_draft_mult:         %f\n", process->mbp_draft_mult);
		fprintf(stderr, "dbg2       mbp_heave_mode:         %d\n", process->mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_heave:              %f\n", process->mbp_heave);
		fprintf(stderr, "dbg2       mbp_heave_mult:         %f\n", process->mbp_heave_mult);
		fprintf(stderr, "dbg2       mbp_lever_mode:         %d\n", process->mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_vru_offsetx:        %f\n", process->mbp_vru_offsetx);
		fprintf(stderr, "dbg2       mbp_vru_offsety:        %f\n", process->mbp_vru_offsety);
		fprintf(stderr, "dbg2       mbp_vru_offsetz:        %f\n", process->mbp_vru_offsetz);
		fprintf(stderr, "dbg2       mbp_sonar_offsetx:      %f\n", process->mbp_sonar_offsetx);
		fprintf(stderr, "dbg2       mbp_sonar_offsety:      %f\n", process->mbp_sonar_offsety);
		fprintf(stderr, "dbg2       mbp_sonar_offsetz:      %f\n", process->mbp_sonar_offsetz);
		fprintf(stderr, "dbg2       mbp_ssv_mode:           %d\n", process->mbp_ssv_mode);
		fprintf(stderr, "dbg2       mbp_ssv:                %f\n", process->mbp_ssv);
		fprintf(stderr, "dbg2       mbp_svp_mode:           %d\n", process->mbp_svp_mode);
		fprintf(stderr, "dbg2       mbp_svpfile:            %s\n", process->mbp_svpfile);
		fprintf(stderr, "dbg2       mbp_corrected:          %d\n", process->mbp_corrected);
		fprintf(stderr, "dbg2       mbp_tt_mode:            %d\n", process->mbp_tt_mode);
		fprintf(stderr, "dbg2       mbp_tt_mult:            %f\n", process->mbp_tt_mult);
		fprintf(stderr, "dbg2       mbp_angle_mode:         %d\n", process->mbp_angle_mode);
		fprintf(stderr, "dbg2       mbp_static_mode:        %d\n", process->mbp_static_mode);
		fprintf(stderr, "dbg2       mbp_staticfile:         %s\n", process->mbp_staticfile);
		fprintf(stderr, "dbg2       mbp_heading_mode:       %d\n", process->mbp_heading_mode);
		fprintf(stderr, "dbg2       mbp_headingbias:        %f\n", process->mbp_headingbias);
		fprintf(stderr, "dbg2       mbp_edit_mode:          %d\n", process->mbp_edit_mode);
		fprintf(stderr, "dbg2       mbp_editfile:           %s\n", process->mbp_editfile);
		fprintf(stderr, "dbg2       mbp_tide_mode:          %d\n", process->mbp_tide_mode);
		fprintf(stderr, "dbg2       mbp_tidefile:           %s\n", process->mbp_tidefile);
		fprintf(stderr, "dbg2       mbp_tide_format:        %d\n", process->mbp_tide_format);
		fprintf(stderr, "dbg2       mbp_ampcorr_mode:       %d\n", process->mbp_ampcorr_mode);
		fprintf(stderr, "dbg2       mbp_ampcorrfile:        %s\n", process->mbp_ampcorrfile);
		fprintf(stderr, "dbg2       mbp_ampcorr_type:       %d\n", process->mbp_ampcorr_type);
		fprintf(stderr, "dbg2       mbp_ampcorr_symmetry:   %d\n", process->mbp_ampcorr_symmetry);
		fprintf(stderr, "dbg2       mbp_ampcorr_angle:      %f\n", process->mbp_ampcorr_angle);
		fprintf(stderr, "dbg2       mbp_ampcorr_slope:      %d\n", process->mbp_ampcorr_slope);
		fprintf(stderr, "dbg2       mbp_ampcorr_reference:  %f/%f\n", process->mbp_ampcorr_refmin, process->mbp_ampcorr_refmax);
		fprintf(stderr, "dbg2       mbp_sscorr_mode:        %d\n", process->mbp_sscorr_mode);
		fprintf(stderr, "dbg2       mbp_sscorrfile:         %s\n", process->mbp_sscorrfile);
		fprintf(stderr, "dbg2       mbp_sscorr_type:        %d\n", process->mbp_sscorr_type);
		fprintf(stderr, "dbg2       mbp_sscorr_symmetry:    %d\n", process->mbp_sscorr_symmetry);
		fprintf(stderr, "dbg2       mbp_sscorr_angle:       %f\n", process->mbp_sscorr_angle);
		fprintf(stderr, "dbg2       mbp_sscorr_slope:       %d\n", process->mbp_sscorr_slope);
		fprintf(stderr, "dbg2       mbp_sscorr_reference:   %f/%f\n", process->mbp_sscorr_refmin, process->mbp_sscorr_refmax);
		fprintf(stderr, "dbg2       mbp_bslevel_mode:       %d\n", process->mbp_bslevel_mode);
		fprintf(stderr, "dbg2       mbp_bslevel_slope:      %d\n", process->mbp_bslevel_slope);
		fprintf(stderr, "dbg2       mbp_bslevel_beamwidth:  %f/%f\n", process->mbp_bslevel_beamwidth_along,
		        process->mbp_bslevel_beamwidth_across);
		fprintf(stderr, "dbg2       mbp_bslevel_lambert:    %d\n", process->mbp_bslevel_lambert);
		fprintf(stderr, "dbg2       mbp_bslevel_absorption: %d\n", process->mbp_bslevel_absorption);
		fprintf(stderr, "dbg2       mbp_bslevel_absfile:    %s\n", process->mbp_bslevel_absorptionfile);
		fprintf(stderr, "dbg2       mbp_bspattern_mode:     %d\n", process->mbp_bspattern_mode);
		fprintf(stderr, "dbg2       mbp_bspattern_file:     %s\n", process->mbp_bspattern_file);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile: %s\n", process->mbp_ampsscorr_topofile);
		fprintf(stderr, "dbg2       mbp_ssrecalc_mode:      %d\n", process->mbp_ssrecalc_mode);
		fprintf(stderr, "dbg2       mbp_ssrecalc_pixelsize: %f\n", process->mbp_ssrecalc_pixelsize);
		fprintf(stderr, "dbg2       mbp_ssrecalc_swathwidth:%f\n", process->mbp_ssrecalc_swathwidth);
		fprintf(stderr, "dbg2       mbp_ssrecalc_interp    :%d\n", process->mbp_ssrecalc_interpolate);
		fprintf(stderr, "dbg2       mbp_meta_vessel        :%s\n", process->mbp_meta_vessel);
		fprintf(stderr, "dbg2       mbp_meta_institution   :%s\n", process->mbp_meta_institution);
		fprintf(stderr, "dbg2       mbp_meta_platform      :%s\n", process->mbp_meta_platform);
		fprintf(stderr, "dbg2       mbp_meta_sonar         :%s\n", process->mbp_meta_sonar);
		fprintf(stderr, "dbg2       mbp_meta_sonarversion  :%s\n", process->mbp_meta_sonarversion);
		fprintf(stderr, "dbg2       mbp_meta_cruiseid      :%s\n", process->mbp_meta_cruiseid);
		fprintf(stderr, "dbg2       mbp_meta_cruisename    :%s\n", process->mbp_meta_cruisename);
		fprintf(stderr, "dbg2       mbp_meta_pi            :%s\n", process->mbp_meta_pi);
		fprintf(stderr, "dbg2       mbp_meta_piinstitution :%s\n", process->mbp_meta_piinstitution);
		fprintf(stderr, "dbg2       mbp_meta_client        :%s\n", process->mbp_meta_client);
		fprintf(stderr, "dbg2       mbp_meta_svcorrected   :%d\n", process->mbp_meta_svcorrected);
		fprintf(stderr, "dbg2       mbp_meta_tidecorrected :%d\n", process->mbp_meta_tidecorrected);
		fprintf(stderr, "dbg2       mbp_meta_batheditmanual:%d\n", process->mbp_meta_batheditmanual);
		fprintf(stderr, "dbg2       mbp_meta_batheditauto:  %d\n", process->mbp_meta_batheditauto);
		fprintf(stderr, "dbg2       mbp_meta_rollbias:      %f\n", process->mbp_meta_rollbias);
		fprintf(stderr, "dbg2       mbp_meta_pitchbias:     %f\n", process->mbp_meta_pitchbias);
		fprintf(stderr, "dbg2       mbp_meta_headingbias:   %f\n", process->mbp_meta_headingbias);
		fprintf(stderr, "dbg2       mbp_meta_draft:         %f\n", process->mbp_meta_draft);
		fprintf(stderr, "dbg2       mbp_kluge001:           %d\n", process->mbp_kluge001);
		fprintf(stderr, "dbg2       mbp_kluge002:           %d\n", process->mbp_kluge002);
		fprintf(stderr, "dbg2       mbp_kluge003:           %d\n", process->mbp_kluge003);
		fprintf(stderr, "dbg2       mbp_kluge004:           %d\n", process->mbp_kluge004);
		fprintf(stderr, "dbg2       mbp_kluge005:           %d\n", process->mbp_kluge005);
		fprintf(stderr, "dbg2       mbp_kluge006:           %d\n", process->mbp_kluge006);
		fprintf(stderr, "dbg2       mbp_kluge007:           %d\n", process->mbp_kluge007);
		fprintf(stderr, "dbg2       mbp_kluge008:           %d\n", process->mbp_kluge008);
		fprintf(stderr, "dbg2       mbp_kluge009:           %d\n", process->mbp_kluge009);
		fprintf(stderr, "dbg2       mbp_kluge010:           %d\n", process->mbp_kluge010);
	}

	mb_path pwd;
  assert(strlen(file) < MB_PATH_MAXLINE);
  assert(process != NULL);

	/* try to avoid absolute pathnames - get pwd; on Windows a path may also
	   use backslashes and start with a drive letter */
	char *lastslash = mb_pr_lastslash(file);
	bool absolute = file[0] == '/';
#ifdef _WIN32
	if (file[0] == '\\' || (file[0] != '\0' && file[1] == ':'))
		absolute = true;
#endif
	if (absolute && lastslash != NULL) {
		strcpy(pwd, file);
		pwd[strlen(file) - strlen(lastslash)] = '\0';
	}
	else {
    char *getcwd_result = getcwd(pwd, MB_PATH_MAXLINE);
    assert(strlen(pwd) > 0);
    assert(getcwd_result != NULL);
		if (lastslash != NULL) {
			strcat(pwd, "/");
			strcat(pwd, file);
			lastslash = mb_pr_lastslash(pwd);
			pwd[strlen(pwd) - strlen(lastslash)] = '\0';
    }
	}
	mb_get_shortest_path(verbose, pwd, error);

	/* get expected process parameter file name */
	char parfile[MBP_FILENAMESIZE];
	strcpy(parfile, file);
	strcat(parfile, ".par");

	int status = MB_SUCCESS;

	/* open parameter file */
	FILE *fp = fopen(parfile, "w");
	if (fp != NULL) {
		fprintf(fp, "## MB-System processing parameter file\n");
		fprintf(fp, "## Written by %s\n", __func__);
		fprintf(fp, "## MB-system Version %s\n", MB_VERSION);
    char user[256], host[256], date[32];
    status = mb_user_host_date(verbose, user, host, date, error);
		fprintf(fp, "## Generated by user <%s> on cpu <%s> at <%s>\n##\n", user, host, date);

		/* general parameters */
		fprintf(fp, "##\n## Forces explicit reading of parameter modes.\n");
		fprintf(fp, "EXPLICIT\n");
		fprintf(fp, "##\n## General Parameters:\n");
		if (process->mbp_format_specified) {
			fprintf(fp, "FORMAT %d\n", process->mbp_format);
		}
		else {
			fprintf(fp, "## FORMAT format\n");
		}
		char relative_path[MBP_FILENAMESIZE];
		if (process->mbp_ifile_specified) {
			strcpy(relative_path, process->mbp_ifile);
			status = mb_get_relative_path(verbose, relative_path, pwd, error);
			fprintf(fp, "INFILE %s\n", relative_path);
		}
		else {
			fprintf(fp, "## INFILE infile\n");
		}
		if (process->mbp_ofile_specified) {
			strcpy(relative_path, process->mbp_ofile);
			status = mb_get_relative_path(verbose, relative_path, pwd, error);
			fprintf(fp, "OUTFILE %s\n", relative_path);
		}
		else {
			fprintf(fp, "## OUTFILE outfile\n");
		}

		/* navigation merging */
		fprintf(fp, "##\n## Navigation Merging:\n");
		fprintf(fp, "NAVMODE %d\n", process->mbp_nav_mode);
		strcpy(relative_path, process->mbp_navfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "NAVFILE %s\n", relative_path);
		fprintf(fp, "NAVFORMAT %d\n", process->mbp_nav_format);
		fprintf(fp, "NAVHEADING %d\n", process->mbp_nav_heading);
		fprintf(fp, "NAVSPEED %d\n", process->mbp_nav_speed);
		fprintf(fp, "NAVDRAFT %d\n", process->mbp_nav_draft);
		fprintf(fp, "NAVATTITUDE %d\n", process->mbp_nav_attitude);
		fprintf(fp, "NAVINTERP %d\n", process->mbp_nav_algorithm);
		fprintf(fp, "NAVTIMESHIFT %f\n", process->mbp_nav_timeshift);

		/* navigation offsets and shifts */
		fprintf(fp, "##\n## Navigation Offsets and Shifts:\n");
		fprintf(fp, "NAVSHIFT %d\n", process->mbp_nav_shift);
		fprintf(fp, "NAVOFFSETX %f\n", process->mbp_nav_offsetx);
		fprintf(fp, "NAVOFFSETY %f\n", process->mbp_nav_offsety);
		fprintf(fp, "NAVOFFSETZ %f\n", process->mbp_nav_offsetz);
		fprintf(fp, "NAVSHIFTLON %f\n", process->mbp_nav_shiftlon);
		fprintf(fp, "NAVSHIFTLAT %f\n", process->mbp_nav_shiftlat);
		fprintf(fp, "NAVSHIFTX %f\n", process->mbp_nav_shiftx);
		fprintf(fp, "NAVSHIFTY %f\n", process->mbp_nav_shifty);

		/* adjusted navigation merging */
		fprintf(fp, "##\n## Adjusted Navigation Merging:\n");
		fprintf(fp, "NAVADJMODE %d\n", process->mbp_navadj_mode);
		strcpy(relative_path, process->mbp_navadjfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "NAVADJFILE %s\n", relative_path);
		fprintf(fp, "NAVADJINTERP %d\n", process->mbp_navadj_algorithm);

		/* attitude merging */
		fprintf(fp, "##\n## Attitude Merging:\n");
		fprintf(fp, "ATTITUDEMODE %d\n", process->mbp_attitude_mode);
		strcpy(relative_path, process->mbp_attitudefile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "ATTITUDEFILE %s\n", relative_path);
		fprintf(fp, "ATTITUDEFORMAT %d\n", process->mbp_attitude_format);

		/* sensordepth merging */
		fprintf(fp, "##\n## sensordepth Merging:\n");
		fprintf(fp, "sensordepthMODE %d\n", process->mbp_sensordepth_mode);
		strcpy(relative_path, process->mbp_sensordepthfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "sensordepthFILE %s\n", relative_path);
		fprintf(fp, "sensordepthFORMAT %d\n", process->mbp_sensordepth_format);

		/* data cutting */
		fprintf(fp, "##\n## Data cutting:\n");
		if (process->mbp_cut_num == 0)
			fprintf(fp, "DATACUTCLEAR\n");
		else {
			for (int i = 0; i < process->mbp_cut_num; i++)
				fprintf(fp, "DATACUT %d %d %f %f\n", process->mbp_cut_kind[i], process->mbp_cut_mode[i], process->mbp_cut_min[i],
				        process->mbp_cut_max[i]);
		}

		/* bathymetry editing */
		fprintf(fp, "##\n## Bathymetry Flagging:\n");
		fprintf(fp, "EDITSAVEMODE %d\n", process->mbp_edit_mode);
		strcpy(relative_path, process->mbp_editfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "EDITSAVEFILE %s\n", relative_path);

		/* bathymetry recalculation */
		fprintf(fp, "##\n## Bathymetry Recalculation:\n");
		fprintf(fp, "SVPMODE %d\n", process->mbp_svp_mode);
		strcpy(relative_path, process->mbp_svpfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "SVPFILE %s\n", relative_path);
		fprintf(fp, "SSVMODE %d\n", process->mbp_ssv_mode);
		fprintf(fp, "SSV %f\n", process->mbp_ssv);
		fprintf(fp, "TTMODE %d\n", process->mbp_tt_mode);
		fprintf(fp, "TTMULTIPLY %f\n", process->mbp_tt_mult);
		fprintf(fp, "ANGLEMODE %d\n", process->mbp_angle_mode);
		fprintf(fp, "SOUNDSPEEDREF %d\n", process->mbp_corrected);
		fprintf(fp, "STATICMODE %d\n", process->mbp_static_mode);
		strcpy(relative_path, process->mbp_staticfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "STATICFILE %s\n", relative_path);

		/* draft correction */
		fprintf(fp, "##\n## Draft Correction:\n");
		fprintf(fp, "DRAFTMODE %d\n", process->mbp_draft_mode);
		fprintf(fp, "DRAFT %f\n", process->mbp_draft);
		fprintf(fp, "DRAFTOFFSET %f\n", process->mbp_draft_offset);
		fprintf(fp, "DRAFTMULTIPLY %f\n", process->mbp_draft_mult);

		/* heave correction */
		fprintf(fp, "##\n## Heave Correction:\n");
		fprintf(fp, "HEAVEMODE %d\n", process->mbp_heave_mode);
		fprintf(fp, "HEAVEOFFSET %f\n", process->mbp_heave);
		fprintf(fp, "HEAVEMULTIPLY %f\n", process->mbp_heave_mult);

		/* lever correction */
		fprintf(fp, "##\n## Lever Correction:\n");
		fprintf(fp, "LEVERMODE %d\n", process->mbp_lever_mode);
		fprintf(fp, "VRUOFFSETX %f\n", process->mbp_vru_offsetx);
		fprintf(fp, "VRUOFFSETY %f\n", process->mbp_vru_offsety);
		fprintf(fp, "VRUOFFSETZ %f\n", process->mbp_vru_offsetz);
		fprintf(fp, "SONAROFFSETX %f\n", process->mbp_sonar_offsetx);
		fprintf(fp, "SONAROFFSETY %f\n", process->mbp_sonar_offsety);
		fprintf(fp, "SONAROFFSETZ %f\n", process->mbp_sonar_offsetz);

		/* roll correction */
		fprintf(fp, "##\n## Roll Correction:\n");
		fprintf(fp, "ROLLBIASMODE %d\n", process->mbp_rollbias_mode);
		fprintf(fp, "ROLLBIAS %f\n", process->mbp_rollbias);
		fprintf(fp, "ROLLBIASPORT %f\n", process->mbp_rollbias_port);
		fprintf(fp, "ROLLBIASSTBD %f\n", process->mbp_rollbias_stbd);

		/* pitch correction */
		fprintf(fp, "##\n## Pitch Correction:\n");
		fprintf(fp, "PITCHBIASMODE %d\n", process->mbp_pitchbias_mode);
		fprintf(fp, "PITCHBIAS %f\n", process->mbp_pitchbias);

		/* heading correction */
		fprintf(fp, "##\n## Heading Correction:\n");
		fprintf(fp, "HEADINGMODE %d\n", process->mbp_heading_mode);
		fprintf(fp, "HEADINGOFFSET %f\n", process->mbp_headingbias);

		/* tide correction */
		fprintf(fp, "##\n## Tide Correction:\n");
		fprintf(fp, "TIDEMODE %d\n", process->mbp_tide_mode);
		strcpy(relative_path, process->mbp_tidefile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "TIDEFILE %s\n", relative_path);
		fprintf(fp, "TIDEFORMAT %d\n", process->mbp_tide_format);

		/* amplitude correction */
		fprintf(fp, "##\n## Amplitude Correction:\n");
		fprintf(fp, "AMPCORRMODE %d\n", process->mbp_ampcorr_mode);
		strcpy(relative_path, process->mbp_ampcorrfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "AMPCORRFILE %s\n", relative_path);
		fprintf(fp, "AMPCORRTYPE %d\n", process->mbp_ampcorr_type);
		fprintf(fp, "AMPCORRSYMMETRY %d\n", process->mbp_ampcorr_symmetry);
		fprintf(fp, "AMPCORRANGLE %f\n", process->mbp_ampcorr_angle);
		fprintf(fp, "AMPCORRSLOPE %d\n", process->mbp_ampcorr_slope);
		if (process->mbp_ampcorr_refmax > process->mbp_ampcorr_refmin)
			fprintf(fp, "AMPCORRREFERENCE %f/%f\n", process->mbp_ampcorr_refmin, process->mbp_ampcorr_refmax);
		if (strlen(process->mbp_ampcorr_themefile) > 0) {
			strcpy(relative_path, process->mbp_ampcorr_themefile);
			status = mb_get_relative_path(verbose, relative_path, pwd, error);
			fprintf(fp, "AMPCORRTHEMEFILE %s\n", relative_path);
		}

		/* sidescan correction */
		fprintf(fp, "##\n## Sidescan Correction:\n");
		fprintf(fp, "SSCORRMODE %d\n", process->mbp_sscorr_mode);
		strcpy(relative_path, process->mbp_sscorrfile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "SSCORRFILE %s\n", relative_path);
		fprintf(fp, "SSCORRTYPE %d\n", process->mbp_sscorr_type);
		fprintf(fp, "SSCORRSYMMETRY %d\n", process->mbp_sscorr_symmetry);
		fprintf(fp, "SSCORRANGLE %f\n", process->mbp_sscorr_angle);
		fprintf(fp, "SSCORRSLOPE %d\n", process->mbp_sscorr_slope);
		if (process->mbp_sscorr_refmax > process->mbp_sscorr_refmin)
			fprintf(fp, "SSCORRREFERENCE %f/%f\n", process->mbp_sscorr_refmin, process->mbp_sscorr_refmax);
		if (strlen(process->mbp_sscorr_themefile) > 0) {
			strcpy(relative_path, process->mbp_sscorr_themefile);
			status = mb_get_relative_path(verbose, relative_path, pwd, error);
			fprintf(fp, "SSCORRTHEMEFILE %s\n", relative_path);
		}

		/* amplitude/sidescan topography correction */
		strcpy(relative_path, process->mbp_ampsscorr_topofile);
		status = mb_get_relative_path(verbose, relative_path, pwd, error);
		fprintf(fp, "AMPSSCORRTOPOFILE %s\n", relative_path);

		/* backscatter level reduction - written only when used, so that other
		   parameter files stay as they were */
		if (process->mbp_bslevel_mode != MBP_BSLEVEL_OFF) {
			fprintf(fp, "##\n## Backscatter Level Reduction:\n");
			fprintf(fp, "BSLEVELMODE %d\n", process->mbp_bslevel_mode);
			fprintf(fp, "BSLEVELSLOPE %d\n", process->mbp_bslevel_slope);
			fprintf(fp, "BSLEVELBEAMWIDTH %f/%f\n", process->mbp_bslevel_beamwidth_along,
			        process->mbp_bslevel_beamwidth_across);
			fprintf(fp, "BSLEVELLAMBERT %d\n", process->mbp_bslevel_lambert);
			if (process->mbp_bslevel_absorption != MBP_BSLEVEL_OFF ||
			    strlen(process->mbp_bslevel_absorptionfile) > 0) {
				fprintf(fp, "BSLEVELABSORPTION %d\n", process->mbp_bslevel_absorption);
				strcpy(relative_path, process->mbp_bslevel_absorptionfile);
				status = mb_get_relative_path(verbose, relative_path, pwd, error);
				fprintf(fp, "BSLEVELABSORPTIONFILE %s\n", relative_path);
			}
		}

		/* backscatter beam pattern calibration - written only when used or set */
		if (process->mbp_bspattern_mode != MBP_BSPATTERN_OFF || strlen(process->mbp_bspattern_file) > 0) {
			fprintf(fp, "##\n## Backscatter Beam Pattern Calibration:\n");
			fprintf(fp, "BSPATTERNMODE %d\n", process->mbp_bspattern_mode);
			strcpy(relative_path, process->mbp_bspattern_file);
			status = mb_get_relative_path(verbose, relative_path, pwd, error);
			fprintf(fp, "BSPATTERNFILE %s\n", relative_path);
		}

		/* sidescan recalculation */
		fprintf(fp, "##\n## Sidescan Recalculation:\n");
		fprintf(fp, "SSRECALCMODE %d\n", process->mbp_ssrecalc_mode);
		fprintf(fp, "SSPIXELSIZE %f\n", process->mbp_ssrecalc_pixelsize);
		fprintf(fp, "SSSWATHWIDTH %f\n", process->mbp_ssrecalc_swathwidth);
		fprintf(fp, "SSINTERPOLATE %d\n", process->mbp_ssrecalc_interpolate);

		/* metadata insertion */
		fprintf(fp, "##\n## Metadata Insertion:\n");
		fprintf(fp, "METAVESSEL %s\n", process->mbp_meta_vessel);
		fprintf(fp, "METAINSTITUTION %s\n", process->mbp_meta_institution);
		fprintf(fp, "METAPLATFORM %s\n", process->mbp_meta_platform);
		fprintf(fp, "METASONAR %s\n", process->mbp_meta_sonar);
		fprintf(fp, "METASONARVERSION %s\n", process->mbp_meta_sonarversion);
		fprintf(fp, "METACRUISEID %s\n", process->mbp_meta_cruiseid);
		fprintf(fp, "METACRUISENAME %s\n", process->mbp_meta_cruisename);
		fprintf(fp, "METAPI %s\n", process->mbp_meta_pi);
		fprintf(fp, "METAPIINSTITUTION %s\n", process->mbp_meta_piinstitution);
		fprintf(fp, "METACLIENT %s\n", process->mbp_meta_client);
		fprintf(fp, "METASVCORRECTED %d\n", process->mbp_meta_svcorrected);
		fprintf(fp, "METATIDECORRECTED %d\n", process->mbp_meta_tidecorrected);
		fprintf(fp, "METABATHEDITMANUAL %d\n", process->mbp_meta_batheditmanual);
		fprintf(fp, "METABATHEDITAUTO %d\n", process->mbp_meta_batheditauto);
		fprintf(fp, "METAROLLBIAS %f\n", process->mbp_meta_rollbias);
		fprintf(fp, "METAPITCHBIAS %f\n", process->mbp_meta_pitchbias);
		fprintf(fp, "METAHEADINGBIAS %f\n", process->mbp_meta_headingbias);
		fprintf(fp, "METADRAFT %f\n", process->mbp_meta_draft);

		/* processing kluges */
		fprintf(fp, "##\n## Processing Kluges:\n");
		if (process->mbp_kluge001)
			fprintf(fp, "KLUGE001\n");
		if (process->mbp_kluge002)
			fprintf(fp, "KLUGE002\n");
		if (process->mbp_kluge003)
			fprintf(fp, "KLUGE003\n");
		if (process->mbp_kluge004)
			fprintf(fp, "KLUGE004\n");
		if (process->mbp_kluge005)
			fprintf(fp, "KLUGE005\n");
		if (process->mbp_kluge006)
			fprintf(fp, "KLUGE006\n");
		if (process->mbp_kluge007)
			fprintf(fp, "KLUGE007\n");
		if (process->mbp_kluge008)
			fprintf(fp, "KLUGE008\n");
		if (process->mbp_kluge009)
			fprintf(fp, "KLUGE009\n");
		if (process->mbp_kluge010)
			fprintf(fp, "KLUGE010\n");

		/* close file */
		fclose(fp);
	}

	/* set error */
	else {
		*error = MB_ERROR_OPEN_FAIL;
		status = MB_FAILURE;
		if (verbose > 0)
			fprintf(stderr, "\nUnable to Open Parameter File <%s> for writing\n", parfile);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_compare(int verbose, struct mb_process_struct *process1,
                  struct mb_process_struct *process2, int *num_difference, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:        %d\n", verbose);
		fprintf(stderr, "dbg2       process1:       %p\n", (void *)process1);
		fprintf(stderr, "dbg2       process2:       %p\n", (void *)process2);
	}

  *num_difference = 0;

	if (process1->mbp_ifile_specified != process2->mbp_ifile_specified) (*num_difference)++;
	if (strncmp(process1->mbp_ifile, process2->mbp_ifile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_ofile_specified != process2->mbp_ofile_specified) (*num_difference)++;
	if (strncmp(process1->mbp_ofile, process2->mbp_ofile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_format_specified != process2->mbp_format_specified) (*num_difference)++;
	if (process1->mbp_format != process2->mbp_format) (*num_difference)++;
	if (process1->mbp_nav_mode != process2->mbp_nav_mode) (*num_difference)++;
	if (strncmp(process1->mbp_navfile, process2->mbp_navfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_nav_format != process2->mbp_nav_format) (*num_difference)++;
	if (process1->mbp_nav_heading != process2->mbp_nav_heading) (*num_difference)++;
	if (process1->mbp_nav_speed != process2->mbp_nav_speed) (*num_difference)++;
	if (process1->mbp_nav_draft != process2->mbp_nav_draft) (*num_difference)++;
	if (process1->mbp_nav_attitude != process2->mbp_nav_attitude) (*num_difference)++;
	if (process1->mbp_nav_algorithm != process2->mbp_nav_algorithm) (*num_difference)++;
	if (process1->mbp_nav_timeshift != process2->mbp_nav_timeshift) (*num_difference)++;
	if (process1->mbp_nav_shift != process2->mbp_nav_shift) (*num_difference)++;
	if (process1->mbp_nav_offsetx != process2->mbp_nav_offsetx) (*num_difference)++;
	if (process1->mbp_nav_offsety != process2->mbp_nav_offsety) (*num_difference)++;
	if (process1->mbp_nav_offsetz != process2->mbp_nav_offsetz) (*num_difference)++;
	if (process1->mbp_nav_shiftlon != process2->mbp_nav_shiftlon) (*num_difference)++;
	if (process1->mbp_nav_shiftlat != process2->mbp_nav_shiftlat) (*num_difference)++;
	if (process1->mbp_nav_shiftx != process2->mbp_nav_shiftx) (*num_difference)++;
	if (process1->mbp_nav_shifty != process2->mbp_nav_shifty) (*num_difference)++;
	if (process1->mbp_navadj_mode != process2->mbp_navadj_mode) (*num_difference)++;
	if (strncmp(process1->mbp_navadjfile, process2->mbp_navadjfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_navadj_algorithm != process2->mbp_navadj_algorithm) (*num_difference)++;
	if (process1->mbp_attitude_mode != process2->mbp_attitude_mode) (*num_difference)++;
	if (strncmp(process1->mbp_attitudefile, process2->mbp_attitudefile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_attitude_format != process2->mbp_attitude_format) (*num_difference)++;
	if (process1->mbp_cut_num != process2->mbp_cut_num) (*num_difference)++;
	if (process1->mbp_sensordepth_mode != process2->mbp_sensordepth_mode) (*num_difference)++;
	if (strncmp(process1->mbp_sensordepthfile, process2->mbp_sensordepthfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_sensordepth_format != process2->mbp_sensordepth_format) (*num_difference)++;
	if (process1->mbp_cut_num != process2->mbp_cut_num) (*num_difference)++;
	for (int i = 0; i < process1->mbp_cut_num; i++) {
		if (process1->mbp_cut_kind[i] != process2->mbp_cut_kind[i]) (*num_difference)++;
		if (process1->mbp_cut_mode[i] != process2->mbp_cut_mode[i]) (*num_difference)++;
		if (process1->mbp_cut_min[i] != process2->mbp_cut_min[i]) (*num_difference)++;
		if (process1->mbp_cut_max[i] != process2->mbp_cut_max[i]) (*num_difference)++;
		}
	if (process1->mbp_bathrecalc_mode != process2->mbp_bathrecalc_mode) (*num_difference)++;
	if (process1->mbp_rollbias_mode != process2->mbp_rollbias_mode) (*num_difference)++;
	if (process1->mbp_rollbias != process2->mbp_rollbias) (*num_difference)++;
	if (process1->mbp_rollbias_port != process2->mbp_rollbias_port) (*num_difference)++;
	if (process1->mbp_rollbias_stbd != process2->mbp_rollbias_stbd) (*num_difference)++;
	if (process1->mbp_pitchbias_mode != process2->mbp_pitchbias_mode) (*num_difference)++;
	if (process1->mbp_pitchbias != process2->mbp_pitchbias) (*num_difference)++;
	if (process1->mbp_draft_mode != process2->mbp_draft_mode) (*num_difference)++;
	if (process1->mbp_draft != process2->mbp_draft) (*num_difference)++;
	if (process1->mbp_draft_offset != process2->mbp_draft_offset) (*num_difference)++;
	if (process1->mbp_draft_mult != process2->mbp_draft_mult) (*num_difference)++;
	if (process1->mbp_heave_mode != process2->mbp_heave_mode) (*num_difference)++;
	if (process1->mbp_heave != process2->mbp_heave) (*num_difference)++;
	if (process1->mbp_heave_mult != process2->mbp_heave_mult) (*num_difference)++;
	if (process1->mbp_lever_mode != process2->mbp_heave_mode) (*num_difference)++;
	if (process1->mbp_vru_offsetx != process2->mbp_vru_offsetx) (*num_difference)++;
	if (process1->mbp_vru_offsety != process2->mbp_vru_offsety) (*num_difference)++;
	if (process1->mbp_vru_offsetz != process2->mbp_vru_offsetz) (*num_difference)++;
	if (process1->mbp_sonar_offsetx != process2->mbp_sonar_offsetx) (*num_difference)++;
	if (process1->mbp_sonar_offsety != process2->mbp_sonar_offsety) (*num_difference)++;
	if (process1->mbp_sonar_offsetz != process2->mbp_sonar_offsetz) (*num_difference)++;
	if (process1->mbp_ssv_mode != process2->mbp_ssv_mode) (*num_difference)++;
	if (process1->mbp_ssv != process2->mbp_ssv) (*num_difference)++;
	if (process1->mbp_svp_mode != process2->mbp_svp_mode) (*num_difference)++;
	if (strncmp(process1->mbp_svpfile, process2->mbp_svpfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_corrected != process2->mbp_corrected) (*num_difference)++;
	if (process1->mbp_tt_mode != process2->mbp_tt_mode) (*num_difference)++;
	if (process1->mbp_tt_mult != process2->mbp_tt_mult) (*num_difference)++;
	if (process1->mbp_angle_mode != process2->mbp_angle_mode) (*num_difference)++;
	if (process1->mbp_static_mode != process2->mbp_static_mode) (*num_difference)++;
	if (strncmp(process1->mbp_staticfile, process2->mbp_staticfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_heading_mode != process2->mbp_heading_mode) (*num_difference)++;
	if (process1->mbp_headingbias != process2->mbp_headingbias) (*num_difference)++;
	if (process1->mbp_edit_mode != process2->mbp_edit_mode) (*num_difference)++;
	if (strncmp(process1->mbp_editfile, process2->mbp_editfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_tide_mode != process2->mbp_tide_mode) (*num_difference)++;
	if (strncmp(process1->mbp_tidefile, process2->mbp_tidefile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_tide_format != process2->mbp_tide_format) (*num_difference)++;
	if (process1->mbp_ampcorr_mode != process2->mbp_ampcorr_mode) (*num_difference)++;
	if (strncmp(process1->mbp_ampcorrfile, process2->mbp_ampcorrfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_ampcorr_type != process2->mbp_ampcorr_type) (*num_difference)++;
	if (process1->mbp_ampcorr_symmetry != process2->mbp_ampcorr_symmetry) (*num_difference)++;
	if (process1->mbp_ampcorr_angle != process2->mbp_ampcorr_angle) (*num_difference)++;
	if (process1->mbp_ampcorr_slope != process2->mbp_ampcorr_slope) (*num_difference)++;
	if (process1->mbp_ampcorr_refmin != process2->mbp_ampcorr_refmin) (*num_difference)++;
	if (process1->mbp_ampcorr_refmax != process2->mbp_ampcorr_refmax) (*num_difference)++;
	if (process1->mbp_sscorr_mode != process2->mbp_sscorr_mode) (*num_difference)++;
	if (strncmp(process1->mbp_sscorrfile, process2->mbp_sscorrfile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_sscorr_type != process2->mbp_sscorr_type) (*num_difference)++;
	if (process1->mbp_sscorr_symmetry != process2->mbp_sscorr_symmetry) (*num_difference)++;
	if (process1->mbp_sscorr_angle != process2->mbp_sscorr_angle) (*num_difference)++;
	if (process1->mbp_sscorr_slope != process2->mbp_sscorr_slope) (*num_difference)++;
	if (process1->mbp_sscorr_refmin != process2->mbp_sscorr_refmin) (*num_difference)++;
	if (process1->mbp_sscorr_refmax != process2->mbp_sscorr_refmax) (*num_difference)++;
	if (strncmp(process1->mbp_ampsscorr_topofile, process2->mbp_ampsscorr_topofile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_ampcorr_themefile, process2->mbp_ampcorr_themefile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_sscorr_themefile, process2->mbp_sscorr_themefile, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_bslevel_mode != process2->mbp_bslevel_mode) (*num_difference)++;
	if (process1->mbp_bslevel_slope != process2->mbp_bslevel_slope) (*num_difference)++;
	if (process1->mbp_bslevel_beamwidth_along != process2->mbp_bslevel_beamwidth_along) (*num_difference)++;
	if (process1->mbp_bslevel_beamwidth_across != process2->mbp_bslevel_beamwidth_across) (*num_difference)++;
	if (process1->mbp_bslevel_lambert != process2->mbp_bslevel_lambert) (*num_difference)++;
	if (process1->mbp_bslevel_absorption != process2->mbp_bslevel_absorption) (*num_difference)++;
	if (strncmp(process1->mbp_bslevel_absorptionfile, process2->mbp_bslevel_absorptionfile, MBP_FILENAMESIZE) != 0)
		(*num_difference)++;
	if (process1->mbp_bspattern_mode != process2->mbp_bspattern_mode) (*num_difference)++;
	if (strncmp(process1->mbp_bspattern_file, process2->mbp_bspattern_file, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_ssrecalc_mode != process2->mbp_ssrecalc_mode) (*num_difference)++;
	if (process1->mbp_ssrecalc_pixelsize != process2->mbp_ssrecalc_pixelsize) (*num_difference)++;
	if (process1->mbp_ssrecalc_swathwidth != process2->mbp_ssrecalc_swathwidth) (*num_difference)++;
	if (process1->mbp_ssrecalc_interpolate != process2->mbp_ssrecalc_interpolate) (*num_difference)++;
	if (strncmp(process1->mbp_meta_vessel, process2->mbp_meta_vessel, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_institution, process2->mbp_meta_institution, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_platform, process2->mbp_meta_platform, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_sonar, process2->mbp_meta_sonar, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_sonarversion, process2->mbp_meta_sonarversion, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_cruiseid, process2->mbp_meta_cruiseid, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_cruisename, process2->mbp_meta_cruisename, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_pi, process2->mbp_meta_pi, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_piinstitution, process2->mbp_meta_piinstitution, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (strncmp(process1->mbp_meta_client, process2->mbp_meta_client, MBP_FILENAMESIZE) != 0) (*num_difference)++;
	if (process1->mbp_meta_svcorrected != process2->mbp_meta_svcorrected) (*num_difference)++;
	if (process1->mbp_meta_tidecorrected != process2->mbp_meta_tidecorrected) (*num_difference)++;
	if (process1->mbp_meta_batheditmanual != process2->mbp_meta_batheditmanual) (*num_difference)++;
	if (process1->mbp_meta_batheditauto != process2->mbp_meta_batheditauto) (*num_difference)++;
	if (process1->mbp_meta_rollbias != process2->mbp_meta_rollbias) (*num_difference)++;
	if (process1->mbp_meta_pitchbias != process2->mbp_meta_pitchbias) (*num_difference)++;
	if (process1->mbp_meta_headingbias != process2->mbp_meta_headingbias) (*num_difference)++;
	if (process1->mbp_meta_draft != process2->mbp_meta_draft) (*num_difference)++;
	if (process1->mbp_kluge001 != process2->mbp_kluge001) (*num_difference)++;
	if (process1->mbp_kluge002 != process2->mbp_kluge002) (*num_difference)++;
	if (process1->mbp_kluge003 != process2->mbp_kluge003) (*num_difference)++;
	if (process1->mbp_kluge004 != process2->mbp_kluge004) (*num_difference)++;
	if (process1->mbp_kluge005 != process2->mbp_kluge005) (*num_difference)++;
	if (process1->mbp_kluge006 != process2->mbp_kluge006) (*num_difference)++;
	if (process1->mbp_kluge007 != process2->mbp_kluge007) (*num_difference)++;
	if (process1->mbp_kluge008 != process2->mbp_kluge008) (*num_difference)++;
	if (process1->mbp_kluge009 != process2->mbp_kluge009) (*num_difference)++;
	if (process1->mbp_kluge010 != process2->mbp_kluge010) (*num_difference)++;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       num_difference: %d\n", *num_difference);
		fprintf(stderr, "dbg2       error:          %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:         %d\n", MB_SUCCESS);
	}

	return (MB_SUCCESS);
}

/*--------------------------------------------------------------------*/
int mb_pr_bathmode(int verbose, struct mb_process_struct *process, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:   %d\n", verbose);
		fprintf(stderr, "dbg2       process:   %p\n", (void *)process);
	}

	/* figure out bathymetry recalculation mode */
	if (process->mbp_svp_mode == MBP_SVP_ON)
		process->mbp_bathrecalc_mode = MBP_BATHRECALC_RAYTRACE;
	else if (process->mbp_svp_mode != MBP_SVP_ON &&
	         (process->mbp_rollbias_mode != MBP_ROLLBIAS_OFF || process->mbp_pitchbias_mode != MBP_PITCHBIAS_OFF ||
	          process->mbp_nav_attitude != MBP_NAV_OFF || process->mbp_attitude_mode != MBP_ATTITUDE_OFF))
		process->mbp_bathrecalc_mode = MBP_BATHRECALC_ROTATE;
	else if (process->mbp_svp_mode != MBP_SVP_ON && process->mbp_rollbias_mode == MBP_ROLLBIAS_OFF &&
	         (process->mbp_draft_mode != MBP_DRAFT_OFF || process->mbp_nav_draft != MBP_NAV_OFF ||
	          process->mbp_sensordepth_mode != MBP_SENSORDEPTH_OFF || process->mbp_lever_mode != MBP_LEVER_OFF ||
	          process->mbp_svp_mode == MBP_SVP_SOUNDSPEEDREF))
		process->mbp_bathrecalc_mode = MBP_BATHRECALC_OFFSET;
	else
		process->mbp_bathrecalc_mode = MBP_BATHRECALC_OFF;

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_default_output(int verbose, struct mb_process_struct *process, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       process:             %p\n", (void *)process);
		fprintf(stderr, "dbg2       mbp_ifile_specified: %d\n", process->mbp_ifile_specified);
		fprintf(stderr, "dbg2       mbp_ifile:           %s\n", process->mbp_ifile);
		fprintf(stderr, "dbg2       mbp_format_specified:%d\n", process->mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:          %d\n", process->mbp_format);
	}

	/* figure out data format and fileroot if possible */
	mb_path fileroot;
	int format;
	int status = mb_get_format(verbose, process->mbp_ifile, fileroot, &format, error);
  	assert(strlen(fileroot) < MB_PATH_MAXLINE - 12);

	/* deal with format */
	if (status == MB_SUCCESS && format > 0) {
		/* set format if found */
		if (!process->mbp_format_specified) {
			process->mbp_format = format;
			process->mbp_format_specified = true;
		}

		/* set output file if needed */
		if (!process->mbp_ofile_specified && process->mbp_format_specified) {
			/* use p.mbXXX suffix if already edited MBARI ROV navigation */
			if (process->mbp_format == MBF_MBARIROV
        		&& strlen(fileroot) > 6
        		&& strncmp(&fileroot[strlen(fileroot)-6], "edited", 6) == 0) {
				snprintf(process->mbp_ofile, MBP_FILENAMESIZE, "%sp.mb%d", fileroot, process->mbp_format);
      		}
			/* else use .txt suffix if unedited MBARI ROV navigation */
			else if (process->mbp_format == MBF_MBARIROV) {
        		snprintf(process->mbp_ofile, MBP_FILENAMESIZE, "%sedited.txt", fileroot);
      		}
			/* else use standard .mbXXX suffix */
			else {
				snprintf(process->mbp_ofile, MBP_FILENAMESIZE, "%sp.mb%d", fileroot, process->mbp_format);
      		}
			process->mbp_ofile_specified = true;
		}
	}
	else if (!process->mbp_ofile_specified && process->mbp_format_specified) {
		status = MB_SUCCESS;
		*error = MB_ERROR_NO_ERROR;
		strcpy(fileroot, process->mbp_ifile);
		if (strncmp(&process->mbp_ifile[strlen(process->mbp_ifile) - 4], ".txt", 4) == 0)
			fileroot[strlen(process->mbp_ifile) - 4] = '\0';
		sprintf(process->mbp_ofile, "%sp.mb%d", fileroot, process->mbp_format);
		process->mbp_ofile_specified = true;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ofile_specified: %d\n", process->mbp_ofile_specified);
		fprintf(stderr, "dbg2       mbp_ofile:           %s\n", process->mbp_ofile);
		fprintf(stderr, "dbg2       mbp_format_specified:%d\n", process->mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:          %d\n", process->mbp_format);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_output(int verbose, int *format, char *ifile, char *ofile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:	%d\n", verbose);
		fprintf(stderr, "dbg2       format:	%d\n", *format);
		fprintf(stderr, "dbg2       ifile:	%s\n", ifile);
	}

	/* figure out data format and fileroot if possible */
	mb_path fileroot;
	int tformat;
	int status = mb_get_format(verbose, ifile, fileroot, &tformat, error);

	/* use fileroot if possible */
	if (status == MB_SUCCESS) {
		/* set format if needed */
		if (*format <= 0)
			*format = tformat;

		/* use .txt suffix if unedited MBARI ROV navigation, p.mbXXX suffix
       	if already edited and processed */
		if (*format == MBF_MBARIROV) {
      		if (strlen(fileroot) > 6
          		&& strncmp(&fileroot[strlen(fileroot)-6], "edited", 6) == 0) {
				sprintf(ofile, "%sp.mb%d", fileroot, *format);
      		}
      		else {
			  	sprintf(ofile, "%sedited.txt", fileroot);
      		}
    	}

		/* else use standard .mbXXX suffix */
		else {
			sprintf(ofile, "%sp.mb%d", fileroot, *format);
    	}
	}

	/* else just add suffix */
	else if (*format > 0) {
		sprintf(ofile, "%sp.mb%d", ifile, *format);
		status = MB_SUCCESS;
		*error = MB_ERROR_NO_ERROR;
	}

	/* else failure */
	else {
		sprintf(ofile, "%s.proc", ifile);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       format:	%d\n", *format);
		fprintf(stderr, "dbg2       ofile:	%s\n", ofile);
		fprintf(stderr, "dbg2       error:	%d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:	%d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_check(int verbose, char *ifile, int *nparproblem, int *ndataproblem, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:   %d\n", verbose);
		fprintf(stderr, "dbg2       ifile:     %s\n", ifile);
	}

	/* output stream for basic stuff (stdout if verbose <= 1,
	    output if verbose > 1) */
	FILE *output = verbose <= 1 ? stdout : stderr;

	/* set no problem */
	*nparproblem = 0;
	*ndataproblem = 0;

	/* check if input exists */
	bool missing_ifile = false;
	struct stat statbuf;
	if (stat(ifile, &statbuf) != 0) {
		missing_ifile = true;
		(*nparproblem)++;
	}

	int status = MB_SUCCESS;
	struct mb_process_struct process;

	int format;
	bool unexpected_format = false;
	bool unexpected_output = false;
	bool missing_ofile = false;
	bool missing_navfile = false;
	bool missing_navadjfile = false;
	bool missing_attitudefile = false;
	bool missing_sensordepthfile = false;
	bool missing_svpfile = false;
	bool missing_editfile = false;
	bool missing_tidefile = false;

	/* only check parameter file if parameter file exists */
	char ofile[MBP_FILENAMESIZE];
	sprintf(ofile, "%s.par", ifile);
	if (stat(ofile, &statbuf) == 0) {

		/* get known process parameters */
		status = mb_pr_readpar(verbose, ifile, false, &process, error);

		/* get default data format and output file */
		format = 0;
		status = mb_pr_get_output(verbose, &format, process.mbp_ifile, ofile, error);

		/* check data format */
		if (status == MB_SUCCESS && process.mbp_format_specified && format != 0 && process.mbp_format != format) {
			unexpected_format = true;
			(*nparproblem)++;

			/* get output file with specified format */
			status = mb_pr_get_output(verbose, &process.mbp_format, process.mbp_ifile, ofile, error);
		}

		/* check output file */
		if (status == MB_SUCCESS && process.mbp_ofile_specified && format != 0) {
			if (strcmp(process.mbp_ofile, ofile) != 0) {
				unexpected_output = true;
				(*nparproblem)++;
			}
		}

		/* check if output file specified but does not exist */
		if (process.mbp_ofile_specified && stat(process.mbp_ofile, &statbuf) != 0) {
			missing_ofile = true;
			(*nparproblem)++;
		}

		/* check if nav file specified but does not exist */
		if (process.mbp_nav_mode == MBP_NAV_ON && stat(process.mbp_navfile, &statbuf) != 0) {
			missing_navfile = true;
			(*nparproblem)++;
		}

		/* check if navadj file specified but does not exist */
		if ((process.mbp_navadj_mode == MBP_NAVADJ_LLZ
          || process.mbp_navadj_mode == MBP_NAVADJ_LLZ)
        && stat(process.mbp_navadjfile, &statbuf) != 0) {
			missing_navadjfile = true;
			(*nparproblem)++;
		}

		/* check if attitude file specified but does not exist */
		if (process.mbp_attitude_mode == MBP_ATTITUDE_ON && stat(process.mbp_attitudefile, &statbuf) != 0) {
			missing_attitudefile = true;
			(*nparproblem)++;
		}

		/* check if sensordepth file specified but does not exist */
		if (process.mbp_sensordepth_mode == MBP_SENSORDEPTH_ON && stat(process.mbp_sensordepthfile, &statbuf) != 0) {
			missing_sensordepthfile = true;
			(*nparproblem)++;
		}

		/* check if svp file specified but does not exist */
		if (process.mbp_svp_mode == MBP_SVP_ON && stat(process.mbp_svpfile, &statbuf) != 0) {
			missing_svpfile = true;
			(*nparproblem)++;
		}

		/* check if edit file specified but does not exist */
		if (process.mbp_edit_mode == MBP_EDIT_ON && stat(process.mbp_editfile, &statbuf) != 0) {
			missing_editfile = true;
			(*nparproblem)++;
		}

		/* check if tide file specified but does not exist */
		if (process.mbp_tide_mode == MBP_TIDE_ON && stat(process.mbp_tidefile, &statbuf) != 0) {
			missing_tidefile = true;
			(*nparproblem)++;
		}
	}

	/* only check inf file if inf file exists */
	sprintf(ofile, "%s.inf", ifile);
	if (stat(ofile, &statbuf) == 0) {
		/* open if possible */
		FILE *fp = fopen(ofile, "r");
		if (fp != NULL) {
			/* read the inf file */
			char line[MB_PATH_MAXLINE];
			while (fgets(line, MB_PATH_MAXLINE, fp) != NULL) {
				if (strncmp(line, "PN: ", 4) == 0) {
					if (*ndataproblem == 0 && verbose > 0)
						fprintf(output, "\nData File Problems: %s\n", ifile);
					fprintf(output, "%s: %s", ifile, &line[4]);
					(*ndataproblem)++;
				}
			}
			fclose(fp);
		}
	}

	/* output results */
	if (*nparproblem > 0 && verbose > 0) {
		fprintf(output, "\nParameter File Problems: %s\n", ifile);
		if (unexpected_format)
			fprintf(output, "\tUnexpected format: %d instead of %d\n", process.mbp_format, format);
		if (unexpected_output)
			fprintf(output, "\tUnexpected output: %s instead of %s\n", process.mbp_ofile, ofile);
		if (missing_ifile)
			fprintf(output, "\tMissing input file: %s does not exist\n", process.mbp_ifile);
		if (missing_ofile)
			fprintf(output, "\tMissing output file: %s does not exist\n", process.mbp_ofile);
		if (missing_navfile)
			fprintf(output, "\tMissing nav file: %s does not exist\n", process.mbp_navfile);
		if (missing_navadjfile)
			fprintf(output, "\tMissing navadj file: %s does not exist\n", process.mbp_navadjfile);
		if (missing_attitudefile)
			fprintf(output, "\tMissing attitude file: %s does not exist\n", process.mbp_attitudefile);
		if (missing_sensordepthfile)
			fprintf(output, "\tMissing sensordepth file: %s does not exist\n", process.mbp_sensordepthfile);
		if (missing_svpfile)
			fprintf(output, "\tMissing svp file: %s does not exist\n", process.mbp_svpfile);
		if (missing_editfile)
			fprintf(output, "\tMissing edit file: %s does not exist\n", process.mbp_editfile);
		if (missing_tidefile)
			fprintf(output, "\tMissing tide file: %s does not exist\n", process.mbp_tidefile);
	}
	else if (*nparproblem > 0) {
		if (unexpected_format)
			fprintf(output, "%s : Unexpected format : %d\n", process.mbp_ifile, process.mbp_format);
		if (unexpected_output)
			fprintf(output, "%s : Unexpected output : %s\n", process.mbp_ifile, process.mbp_ofile);
		if (missing_ifile)
			fprintf(output, "%s : Missing input file : %s\n", process.mbp_ifile, process.mbp_ifile);
		if (missing_ofile)
			fprintf(output, "%s : Missing output file : %s\n", process.mbp_ifile, process.mbp_ofile);
		if (missing_navfile)
			fprintf(output, "%s : Missing nav file : %s\n", process.mbp_ifile, process.mbp_navfile);
		if (missing_navadjfile)
			fprintf(output, "%s : Missing navadj file : %s\n", process.mbp_ifile, process.mbp_navadjfile);
		if (missing_attitudefile)
			fprintf(output, "%s : Missing attitude file : %s\n", process.mbp_ifile, process.mbp_attitudefile);
		if (missing_sensordepthfile)
			fprintf(output, "%s : Missing sensordepth file : %s\n", process.mbp_ifile, process.mbp_sensordepthfile);
		if (missing_svpfile)
			fprintf(output, "%s : Missing svp file : %s\n", process.mbp_ifile, process.mbp_svpfile);
		if (missing_editfile)
			fprintf(output, "%s : Missing edit file : %s\n", process.mbp_ifile, process.mbp_editfile);
		if (missing_tidefile)
			fprintf(output, "%s : Missing tide file : %s\n", process.mbp_ifile, process.mbp_tidefile);
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       nparproblem:  %d\n", *nparproblem);
		fprintf(stderr, "dbg2       ndataproblem: %d\n", *ndataproblem);
		fprintf(stderr, "dbg2       error:        %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:       %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_ofile(int verbose, char *file, int mbp_ofile_specified, char *mbp_ofile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       file:                %s\n", file);
		fprintf(stderr, "dbg2       mbp_ofile_specified: %d\n", mbp_ofile_specified);
		fprintf(stderr, "dbg2       ofile:               %s\n", mbp_ofile);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ofile value */
	if (mbp_ofile != NULL) {
		strcpy(process.mbp_ofile, mbp_ofile);
		process.mbp_ofile_specified = mbp_ofile_specified;
	}
	else {
		process.mbp_ofile[0] = '\0';
		process.mbp_ofile_specified = false;
	}

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_format(int verbose, char *file, int mbp_format_specified, int mbp_format, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:              %d\n", verbose);
		fprintf(stderr, "dbg2       file:                 %s\n", file);
		fprintf(stderr, "dbg2       mbp_format_specified: %d\n", mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:           %d\n", mbp_format);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set format value */
	process.mbp_format_specified = mbp_format_specified;
	process.mbp_format = mbp_format;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_rollbias(int verbose, char *file, int mbp_rollbias_mode, double mbp_rollbias, double mbp_rollbias_port,
                          double mbp_rollbias_stbd, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_rollbias_mode: %d\n", mbp_rollbias_mode);
		fprintf(stderr, "dbg2       mbp_rollbias:      %f\n", mbp_rollbias);
		fprintf(stderr, "dbg2       mbp_rollbias_port: %f\n", mbp_rollbias_port);
		fprintf(stderr, "dbg2       mbp_rollbias_stbd: %f\n", mbp_rollbias_stbd);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set rollbias values */
	process.mbp_rollbias_mode = mbp_rollbias_mode;
	process.mbp_rollbias = mbp_rollbias;
	process.mbp_rollbias_port = mbp_rollbias_port;
	process.mbp_rollbias_stbd = mbp_rollbias_stbd;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_pitchbias(int verbose, char *file, int mbp_pitchbias_mode, double mbp_pitchbias, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_pitchbias_mode: %d\n", mbp_pitchbias_mode);
		fprintf(stderr, "dbg2       mbp_pitchbias:      %f\n", mbp_pitchbias);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set pitchbias values */
	process.mbp_pitchbias_mode = mbp_pitchbias_mode;
	process.mbp_pitchbias = mbp_pitchbias;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_draft(int verbose, char *file, int mbp_draft_mode, double mbp_draft, double mbp_draft_offset,
                       double mbp_draft_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_draft_mode:    %d\n", mbp_draft_mode);
		fprintf(stderr, "dbg2       mbp_draft:         %f\n", mbp_draft);
		fprintf(stderr, "dbg2       mbp_draft_offset:  %f\n", mbp_draft_offset);
		fprintf(stderr, "dbg2       mbp_draft_mult:    %f\n", mbp_draft_mult);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set draft values */
	process.mbp_draft_mode = mbp_draft_mode;
	process.mbp_draft = mbp_draft;
	process.mbp_draft_offset = mbp_draft_offset;
	process.mbp_draft_mult = mbp_draft_mult;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_heave(int verbose, char *file, int mbp_heave_mode, double mbp_heave, double mbp_heave_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_heave_mode:    %d\n", mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_heave:         %f\n", mbp_heave);
		fprintf(stderr, "dbg2       mbp_heave_mult:    %f\n", mbp_heave_mult);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set heave values */
	process.mbp_heave_mode = mbp_heave_mode;
	process.mbp_heave = mbp_heave;
	process.mbp_heave_mult = mbp_heave_mult;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_lever(int verbose, char *file, int mbp_lever_mode, double mbp_vru_offsetx, double mbp_vru_offsety,
                       double mbp_vru_offsetz, double mbp_sonar_offsetx, double mbp_sonar_offsety, double mbp_sonar_offsetz,
                       int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_lever_mode:    %d\n", mbp_lever_mode);
		fprintf(stderr, "dbg2       mbp_vru_offsetx:   %f\n", mbp_vru_offsetx);
		fprintf(stderr, "dbg2       mbp_vru_offsety:   %f\n", mbp_vru_offsety);
		fprintf(stderr, "dbg2       mbp_vru_offsetz:   %f\n", mbp_vru_offsetz);
		fprintf(stderr, "dbg2       mbp_sonar_offsetx: %f\n", mbp_sonar_offsetx);
		fprintf(stderr, "dbg2       mbp_sonar_offsety: %f\n", mbp_sonar_offsety);
		fprintf(stderr, "dbg2       mbp_sonar_offsetz: %f\n", mbp_sonar_offsetz);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	process.mbp_lever_mode = mbp_lever_mode;
	process.mbp_vru_offsetx = mbp_vru_offsetx;
	process.mbp_vru_offsety = mbp_vru_offsety;
	process.mbp_vru_offsetz = mbp_vru_offsetz;
	process.mbp_sonar_offsetx = mbp_sonar_offsetx;
	process.mbp_sonar_offsety = mbp_sonar_offsety;
	process.mbp_sonar_offsetz = mbp_sonar_offsetz;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_tide(int verbose, char *file, int mbp_tide_mode, char *mbp_tidefile, int mbp_tide_format, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_tide_mode:     %d\n", mbp_tide_mode);
		fprintf(stderr, "dbg2       mbp_tidefile:      %s\n", mbp_tidefile);
		fprintf(stderr, "dbg2       mbp_tide_format:   %d\n", mbp_tide_format);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	process.mbp_tide_mode = mbp_tide_mode;
	if (mbp_tidefile != NULL)
		strcpy(process.mbp_tidefile, mbp_tidefile);
	process.mbp_tide_format = mbp_tide_format;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_tt(int verbose, char *file, int mbp_tt_mode, double mbp_tt_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_tt_mode:       %d\n", mbp_tt_mode);
		fprintf(stderr, "dbg2       mbp_tt_mult:       %f\n", mbp_tt_mult);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set tt values */
	process.mbp_tt_mode = mbp_tt_mode;
	process.mbp_tt_mult = mbp_tt_mult;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_ssv(int verbose, char *file, int mbp_ssv_mode, double mbp_ssv, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_ssv_mode:      %d\n", mbp_ssv_mode);
		fprintf(stderr, "dbg2       mbp_ssv:           %f\n", mbp_ssv);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssv values */
	process.mbp_ssv_mode = mbp_ssv_mode;
	process.mbp_ssv = mbp_ssv;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_svp(int verbose, char *file, int mbp_svp_mode, char *mbp_svpfile, int mbp_angle_mode, int mbp_corrected,
                     int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_svp_mode:      %d\n", mbp_svp_mode);
		fprintf(stderr, "dbg2       mbp_svpfile:       %s\n", mbp_svpfile);
		fprintf(stderr, "dbg2       mbp_angle_mode:    %d\n", mbp_angle_mode);
		fprintf(stderr, "dbg2       mbp_corrected:     %d\n", mbp_corrected);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set svp values */
	process.mbp_svp_mode = mbp_svp_mode;
	if (mbp_svpfile != NULL)
		strcpy(process.mbp_svpfile, mbp_svpfile);
	process.mbp_angle_mode = mbp_angle_mode;
	process.mbp_corrected = mbp_corrected;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_static(int verbose, char *file, int mbp_static_mode, char *mbp_staticfile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_static_mode:   %d\n", mbp_static_mode);
		fprintf(stderr, "dbg2       mbp_staticfile:    %s\n", mbp_staticfile);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set svp values */
	process.mbp_static_mode = mbp_static_mode;
	if (mbp_staticfile != NULL)
		strcpy(process.mbp_staticfile, mbp_staticfile);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_navadj(int verbose, char *file, int mbp_navadj_mode, char *mbp_navadjfile, int mbp_navadj_algorithm,
                        int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:              %d\n", verbose);
		fprintf(stderr, "dbg2       file:                 %s\n", file);
		fprintf(stderr, "dbg2       mbp_navadj_mode:      %d\n", mbp_navadj_mode);
		fprintf(stderr, "dbg2       mbp_navadjfile:       %s\n", mbp_navadjfile);
		fprintf(stderr, "dbg2       mbp_navadj_algorithm: %d\n", mbp_navadj_algorithm);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set navadj values */
	process.mbp_navadj_mode = mbp_navadj_mode;
	if (mbp_navadj_mode == MBP_NAVADJ_OFF)
		process.mbp_navadjfile[0] = '\0';
	else if (mbp_navadjfile != NULL)
		strcpy(process.mbp_navadjfile, mbp_navadjfile);
	process.mbp_navadj_algorithm = mbp_navadj_algorithm;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_attitude(int verbose, char *file, int mbp_attitude_mode, char *mbp_attitudefile, int mbp_attitude_format,
                          int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_attitude_mode: %d\n", mbp_attitude_mode);
		fprintf(stderr, "dbg2       mbp_attitudefile:  %s\n", mbp_attitudefile);
		fprintf(stderr, "dbg2       mbp_attitude_format:%d\n", mbp_attitude_format);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	process.mbp_attitude_mode = mbp_attitude_mode;
	if (mbp_attitudefile != NULL)
		strcpy(process.mbp_attitudefile, mbp_attitudefile);
	process.mbp_attitude_format = mbp_attitude_format;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_sensordepth(int verbose, char *file, int mbp_sensordepth_mode, char *mbp_sensordepthfile, int mbp_sensordepth_format,
                            int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:               %d\n", verbose);
		fprintf(stderr, "dbg2       file:                  %s\n", file);
		fprintf(stderr, "dbg2       mbp_sensordepth_mode:   %d\n", mbp_sensordepth_mode);
		fprintf(stderr, "dbg2       mbp_sensordepthfile:    %s\n", mbp_sensordepthfile);
		fprintf(stderr, "dbg2       mbp_sensordepth_format: %d\n", mbp_sensordepth_format);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	process.mbp_sensordepth_mode = mbp_sensordepth_mode;
	if (mbp_sensordepthfile != NULL)
		strcpy(process.mbp_sensordepthfile, mbp_sensordepthfile);
	process.mbp_sensordepth_format = mbp_sensordepth_format;

	/* update bathymetry recalculation mode */
	mb_pr_bathmode(verbose, &process, error);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_nav(int verbose, char *file, int mbp_nav_mode, char *mbp_navfile, int mbp_nav_format, int mbp_nav_heading,
                     int mbp_nav_speed, int mbp_nav_draft, int mbp_nav_attitude, int mbp_nav_algorithm, double mbp_nav_timeshift,
                     int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_nav_mode:      %d\n", mbp_nav_mode);
		fprintf(stderr, "dbg2       mbp_navfile:       %s\n", mbp_navfile);
		fprintf(stderr, "dbg2       mbp_nav_format:    %d\n", mbp_nav_format);
		fprintf(stderr, "dbg2       mbp_nav_heading:   %d\n", mbp_nav_heading);
		fprintf(stderr, "dbg2       mbp_nav_speed:     %d\n", mbp_nav_speed);
		fprintf(stderr, "dbg2       mbp_nav_draft:     %d\n", mbp_nav_draft);
		fprintf(stderr, "dbg2       mbp_nav_attitude:  %d\n", mbp_nav_attitude);
		fprintf(stderr, "dbg2       mbp_nav_algorithm: %d\n", mbp_nav_algorithm);
		fprintf(stderr, "dbg2       mbp_nav_timeshift: %f\n", mbp_nav_timeshift);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set nav values */
	process.mbp_nav_mode = mbp_nav_mode;
	if (mbp_navfile != NULL)
		strcpy(process.mbp_navfile, mbp_navfile);
	process.mbp_nav_format = mbp_nav_format;
	process.mbp_nav_heading = mbp_nav_heading;
	process.mbp_nav_speed = mbp_nav_speed;
	process.mbp_nav_draft = mbp_nav_draft;
	process.mbp_nav_attitude = mbp_nav_attitude;
	process.mbp_nav_algorithm = mbp_nav_algorithm;
	process.mbp_nav_timeshift = mbp_nav_timeshift;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_navshift(int verbose, char *file, int mbp_nav_shift, double mbp_nav_offsetx, double mbp_nav_offsety,
                          double mbp_nav_offsetz, double mbp_nav_shiftlon, double mbp_nav_shiftlat, double mbp_nav_shiftx,
                          double mbp_nav_shifty, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_nav_shift:     %d\n", mbp_nav_shift);
		fprintf(stderr, "dbg2       mbp_nav_offsetx:   %f\n", mbp_nav_offsetx);
		fprintf(stderr, "dbg2       mbp_nav_offsety:   %f\n", mbp_nav_offsety);
		fprintf(stderr, "dbg2       mbp_nav_offsetz:   %f\n", mbp_nav_offsetz);
		fprintf(stderr, "dbg2       mbp_nav_shiftlon:  %f\n", mbp_nav_shiftlon);
		fprintf(stderr, "dbg2       mbp_nav_shiftlat:  %f\n", mbp_nav_shiftlat);
		fprintf(stderr, "dbg2       mbp_nav_shiftx:    %f\n", mbp_nav_shiftx);
		fprintf(stderr, "dbg2       mbp_nav_shifty:    %f\n", mbp_nav_shifty);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set nav values */
	process.mbp_nav_shift = mbp_nav_shift;
	process.mbp_nav_offsetx = mbp_nav_offsetx;
	process.mbp_nav_offsety = mbp_nav_offsety;
	process.mbp_nav_offsetz = mbp_nav_offsetz;
	process.mbp_nav_shiftlon = mbp_nav_shiftlon;
	process.mbp_nav_shiftlat = mbp_nav_shiftlat;
	process.mbp_nav_shiftx = mbp_nav_shiftx;
	process.mbp_nav_shifty = mbp_nav_shifty;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_heading(int verbose, char *file, int mbp_heading_mode, double mbp_headingbias, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_heading_mode:  %d\n", mbp_heading_mode);
		fprintf(stderr, "dbg2       mbp_headingbias:   %f\n", mbp_headingbias);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set heading values */
	process.mbp_heading_mode = mbp_heading_mode;
	process.mbp_headingbias = mbp_headingbias;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_datacut(int verbose, char *file, int mbp_cut_num, int *mbp_cut_kind, int *mbp_cut_mode, double *mbp_cut_min,
                         double *mbp_cut_max, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_cut_num:       %d\n", mbp_cut_num);
		for (int i = 0; i < mbp_cut_num; i++) {
			fprintf(stderr, "dbg2       mbp_cut_kind[%d]:   %d\n", i, mbp_cut_kind[i]);
			fprintf(stderr, "dbg2       mbp_cut_mode[%d]:   %d\n", i, mbp_cut_mode[i]);
			fprintf(stderr, "dbg2       mbp_cut_min[%d]:    %f\n", i, mbp_cut_min[i]);
			fprintf(stderr, "dbg2       mbp_cut_max[%d]:    %f\n", i, mbp_cut_max[i]);
		}
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set datacut values */
	process.mbp_cut_num = mbp_cut_num;
	for (int i = 0; i < mbp_cut_num; i++) {
		process.mbp_cut_kind[i] = mbp_cut_kind[i];
		process.mbp_cut_mode[i] = mbp_cut_mode[i];
		process.mbp_cut_min[i] = mbp_cut_min[i];
		process.mbp_cut_max[i] = mbp_cut_max[i];
	}

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_edit(int verbose, char *file, int mbp_edit_mode, char *mbp_editfile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
		fprintf(stderr, "dbg2       mbp_edit_mode:     %d\n", mbp_edit_mode);
		fprintf(stderr, "dbg2       mbp_editfile:      %s\n", mbp_editfile);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set edit values */
	process.mbp_edit_mode = mbp_edit_mode;
	if (mbp_editfile != NULL)
		strcpy(process.mbp_editfile, mbp_editfile);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_ampcorr(int verbose, char *file, int mbp_ampcorr_mode, char *mbp_ampcorrfile, int mbp_ampcorr_type,
                         int mbp_ampcorr_symmetry, double mbp_ampcorr_angle, int mbp_ampcorr_slope, char *mbp_ampsscorr_topofile,
                         int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
		fprintf(stderr, "dbg2       mbp_ampcorr_mode:          %d\n", mbp_ampcorr_mode);
		fprintf(stderr, "dbg2       mbp_ampcorrfile:           %s\n", mbp_ampcorrfile);
		fprintf(stderr, "dbg2       mbp_ampcorr_type:          %d\n", mbp_ampcorr_type);
		fprintf(stderr, "dbg2       mbp_ampcorr_symmetry:      %d\n", mbp_ampcorr_symmetry);
		fprintf(stderr, "dbg2       mbp_ampcorr_angle:         %f\n", mbp_ampcorr_angle);
		fprintf(stderr, "dbg2       mbp_ampcorr_slope:         %d\n", mbp_ampcorr_slope);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile:    %s\n", mbp_ampsscorr_topofile);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ampcorr values */
	process.mbp_ampcorr_mode = mbp_ampcorr_mode;
	if (mbp_ampcorrfile != NULL)
		strcpy(process.mbp_ampcorrfile, mbp_ampcorrfile);
	process.mbp_ampcorr_type = mbp_ampcorr_type;
	process.mbp_ampcorr_symmetry = mbp_ampcorr_symmetry;
	process.mbp_ampcorr_angle = mbp_ampcorr_angle;
	process.mbp_ampcorr_slope = mbp_ampcorr_slope;
	if (mbp_ampsscorr_topofile != NULL)
		strcpy(process.mbp_ampsscorr_topofile, mbp_ampsscorr_topofile);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_sscorr(int verbose, char *file, int mbp_sscorr_mode, char *mbp_sscorrfile, int mbp_sscorr_type,
                        int mbp_sscorr_symmetry, double mbp_sscorr_angle, int mbp_sscorr_slope, char *mbp_ampsscorr_topofile,
                        int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
		fprintf(stderr, "dbg2       mbp_sscorr_mode:          %d\n", mbp_sscorr_mode);
		fprintf(stderr, "dbg2       mbp_sscorrfile:           %s\n", mbp_sscorrfile);
		fprintf(stderr, "dbg2       mbp_sscorr_type:          %d\n", mbp_sscorr_type);
		fprintf(stderr, "dbg2       mbp_sscorr_symmetry:      %d\n", mbp_sscorr_symmetry);
		fprintf(stderr, "dbg2       mbp_sscorr_angle:         %f\n", mbp_sscorr_angle);
		fprintf(stderr, "dbg2       mbp_sscorr_slope:         %d\n", mbp_sscorr_slope);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile:   %s\n", mbp_ampsscorr_topofile);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set sscorr values */
	process.mbp_sscorr_mode = mbp_sscorr_mode;
	if (mbp_sscorrfile != NULL)
		strcpy(process.mbp_sscorrfile, mbp_sscorrfile);
	process.mbp_sscorr_type = mbp_sscorr_type;
	process.mbp_sscorr_symmetry = mbp_sscorr_symmetry;
	process.mbp_sscorr_angle = mbp_sscorr_angle;
	process.mbp_sscorr_slope = mbp_sscorr_slope;
	if (mbp_ampsscorr_topofile != NULL)
		strcpy(process.mbp_ampsscorr_topofile, mbp_ampsscorr_topofile);

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Set the reference interval of the amplitude and/or sidescan angle corrections
   (AMPCORRREFERENCE, SSCORRREFERENCE; degrees from the vertical, both sides);
   refmax <= refmin removes it, so that the reference angle is used again. */
int mb_pr_update_corrreference(int verbose, char *file, bool amplitude, bool sidescan, double refmin, double refmax,
                               int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
		fprintf(stderr, "dbg2       amplitude:                %d\n", amplitude);
		fprintf(stderr, "dbg2       sidescan:                 %d\n", sidescan);
		fprintf(stderr, "dbg2       refmin:                   %f\n", refmin);
		fprintf(stderr, "dbg2       refmax:                   %f\n", refmax);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set the reference intervals */
	if (refmax <= refmin) {
		refmin = 0.0;
		refmax = 0.0;
	}
	if (amplitude) {
		process.mbp_ampcorr_refmin = refmin;
		process.mbp_ampcorr_refmax = refmax;
	}
	if (sidescan) {
		process.mbp_sscorr_refmin = refmin;
		process.mbp_sscorr_refmax = refmax;
	}

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_ssrecalc(int verbose, char *file, int mbp_ssrecalc_mode, double mbp_ssrecalc_pixelsize,
                          double mbp_ssrecalc_swathwidth, int mbp_ssrecalc_interpolate, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
		fprintf(stderr, "dbg2       mbp_ssrecalc_mode:        %d\n", mbp_ssrecalc_mode);
		fprintf(stderr, "dbg2       mbp_ssrecalc_pixelsize:   %f\n", mbp_ssrecalc_pixelsize);
		fprintf(stderr, "dbg2       mbp_ssrecalc_swathwidth:  %f\n", mbp_ssrecalc_swathwidth);
		fprintf(stderr, "dbg2       mbp_ssrecalc_interpolate: %d\n", mbp_ssrecalc_interpolate);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssrecalc values */
	process.mbp_ssrecalc_mode = mbp_ssrecalc_mode;
	process.mbp_ssrecalc_pixelsize = mbp_ssrecalc_pixelsize;
	process.mbp_ssrecalc_swathwidth = mbp_ssrecalc_swathwidth;
	process.mbp_ssrecalc_interpolate = mbp_ssrecalc_interpolate;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_metadata(int verbose, char *file, char *mbp_meta_vessel, char *mbp_meta_institution, char *mbp_meta_platform,
                          char *mbp_meta_sonar, char *mbp_meta_sonarversion, char *mbp_meta_cruiseid, char *mbp_meta_cruisename,
                          char *mbp_meta_pi, char *mbp_meta_piinstitution, char *mbp_meta_client, int mbp_meta_svcorrected,
                          int mbp_meta_tidecorrected, int mbp_meta_batheditmanual, int mbp_meta_batheditauto,
                          double mbp_meta_rollbias, double mbp_meta_pitchbias, double mbp_meta_headingbias, double mbp_meta_draft,
                          int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "dbg2       mbp_meta_vessel:          %s\n", process.mbp_meta_vessel);
		fprintf(stderr, "dbg2       mbp_meta_institution:     %s\n", process.mbp_meta_institution);
		fprintf(stderr, "dbg2       mbp_meta_platform:        %s\n", process.mbp_meta_platform);
		fprintf(stderr, "dbg2       mbp_meta_sonar:           %s\n", process.mbp_meta_sonar);
		fprintf(stderr, "dbg2       mbp_meta_sonarversion:    %s\n", process.mbp_meta_sonarversion);
		fprintf(stderr, "dbg2       mbp_meta_cruiseid:        %s\n", process.mbp_meta_cruiseid);
		fprintf(stderr, "dbg2       mbp_meta_cruisename:      %s\n", process.mbp_meta_cruisename);
		fprintf(stderr, "dbg2       mbp_meta_p:i              %s\n", process.mbp_meta_pi);
		fprintf(stderr, "dbg2       mbp_meta_piinstitution:   %s\n", process.mbp_meta_piinstitution);
		fprintf(stderr, "dbg2       mbp_meta_client:          %s\n", process.mbp_meta_client);
		fprintf(stderr, "dbg2       mbp_meta_svcorrected:     %d\n", process.mbp_meta_svcorrected);
		fprintf(stderr, "dbg2       mbp_meta_tidecorrected    %d\n", process.mbp_meta_tidecorrected);
		fprintf(stderr, "dbg2       mbp_meta_batheditmanual   %d\n", process.mbp_meta_batheditmanual);
		fprintf(stderr, "dbg2       mbp_meta_batheditauto:    %d\n", process.mbp_meta_batheditauto);
		fprintf(stderr, "dbg2       mbp_meta_rollbias:        %f\n", process.mbp_meta_rollbias);
		fprintf(stderr, "dbg2       mbp_meta_pitchbias:       %f\n", process.mbp_meta_pitchbias);
		fprintf(stderr, "dbg2       mbp_meta_headingbias:     %f\n", process.mbp_meta_headingbias);
		fprintf(stderr, "dbg2       mbp_meta_draft:           %f\n", process.mbp_meta_draft);
	}

	/* set metadata values */
	strcpy(process.mbp_meta_vessel, mbp_meta_vessel);
	strcpy(process.mbp_meta_institution, mbp_meta_institution);
	strcpy(process.mbp_meta_platform, mbp_meta_platform);
	strcpy(process.mbp_meta_sonar, mbp_meta_sonar);
	strcpy(process.mbp_meta_sonarversion, mbp_meta_sonarversion);
	strcpy(process.mbp_meta_cruiseid, mbp_meta_cruiseid);
	strcpy(process.mbp_meta_cruisename, mbp_meta_cruisename);
	strcpy(process.mbp_meta_pi, mbp_meta_pi);
	strcpy(process.mbp_meta_piinstitution, mbp_meta_piinstitution);
	strcpy(process.mbp_meta_client, mbp_meta_client);
	process.mbp_meta_svcorrected = mbp_meta_svcorrected;
	process.mbp_meta_tidecorrected = mbp_meta_tidecorrected;
	process.mbp_meta_batheditmanual = mbp_meta_batheditmanual;
	process.mbp_meta_batheditauto = mbp_meta_batheditauto;
	process.mbp_meta_rollbias = mbp_meta_rollbias;
	process.mbp_meta_pitchbias = mbp_meta_pitchbias;
	process.mbp_meta_headingbias = mbp_meta_headingbias;
	process.mbp_meta_draft = mbp_meta_draft;

	/* write new process parameter file */
	status &= mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_update_kluges(int verbose, char *file, int mbp_kluge001, int mbp_kluge002, int mbp_kluge003, int mbp_kluge004,
                        int mbp_kluge005, int mbp_kluge006, int mbp_kluge007, int mbp_kluge008, int mbp_kluge009,
                        int mbp_kluge010, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:                  %d\n", verbose);
		fprintf(stderr, "dbg2       file:                     %s\n", file);
		fprintf(stderr, "dbg2       mbp_kluge001:             %d\n", mbp_kluge001);
		fprintf(stderr, "dbg2       mbp_kluge002:             %d\n", mbp_kluge002);
		fprintf(stderr, "dbg2       mbp_kluge003:             %d\n", mbp_kluge003);
		fprintf(stderr, "dbg2       mbp_kluge004:             %d\n", mbp_kluge004);
		fprintf(stderr, "dbg2       mbp_kluge005:             %d\n", mbp_kluge005);
		fprintf(stderr, "dbg2       mbp_kluge006:             %d\n", mbp_kluge006);
		fprintf(stderr, "dbg2       mbp_kluge007:             %d\n", mbp_kluge007);
		fprintf(stderr, "dbg2       mbp_kluge008:             %d\n", mbp_kluge008);
		fprintf(stderr, "dbg2       mbp_kluge009:             %d\n", mbp_kluge009);
		fprintf(stderr, "dbg2       mbp_kluge010:             %d\n", mbp_kluge010);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set metadata values */
	process.mbp_kluge001 = mbp_kluge001;
	process.mbp_kluge002 = mbp_kluge002;
	process.mbp_kluge003 = mbp_kluge003;
	process.mbp_kluge004 = mbp_kluge004;
	process.mbp_kluge005 = mbp_kluge005;
	process.mbp_kluge006 = mbp_kluge006;
	process.mbp_kluge007 = mbp_kluge007;
	process.mbp_kluge008 = mbp_kluge008;
	process.mbp_kluge009 = mbp_kluge009;
	process.mbp_kluge010 = mbp_kluge010;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_ofile(int verbose, char *file, int *mbp_ofile_specified, char *mbp_ofile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:             %d\n", verbose);
		fprintf(stderr, "dbg2       file:                %s\n", file);
	}

	/* this function looks for the output filename directly
	 * rather than by calling mb_pr_readpar() in order to
	 * speed up mbgrid and other programs that parse large
	 * datalists looking for processed files
	 */

	/* get expected process parameter file name */
	char parfile[MBP_FILENAMESIZE];
	strcpy(parfile, file);
	strcat(parfile, ".par");

	/* open and read parameter file */
	*mbp_ofile_specified = false;
	if (mbp_ofile != NULL)
		mbp_ofile[0] = '\0';

	FILE *fp = fopen(parfile, "r");
	if (fp != NULL) {
		char buffer[MBP_FILENAMESIZE];
		char *result;
		while ((result = fgets(buffer, MBP_FILENAMESIZE, fp)) == buffer && !*mbp_ofile_specified) {
			if (strncmp(buffer, "OUTFILE", 7) == 0) {
				mb_pr_read_path(buffer, mbp_ofile, MBP_FILENAMESIZE);
				*mbp_ofile_specified = true;
			}
		}

		fclose(fp);
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ofile_specified: %d\n", *mbp_ofile_specified);
		fprintf(stderr, "dbg2       ofile:               %s\n", mbp_ofile);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_format(int verbose, char *file, int *mbp_format_specified, int *mbp_format, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:              %d\n", verbose);
		fprintf(stderr, "dbg2       file:                 %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set format value */
	*mbp_format_specified = process.mbp_format_specified;
	*mbp_format = process.mbp_format;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_format_specified: %d\n", *mbp_format_specified);
		fprintf(stderr, "dbg2       mbp_format:           %d\n", *mbp_format);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_rollbias(int verbose, char *file, int *mbp_rollbias_mode, double *mbp_rollbias, double *mbp_rollbias_port,
                       double *mbp_rollbias_stbd, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set rollbias values */
	*mbp_rollbias_mode = process.mbp_rollbias_mode;
	*mbp_rollbias = process.mbp_rollbias;
	*mbp_rollbias_port = process.mbp_rollbias_port;
	*mbp_rollbias_stbd = process.mbp_rollbias_stbd;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_rollbias_mode: %d\n", *mbp_rollbias_mode);
		fprintf(stderr, "dbg2       mbp_rollbias:      %f\n", *mbp_rollbias);
		fprintf(stderr, "dbg2       mbp_rollbias_port: %f\n", *mbp_rollbias_port);
		fprintf(stderr, "dbg2       mbp_rollbias_stbd: %f\n", *mbp_rollbias_stbd);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_pitchbias(int verbose, char *file, int *mbp_pitchbias_mode, double *mbp_pitchbias, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set pitchbias values */
	*mbp_pitchbias_mode = process.mbp_pitchbias_mode;
	*mbp_pitchbias = process.mbp_pitchbias;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_pitchbias_mode: %d\n", *mbp_pitchbias_mode);
		fprintf(stderr, "dbg2       mbp_pitchbias:      %f\n", *mbp_pitchbias);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_draft(int verbose, char *file, int *mbp_draft_mode, double *mbp_draft, double *mbp_draft_offset,
                    double *mbp_draft_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set draft values */
	*mbp_draft_mode = process.mbp_draft_mode;
	*mbp_draft = process.mbp_draft;
	*mbp_draft_offset = process.mbp_draft_offset;
	*mbp_draft_mult = process.mbp_draft_mult;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_draft_mode:    %d\n", *mbp_draft_mode);
		fprintf(stderr, "dbg2       mbp_draft:         %f\n", *mbp_draft);
		fprintf(stderr, "dbg2       mbp_draft_offset:  %f\n", *mbp_draft_offset);
		fprintf(stderr, "dbg2       mbp_draft_mult:    %f\n", *mbp_draft_mult);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_heave(int verbose, char *file, int *mbp_heave_mode, double *mbp_heave, double *mbp_heave_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set heave values */
	*mbp_heave_mode = process.mbp_heave_mode;
	*mbp_heave = process.mbp_heave;
	*mbp_heave_mult = process.mbp_heave_mult;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_heave_mode:    %d\n", *mbp_heave_mode);
		fprintf(stderr, "dbg2       mbp_heave:         %f\n", *mbp_heave);
		fprintf(stderr, "dbg2       mbp_heave_mult:    %f\n", *mbp_heave_mult);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_lever(int verbose, char *file, int *mbp_lever_mode, double *mbp_vru_offsetx, double *mbp_vru_offsety,
                    double *mbp_vru_offsetz, double *mbp_sonar_offsetx, double *mbp_sonar_offsety, double *mbp_sonar_offsetz,
                    int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	*mbp_lever_mode = process.mbp_lever_mode;
	*mbp_vru_offsetx = process.mbp_vru_offsetx;
	*mbp_vru_offsety = process.mbp_vru_offsety;
	*mbp_vru_offsetz = process.mbp_vru_offsetz;
	*mbp_sonar_offsetx = process.mbp_sonar_offsetx;
	*mbp_sonar_offsety = process.mbp_sonar_offsety;
	*mbp_sonar_offsetz = process.mbp_sonar_offsetz;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_lever_mode:    %d\n", *mbp_lever_mode);
		fprintf(stderr, "dbg2       mbp_vru_offsetx:   %f\n", *mbp_vru_offsetx);
		fprintf(stderr, "dbg2       mbp_vru_offsety:   %f\n", *mbp_vru_offsety);
		fprintf(stderr, "dbg2       mbp_vru_offsetz:   %f\n", *mbp_vru_offsetz);
		fprintf(stderr, "dbg2       mbp_sonar_offsetx:   %f\n", *mbp_sonar_offsetx);
		fprintf(stderr, "dbg2       mbp_sonar_offsety:   %f\n", *mbp_sonar_offsety);
		fprintf(stderr, "dbg2       mbp_sonar_offsetz:   %f\n", *mbp_sonar_offsetz);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_tide(int verbose, char *file, int *mbp_tide_mode, char *mbp_tidefile, int *mbp_tide_format, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	*mbp_tide_mode = process.mbp_tide_mode;
	if (mbp_tidefile != NULL)
		strcpy(mbp_tidefile, process.mbp_tidefile);
	*mbp_tide_format = process.mbp_tide_format;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_tide_mode:     %d\n", *mbp_tide_mode);
		fprintf(stderr, "dbg2       mbp_tidefile:      %s\n", mbp_tidefile);
		fprintf(stderr, "dbg2       mbp_tide_format:   %d\n", *mbp_tide_format);
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:            %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_tt(int verbose, char *file, int *mbp_tt_mode, double *mbp_tt_mult, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set tt values */
	*mbp_tt_mode = process.mbp_tt_mode;
	*mbp_tt_mult = process.mbp_tt_mult;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_tt_mode:       %d\n", *mbp_tt_mode);
		fprintf(stderr, "dbg2       mbp_tt_mult:       %f\n", *mbp_tt_mult);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_ssv(int verbose, char *file, int *mbp_ssv_mode, double *mbp_ssv, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssv values */
	*mbp_ssv_mode = process.mbp_ssv_mode;
	*mbp_ssv = process.mbp_ssv;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ssv_mode:      %d\n", *mbp_ssv_mode);
		fprintf(stderr, "dbg2       mbp_ssv:           %f\n", *mbp_ssv);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_svp(int verbose, char *file, int *mbp_svp_mode, char *mbp_svpfile, int *mbp_angle_mode, int *mbp_corrected,
                  int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set svp values */
	*mbp_svp_mode = process.mbp_svp_mode;
	if (mbp_svpfile != NULL)
		strcpy(mbp_svpfile, process.mbp_svpfile);
	*mbp_angle_mode = process.mbp_angle_mode;
	*mbp_corrected = process.mbp_corrected;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_svp_mode:      %d\n", *mbp_svp_mode);
		fprintf(stderr, "dbg2       mbp_svpfile:       %s\n", mbp_svpfile);
		fprintf(stderr, "dbg2       mbp_angle_mode:    %d\n", *mbp_angle_mode);
		fprintf(stderr, "dbg2       mbp_corrected:     %d\n", *mbp_corrected);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_static(int verbose, char *file, int *mbp_static_mode, char *mbp_staticfile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set svp values */
	*mbp_static_mode = process.mbp_static_mode;
	if (mbp_staticfile != NULL)
		strcpy(mbp_staticfile, process.mbp_staticfile);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_static_mode:   %d\n", *mbp_static_mode);
		fprintf(stderr, "dbg2       mbp_staticfile:    %s\n", mbp_staticfile);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_navadj(int verbose, char *file, int *mbp_navadj_mode, char *mbp_navadjfile, int *mbp_navadj_algorithm, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:              %d\n", verbose);
		fprintf(stderr, "dbg2       file:                 %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set navadj values */
	*mbp_navadj_mode = process.mbp_navadj_mode;
	if (mbp_navadjfile != NULL)
		strcpy(mbp_navadjfile, process.mbp_navadjfile);
	*mbp_navadj_algorithm = process.mbp_navadj_algorithm;

	/* write new process parameter file */
	status = mb_pr_writepar(verbose, file, &process, error);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_navadj_mode:      %d\n", *mbp_navadj_mode);
		fprintf(stderr, "dbg2       mbp_navadjfile:       %s\n", mbp_navadjfile);
		fprintf(stderr, "dbg2       mbp_navadj_algorithm: %d\n", *mbp_navadj_algorithm);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_attitude(int verbose, char *file, int *mbp_attitude_mode, char *mbp_attitudefile, int *mbp_attitude_format,
                       int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	*mbp_attitude_mode = process.mbp_attitude_mode;
	if (mbp_attitudefile != NULL)
		strcpy(mbp_attitudefile, process.mbp_attitudefile);
	*mbp_attitude_format = process.mbp_attitude_format;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_attitude_mode: %d\n", *mbp_attitude_mode);
		fprintf(stderr, "dbg2       mbp_attitudefile:  %s\n", mbp_attitudefile);
		fprintf(stderr, "dbg2       mbp_attitude_format:%d\n", *mbp_attitude_format);
		fprintf(stderr, "dbg2       error:             %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:            %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_sensordepth(int verbose, char *file, int *mbp_sensordepth_mode, char *mbp_sensordepthfile, int *mbp_sensordepth_format,
                         int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set lever values */
	*mbp_sensordepth_mode = process.mbp_sensordepth_mode;
	if (mbp_sensordepthfile != NULL)
		strcpy(mbp_sensordepthfile, process.mbp_sensordepthfile);
	*mbp_sensordepth_format = process.mbp_sensordepth_format;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_sensordepth_mode:   %d\n", *mbp_sensordepth_mode);
		fprintf(stderr, "dbg2       mbp_sensordepthfile:    %s\n", mbp_sensordepthfile);
		fprintf(stderr, "dbg2       mbp_sensordepth_format: %d\n", *mbp_sensordepth_format);
		fprintf(stderr, "dbg2       error:                 %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_nav(int verbose, char *file, int *mbp_nav_mode, char *mbp_navfile, int *mbp_nav_format, int *mbp_nav_heading,
                  int *mbp_nav_speed, int *mbp_nav_draft, int *mbp_nav_attitude, int *mbp_nav_algorithm,
                  double *mbp_nav_timeshift, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set nav values */
	*mbp_nav_mode = process.mbp_nav_mode;
	if (mbp_navfile != NULL)
		strcpy(mbp_navfile, process.mbp_navfile);
	*mbp_nav_format = process.mbp_nav_format;
	*mbp_nav_heading = process.mbp_nav_heading;
	*mbp_nav_speed = process.mbp_nav_speed;
	*mbp_nav_draft = process.mbp_nav_draft;
	*mbp_nav_attitude = process.mbp_nav_attitude;
	*mbp_nav_algorithm = process.mbp_nav_algorithm;
	*mbp_nav_timeshift = process.mbp_nav_timeshift;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_nav_mode:      %d\n", *mbp_nav_mode);
		fprintf(stderr, "dbg2       mbp_navfile:       %s\n", mbp_navfile);
		fprintf(stderr, "dbg2       mbp_nav_format:    %d\n", *mbp_nav_format);
		fprintf(stderr, "dbg2       mbp_nav_heading:   %d\n", *mbp_nav_heading);
		fprintf(stderr, "dbg2       mbp_nav_speed:     %d\n", *mbp_nav_speed);
		fprintf(stderr, "dbg2       mbp_nav_draft:     %d\n", *mbp_nav_draft);
		fprintf(stderr, "dbg2       mbp_nav_attitude:  %d\n", *mbp_nav_attitude);
		fprintf(stderr, "dbg2       mbp_nav_algorithm: %d\n", *mbp_nav_algorithm);
		fprintf(stderr, "dbg2       mbp_nav_timeshift: %f\n", *mbp_nav_timeshift);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_navshift(int verbose, char *file, int *mbp_nav_shift, double *mbp_nav_offsetx, double *mbp_nav_offsety,
                       double *mbp_nav_offsetz, double *mbp_nav_shiftlon, double *mbp_nav_shiftlat, double *mbp_nav_shiftx,
                       double *mbp_nav_shifty, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set nav values */
	*mbp_nav_shift = process.mbp_nav_shift;
	*mbp_nav_offsetx = process.mbp_nav_offsetx;
	*mbp_nav_offsety = process.mbp_nav_offsety;
	*mbp_nav_offsetz = process.mbp_nav_offsetz;
	*mbp_nav_shiftlon = process.mbp_nav_shiftlon;
	*mbp_nav_shiftlat = process.mbp_nav_shiftlat;
	*mbp_nav_shiftx = process.mbp_nav_shiftx;
	*mbp_nav_shifty = process.mbp_nav_shifty;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_nav_shift:     %d\n", *mbp_nav_shift);
		fprintf(stderr, "dbg2       mbp_nav_offsetx:   %f\n", *mbp_nav_offsetx);
		fprintf(stderr, "dbg2       mbp_nav_offsety:   %f\n", *mbp_nav_offsety);
		fprintf(stderr, "dbg2       mbp_nav_offsetz:   %f\n", *mbp_nav_offsetz);
		fprintf(stderr, "dbg2       mbp_nav_shiftlon:  %f\n", *mbp_nav_shiftlon);
		fprintf(stderr, "dbg2       mbp_nav_shiftlat:  %f\n", *mbp_nav_shiftlat);
		fprintf(stderr, "dbg2       mbp_nav_shiftx:    %f\n", *mbp_nav_shiftx);
		fprintf(stderr, "dbg2       mbp_nav_shifty:    %f\n", *mbp_nav_shifty);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
} /*--------------------------------------------------------------------*/
int mb_pr_get_heading(int verbose, char *file, int *mbp_heading_mode, double *mbp_headingbias, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set heading values */
	*mbp_heading_mode = process.mbp_heading_mode;
	*mbp_headingbias = process.mbp_headingbias;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);

		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_heading_mode:  %d\n", *mbp_heading_mode);
		fprintf(stderr, "dbg2       mbp_headingbias:   %f\n", *mbp_headingbias);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_datacut(int verbose, char *file, int *mbp_cut_num, int *mbp_cut_kind, int *mbp_cut_mode, double *mbp_cut_min,
                      double *mbp_cut_max, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set datacut values */
	*mbp_cut_num = process.mbp_cut_num;
	for (int i = 0; i < *mbp_cut_num; i++) {
		mbp_cut_kind[i] = process.mbp_cut_kind[i];
		mbp_cut_mode[i] = process.mbp_cut_mode[i];
		mbp_cut_min[i] = process.mbp_cut_min[i];
		mbp_cut_max[i] = process.mbp_cut_max[i];
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_cut_num:        %d\n", *mbp_cut_num);
		for (int i = 0; i < *mbp_cut_num; i++) {
			fprintf(stderr, "dbg2       mbp_cut_kind[%d]:   %d\n", i, mbp_cut_kind[i]);
			fprintf(stderr, "dbg2       mbp_cut_mode[%d]:   %d\n", i, mbp_cut_mode[i]);
			fprintf(stderr, "dbg2       mbp_cut_min[%d]:    %f\n", i, mbp_cut_min[i]);
			fprintf(stderr, "dbg2       mbp_cut_max[%d]:    %f\n", i, mbp_cut_max[i]);
		}
		fprintf(stderr, "dbg2       error:              %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:             %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_edit(int verbose, char *file, int *mbp_edit_mode, char *mbp_editfile, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set edit values */
	*mbp_edit_mode = process.mbp_edit_mode;
	if (mbp_editfile != NULL)
		strcpy(mbp_editfile, process.mbp_editfile);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_edit_mode:     %d\n", *mbp_edit_mode);
		fprintf(stderr, "dbg2       mbp_editfile:      %s\n", mbp_editfile);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_ampcorr(int verbose, char *file, int *mbp_ampcorr_mode, char *mbp_ampcorrfile, int *mbp_ampcorr_type,
                      int *mbp_ampcorr_symmetry, double *mbp_ampcorr_angle, int *mbp_ampcorr_slope, char *mbp_ampsscorr_topofile,
                      int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssrecalc values */
	*mbp_ampcorr_mode = process.mbp_ampcorr_mode;
	if (mbp_ampcorrfile != NULL)
		strcpy(mbp_ampcorrfile, process.mbp_ampcorrfile);
	*mbp_ampcorr_type = process.mbp_ampcorr_type;
	*mbp_ampcorr_symmetry = process.mbp_ampcorr_symmetry;
	*mbp_ampcorr_angle = process.mbp_ampcorr_angle;
	*mbp_ampcorr_slope = process.mbp_ampcorr_slope;
	if (mbp_ampsscorr_topofile != NULL)
		strcpy(mbp_ampsscorr_topofile, process.mbp_ampsscorr_topofile);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ampcorr_mode:         %d\n", *mbp_ampcorr_mode);
		fprintf(stderr, "dbg2       mbp_ampcorrfile:          %s\n", mbp_ampcorrfile);
		fprintf(stderr, "dbg2       mbp_ampcorr_type:         %d\n", *mbp_ampcorr_type);
		fprintf(stderr, "dbg2       mbp_ampcorr_symmetry:     %d\n", *mbp_ampcorr_symmetry);
		fprintf(stderr, "dbg2       mbp_ampcorr_angle:        %f\n", *mbp_ampcorr_angle);
		fprintf(stderr, "dbg2       mbp_ampcorr_slope:        %d\n", *mbp_ampcorr_slope);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile:   %s\n", mbp_ampsscorr_topofile);
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_sscorr(int verbose, char *file, int *mbp_sscorr_mode, char *mbp_sscorrfile, int *mbp_sscorr_type,
                     int *mbp_sscorr_symmetry, double *mbp_sscorr_angle, int *mbp_sscorr_slope, char *mbp_ampsscorr_topofile,
                     int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssrecalc values */
	*mbp_sscorr_mode = process.mbp_sscorr_mode;
	if (mbp_sscorrfile != NULL)
		strcpy(mbp_sscorrfile, process.mbp_sscorrfile);
	*mbp_sscorr_type = process.mbp_sscorr_type;
	*mbp_sscorr_symmetry = process.mbp_sscorr_symmetry;
	*mbp_sscorr_angle = process.mbp_sscorr_angle;
	*mbp_sscorr_slope = process.mbp_sscorr_slope;
	if (mbp_ampsscorr_topofile != NULL)
		strcpy(mbp_ampsscorr_topofile, process.mbp_ampsscorr_topofile);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_sscorr_mode:          %d\n", *mbp_sscorr_mode);
		fprintf(stderr, "dbg2       mbp_sscorrfile:           %s\n", mbp_sscorrfile);
		fprintf(stderr, "dbg2       mbp_sscorr_type:          %d\n", *mbp_sscorr_type);
		fprintf(stderr, "dbg2       mbp_sscorr_symmetry:      %d\n", *mbp_sscorr_symmetry);
		fprintf(stderr, "dbg2       mbp_sscorr_angle:         %f\n", *mbp_sscorr_angle);
		fprintf(stderr, "dbg2       mbp_sscorr_slope:         %d\n", *mbp_sscorr_slope);
		fprintf(stderr, "dbg2       mbp_ampsscorr_topofile:   %s\n", mbp_ampsscorr_topofile);
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_ssrecalc(int verbose, char *file, int *mbp_ssrecalc_mode, double *mbp_ssrecalc_pixelsize,
                       double *mbp_ssrecalc_swathwidth, int *mbp_ssrecalc_interpolate, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set ssrecalc values */
	*mbp_ssrecalc_mode = process.mbp_ssrecalc_mode;
	*mbp_ssrecalc_pixelsize = process.mbp_ssrecalc_pixelsize;
	*mbp_ssrecalc_swathwidth = process.mbp_ssrecalc_swathwidth;
	*mbp_ssrecalc_interpolate = process.mbp_ssrecalc_interpolate;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_ssrecalc_mode:        %d\n", *mbp_ssrecalc_mode);
		fprintf(stderr, "dbg2       mbp_ssrecalc_pixelsize:   %f\n", *mbp_ssrecalc_pixelsize);
		fprintf(stderr, "dbg2       mbp_ssrecalc_swathwidth:  %f\n", *mbp_ssrecalc_swathwidth);
		fprintf(stderr, "dbg2       mbp_ssrecalc_interpolate: %d\n", *mbp_ssrecalc_interpolate);
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_metadata(int verbose, char *file, char *mbp_meta_vessel, char *mbp_meta_institution, char *mbp_meta_platform,
                       char *mbp_meta_sonar, char *mbp_meta_sonarversion, char *mbp_meta_cruiseid, char *mbp_meta_cruisename,
                       char *mbp_meta_pi, char *mbp_meta_piinstitution, char *mbp_meta_client, int *mbp_meta_svcorrected,
                       int *mbp_meta_tidecorrected, int *mbp_meta_batheditmanual, int *mbp_meta_batheditauto,
                       double *mbp_meta_rollbias, double *mbp_meta_pitchbias, double *mbp_meta_headingbias,
                       double *mbp_meta_draft, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set metadata values */
	strcpy(mbp_meta_vessel, process.mbp_meta_vessel);
	strcpy(mbp_meta_institution, process.mbp_meta_institution);
	strcpy(mbp_meta_platform, process.mbp_meta_platform);
	strcpy(mbp_meta_sonar, process.mbp_meta_sonar);
	strcpy(mbp_meta_sonarversion, process.mbp_meta_sonarversion);
	strcpy(mbp_meta_cruiseid, process.mbp_meta_cruiseid);
	strcpy(mbp_meta_cruisename, process.mbp_meta_cruisename);
	strcpy(mbp_meta_pi, process.mbp_meta_pi);
	strcpy(mbp_meta_piinstitution, process.mbp_meta_piinstitution);
	strcpy(mbp_meta_client, process.mbp_meta_client);
	*mbp_meta_svcorrected = process.mbp_meta_svcorrected;
	*mbp_meta_tidecorrected = process.mbp_meta_tidecorrected;
	*mbp_meta_batheditmanual = process.mbp_meta_batheditmanual;
	*mbp_meta_batheditauto = process.mbp_meta_batheditauto;
	*mbp_meta_rollbias = process.mbp_meta_rollbias;
	*mbp_meta_pitchbias = process.mbp_meta_pitchbias;
	*mbp_meta_headingbias = process.mbp_meta_headingbias;
	*mbp_meta_draft = process.mbp_meta_draft;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_meta_vessel:          %s\n", mbp_meta_vessel);
		fprintf(stderr, "dbg2       mbp_meta_institution:     %s\n", mbp_meta_institution);
		fprintf(stderr, "dbg2       mbp_meta_platform:        %s\n", mbp_meta_platform);
		fprintf(stderr, "dbg2       mbp_meta_sonar:           %s\n", mbp_meta_sonar);
		fprintf(stderr, "dbg2       mbp_meta_sonarversion:    %s\n", mbp_meta_sonarversion);
		fprintf(stderr, "dbg2       mbp_meta_cruiseid:        %s\n", mbp_meta_cruiseid);
		fprintf(stderr, "dbg2       mbp_meta_cruisename:      %s\n", mbp_meta_cruisename);
		fprintf(stderr, "dbg2       mbp_meta_p:i              %s\n", mbp_meta_pi);
		fprintf(stderr, "dbg2       mbp_meta_piinstitution:   %s\n", mbp_meta_piinstitution);
		fprintf(stderr, "dbg2       mbp_meta_client:          %s\n", mbp_meta_client);
		fprintf(stderr, "dbg2       mbp_meta_svcorrected:     %d\n", *mbp_meta_svcorrected);
		fprintf(stderr, "dbg2       mbp_meta_tidecorrected    %d\n", *mbp_meta_tidecorrected);
		fprintf(stderr, "dbg2       mbp_meta_batheditmanual   %d\n", *mbp_meta_batheditmanual);
		fprintf(stderr, "dbg2       mbp_meta_batheditauto:    %d\n", *mbp_meta_batheditauto);
		fprintf(stderr, "dbg2       mbp_meta_rollbias:        %f\n", *mbp_meta_rollbias);
		fprintf(stderr, "dbg2       mbp_meta_pitchbias:       %f\n", *mbp_meta_pitchbias);
		fprintf(stderr, "dbg2       mbp_meta_headingbias:     %f\n", *mbp_meta_headingbias);
		fprintf(stderr, "dbg2       mbp_meta_draft:           %f\n", *mbp_meta_draft);
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_kluges(int verbose, char *file, int *mbp_kluge001, int *mbp_kluge002, int *mbp_kluge003, int *mbp_kluge004,
                     int *mbp_kluge005, int *mbp_kluge006, int *mbp_kluge007, int *mbp_kluge008, int *mbp_kluge009,
                     int *mbp_kluge010, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:           %d\n", verbose);
		fprintf(stderr, "dbg2       file:              %s\n", file);
	}

	/* get known process parameters */
	struct mb_process_struct process;
	int status = mb_pr_readpar(verbose, file, true, &process, error);

	/* set metadata values */
	*mbp_kluge001 = process.mbp_kluge001;
	*mbp_kluge002 = process.mbp_kluge002;
	*mbp_kluge003 = process.mbp_kluge003;
	*mbp_kluge004 = process.mbp_kluge004;
	*mbp_kluge005 = process.mbp_kluge005;
	*mbp_kluge006 = process.mbp_kluge006;
	*mbp_kluge007 = process.mbp_kluge007;
	*mbp_kluge008 = process.mbp_kluge008;
	*mbp_kluge009 = process.mbp_kluge009;
	*mbp_kluge010 = process.mbp_kluge010;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       mbp_kluge001:             %d\n", *mbp_kluge001);
		fprintf(stderr, "dbg2       mbp_kluge002:             %d\n", *mbp_kluge002);
		fprintf(stderr, "dbg2       mbp_kluge003:             %d\n", *mbp_kluge003);
		fprintf(stderr, "dbg2       mbp_kluge004:             %d\n", *mbp_kluge004);
		fprintf(stderr, "dbg2       mbp_kluge005:             %d\n", *mbp_kluge005);
		fprintf(stderr, "dbg2       mbp_kluge006:             %d\n", *mbp_kluge006);
		fprintf(stderr, "dbg2       mbp_kluge007:             %d\n", *mbp_kluge007);
		fprintf(stderr, "dbg2       mbp_kluge008:             %d\n", *mbp_kluge008);
		fprintf(stderr, "dbg2       mbp_kluge009:             %d\n", *mbp_kluge009);
		fprintf(stderr, "dbg2       mbp_kluge010:             %d\n", *mbp_kluge010);
		fprintf(stderr, "dbg2       error:                    %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:                   %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_set_bathyslopenew(int verbose, int nsmooth, int nbath, char *beamflag, double *bath, double *bathacrosstrack,
                            int *ndepths, double *depths, double *depthacrosstrack, int *nslopes, double *slopes,
                            double *slopeacrosstrack, double *depthsmooth, int *error) {
	(void)depthsmooth;  // unused

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       nsmooth:         %d\n", nsmooth);
		fprintf(stderr, "dbg2       nbath:           %d\n", nbath);
		fprintf(stderr, "dbg2       beamflag:        %p\n", (void *)beamflag);
		fprintf(stderr, "dbg2       bath:            %p\n", (void *)bath);
		fprintf(stderr, "dbg2       bathacrosstrack: %p\n", (void *)bathacrosstrack);
		fprintf(stderr, "dbg2       bath:\n");
		for (int i = 0; i < nbath; i++)
			fprintf(stderr, "dbg2         %d  %d  %f %f\n", i, beamflag[i], bath[i], bathacrosstrack[i]);
		fprintf(stderr, "dbg2       depths:           %p\n", (void *)depths);
		fprintf(stderr, "dbg2       depthacrosstrack: %p\n", (void *)depthacrosstrack);
		fprintf(stderr, "dbg2       slopes:           %p\n", (void *)slopes);
		fprintf(stderr, "dbg2       slopeacrosstrack: %p\n", (void *)slopeacrosstrack);
	}

	/* initialize depths */
	*ndepths = 0;
	for (int i = 0; i < nbath; i++) {
		depths[i] = 0.0;
		depthacrosstrack[i] = 0.0;
	}

	/* decimate by nsmooth, averaging the values used */
	for (int i = 0; i <= nbath / nsmooth; i++) {
		const int j1 = i * nsmooth;
		const int j2 = MIN((i + 1) * nsmooth, nbath);
		depths[*ndepths] = 0.0;
		depthacrosstrack[*ndepths] = 0.0;
		double weight = 0.0;
		for (int j = j1; j < j2; j++) {
			if (mb_beam_ok(beamflag[j])) {
				depths[*ndepths] += bath[j];
				depthacrosstrack[*ndepths] += bathacrosstrack[j];
				weight += 1.0;
			}
		}
		if (weight > 0.0) {
			depths[*ndepths] /= weight;
			depthacrosstrack[*ndepths] /= weight;
			(*ndepths) += 1;
		}
	}

	/* now calculate slopes */
	if (*ndepths > 0) {
		*nslopes = *ndepths + 1;
		slopeacrosstrack[0] = depthacrosstrack[0];
		slopes[0] = 0.0;
		for (int i = 1; i < *ndepths; i++) {
			const double dxtrack = depthacrosstrack[i] - depthacrosstrack[i - 1];
			slopeacrosstrack[i] = depthacrosstrack[i - 1] + 0.5 * dxtrack;
			if (dxtrack > 0.0)
				slopes[i] = (depths[i] - depths[i - 1]) / dxtrack;
			else
				slopes[i] = 0.0;
		}
		slopeacrosstrack[*ndepths] = depthacrosstrack[*ndepths - 1];
		slopes[*ndepths] = 0.0;
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       ndepths:         %d\n", *ndepths);
		fprintf(stderr, "dbg2       depths:\n");
		for (int i = 0; i < *ndepths; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, depths[i], depthacrosstrack[i]);
		fprintf(stderr, "dbg2       nslopes:         %d\n", *nslopes);
		fprintf(stderr, "dbg2       slopes:\n");
		for (int i = 0; i < *nslopes; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, slopes[i], slopeacrosstrack[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_set_bathyslope(int verbose, int nsmooth, int nbath, char *beamflag, double *bath, double *bathacrosstrack, int *ndepths,
                         double *depths, double *depthacrosstrack, int *nslopes, double *slopes, double *slopeacrosstrack,
                         double *depthsmooth, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       nbath:           %d\n", nbath);
		fprintf(stderr, "dbg2       beamflag:        %p\n", (void *)beamflag);
		fprintf(stderr, "dbg2       bath:            %p\n", (void *)bath);
		fprintf(stderr, "dbg2       bathacrosstrack: %p\n", (void *)bathacrosstrack);
		fprintf(stderr, "dbg2       bath:\n");
		for (int i = 0; i < nbath; i++)
			fprintf(stderr, "dbg2         %d  %d  %f %f\n", i, beamflag[i], bath[i], bathacrosstrack[i]);
		fprintf(stderr, "dbg2       depths:           %p\n", (void *)depths);
		fprintf(stderr, "dbg2       depthacrosstrack: %p\n", (void *)depthacrosstrack);
		fprintf(stderr, "dbg2       slopes:           %p\n", (void *)slopes);
		fprintf(stderr, "dbg2       slopeacrosstrack: %p\n", (void *)slopeacrosstrack);
	}

	/* initialize depths */
	*ndepths = 0;
	for (int i = 0; i < nbath; i++) {
		depths[i] = 0.0;
		depthacrosstrack[i] = 0.0;
	}

	/* Fill in the existing depths */
	int first = -1;
	int last = -1;
	int nbathgood = 0;
	for (int i = 0; i < nbath; i++) {
		if (mb_beam_ok(beamflag[i])) {
			if (first == -1) {
				first = i;
			}
			last = i;
			depths[i] = bath[i];
			depthacrosstrack[i] = bathacrosstrack[i];
			nbathgood++;
		}
	}

	/* now interpolate the depths */
	if (nbathgood > 0)
		for (int i = first; i < last; i++) {
			if (mb_beam_ok(beamflag[i])) {
				int next = i;
				int j = i + 1;
				while (next == i && j < nbath) {
					if (mb_beam_ok(beamflag[j]))
						next = j;
					else
						j++;
				}
				if (next > i) {
					// TODO(schwehr): This j is not related to the j above.
					for (j = i + 1; j < next; j++) {
						const double factor = ((double)(j - i)) / ((double)(next - i));
						depths[j] = bath[i] + factor * (bath[next] - bath[i]);
						depthacrosstrack[j] = bathacrosstrack[i] + factor * (bathacrosstrack[next] - bathacrosstrack[i]);
					}
				}
			}
		}

	/* now smooth the depths */
	if (nbathgood > 0 && nsmooth > 0) {
		for (int i = first; i <= last; i++) {
			int j1 = i - nsmooth;
			int j2 = i + nsmooth;
			if (j1 < first)
				j1 = first;
			if (j2 > last)
				j2 = last;
			double depthsum = 0.0;
			for (int j = j1; j <= j2; j++) {
				depthsum += depths[j];
			}
			if (depthsum > 0.0)
				depthsmooth[i] = depthsum / ((double)(j2 - j1 + 1));
			else
				depthsmooth[i] = depths[i];
		}
		for (int i = first; i <= last; i++)
			depths[i] = depthsmooth[i];
	}

	/* now extrapolate the depths at the ends of the swath */
	if (nbathgood > 0) {
		*ndepths = nbath;
		double dacrosstrack;
		if (last - first > 0)
			dacrosstrack = (depthacrosstrack[last] - depthacrosstrack[first]) / (last - first);
		else
			dacrosstrack = 1.0;
		for (int i = 0; i < first; i++) {
			depths[i] = depths[first];
			depthacrosstrack[i] = depthacrosstrack[first] + dacrosstrack * (i - first);
		}
		for (int i = last + 1; i < nbath; i++) {
			depths[i] = depths[last];
			depthacrosstrack[i] = depthacrosstrack[last] + dacrosstrack * (i - last);
		}
	}

	/* now calculate slopes */
	if (nbathgood > 0) {
		*nslopes = nbath + 1;
		for (int i = 0; i < nbath - 1; i++) {
			slopes[i + 1] = (depths[i + 1] - depths[i]) / (depthacrosstrack[i + 1] - depthacrosstrack[i]);
			slopeacrosstrack[i + 1] = 0.5 * (depthacrosstrack[i + 1] + depthacrosstrack[i]);
		}
		slopes[0] = 0.0;
		slopeacrosstrack[0] = depthacrosstrack[0];
		slopes[nbath] = 0.0;
		slopeacrosstrack[nbath] = depthacrosstrack[nbath - 1];
	}

	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       ndepths:         %d\n", *ndepths);
		fprintf(stderr, "dbg2       depths:\n");
		for (int i = 0; i < nbath; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, depths[i], depthacrosstrack[i]);
		fprintf(stderr, "dbg2       nslopes:         %d\n", *nslopes);
		fprintf(stderr, "dbg2       slopes:\n");
		for (int i = 0; i < *nslopes; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, slopes[i], slopeacrosstrack[i]);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_get_bathyslope(int verbose, int ndepths, double *depths, double *depthacrosstrack, int nslopes, double *slopes,
                         double *slopeacrosstrack, double acrosstrack, double *depth, double *slope, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       ndepths:         %d\n", ndepths);
		fprintf(stderr, "dbg2       depths:\n");
		for (int i = 0; i < ndepths; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, depths[i], depthacrosstrack[i]);
		fprintf(stderr, "dbg2       nslopes:         %d\n", nslopes);
		fprintf(stderr, "dbg2       slopes:\n");
		for (int i = 0; i < nslopes; i++)
			fprintf(stderr, "dbg2         %d %f %f\n", i, slopes[i], slopeacrosstrack[i]);
		fprintf(stderr, "dbg2       acrosstrack:     %f\n", acrosstrack);
	}

	/* check if acrosstrack is in defined interval */
	bool found_depth = false;
	bool found_slope = false;
	if (ndepths > 1) {
		if (acrosstrack < depthacrosstrack[0]) {
			*depth = depths[0];
			*slope = 0.0;
			found_depth = true;
			found_slope = true;
		}

		else if (acrosstrack > depthacrosstrack[ndepths - 1]) {
			*depth = depths[ndepths - 1];
			*slope = 0.0;
			found_depth = true;
			found_slope = true;
		}

		else if (acrosstrack >= depthacrosstrack[0] && acrosstrack <= depthacrosstrack[ndepths - 1]) {

			/* look for depth */
			int idepth = -1;
			while (!found_depth && idepth < ndepths - 2) {
				idepth++;
				if (acrosstrack >= depthacrosstrack[idepth] && acrosstrack <= depthacrosstrack[idepth + 1]) {
					*depth = depths[idepth] + (acrosstrack - depthacrosstrack[idepth]) /
					                              (depthacrosstrack[idepth + 1] - depthacrosstrack[idepth]) *
					                              (depths[idepth + 1] - depths[idepth]);
					found_depth = true;
					*error = MB_ERROR_NO_ERROR;
				}
			}

			/* look for slope */
			int islope = -1;
			while (!found_slope && islope < nslopes - 2) {
				islope++;
				if (acrosstrack >= slopeacrosstrack[islope] && acrosstrack <= slopeacrosstrack[islope + 1]) {
					*slope = slopes[islope] + (acrosstrack - slopeacrosstrack[islope]) /
					                              (slopeacrosstrack[islope + 1] - slopeacrosstrack[islope]) *
					                              (slopes[islope + 1] - slopes[islope]);
					found_slope = true;
					*error = MB_ERROR_NO_ERROR;
				}
			}
		}
	}

	int status = MB_SUCCESS;

	/* check for failure */
	if (found_depth != true || found_slope != true) {
		status = MB_FAILURE;
		*error = MB_ERROR_OTHER;
		*depth = 0.0;
		*slope = 0.0;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       depth:           %f\n", *depth);
		fprintf(stderr, "dbg2       slope:           %f\n", *slope);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Incidence angle of a beam or pixel on the seafloor from the swath profile
   (mb_pr_set_bathyslope() and mb_pr_get_bathyslope()): the signed angle from
   the vertical, positive to starboard, of the footprint seen from the sonar
   at altitude above it, plus the angle of the across track seafloor slope
   (depth increase per metre to starboard) when use_slope is set. One ping
   holds no along track slope, so incidence_along is the along track angle of
   the footprint over a seafloor level along track. Angles are in degrees,
   range (footprint to sonar) in metres. Used by mbbackangle and mbprocess. */
int mb_pr_get_incidence_profile(int verbose, double acrosstrack, double alongtrack, double altitude, double slope,
                                bool use_slope, double *incidence, double *incidence_along, double *slope_across,
                                double *range, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       acrosstrack:     %f\n", acrosstrack);
		fprintf(stderr, "dbg2       alongtrack:      %f\n", alongtrack);
		fprintf(stderr, "dbg2       altitude:        %f\n", altitude);
		fprintf(stderr, "dbg2       slope:           %f\n", slope);
		fprintf(stderr, "dbg2       use_slope:       %d\n", use_slope);
	}

	*incidence = RTD * atan(acrosstrack / altitude);
	*slope_across = 0.0;
	if (use_slope) {
		/* same expression as the code this replaced, so that results stay bit identical */
		*incidence += RTD * atan(slope);
		*slope_across = RTD * atan(slope);
	}
	*incidence_along = RTD * atan(alongtrack / altitude);
	*range = sqrt(acrosstrack * acrosstrack + alongtrack * alongtrack + altitude * altitude);

	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       incidence:       %f\n", *incidence);
		fprintf(stderr, "dbg2       incidence_along: %f\n", *incidence_along);
		fprintf(stderr, "dbg2       slope_across:    %f\n", *slope_across);
		fprintf(stderr, "dbg2       range:           %f\n", *range);
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:          %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Incidence angle of a beam or pixel on a topography grid (topography positive
   up, n_columns x n_rows values stored column by column, cell centres from
   xmin, ymin with spacing dx, dy in degrees): the footprint position follows
   from the sonar navigation and heading (headingx = sin(heading),
   headingy = cos(heading)), its depth from the nearest grid cell, and the
   seafloor normal (when use_slope is set, otherwise vertical) from the four
   diagonal neighbours of that cell. incidence is the angle in degrees between
   the look vector (footprint to sonar) and the normal, signed by the side of
   the swath; incidence_across and incidence_along are its parts in the across
   and along track vertical planes; slope_across and slope_along are the
   seafloor slope angles (positive where the seafloor deepens to starboard and
   ahead). If the nearest cell or one of its neighbours lies outside the grid
   or holds no data, the function returns MB_FAILURE with
   MB_ERROR_NOT_ENOUGH_DATA, and depth with depth_found set if the nearest cell
   itself has a value; the caller then uses its own fallback. */
int mb_pr_get_incidence_grid(int verbose, double acrosstrack, double alongtrack, double sensordepth, double navlon,
                             double navlat, double mtodeglon, double mtodeglat, double headingx, double headingy,
                             int n_columns, int n_rows, double xmin, double ymin, double dx, double dy, float nodatavalue,
                             const float *data, bool use_slope, double *incidence, double *incidence_across,
                             double *incidence_along, double *depth, bool *depth_found, double *slope_across,
                             double *slope_along, double *range, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       acrosstrack:     %f\n", acrosstrack);
		fprintf(stderr, "dbg2       alongtrack:      %f\n", alongtrack);
		fprintf(stderr, "dbg2       sensordepth:     %f\n", sensordepth);
		fprintf(stderr, "dbg2       navlon:          %f\n", navlon);
		fprintf(stderr, "dbg2       navlat:          %f\n", navlat);
		fprintf(stderr, "dbg2       mtodeglon:       %g\n", mtodeglon);
		fprintf(stderr, "dbg2       mtodeglat:       %g\n", mtodeglat);
		fprintf(stderr, "dbg2       headingx:        %f\n", headingx);
		fprintf(stderr, "dbg2       headingy:        %f\n", headingy);
		fprintf(stderr, "dbg2       grid:            %d x %d from %f %f by %g %g\n", n_columns, n_rows, xmin, ymin, dx,
		        dy);
		fprintf(stderr, "dbg2       use_slope:       %d\n", use_slope);
	}

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	*depth_found = false;
	*depth = 0.0;
	*incidence = 0.0;
	*incidence_across = 0.0;
	*incidence_along = 0.0;
	*slope_across = 0.0;
	*slope_along = 0.0;
	*range = 0.0;

	/* get position in grid */
	double r[3];
	r[0] = headingy * acrosstrack + headingx * alongtrack;
	r[1] = -headingx * acrosstrack + headingy * alongtrack;
	const int ix = (navlon + r[0] * mtodeglon - xmin + 0.5 * dx) / dx;
	const int jy = (navlat + r[1] * mtodeglat - ymin + 0.5 * dy) / dy;
	const int kgrid = ix * n_rows + jy;
	const int kgrid00 = (ix - 1) * n_rows + jy - 1;
	const int kgrid01 = (ix - 1) * n_rows + jy + 1;
	const int kgrid10 = (ix + 1) * n_rows + jy - 1;
	const int kgrid11 = (ix + 1) * n_rows + jy + 1;
	if (data != NULL && ix > 0 && ix < n_columns - 1 && jy > 0 && jy < n_rows - 1 && data[kgrid] > nodatavalue &&
	    data[kgrid00] > nodatavalue && data[kgrid01] > nodatavalue && data[kgrid10] > nodatavalue &&
	    data[kgrid11] > nodatavalue) {
		/* get look vector for data (footprint to sonar, east, north, up) */
		*depth = -data[kgrid];
		*depth_found = true;
		r[2] = data[kgrid] + sensordepth;
		const double rr = -sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
		*range = -rr;
		r[0] /= rr;
		r[1] /= rr;
		r[2] /= rr;

		/* get normal vector to grid surface */
		double v[3];
		if (use_slope) {
			double v1[3];
			double v2[3];
			v1[0] = 2.0 * dx / mtodeglon;
			v1[1] = 2.0 * dy / mtodeglat;
			v1[2] = data[kgrid11] - data[kgrid00];
			v2[0] = -2.0 * dx / mtodeglon;
			v2[1] = 2.0 * dy / mtodeglat;
			v2[2] = data[kgrid01] - data[kgrid10];
			v[0] = v1[1] * v2[2] - v2[1] * v1[2];
			v[1] = v2[0] * v1[2] - v1[0] * v2[2];
			v[2] = v1[0] * v2[1] - v2[0] * v1[1];
			const double vv = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
			v[0] /= vv;
			v[1] /= vv;
			v[2] /= vv;
		}
		else {
			v[0] = 0.0;
			v[1] = 0.0;
			v[2] = 1.0;
		}

		/* angle between look vector and surface normal is the acos(r dot v) */
		*incidence = RTD * acos(r[0] * v[0] + r[1] * v[1] + r[2] * v[2]);
		if (acrosstrack < 0.0)
			*incidence = -*incidence;

		/* look vector and normal in the across track (starboard, up) and
		   along track (forward, up) vertical planes */
		const double r_stbd = r[0] * headingy - r[1] * headingx;
		const double r_fwd = r[0] * headingx + r[1] * headingy;
		const double v_stbd = v[0] * headingy - v[1] * headingx;
		const double v_fwd = v[0] * headingx + v[1] * headingy;
		*slope_across = RTD * atan2(v_stbd, v[2]);
		*slope_along = RTD * atan2(v_fwd, v[2]);
		*incidence_across = RTD * atan2(-r_stbd, r[2]) + *slope_across;
		*incidence_along = RTD * atan2(-r_fwd, r[2]) + *slope_along;
	}
	else {
		if (data != NULL && ix >= 0 && ix < n_columns && jy >= 0 && jy < n_rows && data[kgrid] > nodatavalue) {
			*depth = -data[kgrid];
			*depth_found = true;
		}
		status = MB_FAILURE;
		*error = MB_ERROR_NOT_ENOUGH_DATA;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       incidence:        %f\n", *incidence);
		fprintf(stderr, "dbg2       incidence_across: %f\n", *incidence_across);
		fprintf(stderr, "dbg2       incidence_along:  %f\n", *incidence_along);
		fprintf(stderr, "dbg2       depth:            %f\n", *depth);
		fprintf(stderr, "dbg2       depth_found:      %d\n", *depth_found);
		fprintf(stderr, "dbg2       slope_across:     %f\n", *slope_across);
		fprintf(stderr, "dbg2       slope_along:      %f\n", *slope_along);
		fprintf(stderr, "dbg2       range:            %f\n", *range);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Insonified seafloor area of one beam, after the Kongsberg EM technical note
   "Backscattering and Seabed Image Reflectivity" (E. Hammerstad, 2000) and
   X. Lurton, "An Introduction to Underwater Acoustics" (2010):
     beam limited (near normal incidence):
       A = psi_along psi_across R^2 / (cos(phi_along) cos(phi_across))
     pulse limited (oblique incidence):
       A = c tau psi_along R / (2 cos(phi_along) sin(|phi_across|))
   with the beamwidths psi (degrees, -3 dB; along track usually the transmit
   and across track the receive beamwidth), slant range R (m), the incidence
   angles phi on the seafloor in the along and across track vertical planes
   (degrees, from mb_pr_get_incidence_profile() or mb_pr_get_incidence_grid()),
   the effective pulse length tau (s) and the sound speed c (m/s). The smaller
   of the two applies, which changes over where the pulse footprint becomes
   smaller than the beam footprint; regime is 0 for beam limited and 1 for
   pulse limited. */
int mb_pr_get_insonified_area(int verbose, double range, double incidence_across, double incidence_along,
                              double beamwidth_along, double beamwidth_across, double pulse_length, double soundspeed,
                              double *area, int *regime, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       range:            %f\n", range);
		fprintf(stderr, "dbg2       incidence_across: %f\n", incidence_across);
		fprintf(stderr, "dbg2       incidence_along:  %f\n", incidence_along);
		fprintf(stderr, "dbg2       beamwidth_along:  %f\n", beamwidth_along);
		fprintf(stderr, "dbg2       beamwidth_across: %f\n", beamwidth_across);
		fprintf(stderr, "dbg2       pulse_length:     %g\n", pulse_length);
		fprintf(stderr, "dbg2       soundspeed:       %f\n", soundspeed);
	}

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	*area = 0.0;
	*regime = 0;

	const double cos_along = cos(DTR * incidence_along);
	const double cos_across = cos(DTR * incidence_across);
	const double sin_across = fabs(sin(DTR * incidence_across));
	if (range <= 0.0 || beamwidth_along <= 0.0 || beamwidth_across <= 0.0 || fabs(incidence_along) >= 90.0 ||
	    fabs(incidence_across) >= 90.0) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_PARAMETER;
	}
	else {
		*area = DTR * beamwidth_along * DTR * beamwidth_across * range * range / (cos_along * cos_across);
		if (pulse_length > 0.0 && soundspeed > 0.0 && sin_across > 0.0) {
			const double area_pulse = soundspeed * pulse_length * DTR * beamwidth_along * range / (2.0 * cos_along * sin_across);
			if (area_pulse < *area) {
				*area = area_pulse;
				*regime = 1;
			}
		}
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       area:             %f\n", *area);
		fprintf(stderr, "dbg2       regime:           %d\n", *regime);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Seafloor geometry of one beam or pixel for mb_pr_get_bs_levels(): the
   incidence angles, slant range and depth from the topography grid when the
   slope mode asks for it and the grid covers the footprint, else from the swath
   profile, else for a flat seafloor at the sonar altitude. */
static void mb_pr_bs_geometry(int verbose, const struct mb_pr_bs_geometry_struct *geometry, double acrosstrack,
                              double alongtrack, double *incidence_across, double *incidence_along, double *range) {
	int error = MB_ERROR_NO_ERROR;
	double incidence, depth, slope_across, slope_along;
	bool depth_found = false;
	const bool use_grid = geometry->grid_data != NULL &&
	                      (geometry->slope_mode == MBP_AMPCORR_USETOPO || geometry->slope_mode == MBP_AMPCORR_USETOPOSLOPE);
	if (use_grid) {
		double mtodeglon, mtodeglat;
		mb_coor_scale(verbose, geometry->navlat, &mtodeglon, &mtodeglat);
		if (mb_pr_get_incidence_grid(verbose, acrosstrack, alongtrack, geometry->sensordepth, geometry->navlon, geometry->navlat,
		                             mtodeglon, mtodeglat, sin(DTR * geometry->heading), cos(DTR * geometry->heading),
		                             geometry->grid_n_columns, geometry->grid_n_rows, geometry->grid_xmin,
		                             geometry->grid_ymin, geometry->grid_dx, geometry->grid_dy, geometry->grid_nodatavalue,
		                             geometry->grid_data, geometry->slope_mode == MBP_AMPCORR_USETOPOSLOPE, &incidence,
		                             incidence_across, incidence_along, &depth, &depth_found, &slope_across, &slope_along,
		                             range, &error) == MB_SUCCESS)
			return;
	}
	double slope = 0.0;
	depth = 0.0;
	if (geometry->ndepths > 1 &&
	    mb_pr_get_bathyslope(verbose, geometry->ndepths, geometry->depths, geometry->depthacrosstrack, geometry->nslopes,
	                         geometry->slopes, geometry->slopeacrosstrack, acrosstrack, &depth, &slope, &error) != MB_SUCCESS) {
		depth = 0.0;
		slope = 0.0;
	}
	if (depth - geometry->sensordepth <= 0.0) {
		depth = geometry->altitude + geometry->sensordepth;
		slope = 0.0;
	}
	mb_pr_get_incidence_profile(verbose, acrosstrack, alongtrack, depth - geometry->sensordepth, slope,
	                            geometry->slope_mode != MBP_AMPCORR_IGNORESLOPE, incidence_across, incidence_along,
	                            &slope_across, range, &error);
}
/*--------------------------------------------------------------------*/
/* The sonar's angle model to be removed from a value: Lambert's law flattening
   with the vertical range at nadir range_nadir (0: not removed), and the
   normal incidence correction from bs_normal to bs_oblique up to the crossover
   angle at range range_normal / cos(crossover_angle) (crossover_angle 0: not removed).
   With sign -1 the same terms are put back instead, for values whose gain already
   removed the model while it is to be kept. */
struct mb_pr_angle_model {
	double range_nadir;
	double bs_normal;
	double bs_oblique;
	double crossover_angle;
	double range_normal;
	double sign;
};
/*--------------------------------------------------------------------*/
/* Reduce one beam or pixel value carrying the sonar gain tvg to backscattering
   strength for mb_pr_get_bs_levels(); returns false (value unchanged) when the
   value, gain or geometry does not allow it. When the format records no gain
   (tvg not finite) but gives the range to normal incidence range_flat (> 0), the
   gain is Kongsberg's flat seafloor law 40 log R + 2 alpha R - 10 log A_flat, with
   A_flat for the angle acos(range_flat / R) from the vertical, as the sonar
   assumes; with the same range and absorption as the reduction this changes the
   value by 10 log(A_flat / A_true). The sonar's gain holds the absorption it
   logged (absorption); the range loss applied instead uses absorption_use when it
   is finite (an absorption from a CTD cast), else the logged one. */
static bool mb_pr_bs_level_one(int verbose, const struct mb_pr_bs_geometry_struct *geometry, double beamwidth_along,
                               double beamwidth_across, double soundspeed, bool gain_range, double tvg, double range_flat,
                               double absorption, double absorption_use, double pulse_length, double rx_angle,
                               double acrosstrack,
                               double alongtrack, const struct mb_pr_angle_model *model, double *value) {
	if (!isfinite(*value) || !(isfinite(tvg) || range_flat > 0.0))
		return false;
	double incidence_across, incidence_along, range;
	mb_pr_bs_geometry(verbose, geometry, acrosstrack, alongtrack, &incidence_across, &incidence_along, &range);
	/* the slope between noisy soundings can turn the seafloor away from the sonar, which gives no
	   area: a value that holds the gain and source level of the sonar (gain_range) is then reduced
	   as on a flat seafloor, as it would stand far above all others */
	if (gain_range && !(fabs(incidence_across) < 90.0)) {
		struct mb_pr_bs_geometry_struct flat = *geometry;
		flat.slope_mode = MBP_AMPCORR_IGNORESLOPE;
		mb_pr_bs_geometry(verbose, &flat, acrosstrack, alongtrack, &incidence_across, &incidence_along, &range);
	}
	if (!(range > 0.0))
		return false;
	double across = beamwidth_across;
	if (isfinite(rx_angle) && fabs(rx_angle) < 85.0)
		across = beamwidth_across / cos(DTR * rx_angle);
	double area;
	int regime;
	int error = MB_ERROR_NO_ERROR;
	if (mb_pr_get_insonified_area(verbose, range, incidence_across, incidence_along, beamwidth_along, across,
	                              isfinite(pulse_length) ? pulse_length : 0.0, soundspeed, &area, &regime,
	                              &error) != MB_SUCCESS || !(area > 0.0))
		return false;
	if (!isfinite(tvg)) {
		double area_flat;
		if (mb_pr_get_insonified_area(verbose, range, RTD * acos(MIN(range_flat / range, 1.0)), 0.0, beamwidth_along,
		                              across, isfinite(pulse_length) ? pulse_length : 0.0, soundspeed, &area_flat, &regime,
		                              &error) != MB_SUCCESS || !(area_flat > 0.0))
			return false;
		tvg = 40.0 * log10(range) + (isfinite(absorption) ? 2.0 * absorption * range / 1000.0 : 0.0) -
		      10.0 * log10(area_flat);
	}
	const double absorption_loss = isfinite(absorption_use) ? absorption_use : absorption;
	*value = *value - tvg + 40.0 * log10(range) +
	         (isfinite(absorption_loss) ? 2.0 * absorption_loss * range / 1000.0 : 0.0) - 10.0 * log10(area);
	/* the sonar's Lambert's law flattening, 20 log10(RI / R) with RI the vertical range at nadir */
	if (model->range_nadir > 0.0)
		*value += model->sign * 20.0 * log10(MIN(model->range_nadir / range, 1.0));
	/* the sonar's normal incidence correction: Kongsberg lowers the level from BSN at
	   the range to normal incidence Rn to BSO at the crossover range Rc = Rn / cos(crossover),
	   linearly in angle near nadir; it is added back as
	   (BSN - BSO) (1 - sqrt((Rf - Rn) / (Rc - Rn))) for Rf < Rc, with Rf the range over a
	   flat seafloor at Rn below the sonar, as the sonar's model assumes (the measured
	   range makes the square root follow depth noise and along-track offsets) */
	if (model->crossover_angle > 0.0 && model->range_normal > 0.0) {
		const double range_crossover = model->range_normal / cos(DTR * model->crossover_angle);
		const double range_flat = sqrt(acrosstrack * acrosstrack + model->range_normal * model->range_normal);
		if (range_flat < range_crossover) {
			const double fraction = (range_flat - model->range_normal) / (range_crossover - model->range_normal);
			*value += model->sign * (model->bs_normal - model->bs_oblique) * (1.0 - sqrt(fraction));
		}
	}
	return true;
}
/*--------------------------------------------------------------------*/
/* Reduce the stored backscatter of one ping to backscattering strength with the
   insonified area of the actual seafloor. The stored values carry a sonar gain
   that includes its own range loss and flat-seafloor area (MB_RADIO_RANGE_LOSS
   and MB_RADIO_AREA_FLAT set in the level state from mb_extract_radiometry())
   and given per beam in tvg (dB). Removing it leaves the received level with
   source level and receiver sensitivity applied; the function then applies its
   own range loss and the insonified area from mb_pr_get_insonified_area():
     level = value - tvg + 40 log10(R) + 2 absorption R / 1000 - 10 log10(A)
   with R the slant range (m), absorption in dB/km and A in m^2, from the
   incidence angles of the seafloor geometry (mb_pr_bs_geometry()). The receive
   beamwidth is widened by 1/cos of the beam's angle to the receive array.
   Beam amplitudes whose state lacks the flat-seafloor gain (Kongsberg kmall with
   lambertsLawApplied 0) are taken from the mean of the beam's sidescan samples
   (ss_mean) instead, which carry the gain. Sidescan pixels take tvg,
   absorption, pulse length and receive angle from the beam nearest across track.
   absorption_use (NULL: none) gives per beam the absorption (dB/km) for the range
   loss in place of the logged one, where it is finite (mb_pr_ctd_absorption_beams());
   the logged absorption still rebuilds a gain the format does not record.
   When remove_lambert is set, values whose state has MB_RADIO_ANGLE_MODEL also
   lose the sonar's Lambert's law flattening: 20 log10(RI / R) is added, RI being
   the vertical range at nadir as the sonar uses it (Kongsberg EM technical note).
   When the ping also gives BSN (bs_normal), BSO (bs_oblique) and the crossover
   angle, the sonar's normal incidence correction is removed too: within the
   crossover angle the sonar lowers the level from BSN towards BSO, and
   (BSN - BSO) (1 - sqrt((Rf - Rn) / (Rc - Rn))) is added for Rf < Rc, with Rn the
   range to normal incidence (range_normal, or RI when it is not recorded),
   Rc = Rn / cos(crossover) and Rf the range over a flat seafloor at Rn below the
   sonar at the value's acrosstrack distance. Without them only Lambert's law is
   removed.
   The model is in the recorded gain itself when the beam amplitude's own state
   has MB_RADIO_ANGLE_MODEL and a gain is recorded (tvg finite): Kongsberg kmall
   with lambertsLawApplied 1, where TVG_dB holds Lambert's law and the normal
   incidence correction (Kongsberg EMdgmFormat Rev J; EM712, EM2040, EM304 data,
   December 2026), for the beam amplitudes and the sidescan samples alike.
   Removing that gain removes the model, so it is not removed again; when
   remove_lambert is not set, the same terms are put back, so that the values
   keep the sonar's flattening as those of pings without it in the gain do. Once the
   amplitudes are reduced their state has lost MB_RADIO_ANGLE_MODEL, and
   MB_RADIO_GAIN_MODEL says the same for sidescan still to be reduced. With
   lambertsLawApplied 0 TVG_dB holds neither Lambert's law nor the area, and the
   seabed image samples (and ss_mean) carry the flattening on top. Values that cannot be
   reduced are left as they are and not counted; values whose state already has
   MB_RADIO_AREA_TRUE are not reduced again. The new
   states keep the source level, receiver sensitivity and calibration bits and
   set MB_RADIO_RANGE_LOSS and MB_RADIO_AREA_TRUE.
   A state with MB_RADIO_GAIN_RANGE in place of RANGE_LOSS and AREA_FLAT (R2Sonic
   GSF) says that tvg is the sonar's time varying gain plus its source level, with no
   area: the values are reduced in the same way, on a flat seafloor where the slope
   turns it away from the sonar, and their new state also sets
   MB_RADIO_SOURCE_LEVEL. */
int mb_pr_get_bs_levels(int verbose, const struct mb_pr_bs_geometry_struct *geometry, double beamwidth_along,
                        double beamwidth_across, double soundspeed, bool remove_lambert, double bs_normal, double bs_oblique,
                        double crossover_angle, double range_normal, int amp_state, int ss_state, int nbeams,
                        const char *beamflag, const double *bathacrosstrack, const double *bathalongtrack, double *amp,
                        const double *tvg, const double *absorption, const double *absorption_use,
                        const double *pulse_length, const double *rx_angle, const double *ss_mean, int npixels,
                        double *ss, const double *ssacrosstrack, const double *ssalongtrack, int *amp_state_new,
                        int *ss_state_new, int *namp_reduced, int *nss_reduced, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       slope_mode:       %d\n", geometry->slope_mode);
		fprintf(stderr, "dbg2       sensordepth:      %f\n", geometry->sensordepth);
		fprintf(stderr, "dbg2       altitude:         %f\n", geometry->altitude);
		fprintf(stderr, "dbg2       beamwidth_along:  %f\n", beamwidth_along);
		fprintf(stderr, "dbg2       beamwidth_across: %f\n", beamwidth_across);
		fprintf(stderr, "dbg2       soundspeed:       %f\n", soundspeed);
		fprintf(stderr, "dbg2       remove_lambert:   %d\n", remove_lambert);
		fprintf(stderr, "dbg2       amp_state:        0x%x\n", amp_state);
		fprintf(stderr, "dbg2       ss_state:         0x%x\n", ss_state);
		fprintf(stderr, "dbg2       nbeams:           %d\n", nbeams);
		fprintf(stderr, "dbg2       npixels:          %d\n", npixels);
	}

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	*namp_reduced = 0;
	*nss_reduced = 0;
	*amp_state_new = amp_state;
	*ss_state_new = ss_state;
	const int keep = MB_RADIO_SOURCE_LEVEL | MB_RADIO_RX_SENSITIVITY | MB_RADIO_CALIBRATION | MB_RADIO_BEAM_PATTERN;
	const int gain_flat = MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_FLAT;
	const bool amp_has_gain = ((amp_state & gain_flat) == gain_flat || (amp_state & MB_RADIO_GAIN_RANGE)) &&
	                          !(amp_state & MB_RADIO_AREA_TRUE);
	const bool ss_has_gain = ((ss_state & gain_flat) == gain_flat || (ss_state & MB_RADIO_GAIN_RANGE)) &&
	                         !(ss_state & MB_RADIO_AREA_TRUE);
	/* a recorded gain that holds the source level (MB_RADIO_GAIN_RANGE) removes it too */
	const int amp_gain_sl = ((amp_has_gain ? amp_state : ss_state) & MB_RADIO_GAIN_RANGE) ? MB_RADIO_SOURCE_LEVEL : 0;
	const int ss_gain_sl = (ss_has_gain && (ss_state & MB_RADIO_GAIN_RANGE)) ? MB_RADIO_SOURCE_LEVEL : 0;
	/* amplitudes already reduced are kept, also when the sidescan was made anew and is not reduced */
	const bool amp_reduce = amp_has_gain || (ss_has_gain && !(amp_state & MB_RADIO_AREA_TRUE));

	/* the sonar's angle model is in the recorded gain (see above) */
	bool gain_has_model = false;
	if (((amp_state & MB_RADIO_ANGLE_MODEL) && amp_has_gain) || (amp_state & MB_RADIO_GAIN_MODEL))
		for (int i = 0; i < nbeams && !gain_has_model; i++)
			gain_has_model = isfinite(tvg[i]);

	/* vertical range at nadir for the removal of the sonar's Lambert's law flattening */
	double range_nadir = 0.0;
	if (remove_lambert || gain_has_model) {
		double depth_nadir = 0.0;
		double slope_nadir = 0.0;
		int nadir_error = MB_ERROR_NO_ERROR;
		if (geometry->ndepths > 1 &&
		    mb_pr_get_bathyslope(verbose, geometry->ndepths, geometry->depths, geometry->depthacrosstrack, geometry->nslopes,
		                         geometry->slopes, geometry->slopeacrosstrack, 0.0, &depth_nadir, &slope_nadir,
		                         &nadir_error) == MB_SUCCESS)
			range_nadir = depth_nadir - geometry->sensordepth;
		if (range_nadir <= 0.0)
			range_nadir = geometry->altitude;
	}
	/* the model terms: removed (sign 1) from values carrying the model, or put back
	   (sign -1) into values whose gain removed it while it is to be kept */
	struct mb_pr_angle_model terms = {0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
	if ((remove_lambert || gain_has_model) && range_nadir > 0.0) {
		terms.range_nadir = range_nadir;
		if (isfinite(bs_normal) && isfinite(bs_oblique) && isfinite(crossover_angle) && crossover_angle > 0.0 &&
		    crossover_angle < 90.0) {
			terms.bs_normal = bs_normal;
			terms.bs_oblique = bs_oblique;
			terms.crossover_angle = crossover_angle;
			terms.range_normal = (isfinite(range_normal) && range_normal > 0.0) ? range_normal : range_nadir;
		}
	}
	const struct mb_pr_angle_model no_model = {0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
	const struct mb_pr_angle_model model = remove_lambert ? terms : no_model;
	struct mb_pr_angle_model restore_model = terms;
	restore_model.sign = -1.0;

	/* range to normal incidence of the sonar's flat seafloor law, for formats
	   that record no gain per beam (see mb_pr_bs_level_one()) */
	const double range_flat = (isfinite(range_normal) && range_normal > 0.0) ? range_normal : 0.0;
	const struct mb_pr_angle_model *amp_model =
	    (amp_has_gain ? (amp_state & MB_RADIO_ANGLE_MODEL) : (ss_state & MB_RADIO_ANGLE_MODEL)) ? &model : &no_model;
	const struct mb_pr_angle_model *ss_model = (ss_state & MB_RADIO_ANGLE_MODEL) ? &model : &no_model;
	/* values whose recorded gain holds the model: nothing to remove, or the model put back
	   (the flat-seafloor law of formats without a gain never holds it) */
	const struct mb_pr_angle_model *gain_model = remove_lambert ? &no_model : &restore_model;


	/* beam amplitudes */
	if (beamwidth_along > 0.0 && beamwidth_across > 0.0 && amp_reduce) {
		for (int i = 0; i < nbeams; i++) {
			if (!mb_beam_ok(beamflag[i]))
				continue;
			double value = amp_has_gain ? amp[i] : ss_mean[i];
			if (mb_pr_bs_level_one(verbose, geometry, beamwidth_along, beamwidth_across, soundspeed, amp_gain_sl != 0,
			                       tvg[i], range_flat,
			                       absorption[i], absorption_use != NULL ? absorption_use[i] : NAN, pulse_length[i],
			                       rx_angle[i], bathacrosstrack[i], bathalongtrack[i],
			                       gain_has_model && isfinite(tvg[i]) ? gain_model : amp_model, &value)) {
				amp[i] = value;
				(*namp_reduced)++;
			}
		}
		if (*namp_reduced > 0)
			/* the mean samples have not had the beam pattern table subtracted */
			*amp_state_new = (amp_state & (amp_has_gain ? keep : keep & ~MB_RADIO_BEAM_PATTERN)) | amp_gain_sl |
			                 MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_TRUE;
	}

	/* sidescan pixels: gain and acquisition values of the beam nearest across track */
	if (beamwidth_along > 0.0 && beamwidth_across > 0.0 && ss_has_gain && nbeams > 0) {
		for (int j = 0; j < npixels; j++) {
			if (ss[j] <= MB_SIDESCAN_NULL)
				continue;
			int inearest = -1;
			double dmin = 0.0;
			for (int i = 0; i < nbeams; i++) {
				if (mb_beam_ok(beamflag[i]) && (isfinite(tvg[i]) || range_flat > 0.0)) {
					const double d = fabs(bathacrosstrack[i] - ssacrosstrack[j]);
					if (inearest < 0 || d < dmin) {
						inearest = i;
						dmin = d;
					}
				}
			}
			if (inearest < 0)
				continue;
			double value = ss[j];
			if (mb_pr_bs_level_one(verbose, geometry, beamwidth_along, beamwidth_across, soundspeed, ss_gain_sl != 0,
			                       tvg[inearest], range_flat, absorption[inearest],
			                       absorption_use != NULL ? absorption_use[inearest] : NAN, pulse_length[inearest],
			                       rx_angle[inearest],
			                       ssacrosstrack[j], ssalongtrack[j],
			                       gain_has_model && isfinite(tvg[inearest]) ? gain_model : ss_model, &value)) {
				ss[j] = value;
				(*nss_reduced)++;
			}
		}
		if (*nss_reduced > 0)
			*ss_state_new = (ss_state & keep) | ss_gain_sl | MB_RADIO_RANGE_LOSS | MB_RADIO_AREA_TRUE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       amp_state_new:    0x%x\n", *amp_state_new);
		fprintf(stderr, "dbg2       ss_state_new:     0x%x\n", *ss_state_new);
		fprintf(stderr, "dbg2       namp_reduced:     %d\n", *namp_reduced);
		fprintf(stderr, "dbg2       nss_reduced:      %d\n", *nss_reduced);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Seafloor incidence angles and slant range of a beam or pixel as used by
   mb_pr_get_bs_levels() (see mb_pr_bs_geometry()). */
int mb_pr_get_bs_incidence(int verbose, const struct mb_pr_bs_geometry_struct *geometry, double acrosstrack,
                           double alongtrack, double *incidence_across, double *incidence_along, double *range,
                           int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       acrosstrack:      %f\n", acrosstrack);
		fprintf(stderr, "dbg2       alongtrack:       %f\n", alongtrack);
	}

	mb_pr_bs_geometry(verbose, geometry, acrosstrack, alongtrack, incidence_across, incidence_along, range);
	*error = MB_ERROR_NO_ERROR;
	const int status = MB_SUCCESS;

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       incidence_across: %f\n", *incidence_across);
		fprintf(stderr, "dbg2       incidence_along:  %f\n", *incidence_along);
		fprintf(stderr, "dbg2       range:            %f\n", *range);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Generic Seafloor Acoustic Backscatter model (GSAB; Lamarche, Lurton, Verdier
   and Augustin, 2011, Continental Shelf Research 31: S93-S109, equation 3): a
   Gaussian for the specular regime (level A, angular extent B), a powered cosine
   for the oblique plateau and fall-off (Lambert reference C, decrement D; D = 1
   for Lommel-Seeliger's law, 2 for Lambert's) and a second Gaussian for the
   transitory regime (level E, angular extent F), added as intensities:
     BS(theta) = 10 log10(A exp(-theta^2/(2 B^2)) + C cos^D(theta) + E exp(-theta^2/(2 F^2)))
   gsab = {A, B, C, D, E, F} with A, C, E as linear intensities (the paper
   quotes them as 10 log10 values in dB), theta (incidence angle from the
   vertical), B and F in degrees. */
double mb_pr_gsab(const double *gsab, double theta) {
	const double c = cos(DTR * MIN(fabs(theta), 89.9));
	const double sum = gsab[0] * exp(-theta * theta / (2.0 * gsab[1] * gsab[1])) + gsab[2] * pow(c, gsab[3]) +
	                   gsab[4] * exp(-theta * theta / (2.0 * gsab[5] * gsab[5]));
	return (sum > 0.0 ? 10.0 * log10(sum) : -999.0);
}
/*--------------------------------------------------------------------*/
/* GSAB parameters from the fit parameters q = {ln A, ln B, ln C, D, ln E, ln F},
   which keep A, B, C, E, F positive */
static void mb_pr_gsab_from_q(const double *q, double *gsab) {
	gsab[0] = exp(q[0]);
	gsab[1] = exp(q[1]);
	gsab[2] = exp(q[2]);
	gsab[3] = q[3];
	gsab[4] = exp(q[4]);
	gsab[5] = exp(q[5]);
}
/*--------------------------------------------------------------------*/
static double mb_pr_gsab_sse(const double *q, int n, const double *angle, const double *level, const double *weight) {
	double gsab[MB_PR_GSAB_NPAR];
	mb_pr_gsab_from_q(q, gsab);
	double sse = 0.0;
	for (int i = 0; i < n; i++) {
		const double r = level[i] - mb_pr_gsab(gsab, angle[i]);
		sse += weight[i] * r * r;
	}
	return (sse);
}
/*--------------------------------------------------------------------*/
/* Solve the n x n system a x = b (n <= MB_PR_GSAB_NPAR) by Gaussian elimination
   with partial pivoting; returns false if singular */
static bool mb_pr_gsab_solve(int n, double a[MB_PR_GSAB_NPAR][MB_PR_GSAB_NPAR], double *b, double *x) {
	for (int k = 0; k < n; k++) {
		int ip = k;
		for (int i = k + 1; i < n; i++)
			if (fabs(a[i][k]) > fabs(a[ip][k]))
				ip = i;
		if (fabs(a[ip][k]) < 1.0e-300)
			return false;
		if (ip != k) {
			for (int j = 0; j < n; j++) {
				const double t = a[k][j];
				a[k][j] = a[ip][j];
				a[ip][j] = t;
			}
			const double t = b[k];
			b[k] = b[ip];
			b[ip] = t;
		}
		for (int i = k + 1; i < n; i++) {
			const double f = a[i][k] / a[k][k];
			for (int j = k; j < n; j++)
				a[i][j] -= f * a[k][j];
			b[i] -= f * b[k];
		}
	}
	for (int i = n - 1; i >= 0; i--) {
		double sum = b[i];
		for (int j = i + 1; j < n; j++)
			sum -= a[i][j] * x[j];
		x[i] = sum / a[i][i];
	}
	return true;
}
/*--------------------------------------------------------------------*/
/* Levenberg-Marquardt fit of the GSAB parameters to n points of level (dB)
   against incidence angle (degrees) with weights, from several starting points
   derived from the data; gsab returns {A, B, C, D, E, F} and rms the weighted
   rms residual (dB). */
int mb_pr_fit_gsab(int verbose, int n, const double *angle, const double *level, const double *weight, double *gsab,
                   double *rms, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       n:                %d\n", n);
		for (int i = 0; i < n; i++)
			fprintf(stderr, "dbg2       %d angle:%f level:%f weight:%f\n", i, angle[i], level[i], weight[i]);
	}

	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	*rms = 0.0;
	double wsum = 0.0;
	for (int i = 0; i < n; i++)
		wsum += weight[i];
	if (n < MB_PR_GSAB_NPAR || wsum <= 0.0) {
		status = MB_FAILURE;
		*error = MB_ERROR_NOT_ENOUGH_DATA;
	}
	else {
		/* levels near normal incidence and at oblique incidence for the starting points */
		double l0 = 0.0, w0 = 0.0, lc = 0.0, wc = 0.0;
		for (int i = 0; i < n; i++) {
			if (fabs(angle[i]) < 5.0) {
				l0 += weight[i] * level[i];
				w0 += weight[i];
			}
			if (fabs(angle[i]) >= 30.0 && fabs(angle[i]) <= 50.0) {
				lc += weight[i] * level[i];
				wc += weight[i];
			}
		}
		if (wc <= 0.0) {
			for (int i = 0; i < n; i++) {
				lc += weight[i] * level[i];
				wc += weight[i];
			}
		}
		lc /= wc;
		const double c0 = pow(10.0, lc / 10.0) / (cos(DTR * 40.0) * cos(DTR * 40.0));
		const double a0 = w0 > 0.0 ? MAX(pow(10.0, (l0 / w0) / 10.0) - c0, 0.01 * c0) : c0;
		const double b_start[3] = {2.0, 5.0, 10.0};
		const double f_start[2] = {12.0, 25.0};
		const double d_start[2] = {1.0, 3.0};
		double best_sse = -1.0;
		double best_q[MB_PR_GSAB_NPAR] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
		for (int ib = 0; ib < 3; ib++)
			for (int jf = 0; jf < 2; jf++)
				for (int kd = 0; kd < 2; kd++) {
					double q[MB_PR_GSAB_NPAR] = {log(a0), log(b_start[ib]), log(c0), d_start[kd], log(0.3 * c0),
					                             log(f_start[jf])};
					double sse = mb_pr_gsab_sse(q, n, angle, level, weight);
					double lambda = 1.0e-3;
					for (int iter = 0; iter < 200; iter++) {
						/* Jacobian of the residuals by finite differences */
						double jtj[MB_PR_GSAB_NPAR][MB_PR_GSAB_NPAR];
						double jtr[MB_PR_GSAB_NPAR];
						memset(jtj, 0, sizeof(jtj));
						memset(jtr, 0, sizeof(jtr));
						double gsab0[MB_PR_GSAB_NPAR];
						mb_pr_gsab_from_q(q, gsab0);
						for (int i = 0; i < n; i++) {
							const double f0 = mb_pr_gsab(gsab0, angle[i]);
							double jrow[MB_PR_GSAB_NPAR];
							for (int j = 0; j < MB_PR_GSAB_NPAR; j++) {
								double qq[MB_PR_GSAB_NPAR];
								memcpy(qq, q, sizeof(qq));
								qq[j] += 1.0e-6;
								double gsab1[MB_PR_GSAB_NPAR];
								mb_pr_gsab_from_q(qq, gsab1);
								jrow[j] = (mb_pr_gsab(gsab1, angle[i]) - f0) / 1.0e-6;
							}
							const double r = level[i] - f0;
							for (int j = 0; j < MB_PR_GSAB_NPAR; j++) {
								jtr[j] += weight[i] * jrow[j] * r;
								for (int k = 0; k < MB_PR_GSAB_NPAR; k++)
									jtj[j][k] += weight[i] * jrow[j] * jrow[k];
							}
						}
						bool improved = false;
						for (int tries = 0; tries < 10 && !improved; tries++) {
							double a[MB_PR_GSAB_NPAR][MB_PR_GSAB_NPAR];
							double b[MB_PR_GSAB_NPAR];
							double dq[MB_PR_GSAB_NPAR];
							for (int j = 0; j < MB_PR_GSAB_NPAR; j++) {
								for (int k = 0; k < MB_PR_GSAB_NPAR; k++)
									a[j][k] = jtj[j][k];
								a[j][j] += lambda * MAX(jtj[j][j], 1.0e-12);
								b[j] = jtr[j];
							}
							if (!mb_pr_gsab_solve(MB_PR_GSAB_NPAR, a, b, dq)) {
								lambda *= 10.0;
								continue;
							}
							double qn[MB_PR_GSAB_NPAR];
							for (int j = 0; j < MB_PR_GSAB_NPAR; j++)
								qn[j] = q[j] + dq[j];
							qn[3] = MIN(MAX(qn[3], 0.0), 20.0);
							/* levels A, C, E not below -100 dB: a term the data do not need is
							   then negligible but stays finite */
							qn[0] = MAX(qn[0], log(MB_PR_GSAB_LEVEL_MIN));
							qn[2] = MAX(qn[2], log(MB_PR_GSAB_LEVEL_MIN));
							qn[4] = MAX(qn[4], log(MB_PR_GSAB_LEVEL_MIN));
							qn[1] = MIN(MAX(qn[1], log(0.1)), log(90.0));
							qn[5] = MIN(MAX(qn[5], log(0.1)), log(90.0));
							const double ssen = mb_pr_gsab_sse(qn, n, angle, level, weight);
							if (isfinite(ssen) && ssen < sse) {
								const double change = sse - ssen;
								memcpy(q, qn, sizeof(qn));
								sse = ssen;
								lambda = MAX(lambda / 10.0, 1.0e-12);
								improved = true;
								if (change < 1.0e-10 * MAX(sse, 1.0e-12))
									iter = 200;
							}
							else
								lambda *= 10.0;
						}
						if (!improved)
							break;
					}
					if (best_sse < 0.0 || sse < best_sse) {
						best_sse = sse;
						memcpy(best_q, q, sizeof(q));
					}
				}
		mb_pr_gsab_from_q(best_q, gsab);
		*rms = sqrt(best_sse / wsum);

		/* the specular Gaussian (A, B) is the only one, or the narrower one,
		   the transitory Gaussian (E, F) the wider one (Lamarche et al., 2011);
		   swapping them leaves the curve unchanged */
		const bool a_absent = gsab[0] <= 10.0 * MB_PR_GSAB_LEVEL_MIN;
		const bool e_absent = gsab[4] <= 10.0 * MB_PR_GSAB_LEVEL_MIN;
		if ((a_absent && !e_absent) || (!a_absent && !e_absent && gsab[1] > gsab[5])) {
			double t = gsab[0];
			gsab[0] = gsab[4];
			gsab[4] = t;
			t = gsab[1];
			gsab[1] = gsab[5];
			gsab[5] = t;
		}

		/* two Gaussians of the same width are one: the four-parameter form of
		   GSAB (Lamarche et al., 2011, equation 2), with the transitory term at
		   its lower limit; the curve is unchanged within the rounding */
		if (gsab[4] > MB_PR_GSAB_LEVEL_MIN && gsab[5] - gsab[1] < 0.05 * gsab[5]) {
			gsab[1] = (gsab[0] * gsab[1] + gsab[4] * gsab[5]) / (gsab[0] + gsab[4]);
			gsab[0] += gsab[4];
			gsab[4] = MB_PR_GSAB_LEVEL_MIN;
		}
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		if (status == MB_SUCCESS)
			fprintf(stderr, "dbg2       gsab:             %g %g %g %g %g %g\n", gsab[0], gsab[1], gsab[2], gsab[3],
			        gsab[4], gsab[5]);
		fprintf(stderr, "dbg2       rms:              %f\n", *rms);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Beam pattern residual tables: per key (transmit sector, frequency rounded to
   100 Hz and pulse length rounded to 0.1 ms, or one key for all beams) the mean
   residual between the backscatter and the seafloor's angular response in bins
   of the beam angle relative to the receive array, from -90 to +90 degrees. */
static void mb_pr_bspattern_round_key(const struct mb_pr_bspattern_struct *pattern, int *sector, double *frequency,
                                      double *pulse_length) {
	if (pattern->key_mode == MB_PR_BSPATTERN_KEY_ANGLE || *sector < 0 || !isfinite(*frequency) ||
	    !isfinite(*pulse_length)) {
		*sector = -1;
		*frequency = 0.0;
		*pulse_length = 0.0;
	}
	else {
		*frequency = 100.0 * floor(*frequency / 100.0 + 0.5);
		*pulse_length = 0.0001 * floor(*pulse_length / 0.0001 + 0.5);
	}
}
static int mb_pr_bspattern_find(const struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                                double pulse_length) {
	for (int k = 0; k < pattern->nkeys; k++)
		if (pattern->key[k].sector == sector && fabs(pattern->key[k].frequency - frequency) < 1.0 &&
		    fabs(pattern->key[k].pulse_length - pulse_length) < 1.0e-6)
			return k;
	return -1;
}
/* The key a beam without a key of its own uses: the key of the same transmit
   sector with the nearest pulse length, then the nearest frequency (sonar modes
   dropped from the table by mbbackpattern, or not in its reference data). */
static int mb_pr_bspattern_find_nearest(const struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                                        double pulse_length) {
	int knearest = -1;
	for (int k = 0; k < pattern->nkeys; k++) {
		if (pattern->key[k].sector != sector)
			continue;
		if (knearest < 0)
			knearest = k;
		else {
			const double dp = fabs(pattern->key[k].pulse_length - pulse_length);
			const double dpn = fabs(pattern->key[knearest].pulse_length - pulse_length);
			if (dp < dpn - 1.0e-6 || (dp < dpn + 1.0e-6 && fabs(pattern->key[k].frequency - frequency) <
			                                                  fabs(pattern->key[knearest].frequency - frequency)))
				knearest = k;
		}
	}
	return knearest;
}
static int mb_pr_bspattern_new_key(int verbose, struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                                   double pulse_length, int *error) {
	if (pattern->nkeys >= MB_PR_BSPATTERN_KEYS_MAX) {
		*error = MB_ERROR_BAD_PARAMETER;
		return -1;
	}
	struct mb_pr_bspattern_key_struct *key = &pattern->key[pattern->nkeys];
	key->sector = sector;
	key->frequency = frequency;
	key->pulse_length = pulse_length;
	key->sum = NULL;
	key->count = NULL;
	if (mb_mallocd(verbose, __FILE__, __LINE__, pattern->nbins * sizeof(double), (void **)&key->sum, error) != MB_SUCCESS)
		return -1;
	if (mb_mallocd(verbose, __FILE__, __LINE__, pattern->nbins * sizeof(int), (void **)&key->count, error) != MB_SUCCESS) {
		mb_freed(verbose, __FILE__, __LINE__, (void **)&key->sum, error);
		return -1;
	}
	for (int i = 0; i < pattern->nbins; i++) {
		key->sum[i] = 0.0;
		key->count[i] = 0;
	}
	pattern->nkeys++;
	return pattern->nkeys - 1;
}
/*--------------------------------------------------------------------*/
static int mb_pr_compare_int(const void *a, const void *b) {
	const int ia = *(const int *)a;
	const int ib = *(const int *)b;
	return (ia > ib) - (ia < ib);
}
/*--------------------------------------------------------------------*/
/* Incidence angle range in which the reference data are well sampled. At the
   swath edge only some pings reach the outermost angles, and the beams there
   are few and weak; their levels can fall far below the seafloor response and
   would otherwise end up in the table as beam pattern. Starting from the bin
   with the most beams (bin i covers i * dangle to (i + 1) * dangle degrees),
   the range extends over the neighbouring bins while each holds at least
   fraction times the median count of the bins with at least min_count beams. */
int mb_pr_bspattern_incidence_range(int verbose, int nbins, double dangle, const int *count, int min_count,
                                    double fraction, double *angle_min, double *angle_max, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2       nbins:            %d\n", nbins);
		fprintf(stderr, "dbg2       dangle:           %f\n", dangle);
		fprintf(stderr, "dbg2       min_count:        %d\n", min_count);
		fprintf(stderr, "dbg2       fraction:         %f\n", fraction);
	}
	*angle_min = 0.0;
	*angle_max = 0.0;
	const int min_use = MAX(min_count, 1);
	int *used = NULL;
	int status = MB_SUCCESS;
	int nused = 0;
	if (nbins > 0)
		status = mb_mallocd(verbose, __FILE__, __LINE__, nbins * sizeof(int), (void **)&used, error);
	if (status == MB_SUCCESS) {
		int imax = -1;
		for (int i = 0; i < nbins; i++) {
			if (count[i] >= min_use)
				used[nused++] = count[i];
			if (imax < 0 || count[i] > count[imax])
				imax = i;
		}
		if (nused == 0) {
			status = MB_FAILURE;
			*error = MB_ERROR_NOT_ENOUGH_DATA;
		}
		else {
			qsort(used, nused, sizeof(int), mb_pr_compare_int);
			const double median = (nused % 2 == 1) ? used[nused / 2] : 0.5 * (used[nused / 2 - 1] + used[nused / 2]);
			const double threshold = MAX(fraction * median, (double)min_use);
			int ilo = imax;
			int ihi = imax;
			while (ilo > 0 && count[ilo - 1] >= threshold)
				ilo--;
			while (ihi < nbins - 1 && count[ihi + 1] >= threshold)
				ihi++;
			*angle_min = ilo * dangle;
			*angle_max = (ihi + 1) * dangle;
			*error = MB_ERROR_NO_ERROR;
		}
	}
	if (used != NULL) {
		int free_error;
		mb_freed(verbose, __FILE__, __LINE__, (void **)&used, &free_error);
	}
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2       angle_min:        %f\n", *angle_min);
		fprintf(stderr, "dbg2       angle_max:        %f\n", *angle_max);
		fprintf(stderr, "dbg2       error:            %d\n", *error);
		fprintf(stderr, "dbg2       status:           %d\n", status);
	}
	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_init(int verbose, struct mb_pr_bspattern_struct *pattern, int key_mode, double dangle, int min_count,
                         int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2       key_mode:         %d\n", key_mode);
		fprintf(stderr, "dbg2       dangle:           %f\n", dangle);
		fprintf(stderr, "dbg2       min_count:        %d\n", min_count);
	}
	memset(pattern, 0, sizeof(struct mb_pr_bspattern_struct));
	pattern->key_mode = key_mode;
	pattern->dangle = dangle > 0.0 ? dangle : 1.0;
	pattern->nbins = (int)(180.0 / pattern->dangle + 0.5) + 1;
	pattern->min_count = min_count;
	pattern->sonar_calibration = MB_PR_BSPATTERN_SONARCAL_UNKNOWN;
	pattern->incidence_min = 0.0;
	pattern->incidence_max = 90.0;
	pattern->outlier_limit = MB_PR_BSPATTERN_OUTLIER_LIMIT;
	pattern->noutliers = 0;
	pattern->half_rms = -1.0;
	pattern->parity_rms = -1.0;
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_free(int verbose, struct mb_pr_bspattern_struct *pattern, int *error) {
	for (int k = 0; k < pattern->nkeys; k++) {
		mb_freed(verbose, __FILE__, __LINE__, (void **)&pattern->key[k].sum, error);
		mb_freed(verbose, __FILE__, __LINE__, (void **)&pattern->key[k].count, error);
	}
	pattern->nkeys = 0;
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_add(int verbose, struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                        double pulse_length, double rx_angle, double residual, int *error) {
	*error = MB_ERROR_NO_ERROR;
	if (!isfinite(rx_angle) || !isfinite(residual) || fabs(rx_angle) > 90.0)
		return (MB_FAILURE);
	/* beams far from the seafloor response (noise at the swath edge, spikes) are
	   not beam pattern: counted, not added */
	if (pattern->outlier_limit > 0.0 && fabs(residual) > pattern->outlier_limit) {
		pattern->noutliers++;
		return (MB_SUCCESS);
	}
	mb_pr_bspattern_round_key(pattern, &sector, &frequency, &pulse_length);
	int k = mb_pr_bspattern_find(pattern, sector, frequency, pulse_length);
	if (k < 0)
		k = mb_pr_bspattern_new_key(verbose, pattern, sector, frequency, pulse_length, error);
	if (k < 0)
		return (MB_FAILURE);
	const int ibin = (int)floor((rx_angle + 90.0) / pattern->dangle + 0.5);
	if (ibin >= 0 && ibin < pattern->nbins) {
		pattern->key[k].sum[ibin] += residual;
		pattern->key[k].count[ibin]++;
	}
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* Turn the sums into mean residuals (NAN where fewer than min_count beams) and
   remove the overall mean so that the table averages 0 dB over all beams. */
int mb_pr_bspattern_finish(int verbose, struct mb_pr_bspattern_struct *pattern, int *error) {
	double sum = 0.0;
	double n = 0.0;
	for (int k = 0; k < pattern->nkeys; k++)
		for (int i = 0; i < pattern->nbins; i++) {
			if (pattern->key[k].count[i] >= MAX(pattern->min_count, 1)) {
				sum += pattern->key[k].sum[i];
				n += pattern->key[k].count[i];
				pattern->key[k].sum[i] /= pattern->key[k].count[i];
			}
			else
				pattern->key[k].sum[i] = NAN;
		}
	pattern->offset = n > 0.0 ? sum / n : 0.0;
	for (int k = 0; k < pattern->nkeys; k++)
		for (int i = 0; i < pattern->nbins; i++)
			if (isfinite(pattern->key[k].sum[i]))
				pattern->key[k].sum[i] -= pattern->offset;
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s> completed: nkeys:%d offset:%f\n", __func__, pattern->nkeys,
		        pattern->offset);
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* Difference of two finished tables over the bins with a value in both (same key
   and angle): rms about its mean, as the overall mean is removed from each table. */
int mb_pr_bspattern_compare(int verbose, const struct mb_pr_bspattern_struct *table_a,
                            const struct mb_pr_bspattern_struct *table_b, int *nbins, double *rms, int *error) {
	*nbins = 0;
	*rms = 0.0;
	double sum = 0.0;
	double sum2 = 0.0;
	if (table_a->nbins == table_b->nbins && table_a->dangle == table_b->dangle) {
		for (int k = 0; k < table_a->nkeys; k++) {
			const int kb = mb_pr_bspattern_find(table_b, table_a->key[k].sector, table_a->key[k].frequency,
			                                    table_a->key[k].pulse_length);
			if (kb < 0)
				continue;
			for (int i = 0; i < table_a->nbins; i++)
				if (isfinite(table_a->key[k].sum[i]) && isfinite(table_b->key[kb].sum[i])) {
					const double d = table_a->key[k].sum[i] - table_b->key[kb].sum[i];
					sum += d;
					sum2 += d * d;
					(*nbins)++;
				}
		}
	}
	if (*nbins < 2) {
		*error = MB_ERROR_NOT_ENOUGH_DATA;
		return (MB_FAILURE);
	}
	const double mean = sum / *nbins;
	*rms = sqrt(MAX(sum2 / *nbins - mean * mean, 0.0));
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s> completed: nbins:%d rms:%f\n", __func__, *nbins, *rms);
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* Change of the table within the reference data: the difference of the half tables
   beyond the sampling noise (dB rms), -1 if not computed. */
double mb_pr_bspattern_change(const struct mb_pr_bspattern_struct *pattern) {
	if (pattern->half_rms < 0.0 || pattern->parity_rms < 0.0)
		return (-1.0);
	return (sqrt(MAX(pattern->half_rms * pattern->half_rms - pattern->parity_rms * pattern->parity_rms, 0.0)));
}
/*--------------------------------------------------------------------*/
/* Beams of a key (sector, frequency and pulse length as stored in the table) over all
   angle bins, and their mean residual (dB, of the sums while accumulating; NAN without
   beams); 0 if the table has no such key. */
long mb_pr_bspattern_key_beams(const struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                               double pulse_length, double *mean) {
	*mean = NAN;
	const int k = mb_pr_bspattern_find(pattern, sector, frequency, pulse_length);
	if (k < 0)
		return (0);
	long n = 0;
	double sum = 0.0;
	for (int i = 0; i < pattern->nbins; i++) {
		n += pattern->key[k].count[i];
		sum += pattern->key[k].sum[i];
	}
	if (n > 0)
		*mean = sum / n;
	return (n);
}
/*--------------------------------------------------------------------*/
/* Remove key k from the table (before mb_pr_bspattern_finish(), so that the mean
   residual removed is that of the keys kept). */
int mb_pr_bspattern_remove_key(int verbose, struct mb_pr_bspattern_struct *pattern, int k, int *error) {
	*error = MB_ERROR_NO_ERROR;
	if (k < 0 || k >= pattern->nkeys) {
		*error = MB_ERROR_BAD_PARAMETER;
		return (MB_FAILURE);
	}
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s>: key:%d sector:%d frequency:%f pulse:%f\n", __func__, k,
		        pattern->key[k].sector, pattern->key[k].frequency, pattern->key[k].pulse_length);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&pattern->key[k].sum, error);
	mb_freed(verbose, __FILE__, __LINE__, (void **)&pattern->key[k].count, error);
	for (int j = k; j < pattern->nkeys - 1; j++)
		pattern->key[j] = pattern->key[j + 1];
	pattern->nkeys--;
	pattern->key[pattern->nkeys].sum = NULL;
	pattern->key[pattern->nkeys].count = NULL;
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_write(int verbose, const char *file, const char *program, struct mb_pr_bspattern_struct *pattern,
                          int *error) {
	FILE *fp = fopen(file, "w");
	if (fp == NULL) {
		*error = MB_ERROR_OPEN_FAIL;
		return (MB_FAILURE);
	}
	fprintf(fp, "## MB-System backscatter beam pattern table\n");
	fprintf(fp, "## Made by program %s\n", program);
	fprintf(fp, "## MB-system Version %s\n", MB_VERSION);
	fprintf(fp, "## Table format: 1.0.0\n");
	fprintf(fp, "## Residual (dB) of the backscatter against the fitted seafloor angular response (GSAB),\n");
	fprintf(fp, "## per key and bin of the beam angle relative to the receive array (degrees);\n");
	fprintf(fp, "## mbprocess subtracts it (BSPATTERNMODE 1, BSPATTERNFILE)\n");
	fprintf(fp, "# key_mode: %d\n", pattern->key_mode);
	fprintf(fp, "# dangle: %f\n", pattern->dangle);
	fprintf(fp, "# min_count: %d\n", pattern->min_count);
	fprintf(fp, "# bslevel: %d %d %d\n", pattern->bslevel_mode, pattern->bslevel_slope, pattern->bslevel_lambert);
	fprintf(fp, "## Manufacturer calibration in the reference data: 0 none, 1 applied, -1 not known\n");
	fprintf(fp, "# sonar_calibration: %d\n", pattern->sonar_calibration);
	fprintf(fp, "## Incidence angles (deg) of the reference beams used (the sparse swath edge left out)\n");
	fprintf(fp, "# incidence_range: %.2f %.2f\n", pattern->incidence_min, pattern->incidence_max);
	fprintf(fp, "## Beams further than this from the fitted curve (dB) left out of the table: %ld\n", pattern->noutliers);
	fprintf(fp, "# outlier_limit: %.2f\n", pattern->outlier_limit);
	if (pattern->half_rms >= 0.0 && pattern->parity_rms >= 0.0) {
		fprintf(fp, "## Tables from the first and second half of the reference pings differ by (dB rms), and from the\n");
		fprintf(fp, "## alternate blocks of pings (noise): change within the reference data %.2f dB\n", mb_pr_bspattern_change(pattern));
		fprintf(fp, "# half_difference: %.2f %.2f\n", pattern->half_rms, pattern->parity_rms);
	}
	if (pattern->nlocal > 0)
		fprintf(fp, "## Local keys left out (beams from one part of the reference data only): %d\n", pattern->nlocal);
	fprintf(fp, "## GSAB (Lamarche et al., 2011): A (dB) B (deg) C (dB) D E (dB) F (deg)\n");
	fprintf(fp, "# gsab: %.4f %.4f %.4f %.4f %.4f %.4f\n", 10.0 * log10(pattern->gsab[0]), pattern->gsab[1],
	        10.0 * log10(pattern->gsab[2]), pattern->gsab[3], 10.0 * log10(pattern->gsab[4]), pattern->gsab[5]);
	if (pattern->gsab[0] > 10.0 * MB_PR_GSAB_LEVEL_MIN)
		fprintf(fp, "## GSAB descriptors: BS45 %.2f dB, specular-to-oblique contrast (A - C) %.2f dB\n",
		        mb_pr_gsab(pattern->gsab, 45.0), 10.0 * log10(pattern->gsab[0] / pattern->gsab[2]));
	else
		fprintf(fp, "## GSAB descriptors: BS45 %.2f dB, specular-to-oblique contrast (A - C) n/a (no specular term)\n",
		        mb_pr_gsab(pattern->gsab, 45.0));
	fprintf(fp, "# gsab_rms: %f\n", pattern->gsab_rms);
	fprintf(fp, "# offset: %f\n", pattern->offset);
	for (int i = 0; i < pattern->nfit && i < MB_PR_BSPATTERN_FIT_MAX; i++)
		fprintf(fp, "## fit: %7.2f %9.3f %9.3f %9d\n", pattern->fit_angle[i], pattern->fit_level[i],
		        mb_pr_gsab(pattern->gsab, pattern->fit_angle[i]), pattern->fit_count[i]);
	fprintf(fp, "# nkeys: %d\n", pattern->nkeys);
	for (int k = 0; k < pattern->nkeys; k++) {
		fprintf(fp, "# key: %d %.1f %.4f\n", pattern->key[k].sector, pattern->key[k].frequency, pattern->key[k].pulse_length);
		for (int i = 0; i < pattern->nbins; i++)
			if (isfinite(pattern->key[k].sum[i]))
				fprintf(fp, "%8.3f %9.4f %8d\n", -90.0 + i * pattern->dangle, pattern->key[k].sum[i], pattern->key[k].count[i]);
	}
	fprintf(fp, "# end\n");
	fclose(fp);
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_read(int verbose, const char *file, struct mb_pr_bspattern_struct *pattern, int *error) {
	if (verbose >= 2)
		fprintf(stderr, "\ndbg2  MBIO function <%s> called: file:%s\n", __func__, file);
	FILE *fp = fopen(file, "r");
	if (fp == NULL) {
		*error = MB_ERROR_OPEN_FAIL;
		return (MB_FAILURE);
	}
	int key_mode = MB_PR_BSPATTERN_KEY_SECTOR;
	double dangle = 1.0;
	int min_count = 0;
	int bslevel[3] = {0, 0, 0};
	int sonar_calibration = MB_PR_BSPATTERN_SONARCAL_UNKNOWN;
	double incidence_range[2] = {0.0, 90.0};
	double outlier_limit = 0.0;
	double half_difference[2] = {-1.0, -1.0};
	double gsab[MB_PR_GSAB_NPAR] = {-999.0, 1.0, -999.0, 0.0, -999.0, 1.0}; /* A, C, E in dB */
	double gsab_rms = 0.0, offset = 0.0;
	char line[MB_PATH_MAXLINE];
	bool initialized = false;
	int k = -1;
	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	while (status == MB_SUCCESS && fgets(line, sizeof(line), fp) != NULL) {
		if (strncmp(line, "##", 2) == 0)
			continue;
		if (strncmp(line, "# key_mode:", 11) == 0)
			sscanf(line + 11, "%d", &key_mode);
		else if (strncmp(line, "# dangle:", 9) == 0)
			sscanf(line + 9, "%lf", &dangle);
		else if (strncmp(line, "# min_count:", 12) == 0)
			sscanf(line + 12, "%d", &min_count);
		else if (strncmp(line, "# bslevel:", 10) == 0)
			sscanf(line + 10, "%d %d %d", &bslevel[0], &bslevel[1], &bslevel[2]);
		else if (strncmp(line, "# sonar_calibration:", 20) == 0)
			sscanf(line + 20, "%d", &sonar_calibration);
		else if (strncmp(line, "# outlier_limit:", 16) == 0)
			sscanf(line + 16, "%lf", &outlier_limit);
		else if (strncmp(line, "# half_difference:", 18) == 0)
			sscanf(line + 18, "%lf %lf", &half_difference[0], &half_difference[1]);
		else if (strncmp(line, "# incidence_range:", 18) == 0)
			sscanf(line + 18, "%lf %lf", &incidence_range[0], &incidence_range[1]);
		else if (strncmp(line, "# gsab:", 7) == 0)
			sscanf(line + 7, "%lf %lf %lf %lf %lf %lf", &gsab[0], &gsab[1], &gsab[2], &gsab[3], &gsab[4], &gsab[5]);
		else if (strncmp(line, "# gsab_rms:", 11) == 0)
			sscanf(line + 11, "%lf", &gsab_rms);
		else if (strncmp(line, "# offset:", 9) == 0)
			sscanf(line + 9, "%lf", &offset);
		else if (strncmp(line, "# key:", 6) == 0) {
			if (!initialized) {
				mb_pr_bspattern_init(verbose, pattern, key_mode, dangle, min_count, error);
				initialized = true;
			}
			int sector;
			double frequency, pulse_length;
			if (sscanf(line + 6, "%d %lf %lf", &sector, &frequency, &pulse_length) != 3 ||
			    (k = mb_pr_bspattern_new_key(verbose, pattern, sector, frequency, pulse_length, error)) < 0) {
				status = MB_FAILURE;
				if (*error == MB_ERROR_NO_ERROR)
					*error = MB_ERROR_BAD_FORMAT;
			}
			else
				for (int i = 0; i < pattern->nbins; i++)
					pattern->key[k].sum[i] = NAN;
		}
		else if (line[0] != '#' && k >= 0) {
			double angle, residual;
			int count;
			if (sscanf(line, "%lf %lf %d", &angle, &residual, &count) == 3) {
				const int ibin = (int)floor((angle + 90.0) / pattern->dangle + 0.5);
				if (ibin >= 0 && ibin < pattern->nbins) {
					pattern->key[k].sum[ibin] = residual;
					pattern->key[k].count[ibin] = count;
				}
			}
		}
	}
	fclose(fp);
	if (!initialized) {
		mb_pr_bspattern_init(verbose, pattern, key_mode, dangle, min_count, error);
		if (status == MB_SUCCESS) {
			status = MB_FAILURE;
			*error = MB_ERROR_BAD_FORMAT;
		}
	}
	pattern->bslevel_mode = bslevel[0];
	pattern->bslevel_slope = bslevel[1];
	pattern->bslevel_lambert = bslevel[2];
	pattern->sonar_calibration = sonar_calibration;
	pattern->incidence_min = incidence_range[0];
	pattern->incidence_max = incidence_range[1];
	pattern->outlier_limit = outlier_limit;
	pattern->half_rms = half_difference[0];
	pattern->parity_rms = half_difference[1];
	pattern->gsab[0] = pow(10.0, gsab[0] / 10.0);
	pattern->gsab[1] = gsab[1];
	pattern->gsab[2] = pow(10.0, gsab[2] / 10.0);
	pattern->gsab[3] = gsab[3];
	pattern->gsab[4] = pow(10.0, gsab[4] / 10.0);
	pattern->gsab[5] = gsab[5];
	pattern->gsab_rms = gsab_rms;
	pattern->offset = offset;
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s> completed: nkeys:%d status:%d error:%d\n", __func__, pattern->nkeys,
		        status, *error);
	return (status);
}
/*--------------------------------------------------------------------*/
/* Residual of the table for one beam, linearly interpolated in the beam angle
   between the neighbouring bins that hold values (or the nearest such bin when
   the angle lies within one bin of the table's ends). A beam whose key is not in
   the table uses the key of the same transmit sector with the nearest pulse
   length, then the nearest frequency (*fallback set). */
static int mb_pr_bspattern_lookup(int verbose, const struct mb_pr_bspattern_struct *pattern, int sector,
                                  double frequency, double pulse_length, double rx_angle, double *residual,
                                  bool *fallback, int *error) {
	*residual = 0.0;
	*fallback = false;
	*error = MB_ERROR_NO_ERROR;
	if (!isfinite(rx_angle) || fabs(rx_angle) > 90.0) {
		*error = MB_ERROR_NOT_ENOUGH_DATA;
		return (MB_FAILURE);
	}
	mb_pr_bspattern_round_key(pattern, &sector, &frequency, &pulse_length);
	int k = mb_pr_bspattern_find(pattern, sector, frequency, pulse_length);
	if (k < 0 && sector >= 0) {
		k = mb_pr_bspattern_find_nearest(pattern, sector, frequency, pulse_length);
		*fallback = k >= 0;
	}
	if (k < 0) {
		*error = MB_ERROR_NOT_ENOUGH_DATA;
		return (MB_FAILURE);
	}
	const double *value = pattern->key[k].sum;
	const double x = (rx_angle + 90.0) / pattern->dangle;
	int i0 = (int)floor(x);
	int i1 = i0 + 1;
	while (i0 >= 0 && !isfinite(value[i0]))
		i0--;
	while (i1 < pattern->nbins && !isfinite(value[i1]))
		i1++;
	const bool have0 = i0 >= 0;
	const bool have1 = i1 < pattern->nbins;
	if (have0 && have1 && i1 - i0 <= 3) {
		*residual = value[i0] + (x - i0) / (i1 - i0) * (value[i1] - value[i0]);
	}
	else if (have0 && x - i0 <= 1.0) {
		*residual = value[i0];
	}
	else if (have1 && i1 - x <= 1.0) {
		*residual = value[i1];
	}
	else {
		*error = MB_ERROR_NOT_ENOUGH_DATA;
		return (MB_FAILURE);
	}
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s>: sector:%d frequency:%f pulse:%f rx_angle:%f key:%d fallback:%d residual:%f\n",
		        __func__, sector, frequency, pulse_length, rx_angle, k, *fallback, *residual);
	return (MB_SUCCESS);
}
int mb_pr_bspattern_get(int verbose, const struct mb_pr_bspattern_struct *pattern, int sector, double frequency,
                        double pulse_length, double rx_angle, double *residual, int *error) {
	bool fallback;
	return (mb_pr_bspattern_lookup(verbose, pattern, sector, frequency, pulse_length, rx_angle, residual, &fallback,
	                               error));
}
/*--------------------------------------------------------------------*/
/* Subtract the beam pattern residuals from the amplitudes of usable beams and
   from sidescan pixels (using the beam nearest across track); beams and pixels
   whose angle the table does not cover, or whose transmit sector has no key, are
   left unchanged. *namp_fallback counts the beams corrected with another key of
   their sector (see mb_pr_bspattern_lookup). */
/* Whether the table may be applied to a ping with beam amplitude level state
   amp_state: not when the table was already applied (MB_RADIO_BEAM_PATTERN), and
   not when the ping's manufacturer calibration (MB_RADIO_CALIBRATION) differs
   from that of the reference data, since the table then holds the difference
   between the two calibrations as well. Tables that do not record the
   reference data's calibration are applied to any ping not yet corrected. */
int mb_pr_bspattern_state_ok(const struct mb_pr_bspattern_struct *pattern, int amp_state) {
	if (amp_state & MB_RADIO_BEAM_PATTERN)
		return (0);
	if (pattern->sonar_calibration == MB_PR_BSPATTERN_SONARCAL_UNKNOWN || (amp_state & MB_RADIO_UNKNOWN))
		return (1);
	const int calibrated = (amp_state & MB_RADIO_CALIBRATION) ? MB_PR_BSPATTERN_SONARCAL_APPLIED : MB_PR_BSPATTERN_SONARCAL_NONE;
	return (calibrated == pattern->sonar_calibration ? 1 : 0);
}
/*--------------------------------------------------------------------*/
int mb_pr_bspattern_apply(int verbose, const struct mb_pr_bspattern_struct *pattern, int nbeams, const char *beamflag,
                          const double *bathacrosstrack, double *amp, const int *sector, const double *frequency,
                          const double *pulse_length, const double *rx_angle, int npixels, double *ss,
                          const double *ssacrosstrack, int *namp_corrected, int *nss_corrected, int *namp_fallback,
                          int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2       nkeys:            %d\n", pattern->nkeys);
		fprintf(stderr, "dbg2       nbeams:           %d\n", nbeams);
		fprintf(stderr, "dbg2       npixels:          %d\n", npixels);
	}
	*namp_corrected = 0;
	*nss_corrected = 0;
	*namp_fallback = 0;
	*error = MB_ERROR_NO_ERROR;
	int get_error;
	bool fallback;
	for (int i = 0; i < nbeams; i++) {
		double residual;
		if (mb_beam_ok(beamflag[i]) &&
		    mb_pr_bspattern_lookup(verbose, pattern, sector[i], frequency[i], pulse_length[i], rx_angle[i], &residual,
		                           &fallback, &get_error) == MB_SUCCESS) {
			amp[i] -= residual;
			(*namp_corrected)++;
			if (fallback)
				(*namp_fallback)++;
		}
	}
	for (int j = 0; j < npixels && ss != NULL; j++) {
		if (ss[j] <= MB_SIDESCAN_NULL)
			continue;
		int inearest = -1;
		double dmin = 0.0;
		for (int i = 0; i < nbeams; i++) {
			if (mb_beam_ok(beamflag[i])) {
				const double d = fabs(bathacrosstrack[i] - ssacrosstrack[j]);
				if (inearest < 0 || d < dmin) {
					inearest = i;
					dmin = d;
				}
			}
		}
		double residual;
		if (inearest >= 0 &&
		    mb_pr_bspattern_get(verbose, pattern, sector[inearest], frequency[inearest], pulse_length[inearest],
		                        rx_angle[inearest], &residual, &get_error) == MB_SUCCESS) {
			ss[j] -= residual;
			(*nss_corrected)++;
		}
	}
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2       namp_corrected:   %d\n", *namp_corrected);
		fprintf(stderr, "dbg2       nss_corrected:    %d\n", *nss_corrected);
		fprintf(stderr, "dbg2       namp_fallback:    %d\n", *namp_fallback);
	}
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
int mb_pr_point_in_quad(int verbose, double px, double py, double *x, double *y, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:         %d\n", verbose);
		fprintf(stderr, "dbg2       px:              %f\n", px);
		fprintf(stderr, "dbg2       py:              %f\n", py);
		fprintf(stderr, "dbg2       x[0]: %f   y[0]: %f\n", x[0], y[0]);
		fprintf(stderr, "dbg2       x[1]: %f   y[1]: %f\n", x[1], y[1]);
		fprintf(stderr, "dbg2       x[2]: %f   y[2]: %f\n", x[2], y[2]);
		fprintf(stderr, "dbg2       x[3]: %f   y[3]: %f\n", x[3], y[3]);
	}

	/* check if point is inside defined quadrilateral
	    - the quad should be defined by four points
	    in counterclockwise order
	    - this is accomplished by calculating the
	    z component of the cross product of the vector from
	    each quad point to the next with the vector from the
	    quad point to the candidate point - if all four cross
	    product z components are positive, the point is inside
	    the quad (all four negative for a clockwise quad); the
	    product of the four is not used because it is also
	    positive when two components are negative, which is the
	    case for points beyond a corner of the quad */

	double ax = x[1] - x[0];
	double ay = y[1] - y[0];
	double bx = px - x[0];
	double by = py - y[0];
	const double z1 = ax * by - ay * bx;

	ax = x[2] - x[1];
	ay = y[2] - y[1];
	bx = px - x[1];
	by = py - y[1];
	const double z2 = ax * by - ay * bx;

	ax = x[3] - x[2];
	ay = y[3] - y[2];
	bx = px - x[2];
	by = py - y[2];
	const double z3 = ax * by - ay * bx;

	ax = x[0] - x[3];
	ay = y[0] - y[3];
	bx = px - x[3];
	by = py - y[3];
	const double z4 = ax * by - ay * bx;

	const bool inside = (z1 > 0.0 && z2 > 0.0 && z3 > 0.0 && z4 > 0.0) || (z1 < 0.0 && z2 < 0.0 && z3 < 0.0 && z4 < 0.0);

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return values:\n");
		fprintf(stderr, "dbg2       error:           %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       inside:          %d\n", inside);
	}

	return (inside);
}
/*--------------------------------------------------------------------*/

int mb_pr_lockswathfile(int verbose, const char *file, int purpose, const char *program_name, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       file:       %s\n", file);
		fprintf(stderr, "dbg2       program_name: %s\n", program_name);
		fprintf(stderr, "dbg2       purpose:    %d\n", purpose);
	}

	int status = MB_SUCCESS;

	/* proceed only if lock file does not exist */
	mb_path lockfile;
	sprintf(lockfile, "%s.lck", file);

	struct stat file_status;
	const int fstat = stat(lockfile, &file_status);
	if (fstat == -1) {
		/* proceed only if we create the lockfile */
		FILE *fp = fopen(lockfile, "wx");
		if (fp != NULL) {
      char user[256], host[256], date[32];
      status = mb_user_host_date(verbose, user, host, date, error);
			fprintf(fp, "# File %s \n# Locked by user <%s> on cpu <%s> at <%s>\n", file, user, host, date);
			fprintf(fp, "Locking Program: %s\n", program_name);
			fprintf(fp, "Locking User: %s\n", user);
			fprintf(fp, "Locking CPU: %s\n", host);
			fprintf(fp, "Locking Time: %s\n", date);
			fprintf(fp, "Locking Purpose ID: %d\n", purpose);
			if (purpose == MBP_LOCK_NONE)
				fprintf(fp, "Locking Purpose Description: None (unknown)\n");
			else if (purpose == MBP_LOCK_PROCESS)
				fprintf(fp, "Locking Purpose Description: Process\n");
			else if (purpose == MBP_LOCK_EDITBATHY)
				fprintf(fp, "Locking Purpose Description: Edit Bathymetry\n");
			else if (purpose == MBP_LOCK_EDITNAV)
				fprintf(fp, "Locking Purpose Description: Edit Navigation\n");
			fclose(fp);
			*error = MB_ERROR_NO_ERROR;
			status = MB_SUCCESS;
		}
		else {
			*error = MB_ERROR_OPEN_FAIL;
			status = MB_FAILURE;
		}
	}
	else {
		*error = MB_ERROR_FILE_LOCKED;
		status = MB_FAILURE;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/

int mb_pr_lockinfo(int verbose, const char *file, bool *locked, int *purpose,
                   char *program, char *user, char *cpu, char *date,
                   int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       file:       %s\n", file);
	}

	/* initialize return parameters */
	*locked = false;
	*purpose = MBP_LOCK_NONE;
	program[0] = '\0';
	user[0] = '\0';
	cpu[0] = '\0';
	date[0] = '\0';

	int status = MB_SUCCESS;

	/* check if lock file exists */
	mb_path lockfile;
	sprintf(lockfile, "%s.lck", file);
	struct stat file_status;
	const int fstat = stat(lockfile, &file_status);
	if (fstat == 0) {
		/* read the lockfile */
		*locked = true;
		FILE *fp = fopen(lockfile, "r");
		if (fp != NULL) {
			mb_path line;
			while (fgets(line, MBP_FILENAMESIZE, fp) != NULL) {
				line[strlen(line) - 1] = '\0';
				if (strncmp(line, "Locking Program: ", 17) == 0) {
					strcpy(program, &(line[17]));
				}
				else if (strncmp(line, "Locking User: ", 14) == 0) {
					strcpy(user, &(line[14]));
				}
				else if (strncmp(line, "Locking CPU: ", 13) == 0) {
					strcpy(cpu, &(line[13]));
				}
				else if (strncmp(line, "Locking Time: ", 14) == 0) {
					strcpy(date, &(line[14]));
				}
				else if (strncmp(line, "Locking Purpose ID: ", 20) == 0) {
					sscanf(&(line[20]), "%d", purpose);
				}
			}
			fclose(fp);
			*error = MB_ERROR_NO_ERROR;
			status = MB_SUCCESS;
		}
		else {
			*error = MB_ERROR_OPEN_FAIL;
			status = MB_FAILURE;
		}
	}
	else {
		*error = MB_ERROR_NO_ERROR;
		status = MB_SUCCESS;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       locked:     %d\n", *locked);
		fprintf(stderr, "dbg2       purpose:    %d\n", *purpose);
		fprintf(stderr, "dbg2       program:    %s\n", program);
		fprintf(stderr, "dbg2       user:       %s\n", user);
		fprintf(stderr, "dbg2       cpu:        %s\n", cpu);
		fprintf(stderr, "dbg2       date:       %s\n", date);
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_unlockswathfile(int verbose, const char *file, int purpose, const char *program_name, int *error) {
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
		fprintf(stderr, "dbg2  Input arguments:\n");
		fprintf(stderr, "dbg2       verbose:    %d\n", verbose);
		fprintf(stderr, "dbg2       file:       %s\n", file);
		fprintf(stderr, "dbg2       purpose:    %d\n", purpose);
		fprintf(stderr, "dbg2       program_name: %s\n", program_name);
	}

	int status = MB_SUCCESS;

	/* check if lock file exists */
	mb_path lockfile;
	sprintf(lockfile, "%s.lck", file);
	struct stat file_status;
	int fstat = stat(lockfile, &file_status);
	if (fstat == 0) {
		bool locked;
		int lock_purpose;
		mb_path lock_program;
		mb_path lock_user;
		mb_path lock_cpu;
		mb_path lock_date;
		/* get lock info */
		status = mb_pr_lockinfo(verbose, file, &locked, &lock_purpose, lock_program, lock_user, lock_cpu, lock_date, error);

    char user[256], host[256], date[32];
    status = mb_user_host_date(verbose, user, host, date, error);

		/* if locked and everything matches remove lock file */
		if (locked && strncmp(program_name, lock_program, MAX(strlen(program_name), strlen(lock_program))) == 0
		    && strncmp(user, lock_user, MAX(strlen(user), strlen(lock_user))) == 0
		    && purpose == lock_purpose) {
      if (remove(lockfile) == 0) {
			  status = MB_SUCCESS;
			  *error = MB_ERROR_NO_ERROR;
      } else {
			  status = MB_FAILURE;
			  *error = MB_ERROR_FILE_LOCKED;
      }
		}
		else {
			status = MB_FAILURE;
			*error = MB_ERROR_FILE_LOCKED;
		}
	}
	else {
		status = MB_FAILURE;
		*error = MB_ERROR_FILE_NOT_FOUND;
	}

	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
		fprintf(stderr, "dbg2  Return value:\n");
		fprintf(stderr, "dbg2       error:      %d\n", *error);
		fprintf(stderr, "dbg2  Return status:\n");
		fprintf(stderr, "dbg2       status:     %d\n", status);
	}

	return (status);
}
/*--------------------------------------------------------------------*/
/* Read a CTD cast for the absorption of the backscatter level reduction
   (BSLEVELABSORPTIONFILE): lines of depth (m, positive down), temperature (deg C)
   and salinity (psu), in any depth order; lines starting with '#' and blank lines
   are skipped. The samples are sorted by depth. */
int mb_pr_ctd_read(int verbose, const char *file, struct mb_pr_ctd_struct *ctd, int *error) {
	if (verbose >= 2)
		fprintf(stderr, "\ndbg2  MBIO function <%s> called: file:%s\n", __func__, file);
	memset(ctd, 0, sizeof(struct mb_pr_ctd_struct));
	FILE *fp = fopen(file, "r");
	if (fp == NULL) {
		*error = MB_ERROR_OPEN_FAIL;
		return (MB_FAILURE);
	}
	int status = MB_SUCCESS;
	*error = MB_ERROR_NO_ERROR;
	int nalloc = 0;
	char line[MB_PATH_MAXLINE];
	while (status == MB_SUCCESS && fgets(line, sizeof(line), fp) != NULL) {
		const char *start = line + strspn(line, " \t");
		if (start[0] == '#' || start[0] == '\n' || start[0] == '\r' || start[0] == '\0')
			continue;
		double depth, temperature, salinity;
		if (sscanf(start, "%lf %lf %lf", &depth, &temperature, &salinity) != 3 || !isfinite(depth) ||
		    !isfinite(temperature) || !isfinite(salinity) || depth < -10.0 || depth > MB_PR_CTD_DEPTH_MAX ||
		    temperature < -5.0 || temperature > 40.0 || salinity < 0.0 || salinity > 50.0) {
			status = MB_FAILURE;
			*error = MB_ERROR_BAD_FORMAT;
			break;
		}
		if (ctd->nsamples >= nalloc) {
			nalloc += 1024;
			if (mb_reallocd(verbose, __FILE__, __LINE__, nalloc * sizeof(double), (void **)&ctd->depth, error) != MB_SUCCESS ||
			    mb_reallocd(verbose, __FILE__, __LINE__, nalloc * sizeof(double), (void **)&ctd->temperature, error) !=
			        MB_SUCCESS ||
			    mb_reallocd(verbose, __FILE__, __LINE__, nalloc * sizeof(double), (void **)&ctd->salinity, error) !=
			        MB_SUCCESS) {
				status = MB_FAILURE;
				break;
			}
		}
		/* insert in depth order */
		int k = ctd->nsamples;
		while (k > 0 && ctd->depth[k - 1] > depth) {
			ctd->depth[k] = ctd->depth[k - 1];
			ctd->temperature[k] = ctd->temperature[k - 1];
			ctd->salinity[k] = ctd->salinity[k - 1];
			k--;
		}
		ctd->depth[k] = depth;
		ctd->temperature[k] = temperature;
		ctd->salinity[k] = salinity;
		ctd->nsamples++;
	}
	fclose(fp);
	if (status == MB_SUCCESS && ctd->nsamples < 1) {
		status = MB_FAILURE;
		*error = MB_ERROR_BAD_FORMAT;
	}
	if (status != MB_SUCCESS) {
		int error_free = MB_ERROR_NO_ERROR;
		mb_pr_ctd_free(verbose, ctd, &error_free);
	}
	if (verbose >= 2)
		fprintf(stderr, "dbg2  MBIO function <%s> completed: nsamples:%d status:%d error:%d\n", __func__, ctd->nsamples,
		        status, *error);
	return (status);
}
/*--------------------------------------------------------------------*/
int mb_pr_ctd_free(int verbose, struct mb_pr_ctd_struct *ctd, int *error) {
	if (ctd->depth != NULL)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&ctd->depth, error);
	if (ctd->temperature != NULL)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&ctd->temperature, error);
	if (ctd->salinity != NULL)
		mb_freed(verbose, __FILE__, __LINE__, (void **)&ctd->salinity, error);
	for (int i = 0; i < MB_PR_CTD_NFREQ; i++)
		if (ctd->table[i] != NULL)
			mb_freed(verbose, __FILE__, __LINE__, (void **)&ctd->table[i], error);
	memset(ctd, 0, sizeof(struct mb_pr_ctd_struct));
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* Absorption (dB/km, Francois and Garrison 1982 via mb_absorption(), pH 8) at a depth
   of the cast: temperature and salinity interpolated linearly in depth, those of the
   shallowest and deepest samples held above and below the cast. */
static double mb_pr_ctd_alpha(int verbose, const struct mb_pr_ctd_struct *ctd, double frequency, double depth) {
	double temperature = ctd->temperature[0];
	double salinity = ctd->salinity[0];
	const int n = ctd->nsamples;
	if (depth >= ctd->depth[n - 1]) {
		temperature = ctd->temperature[n - 1];
		salinity = ctd->salinity[n - 1];
	}
	else if (depth > ctd->depth[0]) {
		int lo = 0;
		int hi = n - 1;
		while (hi - lo > 1) {
			const int mid = (lo + hi) / 2;
			if (ctd->depth[mid] <= depth)
				lo = mid;
			else
				hi = mid;
		}
		const double dz = ctd->depth[hi] - ctd->depth[lo];
		const double f = dz > 0.0 ? (depth - ctd->depth[lo]) / dz : 0.0;
		temperature = ctd->temperature[lo] + f * (ctd->temperature[hi] - ctd->temperature[lo]);
		salinity = ctd->salinity[lo] + f * (ctd->salinity[hi] - ctd->salinity[lo]);
	}
	double alpha = NAN;
	int error = MB_ERROR_NO_ERROR;
	mb_absorption(verbose, 0.001 * frequency, temperature, salinity, MAX(depth, 0.0), 8.0, 0.0, &alpha, &error);
	return (alpha);
}
/*--------------------------------------------------------------------*/
/* Mean absorption (dB/km) of the cast at frequency (Hz) between two depths (m), from
   the table of the frequency (made on first use; tables of frequencies within 0.1 %
   are shared, and the oldest table is replaced when all MB_PR_CTD_NFREQ are in use). */
int mb_pr_ctd_absorption(int verbose, struct mb_pr_ctd_struct *ctd, double frequency, double depth_top,
                         double depth_bottom, double *absorption, int *error) {
	*absorption = NAN;
	*error = MB_ERROR_NO_ERROR;
	if (ctd->nsamples < 1 || !isfinite(frequency) || frequency <= 0.0 || !isfinite(depth_top) || !isfinite(depth_bottom)) {
		*error = MB_ERROR_BAD_PARAMETER;
		return (MB_FAILURE);
	}
	const int ntable = (int)(MB_PR_CTD_DEPTH_MAX / MB_PR_CTD_DZ) + 1;
	int itable = -1;
	for (int i = 0; i < ctd->ntables && itable < 0; i++)
		if (fabs(ctd->table_frequency[i] - frequency) <= 0.001 * frequency)
			itable = i;
	if (itable < 0) {
		if (ctd->ntables < MB_PR_CTD_NFREQ) {
			itable = ctd->ntables;
			if (mb_mallocd(verbose, __FILE__, __LINE__, ntable * sizeof(double), (void **)&ctd->table[itable], error) !=
			    MB_SUCCESS)
				return (MB_FAILURE);
			ctd->ntables++;
		}
		else {
			itable = ctd->next_table;
			ctd->next_table = (ctd->next_table + 1) % MB_PR_CTD_NFREQ;
		}
		ctd->table_frequency[itable] = frequency;
		double *table = ctd->table[itable];
		double alpha_last = mb_pr_ctd_alpha(verbose, ctd, frequency, 0.0);
		table[0] = 0.0;
		for (int k = 1; k < ntable; k++) {
			const double alpha = mb_pr_ctd_alpha(verbose, ctd, frequency, k * MB_PR_CTD_DZ);
			table[k] = table[k - 1] + 0.5 * (alpha_last + alpha) * MB_PR_CTD_DZ;
			alpha_last = alpha;
		}
	}
	const double *table = ctd->table[itable];
	const double z1 = MAX(0.0, MIN(depth_top, depth_bottom));
	const double z2 = MIN(MB_PR_CTD_DEPTH_MAX, MAX(depth_top, depth_bottom));
	if (z2 - z1 < 0.5 * MB_PR_CTD_DZ) {
		*absorption = mb_pr_ctd_alpha(verbose, ctd, frequency, 0.5 * (z1 + z2));
	}
	else {
		double c[2];
		const double z[2] = {z1, z2};
		for (int j = 0; j < 2; j++) {
			const int k = MIN((int)(z[j] / MB_PR_CTD_DZ), ntable - 2);
			const double f = z[j] / MB_PR_CTD_DZ - k;
			c[j] = table[k] + f * (table[k + 1] - table[k]);
		}
		*absorption = (c[1] - c[0]) / (z2 - z1);
	}
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
/* Absorption of the cast for the beams of one ping (absorption_use, dB/km): for each
   beam with a logged absorption, a frequency and a depth (bath, m below the sea
   surface) below the sonar (sensordepth), the mean absorption of the cast from the
   sonar down to the beam's depth (a straight ray); NAN otherwise, which keeps the
   logged absorption in mb_pr_get_bs_levels(). */
int mb_pr_ctd_absorption_beams(int verbose, struct mb_pr_ctd_struct *ctd, double sensordepth, int nbeams,
                               const double *bath, const double *frequency, const double *absorption,
                               double *absorption_use, int *nreplaced, int *error) {
	*nreplaced = 0;
	*error = MB_ERROR_NO_ERROR;
	for (int i = 0; i < nbeams; i++) {
		absorption_use[i] = NAN;
		if (isfinite(absorption[i]) && isfinite(frequency[i]) && frequency[i] > 0.0 && isfinite(bath[i]) &&
		    isfinite(sensordepth) && bath[i] > sensordepth) {
			int error_ctd = MB_ERROR_NO_ERROR;
			if (mb_pr_ctd_absorption(verbose, ctd, frequency[i], sensordepth, bath[i], &absorption_use[i], &error_ctd) ==
			        MB_SUCCESS &&
			    isfinite(absorption_use[i]))
				(*nreplaced)++;
			else
				absorption_use[i] = NAN;
		}
	}
	return (MB_SUCCESS);
}
/*--------------------------------------------------------------------*/
