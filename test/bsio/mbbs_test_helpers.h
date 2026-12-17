#ifndef MBBS_TEST_HELPERS_H_
#define MBBS_TEST_HELPERS_H_

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "mbbs.h"
#include "mbbs_mem.h"

#if defined(__SANITIZE_ADDRESS__)
#define MBBS_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define MBBS_HAS_ASAN 1
#else
#define MBBS_HAS_ASAN 0
#endif
#else
#define MBBS_HAS_ASAN 0
#endif

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#define MBBS_HAS_MSAN 1
#else
#define MBBS_HAS_MSAN 0
#endif
#else
#define MBBS_HAS_MSAN 0
#endif

extern "C" {
extern unsigned long bs_iobytecnt;
extern int bs_ionaninit;

void swapbytes(MemType *buf, unsigned int bufsz);
void revbytes(MemType *buf, unsigned int bufsz);

int mbbs_xdrbsfhdr(BSFile *bsf, XDR *xdrs);
int mbbs_xdrpnghdr(Ping *png, XDR *xdrs, int version);
int mbbs_xdrside(PingSide *ps, XDR *xdrs, int version, unsigned long *bytecnt);
int mbbs_xdrpngdata(Ping *png, MemType *data, XDR *xdrs);
int mbbs_xdrpngpddata(Ping *png, PingData *pddata, XDR *xdrs);
int mbbs_mr1_xdrpnghdrv1(Ping *png, XDR *xdrs);
int mbbs_mr1_xdrpnghdrv2(Ping *png, XDR *xdrs);
int mr1_xdrsidev1(PingSide *ps, XDR *xdrs, unsigned long *bytecnt);
int mr1_xdrsidev2(PingSide *ps, XDR *xdrs, unsigned long *bytecnt);
int mbbs_rsttz(int code);
}

namespace mbbs_test {

struct FileCloser {
  void operator()(FILE *fp) const {
    if (fp != nullptr) {
      std::fclose(fp);
    }
  }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

inline FilePtr MakeTempFile() {
  return FilePtr(std::tmpfile());
}

struct XdrGuard {
  XDR xdr{};
  bool active = false;
  XdrGuard() = default;
  ~XdrGuard() { Destroy(); }
  XdrGuard(const XdrGuard &) = delete;
  XdrGuard &operator=(const XdrGuard &) = delete;
  void CreateMem(char *buf, unsigned int size, xdr_op op) {
    Destroy();
    xdrmem_create(&xdr, buf, size, op);
    active = true;
  }
  void CreateStdio(FILE *fp, xdr_op op) {
    Destroy();
    xdrstdio_create(&xdr, fp, op);
    active = true;
  }
  void Destroy() {
    if (active) {
      xdr_destroy(&xdr);
      active = false;
    }
  }
};

inline bool EncodeRawXdrString(XDR *xdrs, const char *s) {
  int len = (s == nullptr) ? 0 : static_cast<int>(std::strlen(s));
  if (!xdr_int(xdrs, &len)) {
    return false;
  }
  if (len > 0) {
    u_int ul = static_cast<u_int>(len);
    char *p = const_cast<char *>(s);
    if (!xdr_bytes(xdrs, &p, &ul, ul)) {
      return false;
    }
  }
  return true;
}

inline std::vector<char> EncodeBSFileHeaderForVersion(int version, const BSFile &bsf) {
  std::vector<char> buf(4096, 0);
  XdrGuard xg;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);

  int ver = version;
  int cnt = bsf.bsf_count;
  unsigned int flags = bsf.bsf_flags;
  int inst = bsf.bsf_inst;
  int sfmt = bsf.bsf_srcformat;

  if (!xdr_int(&xg.xdr, &ver)) {
    return {};
  }
  if (!xdr_int(&xg.xdr, &cnt)) {
    return {};
  }
  if (version != MR1_VERSION_1_0 && version != MR1_VERSION_2_0 && version != BS_VERSION_1_0 &&
      version != BS_VERSION_1_1 && version != BS_VERSION_1_2) {
    if (!xdr_u_int(&xg.xdr, &flags)) {
      return {};
    }
  }
  if (version != MR1_VERSION_1_0 && version != MR1_VERSION_2_0) {
    if (!xdr_int(&xg.xdr, &inst)) {
      return {};
    }
    if (!xdr_int(&xg.xdr, &sfmt)) {
      return {};
    }
    if (!EncodeRawXdrString(&xg.xdr, bsf.bsf_srcfilenm)) {
      return {};
    }
  }
  if (!EncodeRawXdrString(&xg.xdr, bsf.bsf_log)) {
    return {};
  }

  const unsigned int used = xdr_getpos(&xg.xdr);
  buf.resize(used);
  return buf;
}

inline bool EncodePingSideForVersion(XDR *xdrs, int version, const PingSide &ps) {
  float xmitpwr = ps.ps_xmitpwr;
  float gain = ps.ps_gain;
  float pulse = ps.ps_pulse;
  float bdrange = ps.ps_bdrange;
  int btycount = ps.ps_btycount;
  float ssxoffset = ps.ps_ssxoffset;
  int sscount = ps.ps_sscount;
  float ssndrmask = ps.ps_ssndrmask;
  float ssyoffset = ps.ps_ssyoffset;

  if (version == MR1_VERSION_1_0) {
    float dummy = 0.0f;
    return xdr_float(xdrs, &dummy) && xdr_float(xdrs, &dummy) && xdr_float(xdrs, &gain) &&
           xdr_float(xdrs, &pulse) && xdr_int(xdrs, &btycount) && xdr_float(xdrs, &ssxoffset) &&
           xdr_int(xdrs, &sscount);
  }
  if (version == MR1_VERSION_2_0) {
    return xdr_float(xdrs, &xmitpwr) && xdr_float(xdrs, &gain) && xdr_float(xdrs, &pulse) &&
           xdr_float(xdrs, &bdrange) && xdr_int(xdrs, &btycount) && xdr_float(xdrs, &ssxoffset) &&
           xdr_int(xdrs, &sscount);
  }
  if (!xdr_float(xdrs, &xmitpwr) || !xdr_float(xdrs, &gain) || !xdr_float(xdrs, &pulse) ||
      !xdr_float(xdrs, &bdrange) || !xdr_int(xdrs, &btycount) || !xdr_float(xdrs, &ssxoffset) ||
      !xdr_int(xdrs, &sscount)) {
    return false;
  }
  if (version >= BS_VERSION_1_2 && !xdr_float(xdrs, &ssndrmask)) {
    return false;
  }
  if (version >= BS_VERSION_1_4 && !xdr_float(xdrs, &ssyoffset)) {
    return false;
  }
  return true;
}

inline std::vector<char> EncodePingHeaderForVersion(int version, const Ping &png) {
  std::vector<char> buf(4096, 0);
  XdrGuard xg;
  xg.CreateMem(buf.data(), static_cast<unsigned int>(buf.size()), XDR_ENCODE);

  Ping p = png;
  int tvsec = static_cast<int>(p.png_tm.tv_sec);
  int tvusec = static_cast<int>(p.png_tm.tv_usec);

  if (version == MR1_VERSION_1_0) {
    if (!xdr_int(&xg.xdr, &tvsec) || !xdr_int(&xg.xdr, &tvusec) || !xdr_double(&xg.xdr, &p.png_tlon) ||
        !xdr_double(&xg.xdr, &p.png_tlat) || !xdr_float(&xg.xdr, &p.png_tcourse) ||
        !xdr_float(&xg.xdr, &p.png_compass.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_depth.sns_repval) || !xdr_float(&xg.xdr, &p.png_alt) ||
        !xdr_float(&xg.xdr, &p.png_pitch.sns_repval) || !xdr_float(&xg.xdr, &p.png_roll.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_temp) || !xdr_float(&xg.xdr, &p.png_ssincr) ||
        !EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_PORT]) ||
        !EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_STBD])) {
      return {};
    }
    buf.resize(xdr_getpos(&xg.xdr));
    return buf;
  }

  if (version == MR1_VERSION_2_0) {
    if (!xdr_int(&xg.xdr, &tvsec) || !xdr_int(&xg.xdr, &tvusec) || !xdr_float(&xg.xdr, &p.png_period) ||
        !xdr_double(&xg.xdr, &p.png_slon) || !xdr_double(&xg.xdr, &p.png_slat) ||
        !xdr_float(&xg.xdr, &p.png_scourse) || !xdr_float(&xg.xdr, &p.png_laybackrng) ||
        !xdr_float(&xg.xdr, &p.png_laybackbrg) || !xdr_double(&xg.xdr, &p.png_tlon) ||
        !xdr_double(&xg.xdr, &p.png_tlat) || !xdr_float(&xg.xdr, &p.png_tcourse) ||
        !xdr_float(&xg.xdr, &p.png_compass.sns_int) || !xdr_int(&xg.xdr, &p.png_compass.sns_nsamps) ||
        !xdr_float(&xg.xdr, &p.png_compass.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_depth.sns_int) || !xdr_int(&xg.xdr, &p.png_depth.sns_nsamps) ||
        !xdr_float(&xg.xdr, &p.png_depth.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_pitch.sns_int) || !xdr_int(&xg.xdr, &p.png_pitch.sns_nsamps) ||
        !xdr_float(&xg.xdr, &p.png_pitch.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_roll.sns_int) || !xdr_int(&xg.xdr, &p.png_roll.sns_nsamps) ||
        !xdr_float(&xg.xdr, &p.png_roll.sns_repval) ||
        !xdr_float(&xg.xdr, &p.png_temp) || !xdr_float(&xg.xdr, &p.png_ssincr) ||
        !xdr_float(&xg.xdr, &p.png_alt) || !xdr_float(&xg.xdr, &p.png_magcorr) ||
        !xdr_float(&xg.xdr, &p.png_sndvel) ||
        !EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_PORT]) ||
        !EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_STBD])) {
      return {};
    }
    buf.resize(xdr_getpos(&xg.xdr));
    return buf;
  }

  if (!xdr_u_int(&xg.xdr, &p.png_flags) || !xdr_int(&xg.xdr, &tvsec) || !xdr_int(&xg.xdr, &tvusec) ||
      !xdr_float(&xg.xdr, &p.png_period) || !xdr_double(&xg.xdr, &p.png_slon) ||
      !xdr_double(&xg.xdr, &p.png_slat) || !xdr_float(&xg.xdr, &p.png_scourse) ||
      !xdr_float(&xg.xdr, &p.png_laybackrng) || !xdr_float(&xg.xdr, &p.png_laybackbrg) ||
      !xdr_double(&xg.xdr, &p.png_tlon) || !xdr_double(&xg.xdr, &p.png_tlat) ||
      !xdr_float(&xg.xdr, &p.png_tcourse) ||
      !xdr_float(&xg.xdr, &p.png_compass.sns_int) || !xdr_int(&xg.xdr, &p.png_compass.sns_nsamps) ||
      !xdr_float(&xg.xdr, &p.png_compass.sns_repval) ||
      !xdr_float(&xg.xdr, &p.png_depth.sns_int) || !xdr_int(&xg.xdr, &p.png_depth.sns_nsamps) ||
      !xdr_float(&xg.xdr, &p.png_depth.sns_repval) ||
      !xdr_float(&xg.xdr, &p.png_pitch.sns_int) || !xdr_int(&xg.xdr, &p.png_pitch.sns_nsamps) ||
      !xdr_float(&xg.xdr, &p.png_pitch.sns_repval) ||
      !xdr_float(&xg.xdr, &p.png_roll.sns_int) || !xdr_int(&xg.xdr, &p.png_roll.sns_nsamps) ||
      !xdr_float(&xg.xdr, &p.png_roll.sns_repval) ||
      !xdr_float(&xg.xdr, &p.png_temp) || !xdr_float(&xg.xdr, &p.png_ssincr)) {
    return {};
  }
  if (version >= BS_VERSION_1_4 && !xdr_int(&xg.xdr, &p.png_ssyoffsetmode)) {
    return {};
  }
  if (!xdr_float(&xg.xdr, &p.png_alt) || !xdr_float(&xg.xdr, &p.png_magcorr) ||
      !xdr_float(&xg.xdr, &p.png_sndvel)) {
    return {};
  }
  if (version >= BS_VERSION_1_1) {
    if (!xdr_float(&xg.xdr, &p.png_cond) || !xdr_float(&xg.xdr, &p.png_magx) ||
        !xdr_float(&xg.xdr, &p.png_magy) || !xdr_float(&xg.xdr, &p.png_magz)) {
      return {};
    }
  }
  if (!EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_PORT]) ||
      !EncodePingSideForVersion(&xg.xdr, version, p.png_sides[ACP_STBD])) {
    return {};
  }

  buf.resize(xdr_getpos(&xg.xdr));
  return buf;
}

inline Ping MakeSamplePing(unsigned int flags, int ns_compass, int ns_depth, int ns_pitch, int ns_roll,
                           int port_bty, int port_ss, int stbd_bty, int stbd_ss) {
  Ping p{};
  std::memset(&p, 0, sizeof(p));
  p.png_flags = flags;
  p.png_tm.tv_sec = 1700000000;
  p.png_tm.tv_usec = 123456;
  p.png_period = 2.0f;
  p.png_slon = -157.85;
  p.png_slat = 21.30;
  p.png_scourse = 90.0f;
  p.png_laybackrng = 100.0f;
  p.png_laybackbrg = 5.0f;
  p.png_tlon = -157.86;
  p.png_tlat = 21.31;
  p.png_tcourse = 91.0f;
  p.png_compass = {0.1f, ns_compass, 91.5f};
  p.png_depth = {0.1f, ns_depth, 2500.0f};
  p.png_pitch = {0.1f, ns_pitch, 1.5f};
  p.png_roll = {0.1f, ns_roll, -2.5f};
  p.png_temp = 2.5f;
  p.png_ssincr = 1.0f;
  p.png_ssyoffsetmode = PNG_SSYOM_CONSTANT;
  p.png_alt = 100.0f;
  p.png_magcorr = 9.5f;
  p.png_sndvel = 1500.0f;
  p.png_cond = 3.2f;
  p.png_magx = 10.0f;
  p.png_magy = 20.0f;
  p.png_magz = 30.0f;

  p.png_sides[ACP_PORT] = {1.0f, 12.0f, 0.5f, 150.0f, port_bty, 0, 10.0f, port_ss, 0, 2.0f, 0.25f};
  p.png_sides[ACP_STBD] = {1.0f, 14.0f, 0.5f, 155.0f, stbd_bty, 0, 12.0f, stbd_ss, 0, 2.5f, -0.25f};
  return p;
}

inline void PopulateSamplePingData(Ping *png, MemType *buf) {
  PingData pd{};
  if (mbbs_getpngdataptrs(png, buf, &pd) != BS_SUCCESS) {
    return;
  }
  const int bsi = (png->png_flags & PNG_XYZ) ? 3 : 2;
  for (int i = 0; i < png->png_compass.sns_nsamps; ++i) {
    pd.pd_compass[i] = 90.0f + static_cast<float>(i);
  }
  for (int i = 0; i < png->png_depth.sns_nsamps; ++i) {
    pd.pd_depth[i] = 2500.0f + static_cast<float>(i);
  }
  for (int i = 0; i < png->png_pitch.sns_nsamps; ++i) {
    pd.pd_pitch[i] = 1.0f + 0.1f * static_cast<float>(i);
  }
  for (int i = 0; i < png->png_roll.sns_nsamps; ++i) {
    pd.pd_roll[i] = -1.0f - 0.1f * static_cast<float>(i);
  }
  for (int side = ACP_PORT; side < ACP_NSIDES; ++side) {
    for (int i = 0; i < png->png_sides[side].ps_btycount; ++i) {
      const int idx = bsi * i;
      pd.pd_bty[side][idx] = 10.0f * static_cast<float>(i + 1);
      if (bsi == 3) {
        pd.pd_bty[side][idx + 1] = 0.5f * static_cast<float>(i);
        pd.pd_bty[side][idx + 2] = 3000.0f + static_cast<float>(i);
      } else {
        pd.pd_bty[side][idx + 1] = 3000.0f + static_cast<float>(i);
      }
      pd.pd_btyflags[side][i] = BTYD_CLEAR;
    }
    for (int i = 0; i < png->png_sides[side].ps_sscount; ++i) {
      pd.pd_ss[side][i] = 100.0f + static_cast<float>(i);
      pd.pd_ssflags[side][i] = SSD_CLEAR;
    }
    if ((png->png_flags & PNG_ABI) && pd.pd_abi[side] != nullptr) {
      for (int i = 0; i < png->png_sides[side].ps_btycount; ++i) {
        pd.pd_abi[side][i].abi_flags = ABI_SSVALID;
        pd.pd_abi[side][i].abi_id = i + side * 100;
        pd.pd_abi[side][i].abi_ssat0 = 5.0f + static_cast<float>(i);
        pd.pd_abi[side][i].abi_ssat1 = 15.0f + static_cast<float>(i);
      }
    }
  }
}

inline std::vector<char> EncodePingDataRaw(const Ping &png, MemType *buf, bool omit_flags) {
  std::vector<char> out(8192, 0);
  PingData pd{};
  Ping p = png;
  if (mbbs_getpngdataptrs(&p, buf, &pd) != BS_SUCCESS) {
    return {};
  }
  XdrGuard xg;
  xg.CreateMem(out.data(), static_cast<unsigned int>(out.size()), XDR_ENCODE);
  for (int i = 0; i < p.png_compass.sns_nsamps; ++i) {
    if (!xdr_float(&xg.xdr, &pd.pd_compass[i])) return {};
  }
  for (int i = 0; i < p.png_depth.sns_nsamps; ++i) {
    if (!xdr_float(&xg.xdr, &pd.pd_depth[i])) return {};
  }
  for (int i = 0; i < p.png_pitch.sns_nsamps; ++i) {
    if (!xdr_float(&xg.xdr, &pd.pd_pitch[i])) return {};
  }
  for (int i = 0; i < p.png_roll.sns_nsamps; ++i) {
    if (!xdr_float(&xg.xdr, &pd.pd_roll[i])) return {};
  }
  const int bsi = (p.png_flags & PNG_XYZ) ? 3 : 2;
  for (int side = ACP_PORT; side < ACP_NSIDES; ++side) {
    for (int i = 0; i < bsi * p.png_sides[side].ps_btycount; ++i) {
      if (!xdr_float(&xg.xdr, &pd.pd_bty[side][i])) return {};
    }
    if (!omit_flags) {
      for (int i = 0; i < p.png_sides[side].ps_btycount; ++i) {
        if (!xdr_u_int(&xg.xdr, &pd.pd_btyflags[side][i])) return {};
      }
    }
    for (int i = 0; i < p.png_sides[side].ps_sscount; ++i) {
      if (!xdr_float(&xg.xdr, &pd.pd_ss[side][i])) return {};
    }
    if (!omit_flags && p.png_sides[side].ps_sscount > 0) {
      char *cp = reinterpret_cast<char *>(pd.pd_ssflags[side]);
      u_int ul = static_cast<u_int>(p.png_sides[side].ps_sscount);
      if (!xdr_bytes(&xg.xdr, &cp, &ul, ul)) return {};
    }
  }
  if (p.png_flags & PNG_ABI) {
    for (int side = ACP_PORT; side < ACP_NSIDES; ++side) {
      for (int i = 0; i < p.png_sides[side].ps_btycount; ++i) {
        if (!xdr_u_int(&xg.xdr, &pd.pd_abi[side][i].abi_flags) ||
            !xdr_int(&xg.xdr, &pd.pd_abi[side][i].abi_id) ||
            !xdr_float(&xg.xdr, &pd.pd_abi[side][i].abi_ssat0) ||
            !xdr_float(&xg.xdr, &pd.pd_abi[side][i].abi_ssat1)) {
          return {};
        }
      }
    }
  }
  out.resize(xdr_getpos(&xg.xdr));
  return out;
}

#if defined(__linux__) && defined(__GLIBC__)
struct CookieFile {
  std::vector<char> data;
  size_t pos = 0;
  int seek_calls = 0;
  int fail_seek_on_call = 0;  // 1-based call index to fail
  size_t bytes_written = 0;
  size_t fail_write_after_bytes = static_cast<size_t>(-1);
  size_t max_read_bytes = static_cast<size_t>(-1);
  FILE *fp = nullptr;

  explicit CookieFile(std::vector<char> initial) : data(std::move(initial)) {}
  ~CookieFile() { Close(); }
  CookieFile(const CookieFile &) = delete;
  CookieFile &operator=(const CookieFile &) = delete;

  static ssize_t ReadCb(void *cookie, char *buf, size_t size) {
    auto *self = static_cast<CookieFile *>(cookie);
    size_t limit = std::min(self->data.size(), self->max_read_bytes);
    if (self->pos >= limit) {
      return 0;
    }
    size_t n = std::min(size, limit - self->pos);
    std::memcpy(buf, self->data.data() + self->pos, n);
    self->pos += n;
    return static_cast<ssize_t>(n);
  }

  static ssize_t WriteCb(void *cookie, const char *buf, size_t size) {
    auto *self = static_cast<CookieFile *>(cookie);
    if (self->fail_write_after_bytes != static_cast<size_t>(-1)) {
      if (self->bytes_written >= self->fail_write_after_bytes) {
        errno = EIO;
        return 0;
      }
      if (self->bytes_written + size > self->fail_write_after_bytes) {
        size_t avail = self->fail_write_after_bytes - self->bytes_written;
        if (self->pos + avail > self->data.size()) {
          self->data.resize(self->pos + avail, 0);
        }
        std::memcpy(self->data.data() + self->pos, buf, avail);
        self->pos += avail;
        self->bytes_written += avail;
        errno = EIO;
        return static_cast<ssize_t>(avail);
      }
    }
    if (self->pos + size > self->data.size()) {
      self->data.resize(self->pos + size, 0);
    }
    std::memcpy(self->data.data() + self->pos, buf, size);
    self->pos += size;
    self->bytes_written += size;
    return static_cast<ssize_t>(size);
  }

  static int SeekCb(void *cookie, off64_t *offset, int whence) {
    auto *self = static_cast<CookieFile *>(cookie);
    ++self->seek_calls;
    if (self->fail_seek_on_call > 0 && self->seek_calls == self->fail_seek_on_call) {
      errno = EIO;
      return -1;
    }
    off64_t base = 0;
    if (whence == SEEK_SET) {
      base = 0;
    } else if (whence == SEEK_CUR) {
      base = static_cast<off64_t>(self->pos);
    } else if (whence == SEEK_END) {
      base = static_cast<off64_t>(self->data.size());
    } else {
      errno = EINVAL;
      return -1;
    }
    off64_t target = base + *offset;
    if (target < 0) {
      errno = EINVAL;
      return -1;
    }
    self->pos = static_cast<size_t>(target);
    *offset = target;
    return 0;
  }

  static int CloseCb(void *) { return 0; }

  FILE *Open(const char *mode = "r+b") {
    Close();
    cookie_io_functions_t fns{};
    fns.read = &ReadCb;
    fns.write = &WriteCb;
    fns.seek = &SeekCb;
    fns.close = &CloseCb;
    fp = fopencookie(this, mode, fns);
    if (fp != nullptr) {
      std::setvbuf(fp, nullptr, _IONBF, 0);
    }
    return fp;
  }

  void Close() {
    if (fp != nullptr) {
      std::fclose(fp);
      fp = nullptr;
    }
  }
};
#endif

}  // namespace mbbs_test

#endif  // MBBS_TEST_HELPERS_H_
