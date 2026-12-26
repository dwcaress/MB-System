// Puts soundings into a ping of a GSF file (format 121) with mb_insert(), for
// gsf_insert_test.py.
//
// Usage: gsf_insert input_file number_of_beams [empty]
//
// The first survey ping of the file gets the given number of beams, with depths of
// 1000 m and more. With "empty" they go into a new ping without tables instead.
// Nothing is written. The program prints the type of the sonar (MB_TOPOGRAPHY_TYPE_*),
// the status and error of mb_insert(), and before and after it the number of beams of
// the ping and the sum of their depths.
//
// See README.md file for copying and redistribution conditions.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "mb_define.h"
#include "mb_format.h"
#include "mb_status.h"

int main(int argc, char **argv) {
  const bool empty = argc == 4 && strcmp(argv[3], "empty") == 0;
  if (argc != 3 && !empty) {
    fprintf(stderr, "usage: %s input_file number_of_beams [empty]\n", argv[0]);
    return 1;
  }
  const int beams = atoi(argv[2]);

  // open the file
  const int verbose = 0;
  double bounds[4] = {-360.0, 360.0, -90.0, 90.0};
  int btime_i[7] = {1962, 2, 21, 10, 30, 0, 0};
  int etime_i[7] = {2062, 2, 21, 10, 30, 0, 0};
  void *mbio_ptr = nullptr;
  double btime_d, etime_d;
  int beams_bath, beams_amp, pixels_ss;
  int error = MB_ERROR_NO_ERROR;
  if (mb_read_init(verbose, argv[1], MBF_GSFGENMB, 1, 0, bounds, btime_i, etime_i, 0.0, 1.0, &mbio_ptr, &btime_d, &etime_d,
                   &beams_bath, &beams_amp, &pixels_ss, &error) != MB_SUCCESS) {
    fprintf(stderr, "cannot open %s\n", argv[1]);
    return 1;
  }

  // arrays for the values of a ping, large enough for the ping and the given beams
  char *beamflag = nullptr;
  double *bath = nullptr, *bathacrosstrack = nullptr, *bathalongtrack = nullptr, *amp = nullptr;
  double *ss = nullptr, *ssacrosstrack = nullptr, *ssalongtrack = nullptr;
  int status = mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag, &error);
  for (double **array : {&bath, &bathacrosstrack, &bathalongtrack})
    status &= mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)array, &error);
  status &= mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error);
  for (double **array : {&ss, &ssacrosstrack, &ssalongtrack})
    status &= mb_register_array(verbose, mbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)array, &error);
  status &= mb_update_arrays(verbose, mbio_ptr, MAX(beams, beams_bath), MAX(beams, beams_amp), pixels_ss, &error);
  if (status != MB_SUCCESS) {
    fprintf(stderr, "no memory\n");
    return 1;
  }

  // read the first survey ping
  void *store_ptr = nullptr;
  int kind = MB_DATA_NONE;
  int time_i[7];
  double time_d, navlon, navlat, speed, heading, distance, altitude, sensordepth;
  int nbath, namp, nss;
  char comment[MB_COMMENT_MAXLINE] = "";
  while (error <= MB_ERROR_NO_ERROR && kind != MB_DATA_DATA)
    mb_get_all(verbose, mbio_ptr, &store_ptr, &kind, time_i, &time_d, &navlon, &navlat, &speed, &heading, &distance, &altitude,
               &sensordepth, &nbath, &namp, &nss, beamflag, bath, amp, bathacrosstrack, bathalongtrack, ss, ssacrosstrack,
               ssalongtrack, comment, &error);
  if (kind != MB_DATA_DATA) {
    fprintf(stderr, "no survey ping in %s\n", argv[1]);
    return 1;
  }
  int sonartype = MB_TOPOGRAPHY_TYPE_UNKNOWN;
  mb_sonartype(verbose, mbio_ptr, store_ptr, &sonartype, &error);
  printf("type %d\n", sonartype);

  // a new ping without tables
  void *empty_ptr = nullptr;
  if (empty) {
    if (mb_alloc(verbose, mbio_ptr, &empty_ptr, &error) != MB_SUCCESS) {
      fprintf(stderr, "no memory\n");
      return 1;
    }
    store_ptr = empty_ptr;
    nbath = 0;
  }
  double sum = 0.0;
  for (int i = 0; i < nbath; i++)
    sum += bath[i];
  printf("before %d %.3f\n", nbath, sum);

  // put the given beams into the ping
  std::vector<char> newflag(beams, MB_FLAG_NONE);
  std::vector<double> newbath(beams), newacrosstrack(beams), newalongtrack(beams);
  for (int i = 0; i < beams; i++) {
    newbath[i] = 1000.0 + i;
    newacrosstrack[i] = i - beams / 2;
  }
  error = MB_ERROR_NO_ERROR;
  status = mb_insert(verbose, mbio_ptr, store_ptr, MB_DATA_DATA, time_i, time_d, navlon, navlat, speed, heading, beams, 0, 0,
                     newflag.data(), newbath.data(), nullptr, newacrosstrack.data(), newalongtrack.data(), nullptr, nullptr,
                     nullptr, comment, &error);
  printf("insert %d %d\n", status, error);

  error = MB_ERROR_NO_ERROR;
  mb_extract(verbose, mbio_ptr, store_ptr, &kind, time_i, &time_d, &navlon, &navlat, &speed, &heading, &nbath, &namp, &nss,
             beamflag, bath, amp, bathacrosstrack, bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, &error);
  sum = 0.0;
  for (int i = 0; i < nbath; i++)
    sum += bath[i];
  printf("after %d %.3f\n", nbath, sum);

  if (empty)
    mb_deall(verbose, mbio_ptr, &empty_ptr, &error);
  mb_close(verbose, &mbio_ptr, &error);
  return 0;
}
