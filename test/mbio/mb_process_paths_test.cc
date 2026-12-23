// See README file for copying and redistribution conditions.

// Tests of file paths with blanks in parameter files (mb_pr_readpar,
// mb_pr_writepar, mb_pr_get_ofile), in datalists (mb_datalist_read3,
// mb_datalist_scan) and of mb_shell_quote(), on synthetic files in a
// temporary folder whose name contains blanks.

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "mbio/mb_define.h"
#include "mbio/mb_process.h"
#include "mbio/mb_status.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace {

namespace fs = std::filesystem;

// A folder with blanks in its name, removed again by the destructor.
class BlankFolder {
 public:
  BlankFolder() {
    // canonical, because mbio shortens paths such as a/../b
    dir_ = fs::weakly_canonical(fs::temp_directory_path()) / ("mb process paths " + std::to_string(static_cast<long>(::time(nullptr))))
           / "sub dir";
    fs::create_directories(dir_);
  }
  ~BlankFolder() {
    std::error_code ec;
    fs::remove_all(dir_.parent_path(), ec);
  }
  // forward slashes on every platform, as MB-System writes paths
  std::string path(const std::string &name) const { return (dir_ / name).generic_string(); }

 private:
  fs::path dir_;
};

TEST(MbProcessPathsTest, ShellQuote) {
  char out[64];
#ifdef _WIN32
  EXPECT_STREQ("\"a b/c.mb88\"", mb_shell_quote("a b/c.mb88", out, sizeof(out)));
  EXPECT_EQ(nullptr, mb_shell_quote("a\"b", out, sizeof(out)));
  EXPECT_STREQ("\"it's\"", mb_shell_quote("it's", out, sizeof(out)));
#else
  EXPECT_STREQ("'a b/c.mb88'", mb_shell_quote("a b/c.mb88", out, sizeof(out)));
  EXPECT_STREQ("'it'\\''s'", mb_shell_quote("it's", out, sizeof(out)));
#endif
  EXPECT_STREQ(nullptr, mb_shell_quote(nullptr, out, sizeof(out)));
  // exactly fits: two quotes, four characters and the terminating null
  EXPECT_NE(nullptr, mb_shell_quote("abcd", out, 7));
  EXPECT_EQ(nullptr, mb_shell_quote("abcd", out, 6));
  EXPECT_EQ(nullptr, mb_shell_quote("", out, 2));
}

TEST(MbProcessPathsTest, ReadParPathsWithBlanks) {
  BlankFolder folder;
  const std::string data = folder.path("survey line.mb88");
  const std::string nav = folder.path("nav file.txt");
  const std::string svp = folder.path("sound speed.svp");
  const std::string out = folder.path("survey line p.mb88");
  {
    std::ofstream par(data + ".par", std::ios::binary);
    par << "## MB-System processing parameter file\n"
        << "FORMAT 88\n"
        << "OUTFILE " << out << "\n"
        << "NAVFILE " << nav << "   \r\n"  // trailing blanks and a DOS line end
        << "SVPFILE\t" << svp << "\n"
        << "EDITSAVEFILE\n";  // a keyword without a value
  }
  struct mb_process_struct process;
  char file[MB_PATH_MAXLINE];
  snprintf(file, sizeof(file), "%s", data.c_str());
  int error = MB_ERROR_NO_ERROR;
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, file, false, &process, &error));
  EXPECT_STREQ(out.c_str(), process.mbp_ofile);
  EXPECT_STREQ(nav.c_str(), process.mbp_navfile);
  EXPECT_STREQ(svp.c_str(), process.mbp_svpfile);
  EXPECT_STREQ("", process.mbp_editfile);
  EXPECT_EQ(MBP_NAV_ON, process.mbp_nav_mode);

  int ofile_specified = false;
  char ofile[MB_PATH_MAXLINE];
  ASSERT_EQ(MB_SUCCESS, mb_pr_get_ofile(0, file, &ofile_specified, ofile, &error));
  EXPECT_TRUE(ofile_specified);
  EXPECT_STREQ(out.c_str(), ofile);
}

TEST(MbProcessPathsTest, WriteAndReadParRoundTrip) {
  BlankFolder folder;
  const std::string data = folder.path("survey line.mb88");
  const std::string tide = folder.path("tide model.txt");
  const std::string edit = folder.path("survey line.mb88.esf");
  char file[MB_PATH_MAXLINE];
  snprintf(file, sizeof(file), "%s", data.c_str());

  struct mb_process_struct process;
  int error = MB_ERROR_NO_ERROR;
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, file, false, &process, &error));
  process.mbp_format_specified = true;
  process.mbp_format = 88;
  process.mbp_tide_mode = MBP_TIDE_ON;
  snprintf(process.mbp_tidefile, sizeof(process.mbp_tidefile), "%s", tide.c_str());
  process.mbp_edit_mode = MBP_EDIT_ON;
  snprintf(process.mbp_editfile, sizeof(process.mbp_editfile), "%s", edit.c_str());
  ASSERT_EQ(MB_SUCCESS, mb_pr_writepar(0, file, &process, &error));

  struct mb_process_struct back;
  ASSERT_EQ(MB_SUCCESS, mb_pr_readpar(0, file, false, &back, &error));
  EXPECT_STREQ(data.c_str(), back.mbp_ifile);
  EXPECT_STREQ(tide.c_str(), back.mbp_tidefile);
  EXPECT_STREQ(edit.c_str(), back.mbp_editfile);
  EXPECT_EQ(MBP_TIDE_ON, back.mbp_tide_mode);
  EXPECT_EQ(MBP_EDIT_ON, back.mbp_edit_mode);
}

TEST(MbDatalistPathsTest, ReadEntriesWithBlanks) {
  BlankFolder folder;
  fs::create_directories(folder.path("leg 2"));
  for (const char *name : {"line 88 a.mb88", "line 88 a.mb88.nav", "leg 2/line 1.mb89", "plain.mb88"})
    std::ofstream(folder.path(name)) << "x";
  const std::string nav = folder.path("line 88 a.mb88.nav");
  std::ofstream(folder.path("top.mb-1")) << "A:line 88 a.mb88 88 1.0 " << nav << "\n"
                                         << "leg 2/my list.mb-1 -1 3.0\n"
                                         << "plain.mb88 88 2.0 remark\n";
  std::ofstream(folder.path("leg 2/my list.mb-1")) << "missing line.mb89 89\n"
                                                   << "R:line 1.mb89 89 1.0\n";

  void *datalist = nullptr;
  mb_path path;
  mb_path ppath;
  mb_path apath;
  mb_path dpath;
  snprintf(path, sizeof(path), "%s", folder.path("top.mb-1").c_str());
  int pstatus = 0;
  int astatus = 0;
  int format = 0;
  double weight = 0.0;
  int error = MB_ERROR_NO_ERROR;
  ASSERT_EQ(MB_SUCCESS, mb_datalist_open(0, &datalist, path, MB_DATALIST_LOOK_NO, &error));
  const auto read = [&] {
    return mb_datalist_read3(0, datalist, &pstatus, path, ppath, &astatus, apath, dpath, &format, &weight, &error);
  };

  ASSERT_EQ(MB_SUCCESS, read());
  EXPECT_EQ(folder.path("line 88 a.mb88"), path);
  EXPECT_EQ(88, format);
  EXPECT_EQ(MB_ALTNAV_USE, astatus);
  EXPECT_EQ(nav, apath);

  ASSERT_EQ(MB_SUCCESS, read());
  EXPECT_EQ(folder.path("leg 2/line 1.mb89"), path);
  EXPECT_EQ(folder.path("leg 2/my list.mb-1"), dpath);
  EXPECT_EQ(89, format);
  EXPECT_EQ(1.0, weight);

  ASSERT_EQ(MB_SUCCESS, read());
  EXPECT_EQ(folder.path("plain.mb88"), path);
  EXPECT_EQ(88, format);
  EXPECT_EQ(2.0, weight);

  EXPECT_EQ(MB_FAILURE, read());
  EXPECT_EQ(MB_SUCCESS, mb_datalist_close(0, &datalist, &error));
}

TEST(MbDatalistPathsTest, ScanEntries) {
  BlankFolder folder;
  std::ofstream(folder.path("line 1.mb88")) << "x";
  const std::string list = folder.path("list.mb-1");
  mb_path path;
  int format = 0;
  double weight = 0.0;
  const auto scan = [&](const char *line) {
    path[0] = '\0';
    return mb_datalist_scan(0, list.c_str(), line, path, &format, &weight, nullptr);
  };

  EXPECT_EQ(1, scan("line 1.mb88\n"));
  EXPECT_STREQ("line 1.mb88", path);
  EXPECT_EQ(2, scan("  line 1.mb88\t88 \r\n"));
  EXPECT_STREQ("line 1.mb88", path);
  EXPECT_EQ(88, format);
  EXPECT_EQ(3, scan("line 1.mb88 88 2.5 remark\n"));
  EXPECT_STREQ("line 1.mb88", path);
  EXPECT_EQ(2.5, weight);

  // the path of a missing file ends before the format
  EXPECT_EQ(3, scan("line 2.mb89 89 1.5\n"));
  EXPECT_STREQ("line 2.mb89", path);
  EXPECT_EQ(89, format);
  EXPECT_EQ(1.5, weight);
  EXPECT_EQ(3, scan("missing.mb88 88 2.5 remark\n"));
  EXPECT_STREQ("missing.mb88", path);
  EXPECT_GT(1, scan("\n"));
}

}  // namespace
