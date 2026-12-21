/*--------------------------------------------------------------------
 *    The MB-system:  mbr_reson7k3_catalog_bounds_test.cc  12/20/2026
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

// Reading of Teledyne s7k files (format 89) whose 7200 FileHeader points at a
// 7300 FileCatalog that is not there: files joined with cat (the offset counts
// from the start of the FileHeader's own file), files cut short before their
// catalog, and broken catalog records. The reader must not read past the
// catalog record, and must then read the records in file order. Valid catalogs
// are still used.
//
// The files hold Position records (1003) at 30, 10 and 20 seconds, in this
// order in the file: read through the catalog they come back in time order,
// read in file order they do not.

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

void PutAt(std::vector<unsigned char> &b, size_t at, uint64_t value, int nbytes) {
  for (int i = 0; i < nbytes; i++)
    b[at + i] = static_cast<unsigned char>((value >> (8 * i)) & 0xff);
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

struct Entry {
  uint64_t offset;
  uint64_t size;
  unsigned int type;
  double seconds;
};

struct File {
  std::vector<unsigned char> bytes;
  std::vector<Entry> entries;  // the records written, for the catalog

  // a record: data record frame (64 bytes), body (record type header, record
  // data and optional data at optional_offset from the start of the record), checksum
  void Add(unsigned int type, double seconds, const std::vector<unsigned char> &body,
           unsigned int optional_offset = 0) {
    const size_t start = bytes.size();
    Put(bytes, 5, 2);           // protocol version
    Put(bytes, 60, 2);          // offset of the record type header from the sync pattern
    Put(bytes, 0x0000ffff, 4);  // sync pattern
    Put(bytes, MBSYS_RESON7K_RECORDHEADER_SIZE + body.size() + MBSYS_RESON7K_RECORDTAIL_SIZE, 4);
    Put(bytes, optional_offset, 4);
    Put(bytes, optional_offset > 0 ? R7KRECID_FileCatalog : 0, 4);  // optional data identifier
    PutTime(bytes, seconds);
    Put(bytes, 1, 2);     // record version
    Put(bytes, type, 4);  // record type
    Put(bytes, 7000, 4);  // device
    Put(bytes, 0, 2);     // reserved
    Put(bytes, 0, 2);     // system enumerator
    Put(bytes, 0, 4);     // reserved
    Put(bytes, 0, 2);     // flags
    Put(bytes, 0, 2);     // reserved
    Put(bytes, 0, 4);     // reserved
    Put(bytes, 0, 4);     // total records in fragmented data record set
    Put(bytes, 0, 4);     // fragment number
    bytes.insert(bytes.end(), body.begin(), body.end());
    Put(bytes, 0, 4);  // checksum (not checked by the reader)
    entries.push_back({start, bytes.size() - start, type, seconds});
  }

  // 7200 FileHeader with ndevices devices, with a catalog pointer (optional
  // data: catalog size and offset) if pointer, set later with SetPointer();
  // returns the file offset of the pointer
  size_t AddFileHeader(int ndevices, bool pointer) {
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
    for (int i = 0; i < ndevices; i++) {
      Put(body, 7000 + i, 4);
      Put(body, 0, 2);
    }
    const unsigned int optional_offset = pointer ? MBSYS_RESON7K_RECORDHEADER_SIZE + body.size() : 0;
    if (pointer) {
      Put(body, 0, 4);
      Put(body, 0, 8);
    }
    const size_t start = bytes.size();
    Add(R7KRECID_FileHeader, 0.0, body, optional_offset);
    return start + optional_offset;
  }

  void SetPointer(size_t pointer_at, uint64_t catalog_size, uint64_t catalog_offset) {
    PutAt(bytes, pointer_at, catalog_size, 4);
    PutAt(bytes, pointer_at + 4, catalog_offset, 8);
  }

  void AddPosition(double seconds) {
    std::vector<unsigned char> body;
    Put(body, 0, 4);       // datum
    PutFloat(body, 0.0f);  // latency
    PutDouble(body, 0.9456);  // latitude (radians)
    PutDouble(body, 0.2108);  // longitude (radians)
    PutDouble(body, 0.0);  // height
    body.resize(body.size() + 5, 0);  // position type, UTM zone, quality, method, satellites
    Add(R7KRECID_Position, seconds, body);
  }

  // 7300 FileCatalog listing every record written so far; returns its offset
  size_t AddCatalog() {
    std::vector<unsigned char> body;
    Put(body, R7KHDRSIZE_FileCatalog, 4);  // size of the record type header
    Put(body, 1, 2);                       // version
    Put(body, entries.size(), 4);          // n
    Put(body, 0, 4);                       // reserved
    for (const Entry &entry : entries) {
      Put(body, entry.size, 4);
      Put(body, entry.offset, 8);
      Put(body, entry.type, 2);
      Put(body, 7000, 2);  // device
      Put(body, 0, 2);     // system enumerator
      PutTime(body, entry.seconds);
      Put(body, 0, 4);  // record count
      body.resize(body.size() + 16, 0);  // reserved
    }
    const size_t start = bytes.size();
    std::vector<Entry> listed = entries;
    Add(R7KRECID_FileCatalog, 40.0, body);
    entries = listed;
    return start;
  }
};

// a file as a recorder writes it: FileHeader pointing at the FileCatalog at
// the end, Position records at 30, 10 and 20 s
struct CatalogFile {
  File file;
  size_t pointer_at = 0;
  size_t catalog_at = 0;
  size_t catalog_size = 0;
};

CatalogFile MakeCatalogFile() {
  CatalogFile c;
  c.pointer_at = c.file.AddFileHeader(0, true);
  c.file.AddPosition(30.0);
  c.file.AddPosition(10.0);
  c.file.AddPosition(20.0);
  c.catalog_at = c.file.AddCatalog();
  c.catalog_size = c.file.bytes.size() - c.catalog_at;
  c.file.SetPointer(c.pointer_at, c.catalog_size, c.catalog_at);
  return c;
}

// offset of the n field of the FileCatalog record at catalog_at
size_t CatalogN(size_t catalog_at) {
  return catalog_at + MBSYS_RESON7K_RECORDHEADER_SIZE + 6;
}

// writes the bytes as an s7k file and reads it with mb_get_all(): -1 for each
// FileHeader returned, the seconds of each Position record
std::vector<int> Read(const std::vector<unsigned char> &b, const std::string &name) {
  std::vector<int> records;
  const std::string path =
      ::testing::TempDir() + "mbr_reson7k3_catalog_bounds_test_" + std::to_string(getpid()) + "_" + name + ".s7k";
  FILE *fp = std::fopen(path.c_str(), "wb");
  EXPECT_NE(fp, nullptr);
  if (fp == nullptr)
    return records;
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
  const int status = mb_read_init(0, file.data(), MBF_RESON7K3, 1, 0, bounds, btime_i, etime_i, 0.0, 1.0e6, &mbio,
                                  &btime_d, &etime_d, &beams_bath, &beams_amp, &pixels_ss, &error);
  EXPECT_EQ(status, MB_SUCCESS);
  if (status != MB_SUCCESS) {
    std::remove(path.c_str());
    return records;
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
  for (int n = 0; n < 100; n++) {  // bounded: a reader that starts over does not hang the test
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
    const struct mbsys_reson7k3_struct *data = static_cast<struct mbsys_reson7k3_struct *>(store);
    if (kind == MB_DATA_HEADER)
      records.push_back(-1);
    else if (kind == MB_DATA_NAV1)
      records.push_back(data->time_i[5]);
  }
  mb_close(0, &mbio, &error);
  std::remove(path.c_str());
  return records;
}

TEST(MbrReson7k3CatalogBoundsTest, JoinedFileWithoutCatalogThenWithCatalog) {
  // a file without catalog pointer (two devices) followed by a file with a
  // catalog: the second FileHeader's offset counts from the start of its own
  // file and here points at that FileHeader, whose bytes were taken for a
  // catalog of about 1.6e9 entries (a crash)
  File first;
  first.AddFileHeader(2, false);
  first.AddPosition(1.0);
  first.AddPosition(2.0);
  first.AddPosition(3.0);
  const CatalogFile second = MakeCatalogFile();
  ASSERT_EQ(first.bytes.size(), second.catalog_at);

  std::vector<unsigned char> joined = first.bytes;
  joined.insert(joined.end(), second.file.bytes.begin(), second.file.bytes.end());
  EXPECT_THAT(Read(joined, "joined"), ::testing::ElementsAre(-1, 1, 2, 3, -1, 30, 10, 20));
}

TEST(MbrReson7k3CatalogBoundsTest, CatalogPastEndOfFile) {
  // a file cut short before its catalog was read as no records at all
  CatalogFile c = MakeCatalogFile();
  c.file.bytes.resize(c.catalog_at);
  EXPECT_THAT(Read(c.file.bytes, "cut"), ::testing::ElementsAre(-1, 30, 10, 20));
}

TEST(MbrReson7k3CatalogBoundsTest, CatalogEntriesPastEndOfRecord) {
  // a catalog whose n says more entries than the record holds
  CatalogFile c = MakeCatalogFile();
  PutAt(c.file.bytes, CatalogN(c.catalog_at), 0x10000000, 4);
  EXPECT_THAT(Read(c.file.bytes, "n"), ::testing::ElementsAre(-1, 30, 10, 20));
}

TEST(MbrReson7k3CatalogBoundsTest, CatalogRecordLongerThanPointerSize) {
  // the FileHeader gives a catalog size one entry short of the record
  CatalogFile c = MakeCatalogFile();
  c.file.SetPointer(c.pointer_at, c.catalog_size - R7KRDTSIZE_FileCatalog, c.catalog_at);
  EXPECT_THAT(Read(c.file.bytes, "short"), ::testing::ElementsAre(-1, 30, 10, 20));
}

TEST(MbrReson7k3CatalogBoundsTest, ValidCatalogsAreUsed) {
  CatalogFile c = MakeCatalogFile();
  EXPECT_THAT(Read(c.file.bytes, "valid"), ::testing::ElementsAre(-1, 10, 20, 30));

  // catalog size given as the size of the entries only, as in Hydrosweep
  // data from R/V Polarstern
  c.file.SetPointer(c.pointer_at, 4 * R7KRDTSIZE_FileCatalog, c.catalog_at);
  EXPECT_THAT(Read(c.file.bytes, "entries_size"), ::testing::ElementsAre(-1, 10, 20, 30));
}

TEST(MbrReson7k3CatalogBoundsTest, LaterFileHeaderPointerIgnored) {
  // a second FileHeader read through the catalog, pointing past the end of the
  // file: the catalog in use stays in use
  File f;
  const size_t pointer_at = f.AddFileHeader(0, true);
  f.AddPosition(30.0);
  const size_t second_pointer_at = f.AddFileHeader(0, true);
  f.AddPosition(10.0);
  f.AddPosition(20.0);
  const size_t catalog_at = f.AddCatalog();
  f.SetPointer(pointer_at, f.bytes.size() - catalog_at, catalog_at);
  f.SetPointer(second_pointer_at, f.bytes.size() - catalog_at, 1000000);
  EXPECT_THAT(Read(f.bytes, "second_header"), ::testing::ElementsAre(-1, -1, 10, 20, 30));
}

}  // namespace
