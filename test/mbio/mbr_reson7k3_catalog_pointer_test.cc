/*--------------------------------------------------------------------
 *    The MB-system:  mbr_reson7k3_catalog_pointer_test.cc  12/21/2026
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

// Writing of Teledyne s7k files (format 89) that hold more than one 7200
// FileHeader, as files joined with cat do. When a written file is closed, the
// size and file offset of the 7300 FileCatalog at its end go into the optional
// data of the FileHeader at the start of the file. The place of these 12 bytes
// was taken from the last FileHeader written, whose optional data offset counts
// from the start of its own record: with another number of devices the bytes
// went into the device list of the first FileHeader or into the records after
// it, and the first FileHeader kept no pointer to the catalog.
//
// The files are copied as mbcopy copies them (a comment first, then each record
// read with mb_get_all() written with mb_put_all()). The copy must point at its
// catalog, keep the device list of its first FileHeader and every later record
// as written (checksums), and its Position records must come back in time order
// through the catalog.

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
#include "mbio/mbsys_reson7k3.h"

namespace {

void Put(std::vector<unsigned char> &b, uint64_t value, int nbytes) {  // little-endian
  for (int i = 0; i < nbytes; i++)
    b.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xff));
}

uint64_t Get(const std::vector<unsigned char> &b, size_t at, int nbytes) {  // little-endian
  uint64_t value = 0;
  for (int i = 0; i < nbytes; i++)
    value |= static_cast<uint64_t>(b[at + i]) << (8 * i);
  return value;
}

void PutFloat(std::vector<unsigned char> &b, float value) {
  uint32_t u;
  memcpy(&u, &value, sizeof(u));
  Put(b, u, 4);
}

void PutDouble(std::vector<unsigned char> &b, double value) {
  uint64_t u;
  memcpy(&u, &value, sizeof(u));
  Put(b, u, 8);
}

// 7k time of day 290 of 2019, 12:00 plus the seconds
void PutTime(std::vector<unsigned char> &b, double seconds) {
  Put(b, 2019, 2);
  Put(b, 290, 2);
  PutFloat(b, static_cast<float>(seconds));
  Put(b, 12, 1);
  Put(b, 0, 1);
}

// a record: data record frame (64 bytes), body (record type header and record
// data), checksum
void AddRecord(std::vector<unsigned char> &b, unsigned int type, double seconds,
               const std::vector<unsigned char> &body) {
  Put(b, 5, 2);           // protocol version
  Put(b, 60, 2);          // offset of the record type header from the sync pattern
  Put(b, 0x0000ffff, 4);  // sync pattern
  Put(b, MBSYS_RESON7K_RECORDHEADER_SIZE + body.size() + MBSYS_RESON7K_RECORDTAIL_SIZE, 4);
  Put(b, 0, 4);  // optional data offset
  Put(b, 0, 4);  // optional data identifier
  PutTime(b, seconds);
  Put(b, 1, 2);     // record version
  Put(b, type, 4);  // record type
  Put(b, 7000, 4);  // device
  Put(b, 0, 2);     // reserved
  Put(b, 0, 2);     // system enumerator
  Put(b, 0, 4);     // reserved
  Put(b, 0, 2);     // flags
  Put(b, 0, 2);     // reserved
  Put(b, 0, 4);     // reserved
  Put(b, 0, 4);     // total records in fragmented data record set
  Put(b, 0, 4);     // fragment number
  b.insert(b.end(), body.begin(), body.end());
  Put(b, 0, 4);  // checksum (not checked by the reader)
}

// 7200 FileHeader without catalog pointer, as in raw Norbit files, listing
// ndevices devices with identifiers from first_device on
void AddFileHeader(std::vector<unsigned char> &b, unsigned int ndevices, unsigned int first_device) {
  std::vector<unsigned char> body;
  // file identifier: arbitrary bytes, as in the identifier of a real file
  const unsigned char identifier[16] = {0x3c, 0x91, 0xe7, 0x5a, 0x08, 0xd4, 0x46, 0x2b,
                                        0xb1, 0x7f, 0x63, 0xc2, 0x9e, 0x15, 0xa0, 0x4d};
  body.insert(body.end(), identifier, identifier + 16);
  Put(body, 1, 2);  // version
  Put(body, 0, 2);  // reserved
  body.resize(body.size() + 16, 0);  // session identifier
  Put(body, 0, 4);                   // record data size
  Put(body, ndevices, 4);
  body.resize(body.size() + 64 + 16 + 64 + 128, 0);  // recording name and version, user name, notes
  for (unsigned int i = 0; i < ndevices; i++) {
    Put(body, first_device + i, 4);
    Put(body, i + 1, 2);  // system enumerator
  }
  AddRecord(b, R7KRECID_FileHeader, 0.0, body);
}

void AddPosition(std::vector<unsigned char> &b, double seconds) {
  std::vector<unsigned char> body;
  Put(body, 0, 4);          // datum
  PutFloat(body, 0.0f);     // latency
  PutDouble(body, 0.9456);  // latitude (radians)
  PutDouble(body, 0.2108);  // longitude (radians)
  PutDouble(body, 0.0);     // height
  body.resize(body.size() + 5, 0);  // position type, UTM zone, quality, method, satellites
  AddRecord(b, R7KRECID_Position, seconds, body);
}

// two raw files joined with cat, the first with ndevices1 devices (identifiers
// from 7100 on) and Position records at 30 and 40 s, the second with ndevices2
// devices and Position records at 10 and 20 s: file order is not time order
std::vector<unsigned char> Joined(unsigned int ndevices1, unsigned int ndevices2) {
  std::vector<unsigned char> b;
  AddFileHeader(b, ndevices1, 7100);
  AddPosition(b, 30.0);
  AddPosition(b, 40.0);
  AddFileHeader(b, ndevices2, 7200);
  AddPosition(b, 10.0);
  AddPosition(b, 20.0);
  return b;
}

std::string TempPath(const std::string &name) {
  return ::testing::TempDir() + "mbr_reson7k3_catalog_pointer_test_" + std::to_string(getpid()) + "_" + name;
}

// arrays for mb_get_all() and mb_put_all()
struct Arrays {
  char *beamflag = nullptr;
  double *bath = nullptr, *amp = nullptr, *bathacross = nullptr, *bathalong = nullptr;
  double *ss = nullptr, *ssacross = nullptr, *ssalong = nullptr;

  void Register(void *mbio) {
    int error = MB_ERROR_NO_ERROR;
    mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathacross, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bathalong, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssacross, &error);
    mb_register_array(0, mbio, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ssalong, &error);
  }
};

void *OpenRead(const std::string &path) {
  std::vector<char> file(path.begin(), path.end());
  file.push_back('\0');
  void *mbio = nullptr;
  int error = MB_ERROR_NO_ERROR;
  double bounds[4] = {-360.0, 360.0, -90.0, 90.0};
  int btime_i[7] = {1962, 2, 21, 10, 30, 0, 0};
  int etime_i[7] = {2062, 2, 21, 10, 30, 0, 0};
  double btime_d, etime_d;
  int beams_bath, beams_amp, pixels_ss;
  const int status = mb_read_init(0, file.data(), MBF_RESON7K3, 1, 0, bounds, btime_i, etime_i, 0.0, 1.0e6, &mbio,
                                  &btime_d, &etime_d, &beams_bath, &beams_amp, &pixels_ss, &error);
  EXPECT_EQ(status, MB_SUCCESS);
  return status == MB_SUCCESS ? mbio : nullptr;
}

// copies the bytes, as an s7k file, to a format 89 file as mbcopy does, and
// returns the bytes of the copy
std::vector<unsigned char> Copy(const std::vector<unsigned char> &input, const std::string &name) {
  std::vector<unsigned char> output;
  const std::string ipath = TempPath(name + ".s7k");
  const std::string opath = TempPath(name + ".mb89");
  FILE *fp = std::fopen(ipath.c_str(), "wb");
  EXPECT_NE(fp, nullptr);
  if (fp == nullptr)
    return output;
  std::fwrite(input.data(), 1, input.size(), fp);
  std::fclose(fp);

  void *imbio = OpenRead(ipath);
  void *ombio = nullptr;
  int error = MB_ERROR_NO_ERROR;
  if (imbio != nullptr) {
    std::vector<char> ofile(opath.begin(), opath.end());
    ofile.push_back('\0');
    int beams_bath, beams_amp, pixels_ss;
    const int status = mb_write_init(0, ofile.data(), MBF_RESON7K3, &ombio, &beams_bath, &beams_amp, &pixels_ss,
                                     &error);
    EXPECT_EQ(status, MB_SUCCESS);
    if (status != MB_SUCCESS)
      ombio = nullptr;
  }
  if (ombio != nullptr) {
    Arrays a;
    a.Register(imbio);
    char comment[MB_COMMENT_MAXLINE] = "Copied by mbr_reson7k3_catalog_pointer_test";
    mb_put_comment(0, ombio, comment, &error);
    for (int n = 0; n < 100; n++) {  // bounded
      void *store = nullptr;
      int kind, time_i[7], nbath, namp, nss;
      double time_d, lon, lat, speed, heading, distance, altitude, sensordepth;
      error = MB_ERROR_NO_ERROR;
      mb_get_all(0, imbio, &store, &kind, time_i, &time_d, &lon, &lat, &speed, &heading, &distance, &altitude,
                 &sensordepth, &nbath, &namp, &nss, a.beamflag, a.bath, a.amp, a.bathacross, a.bathalong, a.ss,
                 a.ssacross, a.ssalong, comment, &error);
      if (error == MB_ERROR_EOF)
        break;
      if (error == MB_ERROR_NO_ERROR)
        mb_put_all(0, ombio, store, false, kind, time_i, time_d, lon, lat, speed, heading, nbath, namp, nss,
                   a.beamflag, a.bath, a.amp, a.bathacross, a.bathalong, a.ss, a.ssacross, a.ssalong, comment, &error);
    }
    mb_close(0, &ombio, &error);  // writes the FileCatalog and the pointer to it
  }
  if (imbio != nullptr)
    mb_close(0, &imbio, &error);

  fp = std::fopen(opath.c_str(), "rb");
  EXPECT_NE(fp, nullptr);
  if (fp != nullptr) {
    unsigned char buffer[4096];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof(buffer), fp)) > 0)
      output.insert(output.end(), buffer, buffer + n);
    std::fclose(fp);
  }
  std::remove(ipath.c_str());
  std::remove(opath.c_str());
  return output;
}

struct Record {
  size_t offset;
  size_t size;
  int type;
};

// the records of an s7k file in file order; false if they do not follow each
// other to the end of the file
bool Records(const std::vector<unsigned char> &b, std::vector<Record> *records) {
  const size_t minimum = MBSYS_RESON7K_RECORDHEADER_SIZE + MBSYS_RESON7K_RECORDTAIL_SIZE;
  size_t at = 0;
  while (at < b.size()) {
    if (at + minimum > b.size() || Get(b, at + 4, 4) != 0x0000ffff)
      return false;
    const size_t size = Get(b, at + 8, 4);
    if (size < minimum || size > b.size() - at)
      return false;
    records->push_back({at, size, static_cast<int>(Get(b, at + 32, 4))});
    at += size;
  }
  return true;
}

// the checksum of a record is the sum of its bytes before the checksum
bool ChecksumValid(const std::vector<unsigned char> &b, const Record &r) {
  uint32_t sum = 0;
  for (size_t i = r.offset; i < r.offset + r.size - MBSYS_RESON7K_RECORDTAIL_SIZE; i++)
    sum += b[i];
  return sum == Get(b, r.offset + r.size - MBSYS_RESON7K_RECORDTAIL_SIZE, 4);
}

// checks a copy whose first FileHeader lists ndevices1 devices with
// identifiers from 7100 on
void CheckCopy(const std::vector<unsigned char> &copy, unsigned int ndevices1) {
  std::vector<Record> records;
  ASSERT_TRUE(Records(copy, &records));
  ASSERT_GE(records.size(), 2u);

  // the FileHeader at the start of the file, its device list unchanged
  ASSERT_EQ(records.front().type, R7KRECID_FileHeader);
  const size_t devices_at = MBSYS_RESON7K_RECORDHEADER_SIZE + R7KHDRSIZE_FileHeader;
  EXPECT_EQ(Get(copy, MBSYS_RESON7K_RECORDHEADER_SIZE + 40, 4), ndevices1);  // number of devices
  for (unsigned int i = 0; i < ndevices1; i++) {
    EXPECT_EQ(Get(copy, devices_at + R7KRDTSIZE_FileHeader * i, 4), 7100 + i) << "device " << i;
    EXPECT_EQ(Get(copy, devices_at + R7KRDTSIZE_FileHeader * i + 4, 2), i + 1) << "device " << i;
  }

  // its optional data after the device list: size and offset of the
  // FileCatalog, the last record of the file
  const Record &catalog = records.back();
  EXPECT_EQ(catalog.type, R7KRECID_FileCatalog);
  const size_t pointer_at = Get(copy, 12, 4);  // optional data offset
  EXPECT_EQ(pointer_at, devices_at + R7KRDTSIZE_FileHeader * ndevices1);
  EXPECT_EQ(Get(copy, pointer_at, 4), catalog.size);
  EXPECT_EQ(Get(copy, pointer_at + 4, 8), catalog.offset);

  // the later records as written: no bytes changed when the pointer was set
  // (the checksum of the first FileHeader is written before the pointer)
  for (size_t i = 1; i < records.size(); i++)
    EXPECT_TRUE(ChecksumValid(copy, records[i]))
        << "record " << i << " (type " << records[i].type << ") at " << records[i].offset;
}

// the seconds of the Position records read from the bytes as an s7k file
std::vector<int> PositionSeconds(const std::vector<unsigned char> &b, const std::string &name) {
  std::vector<int> seconds;
  const std::string path = TempPath(name + "_read.mb89");
  FILE *fp = std::fopen(path.c_str(), "wb");
  EXPECT_NE(fp, nullptr);
  if (fp == nullptr)
    return seconds;
  std::fwrite(b.data(), 1, b.size(), fp);
  std::fclose(fp);

  void *mbio = OpenRead(path);
  if (mbio != nullptr) {
    Arrays a;
    a.Register(mbio);
    for (int n = 0; n < 100; n++) {  // bounded: a reader that starts over does not hang the test
      void *store = nullptr;
      int kind, time_i[7], nbath, namp, nss;
      double time_d, lon, lat, speed, heading, distance, altitude, sensordepth;
      char comment[MB_COMMENT_MAXLINE];
      int error = MB_ERROR_NO_ERROR;
      mb_get_all(0, mbio, &store, &kind, time_i, &time_d, &lon, &lat, &speed, &heading, &distance, &altitude,
                 &sensordepth, &nbath, &namp, &nss, a.beamflag, a.bath, a.amp, a.bathacross, a.bathalong, a.ss,
                 a.ssacross, a.ssalong, comment, &error);
      if (error == MB_ERROR_EOF)
        break;
      if (kind == MB_DATA_NAV1)
        seconds.push_back(static_cast<struct mbsys_reson7k3_struct *>(store)->time_i[5]);
    }
    int error = MB_ERROR_NO_ERROR;
    mb_close(0, &mbio, &error);
  }
  std::remove(path.c_str());
  return seconds;
}

TEST(MbrReson7k3CatalogPointerTest, SingleFile) {
  std::vector<unsigned char> input;
  AddFileHeader(input, 2, 7100);
  AddPosition(input, 30.0);
  AddPosition(input, 10.0);
  AddPosition(input, 20.0);
  const std::vector<unsigned char> copy = Copy(input, "single");
  CheckCopy(copy, 2);
  EXPECT_THAT(PositionSeconds(copy, "single"), ::testing::ElementsAre(10, 20, 30));
}

TEST(MbrReson7k3CatalogPointerTest, JoinedFiles) {
  // numbers of devices in the two FileHeaders: the same, fewer in the second
  // (the 12 bytes went into the device list of the first FileHeader), and more
  // in the second (into the end of the first FileHeader and the comment
  // record after it), as in joined files of Norbit, Hydrosweep and SeaBat data
  const unsigned int ndevices[][2] = {{2, 2}, {12, 2}, {12, 1}, {1, 2}, {1, 3}, {2, 12}, {1, 12}};
  for (const auto &n : ndevices) {
    const std::string name = std::to_string(n[0]) + "_" + std::to_string(n[1]);
    SCOPED_TRACE("devices " + name);
    const std::vector<unsigned char> copy = Copy(Joined(n[0], n[1]), name);
    CheckCopy(copy, n[0]);
    EXPECT_THAT(PositionSeconds(copy, name), ::testing::ElementsAre(10, 20, 30, 40));
  }
}

}  // namespace
