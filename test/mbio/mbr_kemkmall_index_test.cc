/*--------------------------------------------------------------------
 *    The MB-system:  mbr_kemkmall_index_test.cc  12/17/2026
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

// Order of the kmall (format 261) datagram index: the comparison used with
// qsort() must be a consistent order, so that files with several #IIP, #IOP,
// #SVP, #FCF or #XMB datagrams are read in the same order on every platform.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mbio/mbsys_kmbes.h"

extern "C" int mbr_kemkmall_indextable_compare(const void *a, const void *b);

namespace {

mbsys_kmbes_index Entry(mbsys_kmbes_emdgm_type type, double time_d, int index_org, int ping_num = 0) {
  mbsys_kmbes_index entry;
  memset(&entry, 0, sizeof(entry));
  entry.emdgm_type = type;
  entry.time_d = time_d;
  entry.ping_time_d = time_d;
  entry.index_org = index_org;
  entry.ping_num = ping_num;
  return entry;
}

int Compare(const mbsys_kmbes_index &a, const mbsys_kmbes_index &b) {
  return mbr_kemkmall_indextable_compare(&a, &b);
}

TEST(MbrKemkmallIndexTest, SameTypeHeaderDatagramsAreOrdered) {
  for (const mbsys_kmbes_emdgm_type type : {IIP, IOP, SVP, FCF, XMB}) {
    const mbsys_kmbes_index early = Entry(type, 100.0, 7);
    const mbsys_kmbes_index late = Entry(type, 200.0, 3);
    EXPECT_EQ(-1, Compare(early, late)) << type;
    EXPECT_EQ(1, Compare(late, early)) << type;

    // equal times: file order
    const mbsys_kmbes_index first = Entry(type, 100.0, 1);
    const mbsys_kmbes_index second = Entry(type, 100.0, 2);
    EXPECT_EQ(-1, Compare(first, second)) << type;
    EXPECT_EQ(1, Compare(second, first)) << type;
  }
}

TEST(MbrKemkmallIndexTest, EqualEntriesKeepFileOrder) {
  const mbsys_kmbes_index first = Entry(SPO, 100.0, 4);
  const mbsys_kmbes_index second = Entry(CPO, 100.0, 5);
  EXPECT_EQ(-1, Compare(first, second));
  EXPECT_EQ(1, Compare(second, first));
  EXPECT_EQ(0, Compare(first, first));
}

TEST(MbrKemkmallIndexTest, SortedOrderDoesNotDependOnInputOrder) {
  // headers before pings, each type in time order, pings in time order
  std::vector<mbsys_kmbes_index> expected;
  expected.push_back(Entry(IIP, 10.0, 0));
  expected.push_back(Entry(IIP, 30.0, 5));
  expected.push_back(Entry(IOP, 11.0, 1));
  expected.push_back(Entry(IOP, 31.0, 6));
  expected.push_back(Entry(SVP, 12.0, 2));
  expected.push_back(Entry(SVP, 32.0, 7));
  expected.push_back(Entry(SVP, 32.0, 8));
  expected.push_back(Entry(MRZ, 20.0, 3, 1));
  expected.push_back(Entry(SPO, 25.0, 4));
  expected.push_back(Entry(MRZ, 40.0, 9, 2));

  std::vector<mbsys_kmbes_index> shuffled = expected;
  for (int k = 0; k < 20; k++) {
    std::rotate(shuffled.begin(), shuffled.begin() + 3, shuffled.end());
    std::reverse(shuffled.begin() + (k % 4), shuffled.end());
    std::vector<mbsys_kmbes_index> sorted = shuffled;
    qsort(sorted.data(), sorted.size(), sizeof(mbsys_kmbes_index), mbr_kemkmall_indextable_compare);
    for (size_t i = 0; i < expected.size(); i++)
      EXPECT_EQ(expected[i].index_org, sorted[i].index_org) << "round " << k << " position " << i;
  }
}

}  // namespace
