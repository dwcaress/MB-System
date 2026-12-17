#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

#ifndef _WIN32
#include <sys/ipc.h>
#include <sys/shm.h>
#endif

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

class MbbsMemallocTest : public ::testing::Test {
 protected:
  void TearDown() override { mbbs_memmaxalloc(0); }
};

TEST_F(MbbsMemallocTest, BadArguments) {
  unsigned int bufsz = 0;
  MemType *buf = nullptr;
  EXPECT_EQ(mbbs_memalloc(nullptr, &bufsz, 4, sizeof(int)), MEM_BADARG);
  EXPECT_EQ(mbbs_memalloc(&buf, nullptr, 4, sizeof(int)), MEM_BADARG);
}

TEST_F(MbbsMemallocTest, AllocReuseGrowAndZeroing) {
  MemType *buf = nullptr;
  unsigned int bufsz = 0;

  ASSERT_EQ(mbbs_memalloc(&buf, &bufsz, 8, sizeof(uint32_t)), MEM_SUCCESS);
  ASSERT_NE(buf, nullptr);
  EXPECT_EQ(bufsz, 8U);

  auto *arr = static_cast<uint32_t *>(buf);
  for (int i = 0; i < 8; ++i) {
    EXPECT_EQ(arr[i], 0U);
    arr[i] = 0xA5A5A5A5U;
  }

  // Reuse existing buffer when bufsz >= nobj; verifies MemZero runs.
  ASSERT_EQ(mbbs_memalloc(&buf, &bufsz, 4, sizeof(uint32_t)), MEM_SUCCESS);
  EXPECT_EQ(bufsz, 8U);
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(arr[i], 0U);
  }
  EXPECT_EQ(arr[4], 0xA5A5A5A5U);

  // nobj == 0 or objsz == 0 when bufsz >= nobj skips MemZero cleanly.
  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 0, sizeof(uint32_t)), MEM_SUCCESS);
  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 4, 0), MEM_SUCCESS);

  // Grow buffer: frees old allocation and allocates new larger one.
  ASSERT_EQ(mbbs_memalloc(&buf, &bufsz, 16, sizeof(uint32_t)), MEM_SUCCESS);
  ASSERT_NE(buf, nullptr);
  EXPECT_EQ(bufsz, 16U);

  free(buf);
}

TEST_F(MbbsMemallocTest, MaxAllocLimitEnforced) {
  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  mbbs_memmaxalloc(16);

  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 5, 4), MEM_OOB);
  EXPECT_EQ(buf, nullptr);
  EXPECT_EQ(bufsz, 0U);

  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 4, 4), MEM_SUCCESS);
  ASSERT_NE(buf, nullptr);
  free(buf);
}

TEST_F(MbbsMemallocTest, ReuseWithNullBufAndZeroNobj) {
  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 0, sizeof(int)), MEM_SUCCESS);
  EXPECT_EQ(buf, nullptr);
  EXPECT_EQ(bufsz, 0U);
}

#if !MBBS_HAS_ASAN && !MBBS_HAS_MSAN
TEST_F(MbbsMemallocTest, CallocFailureReturnsMemCalloc) {
  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  // Request impossibly large allocation while bypassing mem_maxallocsz == 0.
  const size_t huge_objsz = static_cast<size_t>(1) << 60;
  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 1024, huge_objsz), MEM_CALLOC);
  EXPECT_EQ(buf, nullptr);
  EXPECT_EQ(bufsz, 0U);
}
#endif

// BUG(BUGS.md): mbbs_memalloc tracks only object count (*bufsz), not byte capacity.
// Reusing a buffer with the same nobj but larger objsz triggers heap-buffer-overflow in MemZero.
TEST_F(MbbsMemallocTest, DISABLED_BugRepro_MemallocObjszGrowHeapOverflow) {
  MemType *buf = nullptr;
  unsigned int bufsz = 0;
  ASSERT_EQ(mbbs_memalloc(&buf, &bufsz, 10, 1), MEM_SUCCESS);
  EXPECT_EQ(mbbs_memalloc(&buf, &bufsz, 10, 16), MEM_SUCCESS);
  free(buf);
}

#ifndef _WIN32
struct ShmGuard {
  MemType *buf = nullptr;
  int shmid = MEM_SHMNULLID;
  unsigned int bufsz = 0;
  ~ShmGuard() {
    if (buf != nullptr && buf != reinterpret_cast<MemType *>(-1)) {
      shmdt(buf);
      buf = nullptr;
    }
    if (shmid != MEM_SHMNULLID && shmid >= 0) {
      shmctl(shmid, IPC_RMID, nullptr);
      shmid = MEM_SHMNULLID;
    }
  }
};

TEST_F(MbbsMemallocTest, ShmBadArguments) {
  MemType *buf = nullptr;
  int shmid = MEM_SHMNULLID;
  unsigned int bufsz = 0;
  EXPECT_EQ(mbbs_memallocsh(nullptr, &shmid, &bufsz, 4, sizeof(int)), MEM_BADARG);
  EXPECT_EQ(mbbs_memallocsh(&buf, nullptr, &bufsz, 4, sizeof(int)), MEM_BADARG);
  EXPECT_EQ(mbbs_memallocsh(&buf, &shmid, nullptr, 4, sizeof(int)), MEM_BADARG);
}

TEST_F(MbbsMemallocTest, ShmAllocReuseGrowAndZeroing) {
  ShmGuard shm;
  ASSERT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 8, sizeof(uint32_t)), MEM_SUCCESS);
  ASSERT_NE(shm.buf, nullptr);
  EXPECT_GE(shm.shmid, 0);
  EXPECT_EQ(shm.bufsz, 8U);

  auto *arr = static_cast<uint32_t *>(shm.buf);
  for (int i = 0; i < 8; ++i) {
    arr[i] = 0x12345678U;
  }

  // Reuse segment and verify zeroing for nobj elements.
  ASSERT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 4, sizeof(uint32_t)), MEM_SUCCESS);
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(arr[i], 0U);
  }
  EXPECT_EQ(arr[4], 0x12345678U);

  // nobj == 0 and objsz == 0 skip MemZero.
  EXPECT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 0, sizeof(uint32_t)), MEM_SUCCESS);
  EXPECT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 4, 0), MEM_SUCCESS);

  // Grow: detaches and removes old shmid, allocates larger new shmid.
  const int old_shmid = shm.shmid;
  ASSERT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 16, sizeof(uint32_t)), MEM_SUCCESS);
  ASSERT_NE(shm.buf, nullptr);
  EXPECT_NE(shm.shmid, old_shmid);
  EXPECT_EQ(shm.bufsz, 16U);
}

TEST_F(MbbsMemallocTest, ShmMaxAllocOobAndShmgetFailure) {
  ShmGuard shm;
  mbbs_memmaxalloc(8);
  EXPECT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 4, 4), MEM_OOB);
  mbbs_memmaxalloc(0);

  // shmget(..., 0, ...) fails with EINVAL on Linux -> MEM_SHMGET.
  EXPECT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 1, 0), MEM_SHMGET);
  EXPECT_EQ(shm.shmid, MEM_SHMNULLID);
  EXPECT_EQ(shm.buf, nullptr);

  // Reuse with buf == nullptr and nobj == 0.
  EXPECT_EQ(mbbs_memallocsh(&shm.buf, &shm.shmid, &shm.bufsz, 0, sizeof(int)), MEM_SUCCESS);
}

TEST_F(MbbsMemallocTest, ShmDetachAndRemoveErrors) {
  // MEM_SHMDET: non-null invalid attach address with shmid != MEM_SHMNULLID.
  int dummy_var = 0;
  MemType *bad_buf = &dummy_var;
  int bogus_id = -2;
  unsigned int bufsz = 0;
  EXPECT_EQ(mbbs_memallocsh(&bad_buf, &bogus_id, &bufsz, 4, sizeof(int)), MEM_SHMDET);

  // MEM_SHMRM: valid attached buffer (so shmdt succeeds) paired with invalid shmid (-2 != -1).
  ShmGuard real_shm;
  ASSERT_EQ(mbbs_memallocsh(&real_shm.buf, &real_shm.shmid, &real_shm.bufsz, 4, sizeof(int)),
            MEM_SUCCESS);
  const int saved_id = real_shm.shmid;
  MemType *attached = real_shm.buf;
  int fake_id = -2;
  unsigned int small_sz = 1;
  EXPECT_EQ(mbbs_memallocsh(&attached, &fake_id, &small_sz, 8, sizeof(int)), MEM_SHMRM);
  // attached was detached by shmdt; mark real_shm.buf null so TearDown only calls shmctl(IPC_RMID).
  real_shm.buf = nullptr;
  real_shm.shmid = saved_id;
}
#endif

}  // namespace
