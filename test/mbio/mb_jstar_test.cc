/*--------------------------------------------------------------------
 *    The MB-system:  mb_jstar_test.cc  11/29/2026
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
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/

// Reading of EdgeTech *.jsf files (format 132) with NMEA messages between the
// sub-bottom pings: every ping once, whatever sentences come between them.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mbio/mb_define.h"
#include "mbio/mb_format.h"
#include "mbio/mb_status.h"
#include "mbio/mbsys_jstar.h"

namespace {

void Put(std::vector<unsigned char> &b, uint64_t value, int nbytes) {  // little-endian
  for (int i = 0; i < nbytes; i++)
    b.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xff));
}

void Message(std::vector<unsigned char> &b, int type, int subsystem, const std::vector<unsigned char> &body) {
  Put(b, 0x1601, 2);
  Put(b, 10, 1);  // protocol version
  Put(b, 0, 1);
  Put(b, static_cast<uint64_t>(type), 2);
  Put(b, 0, 1);
  Put(b, static_cast<uint64_t>(subsystem), 1);
  Put(b, 0, 1);  // channel
  Put(b, 0, 1);
  Put(b, 0, 2);
  Put(b, body.size(), 4);
  b.insert(b.end(), body.begin(), body.end());
}

// a sub-bottom ping (message 80, subsystem 0) of 16 envelope samples
void Ping(std::vector<unsigned char> &b, unsigned int ping) {
  std::vector<unsigned char> h(240, 0);
  auto at = [&h](size_t offset, uint64_t value, int nbytes) {
    for (int i = 0; i < nbytes; i++)
      h[offset + i] = static_cast<unsigned char>((value >> (8 * i)) & 0xff);
  };
  at(8, ping, 4);
  at(80, static_cast<uint32_t>(static_cast<int32_t>(-70.6 * 600000.0)), 4);  // minutes of arc * 10000
  at(84, static_cast<uint32_t>(41.5 * 600000.0), 4);
  at(88, 2, 2);
  at(114, 16, 2);       // samples
  at(116, 46875, 4);    // sample interval (ns)
  at(156, 2025, 2);
  at(158, 200, 2);
  at(160, 14, 2);
  at(162, 5, 2);
  at(164, 7 + ping, 2);
  at(200, (14 * 3600 + 5 * 60 + 7 + ping) * 1000, 4);
  for (int k = 0; k < 16; k++)
    Put(h, 100 + k, 2);
  Message(b, 80, 0, h);
}

void Nmea(std::vector<unsigned char> &b, const std::string &sentence) {
  std::vector<unsigned char> body;
  Put(body, 1752933907, 4);
  Put(body, 0, 4);
  Put(body, 0, 4);  // source and reserved
  body.insert(body.end(), sentence.begin(), sentence.end());
  Message(b, 2002, 100, body);
}

struct Reading {
  std::vector<unsigned int> pings;  // ping numbers of the sub-bottom records returned
  int nrmc = 0, ndbt = 0;
};

// writes the bytes as a *.jsf file and reads it with mb_get_all()
Reading Read(const std::vector<unsigned char> &b, const std::string &name) {
  Reading r;
  const std::string path = ::testing::TempDir() + "mb_jstar_test_" + std::to_string(getpid()) + "_" + name + ".jsf";
  FILE *fp = std::fopen(path.c_str(), "wb");
  EXPECT_NE(fp, nullptr);
  if (fp == nullptr)
    return r;
  std::fwrite(b.data(), 1, b.size(), fp);
  std::fclose(fp);

  std::vector<char> file(path.begin(), path.end());
  file.push_back('\0');
  void *mbio = nullptr;
  int error = MB_ERROR_NO_ERROR;
  double bounds[4] = {-360.0, 360.0, -90.0, 90.0};
  int btime_i[7] = {1962, 2, 21, 10, 30, 0, 0};
  int etime_i[7] = {2062, 2, 21, 10, 30, 0, 0};
  double btime_d, etime_d;
  int beams_bath, beams_amp, pixels_ss;
  const int status = mb_read_init(0, file.data(), MBF_EDGJSTAR, 1, 0, bounds, btime_i, etime_i, 0.0, 1.0e6, &mbio,
                                  &btime_d, &etime_d, &beams_bath, &beams_amp, &pixels_ss, &error);
  EXPECT_EQ(status, MB_SUCCESS);
  if (status != MB_SUCCESS) {
    std::remove(path.c_str());
    return r;
  }
  char *beamflag = nullptr;
  double *bath = nullptr, *amp = nullptr, *bathacross = nullptr, *bathalong = nullptr;
  double *ss = nullptr, *ssacross = nullptr, *ssalong = nullptr;
  mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathacross, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathalong, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssacross, &error);
  mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssalong, &error);
  for (int n = 0; n < 100; n++) {
    void *store = nullptr;
    int kind, time_i[7], nbath, namp, nss;
    double time_d, lon, lat, speed, heading, distance, altitude, sensordepth;
    char comment[MB_COMMENT_MAXLINE];
    error = MB_ERROR_NO_ERROR;
    mb_get_all(0, mbio, &store, &kind, time_i, &time_d, &lon, &lat, &speed, &heading, &distance, &altitude,
               &sensordepth, &nbath, &namp, &nss, beamflag, bath, amp, bathacross, bathalong, ss, ssacross, ssalong,
               comment, &error);
    if (error == MB_ERROR_EOF)
      break;
    if (kind == MB_DATA_SUBBOTTOM_SUBBOTTOM)
      r.pings.push_back(static_cast<struct mbsys_jstar_struct *>(store)->sbp.pingNum);
    r.nrmc += kind == MB_DATA_NMEA_RMC;
    r.ndbt += kind == MB_DATA_NMEA_DBT;
  }
  mb_close(0, &mbio, &error);
  std::remove(path.c_str());
  return r;
}

TEST(MbJstarTest, PingsOnceWithOtherSentencesBetween) {
  // NMEA sentences the reader does not parse (GGA, VTG) after a ping did return that ping again
  std::vector<unsigned char> b;
  Ping(b, 1);
  Nmea(b, "$GPGGA,140508.00,4130.0000,N,07036.0000,W,1,10,0.9,2.0,M,-33.0,M,,*6B");
  Nmea(b, "$GPVTG,92.5,T,,M,6.4,N,11.9,K,A*2C");
  Ping(b, 2);
  Nmea(b, "$GPRMC,140509.00,A,4130.0000,N,07036.0000,W,6.4,92.5,190725,,,A*6A");
  Ping(b, 3);
  Nmea(b, "$SDDBT,1.0,f,0.3,M,0.2,F*00");
  const Reading r = Read(b, "sentences");
  EXPECT_THAT(r.pings, ::testing::ElementsAre(1u, 2u, 3u));
  EXPECT_EQ(r.nrmc, 1);
  EXPECT_EQ(r.ndbt, 1);
}

TEST(MbJstarTest, ShortSentences) {
  // no sentence, a talker without a sentence name, and too few fields: skipped, not read past their end
  std::vector<unsigned char> b;
  Ping(b, 1);
  Nmea(b, "");
  Nmea(b, "$GP");
  Nmea(b, "$GPRMC,140510.00");
  Ping(b, 2);
  const Reading r = Read(b, "short");
  EXPECT_THAT(r.pings, ::testing::ElementsAre(1u, 2u));
  EXPECT_EQ(r.nrmc, 0);
}

}  // namespace
