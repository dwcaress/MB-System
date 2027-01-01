/*--------------------------------------------------------------------
 *    The MB-system:  mb_define.h  4/21/96
 *
 *    Copyright (c) 1996-2025 by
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
 * @brief Define macros, types and functions used by MB-System 
 * 
 * Author:  D. W. Caress
 * Date:  April 21, 1996
 */

#ifndef MB_DEFINE_H_
#define MB_DEFINE_H_

#include <stdbool.h>
#include <stdint.h>

/* Define version and date for this release */
#define MB_VERSION "5.8.3beta38"
#define MB_VERSION_DATE "26 December 2026"

/* CMake supports current OS's and so there is only one form of RPC and XDR and no mb_config.h file */
#ifdef CMAKE_BUILD_SYSTEM

#ifdef _WIN32
  /* Windows lacks SunRPC/TIRPC, so use the mb_xdr_win32 replacement */
#  include <mb_xdr_win32.h>
#else
#  include <rpc/rpc.h>
#  include <rpc/types.h>
#  include <rpc/xdr.h>
#endif // end _WIN32

#else // End CMAKE_BUILD_SYSTEM, Begin Autotools section supporting legacy OS's

#include <mb_config.h>

#ifdef _WIN32
  /* https://www.zachburlingame.com/2011/05/resolving-redefinition-errors-betwen-ws2def-h-and-winsock-h/ */
#  ifndef WIN32
#    define WIN32
#  endif
#  include <WinSock2.h>
#  include <Windows.h>
#endif // end _WIN32

/* For XDR/RPC */
#ifndef _WIN32
# ifdef HAVE_RPC_RPC_H
#  include <rpc/rpc.h>
#  include <rpc/types.h>
#  include <rpc/xdr.h>
# else
#  ifdef HAVE_TIRPC_RPC_RPC_H
#   include <tirpc/rpc/rpc.h>
#   include <tirpc/rpc/types.h>
#   include <tirpc/rpc/xdr.h>
#  endif
# endif
#else
#	include "types_win32.h"
#endif

#endif // End Autotools section

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CMAKE_BUILD_SYSTEM // Begin Autotools section supporting legacy OS's

/* for Windows */
#if defined(_WIN32) && (_MSC_VER < 1800)
#if !defined(copysign)
#define copysign(x, y) _copysign(x, y)
#endif
#if !defined(log2)
#define log2(x) (log(x) / log(2))
#endif
#if !defined(rint)
#define rint(x) (floor((x) + 0.5))
#endif
#endif

#ifdef _WIN32
#define sleep Sleep
#define popen _popen
#define pclose _pclose
#define ftello ftell
#define fseeko fseek
#if !defined(isnan) && (_MSC_VER < 1900)
#  define isnan(x) _isnan(x)
#endif
#if !defined(inline) && (_MSC_VER < 1900)
#  define inline __inline
#endif
#endif

#endif // End Autotools section

/* type definitions of signed and unsigned char */
typedef unsigned char mb_u_char;

/* From stdint.h if available */
#if defined INT8_MAX || defined int8_t
typedef int8_t mb_s_char;
#else
typedef signed char mb_s_char;
#endif

/* type definitions of signed and unsigned long int (64 bit integer) */
typedef long long unsigned mb_u_long;
typedef long long mb_s_long;

/** Type definitions for structures used in beam angle calculations */
typedef struct {
  double x;
  double y;
  double z;
} mb_3D_vector;

typedef struct {
  double roll;
  double pitch;
  double heading;
} mb_3D_orientation;

/** declare buffer maximum */
#define MB_BUFFER_MAX 5000

/* maximum path length in characters */
#define MB_PATH_MAXLINE 1024
#define MB_PATHPLUS_MAXLINE 1152
#define MB_PATHPLUSPLUS_MAXLINE 2304

/* maximum comment length in characters */
#define MB_COMMENT_MAXLINE 1944

/* other string length defines */
#define MB_NAME_LENGTH 32
#define MB_LONGNAME_LENGTH 128
#define MB_DESCRIPTION_LENGTH 2048
#define MB_COMMAND_LENGTH 8192 // Windows command line maximum

/* maximum UDP packet size */
#define MB_UDP_SIZE_MAX 65536

/* typedef for path string */
typedef char mb_path[MB_PATH_MAXLINE];
typedef char mb_pathplus[MB_PATHPLUS_MAXLINE];
typedef char mb_pathplusplus[MB_PATHPLUSPLUS_MAXLINE];
typedef char mb_name[MB_NAME_LENGTH];
typedef char mb_longname[MB_LONGNAME_LENGTH];
typedef char mb_command[MB_COMMAND_LENGTH];

/* maximum number of threads created by an MB-System program/function */
#define MB_THREAD_MAX 16

/* maximum number of asynchronous data saved */
#define MB_ASYNCH_SAVE_MAX 10000

/* maximum size of SVP profiles */
#define MB_SVP_MAX 1024

/* maximum number of CTD samples per record */
#define MB_CTD_MAX 256

/* maximum number of asynchronous nav samples per record */
#define MB_NAV_MAX 256

/* maximum number of record types that can specified to have contents dumped during
   reading for debugging */
#define MB_NUM_DEBUG_RECORD_MAX 10

/* file mode (read or write) */
typedef enum {
  MB_FILEMODE_READ = 0,
  MB_FILEMODE_WRITE = 1,
} mb_filemode_enum;

/* types of  files used by swath sonar data formats */
#define MB_FILETYPE_NORMAL 1
#define MB_FILETYPE_SINGLE 2
#define MB_FILETYPE_XDR 3
#define MB_FILETYPE_GSF 4
#define MB_FILETYPE_NETCDF 5
#define MB_FILETYPE_SURF 6
#define MB_FILETYPE_SEGY 7
#define MB_FILETYPE_INPUT 8

/* settings for recursive datalist reading functions */
#define MB_DATALIST_LOOK_UNSET 0
#define MB_DATALIST_LOOK_NO 1
#define MB_DATALIST_LOOK_YES 2

/* settings for recursive imagelist reading functions */
#define MB_IMAGELIST_LOOK_UNSET 0
#define MB_IMAGELIST_LOOK_NO 1
#define MB_IMAGELIST_LOOK_YES 2

/* settings of i/o array dimension types */
#define MB_MEM_TYPE_NONE 0
#define MB_MEM_TYPE_BATHYMETRY 1
#define MB_MEM_TYPE_AMPLITUDE 2
#define MB_MEM_TYPE_SIDESCAN 3

/* declare PI if needed */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* the natural log of 2 is always useful */
#define MB_LN_2 0.69314718056

/* multiply this by degrees to get radians */
#define DTR 0.01745329251994329500

/* multiply this by radians to get degrees */
#define RTD 57.2957795130823230000

/* declare Golden Mean ratios */
#define GOLDEN_MEAN_SMALL 0.38197
#define GOLDEN_MEAN_LARGE 0.61803

/* time conversions */
#define MB_SECINYEAR 31536000.0
#define MB_SECINDAY 86400.0
#define MB_SECINHOUR 3600.0
#define MB_SECINMINUTE 60.0
#define MB_ISECINYEAR 31536000
#define MB_ISECINDAY 86400
#define MB_ISECINHOUR 3600
#define MB_ISECINMINUTE 60
#define MB_IMININHOUR 60
#define MB_SECONDS_01JAN2000 946684800.0

/* water sound speed calculation algorithms */
#define MB_SOUNDSPEEDALGORITHM_NONE     0
#define MB_SOUNDSPEEDALGORITHM_CHENMILLERO   1
#define MB_SOUNDSPEEDALGORITHM_WILSON     2
#define MB_SOUNDSPEEDALGORITHM_DELGROSSO   3

// MB-System graphics color and linestyle definitions
typedef enum {
  MB_COLOR_WHITE = 0,
  MB_COLOR_BLACK,
  MB_COLOR_RED,
  MB_COLOR_ORANGE,
  MB_COLOR_YELLOW,
  MB_COLOR_GREEN,
  MB_COLOR_BLUEGREEN,
  MB_COLOR_BLUE,
  MB_COLOR_PURPLE,
  MB_COLOR_CORAL,
  MB_COLOR_LIGHTGREY,
  MB_NDrawingColors
} mb_color_t;
typedef enum {
  MB_SOLID_LINE = 0,
  MB_DASH_LINE
} mb_linestyle_t;

/* min max round define */
#ifndef MIN
#define MIN(A, B) ((A) < (B) ? (A) : (B))
#endif
#ifndef MAX
#define MAX(A, B) ((A) > (B) ? (A) : (B))
#endif

/* NaN defines */
#ifdef NO_IEEE
#define MB_MAKE_FNAN(x) (x = FLT_MAX)
#define MB_MAKE_DNAN(x) (x = DBL_MAX)
#define MB_IS_FNAN(x) ((x) == FLT_MAX)
#define MB_IS_DNAN(x) ((x) == DBL_MAX)
#else
#define MB_MAKE_FNAN(x) (x = (float)NAN)
#define MB_MAKE_DNAN(x) (x = NAN)
#define MB_IS_FNAN isnan
#define MB_IS_DNAN isnan
#endif

/* printf format for binary bitmask */
/* from https://stackoverflow.com/questions/111928/is-there-a-printf-converter-to-print-in-binary-format */
#define MB_PRINTF_BINARY_PATTERN_INT8 "%c%c%c%c%c%c%c%c"
#define MB_PRINTF_BYTE_TO_BINARY_INT8(i)    \
    (((i) & 0x80ll) ? '1' : '0'), \
    (((i) & 0x40ll) ? '1' : '0'), \
    (((i) & 0x20ll) ? '1' : '0'), \
    (((i) & 0x10ll) ? '1' : '0'), \
    (((i) & 0x08ll) ? '1' : '0'), \
    (((i) & 0x04ll) ? '1' : '0'), \
    (((i) & 0x02ll) ? '1' : '0'), \
    (((i) & 0x01ll) ? '1' : '0')

#define MB_PRINTF_BINARY_PATTERN_INT16 \
    MB_PRINTF_BINARY_PATTERN_INT8              MB_PRINTF_BINARY_PATTERN_INT8
#define MB_PRINTF_BYTE_TO_BINARY_INT16(i) \
    MB_PRINTF_BYTE_TO_BINARY_INT8((i) >> 8),   MB_PRINTF_BYTE_TO_BINARY_INT8(i)
#define MB_PRINTF_BINARY_PATTERN_INT32 \
    MB_PRINTF_BINARY_PATTERN_INT16             MB_PRINTF_BINARY_PATTERN_INT16
#define MB_PRINTF_BYTE_TO_BINARY_INT32(i) \
    MB_PRINTF_BYTE_TO_BINARY_INT16((i) >> 16), MB_PRINTF_BYTE_TO_BINARY_INT16(i)
#define MB_PRINTF_BINARY_PATTERN_INT64    \
    MB_PRINTF_BINARY_PATTERN_INT32             MB_PRINTF_BINARY_PATTERN_INT32
#define MB_PRINTF_BYTE_TO_BINARY_INT64(i) \
    MB_PRINTF_BYTE_TO_BINARY_INT32((i) >> 32), MB_PRINTF_BYTE_TO_BINARY_INT32(i)

/* default grid no data value define */
#define MB_DEFAULT_GRID_NODATA -9999999.9

/* safe square root define - sets argument to zero if negative */
#define SAFESQRT(X) sqrt(MAX(0.0, X))

/* position projection flag (0 = longitude latitude, 1 = projected eastings northings) */
#define MB_PROJECTION_GEOGRAPHIC 0
#define MB_PROJECTION_PROJECTED 1

#define MB_INFO_MASK_DIM 20

/* structure holding output of mbinfo -N -G */
struct mb_info_struct {
	int loaded;
	char file[MB_PATH_MAXLINE];

	int nrecords;
	int nrecords_ss1;
	int nrecords_ss2;
	int nrecords_sbp;
	int nbeams_bath;
	int nbeams_bath_total;
	int nbeams_bath_good;
	int nbeams_bath_zero;
	int nbeams_bath_flagged;
	int nbeams_amp;
	int nbeams_amp_total;
	int nbeams_amp_good;
	int nbeams_amp_zero;
	int nbeams_amp_flagged;
	int npixels_ss;
	int npixels_ss_total;
	int npixels_ss_good;
	int npixels_ss_zero;
	int npixels_ss_flagged;

	double time_total;
	double dist_total;
	double speed_avg;

	double time_start;
	double lon_start;
	double lat_start;
	double depth_start;
	double heading_start;
	double speed_start;
	double sensordepth_start;
	double sonaraltitude_start;

	double time_end;
	double lon_end;
	double lat_end;
	double depth_end;
	double heading_end;
	double speed_end;
	double sensordepth_end;
	double sonaraltitude_end;

	double lon_min;
	double lon_max;
	double lat_min;
	double lat_max;
	double sensordepth_min;
	double sensordepth_max;
	double altitude_min;
	double altitude_max;
	double depth_min;
	double depth_max;
	double amp_min;
	double amp_max;
	double ss_min;
	double ss_max;

	int problem_nodata;
	int problem_zeronav;
	int problem_toofast;
	int problem_avgtoofast;
	int problem_toodeep;
	int problem_baddatagram;

	// int	mask_nx;
	// int	mask_ny;
	// double	mask_dx;
	// double	mask_dy;
	// int	mask_alloc;
	// int	*mask;
};

/* MBIO core function prototypes, grouped by the mbio/mb_*.c source file that defines them */

/* Function prototypes from mb_defaults.c */
int mb_version(int verbose, char *version_string, int *version_id, int *version_major, int *version_minor, int *version_archive,
               int *error);
int mb_user_host_date(int verbose, char user[256], char host[256], char date[32], int *error);
int mb_default_defaults(int verbose, int *format, int *pings, int *lonflip, double bounds[4], int *btime_i, int *etime_i,
                double *speedmin, double *timegap);
int mb_defaults(int verbose, int *format, int *pings, int *lonflip, double bounds[4], int *btime_i, int *etime_i,
                double *speedmin, double *timegap);
int mb_env(int verbose, char *psdisplay, char *imgdisplay, char *mbproject);
int mb_lonflip(int verbose, int *lonflip);
int mb_mbview_defaults(int verbose, int *primary_colortable, int *primary_colortable_mode, int *primary_shade_mode,
                       int *slope_colortable, int *slope_colortable_mode, int *secondary_colortable,
                       int *secondary_colortable_mode, double *illuminate_magnitude, double *illuminate_elevation,
                       double *illuminate_azimuth, double *slope_magnitude);
int mb_fbtversion(int verbose, int *fbtversion);
int mb_uselockfiles(int verbose, bool *uselockfiles);
int mb_fileiobuffer(int verbose, int *fileiobuffer);

/* Function prototypes from mb_format.c */
int mb_format_register(int verbose, int *format, void *mbio_ptr, int *error);
int mb_format_info(int verbose, int *format, int *system, int *beams_bath_max, int *beams_amp_max, int *pixels_ss_max,
                   char *format_name, char *system_name, char *format_description, int *numfile, int *filetype,
                   bool *variable_beams, bool *traveltime, bool *beam_flagging, int *platform_source, int *nav_source,
                   int *sensordepth_source, int *heading_source, int *attitude_source, int *svp_source, double *beamwidth_xtrack,
                   double *beamwidth_ltrack, int *error);
int mb_format(int verbose, int *format, int *error);
int mb_format_system(int verbose, int *format, int *system, int *error);
int mb_format_description(int verbose, int *format, char *description, int *error);
int mb_format_dimensions(int verbose, int *format, int *beams_bath_max, int *beams_amp_max, int *pixels_ss_max, int *error);
int mb_format_flags(int verbose, int *format, bool *variable_beams, bool *traveltime, bool *beam_flagging, int *error);
int mb_format_source(int verbose, int *format, int *platform_source, int *nav_source, int *sensordepth_source, int *heading_source,
                     int *attitude_source, int *svp_source, int *error);
int mb_format_beamwidth(int verbose, int *format, double *beamwidth_xtrack, double *beamwidth_ltrack, int *error);
 int mb_get_format(int verbose, char *filename, char *fileroot, int *format, int *error);
int mb_datalist_open(int verbose, void **datalist_ptr, char *path, int look_processed, int *error);
int mb_datalist_read(int verbose, void *datalist_ptr, char *path, char *dpath, int *format, double *weight, int *error);
int mb_datalist_read2(int verbose, void *datalist_ptr, int *pstatus, char *path, char *ppath, char *dpath, int *format,
                      double *weight, int *error);
int mb_datalist_read3(int verbose, void *datalist_ptr, int *pstatus, char *path, char *ppath, int *astatus, char *apath,
                      char *dpath, int *format, double *weight, int *error);
int mb_datalist_readorg(int verbose, void *datalist_ptr, char *path, int *format, double *weight, int *error);
int mb_datalist_scan(int verbose, const char *listpath, const char *line, char *path, int *format, double *weight,
                     char *apath);
int mb_datalist_recursion(int verbose, void *datalist_ptr, bool print, int *recursion, int *error);
int mb_datalist_close(int verbose, void **datalist_ptr, int *error);
int mb_imagelist_open(int verbose, void **imagelist_ptr, char *path, int *error);
int mb_imagelist_read(int verbose, void *imagelist_ptr, int *imagestatus, bool *rectified,
                      char *path0, char *path1, char *dpath,
                      double *time_d0, double *time_d1,
                      double *gain0, double *gain1,
                      double *exposure0, double *exposure1, int *error);
int mb_imagelist_recursion(int verbose, void *imagelist_ptr, bool print, int *recursion, int *error);
int mb_imagelist_close(int verbose, void **imagelist_ptr, int *error);
int mb_get_relative_path(int verbose, char *path, char *pwd, int *error);
int mb_get_absolute_path(int verbose, char *path, char *pwd, int *error);
int mb_get_shortest_path(int verbose, char *path, int *error);
int mb_get_basename(int verbose, char *path, int *error);
#ifdef WIN32
void mb_cvt_to_nix_path(char *path);
#endif

/* Function prototypes from mb_check_info.c */
int mb_check_info(int verbose, char *file, int lonflip, double bounds[4], bool *file_in_bounds, int *error);
bool mb_should_make_fbt(int verbose, int format);
bool mb_should_make_fnv(int verbose, int format);
char *mb_shell_quote(const char *text, char *out, size_t size);
int mb_make_info(int verbose, bool force, char *file, int format, int *error);
int mb_make_info_datalist(int verbose, bool force, char *read_file, int *format, int *error);
int mb_get_fbt(int verbose, char *file, int *format, int *error);
int mb_get_fnv(int verbose, char *file, int *format, int *error);
int mb_get_ffa(int verbose, char *file, int *format, int *error);
int mb_get_ffs(int verbose, char *file, int *format, int *error);
int mb_swathbounds(int verbose, int checkgood, int nbath, int nss,
                  char *beamflag, double *bathacrosstrack,
                  double *ss, double *ssacrosstrack,
                  int *ibeamport, int *ibeamcntr, int *ibeamstbd,
                  int *ipixelport, int *ipixelcntr, int *ipixelstbd, int *error);
int mb_info_init(int verbose, struct mb_info_struct *mb_info, int *error);
int mb_get_info(int verbose, char *file, struct mb_info_struct *mb_info, int lonflip, int *error);
int mb_get_info_datalist(int verbose, char *read_file, int *format, struct mb_info_struct *mb_info, int lonflip, int *error);

/* Function prototypes from mb_read_init.c */
int mb_read_init(int verbose, char *file, int format, int pings, int lonflip, double bounds[4], int btime_i[7], int etime_i[7],
                  double speedmin, double timegap, void **mbio_ptr, double *btime_d, double *etime_d, int *beams_bath,
                  int *beams_amp, int *pixels_ss, int *error);
int mb_read_init_altnav(int verbose, char *file, int format, int pings,
                  int lonflip, double bounds[4], int btime_i[7], int etime_i[7],
                  double speedmin, double timegap, int astatus, char *apath,
                  void **mbio_ptr, double *btime_d, double *etime_d,
                  int *beams_bath, int *beams_amp, int *pixels_ss, int *error);
int mb_input_init(int verbose, char *socket_definition, int format, int pings,
                  int lonflip, double bounds[4], int btime_i[7], int etime_i[7],
                  double speedmin, double timegap, void **mbio_ptr,
                  double *btime_d, double *etime_d, int *beams_bath,
                  int *beams_amp, int *pixels_ss,
                  int (*input_open)(int verbose, void *mbio_ptr, char *definition, int *error),
                  int (*input_read)(int verbose, void *mbio_ptr, size_t *size, char *buffer, int *error),
                  int (*input_close)(int verbose, void *mbio_ptr, int *error),
                  int *error);
int mb_set_debug_records(int verbose, void *mbio_ptr,
									bool enable_debug_record_type_listing,
									int num_debug_record_identifiers,
									mb_name *debug_record_identifiers,
									int *error);
int mb_set_platform(int verbose, void *mbio_ptr,
									void *mbplatform_ptr, 
									int *error);

/* Function prototypes from mb_write_init.c */
int mb_write_init(int verbose, char *file, int format, void **mbio_ptr, int *beams_bath, int *beams_amp, int *pixels_ss,
                  int *error);

/* Function prototypes from mb_close.c */
int mb_close(int verbose, void **mbio_ptr, int *error);

/* Function prototypes from mb_read_ping.c */
int mb_read_ping(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *error);

/* Function prototypes from mb_get_all.c */
int mb_get_all(int verbose, void *mbio_ptr, void **store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                  double *navlat, double *speed, double *heading, double *distance, double *altitude, double *sensordepth, int *nbath,
                  int *namp, int *nss, char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack,
                  double *ss, double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);

/* Function prototypes from mb_get.c */
int mb_get(int verbose, void *mbio_ptr, int *kind, int *pings, int time_i[7], double *time_d, double *navlon, double *navlat,
                  double *speed, double *heading, double *distance, double *altitude, double *sensordepth, int *nbath, int *namp,
                  int *nss, char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                  double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);

/* Function prototypes from mb_read.c */
int mb_read(int verbose, void *mbio_ptr, int *kind, int *pings, int time_i[7], double *time_d, double *navlon, double *navlat,
                  double *speed, double *heading, double *distance, double *altitude, double *sensordepth, int *nbath, int *namp,
                  int *nss, char *beamflag, double *bath, double *amp, double *bathlon, double *bathlat, double *ss, double *sslon,
                  double *sslat, char *comment, int *error);

/* Function prototypes from mb_write_ping.c */
int mb_write_ping(int verbose, void *mbio_ptr, void *store_ptr, int *error);

/* Function prototypes from mb_put_all.c */
int mb_put_all(int verbose, void *mbio_ptr, void *store_ptr, int usevalues, int kind, int time_i[7], double time_d, double navlon,
                  double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag, double *bath,
                  double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack,
                  double *ssalongtrack, char *comment, int *error);

/* Function prototypes from mb_put_comment.c */
int mb_put_comment(int verbose, void *mbio_ptr, char *comment, int *error);

/* Function prototypes from mb_fileio.c */
int mb_fileio_open(int verbose, void *mbio_ptr, int *error);
int mb_fileio_close(int verbose, void *mbio_ptr, int *error);
int mb_fileio_get(int verbose, void *mbio_ptr, char *buffer, size_t *size, int *error);
int mb_fileio_put(int verbose, void *mbio_ptr, char *buffer, size_t *size, int *error);
int mb_copyfile(int verbose, const char *src, const char *dst, int *error);
int mb_catfiles(int verbose, const char *src1, const char *src2, const char *dst, int *error);

/* Function prototypes from mb_access.c */
int mb_alloc(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mb_deall(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mb_get_store(int verbose, void *mbio_ptr, void **store_ptr, int *error);
int mb_dimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbath, int *namp, int *nss, int *error);
int mb_pingnumber(int verbose, void *mbio_ptr, unsigned int *pingnumber, int *error);
int mb_segynumber(int verbose, void *mbio_ptr, unsigned int *line, unsigned int *shot, unsigned int *cdp, int *error);
int mb_beamwidths(int verbose, void *mbio_ptr, double *beamwidth_xtrack, double *beamwidth_ltrack, int *error);
int mb_sonartype(int verbose, void *mbio_ptr, void *store_ptr, int *sonartype, int *error);
int mb_sidescantype(int verbose, void *mbio_ptr, void *store_ptr, int *ss_type, int *error);
int mb_amplitudetype(int verbose, void *mbio_ptr, void *store_ptr, int *amp_type, int *error);
int mb_preprocess(int verbose, void *mbio_ptr, void *store_ptr, void *platform_ptr, void *preprocess_pars_ptr, int *error);
int mb_preprocess_generic(int verbose, void *mbio_ptr, void *store_ptr, void *platform_ptr, void *preprocess_pars_ptr, int *error);
int mb_extract_platform(int verbose, void *mbio_ptr, void *store_ptr, int *kind, void **platform_ptr, int *error);
int mb_sensorhead(int verbose, void *mbio_ptr, void *store_ptr, int *sensorhead, int *error);
int mb_extract(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss, char *beamflag, double *bath,
                double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack,
                double *ssalongtrack, char *comment, int *error);
int mb_insert(int verbose, void *mbio_ptr, void *store_ptr, int kind, int time_i[7], double time_d, double navlon, double navlat,
                double speed, double heading, int nbath, int namp, int nss, char *beamflag, double *bath, double *amp,
                double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack, double *ssalongtrack,
                char *comment, int *error);
int mb_extract_lonlat(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
               double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss, char *beamflag, double *bath,
               double *amp, double *bathlon, double *bathlat, double *ss, double *sslon,
               double *sslat, char *comment, int *error);
int mb_extract_nav(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int time_i[7], double *time_d, double *navlon,
                double *navlat, double *speed, double *heading, double *draft, double *roll, double *pitch, double *heave,
                int *error);
int mb_extract_nnav(int verbose, void *mbio_ptr, void *store_ptr, int nmax, int *kind, int *n, int *time_i, double *time_d,
                double *navlon, double *navlat, double *speed, double *heading, double *draft, double *roll, double *pitch,
                double *heave, int *error);
int mb_insert_nav(int verbose, void *mbio_ptr, void *store_ptr, int time_i[7], double time_d, double navlon, double navlat,
                double speed, double heading, double draft, double roll, double pitch, double heave, int *error);
int mb_extract_altitude(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transducer_depth, double *altitude,
                int *error);
int mb_insert_altitude(int verbose, void *mbio_ptr, void *store_ptr, double transducer_depth, double altitude, int *error);
int mb_extract_svp(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nsvp, double *depth, double *velocity,
                int *error);
int mb_insert_svp(int verbose, void *mbio_ptr, void *store_ptr, int nsvp, double *depth, double *velocity, int *error);
int mb_ttimes(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, double *ttimes, double *angles,
              double *angles_forward, double *angles_null, double *heave, double *alongtrack_offset, double *draft, double *ssv,
              int *error);
int mb_detects(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *detects, int *error);
int mb_pulses(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *pulses, int *error);
int mb_gains(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *transmit_gain, double *pulse_length,
             double *receive_gain, int *error);
int mb_sonarsettings(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *frequency,
             double *sample_rate, double *tx_pulse_width, double *power_selection, double *gain_selection,
             double *absorption, double *spreading, double *sound_velocity, double *beamwidth_tx,
             double *beamwidth_rx, int *error);
int mb_makess(int verbose, void *mbio_ptr, void *store_ptr, int pixel_size_set, double *pixel_size,
                         int swath_width_set, double *swath_width, int pixel_int, int *error);
int mb_extract_rawssdimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, double *sample_interval,
                               int *num_samples_port, int *num_samples_stbd, int *error);
int mb_extract_rawss(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *sidescan_type, double *sample_interval,
                     double *beamwidth_xtrack, double *beamwidth_ltrack, int *num_samples_port, double *rawss_port,
                     int *num_samples_stbd, double *rawss_stbd, int *error);
int mb_insert_rawss(int verbose, void *mbio_ptr, void *store_ptr, int kind, int sidescan_type, double sample_interval,
                    double beamwidth_xtrack, double beamwidth_ltrack, int num_samples_port, double *rawss_port,
                    int num_samples_stbd, double *rawss_stbd, int *error);
int mb_extract_wcdimensions(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nbeams, int *nsamples_max,
                            int *error);
int mb_extract_wc(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int nsamples_alloc, int *kind,
                  int time_i[7], double *time_d, int *nbeams, int *nsamples_max, int *swath, double *angle_across,
                  double *angle_along, double *sample_interval, double *soundspeed, int *start_sample, int *nsamples,
                  double *detect_sample, float *amplitude, int *error);
int mb_extract_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int nbeams_alloc, int *kind, int *nbeams,
                          int *amp_state, int *ss_state, double *bs_normal, double *bs_oblique, double *crossover_angle,
                          double *range_normal, double *calibration_offset, double *soundspeed, int *sector,
                          double *frequency, double *pulse_length, double *absorption, double *source_level,
                          double *receive_sensitivity, double *tvg, double *ss_mean, double *rx_angle, int *error);
int mb_insert_radiometry(int verbose, void *mbio_ptr, void *store_ptr, int amp_state, int ss_state, int *error);
int mb_extract_segytraceheader(int verbose, void *mbio_ptr, void *store_ptr, int *kind, void *segytraceheader_ptr, int *error);
int mb_extract_segy(int verbose, void *mbio_ptr, void *store_ptr, int *sampleformat, int *kind, void *segyheader_ptr,
                    float *segydata, int *error);
int mb_insert_segy(int verbose, void *mbio_ptr, void *store_ptr, int kind, void *segyheader_ptr, float *segydata, int *error);
int mb_ctd(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nctd, double *time_d, double *conductivity,
           double *temperature, double *depth, double *salinity, double *soundspeed, int *error);
int mb_ancilliarysensor(int verbose, void *mbio_ptr, void *store_ptr, int *kind, int *nsensor, double *time_d, double *sensor1,
                        double *sensor2, double *sensor3, double *sensor4, double *sensor5, double *sensor6, double *sensor7,
                        double *sensor8, int *error);
int mb_copyrecord(int verbose, void *mbio_ptr, void *store_ptr, void *copy_ptr, int *error);
int mb_indextable(int verbose, void *mbio_ptr, int *num_indextable, void **indextable_ptr, int *error);
int mb_indextablefix(int verbose, void *mbio_ptr, int num_indextable, void *indextable_ptr, int *error);
int mb_indextableapply(int verbose, void *mbio_ptr, int num_indextable, void *indextable_ptr, int n_file, int *error);

/* Function prototypes from mb_platform.c */
int mb_platform_init(int verbose, void **platform_ptr, int *error);
int mb_platform_setinfo(int verbose, void *platform_ptr, int type, char *name, char *organization, char *documentation_url,
                        double start_time_d, double end_time_d, int *error);
int mb_platform_add_sensor(int verbose, void *platform_ptr, int type, mb_longname model, mb_longname manufacturer,
                           mb_longname serialnumber, int capability1, int capability2, int num_offsets, int num_time_latency,
                           int *error);
int mb_platform_set_sensor_offset(int verbose, void *platform_ptr, int isensor, int ioffset,
                                  double position_offset_x, double position_offset_y,
                                  double position_offset_z,
                                  double attitude_offset_azimuth, double attitude_offset_roll,
                                  double attitude_offset_pitch, int *error);
void mb_platform_displacement_to_lonlat(double lat, double heading, double acrosstrack, double alongtrack, double *dlon,
                                        double *dlat);
void mb_platform_lever_rotate(double xx, double yy, double zz, double heading, double roll, double pitch, double *lever_x,
                              double *lever_y, double *lever_z);
int mb_platform_lever_origin(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset, double heading,
                             double roll, double pitch, double *lever_x, double *lever_y, double *lever_z, int *error);
int mb_platform_position_platform(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset, double navlon,
                                  double navlat, double sensordepth, double heading, double roll, double pitch,
                                  double *targetlon, double *targetlat, double *targetdepth, int *error);
int mb_platform_set_sensor_timelatency(int verbose, void *platform_ptr, int isensor, int time_latency_mode,
                                       double time_latency_static, int num_time_latency, double *time_latency_time_d,
                                       double *time_latency_value, int *error);
int mb_platform_set_sensor_flipsign_heading(int verbose, void *platform_ptr, int isensor, int *error);
int mb_platform_set_sensor_flipsign_roll(int verbose, void *platform_ptr, int isensor, int *error);
int mb_platform_set_sensor_flipsign_pitch(int verbose, void *platform_ptr, int isensor, int *error);
int mb_platform_set_source_sensor(int verbose, void *platform_ptr, int source_type, int sensor, int *error);
int mb_platform_deall(int verbose, void **platform_ptr, int *error);
int mb_platform_read(int verbose, char *platform_file, void **platform_ptr, int *error);
int mb_platform_write(int verbose, char *platform_file, void *platform_ptr, int *error);
int mb_platform_lever(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset, double heading, double roll,
                      double pitch, double *lever_x, double *lever_y, double *lever_z, int *error);
int mb_platform_position(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset, double navlon, double navlat,
                         double sensordepth, double heading, double roll, double pitch, double *targetlon, double *targetlat,
                         double *targetz, int *error);
int mb_platform_position_offset(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset,
                                   double *target_x_offset, double *target_y_offset, double *target_z_offset,
                                   int *error);
int mb_platform_apply_flipsign_attitude(int verbose, void *platform_ptr, double *roll, double *pitch, int *error);
int mb_platform_apply_flipsign_heading(int verbose, void *platform_ptr, double *heading, int *error);
int mb_platform_orientation(int verbose, void *platform_ptr, double heading, double roll, double pitch, double *platform_heading,
                            double *platform_roll, double *platform_pitch, int *error);
int mb_platform_orientation_offset(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset,
                                   double *target_hdg_offset, double *target_roll_offset, double *target_pitch_offset,
                                   int *error);
int mb_platform_orientation_target(int verbose, void *platform_ptr, int targetsensor, int targetsensoroffset, double heading,
                                   double roll, double pitch, double *target_heading, double *target_roll, double *target_pitch,
                                   int *error);
int mb_platform_copy(int verbose, void *platform_ptr, void *platform_copy_ptr, int *error);
int mb_platform_print(int verbose, void *platform_ptr, int *error);
/* mb_platform_type is also defined in mb_platform.c; its prototype is declared in mb_io.h */

/* Function prototypes from mb_platform_math.c */
void mb_platform_math_matrix_times_vector_3x1(double *A, double *b, double *Ab);
void mb_platform_math_matrix_times_matrix_3x3(double *A, double *B, double *AB);
void mb_platform_math_matrix_transpose_3x3(double *R, double *R_T);
void mb_platform_math_rph2rot(double *rph, double *R);
void mb_platform_math_rot2rph(double *R, double *rph);
int mb_platform_math_attitude_offset(int verbose, double target_offset_roll, double target_offset_pitch,
                                     double target_offset_heading, double source_offset_roll, double source_offset_pitch,
                                     double source_offset_heading, double *target2source_offset_roll,
                                     double *target2source_offset_pitch, double *target2source_offset_heading, int *error);
int mb_platform_math_attitude_platform(int verbose, double nav_attitude_roll, double nav_attitude_pitch,
                                       double nav_attitude_heading, double attitude_offset_roll, double attitude_offset_pitch,
                                       double attitude_offset_heading, double *platform_roll, double *platform_pitch,
                                       double *platform_heading, int *error);
int mb_platform_math_attitude_target(int verbose, double source_attitude_roll, double source_attitude_pitch,
                                     double source_attitude_heading, double target_offset_to_source_roll,
                                     double target_offset_to_source_pitch, double target_offset_to_source_heading,
                                     double *target_roll, double *target_pitch, double *target_heading, int *error);
int mb_platform_math_attitude_offset_corrected_by_nav(int verbose, double prev_attitude_roll, double prev_attitude_pitch,
                                                      double prev_attitude_heading, double target_offset_to_source_roll,
                                                      double target_offset_to_source_pitch,
                                                      double target_offset_to_source_heading, double new_attitude_roll,
                                                      double new_attitude_pitch, double new_attitude_heading,
                                                      double *corrected_offset_roll, double *corrected_offset_pitch,
                                                      double *corrected_offset_heading, int *error);
int mb_platform_math_attitude_rotate_beam(int verbose, double beam_acrosstrack, double beam_alongtrack, double beam_bath,
                                          double attitude_roll, double attitude_pitch, double attitude_heading,
                                          double *newbeam_easting, double *newbeam_northing, double *newbeam_bath, int *error);

/* Function prototypes from mb_buffer.c */
int mb_buffer_init(int verbose, void **buff_ptr, int *error);
int mb_buffer_close(int verbose, void **buff_ptr, void *mbio_ptr, int *error);
int mb_buffer_load(int verbose, void *buff_ptr, void *mbio_ptr, int nwant, int *nload, int *nbuff, int *error);
int mb_buffer_dump(int verbose, void *buff_ptr, void *mbio_ptr, void *ombio_ptr, int nhold, int *ndump, int *nbuff, int *error);
int mb_buffer_clear(int verbose, void *buff_ptr, void *mbio_ptr, int nhold, int *ndump, int *nbuff, int *error);
int mb_buffer_get_next_data(int verbose, void *buff_ptr, void *mbio_ptr, int start, int *id, int time_i[7], double *time_d,
                            double *navlon, double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss,
                            char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack,
                            double *ss, double *ssacrosstrack, double *ssalongtrack, int *error);
int mb_buffer_get_next_nav(int verbose, void *buff_ptr, void *mbio_ptr, int start, int *id, int time_i[7], double *time_d,
                           double *navlon, double *navlat, double *speed, double *heading, double *draft, double *roll,
                           double *pitch, double *heave, int *error);
int mb_buffer_extract(int verbose, void *buff_ptr, void *mbio_ptr, int id, int *kind, int time_i[7], double *time_d,
                      double *navlon, double *navlat, double *speed, double *heading, int *nbath, int *namp, int *nss,
                      char *beamflag, double *bath, double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss,
                      double *ssacrosstrack, double *ssalongtrack, char *comment, int *error);
int mb_buffer_extract_nav(int verbose, void *buff_ptr, void *mbio_ptr, int id, int *kind, int time_i[7], double *time_d,
                          double *navlon, double *navlat, double *speed, double *heading, double *draft, double *roll,
                          double *pitch, double *heave, int *error);
int mb_buffer_insert(int verbose, void *buff_ptr, void *mbio_ptr, int id, int time_i[7], double time_d, double navlon,
                     double navlat, double speed, double heading, int nbath, int namp, int nss, char *beamflag, double *bath,
                     double *amp, double *bathacrosstrack, double *bathalongtrack, double *ss, double *ssacrosstrack,
                     double *ssalongtrack, char *comment, int *error);
int mb_buffer_insert_nav(int verbose, void *buff_ptr, void *mbio_ptr, int id, int time_i[7], double time_d, double navlon,
                         double navlat, double speed, double heading, double draft, double roll, double pitch, double heave,
                         int *error);
int mb_buffer_get_kind(int verbose, void *buff_ptr, void *mbio_ptr, int id, int *kind, int *error);
int mb_buffer_get_ptr(int verbose, void *buff_ptr, void *mbio_ptr, int id, void **store_ptr, int *error);

/* Function prototypes from mb_coor_scale.c */
int mb_coor_scale(int verbose, double latitude, double *mtodeglon, double *mtodeglat);
int mb_alvinxy_scale(int verbose, double latitude, double *mtodeglon, double *mtodeglat);
int mb_apply_lonflip(int verbose, int lonflip, double *longitude);

/* Function prototypes from mb_error.c */
int mb_error(int, int, char **);
int mb_notice_log_datatype(int verbose, void *mbio_ptr, int data_id);
int mb_notice_log_error(int verbose, void *mbio_ptr, int error_id);
int mb_notice_log_problem(int verbose, void *mbio_ptr, int problem_id);
int mb_notice_get_list(int verbose, void *mbio_ptr, int *notice_list);
int mb_notice_message(int verbose, int notice, char **message);

/* Function prototypes from mb_navint.c */
int mb_navint_add(int verbose, void *mbio_ptr, double time_d, double lon_easting, double lat_northing, int *error);
int mb_navint_interp(int verbose, void *mbio_ptr, double time_d, double heading, double rawspeed, double *lon, double *lat,
                     double *speed, int *error);
int mb_navint_prjinterp(int verbose, void *mbio_ptr, double time_d, double heading, double rawspeed, double *easting,
                        double *northing, double *speed, int *error);
int mb_attint_add(int verbose, void *mbio_ptr, double time_d, double heave, double roll, double pitch, int *error);
int mb_attint_nadd(int verbose, void *mbio_ptr, int nsamples, double *time_d, double *heave, double *roll, double *pitch,
                   int *error);
int mb_attint_interp(int verbose, void *mbio_ptr, double time_d, double *heave, double *roll, double *pitch, int *error);
int mb_hedint_add(int verbose, void *mbio_ptr, double time_d, double heading, int *error);
int mb_hedint_nadd(int verbose, void *mbio_ptr, int nsamples, double *time_d, double *heading, int *error);
int mb_hedint_interp(int verbose, void *mbio_ptr, double time_d, double *heading, int *error);
int mb_depint_add(int verbose, void *mbio_ptr, double time_d, double sensordepth, int *error);
int mb_depint_interp(int verbose, void *mbio_ptr, double time_d, double *sensordepth, int *error);
int mb_altint_add(int verbose, void *mbio_ptr, double time_d, double altitude, int *error);
int mb_altint_interp(int verbose, void *mbio_ptr, double time_d, double *altitude, int *error);
int mb_loadnavdata(int verbose, char *merge_nav_file, int merge_nav_format, int merge_nav_lonflip, int *merge_nav_num,
                   int *merge_nav_alloc, double **merge_nav_time_d, double **merge_nav_lon, double **merge_nav_lat,
                   double **merge_nav_speed, int *error);
int mb_loadkmallnav(int verbose, char *nav_file, int *nav_num, double **nav_time_d, double **nav_lon, double **nav_lat,
                    double **nav_speed, double **nav_heading, double **nav_roll, double **nav_pitch, double **nav_heave,
                    int *error);
int mb_loadsensordepthdata(int verbose, char *merge_sensordepth_file, int merge_sensordepth_format, int *merge_sensordepth_num,
                           int *merge_sensordepth_alloc, double **merge_sensordepth_time_d,
                           double **merge_sensordepth_sensordepth, int *error);
int mb_loadaltitudedata(int verbose, char *merge_altitude_file, int merge_altitude_format, int *merge_altitude_num,
                        int *merge_altitude_alloc, double **merge_altitude_time_d, double **merge_altitude_altitude, int *error);
int mb_loadheadingdata(int verbose, char *merge_heading_file, int merge_heading_format, int *merge_heading_num,
                       int *merge_heading_alloc, double **merge_heading_time_d, double **merge_heading_heading, int *error);
int mb_loadattitudedata(int verbose, char *merge_attitude_file, int merge_attitude_format, int *merge_attitude_num,
                        int *merge_attitude_alloc, double **merge_attitude_time_d, double **merge_attitude_roll,
                        double **merge_attitude_pitch, double **merge_attitude_heave, int *error);
int mb_loadsoundspeeddata(int verbose, char *merge_soundspeed_file, int merge_soundspeed_format, int *merge_soundspeed_num,
                          int *merge_soundspeed_alloc, double **merge_soundspeed_time_d, double **merge_soundspeed_soundspeed,
                          int *error);
int mb_loadtimeshiftdata(int verbose, char *merge_timeshift_file, int merge_timeshift_format, int *merge_timeshift_num,
                         int *merge_timeshift_alloc, double **merge_timeshift_time_d, double **merge_timeshift_timeshift,
                         int *error);
int mb_apply_time_latency(int verbose, int data_num, double *data_time_d, int time_latency_mode, double time_latency_static,
                          int time_latency_num, double *time_latency_time_d, double *time_latency_value, int *error);
int mb_apply_time_filter(int verbose, int data_num, double *data_time_d, double *data_value, double filter_length, int *error);

/* Function prototypes from mb_get_value.c */
int mb_get_double(double *, char *, int);
int mb_get_int(int *, char *, int);
int mb_get_binary_short(bool swapped, void *buffer, const void *ptr);
int mb_get_binary_int(bool swapped, void *buffer, const void *ptr);
int mb_get_binary_float(bool swapped, void *buffer, const void *ptr);
int mb_get_binary_double(bool swapped, void *buffer, const void *ptr);
int mb_get_binary_long(bool swapped, void *buffer, const void *ptr);
int mb_put_binary_short(bool swapped, short value, void *buffer);
int mb_put_binary_int(bool swapped, int value, void *buffer);
int mb_put_binary_float(bool swapped, float value, void *buffer);
int mb_put_binary_double(bool swapped, double value, void *buffer);
int mb_put_binary_long(bool swapped, mb_s_long value, void *buffer);
int mb_get_bounds(char *text, double *bounds);
double mb_ddmmss_to_degree(const char *text);

/* Function prototypes from mb_angle.c */
int mb_takeoff_to_rollpitch(int verbose, double theta, double phi, double *pitch, double *roll, int *error);
int mb_rollpitch_to_takeoff(int verbose, double pitch, double roll, double *theta, double *phi, int *error);
int mb_xyz_to_takeoff(int verbose, double x, double y, double z, double *theta, double *phi, int *error);
int mb_lever(int verbose, double sonar_offset_x, double sonar_offset_y, double sonar_offset_z, double nav_offset_x,
             double nav_offset_y, double nav_offset_z, double vru_offset_x, double vru_offset_y, double vru_offset_z,
             double vru_pitch, double vru_roll, double *lever_x, double *lever_y, double *lever_z, int *error);
int mb_beaudoin(int verbose, mb_3D_orientation tx_align, mb_3D_orientation tx_orientation, double tx_steer,
                mb_3D_orientation rx_align, mb_3D_orientation rx_orientation, double rx_steer, double reference_heading,
                double *beamAzimuth, double *beamDepression, int *error);
int mb_beaudoin_unrotate(int verbose, mb_3D_vector orig, mb_3D_orientation rotate, mb_3D_vector *final, int *error);

/* Function prototypes from mb_compare.c */
int mb_double_compare(const void *a, const void *b);
int mb_int_compare(const void *a, const void *b);
int mb_edit_compare(const void *a, const void *b);
int mb_edit_compare_coarse(const void *a, const void *b);

/* mb_process.h declares prototypes for all functions defined in mb_process.c (mb_pr_checkstatus,
   mb_pr_readpar, mb_pr_writepar, mb_pr_compare, mb_pr_bathmode, mb_pr_default_output, mb_pr_get_output,
   mb_pr_check, mb_pr_update_ofile, mb_pr_update_format, mb_pr_update_rollbias, mb_pr_update_pitchbias,
   mb_pr_update_draft, mb_pr_update_heave, mb_pr_update_lever, mb_pr_update_tide, mb_pr_update_tt,
   mb_pr_update_ssv, mb_pr_update_svp, mb_pr_update_static, mb_pr_update_navadj, mb_pr_update_nav,
   mb_pr_update_attitude, mb_pr_update_sensordepth, mb_pr_update_navshift, mb_pr_update_heading,
   mb_pr_update_datacut, mb_pr_update_edit, mb_pr_update_ampcorr, mb_pr_update_sscorr, mb_pr_update_ssrecalc,
   mb_pr_update_metadata, mb_pr_update_kluges, mb_pr_get_ofile, mb_pr_get_format, mb_pr_get_rollbias,
   mb_pr_get_pitchbias, mb_pr_get_draft, mb_pr_get_heave, mb_pr_get_lever, mb_pr_get_tide, mb_pr_get_tt,
   mb_pr_get_ssv, mb_pr_get_svp, mb_pr_get_static, mb_pr_get_navadj, mb_pr_get_nav, mb_pr_get_attitude,
   mb_pr_get_sensordepth, mb_pr_get_navshift, mb_pr_get_heading, mb_pr_get_datacut, mb_pr_get_edit,
   mb_pr_get_ampcorr, mb_pr_get_sscorr, mb_pr_get_ssrecalc, mb_pr_get_metadata, mb_pr_get_kluges,
   mb_pr_set_bathyslope, mb_pr_set_bathyslopenew, mb_pr_get_bathyslope, mb_pr_point_in_quad,
   mb_pr_lockswathfile, mb_pr_unlockswathfile, and mb_pr_lockinfo), plus all functions defined in mb_esf.c
   (mb_esf_check, mb_esf_load, mb_esf_open, mb_esf_fixtimestamps, mb_esf_apply, mb_esf_save, mb_ess_save,
   mb_esf_close, mb_mergesort, mb_mergesort_setup, and mb_mergesort_insertionsort) */

/* mb_segy.h declares prototypes for all functions defined in mb_segy.c: mb_segy_read_init,
   mb_segy_write_init, mb_segy_close, mb_segy_read_trace, mb_segy_write_trace, hilbert, and hilbert2 */

/* Function prototypes from mb_absorption.c */
int mb_absorption(int verbose, double frequency, double temperature, double salinity, double depth, double ph, double soundspeed,
                  double *absorption, int *error);
int mb_potential_temperature(int verbose, double temperature, double salinity, double pressure, double *potential_temperature,
                             int *error);
int mb_seabird_density(int verbose, double salinity, double temperature,
             double pressure, double *density, int *error);
int mb_seabird_depth(int verbose, double pressure, double latitude, double *depth, int *error);
int mb_seabird_salinity(int verbose, double conductivity, double temperature,
            double pressure, double *salinity, int *error);
int mb_seabird_soundspeed(int verbose, int algorithm, double salinity,
              double temperature, double pressure,
              double *soundspeed, int *error);

/* Function prototypes from mb_mem.c */
int mb_mem_list_enable(int verbose, int *error);
int mb_mem_list_disable(int verbose, int *error);
int mb_mem_debug_on(int verbose, int *error);
int mb_mem_debug_off(int verbose, int *error);
int mb_malloc(int verbose, size_t size, void **ptr, int *error);
int mb_realloc(int verbose, size_t size, void **ptr, int *error);
int mb_free(int verbose, void **ptr, int *error);
int mb_mallocd(int verbose, const char *sourcefile, int sourceline, size_t size, void **ptr, int *error);
int mb_reallocd(int verbose, const char *sourcefile, int sourceline, size_t size, void **ptr, int *error);
int mb_freed(int verbose, const char *sourcefile, int sourceline, void **ptr, int *error);
int mb_memory_clear(int verbose, int *error);
int mb_memory_status(int verbose, int *nalloc, int *nallocmax, int *overflow, size_t *allocsize, int *error);
int mb_memory_list(int verbose, int *error);
int mb_register_array(int verbose, void *mbio_ptr, int type, size_t size, void **handle, int *error);
int mb_update_arrays(int verbose, void *mbio_ptr, int nbath, int namp, int nss, int *error);
int mb_update_arrayptr(int verbose, void *mbio_ptr, void **handle, int *error);
int mb_list_arrays(int verbose, void *mbio_ptr, int *error);
int mb_deall_ioarrays(int verbose, void *mbio_ptr, int *error);

/* Function prototypes from mb_time.c */
int mb_get_time(int verbose, int time_i[7], double *time_d);
int mb_get_date(int verbose, double time_d, int time_i[7]);
int mb_get_date_string(int verbose, double time_d, char *string);
int mb_get_jtime(int verbose, int time_i[7], int time_j[5]);
int mb_get_itime(int verbose, int time_j[5], int time_i[7]);
char *mb_day_name(int verbose, int day);
char *mb_month_name(int verbose, int month);
int mb_fix_y2k(int verbose, int year_short, int *year_long);
int mb_unfix_y2k(int verbose, int year_long, int *year_short);

/* Function prototypes from mb_proj.c */
int mb_proj_init(int verbose, char *projection, void **pjptr, int *error);
int mb_proj_copy(int verbose, void *pjptr, int n, void **contexts, void **copies, int *error);
int mb_proj_copy_free(int verbose, int n, void **contexts, void **copies, int *error);
int mb_proj_free(int verbose, void **pjptr, int *error);
int mb_proj_units(int verbose, char *projection, double *meters_per_unit, char *units, int *error);
int mb_proj_forward(int verbose, void *pjptr, double lon, double lat, double *easting, double *northing, int *error);
int mb_proj_inverse(int verbose, void *pjptr, double easting, double northing, double *lon, double *lat, int *error);
int mb_proj_datum_init(int verbose, char *datum, void **pjptr, char *datum_id, int *error);
int mb_proj_datum_forward(int verbose, void *pjptr, double *lon, double *lat, int *error);
int mb_proj_datum_inverse(int verbose, void *pjptr, double *lon, double *lat, int *error);
int mb_proj_datum_bounds(int verbose, void *pjptr, bool forward, double bounds[4], int *error);
int mb_proj_missing_files(int verbose, char *projection, void *pjptr, double bounds[4], char *message, int *error);

/* Function prototypes from mb_spline.c */
int mb_spline_init(int verbose, const double *x, const double *y, int n, double yp1, double ypn, double *y2, int *error);
int mb_spline_interp(int verbose, const double *xa, const double *ya, double *y2a, int n, double x, double *y, int *i, int *error);
int mb_linear_interp(int verbose, const double *xa, const double *ya, int n, double x, double *y, int *i, int *error);
int mb_linear_interp_longitude(int verbose, const double *xa, const double *ya, int n, double x, double *y, int *i, int *error);
int mb_linear_interp_latitude(int verbose, const double *xa, const double *ya, int n, double x, double *y, int *i, int *error);
int mb_linear_interp_heading(int verbose, const double *xa, const double *ya, int n, double x, double *y, int *i, int *error);

/* Function prototypes from mb_swap.c */
int mb_swap_check(void);
int mb_swap_float(float *a);
int mb_swap_double(double *a);
int mb_swap_long(mb_s_long *a);

/* Function prototypes from mb_rt.c */
int mb_rt_init(int verbose, int number_node, double *depth, double *velocity, void **modelptr, int *error);
int mb_rt_deall(int verbose, void **modelptr, int *error);
int mb_rt_get_depth(int verbose, void *modelptr, double beta, int dir_sign, int turn_sign, double *depth, int *error);
int mb_rt_quad1(int verbose, void *modelptr, int *error);
int mb_rt_quad2(int verbose, void *modelptr, int *error);
int mb_rt_quad3(int verbose, void *modelptr, int *error);
int mb_rt_quad4(int verbose, void *modelptr, int *error);
int mb_rt_plot_circular(int verbose, void *modelptr, int *error);
int mb_rt_circular(int verbose, void *modelptr, int *error);
int mb_rt_line(int verbose, void *modelptr, int *error);
int mb_rt_vertical(int verbose, void *modelptr, int *error);
int mb_rt(int verbose, void *modelptr, double source_depth, double source_angle, double end_time, int ssv_mode,
          double surface_vel, double null_angle, int nplot_max,
          int *nplot, double *xplot, double *zplot, double *tplot,
          double *x, double *z, double *travel_time, int *ray_stat, int *error);

/* Function prototypes from src/mbbitpack/mb_bitpack.cc (outside src/mbio, kept here for the C API it exposes) */
void *mb_bitpack_new();
void mb_bitpack_delete(void **mbbpptr);
void mb_bitpack_clear(void *mbbpptr);
void mb_bitpack_setbitsize(void *mbbpptr, unsigned int nbits);
bool mb_bitpack_resize(void *mbbpptr, unsigned int arraySize, char **buffer, unsigned int* buffer_size);
int mb_bitpack_getbytestoread(void *mbbpptr);
int mb_bitpack_getbytestowrite(void *mbbpptr);
bool mb_bitpack_readvalue(void *mbbpptr, unsigned int* value);
bool mb_bitpack_writevalue(void *mbbpptr, unsigned int value);


#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif /* MB_DEFINE_H_ */




