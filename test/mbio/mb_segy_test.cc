/*--------------------------------------------------------------------
 *    The MB-system:  mb_segy_test.cc  11/29/2026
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

// Reading of SEG-Y files with mb_segy_read_init() and mb_segy_read_trace():
// sample formats, byte order, revision, extended textual headers, and the
// trace positions of mb_segy_get_position(). The files are made here.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mbio/mb_define.h"
#include "mbio/mb_segy.h"
#include "mbio/mb_status.h"

namespace {

// Bytes of a SEG-Y file, written big-endian or little-endian.
class SegyBytes {
 public:
  explicit SegyBytes(bool little) : little_(little) {}
  void Uint(uint64_t value, int nbytes) {
    for (int i = 0; i < nbytes; i++) {
      const int shift = little_ ? 8 * i : 8 * (nbytes - 1 - i);
      bytes_.push_back(static_cast<unsigned char>((value >> shift) & 0xff));
    }
  }
  void Float(float value) {
    uint32_t u;
    std::memcpy(&u, &value, 4);
    Uint(u, 4);
  }
  void Double(double value) {
    uint64_t u;
    std::memcpy(&u, &value, 8);
    Uint(u, 8);
  }
  void Raw(const void *data, size_t n) {
    const unsigned char *p = static_cast<const unsigned char *>(data);
    bytes_.insert(bytes_.end(), p, p + n);
  }
  void PutUint(size_t offset, uint64_t value, int nbytes) {
    for (int i = 0; i < nbytes; i++) {
      const int shift = little_ ? 8 * i : 8 * (nbytes - 1 - i);
      bytes_[offset + i] = static_cast<unsigned char>((value >> shift) & 0xff);
    }
  }
  std::vector<unsigned char> &bytes() { return bytes_; }
  size_t size() const { return bytes_.size(); }

 private:
  bool little_;
  std::vector<unsigned char> bytes_;
};

struct FileOptions {
  bool little = false;
  int format = 5;
  int rev = 0;              // value of file header bytes 3501-3502 (16 bit)
  bool byteorder = false;   // write the rev 2 byte order constant
  int num_ext_headers = 0;  // extended textual headers
  std::string endtext;      // stanza of the last extended header (-1)
  int nsamps = 4;
  int trace_nsamps = -1;    // number of samples in the trace headers (-1: nsamps)
  bool fixed = false;       // the file header's fixed length trace flag
  int additional = 0;       // additional 240 byte trace headers after each trace header (rev 2)
  int sample_rev = -1;      // revision whose meaning of codes 6 and 11 the samples have (-1: rev)
};

struct TraceOptions {
  short coord_scalar = -100;
  short coord_units = 2;
  int src_long = 0;
  int src_lat = 0;
  int grp_long = 0;
  int grp_lat = 0;
  short elev_scalar = -100;
  int src_depth = 390;
};

void PutSample(SegyBytes *b, int format, int rev, double value) {
  const bool rev2 = rev >= 0x0200;
  switch (format) {
    case 2: b->Uint(static_cast<uint32_t>(static_cast<int32_t>(value)), 4); break;
    case 3: b->Uint(static_cast<uint16_t>(static_cast<int16_t>(value)), 2); break;
    case 5: b->Float(static_cast<float>(value)); break;
    case 6:
      if (rev2)
        b->Double(value);
      else
        b->Float(static_cast<float>(value));
      break;
    case 7: b->Uint(static_cast<uint32_t>(static_cast<int32_t>(value)) & 0xffffff, 3); break;
    case 8: b->Uint(static_cast<uint8_t>(static_cast<int8_t>(value)), 1); break;
    case 9: b->Uint(static_cast<uint64_t>(static_cast<int64_t>(value)), 8); break;
    case 10: b->Uint(static_cast<uint32_t>(value), 4); break;
    case 11:
      if (rev2) {
        b->Uint(static_cast<uint16_t>(value), 2);
      } else {  // little-endian float whatever the header byte order
        SegyBytes le(true);
        le.Float(static_cast<float>(value));
        b->Raw(le.bytes().data(), 4);
      }
      break;
    case 12: b->Uint(static_cast<uint64_t>(value), 8); break;
    case 15: b->Uint(static_cast<uint32_t>(value), 3); break;
    case 16: b->Uint(static_cast<uint8_t>(value), 1); break;
    default: FAIL() << "format " << format;
  }
}

// Writes a SEG-Y file with the given samples per trace and returns its name.
std::string WriteFile(const std::string &name, const FileOptions &fo, const std::vector<TraceOptions> &traces,
                      const std::vector<std::vector<double>> &samples,
                      const std::vector<uint32_t> &ibm_words = {}) {
  SegyBytes b(fo.little);
  std::vector<char> text(3200, ' ');
  std::memcpy(text.data(), "C 1 SYNTHETIC SEG-Y FILE", 24);
  b.Raw(text.data(), text.size());

  // file header
  const size_t fh = b.size();
  for (int i = 0; i < 400; i++)
    b.Uint(0, 1);
  b.PutUint(fh + 12, 1, 2);    // channels
  b.PutUint(fh + 16, 62, 2);   // sample interval
  b.PutUint(fh + 20, static_cast<uint64_t>(fo.nsamps), 2);
  b.PutUint(fh + 24, static_cast<uint64_t>(fo.format), 2);
  if (fo.byteorder)
    b.PutUint(fh + 96, 0x01020304, 4);
  for (int i = 0; i < 238; i++)  // bytes 62-299 kept raw by the reader
    b.bytes()[fh + 62 + i] = static_cast<unsigned char>(i == 34 ? 0 : (i % 7) + 1);
  if (fo.byteorder)
    b.PutUint(fh + 96, 0x01020304, 4);
  b.PutUint(fh + 300, static_cast<uint64_t>(fo.rev), 2);
  b.PutUint(fh + 302, fo.fixed ? 1 : 0, 2);
  b.PutUint(fh + 304, static_cast<uint64_t>(static_cast<uint16_t>(fo.num_ext_headers)), 2);
  b.PutUint(fh + 306, static_cast<uint64_t>(fo.additional), 2);
  b.bytes()[fh + 399] = 0x5a;

  // extended textual headers
  const int next = fo.num_ext_headers > 0 ? fo.num_ext_headers : (fo.num_ext_headers < 0 ? 2 : 0);
  for (int n = 0; n < next; n++) {
    std::vector<char> ext(3200, ' ');
    if (fo.num_ext_headers < 0 && n == next - 1)
      std::memcpy(ext.data(), fo.endtext.data(), fo.endtext.size());
    b.Raw(ext.data(), ext.size());
  }

  for (size_t t = 0; t < traces.size(); t++) {
    const TraceOptions &to = traces[t];
    const size_t th = b.size();
    for (int i = 0; i < 240; i++)
      b.Uint(0, 1);
    b.PutUint(th + 0, t + 1, 4);
    b.PutUint(th + 8, 1000 + t, 4);
    b.PutUint(th + 48, static_cast<uint32_t>(to.src_depth), 4);
    b.PutUint(th + 68, static_cast<uint16_t>(to.elev_scalar), 2);
    b.PutUint(th + 70, static_cast<uint16_t>(to.coord_scalar), 2);
    b.PutUint(th + 72, static_cast<uint32_t>(to.src_long), 4);
    b.PutUint(th + 76, static_cast<uint32_t>(to.src_lat), 4);
    b.PutUint(th + 80, static_cast<uint32_t>(to.grp_long), 4);
    b.PutUint(th + 84, static_cast<uint32_t>(to.grp_lat), 4);
    b.PutUint(th + 88, static_cast<uint16_t>(to.coord_units), 2);
    b.PutUint(th + 108, 550, 2);  // delay recording time (ms)
    b.PutUint(th + 114, static_cast<uint64_t>(fo.trace_nsamps >= 0 ? fo.trace_nsamps : fo.nsamps), 2);
    b.PutUint(th + 116, 62, 2);
    b.PutUint(th + 156, 2007, 2);
    b.PutUint(th + 158, 326, 2);
    b.PutUint(th + 160, 5, 2);
    b.PutUint(th + 162, 59, 2);
    b.PutUint(th + 164, 1, 2);
    for (int i = 0; i < 240 * fo.additional; i++)  // additional trace headers, their count left 0
      b.Uint(0, 1);
    if (fo.format == 1) {
      for (int i = 0; i < fo.nsamps; i++)
        b.Uint(ibm_words[i], 4);
    } else {
      for (int i = 0; i < fo.nsamps; i++)
        PutSample(&b, fo.format, fo.sample_rev >= 0 ? fo.sample_rev : fo.rev, samples.empty() ? 0.0 : samples[t][i]);
    }
  }

  // in the temporary directory, removed again by ReadFile()
  const std::string path = ::testing::TempDir() + "mb_segy_test_" + std::to_string(getpid()) + "_" + name;
  FILE *fp = std::fopen(path.c_str(), "wb");
  EXPECT_NE(fp, nullptr);
  if (fp != nullptr) {
    std::fwrite(b.bytes().data(), 1, b.size(), fp);
    std::fclose(fp);
  }
  return path;
}

struct ReadResult {
  int status = MB_FAILURE;
  bool swapped = false;
  int rev_major = -1;
  mb_segyfileheader_struct fileheader{};
  std::vector<mb_segytraceheader_struct> headers;
  std::vector<std::vector<float>> traces;
  int last_error = MB_ERROR_NO_ERROR;
};

// Reads the file made by WriteFile() and removes it.
ReadResult ReadFile(const std::string &path) {
  ReadResult r;
  void *io = nullptr;
  int error = MB_ERROR_NO_ERROR;
  mb_segyasciiheader_struct ascii;
  r.status = mb_segy_read_init(0, const_cast<char *>(path.c_str()), &io, &ascii, &r.fileheader, &error);
  if (r.status != MB_SUCCESS) {
    r.last_error = error;
    if (io != nullptr)
      mb_segy_close(0, &io, &error);
    std::remove(path.c_str());
    return r;
  }
  r.swapped = static_cast<mb_segyio_struct *>(io)->swapped;
  r.rev_major = static_cast<mb_segyio_struct *>(io)->rev_major;
  while (true) {
    mb_segytraceheader_struct th;
    float *trace = nullptr;
    error = MB_ERROR_NO_ERROR;
    if (mb_segy_read_trace(0, io, &th, &trace, &error) != MB_SUCCESS) {
      r.last_error = error;
      break;
    }
    r.headers.push_back(th);
    r.traces.emplace_back(trace, trace + th.nsamps);
  }
  mb_segy_close(0, &io, &error);
  std::remove(path.c_str());
  return r;
}

TEST(MbSegyTest, IbmFloatSamples) {
  // 1.0, -118.625, 0.15625, 0 and the largest IBM fraction at exponent 0
  const std::vector<uint32_t> words = {0x41100000, 0xC276A000, 0x40280000, 0x00000000, 0x40FFFFFF};
  const std::vector<double> expected = {1.0, -118.625, 0.15625, 0.0, 1.0 - std::ldexp(1.0, -24)};
  for (bool little : {false, true}) {
    FileOptions fo;
    fo.little = little;
    fo.format = 1;
    fo.nsamps = 5;
    const std::string path = WriteFile(little ? "ibm_le.sgy" : "ibm_be.sgy", fo, {TraceOptions()}, {}, words);
    const ReadResult r = ReadFile(path);
    ASSERT_EQ(r.status, MB_SUCCESS);
    EXPECT_EQ(r.swapped, little);
    ASSERT_EQ(r.traces.size(), 1u);
    ASSERT_EQ(r.traces[0].size(), 5u);
    for (int i = 0; i < 5; i++)
      EXPECT_FLOAT_EQ(r.traces[0][i], static_cast<float>(expected[i])) << "sample " << i << " little " << little;
    EXPECT_EQ(r.last_error, MB_ERROR_EOF);
  }
}

TEST(MbSegyTest, AllSampleFormatsBothByteOrders) {
  struct Case {
    int format;
    int rev;
    std::vector<double> values;
  };
  const std::vector<Case> cases = {
      {2, 0, {-70000.0, 0.0, 1.0, 2147483647.0}},
      {3, 0, {-32768.0, -1.0, 0.0, 32767.0}},
      {5, 0, {-1.5, 0.0, 3.25e-3, 1.0e6}},
      {6, 0, {-1.5, 0.0, 3.25e-3, 1.0e6}},            // older files: 4 byte float
      {6, 0x0200, {-1.5, 0.0, 3.25e-3, 1.0e6}},       // rev 2: 8 byte double
      {7, 0x0200, {-8388608.0, -2.0, 0.0, 8388607.0}},
      {8, 0, {-128.0, -1.0, 0.0, 127.0}},
      {9, 0x0200, {-5.0e12, -1.0, 0.0, 5.0e12}},
      {10, 0x0200, {0.0, 1.0, 3.0e9, 4294967295.0}},
      {11, 0, {-1.5, 0.0, 3.25e-3, 1.0e6}},           // older files: little-endian float
      {11, 0x0200, {0.0, 1.0, 40000.0, 65535.0}},     // rev 2: 16 bit unsigned
      {12, 0x0200, {0.0, 1.0, 1.0e15, 2.0e15}},
      {15, 0x0200, {0.0, 1.0, 9000000.0, 16777215.0}},
      {16, 0x0200, {0.0, 1.0, 128.0, 255.0}},
  };
  for (const Case &c : cases) {
    for (bool little : {false, true}) {
      FileOptions fo;
      fo.little = little;
      fo.format = c.format;
      fo.rev = c.rev;
      fo.nsamps = 4;
      const std::string name =
          "fmt" + std::to_string(c.format) + "_" + std::to_string(c.rev) + (little ? "_le" : "_be") + ".sgy";
      const std::string path = WriteFile(name, fo, {TraceOptions(), TraceOptions()}, {c.values, c.values});
      const ReadResult r = ReadFile(path);
      ASSERT_EQ(r.status, MB_SUCCESS) << name;
      EXPECT_EQ(r.swapped, little) << name;
      EXPECT_EQ(r.rev_major, c.rev >= 0x0200 ? 2 : 0) << name;
      ASSERT_EQ(r.traces.size(), 2u) << name;
      for (size_t t = 0; t < 2; t++) {
        ASSERT_EQ(r.headers[t].nsamps, 4) << name;
        EXPECT_EQ(r.headers[t].seq_num, static_cast<int>(t + 1)) << name;
        EXPECT_EQ(r.headers[t].delay_mils, 550) << name;
        EXPECT_EQ(r.headers[t].year, 2007) << name;
        for (int i = 0; i < 4; i++)
          EXPECT_FLOAT_EQ(r.traces[t][i], static_cast<float>(c.values[i])) << name << " sample " << i;
      }
    }
  }
}

TEST(MbSegyTest, ByteOrderConstantWins) {
  // a little-endian file whose format code would also be valid big-endian
  // cannot exist (codes are 1-16), so check the constant on its own: a
  // big-endian file with the constant and a little-endian one with it
  for (bool little : {false, true}) {
    FileOptions fo;
    fo.little = little;
    fo.format = 5;
    fo.rev = 0x0200;
    fo.byteorder = true;
    const std::vector<double> v = {1.0, 2.0, 3.0, 4.0};
    const ReadResult r = ReadFile(WriteFile(little ? "bo_le.sgy" : "bo_be.sgy", fo, {TraceOptions()}, {v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    EXPECT_EQ(r.swapped, little);
    ASSERT_EQ(r.traces.size(), 1u);
    ASSERT_EQ(r.traces[0].size(), 4u);
    EXPECT_FLOAT_EQ(r.traces[0][3], 4.0f);
  }
}

TEST(MbSegyTest, Revisions) {
  const std::vector<std::pair<int, int>> revs = {{0, 0},      {0x0100, 1}, {1, 1}, {100, 1},
                                                 {0x0200, 2}, {0x0201, 2}, {200, 2}};
  for (const auto &rv : revs) {
    for (bool little : {false, true}) {
      FileOptions fo;
      fo.little = little;
      fo.rev = rv.first;
      const ReadResult r = ReadFile(WriteFile("rev.sgy", fo, {TraceOptions()}, {{1.0, 2.0, 3.0, 4.0}}));
      ASSERT_EQ(r.status, MB_SUCCESS);
      if (little && rv.first == 0x0201)  // rev 2 bytes are not a 16 bit value
        continue;
      EXPECT_EQ(r.rev_major, rv.second) << "rev " << rv.first << " little " << little;
    }
  }
}

TEST(MbSegyTest, FileHeaderExtraKeptRaw) {
  FileOptions fo;
  fo.rev = 0x0100;
  const ReadResult r = ReadFile(WriteFile("extra.sgy", fo, {TraceOptions()}, {{1.0, 2.0, 3.0, 4.0}}));
  ASSERT_EQ(r.status, MB_SUCCESS);
  // extra[] holds file header bytes 62-399 as they are in the file
  for (int i = 0; i < 238; i++)
    EXPECT_EQ(static_cast<unsigned char>(r.fileheader.extra[i]), i == 34 ? 0 : (i % 7) + 1) << i;
  EXPECT_EQ(static_cast<unsigned char>(r.fileheader.extra[238]), 0x01);  // rev 0x0100
  EXPECT_EQ(static_cast<unsigned char>(r.fileheader.extra[239]), 0x00);
  EXPECT_EQ(static_cast<unsigned char>(r.fileheader.extra[337]), 0x5a);
  EXPECT_EQ(r.fileheader.rev, 0x0100);
}

TEST(MbSegyTest, ExtendedTextualHeadersSkipped) {
  const std::vector<double> v = {1.0, 2.0, 3.0, 4.0};
  {
    FileOptions fo;
    fo.rev = 0x0100;
    fo.num_ext_headers = 2;
    const ReadResult r = ReadFile(WriteFile("ext2.sgy", fo, {TraceOptions(), TraceOptions()}, {v, v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    ASSERT_EQ(r.traces.size(), 2u);
    ASSERT_EQ(r.traces[1].size(), 4u);
    EXPECT_EQ(r.headers[1].seq_num, 2);
    EXPECT_FLOAT_EQ(r.traces[1][2], 3.0f);
  }
  {
    FileOptions fo;
    fo.rev = 0x0200;
    fo.num_ext_headers = -1;
    fo.endtext = "((SEG: EndText))";
    const ReadResult r = ReadFile(WriteFile("extvar.sgy", fo, {TraceOptions()}, {v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    ASSERT_EQ(r.traces.size(), 1u);
    ASSERT_EQ(r.traces[0].size(), 4u);
    EXPECT_FLOAT_EQ(r.traces[0][3], 4.0f);
  }
  {
    // rev 0 files have no extended headers: the field is not used
    FileOptions fo;
    fo.rev = 0;
    fo.num_ext_headers = 0;
    const ReadResult r = ReadFile(WriteFile("ext0.sgy", fo, {TraceOptions()}, {v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    ASSERT_EQ(r.traces.size(), 1u);
  }
  {
    // variable number of headers without the end stanza
    FileOptions fo;
    fo.rev = 0x0100;
    fo.num_ext_headers = -1;
    fo.endtext = "((SEG: NoEnd))";
    const ReadResult r = ReadFile(WriteFile("extbad.sgy", fo, {}, {}));
    EXPECT_EQ(r.status, MB_FAILURE);
  }
}

TEST(MbSegyTest, SampleCountsFromTheFileHeader) {
  const std::vector<double> v = {1.0, -2.0, 3.0, -4.0};
  {  // no number of samples in the trace headers (segyio writes such files)
    FileOptions fo;
    fo.trace_nsamps = 0;
    const ReadResult r = ReadFile(WriteFile("ns0.sgy", fo, {TraceOptions(), TraceOptions()}, {v, v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    ASSERT_EQ(r.traces.size(), 2u);
    EXPECT_EQ(r.headers[1].nsamps, 4);
    ASSERT_EQ(r.traces[1].size(), 4u);
    EXPECT_FLOAT_EQ(r.traces[1][3], -4.0f);
  }
  {  // fixed length traces (rev 1): the file header's number, whatever the trace headers say
    FileOptions fo;
    fo.rev = 0x0100;
    fo.fixed = true;
    fo.trace_nsamps = 462;
    const ReadResult r = ReadFile(WriteFile("fixed.sgy", fo, {TraceOptions(), TraceOptions()}, {v, v}));
    ASSERT_EQ(r.status, MB_SUCCESS);
    ASSERT_EQ(r.traces.size(), 2u);
    ASSERT_EQ(r.traces[1].size(), 4u);
    EXPECT_FLOAT_EQ(r.traces[1][1], -2.0f);
  }
}

TEST(MbSegyTest, AdditionalTraceHeaders) {
  // SEG-Y rev 2: two additional 240 byte headers after each trace header, their count in the file header
  FileOptions fo;
  fo.rev = 0x0200;
  fo.additional = 2;
  const std::vector<double> v = {5.0, 6.0, 7.0, 8.0};
  const ReadResult r = ReadFile(WriteFile("additional.sgy", fo, {TraceOptions(), TraceOptions(), TraceOptions()},
                                          {v, v, v}));
  ASSERT_EQ(r.status, MB_SUCCESS);
  ASSERT_EQ(r.traces.size(), 3u);
  EXPECT_EQ(r.headers[2].seq_num, 3);
  ASSERT_EQ(r.traces[2].size(), 4u);
  EXPECT_FLOAT_EQ(r.traces[2][3], 8.0f);
}

TEST(MbSegyTest, CodeElevenBySize) {
  // 16 bit unsigned samples (rev 2 meaning) in a file that says rev 1: 32 traces of 4 samples fill the file
  // with 2 byte samples (248 bytes a trace) and also with 4 byte samples (31 traces of 256 bytes); the
  // second trace header decides
  FileOptions fo;
  fo.rev = 0x0100;
  fo.format = 11;
  fo.sample_rev = 0x0200;
  const std::vector<double> v = {0.0, 1.0, 40000.0, 65535.0};
  const ReadResult r = ReadFile(
      WriteFile("code11.sgy", fo, std::vector<TraceOptions>(32), std::vector<std::vector<double>>(32, v)));
  ASSERT_EQ(r.status, MB_SUCCESS);
  ASSERT_EQ(r.traces.size(), 32u);
  for (size_t t = 0; t < r.traces.size(); t++)
    for (int i = 0; i < 4; i++)
      EXPECT_FLOAT_EQ(r.traces[t][i], static_cast<float>(v[i])) << t << " " << i;
  // the same as 4 byte little-endian floats (older meaning) in a file of the same revision
  FileOptions old = fo;
  old.sample_rev = -1;
  const std::vector<double> w = {-1.5, 0.0, 3.25e-3, 1.0e6};
  const ReadResult s = ReadFile(
      WriteFile("code11old.sgy", old, std::vector<TraceOptions>(2), std::vector<std::vector<double>>(2, w)));
  ASSERT_EQ(s.status, MB_SUCCESS);
  ASSERT_EQ(s.traces.size(), 2u);
  EXPECT_FLOAT_EQ(s.traces[1][3], 1.0e6f);
}

struct Position {
  int type;
  double x;
  double y;
};

Position GetPosition(const TraceOptions &to) {
  mb_segytraceheader_struct th;
  std::memset(&th, 0, sizeof(th));
  th.coord_scalar = to.coord_scalar;
  th.coord_units = to.coord_units;
  th.src_long = to.src_long;
  th.src_lat = to.src_lat;
  th.grp_long = to.grp_long;
  th.grp_lat = to.grp_lat;
  Position p{-1, 0.0, 0.0};
  int error = MB_ERROR_NO_ERROR;
  EXPECT_EQ(mb_segy_get_position(0, &th, &p.type, &p.x, &p.y, &error), MB_SUCCESS);
  EXPECT_EQ(error, MB_ERROR_NO_ERROR);
  return p;
}

TEST(MbSegyTest, Positions) {
  {  // seconds of arc, 0.01" (MB-System's own files)
    TraceOptions to;
    to.coord_units = 2;
    to.coord_scalar = -100;
    to.src_long = -6480012;  // -18.000033333 degrees
    to.src_lat = 15840036;   // 44.0001 degrees
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_GEOGRAPHIC);
    EXPECT_NEAR(p.x, -64800.12 / 3600.0, 1e-12);
    EXPECT_NEAR(p.y, 158400.36 / 3600.0, 1e-12);
  }
  {  // full precision of large values (float would lose about 1 m)
    TraceOptions to;
    to.coord_units = 2;
    to.coord_scalar = -100;
    to.src_long = 64799999;
    to.src_lat = 1;
    const Position p = GetPosition(to);
    EXPECT_NEAR(p.x, 647999.99 / 3600.0, 1e-12);
  }
  {  // scalar 0 means 1; units 0 taken as seconds of arc
    TraceOptions to;
    to.coord_units = 0;
    to.coord_scalar = 0;
    to.src_long = 36000;
    to.src_lat = -7200;
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_GEOGRAPHIC);
    EXPECT_DOUBLE_EQ(p.x, 10.0);
    EXPECT_DOUBLE_EQ(p.y, -2.0);
  }
  {  // positive scalar multiplies
    TraceOptions to;
    to.coord_units = 2;
    to.coord_scalar = 10;
    to.src_long = 3600;
    to.src_lat = 360;
    const Position p = GetPosition(to);
    EXPECT_DOUBLE_EQ(p.x, 10.0);
    EXPECT_DOUBLE_EQ(p.y, 1.0);
  }
  {  // decimal degrees
    TraceOptions to;
    to.coord_units = 3;
    to.coord_scalar = -10000;
    to.src_long = -1234567;
    to.src_lat = 543210;
    const Position p = GetPosition(to);
    EXPECT_NEAR(p.x, -123.4567, 1e-12);
    EXPECT_NEAR(p.y, 54.321, 1e-12);
  }
  {  // degrees, minutes, seconds: -31 15 30.50 and 7 05 00.25
    TraceOptions to;
    to.coord_units = 4;
    to.coord_scalar = -100;
    to.src_long = -31153050;
    to.src_lat = 7050025;
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_GEOGRAPHIC);
    EXPECT_NEAR(p.x, -(31.0 + 15.0 / 60.0 + 30.5 / 3600.0), 1e-9);
    EXPECT_NEAR(p.y, 7.0 + 5.0 / 60.0 + 0.25 / 3600.0, 1e-9);
  }
  {  // projected (length): returned as they are, scaled
    TraceOptions to;
    to.coord_units = 1;
    to.coord_scalar = -1000;
    to.src_long = 317403123;
    to.src_lat = 280658456;
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_PROJECTED);
    EXPECT_NEAR(p.x, 317403.123, 1e-9);
    EXPECT_NEAR(p.y, 280658.456, 1e-9);
  }
  {  // receiver group when the source has no coordinates
    TraceOptions to;
    to.coord_units = 2;
    to.coord_scalar = 1;
    to.grp_long = 7200;
    to.grp_lat = 3600;
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_GEOGRAPHIC);
    EXPECT_DOUBLE_EQ(p.x, 2.0);
    EXPECT_DOUBLE_EQ(p.y, 1.0);
  }
  {  // no coordinates, and unknown units
    TraceOptions to;
    to.coord_units = 2;
    EXPECT_EQ(GetPosition(to).type, MB_SEGY_COORDINATES_NONE);
    to.coord_units = 7;
    to.src_long = 100;
    to.src_lat = 100;
    const Position p = GetPosition(to);
    EXPECT_EQ(p.type, MB_SEGY_COORDINATES_NONE);
    EXPECT_EQ(p.x, 0.0);
    EXPECT_EQ(p.y, 0.0);
  }
}

TEST(MbSegyTest, PositionsFromFile) {
  // positions through the trace headers read from a little-endian file
  FileOptions fo;
  fo.little = true;
  TraceOptions to;
  to.coord_units = 3;
  to.coord_scalar = -10000;
  to.src_long = 81234;
  to.src_lat = -536543;
  const ReadResult r = ReadFile(WriteFile("pos_le.sgy", fo, {to}, {{1.0, 2.0, 3.0, 4.0}}));
  ASSERT_EQ(r.status, MB_SUCCESS);
  ASSERT_EQ(r.headers.size(), 1u);
  int type;
  double x;
  double y;
  int error;
  mb_segy_get_position(0, &r.headers[0], &type, &x, &y, &error);
  EXPECT_EQ(type, MB_SEGY_COORDINATES_GEOGRAPHIC);
  EXPECT_NEAR(x, 8.1234, 1e-12);
  EXPECT_NEAR(y, -53.6543, 1e-12);
  EXPECT_EQ(r.headers[0].src_depth, 390);
  EXPECT_EQ(r.headers[0].elev_scalar, -100);
}

}  // namespace
