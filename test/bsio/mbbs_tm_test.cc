#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "mbbs_test_helpers.h"

#include <gtest/gtest.h>

namespace {

class MbbsTmTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const char *tz = std::getenv("TZ");
    if (tz != nullptr) {
      had_tz_ = true;
      saved_tz_ = tz;
    }
  }
  void TearDown() override {
    if (had_tz_) {
      setenv("TZ", saved_tz_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
    tzset();
  }
  bool had_tz_ = false;
  std::string saved_tz_;
};

TEST_F(MbbsTmTest, LeapYearRules) {
  struct tm ts{};
  ts.tm_year = 1999 - 1900;
  EXPECT_EQ(mbbs_leapyr(&ts), 0);
  ts.tm_year = 2000 - 1900;
  EXPECT_EQ(mbbs_leapyr(&ts), 1);
  ts.tm_year = 1900 - 1900;
  EXPECT_EQ(mbbs_leapyr(&ts), 0);
  ts.tm_year = 2004 - 1900;
  EXPECT_EQ(mbbs_leapyr(&ts), 1);
  ts.tm_year = 2100 - 1900;
  EXPECT_EQ(mbbs_leapyr(&ts), 0);
}

TEST_F(MbbsTmTest, Cal2JulAndJul2CalRoundTrip) {
  // Non-leap year (2021) and leap year (2020) across all 12 months.
  const int years[] = {2021, 2020};
  const int mdays_nonleap[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  for (int yr : years) {
    int expected_yday = 0;
    for (int m = 0; m < 12; ++m) {
      int md = mdays_nonleap[m] + ((yr == 2020 && m == 1) ? 1 : 0);
      for (int d = 1; d <= md; ++d) {
        struct tm ts{};
        ts.tm_year = yr - 1900;
        ts.tm_mon = m;
        ts.tm_mday = d;
        mbbs_cal2jul(&ts);
        EXPECT_EQ(ts.tm_yday, expected_yday);

        struct tm back{};
        back.tm_year = yr - 1900;
        back.tm_yday = expected_yday;
        mbbs_jul2cal(&back);
        EXPECT_EQ(back.tm_mon, m);
        EXPECT_EQ(back.tm_mday, d);
        ++expected_yday;
      }
    }
  }

  // BUG(BUGS.md): mbbs_jul2cal with tm_yday == 365 in a non-leap year sets tm_mon = 12.
  struct tm nonleap_overflow{};
  nonleap_overflow.tm_year = 2021 - 1900;
  nonleap_overflow.tm_yday = 365;
  mbbs_jul2cal(&nonleap_overflow);
  EXPECT_EQ(nonleap_overflow.tm_mon, 12);
}

TEST_F(MbbsTmTest, SetGmtTzAndRstTz) {
  // 1. TZ initially unset -> sets TZ=GMT, mbbs_rsttz leaves TZ="".
  unsetenv("TZ");
  EXPECT_EQ(mbbs_setgmttz(), BS_SUCCESS);
  EXPECT_STREQ(std::getenv("TZ"), "GMT");
  EXPECT_EQ(mbbs_rsttz(42), 42);
  EXPECT_STREQ(std::getenv("TZ"), "");

  // 2. TZ already GMT -> no-op.
  setenv("TZ", "GMT", 1);
  EXPECT_EQ(mbbs_setgmttz(), BS_SUCCESS);
  EXPECT_EQ(mbbs_rsttz(7), 7);
  EXPECT_STREQ(std::getenv("TZ"), "GMT");

  // 3. TZ non-GMT -> switches to GMT and restores original value.
  setenv("TZ", "PST8PDT", 1);
  EXPECT_EQ(mbbs_setgmttz(), BS_SUCCESS);
  EXPECT_STREQ(std::getenv("TZ"), "GMT");
  EXPECT_EQ(mbbs_rsttz(BS_SUCCESS), BS_SUCCESS);
  EXPECT_STREQ(std::getenv("TZ"), "PST8PDT");
}

TEST_F(MbbsTmTest, TmparseInvalidArgumentsAndSyntax) {
  double dtm = -1.0;

  // Invalid mode.
  char s_ok[] = "2020/01/02";
  EXPECT_EQ(mbbs_tmparse(s_ok, 99, &dtm), BS_BADARG);

  // Null, empty, and overlength strings.
  EXPECT_EQ(mbbs_tmparse(nullptr, TM_CALENDAR, &dtm), BS_BADARG);
  char s_empty[] = "";
  EXPECT_EQ(mbbs_tmparse(s_empty, TM_CALENDAR, &dtm), BS_BADARG);
  char too_long[TM_MAXSTRLEN + 2];
  std::memset(too_long, '1', TM_MAXSTRLEN + 1);
  too_long[TM_MAXSTRLEN + 1] = '\0';
  EXPECT_EQ(mbbs_tmparse(too_long, TM_CALENDAR, &dtm), BS_BADARG);

  // Exactly TM_MAXSTRLEN (valid boundary with leading delimiters).
  char exact_len[TM_MAXSTRLEN + 1];
  std::memset(exact_len, ' ', TM_MAXSTRLEN - 10);
  std::memcpy(exact_len + TM_MAXSTRLEN - 10, "2020/01/02", 11);
  EXPECT_EQ(mbbs_tmparsegmttz(exact_len, TM_CALENDAR, &dtm), BS_SUCCESS);

  // Delimiters only, bad year tokens, and signed-int overflow year wrapping < 0.
  char s_delim[] = ":/- ";
  EXPECT_EQ(mbbs_tmparsegmttz(s_delim, TM_CALENDAR, &dtm), BS_BADARG);
  char s_yr_alpha[] = "abc/01/02";
  EXPECT_EQ(mbbs_tmparsegmttz(s_yr_alpha, TM_CALENDAR, &dtm), BS_BADARG);
  char s_yr_trail[] = "2020x/01/02";
  EXPECT_EQ(mbbs_tmparsegmttz(s_yr_trail, TM_CALENDAR, &dtm), BS_BADARG);
  // BUG(BUGS.md): strtol() cast to (int) wraps 2147483648 to INT_MIN (< 0) instead of checking ERANGE.
  char s_yr_overflow[] = "2147483648/01/02";
  EXPECT_EQ(mbbs_tmparsegmttz(s_yr_overflow, TM_CALENDAR, &dtm), BS_BADARG);
}

TEST_F(MbbsTmTest, TmparseTwoDigitYearsAndPartialFields) {
  double dtm = 0.0;

  // Year < 50 -> 2000+year; Year >= 50 -> 1900+year; Year-only defaults to Jan 1 00:00:00.
  char s_2024[] = "24";
  EXPECT_EQ(mbbs_tmparse(s_2024, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 1704067200.0);  // 2024-01-01T00:00:00Z

  char s_1995[] = "95";
  EXPECT_EQ(mbbs_tmparsegmttz(s_1995, TM_JULIAN, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 788918400.0);  // 1995-01-01T00:00:00Z

  char s_1970[] = "1970";
  EXPECT_EQ(mbbs_tmparsegmttz(s_1970, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 0.0);

  // Calendar month-only -> day 1 00:00:00.
  char s_mon_only[] = "1970/02";
  EXPECT_EQ(mbbs_tmparsegmttz(s_mon_only, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 31.0 * 86400.0);

  // Calendar day-only -> 00:00:00.
  char s_day_only[] = "1970/01/03";
  EXPECT_EQ(mbbs_tmparsegmttz(s_day_only, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 2.0 * 86400.0);

  // Hour-only -> :00:00.
  char s_hr_only[] = "1970/01/01 05";
  EXPECT_EQ(mbbs_tmparsegmttz(s_hr_only, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 5.0 * 3600.0);

  // Hour + minute -> :00.
  char s_min_only[] = "1970/01/01 05:10";
  EXPECT_EQ(mbbs_tmparsegmttz(s_min_only, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 5.0 * 3600.0 + 10.0 * 60.0);

  // Full timestamp with fractional seconds and mixed separators.
  char s_full[] = "2020-02/29 12:30:45.25";
  EXPECT_EQ(mbbs_tmparsegmttz(s_full, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 1582979445.25);

  // Julian mode with day 60 in leap year (Feb 29) and non-leap year (Mar 1).
  char s_jul_leap[] = "2020/60-12:30:45.5";
  EXPECT_EQ(mbbs_tmparsegmttz(s_jul_leap, TM_JULIAN, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 1582979445.5);

  char s_jul_nonleap[] = "2021/60";
  EXPECT_EQ(mbbs_tmparsegmttz(s_jul_nonleap, TM_JULIAN, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 1614556800.0);  // 2021-03-01T00:00:00Z
}

TEST_F(MbbsTmTest, TmparseFieldRangeAndParseErrors) {
  setenv("TZ", "GMT", 1);
  double dtm = 0.0;

  // Julian errors.
  char j_bad[] = "2020/abc";
  EXPECT_EQ(mbbs_tmparsegmttz(j_bad, TM_JULIAN, &dtm), BS_BADARG);
  char j_low[] = "2020/0";
  EXPECT_EQ(mbbs_tmparsegmttz(j_low, TM_JULIAN, &dtm), BS_BADARG);
  char j_high[] = "2020/367";
  EXPECT_EQ(mbbs_tmparsegmttz(j_high, TM_JULIAN, &dtm), BS_BADARG);

  // Calendar month errors.
  char m_bad[] = "2020/ab/01";
  EXPECT_EQ(mbbs_tmparsegmttz(m_bad, TM_CALENDAR, &dtm), BS_BADARG);
  char m_low[] = "2020/0/01";
  EXPECT_EQ(mbbs_tmparsegmttz(m_low, TM_CALENDAR, &dtm), BS_BADARG);
  char m_high[] = "2020/13/01";
  EXPECT_EQ(mbbs_tmparsegmttz(m_high, TM_CALENDAR, &dtm), BS_BADARG);

  // Calendar day errors.
  char d_bad[] = "2020/01/ab";
  EXPECT_EQ(mbbs_tmparsegmttz(d_bad, TM_CALENDAR, &dtm), BS_BADARG);
  char d_low[] = "2020/01/0";
  EXPECT_EQ(mbbs_tmparsegmttz(d_low, TM_CALENDAR, &dtm), BS_BADARG);
  char d_high[] = "2020/01/32";
  EXPECT_EQ(mbbs_tmparsegmttz(d_high, TM_CALENDAR, &dtm), BS_BADARG);

  // Hour errors.
  char h_bad[] = "2020/01/01 ab";
  EXPECT_EQ(mbbs_tmparsegmttz(h_bad, TM_CALENDAR, &dtm), BS_BADARG);
  char h_high[] = "2020/01/01 24";
  EXPECT_EQ(mbbs_tmparsegmttz(h_high, TM_CALENDAR, &dtm), BS_BADARG);

  // Minute errors.
  char min_bad[] = "2020/01/01 12:ab";
  EXPECT_EQ(mbbs_tmparsegmttz(min_bad, TM_CALENDAR, &dtm), BS_BADARG);
  char min_high[] = "2020/01/01 12:60";
  EXPECT_EQ(mbbs_tmparsegmttz(min_high, TM_CALENDAR, &dtm), BS_BADARG);

  // Second errors.
  char sec_bad[] = "2020/01/01 12:30:ab";
  EXPECT_EQ(mbbs_tmparsegmttz(sec_bad, TM_CALENDAR, &dtm), BS_BADARG);
  char sec_high[] = "2020/01/01 12:30:60.0";
  EXPECT_EQ(mbbs_tmparsegmttz(sec_high, TM_CALENDAR, &dtm), BS_BADARG);
  char sec_low[] = "2020/01/01 12:30:-1";  // wait: '-' splits; use non-delim or check strtod?
  // Wait: '-' is a delimiter in strtok_r(":/- "), so "-1" becomes "1"! Test via trailing junk instead.
  EXPECT_EQ(mbbs_tmparsegmttz(sec_low, TM_CALENDAR, &dtm), BS_SUCCESS);

  // BUG(BUGS.md): mbbs_tmparse treats mktime() == (time_t)-1 unconditionally as failure,
  // rejecting valid pre-1970 timestamps like 1969/12/31 23:59:59.
  char pre_epoch[] = "1969/12/31 23:59:59";
  EXPECT_EQ(mbbs_tmparsegmttz(pre_epoch, TM_CALENDAR, &dtm), BS_FAILURE);
}

// Non-GMT timezone path in mbbs_tmparse exercises calloc + putenv + mbbs_rsttz.
// BUG(BUGS.md): Repeated calls leak static tm_oldtzval / tm_newtzval allocations.
TEST_F(MbbsTmTest, TmparseRestoresNonGmtTimezone) {
  setenv("TZ", "EST5EDT", 1);
  double dtm = 0.0;
  char ts[] = "2022/07/04 00:00:00";
  EXPECT_EQ(mbbs_tmparse(ts, TM_CALENDAR, &dtm), BS_SUCCESS);
  EXPECT_DOUBLE_EQ(dtm, 1656892800.0);
  EXPECT_STREQ(std::getenv("TZ"), "EST5EDT");
}

}  // namespace
