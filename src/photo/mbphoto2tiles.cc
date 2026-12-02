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
 * axis meets the seafloor (a topography grid) or at a fixed standoff. The
 * tileset is not written yet. With --glb the planes are also written as one GLB,
 * each a quad textured with its image as an embedded JPEG.
 * The imagelist handling, the navigation, tide and calibration reading and the
 * pose calculation follow mbphotomosaic and mbphotogrammetry.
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

using namespace std;
using namespace cv;

char program_name[] = "mbphoto2tiles";
char help_message[] = "mbphoto2tiles writes the pose and image plane of each navigated image of an imagelist, as text that begins in the layout of an MB-System navigation file.";
char usage_message[] = "mbphoto2tiles \n"
                        "\t--verbose\n"
                        "\t--help\n"
                        "\t--input=imagelist\n"
                        "\t--poses-file=file\n"
                        "\t--navigation-file=file\n"
                        "\t--tide-file=file\n"
                        "\t--calibration-file=file\n"
                        "\t--topography-grid=file\n"
                        "\t--standoff=meters\n"
                        "\t--glb=file\n"
                        "\t--geoorigin=longitude,latitude,height\n"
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
            fprintf(stderr, "Unable to read image %s for the GLB\n", plane.imageFile);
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
            fprintf(stderr, "Unable to encode image %s as a JPEG\n", plane.imageFile);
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
        fprintf(stderr, "\nUnable to write GLB file <%s>\n", glb_file);
        if (gfp != NULL)
            fclose(gfp);
        return -1;
    }
    fclose(gfp);
    return (int)n;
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
    mb_path TopographyGridFile;
    bool    topography_specified = false;
    void    *topogrid_ptr = NULL;
    double  fixed_standoff = 3.0;
    mb_path GlbFile;
    bool    glb_specified = false;
    double  geoorigin[3] = {0.0, 0.0, 0.0};
    bool    geoorigin_specified = false;
    bool    local_frame = false;
    bool    lift_requested = false;   // --lift, as --geoorigin works: not given, no lift; given without a value, the lift is decided from the lowest
    bool    lift_given = false;       // point of the planes (the tileset stage); given with a value, that many meters. For the tileset only: a GLB is never lifted
    double  lift = 0.0;
    int     texture_size = 1024;
    int     jpeg_quality = 85;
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
        {"poses-file",                      required_argument,    NULL, 0},
        {"navigation-file",                 required_argument,    NULL, 0},
        {"tide-file",                       required_argument,    NULL, 0},
        {"camera-calibration-file",         required_argument,    NULL, 0},
        {"calibration-file",                required_argument,    NULL, 0},
        {"topography-grid",                 required_argument,    NULL, 0},
        {"standoff",                        required_argument,    NULL, 0},
        {"glb",                             required_argument,    NULL, 0},
        {"geoorigin",                       required_argument,    NULL, 0},
        {"local-frame",                     no_argument,          NULL, 0},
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
    snprintf(ImageListFile, sizeof(ImageListFile), "imagelist.mb-2");
    memset(PosesFile, 0, sizeof(mb_path));
    memset(StereoCameraCalibrationFile, 0, sizeof(mb_path));
    memset(PlatformFile, 0, sizeof(mb_path));
    memset(NavigationFile, 0, sizeof(mb_path));
    memset(TideFile, 0, sizeof(mb_path));
    memset(TopographyGridFile, 0, sizeof(mb_path));
    memset(GlbFile, 0, sizeof(mb_path));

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
            else if (strcmp("glb", options[option_index].name) == 0) {
                snprintf(GlbFile, sizeof(GlbFile), "%s", optarg);
                glb_specified = true;
            }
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
        case '?':
            errflg++;
        }

    /* an argument that is not an option is an error: an option that takes an optional value, like --lift, takes it only if it is
       attached with an equals sign, so that "--lift 900" would leave 900 here to be ignored */
    if (optind < argc) {
        fprintf(stderr,"\nUnexpected argument: %s (a value for an option is attached with an equals sign, for example --lift=900)\n", argv[optind]);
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
        fprintf(stderr,"     TopographyGridFile:               %s\n", topography_specified ? TopographyGridFile : "(none)");
        fprintf(stderr,"     fixed_standoff:                   %f\n", fixed_standoff);
        fprintf(stderr,"     GlbFile:                          %s\n", glb_specified ? GlbFile : "(none)");
        fprintf(stderr,"     local_frame:                      %d\n", local_frame);
        fprintf(stderr,"     lift:                             %s\n", !lift_requested ? "none"
                                                                 : lift_given ? "given" : "decided from the lowest plane");
        if (lift_given)
            fprintf(stderr,"     lift (meters):                    %f\n", lift);
        fprintf(stderr,"     texture_size:                     %d\n", texture_size);
        fprintf(stderr,"     jpeg_quality:                     %d\n", jpeg_quality);
    }

    if (lift_requested)
        fprintf(stderr,"\nNote: --lift lifts a tileset, which is not written yet; the poses and the GLB are not lifted\n");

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
    fprintf(pfp, "## followed by: <camera: 0 left, 1 right> <horizontal field of view (deg)> <vertical field of view (deg)> <range along the optical axis to the image plane (m)> <range source: g grid, f fixed standoff, n none> <the four corners of the image plane: upper left, upper right, lower right, lower left, each as longitude (deg) latitude (deg) depth (m)> <image file>\n");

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

                const double pu[4] = {0.0, w, w, 0.0};
                const double pv[4] = {0.0, 0.0, h, h};
                for (int icorner = 0; icorner < 4; icorner++) {
                    double dx, dy, dz;
                    pixel_ray(verbose, &calibration, cameras[iimage], rectified, pu[icorner], pv[icorner],
                              camera_roll, camera_pitch, camera_heading, &dx, &dy, &dz);
                    const double along = dx * ax + dy * ay + dz * az;
                    const double scale = (along > 0.0) ? range / along : 0.0;
                    corner_lon[icorner] = camera_navlon + scale * dx * mtodeglon;
                    corner_lat[icorner] = camera_navlat + scale * dy * mtodeglat;
                    corner_depth[icorner] = camera_sensordepth + scale * dz;
                }
            }

            int time_i[7];
            mb_get_date(verbose, time_d, time_i);
            fprintf(pfp, "%4.4d %2.2d %2.2d %2.2d %2.2d %2.2d.%6.6d %.6f %.10f %.10f %.3f %.3f %.4f %.3f %.3f %.4f %d %.3f %.3f %.3f %c",
                    time_i[0], time_i[1], time_i[2], time_i[3], time_i[4], time_i[5], time_i[6],
                    time_d, camera_navlon, camera_navlat, camera_heading, speed, camera_sensordepth,
                    camera_roll, camera_pitch, 0.0, cameras[iimage], fovx, fovy, range, range_source);
            for (int icorner = 0; icorner < 4; icorner++)
                fprintf(pfp, " %.10f %.10f %.4f", corner_lon[icorner], corner_lat[icorner], corner_depth[icorner]);
            fprintf(pfp, " %s\n", files[iimage]);
            nposes++;
            if (glb_specified && range_source != 'n') {
                mbp2t_plane_struct plane;
                snprintf(plane.imageFile, sizeof(mb_path), "%s", files[iimage]);
                plane.camera = cameras[iimage];
                plane.rectified = rectified;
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
    if (poses_file_specified)
        fclose(pfp);

    /* the GLB of the image planes */
    int nplanes_glb = 0;
    int nplanes_failed = 0;
    int glb_result = 0;
    if (glb_specified && !planes.empty()) {
        double origin[3] = {geoorigin[0], geoorigin[1], geoorigin[2]};
        if (!geoorigin_specified) {
            /* the center of the planes, as mbmesh takes the center of its data */
            double sum_lon = 0.0, sum_lat = 0.0, sum_height = 0.0;
            for (size_t i = 0; i < planes.size(); i++)
                for (int c = 0; c < 4; c++) {
                    sum_lon += planes[i].lon[c];
                    sum_lat += planes[i].lat[c];
                    sum_height -= planes[i].depth[c];
                }
            origin[0] = sum_lon / (4.0 * planes.size());
            origin[1] = sum_lat / (4.0 * planes.size());
            origin[2] = sum_height / (4.0 * planes.size());
        }
        glb_result = write_glb(verbose, GlbFile, planes, &calibration, origin, local_frame, texture_size, jpeg_quality, &nplanes_failed);
        if (glb_result >= 0) {
            nplanes_glb = glb_result;
            fprintf(stderr, "\nGLB with %d image planes written to %s (GeoOrigin %.8f %.8f %.3f%s)\n", nplanes_glb, GlbFile,
                    origin[0], origin[1], origin[2], local_frame ? ", local frame" : "");
        }
    }
    if (platform_initialized && platform != NULL)
        status = mb_platform_deall(verbose, (void **)&platform, &error);
    if (topogrid_ptr != NULL)
        status = mb_topogrid_deall(verbose, &topogrid_ptr, &error);

    fprintf(stderr, "\nImages in the imagelist:          %d\n", nimages_listed);
    fprintf(stderr, "Poses written:                    %d\n", nposes);
    fprintf(stderr, "Images without navigation:        %d\n", nskipped_nonav);
    if (glb_specified) {
        fprintf(stderr, "Planes in the GLB:                %d\n", nplanes_glb);
        fprintf(stderr, "Planes left out, image not read:  %d\n", nplanes_failed);
    }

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
    exit(glb_result < 0 ? MB_ERROR_WRITE_FAIL : MB_ERROR_NO_ERROR);
}
