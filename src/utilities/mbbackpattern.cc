/*--------------------------------------------------------------------
 *    The MB-system:	mbbackpattern.cc	12/9/2026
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
 * MBBACKPATTERN estimates the residual transmit and receive beam pattern of
 * a multibeam sonar from reference survey lines over homogeneous seafloor.
 * The beam amplitudes, reduced to backscattering strength first when the
 * files' parameter files ask for it (BSLEVELMODE), are fitted with the
 * Generic Seafloor Acoustic Backscatter model (GSAB, Lamarche et al., 2011)
 * against incidence angle; the residuals against that seafloor angular
 * response are averaged per transmit sector (sector, centre frequency and pulse
 * length) and bin of the beam angle relative to the receive array, after
 * Augustin and Lurton (2005). The table is written to a file that mbprocess
 * applies with BSPATTERNMODE and BSPATTERNFILE.
 */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_process.h"
#include "mb_status.h"

constexpr char program_name[] = "mbbackpattern";
constexpr char help_message[] =
    "mbbackpattern estimates the residual beam pattern of a multibeam sonar\n"
    "per transmit sector and beam angle from reference survey lines over\n"
    "homogeneous seafloor: the residuals of the beam amplitudes against a GSAB\n"
    "fit of the seafloor angular response. The table is applied by mbprocess\n"
    "(BSPATTERNMODE 1, BSPATTERNFILE).";
constexpr char usage_message[] =
    "mbbackpattern\n"
    "\t--angle-bin=degrees {-Ddegrees}\n"
    "\t--format=format {-Fformat}\n"
    "\t--help {-H}\n"
    "\t--input=datalist {-Idatalist}\n"
    "\t--key=sector|angle {-Ksector|angle}\n"
    "\t--local-keys=drop|keep {-Ldrop|keep}\n"
    "\t--min-count=count {-Ncount}\n"
    "\t--output=file {-Ofile}\n"
    "\t--verbose {-V}\n";

/* incidence angle bins for the GSAB fit (degrees) */
constexpr double MBBP_FIT_DANGLE = 0.5;
constexpr int MBBP_FIT_NBINS = 180;

/*--------------------------------------------------------------------*/
/* pings counted by level state in pass 0 */
#define MBBP_PINGS_UNCALIBRATED 0 /* without the sonar's own calibration */
#define MBBP_PINGS_CALIBRATED 1   /* with the sonar's own calibration (MB_RADIO_CALIBRATION) */
#define MBBP_PINGS_CORRECTED 2    /* already corrected with a beam pattern table: not used */

/* check tables made in pass 1: from the first and second half of the reference
   pings (a change of the seafloor or of the sonar within the reference data), and
   from alternate blocks of MBBP_PARITY_BLOCK pings (sampling noise; blocks rather
   than single pings, so that both see every setting of sonars that alternate
   settings from ping to ping) */
#define MBBP_CHECK_FIRST 0
#define MBBP_CHECK_SECOND 1
#define MBBP_CHECK_ODD 2
#define MBBP_CHECK_EVEN 3
#define MBBP_CHECKS 4
#define MBBP_PARITY_BLOCK 10

/* one pass over the input files: pass 0 sums levels against incidence angle,
   pass 1 adds the residuals against the GSAB fit to the pattern table and to the
   check tables (ping_index counts the pings used, npings_half is half of them) */
static int mbbackpattern_pass(int verbose, int pass, const char *read_file, int format_in, double *fit_sum,
                              int *fit_count, struct mb_pr_bspattern_struct *pattern, int *bslevel_settings,
                              long *nbeams_used, long *npings_state, struct mb_pr_bspattern_struct *check,
                              long npings_half, long *ping_index, int *error) {
	int format = format_in;
	if (format == 0)
		mb_get_format(verbose, (char *)read_file, nullptr, &format, error);
	const bool read_datalist = format < 0;
	void *datalist = nullptr;
	mb_path swathfile = "";
	mb_path dfile = "";
	double file_weight;
	bool read_data = false;
	if (read_datalist) {
		if (mb_datalist_open(verbose, &datalist, (char *)read_file, MB_DATALIST_LOOK_UNSET, error) != MB_SUCCESS) {
			fprintf(stderr, "\nUnable to open data list file: %s\n", read_file);
			return (MB_FAILURE);
		}
		read_data = mb_datalist_read(verbose, datalist, swathfile, dfile, &format, &file_weight, error) == MB_SUCCESS;
	}
	else {
		snprintf(swathfile, sizeof(swathfile), "%s", read_file);
		read_data = true;
	}

	int pings = 1;
	int lonflip;
	double bounds[4];
	int btime_i[7];
	int etime_i[7];
	double speedmin;
	double timegap;
	int defformat;
	mb_defaults(verbose, &defformat, &pings, &lonflip, bounds, btime_i, etime_i, &speedmin, &timegap);
	pings = 1;

	while (read_data) {
		void *mbio_ptr = nullptr;
		double btime_d, etime_d;
		int beams_bath, beams_amp, pixels_ss;
		if (mb_read_init(verbose, swathfile, format, pings, lonflip, bounds, btime_i, etime_i, speedmin, timegap, &mbio_ptr,
		                 &btime_d, &etime_d, &beams_bath, &beams_amp, &pixels_ss, error) != MB_SUCCESS) {
			char *message;
			mb_error(verbose, *error, &message);
			fprintf(stderr, "\nMBIO Error returned from function <mb_read_init>:\n%s\n", message);
			fprintf(stderr, "Skipping swath file: %s\n", swathfile);
			*error = MB_ERROR_NO_ERROR;
		}
		else {
			const long nbeams_start = *nbeams_used;
			int nrecords = 0;
			char *beamflag = nullptr;
			double *bath = nullptr, *amp = nullptr, *bathacrosstrack = nullptr, *bathalongtrack = nullptr;
			double *ss = nullptr, *ssacrosstrack = nullptr, *ssalongtrack = nullptr;
			double *depths = nullptr, *depthsmooth = nullptr, *depthacrosstrack = nullptr, *slopes = nullptr,
			       *slopeacrosstrack = nullptr;
			int *rad_sector = nullptr;
			double *rad_frequency = nullptr, *rad_pulse_length = nullptr, *rad_absorption = nullptr,
			       *rad_source_level = nullptr, *rad_receive_sensitivity = nullptr, *rad_tvg = nullptr,
			       *rad_ss_mean = nullptr, *rad_rx_angle = nullptr, *rad_absorption_use = nullptr;
			mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag, error);
			double **bath_arrays[] = {&bath, &bathacrosstrack, &bathalongtrack, &depths, &depthsmooth, &depthacrosstrack,
			                          &rad_frequency, &rad_pulse_length, &rad_absorption, &rad_source_level,
			                          &rad_receive_sensitivity, &rad_tvg, &rad_ss_mean, &rad_rx_angle, &rad_absorption_use};
			for (double **array : bath_arrays)
				if (*error == MB_ERROR_NO_ERROR)
					mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)array, error);
			if (*error == MB_ERROR_NO_ERROR)
				mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, 2 * sizeof(double), (void **)&slopes, error);
			if (*error == MB_ERROR_NO_ERROR)
				mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, 2 * sizeof(double), (void **)&slopeacrosstrack,
				                  error);
			if (*error == MB_ERROR_NO_ERROR)
				mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(int), (void **)&rad_sector, error);
			if (*error == MB_ERROR_NO_ERROR)
				mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, error);
			double **ss_arrays[] = {&ss, &ssacrosstrack, &ssalongtrack};
			for (double **array : ss_arrays)
				if (*error == MB_ERROR_NO_ERROR)
					mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)array, error);
			if (*error != MB_ERROR_NO_ERROR) {
				fprintf(stderr, "\nUnable to allocate memory for swath file: %s\n", swathfile);
				mb_close(verbose, &mbio_ptr, error);
				return (MB_FAILURE);
			}

			/* the levels and the table are in dB */
			static_cast<struct mb_io_struct *>(mbio_ptr)->backscatter_to_db = true;

			/* backscatter level reduction requested in the file's parameter file */
			struct mb_process_struct process;
			int par_error = MB_ERROR_NO_ERROR;
			mb_pr_readpar(verbose, swathfile, false, &process, &par_error);
			const bool bslevel_on = process.mbp_bslevel_mode == MBP_BSLEVEL_ON;
			if (pass == 0) {
				if (*nbeams_used == 0 && bslevel_settings[3] == 0) {
					bslevel_settings[0] = process.mbp_bslevel_mode;
					bslevel_settings[1] = process.mbp_bslevel_slope;
					bslevel_settings[2] = process.mbp_bslevel_lambert;
					bslevel_settings[3] = 1;
				}
				else if (bslevel_settings[0] != process.mbp_bslevel_mode ||
				         (bslevel_on && (bslevel_settings[1] != process.mbp_bslevel_slope ||
				                         bslevel_settings[2] != process.mbp_bslevel_lambert))) {
					fprintf(stderr, "\nWarning: %s has other backscatter level settings (BSLEVEL) than the first file\n",
					        swathfile);
				}
			}
			if (bslevel_on && (process.mbp_bslevel_slope == MBP_AMPCORR_USETOPO ||
			                   process.mbp_bslevel_slope == MBP_AMPCORR_USETOPOSLOPE) && pass == 0)
				fprintf(stderr, "Note: %s uses the swath bathymetry, not the topography grid, in mbbackpattern\n",
				        swathfile);

			/* absorption from a CTD cast in place of the logged one (BSLEVELABSORPTION) */
			struct mb_pr_ctd_struct ctd;
			memset(&ctd, 0, sizeof(struct mb_pr_ctd_struct));
			const bool ctd_on = bslevel_on && process.mbp_bslevel_absorption == MBP_BSLEVEL_ON;
			if (ctd_on && mb_pr_ctd_read(verbose, process.mbp_bslevel_absorptionfile, &ctd, error) != MB_SUCCESS) {
				fprintf(stderr, "\nUnable to read the CTD cast <%s> (BSLEVELABSORPTIONFILE) of %s\n",
				        process.mbp_bslevel_absorptionfile, swathfile);
				mb_close(verbose, &mbio_ptr, error);
				*error = MB_ERROR_OPEN_FAIL;
				return (MB_FAILURE);
			}

			int kind;
			int time_i[7];
			double time_d, navlon, navlat, speed, heading, distance, altitude, sensordepth;
			char comment[MB_COMMENT_MAXLINE];
			long npings_file[3] = {0, 0, 0};
			while (*error <= MB_ERROR_NO_ERROR) {
				int pings_read;
				mb_get(verbose, mbio_ptr, &kind, &pings_read, time_i, &time_d, &navlon, &navlat, &speed, &heading, &distance,
				       &altitude, &sensordepth, &beams_bath, &beams_amp, &pixels_ss, beamflag, bath, amp, bathacrosstrack,
				       bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, error);
				if (*error > MB_ERROR_NO_ERROR)
					break;
				nrecords++;
				if (kind != MB_DATA_DATA || *error != MB_ERROR_NO_ERROR || beams_amp != beams_bath) {
					*error = MB_ERROR_NO_ERROR;
					continue;
				}
				struct mb_io_struct *mb_io_ptr = static_cast<struct mb_io_struct *>(mbio_ptr);
				int rad_kind, rad_nbeams = 0;
				int amp_state, ss_state;
				double bs_normal, bs_oblique, crossover_angle, range_normal, calibration_offset;
				double soundspeed = NAN;
				int rad_error = MB_ERROR_NO_ERROR;
				if (mb_extract_radiometry(verbose, mbio_ptr, mb_io_ptr->store_data, mb_io_ptr->beams_bath_alloc, &rad_kind,
				                          &rad_nbeams, &amp_state, &ss_state, &bs_normal, &bs_oblique, &crossover_angle,
				                          &range_normal, &calibration_offset, &soundspeed, rad_sector, rad_frequency,
				                          rad_pulse_length, rad_absorption, rad_source_level, rad_receive_sensitivity,
				                          rad_tvg, rad_ss_mean, rad_rx_angle, &rad_error) != MB_SUCCESS ||
				    rad_nbeams != beams_bath) {
					if (rad_error == MB_ERROR_BAD_SYSTEM) {
						fprintf(stderr, "\nFormat %d does not give the transmit sectors and beam angles needed\n", format);
						mb_close(verbose, &mbio_ptr, error);
						mb_pr_ctd_free(verbose, &ctd, error);
						return (MB_FAILURE);
					}
					continue;
				}

				/* a table is made from data of one calibration state, and never from
				   data already corrected with a table */
				const int ping_state = (amp_state & MB_RADIO_BEAM_PATTERN) ? MBBP_PINGS_CORRECTED
				                       : (amp_state & MB_RADIO_CALIBRATION) ? MBBP_PINGS_CALIBRATED
				                                                            : MBBP_PINGS_UNCALIBRATED;
				npings_file[ping_state]++;
				if (ping_state == MBBP_PINGS_CORRECTED)
					continue;
				const long iping = (*ping_index)++;
				const int check_half = iping < npings_half ? MBBP_CHECK_FIRST : MBBP_CHECK_SECOND;
				const int check_parity = (iping / MBBP_PARITY_BLOCK) % 2 == 1 ? MBBP_CHECK_ODD : MBBP_CHECK_EVEN;

				/* seafloor geometry */
				int ndepths = 0;
				int nslopes = 0;
				mb_pr_set_bathyslope(verbose, 5, beams_bath, beamflag, bath, bathacrosstrack, &ndepths, depths,
				                     depthacrosstrack, &nslopes, slopes, slopeacrosstrack, depthsmooth, &rad_error);
				struct mb_pr_bs_geometry_struct geometry;
				memset(&geometry, 0, sizeof(geometry));
				geometry.slope_mode = bslevel_on ? process.mbp_bslevel_slope : MBP_AMPCORR_IGNORESLOPE;
				if (geometry.slope_mode == MBP_AMPCORR_USETOPO)
					geometry.slope_mode = MBP_AMPCORR_IGNORESLOPE;
				else if (geometry.slope_mode == MBP_AMPCORR_USETOPOSLOPE)
					geometry.slope_mode = MBP_AMPCORR_USESLOPE;
				geometry.sensordepth = sensordepth;
				geometry.altitude = altitude > 0.0 ? altitude : 1000.0;
				geometry.ndepths = ndepths;
				geometry.depths = depths;
				geometry.depthacrosstrack = depthacrosstrack;
				geometry.nslopes = nslopes;
				geometry.slopes = slopes;
				geometry.slopeacrosstrack = slopeacrosstrack;
				geometry.navlon = navlon;
				geometry.navlat = navlat;
				geometry.heading = heading;

				/* reduce to backscattering strength as mbprocess will */
				if (bslevel_on) {
					double beamwidth_across = process.mbp_bslevel_beamwidth_across;
					double beamwidth_along = process.mbp_bslevel_beamwidth_along;
					if (beamwidth_across <= 0.0 || beamwidth_along <= 0.0) {
						double data_xtrack = 0.0;
						double data_ltrack = 0.0;
						mb_beamwidths(verbose, mbio_ptr, &data_xtrack, &data_ltrack, &rad_error);
						if (beamwidth_across <= 0.0)
							beamwidth_across = data_xtrack;
						if (beamwidth_along <= 0.0)
							beamwidth_along = data_ltrack;
					}
					int amp_state_new, ss_state_new, namp_reduced, nss_reduced;
					if (ctd_on) {
						int nreplaced = 0;
						mb_pr_ctd_absorption_beams(verbose, &ctd, sensordepth, beams_bath, bath, rad_frequency, rad_absorption,
						                           rad_absorption_use, &nreplaced, &rad_error);
					}
					mb_pr_get_bs_levels(verbose, &geometry, beamwidth_along, beamwidth_across,
					                    soundspeed > 0.0 ? soundspeed : 1500.0, process.mbp_bslevel_lambert == MBP_BSLEVEL_ON,
					                    bs_normal, bs_oblique, crossover_angle, range_normal, amp_state, ss_state, beams_bath, beamflag, bathacrosstrack, bathalongtrack, amp,
					                    rad_tvg, rad_absorption, ctd_on ? rad_absorption_use : nullptr, rad_pulse_length, rad_rx_angle, rad_ss_mean, 0, nullptr,
					                    nullptr, nullptr, &amp_state_new, &ss_state_new, &namp_reduced, &nss_reduced,
					                    &rad_error);
				}

				/* levels against incidence angle, or residuals against the fit */
				for (int i = 0; i < beams_bath; i++) {
					if (!mb_beam_ok(beamflag[i]) || !std::isfinite(amp[i]))
						continue;
					double incidence_across, incidence_along, range;
					mb_pr_get_bs_incidence(verbose, &geometry, bathacrosstrack[i], bathalongtrack[i], &incidence_across,
					                       &incidence_along, &range, &rad_error);
					const double theta = fabs(incidence_across);
					if (pass == 0) {
						const int ibin = (int)(theta / MBBP_FIT_DANGLE);
						if (ibin >= 0 && ibin < MBBP_FIT_NBINS) {
							fit_sum[ibin] += amp[i];
							fit_count[ibin]++;
							(*nbeams_used)++;
						}
					}
					else if (theta >= pattern->incidence_min && theta < pattern->incidence_max) {
						const double residual = amp[i] - mb_pr_gsab(pattern->gsab, theta);
						mb_pr_bspattern_add(verbose, pattern, rad_sector[i], rad_frequency[i], rad_pulse_length[i],
						                    rad_rx_angle[i], residual, &rad_error);
						mb_pr_bspattern_add(verbose, &check[check_half], rad_sector[i], rad_frequency[i],
						                    rad_pulse_length[i], rad_rx_angle[i], residual, &rad_error);
						mb_pr_bspattern_add(verbose, &check[check_parity], rad_sector[i], rad_frequency[i],
						                    rad_pulse_length[i], rad_rx_angle[i], residual, &rad_error);
					}
				}
			}
			mb_close(verbose, &mbio_ptr, error);
			mb_pr_ctd_free(verbose, &ctd, error);
			*error = MB_ERROR_NO_ERROR;
			if (verbose > 0 && pass == 0)
				fprintf(stderr, "processing swath file: %s %d: %d records, %ld beams used\n", swathfile, format, nrecords,
				        *nbeams_used - nbeams_start);
			if (pass == 0) {
				for (int i = 0; i < 3; i++)
					npings_state[i] += npings_file[i];
				if (npings_file[MBBP_PINGS_CALIBRATED] > 0)
					fprintf(stderr, "Note: %s: %ld pings carry the sonar's own backscatter calibration\n", swathfile,
					        npings_file[MBBP_PINGS_CALIBRATED]);
				if (npings_file[MBBP_PINGS_CORRECTED] > 0)
					fprintf(stderr, "Note: %s: %ld pings already corrected with a beam pattern table are not used\n",
					        swathfile, npings_file[MBBP_PINGS_CORRECTED]);
			}
		}

		if (read_datalist)
			read_data = mb_datalist_read(verbose, datalist, swathfile, dfile, &format, &file_weight, error) == MB_SUCCESS;
		else
			read_data = false;
	}
	if (read_datalist)
		mb_datalist_close(verbose, &datalist, error);
	*error = MB_ERROR_NO_ERROR;
	return (MB_SUCCESS);
}

/*--------------------------------------------------------------------*/

int main(int argc, char **argv) {
	int verbose = 0;
	int format = 0;
	mb_path read_file = "datalist.mb-1";
	mb_path output_file = "";
	double dangle = 1.0;
	int min_count = 50;
	int key_mode = MB_PR_BSPATTERN_KEY_SECTOR;
	bool drop_local = true;

	static struct option options[] = {{"angle-bin", required_argument, nullptr, 0},
	                                  {"format", required_argument, nullptr, 0},
	                                  {"help", no_argument, nullptr, 0},
	                                  {"input", required_argument, nullptr, 0},
	                                  {"key", required_argument, nullptr, 0},
	                                  {"local-keys", required_argument, nullptr, 0},
	                                  {"min-count", required_argument, nullptr, 0},
	                                  {"output", required_argument, nullptr, 0},
	                                  {"verbose", no_argument, nullptr, 0},
	                                  {nullptr, 0, nullptr, 0}};
	bool help = false;
	bool errflg = false;
	int c;
	int option_index;
	while ((c = getopt_long(argc, argv, "D:d:F:f:HhI:i:K:k:L:l:N:n:O:o:Vv", options, &option_index)) != -1) {
		const char *name = c == 0 ? options[option_index].name : nullptr;
		if ((name != nullptr && strcmp(name, "angle-bin") == 0) || c == 'D' || c == 'd')
			sscanf(optarg, "%lf", &dangle);
		else if ((name != nullptr && strcmp(name, "format") == 0) || c == 'F' || c == 'f')
			sscanf(optarg, "%d", &format);
		else if ((name != nullptr && strcmp(name, "help") == 0) || c == 'H' || c == 'h')
			help = true;
		else if ((name != nullptr && strcmp(name, "input") == 0) || c == 'I' || c == 'i')
			snprintf(read_file, sizeof(read_file), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "key") == 0) || c == 'K' || c == 'k') {
			if (strcmp(optarg, "sector") == 0)
				key_mode = MB_PR_BSPATTERN_KEY_SECTOR;
			else if (strcmp(optarg, "angle") == 0)
				key_mode = MB_PR_BSPATTERN_KEY_ANGLE;
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "local-keys") == 0) || c == 'L' || c == 'l') {
			if (strcmp(optarg, "drop") == 0)
				drop_local = true;
			else if (strcmp(optarg, "keep") == 0)
				drop_local = false;
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "min-count") == 0) || c == 'N' || c == 'n')
			sscanf(optarg, "%d", &min_count);
		else if ((name != nullptr && strcmp(name, "output") == 0) || c == 'O' || c == 'o')
			snprintf(output_file, sizeof(output_file), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "verbose") == 0) || c == 'V' || c == 'v')
			verbose++;
		else
			errflg = true;
	}
	if (dangle <= 0.0 || dangle > 10.0)
		errflg = true;

	if (errflg) {
		fprintf(stderr, "usage: %s\n", usage_message);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_BAD_USAGE);
	}
	if (verbose == 1 || help) {
		fprintf(stderr, "\nProgram %s\n", program_name);
		fprintf(stderr, "MB-system Version %s\n", MB_VERSION);
	}
	if (help) {
		fprintf(stderr, "\n%s\n", help_message);
		fprintf(stderr, "\nusage: %s\n", usage_message);
		exit(MB_ERROR_NO_ERROR);
	}
	if (strlen(output_file) == 0)
		snprintf(output_file, sizeof(output_file), "%s.bsp", read_file);

	int error = MB_ERROR_NO_ERROR;
	double fit_sum[MBBP_FIT_NBINS];
	int fit_count[MBBP_FIT_NBINS];
	for (int i = 0; i < MBBP_FIT_NBINS; i++) {
		fit_sum[i] = 0.0;
		fit_count[i] = 0;
	}
	struct mb_pr_bspattern_struct pattern;
	mb_pr_bspattern_init(verbose, &pattern, key_mode, dangle, min_count, &error);
	int bslevel_settings[4] = {0, 0, 0, 0};
	long nbeams = 0;
	long npings_state[3] = {0, 0, 0};

	/* pass 1: seafloor angular response of the reference data */
	struct mb_pr_bspattern_struct check[MBBP_CHECKS];
	for (int c = 0; c < MBBP_CHECKS; c++)
		mb_pr_bspattern_init(verbose, &check[c], key_mode, dangle, min_count, &error);
	long ping_index = 0;
	if (mbbackpattern_pass(verbose, 0, read_file, format, fit_sum, fit_count, &pattern, bslevel_settings, &nbeams,
	                       npings_state, check, 0, &ping_index, &error) != MB_SUCCESS) {
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(error != MB_ERROR_NO_ERROR ? error : MB_ERROR_BAD_FORMAT);
	}

	/* the sonar's own calibration changes the levels per sector: the reference
	   data must all have it or all lack it */
	if (npings_state[MBBP_PINGS_CALIBRATED] > 0 && npings_state[MBBP_PINGS_UNCALIBRATED] > 0) {
		fprintf(stderr,
		        "\nThe reference data mix %ld pings with and %ld pings without the sonar's own backscatter calibration.\n"
		        "Make one table from each group (the notes above name the files with calibration).\n",
		        npings_state[MBBP_PINGS_CALIBRATED], npings_state[MBBP_PINGS_UNCALIBRATED]);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_BAD_PARAMETER);
	}
	pattern.sonar_calibration =
	    npings_state[MBBP_PINGS_CALIBRATED] > 0 ? MB_PR_BSPATTERN_SONARCAL_APPLIED : MB_PR_BSPATTERN_SONARCAL_NONE;

	/* leave out the sparse swath edge, for the fit and for the table */
	if (mb_pr_bspattern_incidence_range(verbose, MBBP_FIT_NBINS, MBBP_FIT_DANGLE, fit_count, min_count,
	                                    MB_PR_BSPATTERN_EDGE_FRACTION, &pattern.incidence_min, &pattern.incidence_max,
	                                    &error) != MB_SUCCESS) {
		fprintf(stderr, "\nNot enough data to fit the seafloor angular response (%ld beams)\n", nbeams);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_NOT_ENOUGH_DATA);
	}
	double angle[MBBP_FIT_NBINS], level[MBBP_FIT_NBINS], weight[MBBP_FIT_NBINS];
	int nfit = 0;
	long nedge = 0;
	for (int i = 0; i < MBBP_FIT_NBINS; i++) {
		const double angle_lo = i * MBBP_FIT_DANGLE;
		if (angle_lo < pattern.incidence_min - 0.001 || angle_lo > pattern.incidence_max - 0.001) {
			nedge += fit_count[i];
			continue;
		}
		if (fit_count[i] >= MAX(min_count, 1)) {
			angle[nfit] = (i + 0.5) * MBBP_FIT_DANGLE;
			level[nfit] = fit_sum[i] / fit_count[i];
			weight[nfit] = fit_count[i];
			nfit++;
		}
	}
	if (mb_pr_fit_gsab(verbose, nfit, angle, level, weight, pattern.gsab, &pattern.gsab_rms, &error) != MB_SUCCESS) {
		fprintf(stderr, "\nNot enough data to fit the seafloor angular response (%ld beams in %d angle bins)\n", nbeams,
		        nfit);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_NOT_ENOUGH_DATA);
	}
	pattern.nfit = nfit;
	for (int i = 0; i < nfit; i++) {
		pattern.fit_angle[i] = angle[i];
		pattern.fit_level[i] = level[i];
		pattern.fit_count[i] = (int)weight[i];
	}
	pattern.bslevel_mode = bslevel_settings[0];
	pattern.bslevel_slope = bslevel_settings[1];
	pattern.bslevel_lambert = bslevel_settings[2];
	if (verbose > 0) {
		fprintf(stderr, "\n%ld beams, GSAB fit over %d incidence angle bins: rms %.2f dB\n", nbeams - nedge, nfit, pattern.gsab_rms);
		fprintf(stderr, "  incidence angles %.1f to %.1f deg used; %ld beams beyond them (swath edge) left out\n",
		        pattern.incidence_min, pattern.incidence_max, nedge);
		fprintf(stderr, "  specular A %.2f dB, B %.2f deg; Lambert C %.2f dB, D %.2f; transitory E %.2f dB, F %.2f deg%s\n",
		        10.0 * log10(pattern.gsab[0]), pattern.gsab[1], 10.0 * log10(pattern.gsab[2]), pattern.gsab[3],
		        10.0 * log10(pattern.gsab[4]), pattern.gsab[5],
		        pattern.gsab[4] <= 10.0 * MB_PR_GSAB_LEVEL_MIN ? " (no transitory term)" : "");
		if (pattern.gsab[0] > 10.0 * MB_PR_GSAB_LEVEL_MIN)
			fprintf(stderr, "  BS45 %.2f dB, specular-to-oblique contrast (A - C) %.2f dB\n", mb_pr_gsab(pattern.gsab, 45.0),
			        10.0 * log10(pattern.gsab[0] / pattern.gsab[2]));
		else
			fprintf(stderr, "  BS45 %.2f dB, no specular term (A at its -100 dB limit)\n", mb_pr_gsab(pattern.gsab, 45.0));
	}

	/* pass 2: residuals per transmit sector and beam angle */
	const long npings_used = ping_index; /* pings used, counted in pass 0 */
	ping_index = 0;
	mbbackpattern_pass(verbose, 1, read_file, format, fit_sum, fit_count, &pattern, bslevel_settings, &nbeams,
	                   npings_state, check, npings_used / 2, &ping_index, &error);

	/* local keys: nearly all their beams in one half of the reference pings, so that
	   their table holds the seafloor where they were logged as well as the beam
	   pattern; left out of the table unless --local-keys=keep (their pings then
	   use the key of the same sector with the nearest pulse length) */
	long nbeams_table = 0;
	for (int k = 0; k < pattern.nkeys; k++)
		for (int i = 0; i < pattern.nbins; i++)
			nbeams_table += pattern.key[k].count[i];
	for (int k = pattern.nkeys - 1; k >= 0; k--) {
		double mean, mean_half;
		const long n = mb_pr_bspattern_key_beams(&pattern, pattern.key[k].sector, pattern.key[k].frequency,
		                                         pattern.key[k].pulse_length, &mean);
		const long n1 = mb_pr_bspattern_key_beams(&check[MBBP_CHECK_FIRST], pattern.key[k].sector, pattern.key[k].frequency,
		                                          pattern.key[k].pulse_length, &mean_half);
		const long n2 = mb_pr_bspattern_key_beams(&check[MBBP_CHECK_SECOND], pattern.key[k].sector,
		                                          pattern.key[k].frequency, pattern.key[k].pulse_length, &mean_half);
		if (n <= 0 || n1 + n2 <= 0 || (double)MIN(n1, n2) >= MB_PR_BSPATTERN_LOCAL_SHARE * (n1 + n2))
			continue;
		if (pattern.nlocal == 0)
			fprintf(stderr,
			        "\nWarning: keys whose beams come from one part of the reference data (less than %.0f%% in one half\n"
			        "of the pings); their table holds the seafloor where they were logged as well as the beam pattern%s:\n",
			        100.0 * MB_PR_BSPATTERN_LOCAL_SHARE, drop_local ? ", so they are left out (mbprocess\n"
			                      "corrects their pings with the key of the same sector with the nearest pulse length)" : "");
		fprintf(stderr, "  sector %d, frequency %.1f kHz, pulse %.4f s: %ld beams (%.2f%% of the table), %.1f%% in the first half, "
		                "mean residual %.2f dB\n",
		        pattern.key[k].sector, 0.001 * pattern.key[k].frequency, pattern.key[k].pulse_length, n,
		        nbeams_table > 0 ? 100.0 * n / nbeams_table : 0.0, 100.0 * n1 / (n1 + n2), mean);
		pattern.nlocal++;
		if (drop_local)
			mb_pr_bspattern_remove_key(verbose, &pattern, k, &error);
	}
	if (!drop_local)
		pattern.nlocal = 0;
	mb_pr_bspattern_finish(verbose, &pattern, &error);

	/* does the table change within the reference data? */
	for (int c = 0; c < MBBP_CHECKS; c++)
		mb_pr_bspattern_finish(verbose, &check[c], &error);
	int nbins_half = 0;
	int nbins_parity = 0;
	if (mb_pr_bspattern_compare(verbose, &check[MBBP_CHECK_FIRST], &check[MBBP_CHECK_SECOND], &nbins_half,
	                            &pattern.half_rms, &error) != MB_SUCCESS ||
	    mb_pr_bspattern_compare(verbose, &check[MBBP_CHECK_ODD], &check[MBBP_CHECK_EVEN], &nbins_parity,
	                            &pattern.parity_rms, &error) != MB_SUCCESS) {
		pattern.half_rms = -1.0;
		pattern.parity_rms = -1.0;
	}
	for (int c = 0; c < MBBP_CHECKS; c++)
		mb_pr_bspattern_free(verbose, &check[c], &error);
	const double change = mb_pr_bspattern_change(&pattern);
	if (verbose > 0) {
		if (change >= 0.0)
			fprintf(stderr, "Tables from the first and second half of the pings differ by %.2f dB rms (%d bins), from "
			                "alternate blocks of %d pings by %.2f dB (%d bins): change %.2f dB\n",
			        pattern.half_rms, nbins_half, MBBP_PARITY_BLOCK, pattern.parity_rms, nbins_parity, change);
		else
			fprintf(stderr, "Too few pings to compare tables from the two halves of the reference data\n");
	}
	if (change > MB_PR_BSPATTERN_CHANGE_LIMIT)
		fprintf(stderr,
		        "\nWarning: the table from the first half of the reference pings differs from the table from the\n"
		        "second half by %.2f dB rms beyond the sampling noise. The seafloor (or the sonar) changes within\n"
		        "the reference data, and the table holds some of that change: check it on other lines before use.\n",
		        change);
	if (mb_pr_bspattern_write(verbose, output_file, program_name, &pattern, &error) != MB_SUCCESS) {
		fprintf(stderr, "\nUnable to write beam pattern table: %s\n", output_file);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(error);
	}
	if (verbose > 0) {
		fprintf(stderr, "%ld beams more than %.0f dB from the fitted curve left out of the table\n", pattern.noutliers,
		        pattern.outlier_limit);
		fprintf(stderr, "%d keys written to %s (mean residual removed: %.2f dB)\n", pattern.nkeys, output_file,
		        pattern.offset);
	}
	mb_pr_bspattern_free(verbose, &pattern, &error);

	exit(MB_ERROR_NO_ERROR);
}
/*--------------------------------------------------------------------*/
