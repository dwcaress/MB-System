#include <cstdint>
#include <cstring>
#include <vector>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

// BUG(BUGS.md): mbbs_mem.h declares mbbs_swapbytes/mbbs_revbytes, while
// mbbs_swapbytes.c defines unprefixed swapbytes/revbytes.

TEST(MbbsSwapbytesTest, SwapbytesEvenLengths) {
  std::vector<uint8_t> buf2 = {0x12, 0x34};
  swapbytes(buf2.data(), 2);
  EXPECT_EQ(buf2, (std::vector<uint8_t>{0x34, 0x12}));
  swapbytes(buf2.data(), 2);
  EXPECT_EQ(buf2, (std::vector<uint8_t>{0x12, 0x34}));

  std::vector<uint8_t> buf4 = {0x01, 0x02, 0x03, 0x04};
  swapbytes(buf4.data(), 4);
  EXPECT_EQ(buf4, (std::vector<uint8_t>{0x02, 0x01, 0x04, 0x03}));

  std::vector<uint8_t> buf8 = {1, 2, 3, 4, 5, 6, 7, 8};
  swapbytes(buf8.data(), 8);
  EXPECT_EQ(buf8, (std::vector<uint8_t>{2, 1, 4, 3, 6, 5, 8, 7}));
}

TEST(MbbsSwapbytesTest, SwapbytesZeroAndOddLengths) {
  uint8_t one = 0xAA;
  swapbytes(&one, 0);
  EXPECT_EQ(one, 0xAA);
  swapbytes(&one, 1);
  EXPECT_EQ(one, 0xAA);

  std::vector<uint8_t> buf5 = {10, 20, 30, 40, 50};
  swapbytes(buf5.data(), 5);
  EXPECT_EQ(buf5, (std::vector<uint8_t>{20, 10, 40, 30, 50}));
}

TEST(MbbsSwapbytesTest, RevbytesEvenAndOddLengths) {
  std::vector<uint8_t> buf2 = {0x12, 0x34};
  revbytes(buf2.data(), 2);
  EXPECT_EQ(buf2, (std::vector<uint8_t>{0x34, 0x12}));

  std::vector<uint8_t> buf4 = {0x01, 0x02, 0x03, 0x04};
  revbytes(buf4.data(), 4);
  EXPECT_EQ(buf4, (std::vector<uint8_t>{0x04, 0x03, 0x02, 0x01}));
  revbytes(buf4.data(), 4);
  EXPECT_EQ(buf4, (std::vector<uint8_t>{0x01, 0x02, 0x03, 0x04}));

  std::vector<uint8_t> buf5 = {1, 2, 3, 4, 5};
  revbytes(buf5.data(), 5);
  EXPECT_EQ(buf5, (std::vector<uint8_t>{5, 4, 3, 2, 1}));

  uint8_t single = 0x77;
  revbytes(&single, 1);
  EXPECT_EQ(single, 0x77);
}

// BUG(BUGS.md): revbytes(buf, 0) forms pointer (a + 0 - 1) out-of-bounds before buf[0].
TEST(MbbsSwapbytesTest, DISABLED_BugRepro_RevbytesZeroLenPointerUnderflow) {
  uint8_t buf[2] = {1, 2};
  revbytes(buf, 0);
  EXPECT_EQ(buf[0], 1);
}

}  // namespace
