/*--------------------------------------------------------------------
 *    The MB-system:	mbsys_r2sonic.h	12/8/2026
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
/**
 * @file
 * @brief Define the data structures used by MBIO functions
 * to store bathymetry from R2Sonic multibeam sonars (Sonic 2020,
 * 2022, 2024, 2026) recorded as the sonar's own uplink packets.
 * @details The formats associated with this i/o module are:
 *  - MBF_R2SONICR (MBIO ID 271): R2Sonic packets as logged (*.bath,
 *    *.r2sc), read only
 *  - MBF_R2SONICP (MBIO ID 272): R2Sonic packets with MB-System
 *    processing packets, read and write
 */
/*
 * Notes on the MBSYS_R2SONIC data structure:
 *   1. R2Sonic sonar heads send their data as packets, logged unchanged in
 *      *.bath or *.r2sc files (bathymetry) and *.wc files (water column).
 *      All values are big-endian. Every packet starts with a 12 byte header:
 *        u32 packet name (4 characters, e.g. "BTH0")
 *        u32 packet size in bytes, header included
 *        u32 data stream id
 *      followed by sections, each starting with u16 section name
 *      (2 characters) and u16 section size in bytes, section header
 *      included.
 *   2. Bathymetry packet BTH0, sections used here:
 *        H0 (116 bytes): char model[12], char serial[12], u32 time seconds
 *           and u32 nanoseconds (UTC since 1970), u32 ping number, f32 ping
 *           period (s), sound speed (m/s), frequency (Hz), transmit power
 *           (dB re 1 uPa at 1 m), transmit pulse width (s), transmit
 *           beamwidths vertical and horizontal (rad), transmit steering
 *           vertical and horizontal (rad), u32 transmit misc info, f32
 *           receive bandwidth (Hz), receive sample rate (Hz), range setting
 *           (m), receive gain (dB), spreading (dB), absorption (dB/km),
 *           receive tilt (rad), u32 receive misc info, u16 reserved,
 *           u16 number of points.
 *        R0: f32 scaling factor, u16 range[points]; the two-way travel time
 *           of point i is range[i] * scaling factor (s), 0 = no detection.
 *        A0: f32 first and last beam angle (rad), f32 more info[6];
 *           beams equally spaced in angle between the first and the last.
 *           more info[0], documented as reserved, holds the roll the sonar
 *           head received (rad, positive port up).
 *        A2: f32 first angle, f32 scaling factor, f32 more info[6], u16
 *           angle step[points] (equidistant beams); not read (no sample
 *           files), such pings are skipped.
 *        I1: f32 scaling factor, u16 intensity[points]; intensity in
 *           micropascals is intensity[i] * scaling factor.
 *        Q0: u32 quality[(points + 7) / 8], four bits per point, the first
 *           point in the high four bits of the first byte. Bit 0 brightness
 *           test passed, bit 1 colinearity test passed, bit 2 magnitude
 *           (amplitude) detection, bit 3 phase detection; 0 = no detection.
 *        G0, G1 (depth gates) and unknown sections are kept but not used.
 *      The beam angles are relative to the receive array, positive to
 *      starboard (the first point is the port side point). A0 more info[1]
 *      to [3] are documented as the projector Z, Y and X offsets (m).
 *   3. The R2Sonic packets do not hold navigation, heading, attitude or
 *      sensor depth. These come from another system and are merged by
 *      mbpreprocess (for an iXblue PHINS, convert its *.ph log with
 *      mbphins2fnv). Reading format 271, the navigation, heading, speed,
 *      attitude and sensor depth are zero, and the bathymetry is calculated
 *      from the travel times and beam angles with straight rays at the H0
 *      sound speed, relative to the sonar head.
 *   4. Format 272 is written by mbpreprocess and the processing programs.
 *      It holds the vendor packets unchanged and adds packets with the same
 *      12 byte header (stream id 0), which vendor software can skip by
 *      their size:
 *        MBS0  asynchronous navigation and attitude samples (the full
 *              series merged by mbpreprocess, e.g. 100 Hz from a PHINS):
 *              u32 number of samples (at most 256), then per sample
 *              f64 time_d (s), f64 longitude, f64 latitude (deg), f32 speed
 *              (km/h), heading (deg), sensor depth (m, positive down),
 *              roll, pitch (deg, MB-System signs) and heave (m, positive
 *              up); 48 bytes per sample. Read as MB_DATA_NAV1 records.
 *        MBP0  processed ping, written just before the BTH0 packet it
 *              belongs to: u32 ping number, f64 time_d, f64 longitude,
 *              f64 latitude, f32 speed, heading, sensor depth, roll, pitch,
 *              heave, sound speed used (m/s), u32 number of beams, then
 *              per beam u8 beam flag, f32 depth, acrosstrack and
 *              alongtrack distance (m); 13 bytes per beam.
 *        MBC0  comment: the text, zero terminated and padded to a
 *              multiple of 4 bytes.
 *      An MBP0 packet only applies to the next BTH0 packet with the same
 *      ping number; any other BTH0 packet is read as in format 271.
 *   5. Water column (format 271 only): the WCD0 packets of a ping (one H0
 *      header and one A1 beam angle section, then many M1 magnitude or M2
 *      magnitude and phase sections, each holding samples of some beams)
 *      are assembled into one MB_DATA_WATER_COLUMN record:
 *        M1, M2: u32 ping number, f32 scaling factor (reserved), u32 total
 *           samples of the ping, u32 first sample, u16 samples, u16 total
 *           beams, u16 first beam, u16 beams, u32 reserved[2], then per beam
 *           and sample u16 magnitude (M2: and s16 phase).
 *        A1: f32 more info[6] as in A0, f32 angle[beams] (rad, relative to
 *           the receive array, positive to starboard).
 *      A ping ends at a packet of another ping, a BTH0 packet or the end of
 *      the file. Only the magnitudes are kept; samples whose section is
 *      missing are 0. Packets of a ping whose H0 and A1 are not in the file
 *      (a ping begun in the previous file) are skipped, and a ping that
 *      continues in the next file keeps the samples read. mb_extract_wc()
 *      gives the amplitudes as 20 log10(magnitude), dB re 1 unit (the
 *      magnitudes include the sonar's gain and TVG), and the beam angles
 *      from the vertical as the A1 angle minus A1 more info[0] (the roll,
 *      positive port up, as in A0). The water column files (*.wc) are read
 *      with -F271; mb_get_format() does not recognise their name.
 *      Other packets are skipped.
 *   6. Preprocessing (mbpreprocess) interpolates the merged navigation,
 *      heading, sensor depth and attitude at the ping time, moves the
 *      position to the sonar with the platform model, and calculates the
 *      bathymetry from the travel times and beam angles with the attitude at
 *      transmit and receive time and the sonar's angular offsets (bias
 *      parameters) from the platform model (mb_beaudoin), with straight rays
 *      at the H0 sound speed. The beam angle sign follows the R2Sonic
 *      documentation; the relation between beam angle and roll (beams turn
 *      to starboard as the sonar rolls starboard up) was checked on the
 *      seafloor with PHINS attitude. Each ping keeps the merged samples
 *      since the previous ping (one second before the first ping of a file)
 *      as MBS0 packets: the series as merged, at the navigation sensor.
 */

#ifndef MBSYS_R2SONIC_H_
#define MBSYS_R2SONIC_H_

#include <stdbool.h>

/* packet and section names as big-endian 32 and 16 bit integers */
#define MBSYS_R2SONIC_BTH0 0x42544830 /* "BTH0" */
#define MBSYS_R2SONIC_WCD0 0x57434430 /* "WCD0" */
#define MBSYS_R2SONIC_MBS0 0x4d425330 /* "MBS0" */
#define MBSYS_R2SONIC_MBP0 0x4d425030 /* "MBP0" */
#define MBSYS_R2SONIC_MBC0 0x4d424330 /* "MBC0" */
#define MBSYS_R2SONIC_H0 0x4830 /* "H0" */
#define MBSYS_R2SONIC_R0 0x5230 /* "R0" */
#define MBSYS_R2SONIC_A0 0x4130 /* "A0" */
#define MBSYS_R2SONIC_A2 0x4132 /* "A2" */
#define MBSYS_R2SONIC_I1 0x4931 /* "I1" */
#define MBSYS_R2SONIC_Q0 0x5130 /* "Q0" */
#define MBSYS_R2SONIC_A1 0x4131 /* "A1" */
#define MBSYS_R2SONIC_M1 0x4d31 /* "M1" */
#define MBSYS_R2SONIC_M2 0x4d32 /* "M2" */

/* sizes */
#define MBSYS_R2SONIC_HEADER_SIZE 12
#define MBSYS_R2SONIC_H0_SIZE 116
#define MBSYS_R2SONIC_MAXBEAMS 1024
#define MBSYS_R2SONIC_MAXPACKET 65536
#define MBSYS_R2SONIC_MAXASYNC_PACKET 256
#define MBSYS_R2SONIC_ASYNC_SAMPLE_SIZE 48
#define MBSYS_R2SONIC_MBP0_HEAD_SIZE 60
#define MBSYS_R2SONIC_MBP0_BEAM_SIZE 13
#define MBSYS_R2SONIC_COMMENT_LENGTH 256
#define MBSYS_R2SONIC_MAXWCSAMPLES 1048576 /* samples per beam of a water column ping */
#define MBSYS_R2SONIC_NAME_LENGTH 13

/* Q0 quality bits */
#define MBSYS_R2SONIC_QUALITY_BRIGHTNESS 0x01
#define MBSYS_R2SONIC_QUALITY_COLINEARITY 0x02
#define MBSYS_R2SONIC_QUALITY_MAGNITUDE 0x04
#define MBSYS_R2SONIC_QUALITY_PHASE 0x08

/* asynchronous navigation and attitude sample */
struct mbsys_r2sonic_async_struct {
	double time_d;      /* s since 1970 */
	double navlon;      /* deg */
	double navlat;      /* deg */
	double speed;       /* km/h */
	double heading;     /* deg */
	double sensordepth; /* m, positive down */
	double roll;        /* deg, positive starboard up */
	double pitch;       /* deg, positive forward up */
	double heave;       /* m, positive up */
};

/* internal data structure */
struct mbsys_r2sonic_struct {
	int kind; /* MB_DATA_DATA, MB_DATA_NAV1, MB_DATA_WATER_COLUMN or MB_DATA_COMMENT */

	/* BTH0 packet as read, written unchanged by format 272 */
	unsigned int bth_size;
	char bth[MBSYS_R2SONIC_MAXPACKET];

	/* H0 values */
	unsigned int stream_id;
	char model[MBSYS_R2SONIC_NAME_LENGTH];
	char serial[MBSYS_R2SONIC_NAME_LENGTH];
	unsigned int time_seconds;
	unsigned int time_nanoseconds;
	unsigned int ping_number;
	float ping_period;
	float sound_speed;
	float frequency;
	float tx_power;
	float tx_pulse_width;
	float tx_beamwidth_vert;
	float tx_beamwidth_horiz;
	float tx_steering_vert;
	float tx_steering_horiz;
	unsigned int tx_misc_info;
	float rx_bandwidth;
	float rx_sample_rate;
	float rx_range;
	float rx_gain;
	float rx_spreading;
	float rx_absorption;
	float rx_mount_tilt;
	unsigned int rx_misc_info;
	unsigned short reserved;
	unsigned short points;

	/* per beam values from R0, A0, I1, Q0 */
	float angle_first;  /* rad */
	float angle_last;   /* rad */
	float angle_more_info[6];
	int nbeams;
	double ttime[MBSYS_R2SONIC_MAXBEAMS];     /* two-way travel time (s) */
	double angle[MBSYS_R2SONIC_MAXBEAMS];     /* beam angle (rad), relative to the head */
	double intensity[MBSYS_R2SONIC_MAXBEAMS]; /* micropascals */
	unsigned char quality[MBSYS_R2SONIC_MAXBEAMS];

	/* processed values (MBP0, or calculated for format 271) */
	bool processed; /* true if read from MBP0 or inserted */
	double time_d;
	double navlon;
	double navlat;
	double speed;
	double heading;
	double sensordepth;
	double roll;
	double pitch;
	double heave;
	double soundspeed_used;
	char beamflag[MBSYS_R2SONIC_MAXBEAMS];
	double bath[MBSYS_R2SONIC_MAXBEAMS];
	double bathacrosstrack[MBSYS_R2SONIC_MAXBEAMS];
	double bathalongtrack[MBSYS_R2SONIC_MAXBEAMS];

	/* asynchronous samples: the samples of an MB_DATA_NAV1 record, or the
	    samples written as MBS0 packets before a ping */
	int n_async;
	int n_async_alloc;
	struct mbsys_r2sonic_async_struct *async;

	/* preprocessing state: once pings are preprocessed the samples come from
	    the merged series, and MBS0 packets of a format 272 input are skipped */
	bool preprocessing;
	double preprocess_last_time; /* time of the last ping preprocessed */

	/* water column ping (WCD0 packets, format 271) */
	unsigned int wc_ping_number;
	double wc_time_d;
	float wc_sound_speed;   /* m/s */
	float wc_sample_rate;   /* Hz */
	float wc_steering_vert; /* rad */
	float wc_more_info[6];  /* A1 more info */
	int wc_nbeams;
	double wc_angle[MBSYS_R2SONIC_MAXBEAMS]; /* rad, relative to the receive array */
	unsigned int wc_total_samples;           /* samples per beam of the ping, 0 = none yet */
	int wc_nsamples[MBSYS_R2SONIC_MAXBEAMS]; /* last sample read + 1 */
	size_t wc_alloc;                         /* magnitudes allocated */
	unsigned short *wc_magnitude;            /* [beam][sample] */

	/* comment */
	char comment[MBSYS_R2SONIC_COMMENT_LENGTH];
};

/* system specific function prototypes */
int mbsys_r2sonic_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_r2sonic_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_r2sonic_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss,
                             int *error);
int mbsys_r2sonic_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                          double *navlon, double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss,
                          char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack,
                          double *ss, double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mbsys_r2sonic_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon,
                         double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag,
                         double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                         double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mbsys_r2sonic_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes,
                         double *angles, double *angles_forward, double *angles_null, double *heave,
                         double *alongtrack_offset, double *draft, double *ssv, int *error);
int mbsys_r2sonic_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error);
int mbsys_r2sonic_gains(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transmit_gain,
                        double *pulse_length, double *receive_gain, int *error);
int mbsys_r2sonic_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth,
                                   double *altitude, int *error);
int mbsys_r2sonic_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                              double *navlon, double *navlat, double *speed, double *heading, double *draft, double *roll,
                              double *pitch, double *heave, int *error);
int mbsys_r2sonic_extract_nnav(int verbose, void *mbio_ptr, void *store_ptr, int nmax, int *kind, int *n, int *time_i,
                               double *time_d, double *navlon, double *navlat, double *speed, double *heading,
                               double *draft, double *roll, double *pitch, double *heave, int *error);
int mbsys_r2sonic_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon,
                             double navlat, double speed, double heading, double draft, double roll, double pitch,
                             double heave, int *error);
int mbsys_r2sonic_copy(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error);
int mbsys_r2sonic_pingnumber(int verbose, void *mbio_ptr, unsigned int *pingnumber, int *error);
int mbsys_r2sonic_extract_wcdimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams,
                                       int *nsamples_max, int *error);
int mbsys_r2sonic_extract_wc(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int nsamples_alloc,
                             int *kind, int time_i[7], double *time_d, int *nbeams, int *nsamples_max, int *swath,
                             double *angle_across, double *angle_along, double *sample_interval, double *soundspeed,
                             int *start_sample, int *nsamples, double *detect_sample, float *amplitude, int *error);
int mbsys_r2sonic_preprocess(int verbose, void *mbio_ptr, void *store_ptr, void *platform_ptr, void *preprocess_pars_ptr,
                             int *error);

/* packet functions shared by the format 271 and 272 i/o modules */
int mbsys_r2sonic_read_packet(int verbose, void *mbio_ptr, char *buffer, unsigned int *name, unsigned int *size,
                              bool *in_buffer, int *error);
int mbsys_r2sonic_parse_bth0(int verbose, void *mbio_ptr, struct mbsys_r2sonic_struct *store, const char *buffer,
                             unsigned int size, int *error);
int mbsys_r2sonic_calc_bathymetry(int verbose, struct mbsys_r2sonic_struct *store, int *error);
int mbsys_r2sonic_async_alloc(int verbose, struct mbsys_r2sonic_struct *store, int n, int *error);
int mbsys_r2sonic_wcd0_ping(const char *buffer, unsigned int size, unsigned int *ping_number, bool *has_h0);
int mbsys_r2sonic_parse_wcd0(int verbose, struct mbsys_r2sonic_struct *store, const char *buffer, unsigned int size,
                             bool *active, bool *has_a1, int *error);

#endif /* MBSYS_R2SONIC_H_ */
