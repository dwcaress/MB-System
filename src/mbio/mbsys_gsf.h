/*--------------------------------------------------------------------
 *    The MB-system:	mbsys_gsf.h	6/10/97
 *
 *    Copyright (c) 1998-2025 by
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
 * mbsys_gsf.h defines the data structures used by MBIO functions
 * to store data from the Generic Sensor Format (GSF).
 * The MBIO representation of GSF is:
 *      MBF_GSFGENMB : MBIO ID 121
 *
 *
 * Author:	D. W. Caress
 * Date:	March 5, 1998
 *
 *
 */
/*
 * Notes on the MBF_GSFGENMB data format:
 *   1. The underlying data format is the Generic Sensor Format (GSF)
 *      developed by Shannon Byrne of SAIC. The GSF format stores swath
 *      bathymetry, single beam bathymetry, and other data.
 *   2. This MBIO i/o module accesses swath bathymtry data stored in
 *      the GSF format using the gsflib library also written at SAIC.
 *      The gsflib calls translate the data from scaled short integers
 *      (big endian) stored in the file to double values. The sensor
 *      specific values held in the GSF data stream are not
 *      accessed by this module. However, all of the GSF records
 *      and the included information are passed when mb_get_all,
 *      mb_put_all, and the mb_buffer routines are used for
 *      reading and writing.
 *
 */

#ifndef MBSYS_GSF_H_
#define MBSYS_GSF_H_

#include "gsf.h"
#include "gsf_ft.h"
#include "gsf_enc.h"

/* MB-System's own flags recording the level state of R2Sonic beam amplitudes
    and snippets (mbsys_gsf_extract_radiometry(), mbsys_gsf_insert_radiometry()).
    Beam amplitudes: three of the application flags of the ping_flags field
    (GSF_PING_USER_FLAG_13 to _15), unused in the R2Sonic files written by Qimera:
    - AMP_DB: the amplitudes were converted from magnitudes to dB by
      mbcopy --amplitude-to-db (mbsys_gsf_amplitude_to_db())
    - AMP_REDUCED: they have been reduced to backscattering strength by mbprocess
      (BSLEVELMODE), with the area of the actual seafloor
    - AMP_PATTERN: the residual beam pattern table was subtracted (BSPATTERNMODE)
    Snippets (BRB intensity): flags of the applied_corrections field, above the
    GSF_INTENSITY_* flags of the GSF library:
    - DB: the samples hold dB values, stored as
        sample = (dB + MBSYS_GSF_INTENSITY_DB_OFFSET) * MBSYS_GSF_INTENSITY_DB_SCALE
      in fields of at least 16 bits, 0 meaning no value; set by
      mbcopy --amplitude-to-db
    - REDUCED and PATTERN: as for the amplitudes */
#define MBSYS_GSF_PING_AMP_DB 0x2000u
#define MBSYS_GSF_PING_AMP_REDUCED 0x4000u
#define MBSYS_GSF_PING_AMP_PATTERN 0x8000u
#define MBSYS_GSF_INTENSITY_DB 0x80000000u
#define MBSYS_GSF_INTENSITY_REDUCED 0x40000000u
#define MBSYS_GSF_INTENSITY_PATTERN 0x20000000u
#define MBSYS_GSF_INTENSITY_DB_OFFSET 300.0
#define MBSYS_GSF_INTENSITY_DB_SCALE 100.0

/* internal data structure */
struct mbsys_gsf_struct {
	int kind;
	gsfDataID dataID;
	gsfRecords records;
};

/* Motion of the ship from the attitude records of a file, collected by mbr_gsfgenmb
    in saveptr1 of the mbio descriptor for mbsys_gsf_ttimes(). Motion sensors log up
    to 200 samples per second and more; a sample every 0.02 s is enough, as the roll
    of even a small boat follows a straight line between them within 0.01 degrees. */
#define MBSYS_GSF_ATTITUDE_INTERVAL 0.02 /* seconds */
struct mbsys_gsf_attitude_struct {
	int num;
	int num_alloc;
	double *time_d; /* seconds since 1970, increasing */
	double *roll;   /* degrees */
	double *pitch;  /* degrees */
	double *heading; /* degrees, without steps at 360 */
};

#ifdef __cplusplus
extern "C" {
#endif

/* system specific function prototypes */
int mbsys_gsf_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_gsf_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_gsf_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss, int *error);
int mbsys_gsf_sonartype(int verbose, void *mbio_ptr, void *store_ptr, int *sonartype, int *error);
int mbsys_gsf_sidescantype(int verbose, void *mbio_ptr, void *store_ptr, int *ss_type, int *error);
int mbsys_gsf_amplitudetype(int verbose, void *mbio_ptr, void *store_ptr, int *amp_type, int *error);
int mbsys_gsf_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                      double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss, char *beamflag,
                      double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                      double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mbsys_gsf_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon,
                     double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag, double *bath,
                     double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack,
                     double *ssalongtrack, char *comment, int *error);
int mbsys_gsf_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes, double *angles,
                     double *angles_forward, double *angles_null, double *heave, double *alongtrack_offset, double *draft,
                     double *ssv, int *error);
int mbsys_gsf_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error);
int mbsys_gsf_gains(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transmit_gain, double *pulse_length,
                    double *receive_gain, int *error);
int mbsys_gsf_sonarsettings(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *frequency,
                            double *sample_rate, double *tx_pulse_width, double *power_selection, double *gain_selection,
                            double *absorption, double *spreading, double *sound_velocity, double *beamwidth_tx,
                            double *beamwidth_rx, int *error);
int mbsys_gsf_extract_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int *kind, int *nbeams,
                                 int *amp_state, int *ss_state, double *bs_normal, double *bs_oblique,
                                 double *crossover_angle, double *range_normal, double *calibration_offset,
                                 double *soundspeed, int *sector, double *frequency, double *pulse_length,
                                 double *absorption, double *source_level, double *receive_sensitivity, double *tvg,
                                 double *ss_mean, double *rx_angle, int *error);
int mbsys_gsf_insert_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int amp_state, int ss_state, int *error);
int mbsys_gsf_amplitude_to_db(int verbose, void *store_ptr, int *error);
int mbsys_gsf_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth,
                               double *altitude, int *error);
int mbsys_gsf_insert_altitude(int verbose, void *mbio_ptr, void *store_ptr, double transducer_depth, double altitude, int *error);
int mbsys_gsf_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                          double *navlat, double *speed, double *heading, double *draft, double *roll, double *pitch,
                          double *heave, int *error);
int mbsys_gsf_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon, double navlat,
                         double speed, double heading, double draft, double roll, double pitch, double heave, int *error);
int mbsys_gsf_extract_svp(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nsvp, double *depth, double *velocity,
                          int *error);
int mbsys_gsf_insert_svp(int verbose, void *mbio_ptr, void *store_ptr, int nsvp, double *depth, double *velocity, int *error);
int mbsys_gsf_copy(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error);
int mbsys_gsf_setscalefactors(int verbose, int reset_all, gsfSwathBathyPing *mb_ping, int *error);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif  /* MBSYS_GSF_H_ */
