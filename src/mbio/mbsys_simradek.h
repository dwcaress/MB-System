/*--------------------------------------------------------------------
 *    The MB-system:	mbsys_simradek.h	29/11/2026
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
/**
 * @file
 * @brief Define the data structures used by MBIO functions
 * to store water column data of Simrad and Kongsberg single beam
 * echosounders (EK60, EK80, EA640, EA440, ES60, ES70, ES80) recorded
 * in *.raw files.
 * @details The formats associated with this i/o module are:
 *  - MBF_SIMEKRAW (MBIO ID 177)
 */
/*
 * Notes on the MBSYS_SIMRADEK data structure:
 *   1. The *.raw files of two software families are read: EK60, ES60 and
 *      ES70 files start with a CON0 configuration datagram and hold RAW0
 *      sample datagrams; EK80, ES80, EA640 and EA440 files start with an
 *      XML0 configuration datagram and hold RAW3 sample datagrams with
 *      power or complex samples. The format is read only.
 *   2. Each transceiver channel (one frequency) is one beam of a ping. The
 *      beam number is the channel's index in the configuration, the same for
 *      the whole file; a channel without samples in a ping has no samples.
 *      A ping holds the sample datagrams of one ping time.
 *   3. The water column samples (mb_extract_wc) are the volume backscattering
 *      strength Sv (dB re 1 m^-1, the default), the received power Pr (dB
 *      re 1 W), the target strength TS (dB re 1 m^2) or the split-beam
 *      alongship or athwartship angle (degrees), as chosen with
 *      mbsys_simradek_set_value(). Sv and TS use the calibration of the file
 *      (gain and, for Sv, Sa correction for the pulse duration, equivalent beam
 *      angle, transmit power, sound speed and absorption). The angles come
 *      from the angle bytes of power data or from the phases of the sectors of
 *      complex data (4 sectors, or 3 with or without a centre element);
 *      channels without them have no samples for the angle values.
 *      FM (broadband) pings are pulse compressed with the replica of their
 *      transmit pulse (through the file's filters) and calibrated at the centre
 *      frequency, with the broadband calibration of the transducer where the
 *      file has one; without the filters they stay uncompressed received power.
 *   4. Complex samples are converted to received power as by Kongsberg and
 *      echopype: the mean of the transducer sectors, the transceiver and
 *      transducer impedances, and for Sv the effective pulse duration of the
 *      transmit pulse passed through the FIL1 filters of the file.
 *   5. One bathymetry value per channel: the bottom depth below the sea
 *      surface (positive down) from BOT0 or DEP0 datagrams (in the file or
 *      in a *.bot or *.out file of the same name), else from NMEA DPT or DBT
 *      depth sentences written by the echosounder.
 *   6. Positions are those of the NMEA position sentences (GGA, GLL, RMC),
 *      interpolated at the ping time; no lever arm is applied.
 *   7. The transducer depth of each channel and the sensor depth include the
 *      heave at the ping time; the heave (recorded positive down) is returned
 *      positive up.
 */

#ifndef MBSYS_SIMRADEK_H_
#define MBSYS_SIMRADEK_H_

/* software families */
#define MBSYS_SIMRADEK_FAMILY_UNKNOWN 0
#define MBSYS_SIMRADEK_FAMILY_EK60 1 /* CON0 and RAW0 datagrams */
#define MBSYS_SIMRADEK_FAMILY_EK80 2 /* XML0 and RAW3 datagrams */

/* values returned as water column samples */
#define MBSYS_SIMRADEK_VALUE_SV 0 /* volume backscattering strength (dB re 1 m^-1) */
#define MBSYS_SIMRADEK_VALUE_PR 1 /* received power (dB re 1 W) */
#define MBSYS_SIMRADEK_VALUE_TS 2 /* target strength (dB re 1 m^2) */
#define MBSYS_SIMRADEK_VALUE_ALONG 3   /* split-beam alongship angle (deg, physical) */
#define MBSYS_SIMRADEK_VALUE_ATHWART 4 /* split-beam athwartship angle (deg, physical) */

/* pulse forms */
#define MBSYS_SIMRADEK_PULSE_CW 0
#define MBSYS_SIMRADEK_PULSE_FM 1

/* sizes */
#define MBSYS_SIMRADEK_MAXCHANNELS 32
#define MBSYS_SIMRADEK_MAXTABLE 16
#define MBSYS_SIMRADEK_MAXSAMPLES 1000000
#define MBSYS_SIMRADEK_CHANNELID_LENGTH 129
#define MBSYS_SIMRADEK_NAME_LENGTH 64
#define MBSYS_SIMRADEK_COMMENT_LENGTH 256

/* configuration of one transceiver channel */
struct mbsys_simradek_channel {
	char channel_id[MBSYS_SIMRADEK_CHANNELID_LENGTH];
	char transceiver_type[MBSYS_SIMRADEK_NAME_LENGTH]; /* GPT, WBT, WBT HP, ... */
	char transducer_name[MBSYS_SIMRADEK_NAME_LENGTH];
	double frequency;              /* nominal frequency (Hz) */
	double equivalent_beam_angle;  /* dB re 1 sr */
	double beamwidth_alongship;    /* deg */
	double beamwidth_athwartship;  /* deg */
	int beam_type;                 /* 0 single beam, 1 split beam (4 sectors), 17, 49, 65, 81 3 sectors */
	double angle_sensitivity_alongship;   /* electrical degrees per degree */
	double angle_sensitivity_athwartship;
	double angle_offset_alongship;        /* deg */
	double angle_offset_athwartship;
	int ntable;                    /* entries of the CW pulse duration, gain and Sa tables */
	double pulse_table[MBSYS_SIMRADEK_MAXTABLE]; /* s */
	double gain_table[MBSYS_SIMRADEK_MAXTABLE];  /* dB */
	double sa_table[MBSYS_SIMRADEK_MAXTABLE];    /* dB */
	double impedance_transceiver;  /* ohm, 0 = unknown */
	double rx_sample_frequency;    /* receiver sampling frequency (Hz), 0 = unknown */
	double offset_x, offset_y, offset_z; /* transducer position (m), EK80 configuration */
	/* EK80 FIL1 filters: stage 1 (WBT) and stage 2 (pulse compression) */
	int nfilter[2];
	int decimation[2];
	float *filter[2];              /* nfilter complex coefficients (re, im) */
	int filter_alloc[2];
	double tau_cache_key[5];       /* pulse duration, start and end frequency, slope, fs of tau_cache */
	double tau_cache;              /* effective pulse duration (s), 0 = not computed */
	/* the transmit pulse through the filters (replica for pulse compression), complex (re, im) */
	float *replica;
	int nreplica;
	int replica_alloc;             /* floats */
	double replica_key[5];         /* pulse duration, start and end frequency, slope, fs of the replica */
	double replica_fs;             /* sampling frequency of the replica (Hz, after the decimations) */
	/* broadband calibration (EK80 FrequencyPar): rows of MBSYS_SIMRADEK_NPAR values */
	int npar;
	double *par;
	int par_alloc;                 /* doubles */
};

/* columns of the broadband calibration rows */
#define MBSYS_SIMRADEK_PAR_FREQUENCY 0
#define MBSYS_SIMRADEK_PAR_GAIN 1
#define MBSYS_SIMRADEK_PAR_IMPEDANCE 2
#define MBSYS_SIMRADEK_PAR_BEAMWIDTH_ALONG 3
#define MBSYS_SIMRADEK_PAR_BEAMWIDTH_ATHWART 4
#define MBSYS_SIMRADEK_PAR_OFFSET_ALONG 5
#define MBSYS_SIMRADEK_PAR_OFFSET_ATHWART 6
#define MBSYS_SIMRADEK_NPAR 7

/* samples of one channel in a ping */
struct mbsys_simradek_ping_channel {
	int present;                 /* samples of this channel are in the ping */
	int pulse_form;              /* MBSYS_SIMRADEK_PULSE_CW or _FM */
	double frequency;            /* CW frequency, FM start frequency (Hz) */
	double frequency_end;        /* FM end frequency (Hz) */
	double pulse_duration;       /* s */
	double sample_interval;      /* s */
	double transmit_power;       /* W */
	double slope;                /* taper of the transmit pulse */
	double sound_speed;          /* m/s */
	double absorption;           /* dB/m */
	double transducer_depth;     /* m below the sea surface at the ping time, heave included */
	double heave, roll, pitch, heading; /* RAW0 values (m positive down, deg) */
	int data_type;               /* RAW0 mode or RAW3 data type */
	int nsectors;                /* transducer sectors of complex samples, 0 = power samples */
	int offset;                  /* sample number of the first sample */
	int count;                   /* number of samples */
	float *power;                /* received power (dB re 1 W) per sample */
	int power_alloc;
	signed char *angles;         /* angle bytes per sample (athwartship, alongship), when angle_count > 0 */
	int angle_count;
	int angles_alloc;
	float *sectors;              /* complex samples (re, im) per sample and sector, when nsectors > 0 */
	int sectors_alloc;           /* floats */
	int compressed;              /* FM ping pulse compressed: power and sectors are matched filter output */
	double bottom_depth;         /* m below the sea surface, 0 = none */
};

/* internal data structure */
struct mbsys_simradek_struct {
	/* type of data record */
	int kind;

	/* configuration */
	int family;
	char sounder_name[MBSYS_SIMRADEK_NAME_LENGTH]; /* ER60, EK80, EA640, ... */
	int nchannels;
	struct mbsys_simradek_channel channel[MBSYS_SIMRADEK_MAXCHANNELS];

	/* EK80 environment */
	double env_sound_speed;      /* m/s, 0 = unknown */
	double env_temperature;      /* deg C */
	double env_salinity;         /* psu */
	double env_depth;            /* m, used as pressure (dbar) for the absorption */
	double env_acidity;          /* pH */

	/* ping time, navigation and attitude */
	double time_d;
	double longitude;
	double latitude;
	double speed;                /* km/hr */
	double heading;              /* deg */
	double roll, pitch, heave;   /* deg, deg, m (heave positive up) */
	double sensordepth;          /* m, transducer depth of the first channel with samples */

	/* samples */
	int value;                   /* MBSYS_SIMRADEK_VALUE_SV or _PR */
	struct mbsys_simradek_ping_channel ping[MBSYS_SIMRADEK_MAXCHANNELS];

	/* bathymetry: one bottom depth per channel */
	char beamflag[MBSYS_SIMRADEK_MAXCHANNELS];
	double bath[MBSYS_SIMRADEK_MAXCHANNELS];

	/* comment */
	char comment[MBSYS_SIMRADEK_COMMENT_LENGTH];
};

#ifdef __cplusplus
extern "C" {
#endif

/* system specific function prototypes */
int mbsys_simradek_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_simradek_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mbsys_simradek_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss,
                              int *error);
int mbsys_simradek_sonartype(int verbose, void *mbio_ptr, void *store_ptr, int *sonartype, int *error);
int mbsys_simradek_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                           double *navlon, double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss,
                           char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack,
                           double *ss, double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mbsys_simradek_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon,
                          double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag,
                          double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                          double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mbsys_simradek_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes,
                          double *angles, double *angles_forward, double *angles_null, double *heave,
                          double *alongtrack_offset, double *draft, double *ssv, int *error);
int mbsys_simradek_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error);
int mbsys_simradek_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth,
                                    double *altitude, int *error);
int mbsys_simradek_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d,
                               double *navlon, double *navlat, double *speed, double *heading, double *draft,
                               double *roll, double *pitch, double *heave, int *error);
int mbsys_simradek_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon,
                              double navlat, double speed, double heading, double draft, double roll, double pitch,
                              double heave, int *error);
int mbsys_simradek_extract_wcdimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams,
                                        int *nsamples_max, int *error);
int mbsys_simradek_extract_wc(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int nsamples_alloc, int *kind,
                              int time_i[7], double *time_d, int *nbeams, int *nsamples_max, int *swath,
                              double *angle_across, double *angle_along, double *sample_interval, double *soundspeed,
                              int *start_sample, int *nsamples, double *detect_sample, float *amplitude, int *error);
int mbsys_simradek_copy(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error);

/* format specific access used by mbwcdview */
/* choose the water column value (MBSYS_SIMRADEK_VALUE_SV or _PR) of the pings read after this call */
int mbsys_simradek_set_value(int verbose, void *mbio_ptr, int value, int *error);
/* the channels of the file: index i = beam number in mb_extract_wc(); channel_id needs
   nchannels_alloc * MBSYS_SIMRADEK_CHANNELID_LENGTH bytes; pulse_form of the last ping read */
int mbsys_simradek_channels(int verbose, void *mbio_ptr, void *store_ptr, int nchannels_alloc, int *nchannels,
                            char *channel_id, double *frequency, int *pulse_form, int *error);

/* effective pulse duration (s) of a CW or FM transmit pulse through the filters of a channel
   (internal, exposed for tests); 0 if it cannot be computed */
double mbsys_simradek_tau_effective(int verbose, struct mbsys_simradek_channel *channel, double pulse_duration,
                                    double frequency_start, double frequency_end, double slope, double fs);
/* the replica of a transmit pulse through the filters of a channel, kept in channel->replica
   (internal, used by the reader); returns its number of complex values, 0 if it cannot be made */
int mbsys_simradek_replica(int verbose, struct mbsys_simradek_channel *channel, double pulse_duration,
                           double frequency_start, double frequency_end, double slope, double fs);
/* receiver sampling frequency of a channel (Hz): recorded, else by transceiver type */
double mbsys_simradek_fs(const struct mbsys_simradek_channel *channel);
/* a broadband calibration value at frequency f by linear interpolation; false outside the table */
int mbsys_simradek_par(const struct mbsys_simradek_channel *channel, int column, double f, double *value);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* MBSYS_SIMRADEK_H_ */
