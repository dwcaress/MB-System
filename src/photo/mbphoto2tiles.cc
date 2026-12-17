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
 * This version computes the pose of each image and the four corners of its image
 * plane, and writes them as text, starting with the layout of the navigation
 * files that mbphotomosaic and mbphotogrammetry read (--navigation-file). The
 * image plane is perpendicular to the optical axis, at the distance where the
 * axis meets the seafloor (a topography grid) or at a fixed standoff. With --glb
 * the planes are also written as one GLB,
 * each a quad textured with its image as an embedded JPEG, by default to images.glb
 * in the current directory, where the survey page of mbmesh finds it as a GLB beneath
 * the survey directory (--no-glb for none). With --surface-tileset the seafloor
 * surface of a topography grid is written as an OGC 3D Tiles tileset of levels of
 * detail, in the layout that mbglb2tiles writes: tileset.json and
 * L<level>/tile_I_J.glb, textured with a mosaic of the images.
 * The imagelist handling, the navigation, tide and calibration reading and the
 * pose calculation follow mbphotomosaic and mbphotogrammetry, by David W. Caress.
 *
 * Authorship: mbphoto2tiles itself (the image planes and their GLB, the surface
 * tileset and its texture mosaic; issues #1629 and #1758) was written by Mike McCann
 * (Monterey Bay Aquarium Research Institute) with Claude, an AI coding agent from
 * Anthropic, under his supervision and review. The copyright notice above is that of
 * the MB-System project, not a list of the authors of this program.
 *
 * Author:    MB-System contributors
 * Date:    December 2026
 */

#include <ctype.h>
#include <getopt.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <functional>
#include <list>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

extern "C"
{
#include "mb_define.h"
#include "mb_status.h"
#include "mb_io.h"
#include "mb_aux.h"
}

#include "opencv2/opencv.hpp"
#include "opencv2/core/utils/filesystem.hpp"

#include "util/logger.h"   // the logger of mbmesh and mbglb2tiles, header only
#include "draco_mesh.h"    // the Draco compression that mbmesh, mbgrd2gltf and mbglb2tiles share (src/mbdraco)

// a message in the printf style, to the log at the level given, with the file, function and line of the caller
#define MBP2T_LOG(level, ...) \
    do { \
        char mbp2t_log_text[2048]; \
        snprintf(mbp2t_log_text, sizeof(mbp2t_log_text), __VA_ARGS__); \
        ::mbmesh::Logger::log(level, __FILE__, __func__, __LINE__, std::string(mbp2t_log_text)); \
    } while (0)

using namespace std;
using namespace cv;

char program_name[] = "mbphoto2tiles";
char help_message[] = "mbphoto2tiles writes the pose and image plane of each navigated image of an imagelist, as text that begins in the layout of an MB-System navigation file.";
char usage_message[] = "mbphoto2tiles \n"
                        "\t--verbose | -V\n"
                        "\t--help | -H\n"
                        "\t--input=imagelist\n"
                        "\t--start=yyyy/mm/dd/hh/mm/ss.ssssss\n"
                        "\t--end=yyyy/mm/dd/hh/mm/ss.ssssss\n"
                        "\t--stride=n\n"
                        "\t--max-overlap=fraction\n"
                        "\t--poses-file=file\n"
                        "\t--navigation-file=file\n"
                        "\t--tide-file=file\n"
                        "\t--calibration-file=file\n"
                        "\t--topography-grid=file\n"
                        "\t--standoff=meters\n"
                        "\t--offset=meters\n"
                        "\t--glb=file\n"
                        "\t--no-glb\n"
                        "\t--geoorigin=longitude,latitude,height\n"
                        "\t--surface-tileset=directory\n"
                        "\t--surface-tile-size=meters\n"
                        "\t--surface-vertices=n\n"
                        "\t--surface-soundings=datalist|file\n"
                        "\t--surface-min-soundings=n\n"
                        "\t--surface-texture-size=pixels\n"
                        "\t--surface-texture-format=jpeg|png\n"
                        "\t--no-draco\n"
                        "\t--draco-precision=meters\n"
                        "\t--draco-normal-bits=n\n"
                        "\t--threads=n\n"
                        "\t--correction-camera-settings\n"
                        "\t--reference-gain=dB\n"
                        "\t--reference-exposure=microseconds\n"
                        "\t--correction-file=imagecorrection.yaml\n"
                        "\t--dark-image-ignore=threshold\n"
                        "\t--dark-image-multiply=threshold/factor\n"
                        "\t--lift[=meters]\n"
                        "\t--local-frame\n"
                        "\t--texture-size=pixels\n"
                        "\t--jpeg-quality=percent\n"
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
    Mat distCoeffs[2];
    Mat R;            // rotation of the right camera relative to the left one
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
        fstorage["D1"] >> calibration->distCoeffs[0];
        fstorage["D2"] >> calibration->distCoeffs[1];
        fstorage["P1"] >> calibration->projectionMatrix[0];
        fstorage["P2"] >> calibration->projectionMatrix[1];
        fstorage["R"] >> calibration->R;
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
/* The unit vector, east north down, of the ray through pixel (u, v) of an image, for a camera with the given attitude
   (degrees). This follows mbgetphotocorrection: the pixel is placed at a unit depth in the camera frame, rotated by
   the roll and pitch of the camera, then by the rotation of the right camera relative to the left one, then by the
   heading. Pixels are in the undistorted image; the camera matrix M, or for rectified images the projection matrix
   P, gives the focal lengths and the principal point. */
static void pixel_ray(int verbose, const struct mbp2t_calibration_struct *calibration, int camera, bool rectified,
                      double u, double v, double roll, double pitch, double heading,
                      double *vx, double *vy, double *vz)
{
    const Mat &matrix = (rectified && calibration->projectionMatrix[camera].rows >= 3
                            && calibration->projectionMatrix[camera].cols >= 3)
                        ? calibration->projectionMatrix[camera] : calibration->cameraMatrix[camera];
    const double fx = matrix.at<double>(0, 0);
    const double fy = matrix.at<double>(1, 1);
    const double cx = matrix.at<double>(0, 2);
    const double cy = matrix.at<double>(1, 2);

    /* the pixel in the camera frame: x to the right, y up the image, z along the optical axis */
    double xx = (u - cx) / fx;
    double yy = (cy - v) / fy;
    double zz = 1.0;
    int error = MB_ERROR_NO_ERROR;
    mb_platform_math_attitude_rotate_beam(verbose, xx, yy, zz, roll, pitch, 0.0, &xx, &yy, &zz, &error);
    const double rr = sqrt(xx * xx + yy * yy + zz * zz);
    double ux = xx / rr;
    double uy = yy / rr;
    double uz = zz / rr;

    /* the right camera is rotated relative to the left one */
    if (camera == MBP2T_CAMERA_RIGHT && calibration->R.rows == 3 && calibration->R.cols == 3) {
        const double rx = ux * calibration->R.at<double>(0,0) + uy * calibration->R.at<double>(0,1) + uz * calibration->R.at<double>(0,2);
        const double ry = ux * calibration->R.at<double>(1,0) + uy * calibration->R.at<double>(1,1) + uz * calibration->R.at<double>(1,2);
        const double rz = ux * calibration->R.at<double>(2,0) + uy * calibration->R.at<double>(2,1) + uz * calibration->R.at<double>(2,2);
        ux = rx;
        uy = ry;
        uz = rz;
    }

    /* rotate by the heading */
    *vx = ux * cos(DTR * heading) + uy * sin(DTR * heading);
    *vy = -ux * sin(DTR * heading) + uy * cos(DTR * heading);
    *vz = uz;
}
/*--------------------------------------------------------------------*/
// An image plane: where the image goes in 3D, for the GLB
struct mbp2t_plane_struct {
    mb_path imageFile;
    int camera;
    bool rectified;
    double lon[4];
    double lat[4];
    double depth[4];
    double camera_lon = 0.0;       // where the camera was and how it was pointed, for the texture of a surface tile
    double camera_lat = 0.0;
    double camera_depth = 0.0;
    double camera_heading = 0.0;
    double camera_roll = 0.0;
    double camera_pitch = 0.0;
    double gain = 0.0;             // dB, and microseconds, as the imagelist has them for the image: zero is not known
    double exposure = 0.0;
    double intensity_factor = 1.0; // what the pixels of its image are multiplied by for the texture of a surface (--correction-camera-settings)
    bool shown = true;             // false for a plane that --max-overlap leaves out of the GLB and the poses, and keeps only for the texture of the surface
};

// WGS 84 geodetic position (degrees, height in meters above the ellipsoid) to Earth-centered Earth-fixed meters
static void geodetic_to_ecef(double lon, double lat, double height, double ecef[3])
{
    const double a = 6378137.0;
    const double f = 1.0 / 298.257223563;
    const double e2 = f * (2.0 - f);
    const double sinlat = sin(DTR * lat);
    const double coslat = cos(DTR * lat);
    const double n = a / sqrt(1.0 - e2 * sinlat * sinlat);
    ecef[0] = (n + height) * coslat * cos(DTR * lon);
    ecef[1] = (n + height) * coslat * sin(DTR * lon);
    ecef[2] = (n * (1.0 - e2) + height) * sinlat;
}

// Earth-centered Earth-fixed meters to a WGS 84 geodetic position (degrees, height in meters above the ellipsoid)
static void ecef_to_geodetic(const double ecef[3], double *lon, double *lat, double *height)
{
    const double a = 6378137.0;
    const double f = 1.0 / 298.257223563;
    const double e2 = f * (2.0 - f);
    const double p = sqrt(ecef[0] * ecef[0] + ecef[1] * ecef[1]);
    double phi = atan2(ecef[2], p * (1.0 - e2));
    double h = 0.0;
    for (int iteration = 0; iteration < 10; iteration++) {
        const double sinphi = sin(phi);
        const double cosphi = cos(phi);
        const double n = a / sqrt(1.0 - e2 * sinphi * sinphi);
        h = (fabs(cosphi) > 1e-9) ? p / cosphi - n : fabs(ecef[2]) / fabs(sinphi) - n * (1.0 - e2);
        phi = atan2(ecef[2], p * (1.0 - e2 * n / (n + h)));
    }
    *lon = RTD * atan2(ecef[1], ecef[0]);
    *lat = RTD * phi;
    *height = h;
}

static std::string json_string(const char *text)
{
    std::string out = "\"";
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '"' || *c == '\\')
            out += '\\';
        if ((unsigned char)*c >= 0x20)
            out += *c;
    }
    return out + "\"";
}

static void put_float(std::vector<unsigned char> *buffer, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, 4);
    for (int i = 0; i < 4; i++)
        buffer->push_back((unsigned char)((bits >> (8 * i)) & 0xff));   // glTF is little endian, whatever the host
}

static void put_uint16(std::vector<unsigned char> *buffer, unsigned int value)
{
    buffer->push_back((unsigned char)(value & 0xff));
    buffer->push_back((unsigned char)((value >> 8) & 0xff));
}

static void put_uint32(std::vector<unsigned char> *buffer, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        buffer->push_back((unsigned char)((value >> (8 * i)) & 0xff));
}

static void pad_to_four(std::vector<unsigned char> *buffer, unsigned char fill)
{
    while (buffer->size() % 4 != 0)
        buffer->push_back(fill);
}

/* Write the image planes as one GLB: a mesh with a primitive for each plane, a quad with the image as its
   texture, embedded as a JPEG. The images are undistorted, as mbphotomosaic does, and reduced to at most texture_size
   pixels on the longer side. The vertices are WGS 84 ECEF meters minus the GeoOrigin, as in the GLBs of mbmesh and
   mbgrd2gltf, or, with local_frame, meters in the east-up-south frame at the GeoOrigin (glTF's Y up), which any glTF
   viewer shows the right way up. The GeoOrigin is the longitude, latitude and height of origin_lonlath. Returns the
   number of planes written. */
static int write_glb(int verbose, const char *glb_file, const std::vector<mbp2t_plane_struct> &planes,
                     const struct mbp2t_calibration_struct *calibration, const double origin_lonlath[3],
                     bool local_frame, int texture_size, int jpeg_quality, int *nplanes_failed)
{
    double center[3];
    geodetic_to_ecef(origin_lonlath[0], origin_lonlath[1], origin_lonlath[2], center);
    const double lon0 = DTR * origin_lonlath[0];
    const double lat0 = DTR * origin_lonlath[1];
    const double east[3] = {-sin(lon0), cos(lon0), 0.0};
    const double north[3] = {-sin(lat0) * cos(lon0), -sin(lat0) * sin(lon0), cos(lat0)};
    const double up[3] = {cos(lat0) * cos(lon0), cos(lat0) * sin(lon0), sin(lat0)};

    /* the images first, as JPEGs, so that a plane whose image cannot be read is left out */
    std::vector<std::vector<unsigned char>> jpegs;
    std::vector<size_t> used;
    for (size_t i = 0; i < planes.size(); i++) {
        const mbp2t_plane_struct &plane = planes[i];
        Mat image = imread(plane.imageFile, IMREAD_COLOR);
        if (image.empty()) {
            MBP2T_LOG(mbmesh::LogLevel::WARN, "Unable to read image %s for the GLB", plane.imageFile);
            (*nplanes_failed)++;
            continue;
        }
        if (!plane.rectified && calibration->distCoeffs[plane.camera].total() > 0) {
            Mat undistorted;
            undistort(image, undistorted, calibration->cameraMatrix[plane.camera], calibration->distCoeffs[plane.camera], noArray());
            image = undistorted;
        }
        const int longer = std::max(image.cols, image.rows);
        if (texture_size > 0 && longer > texture_size) {
            const double factor = (double)texture_size / longer;
            Mat reduced;
            resize(image, reduced, Size(), factor, factor, INTER_AREA);
            image = reduced;
        }
        std::vector<unsigned char> encoded;
        std::vector<int> parameters = {IMWRITE_JPEG_QUALITY, jpeg_quality};
        if (!imencode(".jpg", image, encoded, parameters)) {
            MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to encode image %s as a JPEG", plane.imageFile);
            (*nplanes_failed)++;
            continue;
        }
        jpegs.push_back(encoded);
        used.push_back(i);
        if (verbose > 0)
            fprintf(stderr, "GLB plane %zu: %s -> %dx%d JPEG, %zu bytes\n", used.size(), plane.imageFile, image.cols, image.rows, encoded.size());
    }
    const size_t n = used.size();
    if (n == 0)
        return 0;

    /* the binary chunk: positions, texture coordinates, indices, then the images */
    std::vector<unsigned char> bin;
    std::vector<double> minimum(3 * n), maximum(3 * n);
    for (size_t k = 0; k < n; k++) {
        const mbp2t_plane_struct &plane = planes[used[k]];
        for (int c = 0; c < 4; c++) {
            double ecef[3];
            geodetic_to_ecef(plane.lon[c], plane.lat[c], -plane.depth[c], ecef);
            const double d[3] = {ecef[0] - center[0], ecef[1] - center[1], ecef[2] - center[2]};
            double v[3];
            if (local_frame) {
                v[0] = d[0] * east[0] + d[1] * east[1] + d[2] * east[2];
                v[1] = d[0] * up[0] + d[1] * up[1] + d[2] * up[2];
                v[2] = -(d[0] * north[0] + d[1] * north[1] + d[2] * north[2]);
            }
            else {
                v[0] = d[0];
                v[1] = d[1];
                v[2] = d[2];
            }
            for (int axis = 0; axis < 3; axis++) {
                const float f = (float)v[axis];
                put_float(&bin, f);
                if (c == 0) {
                    minimum[3 * k + axis] = f;
                    maximum[3 * k + axis] = f;
                }
                else {
                    minimum[3 * k + axis] = std::min(minimum[3 * k + axis], (double)f);
                    maximum[3 * k + axis] = std::max(maximum[3 * k + axis], (double)f);
                }
            }
        }
    }
    const size_t uv_offset = bin.size();
    const float uv[8] = {0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f};   // upper left, upper right, lower right, lower left
    for (size_t k = 0; k < n; k++)
        for (int i = 0; i < 8; i++)
            put_float(&bin, uv[i]);
    const size_t index_offset = bin.size();
    for (size_t k = 0; k < n; k++) {
        // counterclockwise as seen from the camera side: the corners are in the order of the image, which is clockwise from there
        const unsigned int triangles[6] = {0, 2, 1,  0, 3, 2};
        for (int i = 0; i < 6; i++)
            put_uint16(&bin, triangles[i]);
    }
    pad_to_four(&bin, 0);
    const size_t index_length = bin.size() - index_offset;
    std::vector<size_t> image_offset(n), image_length(n);
    for (size_t k = 0; k < n; k++) {
        image_offset[k] = bin.size();
        image_length[k] = jpegs[k].size();
        bin.insert(bin.end(), jpegs[k].begin(), jpegs[k].end());
        pad_to_four(&bin, 0);
    }

    /* the JSON chunk */
    double minlon = 1e30, maxlon = -1e30, minlat = 1e30, maxlat = -1e30;
    for (size_t k = 0; k < n; k++)
        for (int c = 0; c < 4; c++) {
            minlon = std::min(minlon, planes[used[k]].lon[c]);
            maxlon = std::max(maxlon, planes[used[k]].lon[c]);
            minlat = std::min(minlat, planes[used[k]].lat[c]);
            maxlat = std::max(maxlat, planes[used[k]].lat[c]);
        }
    std::ostringstream json;
    json.precision(10);
    json << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"MB-System mbphoto2tiles\",\"extras\":{\"MB-System\":{"
         << "\"content\":{\"role\":\"images\",\"description\":\"Posed and sized image planes, each textured with its image\",\"planes\":" << n << "},"
         << "\"vertexConvention\":" << json_string(local_frame
                ? "Vertices are meters in the local east-up-south frame at the GeoOrigin (glTF Y up): X east, Y up, Z south."
                : "Vertices are WGS 84 ECEF positions in meters minus the center (the GeoOrigin ECEF position). The axes are those of ECEF, not a local east-north-up frame.") << ","
         << "\"verticalReference\":\"A depth is negated and used as a height above the WGS 84 ellipsoid. No geoid correction is applied.\","
         << "\"georeference\":{\"crs\":\"EPSG:4978\",\"center\":[" << center[0] << "," << center[1] << "," << center[2] << "],"
         << "\"geodeticCenter\":{\"crs\":\"EPSG:4979\",\"longitude\":" << origin_lonlath[0] << ",\"latitude\":" << origin_lonlath[1]
         << ",\"height\":" << origin_lonlath[2] << "},\"extent\":{\"west\":" << minlon << ",\"east\":" << maxlon << ",\"south\":" << minlat
         << ",\"north\":" << maxlat << "},\"heightReference\":\"ellipsoid\",\"vertexCoordinates\":\""
         << (local_frame ? "localEastUpSouth" : "relativeToCenter") << "\",\"schemaVersion\":1},\"schemaVersion\":1}}},"
         << "\"extensionsUsed\":[\"KHR_materials_unlit\"],\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"name\":\"images\"}],";

    json << "\"meshes\":[{\"name\":\"image_planes\",\"primitives\":[";
    for (size_t k = 0; k < n; k++)
        json << (k ? "," : "") << "{\"attributes\":{\"POSITION\":" << 3 * k << ",\"TEXCOORD_0\":" << 3 * k + 1 << "},\"indices\":" << 3 * k + 2
             << ",\"material\":" << k << ",\"mode\":4}";
    json << "]}],\"materials\":[";
    for (size_t k = 0; k < n; k++)
        json << (k ? "," : "") << "{\"name\":" << json_string(planes[used[k]].imageFile)
             << ",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":" << k << "},\"metallicFactor\":0.0,\"roughnessFactor\":1.0},"
             << "\"doubleSided\":true,\"extensions\":{\"KHR_materials_unlit\":{}}}";
    json << "],\"textures\":[";
    for (size_t k = 0; k < n; k++)
        json << (k ? "," : "") << "{\"sampler\":0,\"source\":" << k << "}";
    json << "],\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":33071,\"wrapT\":33071}],\"images\":[";
    for (size_t k = 0; k < n; k++)
        json << (k ? "," : "") << "{\"bufferView\":" << 3 + k << ",\"mimeType\":\"image/jpeg\",\"name\":" << json_string(planes[used[k]].imageFile) << "}";
    json << "],\"accessors\":[";
    for (size_t k = 0; k < n; k++) {
        json << (k ? "," : "") << "{\"bufferView\":0,\"byteOffset\":" << 48 * k << ",\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":["
             << minimum[3 * k] << "," << minimum[3 * k + 1] << "," << minimum[3 * k + 2] << "],\"max\":["
             << maximum[3 * k] << "," << maximum[3 * k + 1] << "," << maximum[3 * k + 2] << "]},"
             << "{\"bufferView\":1,\"byteOffset\":" << 32 * k << ",\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
             << "{\"bufferView\":2,\"byteOffset\":" << 12 * k << ",\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}";
    }
    json << "],\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" << 48 * n << ",\"target\":34962},"
         << "{\"buffer\":0,\"byteOffset\":" << uv_offset << ",\"byteLength\":" << 32 * n << ",\"target\":34962},"
         << "{\"buffer\":0,\"byteOffset\":" << index_offset << ",\"byteLength\":" << index_length << ",\"target\":34963}";
    for (size_t k = 0; k < n; k++)
        json << ",{\"buffer\":0,\"byteOffset\":" << image_offset[k] << ",\"byteLength\":" << image_length[k] << "}";
    json << "],\"buffers\":[{\"byteLength\":" << bin.size() << "}]}";

    std::string json_text = json.str();
    while (json_text.size() % 4 != 0)
        json_text += ' ';

    /* the GLB container: header, JSON chunk, binary chunk */
    std::vector<unsigned char> glb;
    put_uint32(&glb, 0x46546C67);   // "glTF"
    put_uint32(&glb, 2);
    put_uint32(&glb, (uint32_t)(12 + 8 + json_text.size() + 8 + bin.size()));
    put_uint32(&glb, (uint32_t)json_text.size());
    put_uint32(&glb, 0x4E4F534A);   // "JSON"
    glb.insert(glb.end(), json_text.begin(), json_text.end());
    put_uint32(&glb, (uint32_t)bin.size());
    put_uint32(&glb, 0x004E4942);   // "BIN\0"
    glb.insert(glb.end(), bin.begin(), bin.end());

    FILE *gfp = fopen(glb_file, "wb");
    if (gfp == NULL || fwrite(glb.data(), 1, glb.size(), gfp) != glb.size()) {
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to write GLB file <%s>", glb_file);
        if (gfp != NULL)
            fclose(gfp);
        return -1;
    }
    fclose(gfp);
    return (int)n;
}

/*--------------------------------------------------------------------*/
// The frame of a tileset: the east, north and up axes at the GeoOrigin, in WGS 84 ECEF, and its position
struct mbp2t_frame_struct {
    double center[3];   // ECEF position of the GeoOrigin
    double east[3];
    double north[3];
    double up[3];
};

static void make_frame(const double origin_lonlath[3], struct mbp2t_frame_struct *frame)
{
    geodetic_to_ecef(origin_lonlath[0], origin_lonlath[1], origin_lonlath[2], frame->center);
    const double lon0 = DTR * origin_lonlath[0];
    const double lat0 = DTR * origin_lonlath[1];
    const double east[3] = {-sin(lon0), cos(lon0), 0.0};
    const double north[3] = {-sin(lat0) * cos(lon0), -sin(lat0) * sin(lon0), cos(lat0)};
    const double up[3] = {cos(lat0) * cos(lon0), cos(lat0) * sin(lon0), sin(lat0)};
    for (int i = 0; i < 3; i++) {
        frame->east[i] = east[i];
        frame->north[i] = north[i];
        frame->up[i] = up[i];
    }
}

// A position as east, north and up meters from the origin of the frame
static void to_enu(const struct mbp2t_frame_struct *frame, double lon, double lat, double depth, double enu[3])
{
    double ecef[3];
    geodetic_to_ecef(lon, lat, -depth, ecef);
    const double d[3] = {ecef[0] - frame->center[0], ecef[1] - frame->center[1], ecef[2] - frame->center[2]};
    enu[0] = d[0] * frame->east[0] + d[1] * frame->east[1] + d[2] * frame->east[2];
    enu[1] = d[0] * frame->north[0] + d[1] * frame->north[1] + d[2] * frame->north[2];
    enu[2] = d[0] * frame->up[0] + d[1] * frame->up[1] + d[2] * frame->up[2];
}

struct mbp2t_cell_struct {
    int i;
    int j;
    std::vector<size_t> members;   // every plane whose center is in the cell
    std::vector<size_t> kept;      // those that this level shows, a thinning of them
    std::string uri;
    double minimum[3];
    double maximum[3];
    double geometric_error;
};

static int floor_div(int a, int b)
{
    return (a >= 0) ? a / b : -((-a + b - 1) / b);
}

static void write_box(std::ostringstream &json, const double minimum[3], const double maximum[3])
{
    json << "{\"box\":[";
    for (int i = 0; i < 3; i++)
        json << (i ? "," : "") << 0.5 * (minimum[i] + maximum[i]);
    json << "," << 0.5 * (maximum[0] - minimum[0]) << ",0,0,0," << 0.5 * (maximum[1] - minimum[1]) << ",0,0,0,"
         << 0.5 * (maximum[2] - minimum[2]) << "]}";
}

/* The lift of a tileset: none unless --lift is given; with a value, that many meters; without one, enough to put the lowest point
   10 m above the ellipsoid, to a meter, as mbmesh and mbglb2tiles decide it */
static double decide_lift(bool lift_requested, bool lift_given, double lift_value, double lowest_height)
{
    if (!lift_requested)
        return 0.0;
    return lift_given ? lift_value : (lowest_height < 10.0 ? ceil(10.0 - lowest_height) : 0.0);
}

/* Write tileset.json for the levels of tiles: the root is the tile of the top level, or a tile without content over those of the top
   level, with the transform of the frame at the GeoOrigin and the lift; each tile's children are the tiles of the level below whose
   lattice squares it holds. The geometric error of each tile is made greater than those of its children. role_extras is the text of
   the entry of the tileset's extras that says what the tiles hold, for example "images":{...}, without a trailing comma. The levels
   are those that the caller has made: their cells have the uri, the box in the frame and the geometric error. Returns false for a
   failure to write the file. */
static bool write_tileset_json(const char *directory, const mbp2t_frame_struct &frame, const double origin_lonlath[3], double lift,
                               std::vector<std::map<std::pair<int, int>, mbp2t_cell_struct>> &levels, int top,
                               double west, double south, double east_, double north_, const std::string &role_extras,
                               const char *command_line)
{
    /* tileset.json: the root is the tile of the top level, with the transform; the others are its descendants */
    std::ostringstream json;
    json.precision(12);
    /* the root: the tile of the top level if there is only one, else a tile without content over the tiles of the top level */
    mbp2t_cell_struct root;
    const bool virtual_root = levels[top].size() > 1;
    if (virtual_root) {
        root.i = 0;
        root.j = 0;
        root.geometric_error = 0.0;
        for (int axis = 0; axis < 3; axis++) {
            root.minimum[axis] = 1e30;
            root.maximum[axis] = -1e30;
        }
        for (const auto &entry : levels[top])
            for (int axis = 0; axis < 3; axis++) {
                root.minimum[axis] = std::min(root.minimum[axis], entry.second.minimum[axis]);
                root.maximum[axis] = std::max(root.maximum[axis], entry.second.maximum[axis]);
            }
    }
    else
        root = levels[top].begin()->second;
    std::function<void(int, const mbp2t_cell_struct &, std::ostringstream &, bool)> write_node;
    write_node = [&](int k, const mbp2t_cell_struct &cell, std::ostringstream &out, bool is_root) {
        out << "{";
        if (is_root) {
            const double origin[3] = {frame.center[0] + lift * frame.up[0], frame.center[1] + lift * frame.up[1],
                                      frame.center[2] + lift * frame.up[2]};
            out << "\"transform\":[" << frame.east[0] << "," << frame.east[1] << "," << frame.east[2] << ",0,"
                << frame.north[0] << "," << frame.north[1] << "," << frame.north[2] << ",0,"
                << frame.up[0] << "," << frame.up[1] << "," << frame.up[2] << ",0,"
                << origin[0] << "," << origin[1] << "," << origin[2] << ",1],";
        }
        out << "\"boundingVolume\":";
        write_box(out, cell.minimum, cell.maximum);
        out << ",\"geometricError\":" << cell.geometric_error;
        if (is_root)
            out << ",\"refine\":\"REPLACE\"";
        if (!cell.uri.empty())
            out << ",\"content\":{\"uri\":" << json_string(cell.uri.c_str()) << "}";
        std::vector<const mbp2t_cell_struct *> children;
        if (is_root && virtual_root) {
            for (const auto &child : levels[top])
                children.push_back(&child.second);
        }
        else if (k > 0)
            for (const auto &child : levels[k - 1])
                if (floor_div(child.second.i, 2) == cell.i && floor_div(child.second.j, 2) == cell.j)
                    children.push_back(&child.second);
        if (!children.empty()) {
            out << ",\"children\":[";
            for (size_t c = 0; c < children.size(); c++) {
                if (c)
                    out << ",";
                write_node((is_root && virtual_root) ? top : k - 1, *children[c], out, false);
            }
            out << "]";
        }
        out << "}";
    };
    /* a parent's geometric error is never less than its children's: the same texel size at the floor of the texture size would not do */
    std::function<double(int, mbp2t_cell_struct &)> enforce = [&](int k, mbp2t_cell_struct &cell) -> double {
        double child_error = 0.0;
        if (k > 0)
            for (auto &child : levels[k - 1])
                if (floor_div(child.second.i, 2) == cell.i && floor_div(child.second.j, 2) == cell.j)
                    child_error = std::max(child_error, enforce(k - 1, child.second));
        if (k > 0 && cell.geometric_error <= child_error)
            cell.geometric_error = child_error + 1e-6 * k;
        return cell.geometric_error;
    };
    double top_error = 0.0;
    for (auto &entry : levels[top])
        top_error = std::max(top_error, enforce(top, entry.second));
    if (virtual_root) {
        root = mbp2t_cell_struct(root);
        root.geometric_error = top_error + 1e-6;
    }
    else
        root = levels[top].begin()->second;

    double diagonal = sqrt((root.maximum[0] - root.minimum[0]) * (root.maximum[0] - root.minimum[0])
                           + (root.maximum[1] - root.minimum[1]) * (root.maximum[1] - root.minimum[1])
                           + (root.maximum[2] - root.minimum[2]) * (root.maximum[2] - root.minimum[2]));
    json << "{\"asset\":{\"version\":\"1.1\",\"generator\":\"MB-System mbphoto2tiles " << MB_VERSION << "\"},"
         << "\"geometricError\":" << std::max(diagonal, root.geometric_error) << ",";
    json << "\"extras\":{\"georeference\":{\"schemaVersion\":1,\"crs\":\"EPSG:4978\",\"vertexCoordinates\":\"localFrame\",\"center\":["
         << frame.center[0] << "," << frame.center[1] << "," << frame.center[2] << "],\"geodeticCenter\":{\"crs\":\"EPSG:4979\",\"longitude\":"
         << origin_lonlath[0] << ",\"latitude\":" << origin_lonlath[1] << ",\"height\":" << origin_lonlath[2]
         << "},\"heightReference\":\"ellipsoid\",\"extent\":{\"west\":" << west << ",\"south\":" << south << ",\"east\":" << east_
         << ",\"north\":" << north_ << "},\"liftMeters\":" << lift << "},"
         << role_extras << ",\"provenance\":{\"@type\":\"prov:Activity\",\"schemaVersion\":1,\"software\":{\"@type\":\"prov:SoftwareAgent\",\"name\":\"mbphoto2tiles\",\"version\":\""
         << MB_VERSION << "\"},\"commandLine\":" << json_string(command_line) << "}},";
    json << "\"root\":";
    write_node(top, root, json, true);
    json << "}";

    char json_path[2 * MB_PATH_MAXLINE];
    snprintf(json_path, sizeof(json_path), "%s/tileset.json", directory);
    FILE *jfp = fopen(json_path, "wb");
    const std::string text = json.str();
    if (jfp == NULL || fwrite(text.data(), 1, text.size(), jfp) != text.size()) {
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to write tileset file <%s>", json_path);
        if (jfp != NULL)
            fclose(jfp);
        return false;
    }
    fclose(jfp);
    return true;
}
/*--------------------------------------------------------------------*/
// A tile of the seafloor surface: a mesh over a square of the lattice of the frame, from the topography grid
struct mbp2t_surface_tile_struct {
    std::vector<float> position;         // east, up, south meters from the GeoOrigin (the frame of the glTF), three for each vertex
    std::vector<float> normal;           // unit vectors in the same frame
    std::vector<float> texcoord;         // u from west to east and v from north (0) to south (1), so that an image of the tile has north at the top
    std::vector<unsigned int> index;     // counterclockwise triangles as seen from above
    double minimum[3];                   // the box of the vertices in the east, north and up axes of the frame
    double maximum[3];
    double west, east, south, north;     // longitude and latitude of the vertices (degrees)
    std::vector<float> lattice_up;       // the up of the frame at each vertex of the lattice of the tile, a from west to east in b from south to north
    std::vector<char> lattice_valid;     // whether the lattice vertex has data
};

/* The point of the grid at the east and north of the frame: the longitude, latitude and height that the vertical there reaches. The longitude and
   latitude are found from the point on the plane through the GeoOrigin and then, with the height that the grid gives, from the point at that
   height, so that the vertex is at the east and north asked for to within a millimeter. Returns false where the grid has no data. */
static bool surface_point(int verbose, void *topogrid_ptr, int lonflip, const struct mbp2t_frame_struct &frame, const double origin_lonlath[3],
                          double east, double north, double *lon, double *lat, double *height)
{
    double up = 0.0;
    for (int pass = 0; pass < 2; pass++) {
        double ecef[3], h;
        for (int c = 0; c < 3; c++)
            ecef[c] = frame.center[c] + east * frame.east[c] + north * frame.north[c] + up * frame.up[c];
        ecef_to_geodetic(ecef, lon, lat, &h);
        mb_apply_lonflip(verbose, lonflip, lon);
        double topo = 0.0;
        int error = MB_ERROR_NO_ERROR;
        if (mb_topogrid_topo(verbose, topogrid_ptr, *lon, *lat, &topo, &error) != MB_SUCCESS)
            return false;
        *height = topo;
        up = topo - origin_lonlath[2];
    }
    return true;
}

/* STOPGAP, TO BE REPLACED BY mbgrid AND mbmesh. Everything from here to the end of read_soundings_of() (mbp2t_vertex_sums,
   mbp2t_sounding_grid_struct, read_soundings, read_soundings_of), with the options --surface-soundings and --surface-min-soundings, is a quick
   way to see the surface of the photogrammetry soundings. It is a plain mean of the soundings in each vertex, and it does the processing of the
   soundings poorly, as mbgrid and mbmesh do it better:
     - no outlier rejection: a few bad stereo matches pull a vertex up or down, which shows as spikes and walls. mbgrid has the median, minimum
       and maximum filters, --clip and the CUBE algorithm (-F9) for that, and mbmesh estimates normals from the neighbors of each sounding;
     - no editing of its own: only the beam flags stored in the swath files are honored. The place to remove bad soundings is mbclean and
       mbedit (with mbprocess applying the edits), so that every program that reads the files gets them;
     - a height field only, one height for each east and north, so no overhangs. mbmesh fits a 3D surface (screened Poisson reconstruction) that
       can show them, which the LASS photographs under overhangs call for, and fills voids and removes islands;
     - no handling of gaps (the vertices of too few soundings are holes), no uncertainty, and a spread of the heights that is only logged.
   The plan is to make the surface from the grid of mbgrid, which --topography-grid already takes, or from the mesh of mbmesh, and to keep this
   program to the texturing. Once that works, this code and its tests can be removed, apart from mbp2t_height_source if a mesh is to be a source.
   The log line "heights of the soundings minus those of the topography grid" is of use meanwhile as a check of the frame and of the offset
   between the photogrammetry and the multibeam.

   The soundings of swath files (those of photogrammetry, format 251, for example) binned onto the vertices of the lattice of the surface tiles, as
   the sum of their heights in the frame of the GeoOrigin, the sum of the squares and their number, for each vertex the soundings within half a
   spacing of it on each side. The vertices are kept in blocks of n1 on a side, a block owning those from its index times n1 up to the next, so that
   each vertex of the lattice has one owner whatever tile it is on the edge of. Only the blocks of the L0 squares of the tiles and those around them
   take soundings. A coarser level is made from the level below it on demand: a vertex is the weighted sum of the nine vertices around the one at
   the same place below, with weights 1/2, 1 and 1/2 on each axis, which is the average over its own larger cell. */
struct mbp2t_vertex_sums {
    double sum = 0.0;
    double sum2 = 0.0;
    double count = 0.0;
};

struct mbp2t_sounding_grid_struct {
    int n1 = 64;               // vertices on a side of a block: the vertices of a tile less one
    double spacing0 = 0.25;    // the spacing of the vertices of L0, in meters
    double min_soundings = 10.0;
    std::set<std::pair<int, int>> allowed;   // the L0 blocks that take soundings
    mutable std::vector<std::map<std::pair<int, int>, std::vector<mbp2t_vertex_sums>>> blocks;   // by level
    /* what was read */
    long nfiles = 0, npings = 0, nread = 0, nflagged = 0, nbad = 0, ninside = 0, noutside = 0;
    /* the block that the last sounding was in, for the next one, which is usually in it too */
    int last_i = 0, last_j = 0;
    std::vector<mbp2t_vertex_sums> *last_block = NULL;

    void init(int nvertices, double spacing, int min_count, const std::set<std::pair<int, int>> &squares)
    {
        n1 = nvertices - 1;
        spacing0 = spacing;
        min_soundings = min_count;
        blocks.assign(32, std::map<std::pair<int, int>, std::vector<mbp2t_vertex_sums>>());
        allowed.clear();
        for (const auto &square : squares)
            for (int di = -1; di <= 1; di++)
                for (int dj = -1; dj <= 1; dj++)
                    allowed.insert(std::make_pair(square.first + di, square.second + dj));
        last_block = NULL;
    }

    /* a sounding at the east and north of the frame, with its height in it */
    void add(double east, double north, double up)
    {
        const double fi = floor(east / spacing0 + 0.5), fj = floor(north / spacing0 + 0.5);
        if (!(fabs(fi) < 1.0e8 && fabs(fj) < 1.0e8)) {
            noutside++;
            return;
        }
        const int vi = (int)fi, vj = (int)fj;
        const int bi = floor_div(vi, n1), bj = floor_div(vj, n1);
        std::vector<mbp2t_vertex_sums> *block;
        if (last_block != NULL && bi == last_i && bj == last_j)
            block = last_block;
        else {
            const std::pair<int, int> key(bi, bj);
            auto found = blocks[0].find(key);
            if (found != blocks[0].end())
                block = &found->second;
            else if (allowed.count(key)) {
                block = &blocks[0][key];
                block->assign((size_t)n1 * n1, mbp2t_vertex_sums());
            }
            else {
                noutside++;
                return;
            }
            last_i = bi;
            last_j = bj;
            last_block = block;
        }
        mbp2t_vertex_sums &v = (*block)[(size_t)(vj - bj * n1) * n1 + (vi - bi * n1)];
        v.sum += up;
        v.sum2 += up * up;
        v.count += 1.0;
        ninside++;
    }

    /* the sums at the vertex (vi, vj) of the level; zeros if there is none */
    mbp2t_vertex_sums at(int level, int vi, int vj) const
    {
        const std::pair<int, int> key(floor_div(vi, n1), floor_div(vj, n1));
        auto found = blocks[level].find(key);
        if (found == blocks[level].end()) {
            if (level == 0)
                return mbp2t_vertex_sums();
            std::vector<mbp2t_vertex_sums> block((size_t)n1 * n1);
            const double weight[3] = {0.5, 1.0, 0.5};
            bool any = false;
            for (int b = 0; b < n1; b++)
                for (int a = 0; a < n1; a++) {
                    mbp2t_vertex_sums &v = block[(size_t)b * n1 + a];
                    const int wi = key.first * n1 + a, wj = key.second * n1 + b;
                    for (int db = -1; db <= 1; db++)
                        for (int da = -1; da <= 1; da++) {
                            const mbp2t_vertex_sums u = at(level - 1, 2 * wi + da, 2 * wj + db);
                            const double w = weight[da + 1] * weight[db + 1];
                            v.sum += w * u.sum;
                            v.sum2 += w * u.sum2;
                            v.count += w * u.count;
                        }
                    any = any || v.count > 0.0;
                }
            if (!any)
                block.clear();   // a mark that there is nothing here
            found = blocks[level].insert(std::make_pair(key, block)).first;
        }
        if (found->second.empty())
            return mbp2t_vertex_sums();
        return found->second[(size_t)(vj - key.second * n1) * n1 + (vi - key.first * n1)];
    }

    /* the mean height at the vertex, if it has the minimum number of soundings */
    bool vertex(int level, int vi, int vj, double *up) const
    {
        if (level < 0 || level >= (int)blocks.size())
            return false;
        const mbp2t_vertex_sums v = at(level, vi, vj);
        if (!(v.count >= min_soundings) || !(v.count > 0.0))
            return false;
        *up = v.sum / v.count;
        return true;
    }
};

/* Where the heights of the vertices come from: the topography grid or the binned soundings (a stopgap, see above). The grid is the way to go,
   from mbgrid for a height field. A mesh from mbmesh would be another source here, with the texture of a tile found by projecting its triangles
   into the images instead of the vertices of a lattice. */
struct mbp2t_height_source {
    void *topogrid_ptr = NULL;
    int lonflip = 0;
    const struct mbp2t_sounding_grid_struct *soundings = NULL;
};

/* Read the soundings of one swath file into the grid. The position of each is that of the camera of its ping, in the frame, with its offsets
   across and along the track turned by the heading; its height is the depth of the sensor less the depth of the sounding. Beams that are flagged
   or have no depth are left out. Returns false if the file cannot be read. */
static bool read_soundings(int verbose, const char *file, int format, int lonflip, const struct mbp2t_frame_struct &frame,
                           struct mbp2t_sounding_grid_struct *grid)
{
    int error = MB_ERROR_NO_ERROR;
    void *mbio = NULL;
    double begin_time_d, end_time_d;
    int max_beams, max_amp, max_pixels;
    double bounds[4] = {-360.0, 360.0, -90.0, 90.0};
    int begin_time_i[7] = {1930, 1, 1, 0, 0, 0, 0}, end_time_i[7] = {3000, 1, 1, 0, 0, 0, 0};
    if (mb_read_init(verbose, (char *)file, format, 1, lonflip, bounds, begin_time_i, end_time_i, 0.0, 1.0e9, &mbio, &begin_time_d,
                     &end_time_d, &max_beams, &max_amp, &max_pixels, &error) != MB_SUCCESS) {
        char *message = NULL;
        mb_error(verbose, error, &message);
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to open the swath file <%s> of format %d for the soundings: %s", file, format, message);
        return false;
    }
    char *flags = NULL;
    double *bath = NULL, *amp = NULL, *across = NULL, *along = NULL, *ss = NULL, *ssacross = NULL, *ssalong = NULL;
    if (mb_register_array(verbose, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&flags, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&across, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&along, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssacross, &error) != MB_SUCCESS
        || mb_register_array(verbose, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssalong, &error) != MB_SUCCESS) {
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to allocate the memory to read the swath file <%s>", file);
        mb_close(verbose, &mbio, &error);
        return false;
    }
    bool ok = true;
    while (true) {
        void *store = NULL;
        int kind, time_i[7], nbath, namp, nss;
        double time_d, lon, lat, speed, heading, distance, altitude, sensordepth;
        char comment[MB_COMMENT_MAXLINE];
        int status = mb_get_all(verbose, mbio, &store, &kind, time_i, &time_d, &lon, &lat, &speed, &heading, &distance, &altitude,
                                &sensordepth, &nbath, &namp, &nss, flags, bath, amp, across, along, ss, ssacross, ssalong, comment, &error);
        if (error == MB_ERROR_TIME_GAP) {
            error = MB_ERROR_NO_ERROR;
            status = MB_SUCCESS;
        }
        if (status != MB_SUCCESS) {
            if (error == MB_ERROR_EOF)
                break;
            if (error < MB_ERROR_NO_ERROR)
                continue;   // a non-fatal error: reading can go on
            char *message = NULL;
            mb_error(verbose, error, &message);
            MBP2T_LOG(mbmesh::LogLevel::ERROR, "Error reading the swath file <%s>: %s", file, message);
            ok = false;
            break;
        }
        if (kind != MB_DATA_DATA)
            continue;
        grid->npings++;
        if (!(isfinite(lon) && isfinite(lat) && isfinite(heading) && isfinite(sensordepth))) {
            grid->nbad += nbath;
            continue;
        }
        double ping[3];
        to_enu(&frame, lon, lat, sensordepth, ping);
        const double heading_x = sin(heading * DTR), heading_y = cos(heading * DTR);
        for (int i = 0; i < nbath; i++) {
            grid->nread++;
            if (!mb_beam_ok(flags[i])) {
                grid->nflagged++;
                continue;
            }
            if (!(isfinite(bath[i]) && isfinite(across[i]) && isfinite(along[i]))) {
                grid->nbad++;
                continue;
            }
            grid->add(ping[0] + heading_y * across[i] + heading_x * along[i], ping[1] - heading_x * across[i] + heading_y * along[i],
                      ping[2] + sensordepth - bath[i]);
        }
    }
    mb_close(verbose, &mbio, &error);
    return ok;
}

/* Read the soundings of a swath file or of the swath files of a datalist, as other programs do, into the grid. Returns the number of files read, or
   -1 for a failure. */
static int read_soundings_of(int verbose, const char *path, int lonflip, const struct mbp2t_frame_struct &frame,
                             struct mbp2t_sounding_grid_struct *grid)
{
    int error = MB_ERROR_NO_ERROR;
    int format = 0;
    mb_path name;
    snprintf(name, sizeof(name), "%s", path);
    if (mb_get_format(verbose, name, NULL, &format, &error) == MB_SUCCESS && format > 0) {
        if (!read_soundings(verbose, path, format, lonflip, frame, grid))
            return -1;
        grid->nfiles++;
        return 1;
    }
    void *datalist = NULL;
    if (mb_datalist_open(verbose, &datalist, name, MB_DATALIST_LOOK_UNSET, &error) != MB_SUCCESS) {
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to open the swath file or datalist <%s> of the soundings", path);
        return -1;
    }
    mb_path file, processed_file, alternate_file, directory;
    int processed_status, alternate_status;
    double weight;
    const auto begin = std::chrono::steady_clock::now();
    bool ok = true;
    while (mb_datalist_read3(verbose, datalist, &processed_status, file, processed_file, &alternate_status, alternate_file, directory,
                             &format, &weight, &error) == MB_SUCCESS) {
        if (format <= 0 || file[0] == '#')
            continue;
        const char *use = (processed_status == MB_PROCESSED_USE) ? processed_file : file;
        const long before = grid->nread;
        if (!read_soundings(verbose, use, format, lonflip, frame, grid)) {
            ok = false;
            break;
        }
        grid->nfiles++;
        LOG_DEBUG("[soundings]", use, ": pings so far", grid->npings, ", soundings read in it", grid->nread - before);
        if (grid->nfiles % 20 == 0)
            LOG_INFO("[soundings]", grid->nfiles, "files read,", grid->nread, "soundings,", std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(), "s");
    }
    mb_datalist_close(verbose, &datalist, &error);
    return ok ? (int)grid->nfiles : -1;
}

/* Make the mesh of one tile. The vertices are on a lattice of nvertices on a side with the given spacing in meters, in the east and north
   of the frame; the tile of the lattice square (level_i, level_j) has the vertices of integer multiples of the spacing, so that neighbors of
   a level have the same vertices on their shared edge. The normals come from the vertices around each one, including a ring outside the tile,
   so that they agree across a shared edge too. A vertex where the grid has no data is left out with its triangles. Returns false if the tile has no
   triangle. */
static bool build_surface_tile(int verbose, const struct mbp2t_height_source &source, const struct mbp2t_frame_struct &frame, const double origin_lonlath[3],
                               int level, int level_i, int level_j, double spacing, int nvertices, struct mbp2t_surface_tile_struct *tile)
{
    const int n = nvertices;
    const int nside = n + 2;   // a ring of one around the tile
    std::vector<char> valid((size_t)nside * nside, 0);
    std::vector<double> enu((size_t)3 * nside * nside, 0.0), lons((size_t)nside * nside, 0.0), lats((size_t)nside * nside, 0.0);
    for (int b = -1; b <= n; b++)
        for (int a = -1; a <= n; a++) {
            const size_t k = (size_t)(b + 1) * nside + (a + 1);
            const double east = ((double)level_i * (n - 1) + a) * spacing;
            const double north = ((double)level_j * (n - 1) + b) * spacing;
            double lon, lat, height;
            if (source.soundings != NULL) {
                /* the soundings are in the frame already: a vertex with enough of them is where their mean puts it */
                double up;
                if (source.soundings->vertex(level, level_i * (n - 1) + a, level_j * (n - 1) + b, &up)) {
                    valid[k] = 1;
                    enu[3 * k] = east;
                    enu[3 * k + 1] = north;
                    enu[3 * k + 2] = up;
                    double ecef[3], h;
                    for (int c = 0; c < 3; c++)
                        ecef[c] = frame.center[c] + east * frame.east[c] + north * frame.north[c] + up * frame.up[c];
                    ecef_to_geodetic(ecef, &lons[k], &lats[k], &h);
                    mb_apply_lonflip(verbose, source.lonflip, &lons[k]);
                }
            }
            else if (surface_point(verbose, source.topogrid_ptr, source.lonflip, frame, origin_lonlath, east, north, &lon, &lat, &height)) {
                valid[k] = 1;
                to_enu(&frame, lon, lat, -height, &enu[3 * k]);
                lons[k] = lon;
                lats[k] = lat;
            }
        }
    auto at = [&](int a, int b) { return (size_t)(b + 1) * nside + (a + 1); };

    /* the triangles of the squares whose four vertices have data, and the vertices that they use */
    std::vector<unsigned int> quad_index;
    std::vector<int> used((size_t)n * n, -1);
    int nused = 0;
    tile->index.clear();
    for (int b = 0; b < n - 1; b++)
        for (int a = 0; a < n - 1; a++) {
            if (!(valid[at(a, b)] && valid[at(a + 1, b)] && valid[at(a + 1, b + 1)] && valid[at(a, b + 1)]))
                continue;
            const int corner[4][2] = {{a, b}, {a + 1, b}, {a + 1, b + 1}, {a, b + 1}};   // southwest, southeast, northeast, northwest
            unsigned int id[4];
            for (int c = 0; c < 4; c++) {
                int &slot = used[(size_t)corner[c][1] * n + corner[c][0]];
                if (slot < 0)
                    slot = nused++;
                id[c] = (unsigned int)slot;
            }
            const unsigned int triangles[6] = {id[0], id[1], id[2],  id[0], id[2], id[3]};
            tile->index.insert(tile->index.end(), triangles, triangles + 6);
        }
    if (tile->index.empty())
        return false;

    tile->lattice_up.assign((size_t)n * n, 0.0f);
    tile->lattice_valid.assign((size_t)n * n, 0);
    for (int b = 0; b < n; b++)
        for (int a = 0; a < n; a++)
            if (valid[at(a, b)]) {
                tile->lattice_valid[(size_t)b * n + a] = 1;
                tile->lattice_up[(size_t)b * n + a] = (float)enu[3 * at(a, b) + 2];
            }

    tile->position.assign((size_t)3 * nused, 0.0f);
    tile->normal.assign((size_t)3 * nused, 0.0f);
    tile->texcoord.assign((size_t)2 * nused, 0.0f);
    for (int axis = 0; axis < 3; axis++) {
        tile->minimum[axis] = 1e30;
        tile->maximum[axis] = -1e30;
    }
    tile->west = tile->south = 1e30;
    tile->east = tile->north = -1e30;
    for (int b = 0; b < n; b++)
        for (int a = 0; a < n; a++) {
            const int slot = used[(size_t)b * n + a];
            if (slot < 0)
                continue;
            const size_t k = at(a, b);
            const double *p = &enu[3 * k];
            for (int axis = 0; axis < 3; axis++) {
                tile->minimum[axis] = std::min(tile->minimum[axis], p[axis]);
                tile->maximum[axis] = std::max(tile->maximum[axis], p[axis]);
            }
            tile->west = std::min(tile->west, lons[k]);
            tile->east = std::max(tile->east, lons[k]);
            tile->south = std::min(tile->south, lats[k]);
            tile->north = std::max(tile->north, lats[k]);

            /* the tangents along east and north, across the vertices on either side where they have data and from the vertex itself if only one side has */
            double te[3] = {1.0, 0.0, 0.0}, tn[3] = {0.0, 1.0, 0.0};
            const size_t west_k = at(a - 1, b), east_k = at(a + 1, b), south_k = at(a, b - 1), north_k = at(a, b + 1);
            const bool have_west = valid[west_k], have_east = valid[east_k], have_south = valid[south_k], have_north = valid[north_k];
            for (int axis = 0; axis < 3; axis++) {
                if (have_west && have_east)
                    te[axis] = enu[3 * east_k + axis] - enu[3 * west_k + axis];
                else if (have_east)
                    te[axis] = enu[3 * east_k + axis] - p[axis];
                else if (have_west)
                    te[axis] = p[axis] - enu[3 * west_k + axis];
                if (have_south && have_north)
                    tn[axis] = enu[3 * north_k + axis] - enu[3 * south_k + axis];
                else if (have_north)
                    tn[axis] = enu[3 * north_k + axis] - p[axis];
                else if (have_south)
                    tn[axis] = p[axis] - enu[3 * south_k + axis];
            }
            double nrm[3] = {te[1] * tn[2] - te[2] * tn[1], te[2] * tn[0] - te[0] * tn[2], te[0] * tn[1] - te[1] * tn[0]};
            const double length = sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
            if (length > 0.0)
                for (int axis = 0; axis < 3; axis++)
                    nrm[axis] /= length;
            else {
                nrm[0] = 0.0;
                nrm[1] = 0.0;
                nrm[2] = 1.0;
            }

            /* east, north and up of the frame as east, up and south of the glTF */
            tile->position[3 * slot] = (float)p[0];
            tile->position[3 * slot + 1] = (float)p[2];
            tile->position[3 * slot + 2] = (float)(-p[1]);
            tile->normal[3 * slot] = (float)nrm[0];
            tile->normal[3 * slot + 1] = (float)nrm[2];
            tile->normal[3 * slot + 2] = (float)(-nrm[1]);
            tile->texcoord[2 * slot] = (float)((double)a / (n - 1));
            tile->texcoord[2 * slot + 1] = (float)(1.0 - (double)b / (n - 1));
        }
    return true;
}

/* The rotation of a camera as the matrix T (row-major) that takes a vector in the frame of the camera (x to the right of the image, y up it, z along
   the optical axis) to east, north and down: the rotation by roll and pitch, then by that of the right camera relative to the left one, then by the
   heading, in the order of pixel_ray, whose rays it gives. Its transpose takes a ray in the world to the camera. */
static void camera_rotation(int verbose, const struct mbp2t_calibration_struct *calibration, int camera,
                            double roll, double pitch, double heading, double T[9])
{
    for (int j = 0; j < 3; j++) {
        double xx = (j == 0) ? 1.0 : 0.0, yy = (j == 1) ? 1.0 : 0.0, zz = (j == 2) ? 1.0 : 0.0;
        int error = MB_ERROR_NO_ERROR;
        mb_platform_math_attitude_rotate_beam(verbose, xx, yy, zz, roll, pitch, 0.0, &xx, &yy, &zz, &error);
        double ux = xx, uy = yy, uz = zz;
        if (camera == MBP2T_CAMERA_RIGHT && calibration->R.rows == 3 && calibration->R.cols == 3) {
            ux = xx * calibration->R.at<double>(0,0) + yy * calibration->R.at<double>(0,1) + zz * calibration->R.at<double>(0,2);
            uy = xx * calibration->R.at<double>(1,0) + yy * calibration->R.at<double>(1,1) + zz * calibration->R.at<double>(1,2);
            uz = xx * calibration->R.at<double>(2,0) + yy * calibration->R.at<double>(2,1) + zz * calibration->R.at<double>(2,2);
        }
        T[j] = ux * cos(DTR * heading) + uy * sin(DTR * heading);
        T[3 + j] = -ux * sin(DTR * heading) + uy * cos(DTR * heading);
        T[6 + j] = uz;
    }
}

// How a point of the frame is seen by the camera of a plane
struct mbp2t_projection_struct {
    double camera[3];                  // east, north and up of the camera in the frame
    double T[9];
    double fx, fy, cx, cy;             // the camera matrix of the images, or the projection matrix of rectified ones
    double width, height;              // of the image in pixels
    double minimum[2], maximum[2];     // the box in east and north that can hold the part of the surface that the image shows
};

static void make_projection(int verbose, const struct mbp2t_calibration_struct *calibration, const struct mbp2t_frame_struct &frame,
                            const mbp2t_plane_struct &plane, struct mbp2t_projection_struct *projection)
{
    to_enu(&frame, plane.camera_lon, plane.camera_lat, plane.camera_depth, projection->camera);
    camera_rotation(verbose, calibration, plane.camera, plane.camera_roll, plane.camera_pitch, plane.camera_heading, projection->T);
    const Mat &matrix = (plane.rectified && calibration->projectionMatrix[plane.camera].rows >= 3
                            && calibration->projectionMatrix[plane.camera].cols >= 3)
                        ? calibration->projectionMatrix[plane.camera] : calibration->cameraMatrix[plane.camera];
    projection->fx = matrix.at<double>(0, 0);
    projection->fy = matrix.at<double>(1, 1);
    projection->cx = matrix.at<double>(0, 2);
    projection->cy = matrix.at<double>(1, 2);
    projection->width = calibration->imageSize.width;
    projection->height = calibration->imageSize.height;

    /* the corners of the plane are where the rays through the corners of the image are at the range of the plane; the surface is on the same
       rays, a little farther. The box has the corners and the points at twice their distance from the camera, and the texels outside the image
       are found by the projection anyway. */
    for (int axis = 0; axis < 2; axis++) {
        projection->minimum[axis] = 1e30;
        projection->maximum[axis] = -1e30;
    }
    for (int c = 0; c < 4; c++) {
        double corner[3];
        to_enu(&frame, plane.lon[c], plane.lat[c], plane.depth[c], corner);
        for (int axis = 0; axis < 2; axis++) {
            const double far_point = projection->camera[axis] + 2.0 * (corner[axis] - projection->camera[axis]);
            projection->minimum[axis] = std::min(projection->minimum[axis], std::min(corner[axis], far_point));
            projection->maximum[axis] = std::max(projection->maximum[axis], std::max(corner[axis], far_point));
        }
    }
}

/* The pixel (u, v) of the image where the camera sees a point of the frame (east, north and up in meters), false if the point is behind the camera */
static bool project_point(const struct mbp2t_projection_struct &projection, double east, double north, double up, double *u, double *v,
                          double *depth = NULL)
{
    const double d[3] = {east - projection.camera[0], north - projection.camera[1], -(up - projection.camera[2])};
    double c[3];
    for (int j = 0; j < 3; j++)
        c[j] = projection.T[j] * d[0] + projection.T[3 + j] * d[1] + projection.T[6 + j] * d[2];
    if (!(c[2] > 1.0e-6))
        return false;
    *u = projection.cx + projection.fx * c[0] / c[2];
    *v = projection.cy - projection.fy * c[1] / c[2];
    if (depth != NULL)
        *depth = c[2];   // along the optical axis, the standoff of the correction table
    return true;
}

/* The factor that the pixels of an image are multiplied by so that it looks as it would with the reference camera gain and exposure, as
   mbphotomosaic does for --correction-camera-settings: 10^((reference gain - gain) / 20) for the gain in dB, and for the exposure time, which
   the camera sets in steps, the ratio of the steps of its brightness (1 at 8000 microseconds or more, 1.14 from 4000, 1.4 from 2000, 2 from 1000
   and 1 below that). A gain or exposure that is not positive is not known, and is not corrected for (mbphotomosaic would take a gain of zero
   as a gain of 0 dB). */
static double exposure_step(double exposure)
{
    if (exposure >= 7999.0)
        return 1.0;
    if (exposure >= 3999.0)
        return 1.14;
    if (exposure >= 1999.0)
        return 1.4;
    if (exposure >= 999.0)
        return 2.0;
    return 1.0;
}

static double camera_settings_factor(double gain, double exposure, double reference_gain, double reference_exposure)
{
    double factor = 1.0;
    if (gain > 0.0 && reference_gain > 0.0)
        factor *= pow(10.0, (reference_gain - gain) / 20.0);
    if (exposure > 0.0 && reference_exposure > 0.0)
        factor *= exposure_step(exposure) / exposure_step(reference_exposure);
    return factor;
}

/* The 3D table of the correction of the brightness and color of an image by the position of the pixel in the image and the standoff, made by
   mbgetphotocorrection and used by mbphotomosaic with --correction-file: an OpenCV file with the bounds of the table (the first and last value and
   the spacing of x, y and z, in pixels and meters), and for each camera a table of Y (and Cr and Cb, for version 3 and later) with the average
   intensity of the pixels there. A node k of the table is at k times the spacing in x and y and at the first value plus k times the spacing in z. A
   pixel is corrected by the ratio of the reference intensity, the average of the centers of the tables of the two cameras, to the intensity that the
   table has at its position and standoff. */
struct mbp2t_correction_struct {
    bool loaded = false;
    bool color = false;                 // there are tables of Cr and Cb
    int version = 0;
    double xmin = 0.0, xmax = 0.0, dx = 0.0, ymin = 0.0, ymax = 0.0, dy = 0.0, zmin = 0.0, zmax = 0.0, dz = 0.0;
    int nx = 0, ny = 0, nz = 0;
    cv::Mat y[2], cr[2], cb[2];
    double reference_y = 0.0, reference_cr = 0.0, reference_cb = 0.0;
    double reference_gain = 0.0, reference_exposure = 0.0;   // dB and microseconds, of a file of version 2 or later, else those of mbphotomosaic
};

/* What the texture of the surface does to the images, besides the camera settings of the planes: the table, and the dark images of
   --dark-image-ignore and --dark-image-multiply, as in mbphotomosaic by the mean of Y of the undistorted image. */
struct mbp2t_texture_options_struct {
    const struct mbp2t_correction_struct *correction = NULL;
    bool dark_ignore = false;
    double dark_ignore_threshold = 0.0;
    bool dark_multiply = false;
    double dark_multiply_threshold = 0.0;
    double dark_multiply_factor = 1.0;
};

/* Read a correction file. A reference gain and exposure of the command line, if there are any (greater than zero), replace those of the file. Returns
   false with a message for a file that cannot be read or has tables that are not of the same shape. */
static bool load_correction(const char *file, double gain_override, double exposure_override, struct mbp2t_correction_struct *correction,
                            std::string *message)
{
    cv::FileStorage storage;
    try {
        storage.open(file, cv::FileStorage::READ);
    }
    catch (const cv::Exception &) {
    }
    if (!storage.isOpened()) {
        *message = std::string("Unable to read the image correction file ") + file;
        return false;
    }
    cv::Mat bounds;
    int version = 1;
    storage["ImageCorrectionVersion"] >> version;
    storage["ImageCorrectionBounds"] >> bounds;
    if (bounds.empty() || bounds.rows != 3 || bounds.cols < 3 || bounds.depth() != CV_32F) {
        *message = std::string("The image correction file ") + file + " has no 3 by 3 ImageCorrectionBounds of floats";
        return false;
    }
    correction->version = version;
    correction->xmin = bounds.at<float>(0, 0); correction->xmax = bounds.at<float>(0, 1); correction->dx = bounds.at<float>(0, 2);
    correction->ymin = bounds.at<float>(1, 0); correction->ymax = bounds.at<float>(1, 1); correction->dy = bounds.at<float>(1, 2);
    correction->zmin = bounds.at<float>(2, 0); correction->zmax = bounds.at<float>(2, 1); correction->dz = bounds.at<float>(2, 2);
    if (!(correction->dx > 0.0 && correction->dy > 0.0 && correction->dz > 0.0)) {
        *message = std::string("The image correction file ") + file + " has a spacing that is not greater than zero";
        return false;
    }
    if (version >= 2) {
        storage["ImageCorrectionReferenceGain"] >> correction->reference_gain;
        storage["ImageCorrectionReferenceExposure"] >> correction->reference_exposure;
    }
    else {
        correction->reference_gain = 14.0;
        correction->reference_exposure = 8000.0;
    }
    if (gain_override > 0.0)
        correction->reference_gain = gain_override;
    if (exposure_override > 0.0)
        correction->reference_exposure = exposure_override;
    correction->color = version >= 3;
    if (version <= 2) {
        storage["ImageCorrectionTable1"] >> correction->y[0];
        storage["ImageCorrectionTable2"] >> correction->y[1];
    }
    else {
        storage["ImageCorrectionTableY1"] >> correction->y[0];
        storage["ImageCorrectionTableCr1"] >> correction->cr[0];
        storage["ImageCorrectionTableCb1"] >> correction->cb[0];
        storage["ImageCorrectionTableY2"] >> correction->y[1];
        storage["ImageCorrectionTableCr2"] >> correction->cr[1];
        storage["ImageCorrectionTableCb2"] >> correction->cb[1];
    }
    storage.release();
    for (int camera = 0; camera < 2; camera++) {
        std::vector<const cv::Mat *> tables = {&correction->y[camera]};
        if (correction->color) {
            tables.push_back(&correction->cr[camera]);
            tables.push_back(&correction->cb[camera]);
        }
        for (const cv::Mat *table : tables) {
            if (table->empty() || table->dims != 3 || table->depth() != CV_32F || table->size[0] < 2 || table->size[1] < 2 || table->size[2] < 2) {
                *message = std::string("The image correction file ") + file + " has a table that is not three-dimensional of floats with at least two values on each side";
                return false;
            }
            if (camera == 0 && table == &correction->y[0]) {
                correction->nx = table->size[0];
                correction->ny = table->size[1];
                correction->nz = table->size[2];
            }
            else if (table->size[0] != correction->nx || table->size[1] != correction->ny || table->size[2] != correction->nz) {
                *message = std::string("The image correction file ") + file + " has tables of different sizes";
                return false;
            }
        }
    }

    /* the reference: the average of the intensities at the centers of the two tables, where the center is the middle of the standoffs at the middle of the
       image that have data, as mbphotomosaic finds it */
    const int icen = correction->nx / 2, jcen = correction->ny / 2;
    double center_y[2], center_cr[2] = {0.0, 0.0}, center_cb[2] = {0.0, 0.0};
    for (int camera = 0; camera < 2; camera++) {
        int kcen = correction->nz / 2, k0 = correction->nz, k1 = -1;
        for (int k = 0; k < correction->nz; k++) {
            if (correction->y[camera].at<float>(icen, jcen, k) > 0.0f) {
                if (k0 > k)
                    k0 = k;
                k1 = k;
            }
            else if (k == 1 && k0 == 0) {   /* an isolated value at k = 0 is not data */
                k0 = correction->nz;
                k1 = -1;
            }
        }
        if (k1 >= k0)
            kcen = (k0 + k1) / 2;
        center_y[camera] = correction->y[camera].at<float>(icen, jcen, kcen);
        if (correction->color) {
            center_cr[camera] = correction->cr[camera].at<float>(icen, jcen, kcen);
            center_cb[camera] = correction->cb[camera].at<float>(icen, jcen, kcen);
        }
    }
    correction->reference_y = 0.5 * (center_y[0] + center_y[1]);
    correction->reference_cr = 0.5 * (center_cr[0] + center_cr[1]);
    correction->reference_cb = 0.5 * (center_cb[0] + center_cb[1]);
    correction->loaded = true;
    return true;
}

/* The value of a table at the pixel (u, v) of an image and a standoff in meters, interpolated in the three directions between the eight nodes around
   it. A node without data (zero) takes the mean of those around the point that have, and a point with none of them has no value (zero). */
static double correction_value(const struct mbp2t_correction_struct &correction, const cv::Mat &table, double u, double v, double standoff)
{
    const double fx = u / correction.dx, fy = v / correction.dy, fz = (standoff - correction.zmin) / correction.dz;
    const int ix = std::min(std::max((int)floor(fx), 0), correction.nx - 2);
    const int iy = std::min(std::max((int)floor(fy), 0), correction.ny - 2);
    const int iz = std::min(std::max((int)floor(fz), 0), correction.nz - 2);
    const double wx = std::min(std::max(fx - ix, 0.0), 1.0);
    const double wy = std::min(std::max(fy - iy, 0.0), 1.0);
    const double wz = std::min(std::max(fz - iz, 0.0), 1.0);
    double node[8], sum = 0.0;
    int ndata = 0;
    for (int n = 0; n < 8; n++) {
        node[n] = table.at<float>(ix + (n & 1), iy + ((n >> 1) & 1), iz + ((n >> 2) & 1));
        if (node[n] > 0.0) {
            sum += node[n];
            ndata++;
        }
    }
    if (ndata == 0)
        return 0.0;
    double value = 0.0;
    for (int n = 0; n < 8; n++) {
        if (!(node[n] > 0.0))
            node[n] = sum / ndata;
        value += node[n] * ((n & 1) ? wx : 1.0 - wx) * (((n >> 1) & 1) ? wy : 1.0 - wy) * (((n >> 2) & 1) ? wz : 1.0 - wz);
    }
    return value;
}

/* Where the time goes in making the surface tileset, in seconds that the threads together spend (so that with threads it is more than the time that
   passes): the first pass over the lattice of tiles that builds each tile to see whether it has data, the second that builds the tiles of L0 again for
   their textures and the coarser ones, the choice of the image of each texel, reading and undistorting the images, taking the pixels, reducing the
   textures of the children, encoding the textures and writing the GLBs. Logged at the end. */
enum { MBP2T_T_GEOMETRY_PLAN, MBP2T_T_GEOMETRY_TILES, MBP2T_T_SELECT, MBP2T_T_READ, MBP2T_T_PIXELS, MBP2T_T_REDUCE, MBP2T_T_ENCODE, MBP2T_T_WRITE, MBP2T_T_COUNT };
static std::atomic<long long> mbp2t_nanoseconds[MBP2T_T_COUNT];
struct mbp2t_timer {
    int what;
    std::chrono::steady_clock::time_point begin;
    explicit mbp2t_timer(int w) : what(w), begin(std::chrono::steady_clock::now()) {}
    ~mbp2t_timer() { mbp2t_nanoseconds[what] += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin).count(); }
};

/* The undistorted images that were used last, as the images of a mosaic are undistorted: the images that a tile uses are most of the images of
   its neighbors, which the tiles of a level are made next to, so that each image is read a few times, not once for each tile. An image that
   cannot be read is remembered as such. */
struct mbp2t_image_cache_struct {
    std::list<std::pair<size_t, cv::Mat>> entries;   // most recently used first
    size_t bytes = 0;
    size_t limit = (size_t)512 << 20;
    std::set<size_t> failed;
    std::mutex mutex;                          // for all of this, and for the means of the images; the threads of the tiles share the cache
    std::condition_variable loaded;
    std::set<size_t> loading;                  // images that a thread is reading, which the others wait for rather than read again
};

static cv::Mat cached_image(struct mbp2t_image_cache_struct *cache, const std::vector<mbp2t_plane_struct> &planes, size_t index,
                            const struct mbp2t_calibration_struct *calibration)
{
    std::unique_lock<std::mutex> lock(cache->mutex);
    for (;;) {
        for (auto entry = cache->entries.begin(); entry != cache->entries.end(); ++entry)
            if (entry->first == index) {
                cache->entries.splice(cache->entries.begin(), cache->entries, entry);
                return entry->second;
            }
        if (cache->loading.count(index) == 0)
            break;
        cache->loaded.wait(lock);
    }
    cache->loading.insert(index);
    lock.unlock();

    const mbp2t_plane_struct &plane = planes[index];
    Mat image;
    {
        mbp2t_timer timer(MBP2T_T_READ);
        try {
            image = imread(plane.imageFile, IMREAD_COLOR);
            if (image.empty())
                MBP2T_LOG(mbmesh::LogLevel::WARN, "Unable to read image %s for the surface texture", plane.imageFile);
            else if (!plane.rectified && calibration->distCoeffs[plane.camera].total() > 0) {
                Mat undistorted;
                undistort(image, undistorted, calibration->cameraMatrix[plane.camera], calibration->distCoeffs[plane.camera], noArray());
                image = undistorted;
            }
        }
        catch (const std::exception &) {
            image = Mat();
        }
    }

    lock.lock();
    if (image.empty())
        cache->failed.insert(index);
    const size_t size = image.empty() ? 0 : image.total() * image.elemSize();
    while (!cache->entries.empty() && cache->bytes + size > cache->limit) {
        const cv::Mat &oldest = cache->entries.back().second;
        cache->bytes -= oldest.empty() ? 0 : oldest.total() * oldest.elemSize();
        cache->entries.pop_back();
    }
    cache->entries.push_front(std::make_pair(index, image));
    cache->bytes += size;
    cache->loading.erase(index);
    cache->loaded.notify_all();
    return image;
}

/* The mean of Y of the undistorted image of a plane, as mbphotomosaic finds it for the dark images, kept in means (negative until it is found; an
   image that cannot be read is not dark). */
static double image_mean_y(struct mbp2t_image_cache_struct *cache, const std::vector<mbp2t_plane_struct> &planes, size_t index,
                           const struct mbp2t_calibration_struct *calibration, std::vector<double> *means)
{
    {
        std::lock_guard<std::mutex> lock(cache->mutex);
        if ((*means)[index] >= 0.0)
            return (*means)[index];
    }
    double mean_y = 1.0e9;
    const Mat image = cached_image(cache, planes, index, calibration);
    if (!image.empty() && image.type() == CV_8UC3) {
        Mat ycrcb;
        cvtColor(image, ycrcb, COLOR_BGR2YCrCb);
        mean_y = cv::mean(ycrcb)[0];
    }
    std::lock_guard<std::mutex> lock(cache->mutex);
    (*means)[index] = mean_y;
    return mean_y;
}

// The grey of a texel that no image shows
#define MBP2T_TEXTURE_FILL 192

/* Paint the texture of a tile of L0 from the images. Each texel is where the surface of the tile is, at its east and north, with the height of the
   mesh (the vertices of the lattice, interpolated); every plane whose image can show it projects it into its image, and the image that shows it
   nearest its center is the one whose pixel it takes (as mbphotomosaic does with the pixels of its images, with no blending), by bilinear
   interpolation. Texels outside the mesh and those that no image shows keep the fill. Returns the number of texels painted. */
static int paint_texture(const struct mbp2t_surface_tile_struct &tile, int level_i, int level_j, double tile_size, int nvertices, int size,
                         const std::vector<mbp2t_plane_struct> &planes, const std::vector<mbp2t_projection_struct> &projections,
                         const struct mbp2t_calibration_struct *calibration, struct mbp2t_image_cache_struct *cache,
                         const struct mbp2t_texture_options_struct *options, std::vector<double> *means, cv::Mat *mosaic)
{
    const int n = nvertices;
    const size_t ntexels = (size_t)size * size;
    std::vector<float> best(ntexels, -1.0f), best_u(ntexels, 0.0f), best_v(ntexels, 0.0f), best_depth(ntexels, 0.0f);
    std::vector<int> owner(ntexels, -1);
    const double east0 = level_i * tile_size;
    const double north0 = level_j * tile_size;
    std::unique_ptr<mbp2t_timer> select_timer(new mbp2t_timer(MBP2T_T_SELECT));
    for (size_t p = 0; p < planes.size(); p++) {
        const mbp2t_projection_struct &projection = projections[p];
        if (projection.maximum[0] < east0 || projection.minimum[0] > east0 + tile_size
            || projection.maximum[1] < north0 || projection.minimum[1] > north0 + tile_size)
            continue;
        if (options->dark_ignore && image_mean_y(cache, planes, p, calibration, means) < options->dark_ignore_threshold)
            continue;
        const int x0 = std::max(0, (int)floor((std::max(projection.minimum[0], east0) - east0) / tile_size * size));
        const int x1 = std::min(size - 1, (int)ceil((std::min(projection.maximum[0], east0 + tile_size) - east0) / tile_size * size));
        const int y0 = std::max(0, (int)floor((1.0 - (std::min(projection.maximum[1], north0 + tile_size) - north0) / tile_size) * size));
        const int y1 = std::min(size - 1, (int)ceil((1.0 - (std::max(projection.minimum[1], north0) - north0) / tile_size) * size));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const double fa = (x + 0.5) / size * (n - 1);
                const double fb = (1.0 - (y + 0.5) / size) * (n - 1);
                const int ia = std::min((int)fa, n - 2);
                const int ib = std::min((int)fb, n - 2);
                const size_t k00 = (size_t)ib * n + ia, k10 = k00 + 1, k01 = k00 + n, k11 = k01 + 1;
                if (!(tile.lattice_valid[k00] && tile.lattice_valid[k10] && tile.lattice_valid[k01] && tile.lattice_valid[k11]))
                    continue;
                const double wa = fa - ia, wb = fb - ib;
                const double up = (1.0 - wb) * ((1.0 - wa) * tile.lattice_up[k00] + wa * tile.lattice_up[k10])
                                  + wb * ((1.0 - wa) * tile.lattice_up[k01] + wa * tile.lattice_up[k11]);
                double u, v, depth;
                if (!project_point(projection, east0 + (x + 0.5) / size * tile_size, north0 + (1.0 - (y + 0.5) / size) * tile_size, up, &u, &v, &depth))
                    continue;
                if (u < 0.0 || v < 0.0 || u > projection.width - 1.0 || v > projection.height - 1.0)
                    continue;
                const double du = (u - 0.5 * projection.width) / (0.5 * projection.width);
                const double dv = (v - 0.5 * projection.height) / (0.5 * projection.height);
                const float score = (float)(1.0 - sqrt(du * du + dv * dv) / sqrt(2.0));
                const size_t t = (size_t)y * size + x;
                if (score > best[t]) {
                    best[t] = score;
                    best_u[t] = (float)u;
                    best_v[t] = (float)v;
                    best_depth[t] = (float)depth;
                    owner[t] = (int)p;
                }
            }
    }

    select_timer.reset();

    /* take the pixels, an image at a time */
    std::map<int, std::vector<size_t>> texels;
    for (size_t t = 0; t < ntexels; t++)
        if (owner[t] >= 0)
            texels[owner[t]].push_back(t);
    int npainted = 0;
    for (const auto &entry : texels) {
        const Mat image = cached_image(cache, planes, (size_t)entry.first, calibration);
        if (image.empty() || image.type() != CV_8UC3)
            continue;
        mbp2t_timer pixel_timer(MBP2T_T_PIXELS);
        const mbp2t_plane_struct &plane = planes[(size_t)entry.first];
        double dark_factor = 1.0;   // of --dark-image-multiply, for a dark image
        if (options->dark_multiply && image_mean_y(cache, planes, (size_t)entry.first, calibration, means) < options->dark_multiply_threshold)
            dark_factor = options->dark_multiply_factor;
        const double factor = plane.intensity_factor * dark_factor;
        const struct mbp2t_correction_struct *correction = options->correction;
        for (size_t t : entry.second) {
            const double u = std::min(std::max((double)best_u[t], 0.0), image.cols - 1.0);
            const double v = std::min(std::max((double)best_v[t], 0.0), image.rows - 1.0);
            const int u0 = (int)u, v0 = (int)v;
            const int u1 = std::min(u0 + 1, image.cols - 1), v1 = std::min(v0 + 1, image.rows - 1);
            const double fu = u - u0, fv = v - v0;
            const cv::Vec3b &p00 = image.at<cv::Vec3b>(v0, u0), &p10 = image.at<cv::Vec3b>(v0, u1);
            const cv::Vec3b &p01 = image.at<cv::Vec3b>(v1, u0), &p11 = image.at<cv::Vec3b>(v1, u1);
            cv::Vec3b &out = mosaic->at<cv::Vec3b>((int)(t / size), (int)(t % size));
            double bgr[3];
            for (int c = 0; c < 3; c++)
                bgr[c] = (1.0 - fv) * ((1.0 - fu) * p00[c] + fu * p10[c]) + fv * ((1.0 - fu) * p01[c] + fu * p11[c]);
            if (correction == NULL) {
                for (int c = 0; c < 3; c++)
                    out[c] = (unsigned char)std::min(255.0, floor(factor * bgr[c] + 0.5));
            }
            else {
                /* in Y, Cr and Cb as mbphotomosaic does: the factor of the camera settings, and the ratio of the reference to the table for Y (and
                   for Cr and Cb) at the pixel and the standoff multiply them */
                const unsigned char b8 = (unsigned char)std::min(255.0, floor(dark_factor * bgr[0] + 0.5));   // an image that is multiplied is saturated first
                const unsigned char g8 = (unsigned char)std::min(255.0, floor(dark_factor * bgr[1] + 0.5));
                const unsigned char r8 = (unsigned char)std::min(255.0, floor(dark_factor * bgr[2] + 0.5));
                const double y0 = 0.299 * r8 + 0.587 * g8 + 0.114 * b8;
                const unsigned char Y = cv::saturate_cast<unsigned char>(y0);
                const unsigned char Cr = cv::saturate_cast<unsigned char>((r8 - y0) * 0.713 + 128.0);
                const unsigned char Cb = cv::saturate_cast<unsigned char>((b8 - y0) * 0.564 + 128.0);
                const int camera = plane.camera;
                double y_factor = 1.0, cr_factor = 1.0, cb_factor = 1.0;
                const double table_y = correction_value(*correction, correction->y[camera], u, v, best_depth[t]);
                if (table_y > 0.0 && correction->reference_y > 0.0)
                    y_factor = correction->reference_y / table_y;
                if (correction->color) {
                    const double table_cr = correction_value(*correction, correction->cr[camera], u, v, best_depth[t]);
                    const double table_cb = correction_value(*correction, correction->cb[camera], u, v, best_depth[t]);
                    if (table_cr > 0.0 && correction->reference_cr > 0.0)
                        cr_factor = correction->reference_cr / table_cr;
                    if (table_cb > 0.0 && correction->reference_cb > 0.0)
                        cb_factor = correction->reference_cb / table_cb;
                }
                const unsigned char Y2 = cv::saturate_cast<unsigned char>(plane.intensity_factor * y_factor * Y);
                const unsigned char Cr2 = correction->color ? cv::saturate_cast<unsigned char>(cr_factor * Cr) : Cr;
                const unsigned char Cb2 = correction->color ? cv::saturate_cast<unsigned char>(cb_factor * Cb) : Cb;
                out[0] = cv::saturate_cast<unsigned char>(Y2 + 1.773 * (Cb2 - 128));
                out[1] = cv::saturate_cast<unsigned char>(Y2 - 0.714 * (Cr2 - 128) - 0.344 * (Cb2 - 128));
                out[2] = cv::saturate_cast<unsigned char>(Y2 + 1.403 * (Cr2 - 128));
            }
            npainted++;
        }
    }
    return npainted;
}

/* Write a tile of the surface as a GLB: one primitive with positions, normals and texture coordinates, in the east-up-south frame of the
   GeoOrigin, compressed with Draco (KHR_draco_mesh_compression, as the tiles of mbmesh and mbglb2tiles are) unless draco.enabled is false, or
   as arrays if the compression fails. The positions are quantized over the largest range of the tile to a step of draco.precision meters at most,
   so the vertices on the edge that two tiles share can differ by half a step. The material is the grey that MeshLab gives a mesh with no color, lit,
   or with the encoded image of a texture (JPEG or PNG) its texture, unlit as the image planes are so that the colors of the photographs are not
   changed. Returns false for a failure to write the file. */
static bool write_surface_glb(const char *glb_file, const struct mbp2t_surface_tile_struct &tile, const struct mbp2t_frame_struct &frame,
                              const double origin_lonlath[3], const std::vector<unsigned char> *texture, bool texture_png,
                              const mbdraco::Settings &draco)
{
    size_t nvertices = tile.position.size() / 3;
    size_t nindices = tile.index.size();
    std::vector<unsigned char> bin;
    float minimum[3] = {1e30f, 1e30f, 1e30f}, maximum[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t v = 0; v < nvertices; v++)
        for (int axis = 0; axis < 3; axis++) {
            minimum[axis] = std::min(minimum[axis], tile.position[3 * v + axis]);
            maximum[axis] = std::max(maximum[axis], tile.position[3 * v + axis]);
        }

    /* the mesh as a Draco stream, which is the first buffer view, or as arrays, which are the first four */
    mbdraco::Encoded encoded;
    int position_bits = 0;
    double position_step = 0.0;
    bool compressed = false;
    if (draco.enabled && mbdraco::available()) {
        const double range = std::max(maximum[0] - minimum[0], std::max(maximum[1] - minimum[1], maximum[2] - minimum[2]));
        position_bits = mbdraco::position_bits(range, draco.precision);
        position_step = range / (std::pow(2.0, position_bits) - 1.0);
        const std::vector<std::uint32_t> indices(tile.index.begin(), tile.index.end());
        std::string reason;
        compressed = mbdraco::encode(tile.position, &tile.normal, indices, position_bits, draco.normal_bits, &encoded, &reason, NULL, &tile.texcoord);
        if (!compressed)
            MBP2T_LOG(mbmesh::LogLevel::WARN, "Draco compression of %s failed (%s); written without compression", glb_file, reason.c_str());
    }
    size_t normal_offset = 0, texcoord_offset = 0, index_offset = 0, index_length = 0;
    if (compressed) {
        bin = encoded.data;
        nvertices = encoded.point_count;
        nindices = 3 * encoded.face_count;
    }
    else {
        for (size_t v = 0; v < nvertices; v++)
            for (int axis = 0; axis < 3; axis++)
                put_float(&bin, tile.position[3 * v + axis]);
        normal_offset = bin.size();
        for (size_t i = 0; i < tile.normal.size(); i++)
            put_float(&bin, tile.normal[i]);
        texcoord_offset = bin.size();
        for (size_t i = 0; i < tile.texcoord.size(); i++)
            put_float(&bin, tile.texcoord[i]);
        index_offset = bin.size();
        for (size_t i = 0; i < nindices; i++)
            put_uint16(&bin, tile.index[i]);
        index_length = bin.size() - index_offset;
    }
    const size_t stream_length = bin.size();
    pad_to_four(&bin, 0);
    size_t image_offset = 0, image_length = 0;
    if (texture != NULL) {
        image_offset = bin.size();
        bin.insert(bin.end(), texture->begin(), texture->end());
        image_length = texture->size();
        pad_to_four(&bin, 0);
    }
    const int image_view = compressed ? 1 : 4;

    std::ostringstream json;
    json.precision(10);
    json << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"MB-System mbphoto2tiles\",\"extras\":{\"MB-System\":{"
         << "\"content\":{\"role\":\"surface\",\"description\":\"A tile of the seafloor surface of a topography grid\",\"textured\":"
         << (texture != NULL ? "true" : "false") << ",\"vertices\":" << nvertices
         << ",\"triangles\":" << nindices / 3;
    if (compressed)
        json << ",\"compression\":{\"extension\":\"KHR_draco_mesh_compression\",\"positionBits\":" << position_bits << ",\"positionStep\":"
             << position_step << ",\"normalBits\":" << draco.normal_bits << "}";
    json << "},"
         << "\"vertexConvention\":\"Vertices are meters in the local east-up-south frame at the GeoOrigin (glTF Y up): X east, Y up, Z south.\","
         << "\"verticalReference\":\"A depth is negated and used as a height above the WGS 84 ellipsoid. No geoid correction is applied.\","
         << "\"georeference\":{\"crs\":\"EPSG:4978\",\"center\":[" << frame.center[0] << "," << frame.center[1] << "," << frame.center[2] << "],"
         << "\"geodeticCenter\":{\"crs\":\"EPSG:4979\",\"longitude\":" << origin_lonlath[0] << ",\"latitude\":" << origin_lonlath[1]
         << ",\"height\":" << origin_lonlath[2] << "},\"extent\":{\"west\":" << tile.west << ",\"east\":" << tile.east << ",\"south\":" << tile.south
         << ",\"north\":" << tile.north << "},\"heightReference\":\"ellipsoid\",\"vertexCoordinates\":\"localEastUpSouth\",\"schemaVersion\":1},"
         << "\"schemaVersion\":1}}},";
    if (compressed)
        json << (texture != NULL ? "\"extensionsUsed\":[\"KHR_draco_mesh_compression\",\"KHR_materials_unlit\"],"
                                 : "\"extensionsUsed\":[\"KHR_draco_mesh_compression\"],")
             << "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],";
    else if (texture != NULL)
        json << "\"extensionsUsed\":[\"KHR_materials_unlit\"],";
    json << "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"name\":\"surface\"}],"
         << "\"meshes\":[{\"name\":\"surface\",\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"indices\":3,"
         << "\"material\":0,\"mode\":4";
    if (compressed)
        json << ",\"extensions\":{\"KHR_draco_mesh_compression\":{\"bufferView\":0,\"attributes\":{\"POSITION\":" << encoded.position_id
             << ",\"NORMAL\":" << encoded.normal_id << ",\"TEXCOORD_0\":" << encoded.texcoord_id << "}}}";
    json << "}]}],";
    if (texture != NULL)
        json << "\"materials\":[{\"name\":\"surface\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0},\"metallicFactor\":0.0,"
             << "\"roughnessFactor\":1.0},\"doubleSided\":true,\"extensions\":{\"KHR_materials_unlit\":{}}}],"
             << "\"textures\":[{\"sampler\":0,\"source\":0}],"
             << "\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":33071,\"wrapT\":33071}],"
             << "\"images\":[{\"bufferView\":" << image_view << ",\"mimeType\":\"" << (texture_png ? "image/png" : "image/jpeg") << "\",\"name\":\"surface\"}],";
    else
        json << "\"materials\":[{\"name\":\"surface\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.75,0.75,0.75,1.0],\"metallicFactor\":0.0,"
             << "\"roughnessFactor\":1.0},\"doubleSided\":true}],";
    /* with Draco the accessors have no buffer view: the stream gives the values, and the indices are 32 bit */
    json << "\"accessors\":[{" << (compressed ? "" : "\"bufferView\":0,") << "\"componentType\":5126,\"count\":" << nvertices
         << ",\"type\":\"VEC3\",\"min\":[" << minimum[0] << ","
         << minimum[1] << "," << minimum[2] << "],\"max\":[" << maximum[0] << "," << maximum[1] << "," << maximum[2] << "]},"
         << "{" << (compressed ? "" : "\"bufferView\":1,") << "\"componentType\":5126,\"count\":" << nvertices << ",\"type\":\"VEC3\"},"
         << "{" << (compressed ? "" : "\"bufferView\":2,") << "\"componentType\":5126,\"count\":" << nvertices << ",\"type\":\"VEC2\"},"
         << "{" << (compressed ? "" : "\"bufferView\":3,") << "\"componentType\":" << (compressed ? 5125 : 5123) << ",\"count\":" << nindices
         << ",\"type\":\"SCALAR\"}],";
    if (compressed)
        json << "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" << stream_length << "}";
    else
        json << "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" << 12 * nvertices << ",\"target\":34962},"
             << "{\"buffer\":0,\"byteOffset\":" << normal_offset << ",\"byteLength\":" << 12 * nvertices << ",\"target\":34962},"
             << "{\"buffer\":0,\"byteOffset\":" << texcoord_offset << ",\"byteLength\":" << 8 * nvertices << ",\"target\":34962},"
             << "{\"buffer\":0,\"byteOffset\":" << index_offset << ",\"byteLength\":" << index_length << ",\"target\":34963}";
    if (texture != NULL)
        json << ",{\"buffer\":0,\"byteOffset\":" << image_offset << ",\"byteLength\":" << image_length << "}";
    json << "],\"buffers\":[{\"byteLength\":" << bin.size() << "}]}";
    std::string json_text = json.str();
    while (json_text.size() % 4 != 0)
        json_text += ' ';

    std::vector<unsigned char> glb;
    put_uint32(&glb, 0x46546C67);   // "glTF"
    put_uint32(&glb, 2);
    put_uint32(&glb, (uint32_t)(12 + 8 + json_text.size() + 8 + bin.size()));
    put_uint32(&glb, (uint32_t)json_text.size());
    put_uint32(&glb, 0x4E4F534A);   // "JSON"
    glb.insert(glb.end(), json_text.begin(), json_text.end());
    put_uint32(&glb, (uint32_t)bin.size());
    put_uint32(&glb, 0x004E4942);   // "BIN\0"
    glb.insert(glb.end(), bin.begin(), bin.end());

    FILE *gfp = fopen(glb_file, "wb");
    if (gfp == NULL || fwrite(glb.data(), 1, glb.size(), gfp) != glb.size()) {
        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to write GLB file <%s>", glb_file);
        if (gfp != NULL)
            fclose(gfp);
        return false;
    }
    fclose(gfp);
    return true;
}

/* Run fn(0) to fn(n - 1) on up to nthreads threads, the calling thread included. */
static void parallel_for(size_t n, int nthreads, const std::function<void(size_t)> &fn)
{
    if (nthreads <= 1 || n <= 1) {
        for (size_t i = 0; i < n; i++)
            fn(i);
        return;
    }
    std::atomic<size_t> next(0);
    auto work = [&]() {
        for (;;) {
            const size_t i = next++;
            if (i >= n)
                break;
            fn(i);
        }
    };
    std::vector<std::thread> workers;
    for (size_t t = 1; t < std::min((size_t)nthreads, n); t++)
        workers.emplace_back(work);
    work();
    for (std::thread &worker : workers)
        worker.join();
}

/* Run the tasks, those that there are threads for at the same time. The budget is the number of threads that may be started besides those that are
   running: a task gets a thread of its own if one is free, and the calling thread runs the others one after the other, the first of them included,
   so that the tasks that these start in turn (the children of a tile) share the same threads, which are never more than the budget and the
   calling thread. */
struct mbp2t_thread_budget {
    std::atomic<int> available;
    explicit mbp2t_thread_budget(int n) : available(n) {}
};

static void run_tasks(struct mbp2t_thread_budget *budget, const std::vector<std::function<void()>> &tasks)
{
    std::vector<std::thread> threads;
    std::vector<size_t> own;
    for (size_t t = 0; t < tasks.size(); t++) {
        bool got = false;
        if (t > 0) {
            int free = budget->available.load();
            while (free > 0 && !budget->available.compare_exchange_weak(free, free - 1)) {
            }
            got = free > 0;
        }
        if (got)
            threads.emplace_back([&budget, &tasks, t]() {
                tasks[t]();
                budget->available++;
            });
        else
            own.push_back(t);
    }
    for (size_t t : own)
        tasks[t]();
    for (std::thread &thread : threads)
        thread.join();
}

/* Write the seafloor surface of the topography grid as a 3D Tiles tileset of levels of detail in the directory, in the layout that
   mbglb2tiles writes: tileset.json and tile_I_J.glb in L<level>. A tile is a mesh of nvertices on a side over a square of the lattice anchored at
   the GeoOrigin, tile_size meters across at L0 and twice as wide at each coarser level with the same number of vertices, so the spacing of the
   vertices doubles. L0 has the squares that a plane overlaps and the grid covers; each coarser level has the squares that hold a tile of the
   level below, until one tile holds everything. The geometric error of a level is the spacing of its vertices, and zero for L0. The tiles are
   in the frame of the GeoOrigin with the lift only in the transform of tileset.json. Returns the number of tiles
   written, 0 if there are none, or -1 for a failure. */
static int write_surface_tileset(int verbose, const char *directory, void *topogrid_ptr, int lonflip,
                                 const char *soundings_path, int min_soundings, struct mbp2t_sounding_grid_struct *soundings,
                                 const std::vector<mbp2t_plane_struct> &planes, const double origin_lonlath[3], double lift,
                                 double tile_size, int nvertices, const struct mbp2t_calibration_struct *calibration,
                                 const struct mbp2t_texture_options_struct *texture_options, int nthreads, int texture_size,
                                 bool texture_png, int jpeg_quality, const mbdraco::Settings &draco, const char *command_line, int *nlevels_out,
                                 int *ntextured_out, int *nimages_failed_out)
{
    *ntextured_out = 0;
    *nimages_failed_out = 0;
    mbp2t_frame_struct frame;
    make_frame(origin_lonlath, &frame);
    const double spacing0 = tile_size / (nvertices - 1);

    /* the squares of L0: those that a plane overlaps, by the box of its corners */
    std::set<std::pair<int, int>> squares;
    for (size_t p = 0; p < planes.size(); p++) {
        double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30};
        for (int c = 0; c < 4; c++) {
            double corner[3];
            to_enu(&frame, planes[p].lon[c], planes[p].lat[c], planes[p].depth[c], corner);
            for (int axis = 0; axis < 2; axis++) {
                lo[axis] = std::min(lo[axis], corner[axis]);
                hi[axis] = std::max(hi[axis], corner[axis]);
            }
        }
        const int i0 = (int)floor(lo[0] / tile_size), i1 = (int)floor(hi[0] / tile_size);
        const int j0 = (int)floor(lo[1] / tile_size), j1 = (int)floor(hi[1] / tile_size);
        if ((double)(i1 - i0 + 1) * (double)(j1 - j0 + 1) > 1.0e6 || squares.size() > 1000000) {
            fprintf(stderr, "\nThe planes cover too many tiles of --surface-tile-size=%g: use a larger tile\n", tile_size);
            return -1;
        }
        for (int i = i0; i <= i1; i++)
            for (int j = j0; j <= j1; j++)
                squares.insert(std::make_pair(i, j));
    }

    /* where the heights come from: the soundings, binned onto the vertices of the lattice, or the grid */
    mbp2t_height_source source;
    source.topogrid_ptr = topogrid_ptr;
    source.lonflip = lonflip;
    if (soundings_path != NULL) {
        soundings->init(nvertices, spacing0, min_soundings, squares);
        const auto begin = std::chrono::steady_clock::now();
        LOG_INFO("[soundings]", "reading the soundings of", soundings_path, "onto the lattice of the surface, spacing", spacing0, "m at L0");
        if (read_soundings_of(verbose, soundings_path, lonflip, frame, soundings) < 0)
            return -1;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        LOG_INFO("[soundings]", soundings->nfiles, "files,", soundings->npings, "pings,", soundings->nread, "soundings read in", seconds, "s:",
                 soundings->ninside, "binned,", soundings->nflagged, "flagged,", soundings->nbad, "not finite,", soundings->noutside,
                 "outside the tiles");
        size_t nblocks = soundings->blocks[0].size(), nvalid = 0, nvertices_with = 0;
        std::vector<double> spreads;
        for (const auto &block : soundings->blocks[0])
            for (const auto &v : block.second)
                if (v.count > 0.0) {
                    nvertices_with++;
                    if (v.count >= soundings->min_soundings) {
                        nvalid++;
                        const double mean = v.sum / v.count;
                        spreads.push_back(sqrt(std::max(0.0, v.sum2 / v.count - mean * mean)));
                    }
                }
        std::sort(spreads.begin(), spreads.end());
        LOG_INFO("[soundings]", nblocks, "blocks of L0 held (", (double)nblocks * (nvertices - 1) * (nvertices - 1) * sizeof(mbp2t_vertex_sums) / 1048576.0,
                 "MiB ),", nvertices_with, "vertices with soundings,", nvalid, "with at least", soundings->min_soundings,
                 "(the others are holes), median spread of the heights within a vertex", spreads.empty() ? 0.0 : spreads[spreads.size() / 2], "m");
        source.soundings = soundings;
        if (nvalid == 0) {
            MBP2T_LOG(mbmesh::LogLevel::ERROR, "No vertex of the surface has %d soundings: check --surface-soundings and --surface-min-soundings", min_soundings);
            *nlevels_out = 0;
            return 0;
        }

        /* how the soundings compare with the topography grid, if one was given: logged, not corrected */
        if (topogrid_ptr != NULL) {
            std::vector<double> differences;
            double sum = 0.0;
            for (const auto &block : soundings->blocks[0])
                for (int b = 0; b < soundings->n1; b++)
                    for (int a = 0; a < soundings->n1; a++) {
                        const int vi = block.first.first * soundings->n1 + a, vj = block.first.second * soundings->n1 + b;
                        double up;
                        if (!soundings->vertex(0, vi, vj, &up))
                            continue;
                        double lon, lat, height, enu[3];
                        if (!surface_point(verbose, topogrid_ptr, lonflip, frame, origin_lonlath, vi * spacing0, vj * spacing0, &lon, &lat, &height))
                            continue;
                        to_enu(&frame, lon, lat, -height, enu);
                        differences.push_back(up - enu[2]);
                        sum += up - enu[2];
                    }
            if (differences.empty())
                LOG_INFO("[soundings]", "the topography grid has no data where the soundings are, so they cannot be compared");
            else {
                std::sort(differences.begin(), differences.end());
                const double mean = sum / differences.size();
                double variance = 0.0;
                for (double d : differences)
                    variance += (d - mean) * (d - mean);
                const size_t m = differences.size();
                LOG_INFO("[soundings]", "heights of the soundings minus those of the topography grid at", m, "vertices of L0: mean", mean, "m, median",
                         differences[m / 2], "m, standard deviation", sqrt(variance / m), "m, 5th and 95th percentiles", differences[m / 20], "and",
                         differences[(m * 19) / 20], "m. The surface is not corrected for the difference");
            }
        }
    }

    const int max_levels = 24;
    int top = 0;
    int ntiles = 0;
    double west = 1e30, east = -1e30, south = 1e30, north = -1e30;
    std::vector<std::map<std::pair<int, int>, mbp2t_cell_struct>> levels;
    double extent = 0.0;
    for (int k = 0; k < max_levels; k++) {
        const double spacing = spacing0 * pow(2.0, k);
        std::map<std::pair<int, int>, mbp2t_cell_struct> cells;
        std::set<std::pair<int, int>> wanted;
        if (k == 0)
            wanted = squares;
        else
            for (const auto &entry : levels[k - 1])
                wanted.insert(std::make_pair(floor_div(entry.first.first, 2), floor_div(entry.first.second, 2)));

        char level_directory[MB_PATH_MAXLINE];
        snprintf(level_directory, sizeof(level_directory), "%s/L%d", directory, k);
        if (!cv::utils::fs::createDirectories(level_directory) && !cv::utils::fs::isDirectory(level_directory)) {
            MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to make the tileset directory <%s>", level_directory);
            return -1;
        }
        /* each square is built on its own, on the threads, and what they give is put together in the order of the squares */
        struct square_result {
            mbp2t_cell_struct cell;
            bool built = false;
            bool failed = false;
            double west = 0.0, east = 0.0, south = 0.0, north = 0.0;
        };
        const std::vector<std::pair<int, int>> squares_list(wanted.begin(), wanted.end());
        std::vector<square_result> results(squares_list.size());
        std::atomic<bool> first_pass_failed(false);
        parallel_for(squares_list.size(), nthreads, [&](size_t n_square) {
            square_result &result = results[n_square];
            mbp2t_cell_struct &cell = result.cell;
            cell.i = squares_list[n_square].first;
            cell.j = squares_list[n_square].second;
            cell.geometric_error = (k == 0) ? 0.0 : spacing;
            for (int axis = 0; axis < 3; axis++) {
                cell.minimum[axis] = 1e30;
                cell.maximum[axis] = -1e30;
            }
            mbp2t_surface_tile_struct tile;
            try {
                {
                    mbp2t_timer timer(MBP2T_T_GEOMETRY_PLAN);
                    result.built = build_surface_tile(verbose, source, frame, origin_lonlath, k, cell.i, cell.j, spacing, nvertices, &tile);
                }
                if (result.built) {
                    char uri[MB_PATH_MAXLINE];
                    char path[2 * MB_PATH_MAXLINE];
                    snprintf(uri, sizeof(uri), "L%d/tile_%d_%d.glb", k, cell.i, cell.j);
                    snprintf(path, sizeof(path), "%s/%s", directory, uri);
                    if (texture_size == 0 && !write_surface_glb(path, tile, frame, origin_lonlath, NULL, false, draco)) {
                        first_pass_failed = true;
                        return;
                    }
                    cell.uri = uri;
                    for (int axis = 0; axis < 3; axis++) {
                        cell.minimum[axis] = tile.minimum[axis];
                        cell.maximum[axis] = tile.maximum[axis];
                    }
                    result.west = tile.west;
                    result.east = tile.east;
                    result.south = tile.south;
                    result.north = tile.north;
                }
            }
            catch (const std::exception &) {
                first_pass_failed = true;
            }
        });
        if (first_pass_failed)
            return -1;
        for (square_result &result : results) {
            mbp2t_cell_struct &cell = result.cell;
            if (result.built) {
                ntiles++;
                west = std::min(west, result.west);
                east = std::max(east, result.east);
                south = std::min(south, result.south);
                north = std::max(north, result.north);
            }
            /* the box holds those of the tiles below it */
            if (k > 0)
                for (const auto &child : levels[k - 1])
                    if (floor_div(child.first.first, 2) == cell.i && floor_div(child.first.second, 2) == cell.j)
                        for (int axis = 0; axis < 3; axis++) {
                            cell.minimum[axis] = std::min(cell.minimum[axis], child.second.minimum[axis]);
                            cell.maximum[axis] = std::max(cell.maximum[axis], child.second.maximum[axis]);
                        }
            if (cell.minimum[0] <= cell.maximum[0])
                cells[std::make_pair(cell.i, cell.j)] = cell;
        }
        if (cells.empty()) {
            if (k == 0) {
                *nlevels_out = 0;
                return 0;
            }
            break;
        }
        if (k == 0) {
            double lo_e = 1e30, hi_e = -1e30, lo_n = 1e30, hi_n = -1e30;
            for (const auto &entry : cells) {
                lo_e = std::min(lo_e, entry.second.minimum[0]);
                hi_e = std::max(hi_e, entry.second.maximum[0]);
                lo_n = std::min(lo_n, entry.second.minimum[1]);
                hi_n = std::max(hi_n, entry.second.maximum[1]);
            }
            extent = std::max(hi_e - lo_e, hi_n - lo_n);
        }
        const size_t ncells = cells.size();
        levels.push_back(cells);
        top = k;
        if (ncells == 1 || tile_size * pow(2.0, k) >= 2.0 * extent)
            break;
    }
    if (ntiles == 0) {
        *nlevels_out = 0;
        return 0;
    }

    /* the textures and the files of the tiles, from the top down so that only the textures along one branch are held at a time: a tile of L0 is
       painted from the images and a coarser one is made of the textures of the four tiles under it, each reduced to half the size */
    std::atomic<int> ntextured(0);
    if (texture_size > 0) {
        struct mbp2t_image_cache_struct cache;
        struct mbp2t_thread_budget budget(nthreads - 1);
        std::vector<double> means(planes.size(), -1.0);   // of Y of the images, for the dark ones, found when they are needed
        std::vector<mbp2t_projection_struct> projections(planes.size());
        for (size_t p = 0; p < planes.size(); p++)
            make_projection(verbose, calibration, frame, planes[p], &projections[p]);
        const double spacings_top = spacing0;
        std::function<int(int, int, int, cv::Mat *)> render = [&](int k, int i, int j, cv::Mat *mosaic) -> int {
            *mosaic = cv::Mat(texture_size, texture_size, CV_8UC3, cv::Scalar(MBP2T_TEXTURE_FILL, MBP2T_TEXTURE_FILL, MBP2T_TEXTURE_FILL));
            const mbp2t_cell_struct &cell = levels[k].at(std::make_pair(i, j));
            mbp2t_surface_tile_struct tile;
            bool painted = false;
            if (k == 0) {
                bool built;
                {
                    mbp2t_timer timer(MBP2T_T_GEOMETRY_TILES);
                    built = build_surface_tile(verbose, source, frame, origin_lonlath, 0, i, j, spacings_top, nvertices, &tile);
                }
                if (!built)
                    return 0;
                painted = paint_texture(tile, i, j, tile_size, nvertices, texture_size, planes, projections, calibration, &cache,
                                         texture_options, &means, mosaic) > 0;
            }
            else {
                /* the tiles under it, each on a thread if there is one free; the textures are put together in the order of the tiles, so that the
                   output does not depend on the threads */
                struct child_struct {
                    int dx, dy;
                    cv::Mat mosaic;
                    int result;
                };
                std::vector<child_struct> children;
                for (int dy = 0; dy < 2; dy++)
                    for (int dx = 0; dx < 2; dx++)
                        if (levels[k - 1].count(std::make_pair(2 * i + dx, 2 * j + dy)) != 0)
                            children.push_back({dx, dy, cv::Mat(), 0});
                std::vector<std::function<void()>> tasks;
                for (child_struct &child : children)
                    tasks.push_back([&, k, i, j]() {
                        try {
                            child.result = render(k - 1, 2 * i + child.dx, 2 * j + child.dy, &child.mosaic);
                        }
                        catch (const std::exception &) {
                            child.result = -1;
                        }
                    });
                run_tasks(&budget, tasks);
                for (child_struct &child : children) {
                    if (child.result < 0)
                        return -1;
                    if (child.result == 0)
                        continue;
                    cv::Mat half;
                    {
                        mbp2t_timer timer(MBP2T_T_REDUCE);
                        cv::resize(child.mosaic, half, cv::Size(texture_size / 2, texture_size / 2), 0.0, 0.0, cv::INTER_AREA);
                        half.copyTo((*mosaic)(cv::Rect(child.dx * (texture_size / 2), (1 - child.dy) * (texture_size / 2), texture_size / 2, texture_size / 2)));
                    }
                    child.mosaic.release();
                    painted = true;
                }
            }
            if (!cell.uri.empty()) {
                bool built = true;
                if (k > 0) {
                    mbp2t_timer timer(MBP2T_T_GEOMETRY_TILES);
                    built = build_surface_tile(verbose, source, frame, origin_lonlath, k, i, j, spacings_top * pow(2.0, k), nvertices, &tile);
                }
                if (!built)
                    return painted ? 1 : 0;
                std::vector<unsigned char> encoded;
                if (painted) {
                    std::vector<int> parameters;
                    if (texture_png) {
                        parameters.push_back(IMWRITE_PNG_COMPRESSION);
                        parameters.push_back(3);
                    }
                    else {
                        parameters.push_back(IMWRITE_JPEG_QUALITY);
                        parameters.push_back(jpeg_quality);
                    }
                    mbp2t_timer encode_timer(MBP2T_T_ENCODE);
                    if (!imencode(texture_png ? ".png" : ".jpg", *mosaic, encoded, parameters)) {
                        MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to encode the texture of tile %s", cell.uri.c_str());
                        return -1;
                    }
                    ntextured++;
                }
                char path[2 * MB_PATH_MAXLINE];
                snprintf(path, sizeof(path), "%s/%s", directory, cell.uri.c_str());
                mbp2t_timer write_timer(MBP2T_T_WRITE);
                if (!write_surface_glb(path, tile, frame, origin_lonlath, painted ? &encoded : NULL, texture_png, draco))
                    return -1;
            }
            return painted ? 1 : 0;
        };
        for (const auto &entry : levels[top]) {
            cv::Mat mosaic;
            if (render(top, entry.first.first, entry.first.second, &mosaic) < 0)
                return -1;
        }
        *nimages_failed_out = (int)cache.failed.size();
    }
    *ntextured_out = ntextured.load();

    std::ostringstream role;
    role.precision(12);
    role << "\"surface\":{\"role\":\"surface\",\"description\":\"The seafloor surface of a topography grid or of soundings, in tiles of levels of detail\","
         << "\"source\":\"" << (soundings_path != NULL ? "soundings" : "grid") << "\",\"levels\":" << top + 1 << ",\"tiles\":" << ntiles << ",\"tileSizeMeters\":" << tile_size
         << ",\"verticesPerEdge\":" << nvertices << ",\"textureSizePixels\":" << texture_size << ",\"texturedTiles\":" << ntextured
         << ",\"vertexSpacingMeters\":[";
    for (int k = 0; k <= top; k++)
        role << (k ? "," : "") << spacing0 * pow(2.0, k);
    role << "]}";
    if (!write_tileset_json(directory, frame, origin_lonlath, lift, levels, top, west, south, east, north, role.str(), command_line))
        return -1;
    *nlevels_out = top + 1;
    return ntiles;
}
/*--------------------------------------------------------------------*/
/* A time given as yyyy/mm/dd/hh/mm/ss.ssssss, as for mbimagelist, as epoch seconds. All six fields are needed, and they must be
   a time (mb_get_time takes the years 1930 to 3000). Returns false if they are not. */
static bool parse_time(int verbose, const char *text, double *time_d)
{
    int time_i[7] = {0, 0, 0, 0, 0, 0, 0};
    double seconds = 0.0;
    char extra[2];
    if (sscanf(text, "%d/%d/%d/%d/%d/%lf%1s", &time_i[0], &time_i[1], &time_i[2], &time_i[3], &time_i[4], &seconds, extra) != 6)
        return false;
    if (time_i[0] < 1930 || time_i[0] > 3000 || time_i[1] < 1 || time_i[1] > 12 || time_i[2] < 1 || time_i[2] > 31
        || time_i[3] < 0 || time_i[3] > 23 || time_i[4] < 0 || time_i[4] > 59 || !(seconds >= 0.0 && seconds < 60.0))
        return false;
    time_i[5] = (int)seconds;
    time_i[6] = (int)(1000000 * (seconds - time_i[5]));
    mb_get_time(verbose, time_i, time_d);
    return true;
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
    bool    use_start_time = false;
    bool    use_end_time = false;
    double  start_time_d = 0.0;
    double  end_time_d = 0.0;
    bool    use_max_overlap = false;  // --max-overlap: an image is left out if its plane overlaps those already kept by more than this fraction of its width
    double  max_overlap = 1.0;
    int     stride = 1;               // --stride: every stride-th entry of the imagelist (a stereo pair is one entry), within --start and --end
    mb_path TopographyGridFile;
    bool    topography_specified = false;
    void    *topogrid_ptr = NULL;
    double  fixed_standoff = 3.0;
    double  plane_offset = 0.0;   // --offset: each plane is this far from the seafloor, toward the camera
    mb_path GlbFile;
    bool    glb_specified = false;
    bool    no_glb = false;
    bool    glb_default = false;   // the GLB is the default one, images.glb in the current directory
    double  geoorigin[3] = {0.0, 0.0, 0.0};
    bool    geoorigin_specified = false;
    bool    local_frame = false;
    mb_path SurfaceDirectory;
    // --surface-soundings and --surface-min-soundings are a stopgap: prefer mbgrid (a grid for --topography-grid) or mbmesh, see the comment
    // before mbp2t_vertex_sums
    mb_path SurfaceSoundings;                  // --surface-soundings: a swath file or a datalist of the soundings that make the surface
    bool    surface_soundings_specified = false;
    int     surface_min_soundings = 10;        // the fewest soundings that make a vertex of the surface
    bool    surface_specified = false;   // --surface-tileset: the seafloor surface of the topography grid as a tileset
    double  surface_tile_size = 8.0;     // meters across at the finest level
    int     surface_vertices = 255;      // vertices on a side of a tile: 3.1 cm apart at the finest level with the defaults
    int     surface_texture_size = 2048; // pixels on a side of the texture of a tile, 0 for tiles of the geometry alone
    bool    surface_texture_png = false; // PNG, not JPEG, for the textures of the surface
    mbdraco::Settings draco;     // Draco compression of the tiles of the surface: on, to a millimeter and 10 bits of normal, unless --no-draco etc.
    int     threads = std::max(1, std::min((int)std::thread::hardware_concurrency(), 4));   // --threads: the tiles of the surface that are made at the same time
    bool    correction_camera_settings = false;   // --correction-camera-settings: the images of the texture are made as bright as with the reference gain and exposure
    double  reference_gain = 14.0;               // dB, as mbphotomosaic takes it for a correction file that has none
    double  reference_exposure = 8000.0;         // microseconds
    bool    reference_gain_specified = false;
    mb_path CorrectionFile;                       // --correction-file or the imagelist's: the 3D table of the correction of the images of the texture
    bool    correction_file_specified = false;
    bool    correction_file_cli = false;          // given on the command line, which an imagelist does not replace
    bool    dark_ignore_specified = false;        // --dark-image-ignore=threshold: an image with a mean of Y below it is not used for the texture
    bool    dark_ignore_cli = false;
    double  dark_ignore_threshold = 0.0;
    bool    dark_multiply_specified = false;      // --dark-image-multiply=threshold/factor: an image with a mean of Y below the threshold is multiplied by the factor
    bool    dark_multiply_cli = false;
    double  dark_multiply_threshold = 0.0;
    double  dark_multiply_factor = 1.0;
    bool    reference_exposure_specified = false;
    bool    lift_requested = false;   // --lift, as --geoorigin works: not given, no lift; given without a value, the lift is decided from the lowest
    bool    lift_given = false;       // point of the planes (the surface tileset); given with a value, that many meters. For the tileset only: a GLB is never lifted
    double  lift = 0.0;
    int     texture_size = 1024;
    int     jpeg_quality = 85;
    memset(CorrectionFile, 0, sizeof(mb_path));
    std::vector<mbp2t_plane_struct> planes;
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
        {"start",                           required_argument,    NULL, 0},
        {"end",                             required_argument,    NULL, 0},
        {"stride",                          required_argument,    NULL, 0},
        {"max-overlap",                     required_argument,    NULL, 0},
        {"poses-file",                      required_argument,    NULL, 0},
        {"navigation-file",                 required_argument,    NULL, 0},
        {"tide-file",                       required_argument,    NULL, 0},
        {"camera-calibration-file",         required_argument,    NULL, 0},
        {"calibration-file",                required_argument,    NULL, 0},
        {"topography-grid",                 required_argument,    NULL, 0},
        {"standoff",                        required_argument,    NULL, 0},
        {"offset",                          required_argument,    NULL, 0},
        {"glb",                             required_argument,    NULL, 0},
        {"no-glb",                          no_argument,          NULL, 0},
        {"geoorigin",                       required_argument,    NULL, 0},
        {"local-frame",                     no_argument,          NULL, 0},
        {"surface-tileset",                 required_argument,    NULL, 0},
        {"surface-tile-size",               required_argument,    NULL, 0},
        {"surface-vertices",                required_argument,    NULL, 0},
        {"surface-soundings",               required_argument,    NULL, 0},
        {"surface-min-soundings",           required_argument,    NULL, 0},
        {"surface-texture-size",            required_argument,    NULL, 0},
        {"surface-texture-format",          required_argument,    NULL, 0},
        {"threads",                         required_argument,    NULL, 0},
        {"no-draco",                        no_argument,          NULL, 0},
        {"draco-precision",                 required_argument,    NULL, 0},
        {"draco-normal-bits",               required_argument,    NULL, 0},
        {"correction-camera-settings",      no_argument,          NULL, 0},
        {"reference-gain",                  required_argument,    NULL, 0},
        {"reference-exposure",              required_argument,    NULL, 0},
        {"correction-file",                 required_argument,    NULL, 0},
        {"dark-image-ignore",               required_argument,    NULL, 0},
        {"dark-image-multiply",             required_argument,    NULL, 0},
        {"lift",                            optional_argument,    NULL, 0},
        {"texture-size",                    required_argument,    NULL, 0},
        {"jpeg-quality",                    required_argument,    NULL, 0},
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
    /* the default imagelist is imagelistc.mb-2, the imagelist with the corrections of its images, if there is one in the directory, else imagelist.mb-2 */
    {
        FILE *corrected = fopen("imagelistc.mb-2", "r");
        snprintf(ImageListFile, sizeof(ImageListFile), "%s", corrected != NULL ? "imagelistc.mb-2" : "imagelist.mb-2");
        if (corrected != NULL)
            fclose(corrected);
    }
    memset(PosesFile, 0, sizeof(mb_path));
    memset(StereoCameraCalibrationFile, 0, sizeof(mb_path));
    memset(PlatformFile, 0, sizeof(mb_path));
    memset(NavigationFile, 0, sizeof(mb_path));
    memset(TideFile, 0, sizeof(mb_path));
    memset(TopographyGridFile, 0, sizeof(mb_path));
    memset(GlbFile, 0, sizeof(mb_path));
    memset(SurfaceDirectory, 0, sizeof(mb_path));
    memset(SurfaceSoundings, 0, sizeof(mb_path));

    /* process argument list */
    while ((c = getopt_long(argc, argv, "VHh", options, &option_index)) != -1)
      switch (c)
        {
        /* long options all return c=0 */
        case 0:
            /* an option value given as a separate word that is itself an option means the
               "=" was left out and getopt_long took the next option as the value */
            if (options[option_index].has_arg == required_argument && optarg != NULL
                && optind > 0 && optind <= argc && optarg == argv[optind - 1]
                && strncmp(optarg, "--", 2) == 0) {
                fprintf(stderr,"\n--%s needs a value, but was followed by %s: attach the value with =, as --%s=value\n",
                        options[option_index].name, optarg, options[option_index].name);
                errflg++;
                break;
            }
            if (strcmp("verbose", options[option_index].name) == 0)
                verbose++;
            else if (strcmp("help", options[option_index].name) == 0)
                help = true;
            else if (strcmp("input", options[option_index].name) == 0)
                snprintf(ImageListFile, sizeof(ImageListFile), "%s", optarg);
            else if (strcmp("start", options[option_index].name) == 0) {
                if (parse_time(verbose, optarg, &start_time_d))
                    use_start_time = true;
                else {
                    fprintf(stderr,"\n--start=%s is not a time, yyyy/mm/dd/hh/mm/ss.ssssss\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("end", options[option_index].name) == 0) {
                if (parse_time(verbose, optarg, &end_time_d))
                    use_end_time = true;
                else {
                    fprintf(stderr,"\n--end=%s is not a time, yyyy/mm/dd/hh/mm/ss.ssssss\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("stride", options[option_index].name) == 0) {
                char *end = NULL;
                const long value = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || value < 1 || value > 1000000) {
                    fprintf(stderr,"\n--stride=%s is not a whole number of one or more\n", optarg);
                    errflg++;
                }
                else
                    stride = (int)value;
            }
            else if (strcmp("max-overlap", options[option_index].name) == 0) {
                char *end = NULL;
                const double value = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(value) || value < 0.0 || value > 1.0) {
                    fprintf(stderr,"\n--max-overlap=%s is not a fraction from 0 to 1\n", optarg);
                    errflg++;
                }
                else {
                    use_max_overlap = true;
                    max_overlap = value;
                }
            }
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
            else if (strcmp("topography-grid", options[option_index].name) == 0) {
                snprintf(TopographyGridFile, sizeof(TopographyGridFile), "%s", optarg);
                topography_specified = true;
            }
            else if (strcmp("standoff", options[option_index].name) == 0) {
                if (sscanf(optarg, "%lf", &fixed_standoff) != 1 || !(fixed_standoff > 0.0)) {
                    fprintf(stderr,"\n--standoff=%s is not a distance in meters greater than zero\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("offset", options[option_index].name) == 0) {
                char *end = NULL;
                plane_offset = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(plane_offset) || plane_offset < 0.0) {
                    fprintf(stderr,"\n--offset=%s is not a distance in meters of zero or more\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("glb", options[option_index].name) == 0) {
                snprintf(GlbFile, sizeof(GlbFile), "%s", optarg);
                glb_specified = true;
            }
            else if (strcmp("no-glb", options[option_index].name) == 0)
                no_glb = true;
            else if (strcmp("geoorigin", options[option_index].name) == 0) {
                if (sscanf(optarg, "%lf,%lf,%lf", &geoorigin[0], &geoorigin[1], &geoorigin[2]) == 3
                    && fabs(geoorigin[0]) <= 360.0 && fabs(geoorigin[1]) <= 90.0)
                    geoorigin_specified = true;
                else {
                    fprintf(stderr,"\n--geoorigin=%s is not longitude,latitude,height\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("local-frame", options[option_index].name) == 0)
                local_frame = true;
            else if (strcmp("surface-tileset", options[option_index].name) == 0) {
                snprintf(SurfaceDirectory, sizeof(SurfaceDirectory), "%s", optarg);
                surface_specified = (strlen(SurfaceDirectory) > 0);
                if (!surface_specified) {
                    fprintf(stderr,"\n--surface-tileset needs the name of a directory\n");
                    errflg++;
                }
            }
            else if (strcmp("surface-tile-size", options[option_index].name) == 0) {
                char *end = NULL;
                surface_tile_size = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(surface_tile_size) || !(surface_tile_size > 0.0)) {
                    fprintf(stderr,"\n--surface-tile-size=%s is not a size in meters greater than zero\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("surface-vertices", options[option_index].name) == 0) {
                char *end = NULL;
                const long value = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || value < 2 || value > 255) {
                    fprintf(stderr,"\n--surface-vertices=%s is not a whole number from 2 to 255\n", optarg);
                    errflg++;
                }
                else
                    surface_vertices = (int)value;
            }
            else if (strcmp("surface-soundings", options[option_index].name) == 0) {
                snprintf(SurfaceSoundings, sizeof(SurfaceSoundings), "%s", optarg);
                surface_soundings_specified = (strlen(SurfaceSoundings) > 0);
                if (!surface_soundings_specified) {
                    fprintf(stderr,"\n--surface-soundings needs the name of a swath file or a datalist\n");
                    errflg++;
                }
            }
            else if (strcmp("surface-min-soundings", options[option_index].name) == 0) {
                char *end = NULL;
                const long value = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || value < 1 || value > 1000000) {
                    fprintf(stderr,"\n--surface-min-soundings=%s is not a whole number from 1 to 1000000\n", optarg);
                    errflg++;
                }
                else
                    surface_min_soundings = (int)value;
            }
            else if (strcmp("surface-texture-size", options[option_index].name) == 0) {
                char *end = NULL;
                const long value = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || !(value == 0 || (value >= 16 && value <= 8192 && value % 2 == 0))) {
                    fprintf(stderr,"\n--surface-texture-size=%s is not an even number of pixels from 16 to 8192, or 0 for no texture\n", optarg);
                    errflg++;
                }
                else
                    surface_texture_size = (int)value;
            }
            else if (strcmp("surface-texture-format", options[option_index].name) == 0) {
                if (strcmp(optarg, "jpeg") == 0)
                    surface_texture_png = false;
                else if (strcmp(optarg, "png") == 0)
                    surface_texture_png = true;
                else {
                    fprintf(stderr,"\n--surface-texture-format=%s is not jpeg or png\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("threads", options[option_index].name) == 0) {
                char *end = NULL;
                const long value = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || value < 1 || value > 256) {
                    fprintf(stderr,"\n--threads=%s is not a whole number from 1 to 256\n", optarg);
                    errflg++;
                }
                else
                    threads = (int)value;
            }
            else if (strcmp("no-draco", options[option_index].name) == 0)
                draco.enabled = false;
            else if (strcmp("draco-precision", options[option_index].name) == 0) {
                std::string problem;
                if (!mbdraco::parse_precision(optarg, &draco.precision, &problem)) {
                    fprintf(stderr,"\n--draco-precision: %s\n", problem.c_str());
                    errflg++;
                }
            }
            else if (strcmp("draco-normal-bits", options[option_index].name) == 0) {
                std::string problem;
                if (!mbdraco::parse_normal_bits(optarg, &draco.normal_bits, &problem)) {
                    fprintf(stderr,"\n--draco-normal-bits: %s\n", problem.c_str());
                    errflg++;
                }
            }
            else if (strcmp("correction-camera-settings", options[option_index].name) == 0)
                correction_camera_settings = true;
            else if (strcmp("reference-gain", options[option_index].name) == 0) {
                char *end = NULL;
                reference_gain = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(reference_gain) || !(reference_gain > 0.0)) {
                    fprintf(stderr,"\n--reference-gain=%s is not a gain in dB greater than zero\n", optarg);
                    errflg++;
                }
                reference_gain_specified = true;
            }
            else if (strcmp("reference-exposure", options[option_index].name) == 0) {
                char *end = NULL;
                reference_exposure = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(reference_exposure) || !(reference_exposure > 0.0)) {
                    fprintf(stderr,"\n--reference-exposure=%s is not an exposure time in microseconds greater than zero\n", optarg);
                    errflg++;
                }
                reference_exposure_specified = true;
            }
            else if (strcmp("correction-file", options[option_index].name) == 0) {
                snprintf(CorrectionFile, sizeof(mb_path), "%s", optarg);
                correction_file_specified = true;
                correction_file_cli = true;
            }
            else if (strcmp("dark-image-ignore", options[option_index].name) == 0) {
                char *end = NULL;
                dark_ignore_threshold = strtod(optarg, &end);
                if (end == optarg || *end != '\0' || !isfinite(dark_ignore_threshold) || !(dark_ignore_threshold > 0.0)) {
                    fprintf(stderr,"\n--dark-image-ignore=%s is not a mean of Y greater than zero\n", optarg);
                    errflg++;
                }
                dark_ignore_specified = true;
                dark_ignore_cli = true;
            }
            else if (strcmp("dark-image-multiply", options[option_index].name) == 0) {
                char *end = NULL;
                dark_multiply_threshold = strtod(optarg, &end);
                if (end == optarg || *end != '/' || !isfinite(dark_multiply_threshold) || !(dark_multiply_threshold > 0.0)) {
                    fprintf(stderr,"\n--dark-image-multiply=%s is not threshold/factor, a mean of Y and a factor, both greater than zero\n", optarg);
                    errflg++;
                }
                else {
                    char *end2 = NULL;
                    dark_multiply_factor = strtod(end + 1, &end2);
                    if (end2 == end + 1 || *end2 != '\0' || !isfinite(dark_multiply_factor) || !(dark_multiply_factor > 0.0)) {
                        fprintf(stderr,"\n--dark-image-multiply=%s is not threshold/factor, a mean of Y and a factor, both greater than zero\n", optarg);
                        errflg++;
                    }
                }
                dark_multiply_specified = true;
                dark_multiply_cli = true;
            }
            else if (strcmp("lift", options[option_index].name) == 0) {
                lift_requested = true;
                if (optarg != NULL) {
                    char *end = NULL;
                    lift = strtod(optarg, &end);
                    if (end == optarg || *end != '\0' || !isfinite(lift) || lift < 0.0) {
                        fprintf(stderr,"\n--lift=%s is not a number of meters, zero or more\n", optarg);
                        errflg++;
                    }
                    else
                        lift_given = true;
                }
            }
            else if (strcmp("texture-size", options[option_index].name) == 0) {
                if (sscanf(optarg, "%d", &texture_size) != 1 || texture_size < 1) {
                    fprintf(stderr,"\n--texture-size=%s is not a number of pixels greater than zero\n", optarg);
                    errflg++;
                }
            }
            else if (strcmp("jpeg-quality", options[option_index].name) == 0) {
                if (sscanf(optarg, "%d", &jpeg_quality) != 1 || jpeg_quality < 1 || jpeg_quality > 100) {
                    fprintf(stderr,"\n--jpeg-quality=%s is not a percent from 1 to 100\n", optarg);
                    errflg++;
                }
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
        case 'V':
            verbose++;
            break;
        case 'H':
        case 'h':
            help = true;
            break;
        case '?':
            errflg++;
        }

    /* the log goes to the standard error: the stages at INFO and each image at DEBUG, which --verbose turns on */
    mbmesh::Logger::set_level(verbose > 0 ? mbmesh::LogLevel::DEBUG : mbmesh::LogLevel::INFO);

    /* an argument that is not an option is an error: an option that takes an optional value, like --lift, takes it only if it is
       attached with an equals sign, so that "--lift 900" would leave 900 here to be ignored */
    if (optind < argc) {
        fprintf(stderr,"\nUnexpected argument: %s (a value for an option is attached with an equals sign, for example --lift=900)\n", argv[optind]);
        errflg++;
    }

    if (use_start_time && use_end_time && start_time_d > end_time_d) {
        fprintf(stderr,"\n--start is after --end\n");
        errflg++;
    }

    if (glb_specified && no_glb) {
        fprintf(stderr,"\n--glb and --no-glb together: choose one\n");
        errflg++;
    }

    /* the GLB is written by default, to a file that the survey page of mbmesh finds beneath the survey directory */
    if (!glb_specified && !no_glb) {
        snprintf(GlbFile, sizeof(GlbFile), "images.glb");
        glb_specified = true;
        glb_default = true;
    }

    /* mbmesh leaves the directories called tiles and chunks out of its survey page, as it takes them for the tiles of older output */
    if (surface_specified) {
        std::string name = SurfaceDirectory;
        while (name.size() > 1 && (name.back() == '/' || name.back() == '\\'))
            name.pop_back();
        const size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
            name = name.substr(slash + 1);
        if (name == "tiles" || name == "chunks" || (!name.empty() && name[0] == '.'))
            MBP2T_LOG(mbmesh::LogLevel::WARN, "the survey page of mbmesh does not offer a directory called %s as a tileset; call it for example tileset", name.c_str());
    }

    if (surface_soundings_specified && !surface_specified) {
        fprintf(stderr,"\n--surface-soundings gives the soundings that --surface-tileset makes into a surface; use --surface-tileset too\n");
        errflg++;
    }
    for (int i = 0; i < argc; i++)
        if (strncmp(argv[i], "--surface-min-soundings", 23) == 0 && !surface_soundings_specified) {
            fprintf(stderr,"\n--surface-min-soundings applies to the soundings of --surface-soundings; use it too\n");
            errflg++;
            break;
        }
    if (correction_camera_settings && !surface_specified) {
        fprintf(stderr,"\n--correction-camera-settings corrects the images of the texture that --surface-tileset writes; use it too\n");
        errflg++;
    }
    if ((reference_gain_specified || reference_exposure_specified) && !correction_camera_settings && !correction_file_cli) {
        fprintf(stderr,"\n--reference-gain and --reference-exposure are the settings that --correction-camera-settings or --correction-file corrects to; use one of them too\n");
        errflg++;
    }
    if ((correction_file_cli || dark_ignore_cli || dark_multiply_cli) && !surface_specified) {
        fprintf(stderr,"\n--correction-file, --dark-image-ignore and --dark-image-multiply correct the images of the texture that --surface-tileset writes; use it too\n");
        errflg++;
    }
    if (correction_file_cli && correction_camera_settings) {
        fprintf(stderr,"\n--correction-file and --correction-camera-settings are two ways to correct the images; use one of them\n");
        errflg++;
    }
    if (lift_requested && !surface_specified) {
        fprintf(stderr,"\n--lift lifts the tileset that --surface-tileset writes; use it too\n");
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

    {
        std::string command_line;
        for (int i = 0; i < argc; i++)
            command_line += (i ? " " : "") + std::string(argv[i]);
        LOG_INFO("[command]", command_line);
    }

    if (verbose > 0) {
        fprintf(stderr,"\nProgram <%s>\n", program_name);
        fprintf(stderr,"MB-system Version %s\n", MB_VERSION);
        fprintf(stderr,"Control Parameters:\n");
        fprintf(stderr,"     verbose:                          %d\n", verbose);
        fprintf(stderr,"     ImageListFile:                    %s\n", ImageListFile);
        fprintf(stderr,"     start_time_d:                     %s\n", use_start_time ? "set" : "none");
        fprintf(stderr,"     end_time_d:                       %s\n", use_end_time ? "set" : "none");
        fprintf(stderr,"     stride:                           %d\n", stride);
        fprintf(stderr,"     max_overlap:                      %s\n", use_max_overlap ? "set" : "none");
        fprintf(stderr,"     PosesFile:                        %s\n", poses_file_specified ? PosesFile : "(none: the poses are in the log at DEBUG)");
        fprintf(stderr,"     use_camera_mode:                  %d\n", use_camera_mode);
        fprintf(stderr,"     TopographyGridFile:               %s\n", topography_specified ? TopographyGridFile : "(none)");
        fprintf(stderr,"     fixed_standoff:                   %f\n", fixed_standoff);
        fprintf(stderr,"     plane_offset:                     %f\n", plane_offset);
        fprintf(stderr,"     GlbFile:                          %s%s\n", glb_specified ? GlbFile : "(none)", glb_default ? " (default)" : "");
        fprintf(stderr,"     local_frame:                      %d\n", local_frame);
        fprintf(stderr,"     SurfaceDirectory:                 %s\n", surface_specified ? SurfaceDirectory : "(none)");
        fprintf(stderr,"     surface_tile_size:                %f\n", surface_tile_size);
        fprintf(stderr,"     surface_vertices:                 %d\n", surface_vertices);
        fprintf(stderr,"     SurfaceSoundings:                 %s\n", surface_soundings_specified ? SurfaceSoundings : "(none: the surface is of the topography grid)");
        fprintf(stderr,"     surface_min_soundings:            %d\n", surface_min_soundings);
        fprintf(stderr,"     surface_texture_size:             %d\n", surface_texture_size);
        fprintf(stderr,"     surface_texture_format:           %s\n", surface_texture_png ? "png" : "jpeg");
        fprintf(stderr,"     threads:                          %d\n", threads);
        fprintf(stderr,"     draco:                            %s\n", draco.enabled ? "yes" : "no");
        fprintf(stderr,"     draco_precision:                  %f\n", draco.precision);
        fprintf(stderr,"     draco_normal_bits:                %d\n", draco.normal_bits);
        fprintf(stderr,"     correction_camera_settings:       %s\n", correction_camera_settings ? "yes" : "no");
        fprintf(stderr,"     reference_gain:                   %f\n", reference_gain);
        fprintf(stderr,"     reference_exposure:               %f\n", reference_exposure);
        fprintf(stderr,"     lift:                             %s\n", !lift_requested ? "none"
                                                                 : lift_given ? "given" : "decided from the lowest plane");
        if (lift_given)
            fprintf(stderr,"     lift (meters):                    %f\n", lift);
        fprintf(stderr,"     texture_size:                     %d\n", texture_size);
        fprintf(stderr,"     jpeg_quality:                     %d\n", jpeg_quality);
    }

    /* the poses go to the poses file, if there is one; the log, with a line for each pose at DEBUG, goes to the standard error, and nothing to
       the standard output */
    FILE *pfp = NULL;
    if (poses_file_specified) {
        if ((pfp = fopen(PosesFile, "w")) == NULL) {
            fprintf(stderr,"\nUnable to open poses file <%s> for writing\n", PosesFile);
            fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
            exit(MB_ERROR_OPEN_FAIL);
        }
    }
    if (pfp != NULL) {
        fprintf(pfp, "## Camera poses written by program %s, MB-System Version %s\n", program_name, MB_VERSION);
        fprintf(pfp, "## Imagelist: %s\n", ImageListFile);
        fprintf(pfp, "## The first fifteen columns are those of a navigation file: <yyyy mm dd hh mm ss.ssssss> <epoch seconds> <longitude (deg)> <latitude (deg)> <heading (deg)> <speed (km/hr)> <depth of the camera (m, positive down)> <roll (deg)> <pitch (deg)> <heave (m), zero: the depth has it>\n");
        fprintf(pfp, "## followed by: <camera: 0 left, 1 right> <horizontal field of view (deg)> <vertical field of view (deg)> <range along the optical axis to the image plane (m)> <range source: g grid, f fixed standoff, n none> <the four corners of the image plane: upper left, upper right, lower right, lower left, each as longitude (deg) latitude (deg) depth (m)> <image file>\n");
    }

    /* load the topography grid, if there is one */
    if (topography_specified) {
        status = mb_topogrid_init(verbose, TopographyGridFile, &lonflip, &topogrid_ptr, &error);
        if (error != MB_ERROR_NO_ERROR) {
            mb_error(verbose, error, &message);
            fprintf(stderr,"\nMBIO Error loading topography grid: %s\n%s\n", TopographyGridFile, message);
            fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
            const int exit_code = error;   /* mb_memory_clear() resets error */
            mb_memory_clear(verbose, &error);
            exit(exit_code);
        }
    }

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
    int nskipped_time = 0;
    int nskipped_stride = 0;
    int nentries_in_range = 0;
    int nskipped_overlap = 0;
    /* the centers, in degrees, and the widths, in meters, of the planes that --max-overlap has kept */
    std::vector<double> kept_lon, kept_lat, kept_width;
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
            else if (parameter_value(imageLeftFile, "--topography-grid=", &value)) {
                if (parameter_path(value, imageRightFile, TopographyGridFile))
                    topography_specified = true;
            }
            else if (parameter_value(imageLeftFile, "--standoff=", &value)) {
                double standoff_value;
                if (sscanf(value, "%lf", &standoff_value) == 1 && standoff_value > 0.0)
                    fixed_standoff = standoff_value;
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
            else if (parameter_value(imageLeftFile, "--correction-file=", &value)) {
                if (!correction_file_cli && parameter_path(value, imageRightFile, CorrectionFile))
                    correction_file_specified = true;
            }
            else if (parameter_value(imageLeftFile, "--dark-image-ignore=", &value)) {
                double threshold;
                if (!dark_ignore_cli && sscanf(value, "%lf", &threshold) == 1 && threshold > 0.0) {
                    dark_ignore_threshold = threshold;
                    dark_ignore_specified = true;
                }
            }
            else if (parameter_value(imageLeftFile, "--dark-image-multiply=", &value)) {
                double threshold, factor;
                if (!dark_multiply_cli && sscanf(value, "%lf/%lf", &threshold, &factor) == 2 && threshold > 0.0 && factor > 0.0) {
                    dark_multiply_threshold = threshold;
                    dark_multiply_factor = factor;
                    dark_multiply_specified = true;
                }
            }
            continue;
        }

        /* entries outside the time range of --start and --end are left out; the time of an entry is that of its left image, or of its
           right one if it has no left, as for mbimagelist */
        if ((use_start_time || use_end_time)
            && (imageStatus == MB_IMAGESTATUS_STEREO || imageStatus == MB_IMAGESTATUS_LEFT
                || imageStatus == MB_IMAGESTATUS_RIGHT || imageStatus == MB_IMAGESTATUS_SINGLE)) {
            const bool has_left_image = (imageStatus != MB_IMAGESTATUS_RIGHT);
            const double record_time_d = has_left_image ? left_time_d : right_time_d;
            if ((use_start_time && record_time_d < start_time_d) || (use_end_time && record_time_d > end_time_d)) {
                nskipped_time += (imageStatus == MB_IMAGESTATUS_STEREO) ? 2 : 1;
                LOG_DEBUG("[skip]", "outside --start and --end:", imageLeftFile);
                continue;
            }
        }

        /* every stride-th of the entries that are left, the first of them included; a stereo pair is one entry, so that both of its images stay */
        if (stride > 1
            && (imageStatus == MB_IMAGESTATUS_STEREO || imageStatus == MB_IMAGESTATUS_LEFT
                || imageStatus == MB_IMAGESTATUS_RIGHT || imageStatus == MB_IMAGESTATUS_SINGLE)) {
            const bool keep = (nentries_in_range % stride == 0);
            nentries_in_range++;
            if (!keep) {
                nskipped_stride += (imageStatus == MB_IMAGESTATUS_STEREO) ? 2 : 1;
                LOG_DEBUG("[skip]", "left out by --stride:", imageLeftFile);
                continue;
            }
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
                    LOG_INFO("[input]", "read platform model from", PlatformFile);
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
                fprintf(stderr,"\nNo platform model file was given: neither --platform-file=file on the command line, nor a\n"
                                "#PARAMETER --platform-file=file entry before the first image in the imagelist %s.\n", ImageListFile);
                fprintf(stderr,"\nProgram <%s> Terminated\n", program_name);
                error = MB_ERROR_BAD_PARAMETER;
                const int exit_code = error;   /* mb_memory_clear() resets error */
                mb_memory_clear(verbose, &error);
                exit(exit_code);
            }

            if (calibration_specified) {
                load_calibration(verbose, StereoCameraCalibrationFile, &calibration, &error);
                LOG_INFO("[input]", "read stereo camera calibration model from", StereoCameraCalibrationFile);
                calibration_specified = false;
            }
            if (!calibration.initialized) {
                fprintf(stderr,"\nNo stereo camera calibration file was given: neither --calibration-file=file on the command line, nor a\n"
                                "#PARAMETER --calibration-file=file entry before the first image in the imagelist %s.\n", ImageListFile);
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
                    LOG_INFO("[input]", "read", nnav, "navigation records from", NavigationFile);
                    navigation_initialized = true;
                    navigation_specified = false;
                }
            }
            if (!navigation_initialized) {
                fprintf(stderr,"\nNo navigation file was given: neither --navigation-file=file on the command line, nor a\n"
                                "#PARAMETER --navigation-file=file entry before the first image in the imagelist %s.\n", ImageListFile);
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
                    LOG_INFO("[input]", "read", ntide, "tide records from", TideFile);
                } else {
                    tide_initialized = false;
                }
                tide_specified = false;
            }
        }

        /* the pose of each wanted image */
        bool entry_dropped = false;   /* --max-overlap decides for the entry, a stereo pair, by its first image. With --surface-tileset a plane that it
                                         leaves out is kept, not shown, since the images of the texture of the surface are not thinned by it */
        for (int iimage = 0; iimage < ncameras; iimage++) {
            const double time_d = times[iimage];
            if (entry_dropped && !surface_specified) {
                nskipped_overlap++;
                LOG_DEBUG("[skip]", "left out by --max-overlap:", files[iimage]);
                continue;
            }

            /* the first image gives the size of all of them, which the field of view needs */
            if (calibration.imageSize.width == 0) {
                Mat first = imread(files[iimage], IMREAD_UNCHANGED);
                if (!first.empty())
                    calibration.imageSize = first.size();
            }

            /* navigation and attitude must exist at the image time */
            if (!(nnav > 0 && time_d >= ntime[0] && time_d <= ntime[nnav-1])) {
                nskipped_nonav++;
                LOG_DEBUG("[skip]", "no navigation at the time of", files[iimage]);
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

            /* the image plane: perpendicular to the optical axis, where the axis meets the seafloor or at the
               fixed standoff; its corners are where the rays through the corners of the image meet that plane */
            double range = 0.0;
            char range_source = 'n';
            double corner_lon[4] = {0.0, 0.0, 0.0, 0.0};
            double corner_lat[4] = {0.0, 0.0, 0.0, 0.0};
            double corner_depth[4] = {0.0, 0.0, 0.0, 0.0};
            if (calibration.imageSize.width > 0 && calibration.imageSize.height > 0) {
                double mtodeglon, mtodeglat;
                mb_coor_scale(verbose, camera_navlat, &mtodeglon, &mtodeglat);
                const double w = calibration.imageSize.width;
                const double h = calibration.imageSize.height;
                double ax, ay, az;
                pixel_ray(verbose, &calibration, cameras[iimage], rectified, 0.5 * w, 0.5 * h,
                          camera_roll, camera_pitch, camera_heading, &ax, &ay, &az);

                /* where the optical axis meets the topography grid; the fixed standoff if there is no grid or the
                   axis does not meet it */
                range = fixed_standoff;
                range_source = 'f';
                if (topogrid_ptr != NULL && az > 0.0) {
                    double glon, glat, gtopo, grange;
                    int gerror = MB_ERROR_NO_ERROR;
                    const int gstatus = mb_topogrid_intersect(verbose, topogrid_ptr,
                                camera_navlon, camera_navlat, 0.0, camera_sensordepth,
                                mtodeglon, mtodeglat, ax, ay, az,
                                &glon, &glat, &gtopo, &grange, &gerror);
                    if (gstatus == MB_SUCCESS && gerror == MB_ERROR_NO_ERROR && grange > 0.0) {
                        range = grange;
                        range_source = 'g';
                    }
                }

                /* the plane is drawn plane_offset closer to the camera than the seafloor, against z-fighting with a mesh of
                   it; its corners stay on the same rays, so that the image looks the same from the camera. The range written
                   is that of the seafloor. If the offset reaches the camera there is no plane. */
                const double plane_range = range - plane_offset;
                if (!(plane_range > 0.0))
                    range_source = 'n';

                const double pu[4] = {0.0, w, w, 0.0};
                const double pv[4] = {0.0, 0.0, h, h};
                for (int icorner = 0; icorner < 4; icorner++) {
                    double dx, dy, dz;
                    pixel_ray(verbose, &calibration, cameras[iimage], rectified, pu[icorner], pv[icorner],
                              camera_roll, camera_pitch, camera_heading, &dx, &dy, &dz);
                    const double along = dx * ax + dy * ay + dz * az;
                    const double scale = (along > 0.0 && range_source != 'n') ? plane_range / along : 0.0;
                    corner_lon[icorner] = camera_navlon + scale * dx * mtodeglon;
                    corner_lat[icorner] = camera_navlat + scale * dy * mtodeglat;
                    corner_depth[icorner] = camera_sensordepth + scale * dz;
                }
            }

            /* leave out an image whose plane is too much on top of the planes already kept: the distance from its center to the center of
               each of them is at least (1 - max_overlap) times the mean of the two widths. The second image of a stereo pair is where the
               first is, so the pair is kept or left out together. */
            if (use_max_overlap && iimage == 0 && range_source != 'n') {
                double mtodeglon, mtodeglat;
                mb_coor_scale(verbose, camera_navlat, &mtodeglon, &mtodeglat);
                const double dx = (corner_lon[1] - corner_lon[0]) / mtodeglon;
                const double dy = (corner_lat[1] - corner_lat[0]) / mtodeglat;
                const double dz = corner_depth[1] - corner_depth[0];
                const double width = sqrt(dx * dx + dy * dy + dz * dz);
                const double center_lon = 0.25 * (corner_lon[0] + corner_lon[1] + corner_lon[2] + corner_lon[3]);
                const double center_lat = 0.25 * (corner_lat[0] + corner_lat[1] + corner_lat[2] + corner_lat[3]);
                bool too_close = false;
                for (size_t k = 0; k < kept_lon.size() && !too_close; k++) {
                    const double east = (center_lon - kept_lon[k]) / mtodeglon;
                    const double north = (center_lat - kept_lat[k]) / mtodeglat;
                    too_close = sqrt(east * east + north * north) < (1.0 - max_overlap) * 0.5 * (width + kept_width[k]);
                }
                if (too_close) {
                    entry_dropped = true;
                    if (!surface_specified) {
                        nskipped_overlap++;
                        LOG_DEBUG("[skip]", "left out by --max-overlap:", files[iimage]);
                        continue;
                    }
                }
                else {
                    kept_lon.push_back(center_lon);
                    kept_lat.push_back(center_lat);
                    kept_width.push_back(width);
                }
            }
            const bool hidden = entry_dropped;   // only with --surface-tileset: the plane is for the texture of the surface, not for the GLB or the poses
            if (hidden) {
                nskipped_overlap++;
                LOG_DEBUG("[skip]", "not shown (--max-overlap), used for the surface texture only:", files[iimage]);
            }

            int time_i[7];
            mb_get_date(verbose, time_d, time_i);
            if (!hidden && (pfp != NULL || mbmesh::Logger::should_log(mbmesh::LogLevel::DEBUG))) {
                char row[2048];
                int length = snprintf(row, sizeof(row), "%4.4d %2.2d %2.2d %2.2d %2.2d %2.2d.%6.6d %.6f %.10f %.10f %.3f %.3f %.4f %.3f %.3f %.4f %d %.3f %.3f %.3f %c",
                        time_i[0], time_i[1], time_i[2], time_i[3], time_i[4], time_i[5], time_i[6],
                        time_d, camera_navlon, camera_navlat, camera_heading, speed, camera_sensordepth,
                        camera_roll, camera_pitch, 0.0, cameras[iimage], fovx, fovy, range, range_source);
                for (int icorner = 0; icorner < 4 && length > 0 && length < (int)sizeof(row); icorner++)
                    length += snprintf(row + length, sizeof(row) - length, " %.10f %.10f %.4f", corner_lon[icorner], corner_lat[icorner], corner_depth[icorner]);
                std::string text(row);
                text += std::string(" ") + files[iimage];
                if (pfp != NULL)
                    fprintf(pfp, "%s\n", text.c_str());
                LOG_DEBUG("[pose]", text);
            }
            if (!hidden)
                nposes++;
            if ((glb_specified || surface_specified) && range_source != 'n') {
                mbp2t_plane_struct plane;
                snprintf(plane.imageFile, sizeof(mb_path), "%s", files[iimage]);
                plane.camera = cameras[iimage];
                plane.rectified = rectified;
                plane.camera_lon = camera_navlon;
                plane.camera_lat = camera_navlat;
                plane.camera_depth = camera_sensordepth;
                plane.camera_heading = camera_heading;
                plane.camera_roll = camera_roll;
                plane.camera_pitch = camera_pitch;
                plane.shown = !hidden;
                plane.gain = cameras[iimage] == MBP2T_CAMERA_LEFT ? left_gain : right_gain;
                plane.exposure = cameras[iimage] == MBP2T_CAMERA_LEFT ? left_exposure : right_exposure;
                for (int icorner = 0; icorner < 4; icorner++) {
                    plane.lon[icorner] = corner_lon[icorner];
                    plane.lat[icorner] = corner_lat[icorner];
                    plane.depth[icorner] = corner_depth[icorner];
                }
                planes.push_back(plane);
            }
        }
    }

    status = mb_imagelist_close(verbose, &imagelist_ptr, &error);
    if (pfp != NULL)
        fclose(pfp);

    /* the correction of the images of the texture: the file with its table, if there is one (an imagelist can have it, and the surface tileset
       uses it), and the factor of the camera settings, which is that of --correction-camera-settings with its reference gain and exposure, or with a
       file those of the file (zero in the files that mbgetphotocorrection makes without them, which corrects nothing), as mbphotomosaic has it */
    struct mbp2t_correction_struct correction;
    struct mbp2t_texture_options_struct texture_options;
    if (surface_specified && threads > 1)
        cv::setNumThreads(1);   // the tiles are the threads; OpenCV does not start its own in each of them
    if (surface_specified) {
        if (correction_file_specified && correction_camera_settings) {
            fprintf(stderr,"\nThe imagelist has a correction file, %s, and --correction-camera-settings is given too; use one of them\n", CorrectionFile);
            exit(MB_ERROR_BAD_PARAMETER);
        }
        if (correction_file_specified) {
            std::string message;
            if (!load_correction(CorrectionFile, reference_gain_specified ? reference_gain : 0.0,
                                 reference_exposure_specified ? reference_exposure : 0.0, &correction, &message)) {
                fprintf(stderr,"\n%s\n", message.c_str());
                exit(MB_ERROR_BAD_PARAMETER);
            }
            texture_options.correction = &correction;
            LOG_INFO("[correction]", "image correction table", CorrectionFile, "version", correction.version, ",", correction.nx, "x", correction.ny, "x",
                     correction.nz, "nodes, reference Y", correction.reference_y, ", reference gain", correction.reference_gain, "dB and exposure",
                     correction.reference_exposure, "us");
        }
        if (dark_ignore_specified) {
            texture_options.dark_ignore = true;
            texture_options.dark_ignore_threshold = dark_ignore_threshold;
            LOG_INFO("[correction]", "images with a mean of Y below", dark_ignore_threshold, "are not used for the texture");
        }
        if (dark_multiply_specified) {
            texture_options.dark_multiply = true;
            texture_options.dark_multiply_threshold = dark_multiply_threshold;
            texture_options.dark_multiply_factor = dark_multiply_factor;
            LOG_INFO("[correction]", "images with a mean of Y below", dark_multiply_threshold, "are multiplied by", dark_multiply_factor);
        }
        const bool settings = correction_camera_settings || correction_file_specified;
        const double settings_gain = correction_file_specified ? correction.reference_gain : reference_gain;
        const double settings_exposure = correction_file_specified ? correction.reference_exposure : reference_exposure;
        if (settings && !planes.empty()) {
            double lowest = 0.0, highest = 0.0;
            size_t ncorrected = 0;
            for (size_t ip = 0; ip < planes.size(); ip++) {
                planes[ip].intensity_factor = camera_settings_factor(planes[ip].gain, planes[ip].exposure, settings_gain, settings_exposure);
                if (ip == 0 || planes[ip].intensity_factor < lowest)
                    lowest = planes[ip].intensity_factor;
                if (ip == 0 || planes[ip].intensity_factor > highest)
                    highest = planes[ip].intensity_factor;
                if (planes[ip].intensity_factor != 1.0)
                    ncorrected++;
            }
            LOG_INFO("[correction]", "camera settings, to a gain of", settings_gain, "dB and an exposure of", settings_exposure, "us:", ncorrected, "of",
                     planes.size(), "images are corrected, by factors from", lowest, "to", highest);
        }
    }

    /* the planes of the GLB: those that --max-overlap has not left out. The surface tileset takes all of the planes, for its texture */
    std::vector<mbp2t_plane_struct> shown_planes;
    for (const mbp2t_plane_struct &plane : planes)
        if (plane.shown)
            shown_planes.push_back(plane);

    /* the GeoOrigin of the GLB and the surface tileset: given, or the center of the planes, as mbmesh takes the center of its data */
    double origin[3] = {geoorigin[0], geoorigin[1], geoorigin[2]};
    if (!geoorigin_specified && !shown_planes.empty()) {
        double sum_lon = 0.0, sum_lat = 0.0, sum_height = 0.0;
        for (size_t i = 0; i < shown_planes.size(); i++)
            for (int c = 0; c < 4; c++) {
                sum_lon += shown_planes[i].lon[c];
                sum_lat += shown_planes[i].lat[c];
                sum_height -= shown_planes[i].depth[c];
            }
        origin[0] = sum_lon / (4.0 * shown_planes.size());
        origin[1] = sum_lat / (4.0 * shown_planes.size());
        origin[2] = sum_height / (4.0 * shown_planes.size());
    }

    /* the GLB of the image planes */
    int nplanes_glb = 0;
    int nplanes_failed = 0;
    int glb_result = 0;
    if (glb_specified && !shown_planes.empty()) {
        glb_result = write_glb(verbose, GlbFile, shown_planes, &calibration, origin, local_frame, texture_size, jpeg_quality, &nplanes_failed);
        if (glb_result >= 0) {
            nplanes_glb = glb_result;
            char text[1024];
            snprintf(text, sizeof(text), "GLB with %d image planes written to %s (GeoOrigin %.8f %.8f %.3f%s)", nplanes_glb, GlbFile,
                     origin[0], origin[1], origin[2], local_frame ? ", local frame" : "");
            LOG_INFO("[output]", text);
        }
    }

    /* the tileset of the seafloor surface of the topography grid, in the frame of the image planes, with the same lift */
    int nsurface_tiles = 0;
    int nsurface_levels = 0;
    int nsurface_textured = 0;
    int nsurface_failed = 0;
    int surface_result = 0;
    mbp2t_sounding_grid_struct soundings_grid;
    if (surface_specified && !planes.empty()) {
        if (topogrid_ptr == NULL && !surface_soundings_specified) {
            MBP2T_LOG(mbmesh::LogLevel::ERROR, "--surface-tileset needs a topography grid or soundings: use --topography-grid or --surface-soundings");
            surface_result = -1;
        }
        else {
            std::string command_line;
            for (int i = 0; i < argc; i++)
                command_line += (i ? " " : "") + std::string(argv[i]);
            double lowest_height = 1e30;
            for (size_t i = 0; i < shown_planes.size(); i++)   // the lowest of the shown planes, which sets the lift of the surface tileset
                for (int c = 0; c < 4; c++)
                    lowest_height = std::min(lowest_height, -shown_planes[i].depth[c]);
            const double surface_lift = decide_lift(lift_requested, lift_given, lift, lowest_height);
            if (lowest_height + surface_lift < 0.0)
                MBP2T_LOG(mbmesh::LogLevel::WARN, "the lowest point of the surface is %.1f m below the ellipsoid and the tileset is lifted %.1f m, so X3DOM "
                                "shows none of it. Use --lift=<the lift of the survey's other tilesets> (or --lift to decide it), or the tileset "
                                "will not line up with them", -(lowest_height + surface_lift), surface_lift);
            if (!cv::utils::fs::createDirectories(SurfaceDirectory) && !cv::utils::fs::isDirectory(SurfaceDirectory)) {
                MBP2T_LOG(mbmesh::LogLevel::ERROR, "Unable to make the tileset directory <%s>", SurfaceDirectory);
                surface_result = -1;
            }
            else {
                if (!draco.enabled)
                    LOG_INFO("[draco]", "compression of the tiles of the surface is off (--no-draco): they are written as arrays");
                else if (!mbdraco::available())
                    LOG_INFO("[draco]", "this build does not include Draco: the tiles of the surface are written as arrays");
                else
                    LOG_INFO("[draco]", "the tiles of the surface are compressed with Draco, positions to", draco.precision, "m and normals in",
                             draco.normal_bits, "bits");
                surface_result = write_surface_tileset(verbose, SurfaceDirectory, topogrid_ptr, lonflip,
                                                       surface_soundings_specified ? (const char *)SurfaceSoundings : NULL, surface_min_soundings,
                                                       &soundings_grid, planes, origin, surface_lift,
                                                       surface_tile_size, surface_vertices, &calibration, &texture_options, threads, surface_texture_size,
                                                       surface_texture_png, jpeg_quality, draco, command_line.c_str(), &nsurface_levels,
                                                       &nsurface_textured, &nsurface_failed);
            }
            if (surface_result == 0) {
                if (surface_soundings_specified)
                    MBP2T_LOG(mbmesh::LogLevel::ERROR, "No surface tileset written: the soundings do not cover the image planes");
                else
                    MBP2T_LOG(mbmesh::LogLevel::ERROR, "No surface tileset written: the topography grid does not cover the image planes");
                surface_result = -1;
            }
            if (surface_result >= 0) {
                nsurface_tiles = surface_result;
                char text[1024];
                snprintf(text, sizeof(text), "Surface tileset of %d tiles in %d levels written to %s/tileset.json (GeoOrigin %.8f %.8f %.3f, lift %.3f m)",
                         nsurface_tiles, nsurface_levels, SurfaceDirectory, origin[0], origin[1], origin[2], surface_lift);
                LOG_INFO("[output]", text);
                const char *names[MBP2T_T_COUNT] = {"geometry (first pass)", "geometry (tiles)", "choice of image per texel", "read and undistort",
                                                    "pixels", "reduce", "encode", "write"};
                for (int w = 0; w < MBP2T_T_COUNT; w++)
                    LOG_DEBUG("[timing]", names[w], mbp2t_nanoseconds[w].load() * 1.0e-9, "s");
            }
        }
    }
    if (platform_initialized && platform != NULL)
        status = mb_platform_deall(verbose, (void **)&platform, &error);
    if (topogrid_ptr != NULL)
        status = mb_topogrid_deall(verbose, &topogrid_ptr, &error);

    fprintf(stderr, "\nImages in the imagelist:          %d\n", nimages_listed);
    if (poses_file_specified)
        fprintf(stderr, "Poses written:                    %d\n", nposes);
    else
        fprintf(stderr, "Poses (no --poses-file, none written): %d\n", nposes);
    fprintf(stderr, "Images without navigation:        %d\n", nskipped_nonav);
    if (use_start_time || use_end_time)
        fprintf(stderr, "Images outside --start and --end: %d\n", nskipped_time);
    if (stride > 1)
        fprintf(stderr, "Images left out by --stride=%d:     %d\n", stride, nskipped_stride);
    if (use_max_overlap && surface_specified)
        fprintf(stderr, "Images not shown, --max-overlap=%g (used for the surface): %d\n", max_overlap, nskipped_overlap);
    else if (use_max_overlap)
        fprintf(stderr, "Images left out by --max-overlap=%g: %d\n", max_overlap, nskipped_overlap);
    if (glb_specified)
        fprintf(stderr, "Planes in the GLB:                %d\n", nplanes_glb);
    if (surface_specified)
        fprintf(stderr, "Tiles in the surface tileset:     %d\n", nsurface_tiles);
    if (surface_soundings_specified && soundings_grid.nread > 0)
        fprintf(stderr, "Soundings read, binned, flagged:  %ld, %ld, %ld\n", soundings_grid.nread, soundings_grid.ninside, soundings_grid.nflagged);
    if (surface_specified && surface_texture_size > 0) {
        fprintf(stderr, "Tiles with a texture:             %d\n", nsurface_textured);
        fprintf(stderr, "Surface planes, image not read:   %d\n", nsurface_failed);
    }
    if (glb_specified)
        fprintf(stderr, "Planes left out, image not read:  %d\n", nplanes_failed);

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
    exit((glb_result < 0 || surface_result < 0) ? MB_ERROR_WRITE_FAIL : MB_ERROR_NO_ERROR);
}
