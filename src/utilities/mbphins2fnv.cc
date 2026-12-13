/*--------------------------------------------------------------------
 *    The MB-system:  mbphins2fnv.cc  12/8/2026
 *
 *    Copyright (c) 2026-2026 by
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * mbphins2fnv converts the binary navigation and attitude frames output
 * by an iXblue PHINS inertial navigation system and logged to a file
 * (typically with the suffix .ph, at 100 Hz) into an MB-System fast
 * navigation (fnv) text file. Every valid frame is written; nothing is
 * decimated. The fnv file can be merged into swath data with mbpreprocess
 * as navigation, heading, sensor depth and attitude (merge format 9).
 *
 * Each frame is 84 bytes, values big-endian:
 *
 *   byte  0      '$'
 *   byte  1      spare
 *   byte  2      day (BCD, zero in the files seen; not used)
 *   bytes 3-5    hours, minutes, seconds of the day (BCD)
 *   bytes 6-8    fraction of the second, six BCD digits (microseconds)
 *   bytes 9-12   u32 INS interface status
 *   bytes 13-16  u32 INS algorithm status
 *   bytes 17-28  f32 heading, roll, pitch (radians)
 *   bytes 29-36  s32 latitude (2^31 = 90 deg), longitude (2^31 = 180 deg)
 *   bytes 37-40  f32 altitude (m, positive up)
 *   bytes 41-52  f32 north, west, vertical speed (m/s)
 *   bytes 53-56  f32 heave (m, positive up)
 *   bytes 57-80  f32 standard deviations: latitude, longitude, altitude (m),
 *                heading, roll, pitch (degrees)
 *   bytes 81-82  CRC-16/X-25 of bytes 1-80, low byte first
 *   byte  83     '#'
 *
 * Frames are written in time order: frames logged up to REORDER_WINDOW
 * out of order are moved into place, a frame whose time stamp is more
 * than SPIKE_TOLERANCE later than both of its neighbours in the file is
 * dropped (its stamp is wrong; its values fit its place in the file), and
 * so is a frame with the same time stamp as the one before.
 *
 * The frames hold only the time of day. The date is taken from the
 * yyyymmdd_hhmmss stamp in the file name (or from --date), and a day is
 * added whenever the time of day wraps past midnight.
 *
 * Sign conventions: PHINS roll is positive port side up and pitch is
 * positive bow down; both are negated to give the MB-System conventions
 * (roll positive starboard up, pitch positive bow up). Sensor depth is the
 * negated PHINS altitude. Heave is written as recorded (positive up).
 *
 * Author:  C. dos Santos Ferreira
 * Date:    8 December 2026
 */

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <vector>

#include "mb_define.h"
#include "mb_status.h"

constexpr char program_name[] = "mbphins2fnv";
constexpr char help_message[] =
    "mbphins2fnv converts the 84-byte binary navigation and attitude frames\n"
    "logged from an iXblue PHINS inertial navigation system (.ph files) into\n"
    "an MB-System fast navigation (fnv) text file, one line per valid frame.\n"
    "The date comes from the yyyymmdd_hhmmss stamp in the input file name\n"
    "unless --date is given. The output can be merged with mbpreprocess as\n"
    "navigation, heading, sensor depth and attitude (merge format 9).";
constexpr char usage_message[] =
    "mbphins2fnv --input=file.ph [--output=file.fnv] [--date=yyyymmdd]\n"
    "\t[--verbose] [--help]\n"
    "mbphins2fnv -I file.ph [-O file.fnv] [-D yyyymmdd] [-V] [-H]";

constexpr int PHINS_FRAME_SIZE = 84;
constexpr double MS_TO_KMHR = 3.6;
constexpr double SECONDS_PER_DAY = 86400.0;
constexpr double HALF_DAY = 43200.0;
constexpr double REORDER_WINDOW = 1.0;   /* s: frames are put in time order within this span */
constexpr double SPIKE_TOLERANCE = 0.02; /* s: a stamp this much later than both neighbours is wrong */
constexpr double GAP_REPORT = 0.1;       /* s: gaps longer than this are counted */

/*--------------------------------------------------------------------*/
/* CRC-16/X-25 (reflected polynomial 0x1021, initial value and final XOR 0xffff) */
static unsigned int crc16_x25(const unsigned char *data, int length) {
  unsigned int crc = 0xffff;
  for (int i = 0; i < length; i++) {
    crc ^= data[i];
    for (int k = 0; k < 8; k++)
      crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
  }
  return (crc ^ 0xffff) & 0xffff;
}

/* two-digit packed BCD value, or -1 if a nibble is not a decimal digit */
static int bcd2(unsigned char b) {
  const int hi = b >> 4;
  const int lo = b & 0x0f;
  if (hi > 9 || lo > 9)
    return -1;
  return 10 * hi + lo;
}

/* time of day in seconds from bytes 3-8 of a frame, or -1.0 if invalid */
static double frame_time_of_day(const unsigned char *frame) {
  int v[6];
  for (int i = 0; i < 6; i++) {
    v[i] = bcd2(frame[3 + i]);
    if (v[i] < 0)
      return -1.0;
  }
  if (v[0] > 23 || v[1] > 59 || v[2] > 60)
    return -1.0;
  return 3600.0 * v[0] + 60.0 * v[1] + v[2] + 0.01 * v[3] + 0.0001 * v[4] + 0.000001 * v[5];
}

/* a frame is valid if it has both delimiters, a good CRC and a valid time */
static bool frame_valid(const unsigned char *frame) {
  if (frame[0] != '$' || frame[PHINS_FRAME_SIZE - 1] != '#')
    return false;
  const unsigned int crc_stored = frame[81] | (frame[82] << 8);
  if (crc16_x25(&frame[1], 80) != crc_stored)
    return false;
  return frame_time_of_day(frame) >= 0.0;
}

/* Find "yyyymmdd" followed by '_' or '-' and optionally "hhmmss" in the
   last path component; returns true and sets the date (and the time of
   day, or -1.0 if absent) when found. */
static bool date_from_name(const char *path, int *year, int *month, int *day, double *tod) {
  const char *name = path;
  for (const char *p = path; *p != '\0'; p++)
    if (*p == '/' || *p == '\\')
      name = p + 1;
  const size_t len = strlen(name);
  for (size_t i = 0; i + 8 <= len; i++) {
    bool digits = true;
    for (size_t k = 0; k < 8 && digits; k++)
      digits = isdigit((unsigned char)name[i + k]) != 0;
    if (!digits || (i > 0 && isdigit((unsigned char)name[i - 1])) ||
        (i + 8 < len && isdigit((unsigned char)name[i + 8])))
      continue;
    const int y = 1000 * (name[i] - '0') + 100 * (name[i + 1] - '0') + 10 * (name[i + 2] - '0') + (name[i + 3] - '0');
    const int m = 10 * (name[i + 4] - '0') + (name[i + 5] - '0');
    const int d = 10 * (name[i + 6] - '0') + (name[i + 7] - '0');
    if (y < 1930 || y > 3000 || m < 1 || m > 12 || d < 1 || d > 31)
      continue;
    *year = y;
    *month = m;
    *day = d;
    *tod = -1.0;
    if (i + 15 <= len && (name[i + 8] == '_' || name[i + 8] == '-')) {
      bool tdigits = true;
      for (size_t k = 9; k < 15 && tdigits; k++)
        tdigits = isdigit((unsigned char)name[i + k]) != 0;
      if (tdigits) {
        const int hh = 10 * (name[i + 9] - '0') + (name[i + 10] - '0');
        const int mm = 10 * (name[i + 11] - '0') + (name[i + 12] - '0');
        const int ss = 10 * (name[i + 13] - '0') + (name[i + 14] - '0');
        if (hh < 24 && mm < 60 && ss < 61)
          *tod = 3600.0 * hh + 60.0 * mm + ss;
      }
    }
    return true;
  }
  return false;
}

/* one decoded frame, in MB-System units and sign conventions */
struct PhinsRecord {
  double time_d;
  double lon;
  double lat;
  double heading;
  double speed;
  double sensordepth;
  double roll;
  double pitch;
  double heave;
};

/* counters and the last written time */
struct OutputState {
  long nwritten = 0;
  long nreordered = 0;
  long nspike = 0;
  long nlate = 0;
  long nduplicate = 0;
  long ngaps = 0;
  bool written = false;
  double first_time_d = 0.0;
  double last_time_d = 0.0;
};

static void decode_frame(const unsigned char *frame, double time_d, PhinsRecord *rec) {
  float heading_r = 0.0f;
  float roll_r = 0.0f;
  float pitch_r = 0.0f;
  int lat_i = 0;
  int lon_i = 0;
  float altitude = 0.0f;
  float speed_north = 0.0f;
  float speed_west = 0.0f;
  float heave = 0.0f;
  mb_get_binary_float(false, (void *)&frame[17], &heading_r);
  mb_get_binary_float(false, (void *)&frame[21], &roll_r);
  mb_get_binary_float(false, (void *)&frame[25], &pitch_r);
  mb_get_binary_int(false, (void *)&frame[29], &lat_i);
  mb_get_binary_int(false, (void *)&frame[33], &lon_i);
  mb_get_binary_float(false, (void *)&frame[37], &altitude);
  mb_get_binary_float(false, (void *)&frame[41], &speed_north);
  mb_get_binary_float(false, (void *)&frame[45], &speed_west);
  mb_get_binary_float(false, (void *)&frame[53], &heave);

  rec->time_d = time_d;
  rec->lat = lat_i * (90.0 / 2147483648.0);
  rec->lon = lon_i * (180.0 / 2147483648.0);
  rec->heading = RTD * heading_r;
  if (rec->heading < 0.0)
    rec->heading += 360.0;
  else if (rec->heading >= 360.0)
    rec->heading -= 360.0;
  rec->roll = -RTD * roll_r;
  rec->pitch = -RTD * pitch_r;
  rec->sensordepth = -altitude;
  rec->speed = MS_TO_KMHR * sqrt((double)speed_north * speed_north + (double)speed_west * speed_west);
  rec->heave = heave;
}

/* insert a record into the window, keeping the window in time order */
static void window_insert(std::vector<PhinsRecord> *window, const PhinsRecord &rec, OutputState *out) {
  size_t i = window->size();
  while (i > 0 && (*window)[i - 1].time_d > rec.time_d)
    i--;
  if (i < window->size())
    out->nreordered++;
  window->insert(window->begin() + i, rec);
}

/* write, in time order, the records of the window older than time_limit */
static void window_flush(FILE *ofp, std::vector<PhinsRecord> *window, double time_limit, int verbose,
                         OutputState *out) {
  size_t n = 0;
  int time_i[7];
  while (n < window->size() && (*window)[n].time_d < time_limit) {
    const PhinsRecord &rec = (*window)[n];
    n++;
    if (out->written && rec.time_d < out->last_time_d) {
      out->nlate++;
      continue;
    }
    if (out->written && rec.time_d == out->last_time_d) {
      out->nduplicate++;
      continue;
    }
    if (out->written && rec.time_d - out->last_time_d > GAP_REPORT)
      out->ngaps++;
    if (!out->written)
      out->first_time_d = rec.time_d;
    out->written = true;
    out->last_time_d = rec.time_d;
    mb_get_date(verbose, rec.time_d + 0.0000005, time_i); /* round to the microsecond */
    fprintf(ofp, "%4.4d %2.2d %2.2d %2.2d %2.2d %2.2d.%6.6d\t%.6f\t%.10f\t%.10f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\n",
            time_i[0], time_i[1], time_i[2], time_i[3], time_i[4], time_i[5], time_i[6], rec.time_d, rec.lon, rec.lat,
            rec.heading, rec.speed, rec.sensordepth, rec.roll, rec.pitch, rec.heave);
    out->nwritten++;
  }
  window->erase(window->begin(), window->begin() + n);
}

/*--------------------------------------------------------------------*/
int main(int argc, char **argv) {
  int verbose = 0;
  char input_file[MB_PATH_MAXLINE] = "";
  char output_file[MB_PATH_MAXLINE] = "";
  char date_arg[MB_PATH_MAXLINE] = "";

  static struct option options[] = {{"help", no_argument, nullptr, 'H'},
                                    {"verbose", no_argument, nullptr, 'V'},
                                    {"input", required_argument, nullptr, 'I'},
                                    {"output", required_argument, nullptr, 'O'},
                                    {"date", required_argument, nullptr, 'D'},
                                    {nullptr, 0, nullptr, 0}};

  int c;
  bool help = false;
  bool errflg = false;
  while ((c = getopt_long(argc, argv, "D:d:HhI:i:O:o:Vv", options, nullptr)) != -1) {
    switch (c) {
    case 'H':
    case 'h':
      help = true;
      break;
    case 'V':
    case 'v':
      verbose++;
      break;
    case 'I':
    case 'i':
      snprintf(input_file, sizeof(input_file), "%s", optarg);
      break;
    case 'O':
    case 'o':
      snprintf(output_file, sizeof(output_file), "%s", optarg);
      break;
    case 'D':
    case 'd':
      snprintf(date_arg, sizeof(date_arg), "%s", optarg);
      break;
    default:
      errflg = true;
    }
  }

  if (errflg) {
    fprintf(stderr, "usage: %s\n", usage_message);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_BAD_USAGE);
  }

  if (verbose == 1 || help) {
    fprintf(stderr, "\nProgram %s\n", program_name);
    fprintf(stderr, "MB-system Version %s\n", MB_VERSION);
  }

  if (help) {
    fprintf(stderr, "\n%s\n", help_message);
    fprintf(stderr, "\nusage: %s\n", usage_message);
    exit(MB_ERROR_NO_ERROR);
  }

  if (strlen(input_file) == 0) {
    fprintf(stderr, "\nNo input file given\nusage: %s\n", usage_message);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_BAD_USAGE);
  }

  /* the date: from --date, else from the input file name */
  int year = 0;
  int month = 0;
  int day = 0;
  double name_tod = -1.0;
  if (strlen(date_arg) > 0) {
    char digits[16];
    int n = 0;
    for (const char *p = date_arg; *p != '\0' && n < 15; p++)
      if (isdigit((unsigned char)*p))
        digits[n++] = *p;
    digits[n] = '\0';
    if (n != 8 || !date_from_name(digits, &year, &month, &day, &name_tod)) {
      fprintf(stderr, "\nUnable to read the date <%s>; expected yyyymmdd\n", date_arg);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      exit(MB_ERROR_BAD_USAGE);
    }
  }
  else if (!date_from_name(input_file, &year, &month, &day, &name_tod)) {
    fprintf(stderr, "\nThe input file name <%s> holds no yyyymmdd date; give it with --date\n", input_file);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_BAD_USAGE);
  }

  int time_i[7] = {year, month, day, 0, 0, 0, 0};
  double date_d = 0.0;
  mb_get_time(verbose, time_i, &date_d);

  if (strlen(output_file) == 0)
    snprintf(output_file, sizeof(output_file), "%s.fnv", input_file);

  if (verbose >= 1) {
    fprintf(stderr, "\nInput file:   %s\n", input_file);
    fprintf(stderr, "Output file:  %s\n", output_file);
    fprintf(stderr, "Date:         %4.4d/%2.2d/%2.2d%s\n", year, month, day,
            strlen(date_arg) > 0 ? " (from --date)" : " (from the file name)");
  }

  FILE *ifp = fopen(input_file, "rb");
  if (ifp == nullptr) {
    fprintf(stderr, "\nUnable to open input file <%s>\n", input_file);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_OPEN_FAIL);
  }
  FILE *ofp = fopen(output_file, "w");
  if (ofp == nullptr) {
    fprintf(stderr, "\nUnable to open output file <%s>\n", output_file);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    fclose(ifp);
    exit(MB_ERROR_OPEN_FAIL);
  }

  fprintf(ofp, "## <yyyy mm dd hh mm ss.ssssss> <epoch seconds> <longitude (deg)> <latitude (deg)> "
               "<heading (deg)> <speed (km/hr)> <sensordepth (m)> <roll (deg)> <pitch (deg)> <heave (m)>\n");
  fprintf(ofp, "## converted by %s from %s\n", program_name, input_file);

  unsigned char frame[PHINS_FRAME_SIZE];
  size_t nhave = fread(frame, 1, PHINS_FRAME_SIZE, ifp);
  long nframes = 0;
  long nskipped_bytes = 0;
  long nresync = 0;
  long nday_nonzero = 0;
  bool first = true;
  bool resyncing = false;
  double day_offset = 0.0;
  double prev_tod = 0.0;
  bool have_pending = false;
  bool have_before = false;
  PhinsRecord pending;
  double before_time_d = 0.0;
  std::vector<PhinsRecord> window;
  OutputState out;

  while (nhave == PHINS_FRAME_SIZE) {
    if (!frame_valid(frame)) {
      /* drop one byte and look for the next frame */
      if (!resyncing)
        nresync++;
      resyncing = true;
      nskipped_bytes++;
      memmove(frame, frame + 1, PHINS_FRAME_SIZE - 1);
      nhave = PHINS_FRAME_SIZE - 1 + fread(frame + PHINS_FRAME_SIZE - 1, 1, 1, ifp);
      continue;
    }
    resyncing = false;
    nframes++;
    if (frame[2] != 0)
      nday_nonzero++;

    /* time: date + time of day, with the day set from the file name time on the
       first frame and advanced whenever the time of day wraps past midnight */
    const double tod = frame_time_of_day(frame);
    if (first) {
      if (name_tod >= 0.0) {
        if (tod - name_tod > HALF_DAY)
          day_offset = -SECONDS_PER_DAY;
        else if (name_tod - tod > HALF_DAY)
          day_offset = SECONDS_PER_DAY;
      }
      first = false;
    }
    else if (tod < prev_tod - HALF_DAY) {
      day_offset += SECONDS_PER_DAY;
    }
    prev_tod = tod;

    PhinsRecord current;
    decode_frame(frame, date_d + day_offset + tod, &current);

    /* The pending frame (the one before this in the file) is a spike when its
       time is more than SPIKE_TOLERANCE later than both of its neighbours in
       the file: its stamp is wrong and the frame is dropped. Otherwise it goes
       into the time-ordered window. */
    if (have_pending) {
      if (have_before && pending.time_d > before_time_d + SPIKE_TOLERANCE &&
          pending.time_d > current.time_d + SPIKE_TOLERANCE) {
        out.nspike++;
        if (verbose >= 2)
          fprintf(stderr, "Dropping frame with time %.6f: later than both neighbours (%.6f, %.6f)\n", pending.time_d,
                  before_time_d, current.time_d);
      }
      else {
        window_insert(&window, pending, &out);
        before_time_d = pending.time_d;
        have_before = true;
        window_flush(ofp, &window, pending.time_d - REORDER_WINDOW, verbose, &out);
      }
    }
    pending = current;
    have_pending = true;

    nhave = fread(frame, 1, PHINS_FRAME_SIZE, ifp);
  }
  if (have_pending)
    window_insert(&window, pending, &out);
  window_flush(ofp, &window, HUGE_VAL, verbose, &out);
  if (nhave > 0)
    nskipped_bytes += (long)nhave;

  fclose(ifp);
  fclose(ofp);

  if (nskipped_bytes > 0)
    fprintf(stderr, "%s: %ld bytes outside valid frames skipped (%ld places)\n", program_name, nskipped_bytes,
            nresync);
  if (out.nspike > 0)
    fprintf(stderr, "%s: %ld frames dropped: time stamp more than %.3f s later than both neighbours\n", program_name,
            out.nspike, SPIKE_TOLERANCE);
  if (out.nlate > 0)
    fprintf(stderr, "%s: %ld frames dropped: time stamp more than %.1f s out of order\n", program_name, out.nlate,
            REORDER_WINDOW);
  if (out.nduplicate > 0)
    fprintf(stderr, "%s: %ld frames dropped: same time stamp as the frame before\n", program_name, out.nduplicate);
  if (nday_nonzero > 0)
    fprintf(stderr, "%s: %ld frames have a nonzero day byte (not used; the date comes from %s)\n", program_name,
            nday_nonzero, strlen(date_arg) > 0 ? "--date" : "the file name");
  if (out.nwritten == 0)
    fprintf(stderr, "%s: no valid PHINS frames found in <%s>\n", program_name, input_file);

  if (verbose >= 1) {
    fprintf(stderr, "\nValid frames:     %ld\n", nframes);
    fprintf(stderr, "Frames reordered: %ld\n", out.nreordered);
    fprintf(stderr, "Records written:  %ld\n", out.nwritten);
    fprintf(stderr, "Gaps over 0.1 s:  %ld\n", out.ngaps);
    if (out.nwritten > 0) {
      char start[64];
      char end[64];
      mb_get_date_string(verbose, out.first_time_d, start);
      mb_get_date_string(verbose, out.last_time_d, end);
      fprintf(stderr, "Time span:        %s to %s (%.2f s)\n", start, end, out.last_time_d - out.first_time_d);
    }
  }

  exit(out.nwritten > 0 ? MB_ERROR_NO_ERROR : MB_ERROR_BAD_DATA);
}
/*--------------------------------------------------------------------*/
