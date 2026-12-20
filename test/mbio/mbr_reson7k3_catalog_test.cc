/*--------------------------------------------------------------------
 *    The MB-system:  mbr_reson7k3_catalog_test.cc  12/20/2026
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

// Order of the Teledyne s7k (format 89) file catalog: the comparison used with
// qsort() must be a consistent order, so that comments of the same time, two
// 7200 FileHeader records (joined files) and two records of the same type in
// one ping are read in the order of the file, on every platform.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mbio/mbsys_reson7k3.h"

extern "C" int mbr_reson7k3_FileCatalog_compare(const void *a, const void *b);

namespace {

s7k3_filecatalogdata Entry(int record_type, double time_d, int sequence, bool pingrecord = false) {
  s7k3_filecatalogdata entry;
  memset(&entry, 0, sizeof(entry));
  entry.record_type = record_type;
  entry.time_d = time_d;
  entry.sequence = sequence;
  entry.pingrecord = pingrecord;
  return entry;
}

int Compare(const s7k3_filecatalogdata &a, const s7k3_filecatalogdata &b) {
  return mbr_reson7k3_FileCatalog_compare(&a, &b);
}

TEST(MbrReson7k3CatalogTest, FileHeadersAreOrdered) {
  // a joined file: the second 7200 FileHeader is later in the file and in time
  const s7k3_filecatalogdata first = Entry(R7KRECID_FileHeader, 100.0, 0);
  const s7k3_filecatalogdata second = Entry(R7KRECID_FileHeader, 900.0, 177);
  EXPECT_EQ(-1, Compare(first, second));
  EXPECT_EQ(1, Compare(second, first));
  EXPECT_EQ(0, Compare(first, first));

  // a FileHeader goes before everything else
  const s7k3_filecatalogdata comment = Entry(R7KRECID_SystemEventMessage, 50.0, 1);
  EXPECT_EQ(-1, Compare(second, comment));
  EXPECT_EQ(1, Compare(comment, second));
}

TEST(MbrReson7k3CatalogTest, SameTypeRecordsOfOnePingAreOrdered) {
  for (const int type : {R7KRECID_SonarSettings, R7KRECID_RemoteControlSonarSettings, R7KRECID_MatchFilter,
                         R7KRECID_BeamGeometry, R7KRECID_RawDetection, R7KRECID_SegmentedRawDetection,
                         R7KRECID_SideScan, R7KRECID_CalibratedSideScan, R7KRECID_Snippet,
                         R7KRECID_SnippetBackscatteringStrength, R7KRECID_Beamformed,
                         R7KRECID_CompressedBeamformedMagnitude, R7KRECID_CalibratedBeam,
                         R7KRECID_CompressedWaterColumn, R7KRECID_ProcessedSideScan, R7KRECID_Bathymetry}) {
    const s7k3_filecatalogdata first = Entry(type, 100.0, 4, true);
    const s7k3_filecatalogdata second = Entry(type, 100.0, 5, true);
    EXPECT_EQ(-1, Compare(first, second)) << type;
    EXPECT_EQ(1, Compare(second, first)) << type;
  }
}

TEST(MbrReson7k3CatalogTest, EqualEntriesKeepFileOrder) {
  // two comments of the same time
  const s7k3_filecatalogdata comment1 = Entry(R7KRECID_SystemEventMessage, 100.0, 3);
  const s7k3_filecatalogdata comment2 = Entry(R7KRECID_SystemEventMessage, 100.0, 4);
  EXPECT_EQ(-1, Compare(comment1, comment2));
  EXPECT_EQ(1, Compare(comment2, comment1));

  // two ping records of the same ping whose types have no rank of their own
  const s7k3_filecatalogdata bathymetry = Entry(R7KRECID_Bathymetry, 100.0, 8, true);
  const s7k3_filecatalogdata motion = Entry(R7KRECID_PingMotion, 100.0, 7, true);
  EXPECT_EQ(1, Compare(bathymetry, motion));
  EXPECT_EQ(-1, Compare(motion, bathymetry));
}

TEST(MbrReson7k3CatalogTest, SortedOrderDoesNotDependOnInputOrder) {
  // FileHeaders, comments, SonarSourceVersion and Configuration first, then
  // the other records in time order, with the records of a ping together and
  // in the order of their types
  std::vector<s7k3_filecatalogdata> expected;
  expected.push_back(Entry(R7KRECID_FileHeader, 10.0, 0));
  expected.push_back(Entry(R7KRECID_FileHeader, 40.0, 11));
  expected.push_back(Entry(R7KRECID_SystemEventMessage, 10.0, 1));
  expected.push_back(Entry(R7KRECID_SonarSourceVersion, 10.0, 2));
  expected.push_back(Entry(R7KRECID_Configuration, 10.0, 3));
  expected.push_back(Entry(R7KRECID_Configuration, 40.0, 12));
  expected.push_back(Entry(R7KRECID_Position, 15.0, 4));
  expected.push_back(Entry(R7KRECID_SoundVelocity, 20.0, 8));
  expected.push_back(Entry(R7KRECID_SonarSettings, 20.0, 5, true));
  expected.push_back(Entry(R7KRECID_SonarSettings, 20.0, 9, true));
  expected.push_back(Entry(R7KRECID_BeamGeometry, 20.0, 6, true));
  expected.push_back(Entry(R7KRECID_RawDetection, 20.0, 7, true));
  expected.push_back(Entry(R7KRECID_Bathymetry, 20.0, 10, true));
  expected.push_back(Entry(R7KRECID_SonarSettings, 50.0, 13, true));
  expected.push_back(Entry(R7KRECID_RawDetection, 50.0, 14, true));

  std::vector<s7k3_filecatalogdata> shuffled = expected;
  for (int k = 0; k < 20; k++) {
    std::rotate(shuffled.begin(), shuffled.begin() + 3, shuffled.end());
    std::reverse(shuffled.begin() + (k % 4), shuffled.end());
    std::vector<s7k3_filecatalogdata> sorted = shuffled;
    qsort(sorted.data(), sorted.size(), sizeof(s7k3_filecatalogdata), mbr_reson7k3_FileCatalog_compare);
    for (size_t i = 0; i < expected.size(); i++)
      EXPECT_EQ(expected[i].sequence, sorted[i].sequence) << "round " << k << " position " << i;
  }
}

}  // namespace
