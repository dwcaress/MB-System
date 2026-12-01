/*--------------------------------------------------------------------
 *    The MB-system:    mbphoto2tiles.cc    December 2026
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
 * mbphoto2tiles turns the navigated stereo pairs or single images of an
 * imagelist into posed, sized image planes that can be shown in 3D with the
 * 3D Tiles products of mbmesh and mbglb2tiles.
 *
 * This first version computes the pose of each image and writes it as text,
 * in the layout of the navigation files that mbphotomosaic and
 * mbphotogrammetry read (--navigation-file). The tileset is not written yet.
 * The imagelist handling, the navigation, tide and calibration reading and the
 * pose calculation follow mbphotomosaic and mbphotogrammetry.
 *
 * Author:    MB-System contributors
 * Date:    December 2026
 */

#include <ctype.h>
#include <getopt.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

extern "C"
{
#include "mb_define.h"
#include "mb_status.h"
#include "mb_io.h"
#include "mb_aux.h"
}

#include "opencv2/opencv.hpp"

using namespace std;
using namespace cv;

char program_name[] = "mbphoto2tiles";
char help_message[] = "mbphoto2tiles writes the pose of each navigated image of an imagelist, as text in the layout of an MB-System navigation file.";
char usage_message[] = "mbphoto2tiles \n"
                        "\t--verbose\n"
                        "\t--help\n"
                        "\t--input=imagelist\n"
                        "\t--poses-file=file\n"
                        "\t--navigation-file=file\n"
                        "\t--tide-file=file\n"
                        "\t--calibration-file=file\n"
                        "\t--platform-file=platform.plf\n"
                        "\t--camera-sensor=camera_sensor_id\n"
                        "\t--nav-sensor=nav_sensor_id\n"
                        "\t--sensordepth-sensor=sensordepth_sensor_id\n"
                        "\t--heading-sensor=heading_sensor_id\n"
                        "\t--attitude-sensor=attitude_sensor_id\n"
                        "\t--use-left-camera\n"
                        "\t--use-right-camera\n"
                        "\t--use-both-cameras\n";

#define MBP2T_USE_LEFT      1
#define MBP2T_USE_RIGHT     2
#define MBP2T_USE_STEREO    3

#define MBP2T_CAMERA_LEFT   0
#define MBP2T_CAMERA_RIGHT  1

// The calibration of the stereo camera: the camera matrices M1 and M2 of the original images and the projection matrices P1 and P2 of rectified ones
struct mbp2t_calibration_struct {
    bool initialized = false;
    Mat cameraMatrix[2];
    Mat projectionMatrix[2];
    Size imageSize;   // read from the first image used, which all of them are taken to share
};

/*--------------------------------------------------------------------*/
void load_navigation(int verbose, mb_path NavigationFile, int lonflip,
                      int *nnav, double **nptime, double **nplon, double **nplat,
                      double **npheading, double **npspeed, double **npdraft,
                      double **nproll, double **nppitch, double **npheave, int *error)
{
    *error = MB_ERROR_NO_ERROR;
    char *message = NULL;
    FILE *tfp = NULL;
    if ((tfp = fopen(NavigationFile, "r")) == NULL)
        {
        *error = MB_ERROR_OPEN_FAIL;
        fprintf(stderr,"\nUnable to Open Navigation File <%s> for reading\n",NavigationFile);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }
    *nnav = 0;
    char *result;
    mb_path buffer;
    while ((result = fgets(buffer,MB_PATH_MAXLINE,tfp)) == buffer)
        (*nnav)++;
    fclose(tfp);

    /* allocate arrays for nav */
    if (*nnav > 0)
        {
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)nptime, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)nplon, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)nplat, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)npheading, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)npspeed, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)npdraft, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)nproll, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)nppitch, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *nnav * sizeof(double), (void **)npheave, error);
        }

    /* if no nav data then set error */
    else
        {
        *error = MB_ERROR_BAD_DATA;
        }

    /* if error initializing memory or reading data then quit */
    if (*error != MB_ERROR_NO_ERROR)
        {
        mb_error(verbose,*error,&message);
        fprintf(stderr,"\nMBIO Error allocating data arrays:\n%s\n",message);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }

    /* read the data points in the nav file */
    *nnav = 0;
    double *ntime = *nptime;
    double *nlon = *nplon;
    double *nlat = *nplat;
    double *nheading = *npheading;
    double *nspeed = *npspeed;
    double *ndraft = *npdraft;
    double *nroll = *nproll;
    double *npitch = *nppitch;
    double *nheave = *npheave;

    if ((tfp = fopen(NavigationFile, "r")) == NULL)
        {
        *error = MB_ERROR_OPEN_FAIL;
        fprintf(stderr,"\nUnable to open navigation file <%s> for reading\n",NavigationFile);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }

    if (tfp != NULL) {
      bool done = false;
      while (!done) {
        memset(buffer, 0, MB_PATH_MAXLINE);
        if ((result = fgets(buffer,MB_PATH_MAXLINE,tfp)) == NULL) {
          done = true;
        }
        else if (buffer[0] != '#') {
          bool value_ok = false;
          int time_i[7];
          double sec;
          int nget = sscanf(buffer,"%d %d %d %d %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf",
              &time_i[0], &time_i[1], &time_i[2],
              &time_i[3], &time_i[4], &sec, &ntime[*nnav], &nlon[*nnav], &nlat[*nnav],
              &nheading[*nnav], &nspeed[*nnav], &ndraft[*nnav],
              &nroll[*nnav], &npitch[*nnav], &nheave[*nnav]);
          if (nget >= 15)
              value_ok = true;

          /* make sure longitude is defined according to lonflip */
          if (value_ok) {
            if (lonflip == -1 && nlon[*nnav] > 0.0)
                nlon[*nnav] = nlon[*nnav] - 360.0;
            else if (lonflip == 0 && nlon[*nnav] < -180.0)
                nlon[*nnav] = nlon[*nnav] + 360.0;
            else if (lonflip == 0 && nlon[*nnav] > 180.0)
                nlon[*nnav] = nlon[*nnav] - 360.0;
            else if (lonflip == 1 && nlon[*nnav] < 0.0)
                nlon[*nnav] = nlon[*nnav] + 360.0;
          }

          /* output some debug values */
          if (verbose >= 5 && value_ok) {
            fprintf(stderr,"\ndbg5  New navigation point read in program <%s>\n",program_name);
            fprintf(stderr,"dbg5       nav[%d]: %f %f %f\n",
                *nnav,ntime[*nnav], nlon[*nnav], nlat[*nnav]);
          }
          else if (verbose >= 5) {
            fprintf(stderr,"\ndbg5  Error parsing line in navigation file in program <%s>\n",program_name);
            fprintf(stderr,"dbg5       line: %s\n",buffer);
          }

          /* check for reverses or repeats in time */
          if (value_ok) {
            if (*nnav == 0)
              (*nnav)++;
            else if (ntime[*nnav] > ntime[*nnav-1])
              (*nnav)++;
            else if (*nnav > 0 && ntime[*nnav] <= ntime[*nnav-1]
                && verbose >= 5) {
              fprintf(stderr,"\ndbg5  Navigation time error in program <%s>\n",program_name);
              fprintf(stderr,"dbg5       nav[%d]: %f %f %f\n",
                  *nnav-1,ntime[*nnav-1], nlon[*nnav-1], nlat[*nnav-1]);
              fprintf(stderr,"dbg5       nav[%d]: %f %f %f\n",
                  *nnav,ntime[*nnav], nlon[*nnav], nlat[*nnav]);
            }
          }
        }
      }
      fclose(tfp);
    }

}

/*--------------------------------------------------------------------*/
void load_tide(int verbose, mb_path TideFile, int *ntide, double **tptime, double **tptide, int *error)
{
    *error = MB_ERROR_NO_ERROR;
    char *message = NULL;
    FILE *tfp = NULL;
    if ((tfp = fopen(TideFile, "r")) == NULL)
        {
        *error = MB_ERROR_OPEN_FAIL;
        fprintf(stderr,"\nUnable to open tide file <%s> for reading\n",TideFile);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }
    *ntide = 0;
    char *result;
    mb_path buffer;
    while ((result = fgets(buffer,MB_PATH_MAXLINE,tfp)) == buffer)
        (*ntide)++;
    fclose(tfp);

    /* allocate arrays for nav */
    if (*ntide > 0)
        {
        mb_reallocd(verbose, __FILE__, __LINE__, *ntide * sizeof(double), (void **)tptime, error);
        mb_reallocd(verbose, __FILE__, __LINE__, *ntide * sizeof(double), (void **)tptide, error);
        }

    /* if no nav data then set error */
    else
        {
        *error = MB_ERROR_BAD_DATA;
        }

    /* if error initializing memory or reading data then quit */
    if (*error != MB_ERROR_NO_ERROR)
        {
        mb_error(verbose,*error,&message);
        fprintf(stderr,"\nMBIO Error allocating data arrays:\n%s\n",message);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }

    /* read the data points in the nav file */
    *ntide = 0;
    double *ttime = *tptime;
    double *ttide = *tptide;
    if ((tfp = fopen(TideFile, "r")) == NULL)
        {
        *error = MB_ERROR_OPEN_FAIL;
        fprintf(stderr,"\nUnable to open tide file <%s> for reading\n",TideFile);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        exit(*error);
        }
    while ((result = fgets(buffer,MB_PATH_MAXLINE,tfp)) == buffer)
        {
        bool value_ok = false;

        /* read the navigation from an fnv file */
        int nget = sscanf(buffer,"%lf %lf", &ttime[*ntide], &ttide[*ntide]);
        if (nget == 2)
            value_ok = true;

        /* output some debug values */
        if (verbose >= 5 && value_ok)
            {
            fprintf(stderr,"\ndbg5  New tide point read in program <%s>\n",program_name);
            fprintf(stderr,"dbg5       tide[%d]: %f %f\n",
                *ntide, ttime[*ntide], ttide[*ntide]);
            }
        else if (verbose >= 5)
            {
            fprintf(stderr,"\ndbg5  Error parsing line in tide file in program <%s>\n",program_name);
            fprintf(stderr,"dbg5       line: %s\n", buffer);
            }

        /* check for reverses or repeats in time */
        if (value_ok)
            {
            if (*ntide == 0)
                (*ntide)++;
            else if (ttime[*ntide] > ttime[*ntide-1])
                (*ntide)++;
            else if (*ntide > 0 && ttime[*ntide] <= ttime[*ntide-1] && verbose >= 5)
                {
                fprintf(stderr,"\ndbg5  Tide time error in program <%s>\n",program_name);
                fprintf(stderr,"dbg5       tide[%d]: %f %f\n", *ntide-1, ttime[*ntide-1], ttide[*ntide-1]);
                fprintf(stderr,"dbg5       nav[%d]: %f %f\n", *ntide, ttime[*ntide], ttide[*ntide]);
                }
            }
        strncpy(buffer,"\0",sizeof(buffer));
        }
    fclose(tfp);

}
/*--------------------------------------------------------------------*/
void load_calibration(int verbose, mb_path StereoCameraCalibrationFile, struct mbp2t_calibration_struct *calibration, int *error)
{
    FileStorage fstorage;

    /* read the camera matrices and the projection matrices of the stereo camera calibration */
    fstorage.open(StereoCameraCalibrationFile, FileStorage::READ);
    if (fstorage.isOpened()) {
        fstorage["M1"] >> calibration->cameraMatrix[0];
        fstorage["M2"] >> calibration->cameraMatrix[1];
        fstorage["P1"] >> calibration->projectionMatrix[0];
        fstorage["P2"] >> calibration->projectionMatrix[1];
        fstorage.release();
        if (calibration->cameraMatrix[0].rows != 3 || calibration->cameraMatrix[0].cols != 3
            || calibration->cameraMatrix[1].rows != 3 || calibration->cameraMatrix[1].cols != 3) {
            fprintf(stderr,"\nCamera matrices M1 and M2 not found in camera calibration file %s\n",
                StereoCameraCalibrationFile);
            fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
            mb_memory_clear(verbose, error);
            exit(MB_ERROR_BAD_PARAMETER);
        }
        calibration->initialized = true;
    }
    else {
        fprintf(stderr,"\nUnable to read camera calibration file %s\n",
            StereoCameraCalibrationFile);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        mb_memory_clear(verbose, error);
        exit(MB_ERROR_BAD_PARAMETER);
    }
}
/*--------------------------------------------------------------------*/
/* The field of view of a camera in degrees, from the focal length in pixels: 2 atan(size / (2 f)). The original
   images use the camera matrix M, rectified ones the projection matrix P; the sensor size in mm is not needed. */
void camera_fov(const struct mbp2t_calibration_struct *calibration, int camera, bool rectified, double *fovx, double *fovy)
{
    *fovx = 0.0;
    *fovy = 0.0;
    const Mat &matrix = (rectified && calibration->projectionMatrix[camera].rows >= 2
                            && calibration->projectionMatrix[camera].cols >= 2)
                        ? calibration->projectionMatrix[camera] : calibration->cameraMatrix[camera];
    if (calibration->imageSize.width > 0 && calibration->imageSize.height > 0) {
        const double fx = matrix.at<double>(0, 0);
        const double fy = matrix.at<double>(1, 1);
        if (fx > 0.0)
            *fovx = 2.0 * atan(0.5 * calibration->imageSize.width / fx) * 180.0 / M_PI;
        if (fy > 0.0)
            *fovy = 2.0 * atan(0.5 * calibration->imageSize.height / fy) * 180.0 / M_PI;
    }
}
/*--------------------------------------------------------------------*/
/* If line begins with key (which includes the equals sign), point value at what follows it. The length of the key
   is the length compared, so that a longer keyword that begins with the same letters does not match. */
static bool parameter_value(const char *line, const char *key, const char **value)
{
    const size_t length = strlen(key);
    if (strncmp(line, key, length) == 0) {
        *value = line + length;
        return true;
    }
    return false;
}
/*--------------------------------------------------------------------*/
/* The file name of a parameter, with the directory of the imagelist that has it (given in the right image field of a
   parameter entry, empty if there is none) put in front of a relative path, as mbphotomosaic and mbphotogrammetry do. */
static bool parameter_path(const char *value, const char *directory, mb_path path)
{
    mb_path name;
    memset(name, 0, sizeof(mb_path));
    if (sscanf(value, "%1023s", name) != 1)
        return false;
    if (strlen(directory) > 0)
        snprintf(path, sizeof(mb_path), "%s/%s", directory, name);
    else
        snprintf(path, sizeof(mb_path), "%s", name);
    return true;
}
/*--------------------------------------------------------------------*/
int main(int argc, char** argv)
{
    extern char *optarg;
    int    option_index;
    int    errflg = 0;
    int    c;
    bool   help = false;
    int    flag = 0;
    int    verbose = 0;
    int    status = MB_SUCCESS;
    int    error = MB_ERROR_NO_ERROR;
    char   *message = NULL;
    int    intstat = 0;

    /* control parameters of imagelist and poses */
    mb_path ImageListFile;
    mb_path PosesFile;
    bool    poses_file_specified = false;
    mb_path PlatformFile;
    bool    platform_specified = false;
    bool    platform_initialized = false;
    mb_path StereoCameraCalibrationFile;
    bool    calibration_specified = false;
    mb_path NavigationFile;
    bool    navigation_specified = false;
    bool    navigation_initialized = false;
    mb_path TideFile;
    bool    tide_specified = false;
    bool    tide_initialized = false;
    int     use_camera_mode = MBP2T_USE_LEFT;
    int     camera_sensor = -1;
    int     nav_sensor = -1;
    int     sensordepth_sensor = -1;
    int     heading_sensor = -1;
    int     attitude_sensor = -1;
    struct mb_platform_struct *platform = NULL;
    struct mbp2t_calibration_struct calibration;

    /* navigation and tide */
    int     lonflip = 0;
    int     nnav = 0;
    double  *ntime = NULL;
    double  *nlon = NULL;
    double  *nlat = NULL;
    double  *nheading = NULL;
    double  *nspeed = NULL;
    double  *ndraft = NULL;
    double  *nroll = NULL;
    double  *npitch = NULL;
    double  *nheave = NULL;
    int     ntide = 0;
    double  *ttime = NULL;
    double  *ttide = NULL;

    static struct option options[] =
        {
        {"verbose",                         no_argument,          NULL, 0},
        {"help",                            no_argument,          NULL, 0},
        {"input",                           required_argument,    NULL, 0},
        {"poses-file",                      required_argument,    NULL, 0},
        {"navigation-file",                 required_argument,    NULL, 0},
        {"tide-file",                       required_argument,    NULL, 0},
        {"camera-calibration-file",         required_argument,    NULL, 0},
        {"calibration-file",                required_argument,    NULL, 0},
        {"platform-file",                   required_argument,    NULL, 0},
        {"camera-sensor",                   required_argument,    NULL, 0},
        {"nav-sensor",                      required_argument,    NULL, 0},
        {"sensordepth-sensor",              required_argument,    NULL, 0},
        {"heading-sensor",                  required_argument,    NULL, 0},
        {"attitude-sensor",                 required_argument,    NULL, 0},
        {"use-left-camera",                 no_argument,          NULL, 0},
        {"use-right-camera",                no_argument,          NULL, 0},
        {"use-both-cameras",                no_argument,          NULL, 0},
        { NULL,                             0,                    NULL, 0}
        };

    /* set default imagelist file name and initialize file names */
    snprintf(ImageListFile, sizeof(ImageListFile), "imagelist.mb-2");
    memset(PosesFile, 0, sizeof(mb_path));
    memset(StereoCameraCalibrationFile, 0, sizeof(mb_path));
    memset(PlatformFile, 0, sizeof(mb_path));
    memset(NavigationFile, 0, sizeof(mb_path));
    memset(TideFile, 0, sizeof(mb_path));

    /* process argument list */
    while ((c = getopt_long(argc, argv, "", options, &option_index)) != -1)
      switch (c)
        {
        /* long options all return c=0 */
        case 0:
            if (strcmp("verbose", options[option_index].name) == 0)
                verbose++;
            else if (strcmp("help", options[option_index].name) == 0)
                help = true;
            else if (strcmp("input", options[option_index].name) == 0)
                snprintf(ImageListFile, sizeof(ImageListFile), "%s", optarg);
            else if (strcmp("poses-file", options[option_index].name) == 0) {
                snprintf(PosesFile, sizeof(PosesFile), "%s", optarg);
                poses_file_specified = true;
            }
            else if (strcmp("navigation-file", options[option_index].name) == 0) {
                snprintf(NavigationFile, sizeof(NavigationFile), "%s", optarg);
                navigation_specified = true;
            }
            else if (strcmp("tide-file", options[option_index].name) == 0) {
                snprintf(TideFile, sizeof(TideFile), "%s", optarg);
                tide_specified = true;
            }
            else if (strcmp("camera-calibration-file", options[option_index].name) == 0
                     || strcmp("calibration-file", options[option_index].name) == 0) {
                snprintf(StereoCameraCalibrationFile, sizeof(StereoCameraCalibrationFile), "%s", optarg);
                calibration_specified = true;
            }
            else if (strcmp("platform-file", options[option_index].name) == 0) {
                snprintf(PlatformFile, sizeof(PlatformFile), "%s", optarg);
                platform_specified = true;
            }
            else if (strcmp("camera-sensor", options[option_index].name) == 0)
                sscanf(optarg, "%d", &camera_sensor);
            else if (strcmp("nav-sensor", options[option_index].name) == 0)
                sscanf(optarg, "%d", &nav_sensor);
            else if (strcmp("sensordepth-sensor", options[option_index].name) == 0)
                sscanf(optarg, "%d", &sensordepth_sensor);
            else if (strcmp("heading-sensor", options[option_index].name) == 0)
                sscanf(optarg, "%d", &heading_sensor);
            else if (strcmp("attitude-sensor", options[option_index].name) == 0)
                sscanf(optarg, "%d", &attitude_sensor);
            else if (strcmp("use-left-camera", options[option_index].name) == 0)
                use_camera_mode = MBP2T_USE_LEFT;
            else if (strcmp("use-right-camera", options[option_index].name) == 0)
                use_camera_mode = MBP2T_USE_RIGHT;
            else if (strcmp("use-both-cameras", options[option_index].name) == 0)
                use_camera_mode = MBP2T_USE_STEREO;
            break;
        case '?':
            errflg++;
        }

    if (errflg) {
        fprintf(stderr,"usage: %s\n", usage_message);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        error = MB_ERROR_BAD_USAGE;
        exit(error);
    }

    /* if help desired then print it and exit */
    if (help) {
        fprintf(stderr,"\n%s\n", help_message);
        fprintf(stderr,"\nusage: %s\n", usage_message);
        exit(error);
    }

    if (verbose > 0) {
        fprintf(stderr,"\nProgram <%s>\n", program_name);
        fprintf(stderr,"MB-system Version %s\n", MB_VERSION);
        fprintf(stderr,"Control Parameters:\n");
        fprintf(stderr,"     verbose:                          %d\n", verbose);
        fprintf(stderr,"     ImageListFile:                    %s\n", ImageListFile);
        fprintf(stderr,"     PosesFile:                        %s\n", poses_file_specified ? PosesFile : "(standard output)");
        fprintf(stderr,"     use_camera_mode:                  %d\n", use_camera_mode);
    }

    /* the poses go to the poses file or to standard output; everything else goes to standard error */
    FILE *pfp = stdout;
    if (poses_file_specified) {
        if ((pfp = fopen(PosesFile, "w")) == NULL) {
            fprintf(stderr,"\nUnable to open poses file <%s> for writing\n", PosesFile);
            fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
            exit(MB_ERROR_OPEN_FAIL);
        }
    }
    fprintf(pfp, "## Camera poses written by program %s, MB-System Version %s\n", program_name, MB_VERSION);
    fprintf(pfp, "## Imagelist: %s\n", ImageListFile);
    fprintf(pfp, "## The first fifteen columns are those of a navigation file: <yyyy mm dd hh mm ss.ssssss> <epoch seconds> <longitude (deg)> <latitude (deg)> <heading (deg)> <speed (km/hr)> <depth of the camera (m, positive down)> <roll (deg)> <pitch (deg)> <heave (m), zero: the depth has it>\n");
    fprintf(pfp, "## followed by: <camera: 0 left, 1 right> <horizontal field of view (deg)> <vertical field of view (deg)> <image file>\n");

    /* open the imagelist file */
    void *imagelist_ptr = NULL;
    status = mb_imagelist_open(verbose, &imagelist_ptr, ImageListFile, &error);
    if (error != MB_ERROR_NO_ERROR) {
        mb_error(verbose, error, &message);
        fprintf(stderr,"\nMBIO Error opening imagelist: %s\n%s\n", ImageListFile, message);
        fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
        const int exit_code = error;   /* mb_memory_clear() resets error */
        mb_memory_clear(verbose, &error);
        exit(exit_code);
    }

    /* loop over the single images or stereo pairs of the recursive imagelist structure */
    int imageStatus = MB_IMAGESTATUS_NONE;
    bool rectified = false;
    mb_path dpath;
    mb_path imageLeftFile;
    mb_path imageRightFile;
    double left_time_d, right_time_d;
    double left_gain, right_gain;
    double left_exposure, right_exposure;
    int itime = 0;
    int iitime = 0;
    int nimages_listed = 0;
    int nposes = 0;
    int nskipped_nonav = 0;
    bool done = false;

    while (!done) {
        status = mb_imagelist_read(verbose, imagelist_ptr, &imageStatus, &rectified,
                                imageLeftFile, imageRightFile, dpath,
                                &left_time_d, &right_time_d,
                                &left_gain, &right_gain,
                                &left_exposure, &right_exposure, &error);
        if (status != MB_SUCCESS) {
            done = true;
            continue;
        }

        /* an embedded parameter: the name and value are in the left image field and, for a path, the directory of the
           imagelist is in the right image field */
        if (imageStatus == MB_IMAGESTATUS_PARAMETER) {
            const char *value = NULL;
            if (parameter_value(imageLeftFile, "--platform-file=", &value)) {
                if (parameter_path(value, imageRightFile, PlatformFile))
                    platform_specified = true;
            }
            else if (parameter_value(imageLeftFile, "--camera-sensor=", &value))
                sscanf(value, "%d", &camera_sensor);
            else if (parameter_value(imageLeftFile, "--nav-sensor=", &value))
                sscanf(value, "%d", &nav_sensor);
            else if (parameter_value(imageLeftFile, "--sensordepth-sensor=", &value))
                sscanf(value, "%d", &sensordepth_sensor);
            else if (parameter_value(imageLeftFile, "--heading-sensor=", &value))
                sscanf(value, "%d", &heading_sensor);
            else if (parameter_value(imageLeftFile, "--attitude-sensor=", &value))
                sscanf(value, "%d", &attitude_sensor);
            else if (parameter_value(imageLeftFile, "--use-left-camera", &value))
                use_camera_mode = MBP2T_USE_LEFT;
            else if (parameter_value(imageLeftFile, "--use-right-camera", &value))
                use_camera_mode = MBP2T_USE_RIGHT;
            else if (parameter_value(imageLeftFile, "--use-both-cameras", &value))
                use_camera_mode = MBP2T_USE_STEREO;
            else if (parameter_value(imageLeftFile, "--calibration-file=", &value)) {
                if (parameter_path(value, imageRightFile, StereoCameraCalibrationFile))
                    calibration_specified = true;
            }
            else if (parameter_value(imageLeftFile, "--navigation-file=", &value)) {
                if (parameter_path(value, imageRightFile, NavigationFile))
                    navigation_specified = true;
            }
            else if (parameter_value(imageLeftFile, "--tide-file=", &value)) {
                if (parameter_path(value, imageRightFile, TideFile))
                    tide_specified = true;
            }
            continue;
        }

        /* which images of this entry are wanted: a camera index and file for each */
        int ncameras = 0;
        int cameras[2];
        const char *files[2];
        double times[2];
        if (imageStatus == MB_IMAGESTATUS_STEREO || imageStatus == MB_IMAGESTATUS_LEFT
            || imageStatus == MB_IMAGESTATUS_RIGHT || imageStatus == MB_IMAGESTATUS_SINGLE) {
            const bool has_left = (imageStatus == MB_IMAGESTATUS_STEREO || imageStatus == MB_IMAGESTATUS_LEFT
                                    || imageStatus == MB_IMAGESTATUS_SINGLE);
            const bool has_right = (imageStatus == MB_IMAGESTATUS_STEREO || imageStatus == MB_IMAGESTATUS_RIGHT);
            if (has_left && (use_camera_mode == MBP2T_USE_LEFT || use_camera_mode == MBP2T_USE_STEREO)) {
                cameras[ncameras] = MBP2T_CAMERA_LEFT;
                files[ncameras] = imageLeftFile;
                times[ncameras] = left_time_d;
                ncameras++;
            }
            if (has_right && (use_camera_mode == MBP2T_USE_RIGHT || use_camera_mode == MBP2T_USE_STEREO)) {
                cameras[ncameras] = MBP2T_CAMERA_RIGHT;
                files[ncameras] = imageRightFile;
                times[ncameras] = right_time_d;
                ncameras++;
            }
            nimages_listed += (has_left ? 1 : 0) + (has_right ? 1 : 0);
        }

        /* load what has been specified since the last image: platform model, calibration, navigation, tide */
        if (ncameras > 0) {
            if (platform_specified) {
                if (platform_initialized && platform != NULL) {
                    status = mb_platform_deall(verbose, (void **)&platform, &error);
                    platform_initialized = false;
                }
                if (mb_platform_read(verbose, PlatformFile, (void **)&platform, &error) == MB_SUCCESS) {
                    fprintf(stderr, "\nRead platform model from: %s\n", PlatformFile);
                    platform_specified = false;
                    platform_initialized = true;
                }
                else {
                    error = MB_ERROR_OPEN_FAIL;
                    fprintf(stderr,"\nUnable to open and parse platform file: %s\n", PlatformFile);
                    fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
                    const int exit_code = error;   /* mb_memory_clear() resets error */
                    mb_memory_clear(verbose, &error);
                    exit(exit_code);
                }

                /* reset data sources according to commands */
                if (nav_sensor >= 0)
                    platform->source_position = nav_sensor;
                if (sensordepth_sensor >= 0)
                    platform->source_depth = sensordepth_sensor;
                if (heading_sensor >= 0)
                    platform->source_heading = heading_sensor;
                if (attitude_sensor >= 0) {
                    platform->source_rollpitch = attitude_sensor;
                    platform->source_heave = attitude_sensor;
                }
                if (camera_sensor < 0) {
                    for (int isensor=0;isensor<platform->num_sensors;isensor++) {
                        if (platform->sensors[isensor].type == MB_SENSOR_TYPE_CAMERA_STEREO) {
                            camera_sensor = isensor;
                        }
                    }
                }
            }
            if (!platform_initialized) {
                fprintf(stderr,"\nNo platform model file specified, either on command line or in imagelist structure...\n");
                fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
                error = MB_ERROR_BAD_PARAMETER;
                const int exit_code = error;   /* mb_memory_clear() resets error */
                mb_memory_clear(verbose, &error);
                exit(exit_code);
            }

            if (calibration_specified) {
                load_calibration(verbose, StereoCameraCalibrationFile, &calibration, &error);
                fprintf(stderr, "\nStereo camera calibration model read from: %s\n", StereoCameraCalibrationFile);
                calibration_specified = false;
            }
            if (!calibration.initialized) {
                fprintf(stderr,"\nCamera calibration not initialized...\n");
                fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
                error = MB_ERROR_BAD_PARAMETER;
                const int exit_code = error;   /* mb_memory_clear() resets error */
                mb_memory_clear(verbose, &error);
                exit(exit_code);
            }

            if (navigation_specified) {
                load_navigation(verbose, NavigationFile, lonflip,
                                &nnav, &ntime, &nlon, &nlat, &nheading, &nspeed, &ndraft,
                                &nroll, &npitch, &nheave, &error);
                if (nnav > 0) {
                    fprintf(stderr, "\nRead %d navigation records from %s\n", nnav, NavigationFile);
                    navigation_initialized = true;
                    navigation_specified = false;
                }
            }
            if (!navigation_initialized) {
                fprintf(stderr,"\nNo navigation file specified, either on command line or in imagelist structure...\n");
                fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
                error = MB_ERROR_BAD_PARAMETER;
                const int exit_code = error;   /* mb_memory_clear() resets error */
                mb_memory_clear(verbose, &error);
                exit(exit_code);
            }

            if (tide_specified) {
                load_tide(verbose, TideFile, &ntide, &ttime, &ttide, &error);
                if (ntide > 0) {
                    tide_initialized = true;
                    fprintf(stderr, "\nRead %d tide records from %s\n", ntide, TideFile);
                } else {
                    tide_initialized = false;
                }
                tide_specified = false;
            }
        }

        /* the pose of each wanted image */
        for (int iimage = 0; iimage < ncameras; iimage++) {
            const double time_d = times[iimage];

            /* the first image gives the size of all of them, which the field of view needs */
            if (calibration.imageSize.width == 0) {
                Mat first = imread(files[iimage], IMREAD_UNCHANGED);
                if (!first.empty())
                    calibration.imageSize = first.size();
            }

            /* navigation and attitude must exist at the image time */
            if (!(nnav > 0 && time_d >= ntime[0] && time_d <= ntime[nnav-1])) {
                nskipped_nonav++;
                continue;
            }
            double navlon, navlat, heading, speed, draft, roll, pitch, heave;
            intstat = mb_linear_interp_longitude(verbose, ntime-1, nlon-1, nnav, time_d, &navlon, &itime, &error);
            intstat = mb_linear_interp_latitude(verbose, ntime-1, nlat-1, nnav, time_d, &navlat, &itime, &error);
            intstat = mb_linear_interp_heading(verbose, ntime-1, nheading-1, nnav, time_d, &heading, &itime, &error);
            intstat = mb_linear_interp(verbose, ntime-1, nspeed-1, nnav, time_d, &speed, &itime, &error);
            intstat = mb_linear_interp(verbose, ntime-1, ndraft-1, nnav, time_d, &draft, &itime, &error);
            intstat = mb_linear_interp(verbose, ntime-1, nroll-1, nnav, time_d, &roll, &itime, &error);
            intstat = mb_linear_interp(verbose, ntime-1, npitch-1, nnav, time_d, &pitch, &itime, &error);
            intstat = mb_linear_interp(verbose, ntime-1, nheave-1, nnav, time_d, &heave, &itime, &error);
            if (heading < 0.0)
                heading += 360.0;
            else if (heading > 360.0)
                heading -= 360.0;
            double sensordepth = draft + heave;

            /* tide */
            if (tide_initialized && ntide > 1) {
                double tide = 0.0;
                intstat = mb_linear_interp(verbose, ttime-1, ttide-1, ntide, time_d, &tide, &iitime, &error);
                sensordepth = sensordepth - tide;
            }

            /* the position and orientation of this camera */
            double camera_navlon, camera_navlat, camera_sensordepth;
            double camera_heading, camera_roll, camera_pitch;
            status = mb_platform_position(verbose, (void *)platform, camera_sensor, cameras[iimage],
                            navlon, navlat, sensordepth, heading, roll, pitch,
                            &camera_navlon, &camera_navlat, &camera_sensordepth, &error);
            status = mb_platform_orientation_target(verbose, (void *)platform, camera_sensor, cameras[iimage],
                            heading, roll, pitch,
                            &camera_heading, &camera_roll, &camera_pitch, &error);

            double fovx, fovy;
            camera_fov(&calibration, cameras[iimage], rectified, &fovx, &fovy);

            int time_i[7];
            mb_get_date(verbose, time_d, time_i);
            fprintf(pfp, "%4.4d %2.2d %2.2d %2.2d %2.2d %2.2d.%6.6d %.6f %.10f %.10f %.3f %.3f %.4f %.3f %.3f %.4f %d %.3f %.3f %s\n",
                    time_i[0], time_i[1], time_i[2], time_i[3], time_i[4], time_i[5], time_i[6],
                    time_d, camera_navlon, camera_navlat, camera_heading, speed, camera_sensordepth,
                    camera_roll, camera_pitch, 0.0, cameras[iimage], fovx, fovy, files[iimage]);
            nposes++;
        }
    }

    status = mb_imagelist_close(verbose, &imagelist_ptr, &error);
    if (poses_file_specified)
        fclose(pfp);
    if (platform_initialized && platform != NULL)
        status = mb_platform_deall(verbose, (void **)&platform, &error);

    fprintf(stderr, "\nImages in the imagelist:          %d\n", nimages_listed);
    fprintf(stderr, "Poses written:                    %d\n", nposes);
    fprintf(stderr, "Images without navigation:        %d\n", nskipped_nonav);

    /* free the navigation and tide */
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&ntime, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nlon, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nlat, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nheading, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nspeed, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&ndraft, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nroll, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&npitch, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&nheave, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&ttime, &error);
    status = mb_freed(verbose, __FILE__, __LINE__, (void **)&ttide, &error);

    (void)flag;
    (void)intstat;
    mb_memory_clear(verbose, &error);
    exit(MB_ERROR_NO_ERROR);
}
