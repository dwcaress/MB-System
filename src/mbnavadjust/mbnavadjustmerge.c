/*--------------------------------------------------------------------
 *    The MB-system:  mbnavadjustmerge.c  4/14/2014
 *
 *    Copyright (c) 2014-2025 by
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
 * Mbnavadjustmerge merges two existing mbnavadjust projects. The result
 * can be to add one project to another or to create a new, third project
 * combining the two source projects.
 *
 * Author:  D. W. Caress
 * Date:  April 14, 2014
 */

#include <getopt.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mb_aux.h"
#include "mb_define.h"
#include "mb_process.h"
#include "mb_status.h"

/* One shell word for system(): the text quoted, or the text itself if it
   cannot be quoted (as before quoting was added) */
static const char *shell_word(const char *text, char *out, size_t size) {
  return mb_shell_quote(text, out, size) != NULL ? out : text;
}
#include "mbnavadjust_io.h"
#include "mbnavadjust_core.h"

#define MBNAVADJUSTMERGE_MODE_NONE 0
#define MBNAVADJUSTMERGE_MODE_ADD 1
#define MBNAVADJUSTMERGE_MODE_MERGE 2
#define MBNAVADJUSTMERGE_MODE_COPY 3
#define MBNAVADJUSTMERGE_MODE_MODIFY 4
#define MBNAVADJUSTMERGE_MODE_TRIANGULATE 5
#define MBNAVADJUSTMERGE_MODE_CREATE 6
#define NUMBER_MODS_MAX 1000
#define MOD_MODE_NONE 0
#define MOD_MODE_SET_GLOBAL_TIE 1
#define MOD_MODE_SET_GLOBAL_TIE_RELATIVE 2
#define MOD_MODE_SET_GLOBAL_TIE_XYZ 3
#define MOD_MODE_SET_GLOBAL_TIE_XY 4
#define MOD_MODE_SET_GLOBAL_TIE_Z 5
#define MOD_MODE_SET_ALL_GLOBAL_TIES_XYZ 6
#define MOD_MODE_SET_ALL_GLOBAL_TIES_XY 7
#define MOD_MODE_SET_ALL_GLOBAL_TIES_Z 8
#define MOD_MODE_UNSET_GLOBAL_TIE 9
#define MOD_MODE_UNSET_ALL_GLOBAL_TIES 10
#define MOD_MODE_SHIFT_GLOBAL_TIE 11
#define MOD_MODE_SHIFT_ALL_GLOBAL_TIES 12
#define MOD_MODE_ADD_CROSSING 13
#define MOD_MODE_SET_TIE_VALUES_ALL 14
#define MOD_MODE_SET_TIE_VALUES_XYZ 15
#define MOD_MODE_SET_TIE_VALUES_Z 16
#define MOD_MODE_SET_TIE_XYZ 17
#define MOD_MODE_SET_TIE_XY 18
#define MOD_MODE_SET_TIE_Z 19
#define MOD_MODE_SET_TIES_XYZ_ALL 20
#define MOD_MODE_SET_TIES_XY_ALL 21
#define MOD_MODE_SET_TIES_Z_ALL 22
#define MOD_MODE_SET_TIES_XYZ_FILE 23
#define MOD_MODE_SET_TIES_XY_FILE 24
#define MOD_MODE_SET_TIES_Z_FILE 25
#define MOD_MODE_SET_TIES_XYZ_SURVEY 26
#define MOD_MODE_SET_TIES_XY_SURVEY 27
#define MOD_MODE_SET_TIES_Z_SURVEY 28
#define MOD_MODE_SET_TIES_XYZ_BYSURVEY 29
#define MOD_MODE_SET_TIES_XY_BYSURVEY 30
#define MOD_MODE_SET_TIES_Z_BYSURVEY 31
#define MOD_MODE_SET_TIES_XYZ_BLOCK 32
#define MOD_MODE_SET_TIES_XY_BLOCK 33
#define MOD_MODE_SET_TIES_Z_BLOCK 34
#define MOD_MODE_SET_TIES_ZOFFSET_BLOCK 35
#define MOD_MODE_SET_TIES_XY_BY_TIME 36
#define MOD_MODE_UNSET_TIE 37
#define MOD_MODE_UNSET_TIES_FILE 38
#define MOD_MODE_UNSET_TIES_SURVEY 39
#define MOD_MODE_UNSET_TIES_BYSURVEY 40
#define MOD_MODE_UNSET_TIES_BLOCK 41
#define MOD_MODE_UNSET_TIES_ALL 42
#define MOD_MODE_SKIP_UNSET_CROSSINGS 43
#define MOD_MODE_UNSET_SKIPPED_CROSSINGS 44
#define MOD_MODE_UNSET_SKIPPED_CROSSINGS_BLOCK 45
#define MOD_MODE_UNSET_SKIPPED_CROSSINGS_BETWEEN_SURVEYS 46
#define MOD_MODE_INSERT_DISCONTINUITY 47
#define MOD_MODE_REMOVE_DISCONTINUITY 48
#define MOD_MODE_MERGE_SURVEYS 49
#define MOD_MODE_UPDATE_FILE 50
#define MOD_MODE_UPDATE_SURVEY 51
#define MOD_MODE_UPDATE_ALL_FILES 52
#define MOD_MODE_TRIANGULATE 53
#define MOD_MODE_TRIANGULATE_SECTION 54
#define MOD_MODE_UNSET_SHORT_SECTION_TIES 55
#define MOD_MODE_SKIP_SHORT_SECTION_CROSSINGS 56
#define MOD_MODE_REMOVE_SHORT_SECTIONS 57
#define MOD_MODE_REMOVE_FILE 58
#define MOD_MODE_REMAKE_MB166_FILES 59
#define MOD_MODE_FIX_SENSORDEPTH 60
#define MOD_MODE_IMPORT_DATA 61
#define MOD_MODE_FIND_CROSSINGS 62
#define MOD_MODE_AUTOPICK 64
#define MOD_MODE_INVERT_NAVIGATION 65
#define MOD_MODE_UPDATE_GRIDS 66
#define MOD_MODE_APPLY_NAVIGATION 67
#define MOD_MODE_REMOVE_SURVEY 68
#define IMPORT_NONE 0
#define IMPORT_TIE 1
#define IMPORT_GLOBALTIE 2
#define TRIANGULATE_NONE 0
#define TRIANGULATE_NEW 1
#define TRIANGULATE_ALL 2

struct mbnavadjust_mod {
  int mode;
  int survey1;
  int file1;
  int section1;
  int snav1;
  int survey2;
  int file2;
  int section2;
  int snav2;
  double xoffset;
  double yoffset;
  double zoffset;
  double xsigma;
  double ysigma;
  double zsigma;
  double dt;
  mb_path path1;    /* MOD_MODE_IMPORT_DATA: path to swath file or datalist */
  int format1;      /* MOD_MODE_IMPORT_DATA: mbio format, -1 = datalist */
  bool flag1;       /* MOD_MODE_IMPORT_DATA: import all files as a single new survey */
};

static char program_name[] = "mbnavadjustmerge";
static char help_message[] = "mbnavadjustmerge merges two existing mbnavadjust projects.\n";
static char usage_message[] =
    "mbnavadjustmerge --input=project_path \n"
    "\t[--input=project_path\n"
    "\t--output=project_path\n"
    "\t--create-project=project_path\n"
    "\t--section-length=km\n"
    "\t--section-soundings=count\n"
    "\t--contour-interval=meters\n"
    "\t--color-interval=meters\n"
    "\t--tick-interval=meters\n"
    "\t--label-interval=meters\n"
    "\t--decimation=value\n"
    "\t--smoothing=value\n"
    "\t--zoffsetwidth=meters\n"
    "\t--import=path[:format]\n"
    "\t--import-as-survey=path[:format]\n"
    "\t--find-crossings\n"
    "\t--autopick\n"
    "\t--autopick-horizontal\n"
    "\t--autopick-crossing-type=all|mediocre|good|better|true\n"
    "\t--autopick-scope=all|survey|withsurvey|block|file|withfile|withsection\n"
    "\t--autopick-survey=survey\n"
    "\t--autopick-survey2=survey\n"
    "\t--autopick-file=file\n"
    "\t--autopick-section=section\n"
    "\t--autopick-overlap-threshold=percent\n"
    "\t--invert-navigation\n"
    "\t--update-grids\n"
    "\t--apply-navigation\n"
    "\t--set-global-tie=file:section[:snav]/xoffset/yoffset/zoffset[/xsigma/ysigma/zsigma]\n"
    "\t--set-global-tie-relative=file:section[:snav]/xoffset/yoffset/zoffset[/xsigma/ysigma/zsigma]\n"
    "\t--set-global-tie-xyz=file:section[:snav]\n"
    "\t--set-global-tie-xyonly=file:section[:snav]\n"
    "\t--set-global-tie-zonly=file:section[:snav]\n"
    "\t--set-all-global-ties-xyz\n"
    "\t--set-all-global-ties-xyonly\n"
    "\t--set-all-global-ties-zonly\n"
    "\t--unset-global-tie=file:section\n"
    "\t--unset-all-global-ties\n"
    "\t--shift-global-tie=file:section/shiftx/shifty/shiftz\n"
    "\t--shift-all-global-ties=shiftx/shifty/shiftz\n"
    "\t--add-crossing=file1:section1/file2:section2\n"
    "\t--set-tie=file1/file2/xoffset/yoffset/zoffset\n"
    "\t--set-tie=file1:section1/file2:section2/xoffset/yoffset/zoffset\n"
    "\t--set-tie=file1:section1/file2:section2/xoffset/yoffset/zoffset/xsigma/ysigma/zsigma\n"
    "\t--set-tie-xyz=file1:section1/file2:section2\n"
    "\t--set-tie-xyonly=file1:section1/file2:section2\n"
    "\t--set-tie-zonly=file1:section1/file2:section2\n"
    "\t--set-ties-xyz-all\n"
    "\t--set-ties-xyonly-all\n"
    "\t--set-ties-zonly-all\n"
    "\t--set-ties-xyz-with-file=file\n"
    "\t--set-ties-xyonly-with-file=file\n"
    "\t--set-ties-zonly-with-file=file\n"
    "\t--set-ties-xyz-with-survey=survey\n"
    "\t--set-ties-xyonly-with-survey=survey\n"
    "\t--set-ties-zonly-with-survey=survey\n"
    "\t--set-ties-xyz-by-survey=survey\n"
    "\t--set-ties-xyonly-by-survey=survey\n"
    "\t--set-ties-zonly-by-survey=survey\n"
    "\t--set-ties-xyz-by-block=survey1/survey2\n"
    "\t--set-ties-xyonly-by-block=survey1/survey2\n"
    "\t--set-ties-zonly-by-block=survey1/survey2\n"
    "\t--set-ties-zoffset-by-block=survey1/survey2/zoffset\n"
    "\t--set-ties-xyonly-by-time=timethreshold\n"
    "\t--unset-tie=file1:section1/file2:section2\n"
    "\t--unset-ties-with-file=file\n"
    "\t--unset-ties-with-survey=survey\n"
    "\t--unset-ties-by-survey=survey\n"
    "\t--unset-ties-by-block=survey1/survey2\n"
    "\t--unset-all-ties\n"
    "\t--skip-unset-crossings\n"
    "\t--unset-skipped-crossings\n"
    "\t--unset-skipped-crossings-by-block=survey1/survey2\n"
    "\t--unset-skipped-crossings-between-surveys\n"
    "\t--insert-discontinuity=file:section\n"
    "\t--remove-discontinuity=file:section\n"
    "\t--merge-surveys=survey1:survey2\n"
    "\t--update-file=file\n"
    "\t--update-survey=survey\n"
    "\t--update-all-files\n"
    "\t--import-tie-list=file\n"
    "\t--export-tie-list=file\n"
    "\t--triangulate\n"
    "\t--triangulate-all\n"
    "\t--triangulate-scale=scale\n"
    "\t--triangulate-section=file:section\n"
    "\t--unset-short-section-ties=min_length\n"
    "\t--skip-short-section-crossings=min_length\n"
    "\t--remove-short-sections=min_length\n"
    "\t--remove-file=file\n"
    "\t--remove-survey=survey\n"
    "\t--remake-mb166-files\n"
    "\t--fix-sensordepth\n"
    "\t--shift-global-ties=shiftx/shifty\n"
    "\t--verbose --help]\n";

/*--------------------------------------------------------------------*/
/* The last directory separator in a path: '/' and, on Windows, also '\\'. */
static char *mbnavadjustmerge_lastslash(char *path) {
  char *lastslash = strrchr(path, '/');
#ifdef _WIN32
  char *lastbackslash = strrchr(path, '\\');
  if (lastbackslash != NULL && (lastslash == NULL || lastbackslash > lastslash))
    lastslash = lastbackslash;
#endif
  return lastslash;
}
/*--------------------------------------------------------------------*/
/* Floor the uncertainty magnitudes of an active global tie in the same
   way mbnavadjust does when it reads a project or picks a global tie, so
   that a zero sigma cannot produce an infinite inversion weight. */
static void mbnavadjustmerge_floor_globaltie_sigmas(struct mbna_globaltie *globaltie) {
  if (globaltie->status == MBNA_TIE_NONE)
    return;
  if (globaltie->sigmar1 < MBNA_SMALL) {
    globaltie->sigmar1 = MBNA_SMALL;
    globaltie->sigmax1[0] = 1.0;
    globaltie->sigmax1[1] = 0.0;
    globaltie->sigmax1[2] = 0.0;
  }
  if (globaltie->sigmar2 < MBNA_SMALL) {
    globaltie->sigmar2 = MBNA_SMALL;
    globaltie->sigmax2[0] = 0.0;
    globaltie->sigmax2[1] = 1.0;
    globaltie->sigmax2[2] = 0.0;
  }
  if (globaltie->sigmar3 < MBNA_ZSMALL) {
    globaltie->sigmar3 = MBNA_ZSMALL;
    globaltie->sigmax3[0] = 0.0;
    globaltie->sigmax3[1] = 0.0;
    globaltie->sigmax3[2] = 1.0;
  }
}

/*--------------------------------------------------------------------*/
/* Give a global tie whose mode is set without offsets or uncertainties
   (--set-global-tie-xyz/-xyonly/-zonly on a section with no previous
   global tie) the same default uncertainties as --set-global-tie. */
static void mbnavadjustmerge_default_globaltie_sigmas(struct mbna_globaltie *globaltie) {
  if (globaltie->sigmar1 <= 0.0) {
    globaltie->sigmar1 = 10.0;
    globaltie->sigmax1[0] = 1.0;
    globaltie->sigmax1[1] = 0.0;
    globaltie->sigmax1[2] = 0.0;
  }
  if (globaltie->sigmar2 <= 0.0) {
    globaltie->sigmar2 = 10.0;
    globaltie->sigmax2[0] = 0.0;
    globaltie->sigmax2[1] = 1.0;
    globaltie->sigmax2[2] = 0.0;
  }
  if (globaltie->sigmar3 <= 0.0) {
    globaltie->sigmar3 = 0.5;
    globaltie->sigmax3[0] = 0.0;
    globaltie->sigmax3[1] = 0.0;
    globaltie->sigmax3[2] = 1.0;
  }
}

/*--------------------------------------------------------------------*/
/* Unset all ties of a crossing, keeping the project tie and analyzed
   crossing counters and the per-snav tie counts consistent. */
static void mbnavadjustmerge_unset_crossing_ties(struct mbna_project *project, struct mbna_crossing *crossing) {
  if (crossing->num_ties > 0) {
    struct mbna_section *section1 = &project->files[crossing->file_id_1].sections[crossing->section_1];
    struct mbna_section *section2 = &project->files[crossing->file_id_2].sections[crossing->section_2];
    for (int itie = 0; itie < crossing->num_ties; itie++) {
      struct mbna_tie *tie = &crossing->ties[itie];
      if (tie->snav_1 >= 0 && tie->snav_1 < section1->num_snav && section1->snav_num_ties[tie->snav_1] > 0)
        section1->snav_num_ties[tie->snav_1]--;
      if (tie->snav_2 >= 0 && tie->snav_2 < section2->num_snav && section2->snav_num_ties[tie->snav_2] > 0)
        section2->snav_num_ties[tie->snav_2]--;
    }
    project->num_ties = MAX(project->num_ties - crossing->num_ties, 0);
  }
  if (crossing->status != MBNA_CROSSING_STATUS_NONE) {
    if (project->num_crossings_analyzed > 0)
      project->num_crossings_analyzed--;
    if (crossing->truecrossing && project->num_truecrossings_analyzed > 0)
      project->num_truecrossings_analyzed--;
  }
  crossing->status = MBNA_CROSSING_STATUS_NONE;
  crossing->num_ties = 0;
}

/*--------------------------------------------------------------------*/

int main(int argc, char **argv) {
  int verbose = 0;
  int error = MB_ERROR_NO_ERROR;

  bool project_inputbase_set = false;
  mb_path project_inputbase_path = "";
  int project_inputadd_set = false;
  mb_path project_inputadd_path = "";
  bool project_output_set = false;
  mb_path project_output_path = "";
  bool project_create_set = false;
  mb_path project_create_path = "";

  int num_mods = 0;
  struct mbnavadjust_mod mods[NUMBER_MODS_MAX];
  memset(mods, 0, NUMBER_MODS_MAX * sizeof(struct mbnavadjust_mod));

  bool import_tie_list_set = false;
  mb_path import_tie_list_path;
  int export_tie_list_set = false;
  mb_path export_tie_list_path;

  /* project settings changes - applied via MOD_MODE_APPLY_SETTINGS */
  unsigned int settings_mask = 0;
  double set_section_length = 0.20;
  int set_section_soundings = 400000;
  double set_cont_int = 1.0;
  double set_col_int = 5.0;
  double set_tick_int = 5.0;
  double set_label_int = 100000.0;
  int set_decimation = 1;
  double set_smoothing = MBNA_SMOOTHING_DEFAULT;
  double set_zoffsetwidth = 1.0;

  /* autopick parameters - applied via MOD_MODE_AUTOPICK */
  bool do_vertical = false;
  int autopick_crossing_type = MBNA_VIEW_LIST_CROSSINGS;
  int autopick_scope_mode = MBNA_VIEW_MODE_ALL;
  int autopick_survey_select = 0;
  int autopick_survey_select1 = 0;
  int autopick_survey_select2 = 0;
  int autopick_file_select = 0;
  int autopick_section_select = 0;
  double autopick_overlap_threshold = MBNA_MEDIOCREOVERLAP_THRESHOLD;

  int triangulate = TRIANGULATE_NONE;
  double triangle_scale = 0.0;
  double minimum_section_length = 0.0;
  int minimum_section_soundings = 0;

  {
  static struct option options[] = {{"verbose", no_argument, NULL, 0},
                                    {"help", no_argument, NULL, 0},
                                    {"input", required_argument, NULL, 0},
                                    {"output", required_argument, NULL, 0},
                                    {"create-project", required_argument, NULL, 0},
                                    {"section-length", required_argument, NULL, 0},
                                    {"section-soundings", required_argument, NULL, 0},
                                    {"contour-interval", required_argument, NULL, 0},
                                    {"color-interval", required_argument, NULL, 0},
                                    {"tick-interval", required_argument, NULL, 0},
                                    {"label-interval", required_argument, NULL, 0},
                                    {"decimation", required_argument, NULL, 0},
                                    {"smoothing", required_argument, NULL, 0},
                                    {"zoffsetwidth", required_argument, NULL, 0},
                                    {"import", required_argument, NULL, 0},
                                    {"import-as-survey", required_argument, NULL, 0},
                                    {"find-crossings", no_argument, NULL, 0},
                                    {"autopick", no_argument, NULL, 0},
                                    {"autopick-horizontal", no_argument, NULL, 0},
                                    {"autopick-crossing-type", required_argument, NULL, 0},
                                    {"autopick-scope", required_argument, NULL, 0},
                                    {"autopick-survey", required_argument, NULL, 0},
                                    {"autopick-survey2", required_argument, NULL, 0},
                                    {"autopick-file", required_argument, NULL, 0},
                                    {"autopick-section", required_argument, NULL, 0},
                                    {"autopick-overlap-threshold", required_argument, NULL, 0},
                                    {"invert-navigation", no_argument, NULL, 0},
                                    {"update-grids", no_argument, NULL, 0},
                                    {"apply-navigation", no_argument, NULL, 0},
                                    {"set-global-tie", required_argument, NULL, 0},
                                    {"set-global-tie-relative", required_argument, NULL, 0},
                                    {"set-global-tie-xyz", required_argument, NULL, 0},
                                    {"set-global-tie-xyonly", required_argument, NULL, 0},
                                    {"set-global-tie-zonly", required_argument, NULL, 0},
                                    {"set-all-global-ties-xyz", no_argument, NULL, 0},
                                    {"set-all-global-ties-xyonly", no_argument, NULL, 0},
                                    {"set-all-global-ties-zonly", no_argument, NULL, 0},
                                    {"unset-global-tie", required_argument, NULL, 0},
                                    {"unset-all-global-ties", no_argument, NULL, 0},
                                    {"shift-global-tie", required_argument, NULL, 0},
                                    {"shift-all-global-ties", required_argument, NULL, 0},
                                    {"add-crossing", required_argument, NULL, 0},
                                    {"set-tie", required_argument, NULL, 0},
                                    {"set-tie-xyz", required_argument, NULL, 0},
                                    {"set-tie-xyonly", required_argument, NULL, 0},
                                    {"set-tie-zonly", required_argument, NULL, 0},
                                    {"set-ties-xyz-all", no_argument, NULL, 0},
                                    {"set-ties-xyonly-all", no_argument, NULL, 0},
                                    {"set-ties-zonly-all", no_argument, NULL, 0},
                                    {"set-ties-xyz-with-file", required_argument, NULL, 0},
                                    {"set-ties-xyonly-with-file", required_argument, NULL, 0},
                                    {"set-ties-zonly-with-file", required_argument, NULL, 0},
                                    {"set-ties-xyz-with-survey", required_argument, NULL, 0},
                                    {"set-ties-xyonly-with-survey", required_argument, NULL, 0},
                                    {"set-ties-zonly-with-survey", required_argument, NULL, 0},
                                    {"set-ties-xyz-by-survey", required_argument, NULL, 0},
                                    {"set-ties-xyonly-by-survey", required_argument, NULL, 0},
                                    {"set-ties-zonly-by-survey", required_argument, NULL, 0},
                                    {"set-ties-xyz-by-block", required_argument, NULL, 0},
                                    {"set-ties-xyonly-by-block", required_argument, NULL, 0},
                                    {"set-ties-zonly-by-block", required_argument, NULL, 0},
                                    {"set-ties-zoffset-by-block", required_argument, NULL, 0},
                                    {"set-ties-xyonly-by-time", required_argument, NULL, 0},
                                    {"unset-tie", required_argument, NULL, 0},
                                    {"unset-ties-with-file", required_argument, NULL, 0},
                                    {"unset-ties-with-survey", required_argument, NULL, 0},
                                    {"unset-ties-by-survey", required_argument, NULL, 0},
                                    {"unset-ties-by-block", required_argument, NULL, 0},
                                    {"unset-ties-all", required_argument, NULL, 0},
                                    {"unset-all-ties", required_argument, NULL, 0},
                                    {"skip-unset-crossings", no_argument, NULL, 0},
                                    {"unset-skipped-crossings", no_argument, NULL, 0},
                                    {"unset-skipped-crossings-by-block", required_argument, NULL, 0},
                                    {"unset-skipped-crossings-between-surveys", no_argument, NULL, 0},
                                    {"insert-discontinuity", required_argument, NULL, 0},
                                    {"remove-discontinuity", required_argument, NULL, 0},
                                    {"merge-surveys", required_argument, NULL, 0},
                                    {"update-file", required_argument, NULL, 0},
                                    {"update-survey", required_argument, NULL, 0},
                                    {"update-all-files", no_argument, NULL, 0},
                                    {"import-tie-list", required_argument, NULL, 0},
                                    {"export-tie-list", required_argument, NULL, 0},
                                    {"triangulate", no_argument, NULL, 0},
                                    {"triangulate-all", no_argument, NULL, 0},
                                    {"triangulate-section", required_argument, NULL, 0},
                                    {"triangulate-scale", required_argument, NULL, 0},
                                    {"unset-short-section-ties", required_argument, NULL, 0},
                                    {"skip-short-section-crossings", required_argument, NULL, 0},
                                    {"remove-short-sections", required_argument, NULL, 0},
                                    {"remove-file", required_argument, NULL, 0},
                                    {"remove-survey", required_argument, NULL, 0},
                                    {"remake-mb166-files", no_argument, NULL, 0},
                                    {"fix-sensordepth", no_argument, NULL, 0},
                                    {NULL, 0, NULL, 0}};

  int option_index;
  int errflg = 0;
  int c;
  bool help = 0;

  /* process argument list */
  while ((c = getopt_long(argc, argv, "", options, &option_index)) != -1)
    switch (c) {
    /* long options all return c=0 */
    case 0:
      /* verbose */
      if (strcmp("verbose", options[option_index].name) == 0) {
        verbose++;
      }

      /* help */
      else if (strcmp("help", options[option_index].name) == 0) {
        help = true;
      }

      /*-------------------------------------------------------
       * Define input and output projects */

      /* input */
      else if (strcmp("input", options[option_index].name) == 0) {
        if (!project_inputbase_set) {
          snprintf(project_inputbase_path, sizeof(mb_path), "%s", optarg);
          project_inputbase_set = true;
        }
        else if (!project_inputadd_set) {
          snprintf(project_inputadd_path, sizeof(mb_path), "%s", optarg);
          project_inputadd_set = true;
         }
        else {
          fprintf(stderr, "Input projects already set:\n\t%s\n\t%s\nProject %s ignored...\n\n", project_inputbase_path,
                  project_inputadd_path, optarg);
        }
      }

      /* output */
      else if (strcmp("output", options[option_index].name) == 0) {
        if (!project_output_set) {
          snprintf(project_output_path, sizeof(mb_path), "%s", optarg);
          project_output_set = true;
        }
        else {
          fprintf(stderr, "Output project already set:\n\t%s\nProject %s ignored\n\n", project_output_path, optarg);
        }
      }

      /* create-project */
      else if (strcmp("create-project", options[option_index].name) == 0) {
        if (!project_create_set) {
          snprintf(project_create_path, sizeof(mb_path), "%s", optarg);
          project_create_set = true;
        }
        else {
          fprintf(stderr, "Project to create already set:\n\t%s\nProject %s ignored\n\n", project_create_path, optarg);
        }
      }

      /*-------------------------------------------------------
       * project settings - applied to the output project once loaded/created */
      else if (strcmp("section-length", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_section_length) == 1)
          settings_mask |= MBNA_SETTINGS_SECTION_LENGTH;
        else
          fprintf(stderr, "Failure to parse --section-length=%s\n\n", optarg);
      }
      else if (strcmp("section-soundings", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &set_section_soundings) == 1)
          settings_mask |= MBNA_SETTINGS_SECTION_SOUNDINGS;
        else
          fprintf(stderr, "Failure to parse --section-soundings=%s\n\n", optarg);
      }
      else if (strcmp("contour-interval", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_cont_int) == 1)
          settings_mask |= MBNA_SETTINGS_CONT_INT;
        else
          fprintf(stderr, "Failure to parse --contour-interval=%s\n\n", optarg);
      }
      else if (strcmp("color-interval", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_col_int) == 1)
          settings_mask |= MBNA_SETTINGS_COL_INT;
        else
          fprintf(stderr, "Failure to parse --color-interval=%s\n\n", optarg);
      }
      else if (strcmp("tick-interval", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_tick_int) == 1)
          settings_mask |= MBNA_SETTINGS_TICK_INT;
        else
          fprintf(stderr, "Failure to parse --tick-interval=%s\n\n", optarg);
      }
      else if (strcmp("label-interval", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_label_int) == 1)
          settings_mask |= MBNA_SETTINGS_LABEL_INT;
        else
          fprintf(stderr, "Failure to parse --label-interval=%s\n\n", optarg);
      }
      else if (strcmp("decimation", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &set_decimation) == 1)
          settings_mask |= MBNA_SETTINGS_DECIMATION;
        else
          fprintf(stderr, "Failure to parse --decimation=%s\n\n", optarg);
      }
      else if (strcmp("smoothing", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_smoothing) == 1)
          settings_mask |= MBNA_SETTINGS_SMOOTHING;
        else
          fprintf(stderr, "Failure to parse --smoothing=%s\n\n", optarg);
      }
      else if (strcmp("zoffsetwidth", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &set_zoffsetwidth) == 1) {
          /* zoffsetwidth is later used as a divisor (zoff_dz = zoffsetwidth /
              (nzmisfitcalc - 1)) when calculating misfit - a zero or negative
              value would cause a divide-by-zero or nonsensical z search range,
              so reject it here rather than downstream */
          if (set_zoffsetwidth > 0.0) {
            settings_mask |= MBNA_SETTINGS_ZOFFSETWIDTH;
          }
          else {
            fprintf(stderr, "Invalid --zoffsetwidth=%s : value must be > 0 - option ignored\n\n", optarg);
            set_zoffsetwidth = 1.0;
          }
        }
        else
          fprintf(stderr, "Failure to parse --zoffsetwidth=%s\n\n", optarg);
      }

      /*-------------------------------------------------------
       * import swath data (single file or datalist) into the project
          --import=path              (path treated as a datalist)
          --import=path:format       (path treated as a single file of the given mbio format)
          --import-as-survey=...     (same, but forces all imported files into one new survey) */
      else if (strcmp("import", options[option_index].name) == 0
                || strcmp("import-as-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_IMPORT_DATA;
          mods[num_mods].flag1 = (strcmp("import-as-survey", options[option_index].name) == 0);
          char *colon = strrchr(optarg, ':');
          if (colon != NULL && sscanf(colon + 1, "%d", &mods[num_mods].format1) == 1) {
            snprintf(mods[num_mods].path1, sizeof(mb_path), "%.*s", (int)(colon - optarg), optarg);
          }
          else {
            snprintf(mods[num_mods].path1, sizeof(mb_path), "%s", optarg);
            mods[num_mods].format1 = -1;
          }
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--import=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * detect new crossings between previously loaded/imported files */
      else if (strcmp("find-crossings", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_FIND_CROSSINGS;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--find-crossings command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * autopick ties at unanalyzed crossings
          --autopick / --autopick-horizontal run the pick; the
          --autopick-crossing-type/--autopick-scope/--autopick-survey[2]/
          --autopick-file/--autopick-section/--autopick-overlap-threshold
          flags narrow which crossings are considered and may appear in
          any order relative to --autopick[-horizontal] */
      else if (strcmp("autopick", options[option_index].name) == 0
                || strcmp("autopick-horizontal", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_AUTOPICK;
          mods[num_mods].flag1 = (strcmp("autopick", options[option_index].name) == 0);
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--%s command ignored\n\n",
                  options[option_index].name);
        }
      }
      else if (strcmp("autopick-crossing-type", options[option_index].name) == 0) {
        if (strcmp(optarg, "all") == 0)
          autopick_crossing_type = MBNA_VIEW_LIST_CROSSINGS;
        else if (strcmp(optarg, "mediocre") == 0)
          autopick_crossing_type = MBNA_VIEW_LIST_MEDIOCRECROSSINGS;
        else if (strcmp(optarg, "good") == 0)
          autopick_crossing_type = MBNA_VIEW_LIST_GOODCROSSINGS;
        else if (strcmp(optarg, "better") == 0)
          autopick_crossing_type = MBNA_VIEW_LIST_BETTERCROSSINGS;
        else if (strcmp(optarg, "true") == 0)
          autopick_crossing_type = MBNA_VIEW_LIST_TRUECROSSINGS;
        else
          fprintf(stderr, "Unrecognized --autopick-crossing-type=%s (expect all|mediocre|good|better|true)\n\n", optarg);
      }
      else if (strcmp("autopick-scope", options[option_index].name) == 0) {
        if (strcmp(optarg, "all") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_ALL;
        else if (strcmp(optarg, "survey") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_SURVEY;
        else if (strcmp(optarg, "withsurvey") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_WITHSURVEY;
        else if (strcmp(optarg, "block") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_BLOCK;
        else if (strcmp(optarg, "file") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_FILE;
        else if (strcmp(optarg, "withfile") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_WITHFILE;
        else if (strcmp(optarg, "withsection") == 0)
          autopick_scope_mode = MBNA_VIEW_MODE_WITHSECTION;
        else
          fprintf(stderr,
                  "Unrecognized --autopick-scope=%s (expect all|survey|withsurvey|block|file|withfile|withsection)\n\n",
                  optarg);
      }
      else if (strcmp("autopick-survey", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &autopick_survey_select) == 1)
          autopick_survey_select1 = autopick_survey_select;
        else
          fprintf(stderr, "Failure to parse --autopick-survey=%s\n\n", optarg);
      }
      else if (strcmp("autopick-survey2", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &autopick_survey_select2) != 1)
          fprintf(stderr, "Failure to parse --autopick-survey2=%s\n\n", optarg);
      }
      else if (strcmp("autopick-file", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &autopick_file_select) != 1)
          fprintf(stderr, "Failure to parse --autopick-file=%s\n\n", optarg);
      }
      else if (strcmp("autopick-section", options[option_index].name) == 0) {
        if (sscanf(optarg, "%d", &autopick_section_select) != 1)
          fprintf(stderr, "Failure to parse --autopick-section=%s\n\n", optarg);
      }
      else if (strcmp("autopick-overlap-threshold", options[option_index].name) == 0) {
        if (sscanf(optarg, "%lf", &autopick_overlap_threshold) != 1)
          fprintf(stderr, "Failure to parse --autopick-overlap-threshold=%s\n\n", optarg);
      }

      /*-------------------------------------------------------
       * invert the tie/crossing network for a corrected navigation model */
      else if (strcmp("invert-navigation", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_INVERT_NAVIGATION;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--invert-navigation command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * regenerate the project's reference bathymetry grids */
      else if (strcmp("update-grids", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UPDATE_GRIDS;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--update-grids command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * apply the current navigation solution to the swath data files */
      else if (strcmp("apply-navigation", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_APPLY_NAVIGATION;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--apply-navigation command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * set global tie (relative to original or raw navigation)
          --set-global-tie=file:section:snav/xoffset/yoffset/zoffset/xsigma/ysigma/zsigma
          --set-global-tie=file:section/xoffset/yoffset/zoffset/xsigma/ysigma/zsigma
          --set-global-tie=file:section:snav/xoffset/yoffset/zoffset
          --set-global-tie=file:section/xoffset/yoffset/zoffset */
      else if (strcmp("set-global-tie", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d:%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1,
                              &mods[num_mods].section1, &mods[num_mods].snav1, &mods[num_mods].xoffset,
                              &mods[num_mods].yoffset, &mods[num_mods].zoffset, &mods[num_mods].xsigma,
                              &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 9) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE;
            num_mods++;
          }
          else if ((nscan =
                        sscanf(optarg, "%d:%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                               &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset,
                               &mods[num_mods].xsigma, &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 8) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE;
            mods[num_mods].snav1 = 0;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d:%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].snav1, &mods[num_mods].xoffset, &mods[num_mods].yoffset,
                                   &mods[num_mods].zoffset)) == 6) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 0.5;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset)) == 5) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE;
            mods[num_mods].snav1 = 0;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 0.5;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-global-tie=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set global tie (relative to navigation of current inversion model)
          --set-global-tie-relative=file:section:snav/xoffset/yoffset/zoffset/xsigma/ysigma/zsigma
          --set-global-tie-relative=file:section/xoffset/yoffset/zoffset/xsigma/ysigma/zsigma
          --set-global-tie-relative=file:section:snav/xoffset/yoffset/zoffset
          --set-global-tie-relative=file:section/xoffset/yoffset/zoffset */
      else if (strcmp("set-global-tie-relative", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d:%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1,
                              &mods[num_mods].section1, &mods[num_mods].snav1, &mods[num_mods].xoffset,
                              &mods[num_mods].yoffset, &mods[num_mods].zoffset, &mods[num_mods].xsigma,
                              &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 9) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_RELATIVE;
            num_mods++;
          }
          else if ((nscan =
                        sscanf(optarg, "%d:%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                               &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset,
                               &mods[num_mods].xsigma, &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 8) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_RELATIVE;
            mods[num_mods].snav1 = 0;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d:%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].snav1, &mods[num_mods].xoffset, &mods[num_mods].yoffset,
                                   &mods[num_mods].zoffset)) == 6) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_RELATIVE;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 0.5;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset)) == 5) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_RELATIVE;
            mods[num_mods].snav1 = 0;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 0.5;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-global-tie-relative=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie-relative=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set global tie mode
          --set-global-tie-xyz=file:section:snav
          --set-global-tie-xyonly=file:section:snav
          --set-global-tie-zonly=file:section:snav */
      else if (strcmp("set-global-tie-xyz", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].snav1)) == 3) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_XYZ;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].snav1 = 0;
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_XYZ;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-global-tie-xyz=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie-xyz=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("set-global-tie-xyonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].snav1)) == 3) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_XY;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].snav1 = 0;
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_XY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-global-tie-xy=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie-xy=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("set-global-tie-zonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].snav1)) == 3) {
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_Z;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].snav1 = 0;
            mods[num_mods].mode = MOD_MODE_SET_GLOBAL_TIE_Z;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-global-tie-z=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie-z=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set all global ties mode
          --set-all-global-ties-xyz
          --set-all-global-ties-xyonly
          --set-all-global-ties-zonly */
      else if (strcmp("set-all-global-ties-xyz", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_ALL_GLOBAL_TIES_XYZ;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-all-global-ties-xyz command ignored\n\n");
        }
      }
      else if (strcmp("set-all-global-ties-xyonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_ALL_GLOBAL_TIES_XY;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-all-global-ties-xyonly command ignored\n\n");
        }
      }
      else if (strcmp("set-all-global-ties-zonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_ALL_GLOBAL_TIES_Z;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-all-global-ties-zonly command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * unset global ties
          --unset-global-tie=file:section
          --unset-all-global-ties  */
      else if (strcmp("unset-global-tie", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].mode = MOD_MODE_UNSET_GLOBAL_TIE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-global-tie-z=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-all-global-ties", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UNSET_ALL_GLOBAL_TIES;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tunset-all-global-ties command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * shift global ties
          --shift-global-tie=file:section/shiftx/shifty/shiftz
          --shift-all-global-ties=section/shiftx/shifty/shiftz  */
      else if (strcmp("shift-global-tie", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%lf/%lf/%lf", 
                              &mods[num_mods].file1, &mods[num_mods].section1, 
                              &mods[num_mods].xoffset, &mods[num_mods].yoffset, 
                              &mods[num_mods].zoffset)) == 5) {
            mods[num_mods].mode = MOD_MODE_SHIFT_GLOBAL_TIE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --shift-global-tie=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-global-tie=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("shift-all-global-ties", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%lf/%lf/%lf", 
                              &mods[num_mods].xoffset, &mods[num_mods].yoffset, 
                              &mods[num_mods].zoffset)) == 3) {
            mods[num_mods].mode = MOD_MODE_SHIFT_ALL_GLOBAL_TIES;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --shift-all-global-ties=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tunset-all-global-ties command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * add crossing
          --add-crossing=file1:section1/file2:section2 */
      else if (strcmp("add-crossing", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].file2, &mods[num_mods].section2)) == 4) {
            mods[num_mods].mode = MOD_MODE_ADD_CROSSING;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].file1, &mods[num_mods].file2)) == 2) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].mode = MOD_MODE_ADD_CROSSING;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --add-crossing=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--add-crossing=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set tie offset values - add tie if needed
          --set-tie=file1:section1/file2:section2/xoffset/yoffset/zoffset */
      else if (strcmp("set-tie", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1,
                              &mods[num_mods].section1, &mods[num_mods].file2, &mods[num_mods].section2,
                              &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset,
                              &mods[num_mods].xsigma, &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 10) {
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_ALL;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d/%lf/%lf/%lf/%lf/%lf/%lf", &mods[num_mods].file1,
                              &mods[num_mods].file2,
                              &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset,
                              &mods[num_mods].xsigma, &mods[num_mods].ysigma, &mods[num_mods].zsigma)) == 8) {
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_ALL;
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d/%d:%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].file2, &mods[num_mods].section2, &mods[num_mods].xoffset,
                                   &mods[num_mods].yoffset, &mods[num_mods].zoffset)) == 7) {
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 1.0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_XYZ;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d/%lf/%lf/%lf", &mods[num_mods].file1, &mods[num_mods].file2,
                                   &mods[num_mods].xoffset, &mods[num_mods].yoffset, &mods[num_mods].zoffset)) == 5) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 1.0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_XYZ;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d:%d/%d:%d///%lf", &mods[num_mods].file1, &mods[num_mods].section1,
                                   &mods[num_mods].file2, &mods[num_mods].section2, &mods[num_mods].zoffset)) == 5) {
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 1.0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_Z;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d///%lf", &mods[num_mods].file1, &mods[num_mods].file2,
                                   &mods[num_mods].zoffset)) == 3) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].xoffset = 0.0;
            mods[num_mods].yoffset = 0.0;
            mods[num_mods].xsigma = 10.0;
            mods[num_mods].ysigma = 10.0;
            mods[num_mods].zsigma = 1.0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_VALUES_XYZ;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-tie=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-tie=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set tie mode
          --set-tie-xyz=file1:section1/file2:section2
          --set-tie-xyonly=file1:section1/file2:section2
          --set-tie-zonly=file1:section1/file2:section2 */
      else if (strcmp("set-tie-xyz", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].file2, &mods[num_mods].section2)) == 4) {
            mods[num_mods].mode = MOD_MODE_SET_TIE_XYZ;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].file1, &mods[num_mods].file2)) == 2) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_XYZ;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-tie-xyz=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-tie-xyz=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("set-tie-xyonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].file2, &mods[num_mods].section2)) == 4) {
            mods[num_mods].mode = MOD_MODE_SET_TIE_XY;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].file1, &mods[num_mods].file2)) == 2) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_XY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-tie-xy=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-tie-xy=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("set-tie-zonly", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].file2, &mods[num_mods].section2)) == 4) {
            mods[num_mods].mode = MOD_MODE_SET_TIE_Z;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].file1, &mods[num_mods].file2)) == 2) {
            mods[num_mods].section1 = 0;
            mods[num_mods].section2 = 0;
            mods[num_mods].mode = MOD_MODE_SET_TIE_Z;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-tie-z=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-tie-z=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set mode of all ties
          --set-ties-xyz-all
          --set-ties-xyonly-all
          --set-ties-zonly-all */
      else if (strcmp("set-ties-xyz-all", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_TIES_XYZ_ALL;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-all=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyonly-all", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_TIES_XY_ALL;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyonly-all=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyz-all", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SET_TIES_Z_ALL;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-all=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set mode of all ties with a file
          --set-ties-xyz-with-file=file
          --set-ties-xyonly-with-file=file
          --set-ties-zonly-with-file=file */
      else if (strcmp("set-ties-xyz-with-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XYZ_FILE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-with-file=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-file=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyonly-with-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_FILE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyonly-with-file=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyonly-with-file=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyz-with-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_Z_FILE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-with-file=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-file=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set mode of all ties with a survey
          --set-ties-xyz-with-survey=survey
          --set-ties-xyonly-with-survey=survey
          --set-ties-zonly-with-survey=survey */
      else if (strcmp("set-ties-xyz-with-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XYZ_SURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-with-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-survey=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyonly-with-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_SURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyonly-with-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyonly-with-survey=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-zonly-with-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_Z_SURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-zonly-with-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-zonly-with-survey=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set mode of all ties by survey
          --set-ties-xyz-by-survey=survey
          --set-ties-xyonly-by-survey=survey
          --set-ties-zonly-by-survey=survey */
      else if (strcmp("set-ties-xyz-by-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XYZ_BYSURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-by-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyz-by-survey=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyonly-by-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BYSURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyonly-by-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyonly-by-survey=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-zonly-by-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_Z_BYSURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-zonly-by-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-zonly-by-survey=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set mode of all ties between two surveys
          --set-ties-xyz-by-block=survey1/survey2
          --set-ties-xyonly-by-block=survey1/survey2
          --set-ties-zonly-by-block=survey1/survey2 */
      else if (strcmp("set-ties-xyz-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XYZ_BLOCK;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-with-block=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-block=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyonly-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BLOCK;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyonly-with-block=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\t--set-ties-xyonly-with-block=%s command ignored\n\n",
                  optarg);
        }
      }
      else if (strcmp("set-ties-xyz-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_Z_BLOCK;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyz-with-block=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-block=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set zoffset of all ties between two surveys
          --set-ties-zoffset-by-block=survey1/survey2/zoffset */
      else if (strcmp("set-ties-zoffset-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d/%lf", &mods[num_mods].survey1, &mods[num_mods].survey2,
                              &mods[num_mods].zoffset)) == 3) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_ZOFFSET_BLOCK;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-zoffset-with-block=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyz-with-block=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * set all ties between nav points separated by more time than timethreshold to xyonly
          --set-ties-xyonly-by-time=timethreshold[y | d | h | m] */
      else if (strcmp("set-ties-xyonly-by-time", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%lfy", &mods[num_mods].dt)) == 1) {
            mods[num_mods].dt *= MB_SECINYEAR;
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BY_TIME;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%lfd", &mods[num_mods].dt)) == 1) {
            mods[num_mods].dt *= MB_SECINDAY;
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BY_TIME;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%lfh", &mods[num_mods].dt)) == 1) {
            mods[num_mods].dt *= MB_SECINHOUR;
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BY_TIME;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%lfm", &mods[num_mods].dt)) == 1) {
            mods[num_mods].dt *= MB_SECINMINUTE;
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BY_TIME;
            num_mods++;
          }
          else if ((nscan = sscanf(optarg, "%lf", &mods[num_mods].dt)) == 1) {
            mods[num_mods].mode = MOD_MODE_SET_TIES_XY_BY_TIME;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --set-ties-xyonly-by-time=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--set-ties-xyonly-by-time=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * unset ties
          --unset-tie=file1:section1/file2:section2
          --unset-ties-with-file=file
          --unset-ties-with-survey=survey
          --unset-ties-by-survey=survey
          --unset-ties-by-block=survey1/survey2
          --unset-ties-all */
      else if (strcmp("unset-tie", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d/%d:%d", &mods[num_mods].file1, &mods[num_mods].section1,
                              &mods[num_mods].file2, &mods[num_mods].section2)) == 4) {
            mods[num_mods].mode = MOD_MODE_UNSET_TIE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-tie=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-tie=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-ties-with-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_UNSET_TIES_FILE;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-ties-with-file=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-ties-with-file=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-ties-with-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_UNSET_TIES_SURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-ties-with-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-ties-with-survey=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-ties-by-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            mods[num_mods].mode = MOD_MODE_UNSET_TIES_BYSURVEY;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-ties-by-survey=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-ties-by-survey=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-ties-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d",
            &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2) {
            mods[num_mods].mode = MOD_MODE_UNSET_TIES_BLOCK;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --unset-ties-by-block=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-ties-by-block=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("unset-ties-all", options[option_index].name) == 0
        || strcmp("unset-all-ties", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UNSET_TIES_ALL;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--unset-ties-all=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------
       * set all crossings without ties in the input project(s) to be skipped
          --skip-unset-crossings */
      else if (strcmp("skip-unset-crossings", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SKIP_UNSET_CROSSINGS;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tskip-unset-crossings command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * unset all skipped crossings in a specified survey by survey block
          --unset-skipped-crossings
          --unset-skipped-crossings-by-block
          --unset-skipped-crossings-betweeen-surveys */
      else if (strcmp("unset-skipped-crossings", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UNSET_SKIPPED_CROSSINGS;
          num_mods++;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tunset-skipped-crossings command ignored\n\n");
        }
      }
      else if (strcmp("unset-skipped-crossings-by-block", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2
              || (nscan = sscanf(optarg, "%d/%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2) {
            mods[num_mods].mode = MOD_MODE_UNSET_SKIPPED_CROSSINGS_BLOCK;
            num_mods++;
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tunset-skipped-crossings-by-block command ignored\n\n");
        }
      }
      else if (strcmp("unset-skipped-crossings-between-surveys", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UNSET_SKIPPED_CROSSINGS_BETWEEN_SURVEYS;
          num_mods++;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tunset-skipped-crossings-by-block command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * Insert discontinuity immediately before the file and section specified
          --insert-discontinuity */
      else if (strcmp("insert-discontinuity", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].mode = MOD_MODE_INSERT_DISCONTINUITY;
            num_mods++;
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tskip-unset-crossings command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * Remove discontinuity immediately before the file and section specified
          --remove-discontinuity */
      else if (strcmp("remove-discontinuity", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].mode = MOD_MODE_REMOVE_DISCONTINUITY;
            num_mods++;
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tskip-unset-crossings command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * Merge two adjacent surveys into a single survey with a discontinuity
          --merge-surveys */
      else if (strcmp("merge-surveys", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d/%d", &mods[num_mods].survey1, &mods[num_mods].survey2)) == 2
              && mods[num_mods].survey2 == mods[num_mods].survey1 + 1) {
            mods[num_mods].mode = MOD_MODE_MERGE_SURVEYS;
            num_mods++;
          }
          else {
            fprintf(stderr, "Failure to parse --merge-surveys=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--merge-surveys=%s command ignored\n\n",
                  optarg);
        }
      }

      /*-------------------------------------------------------
       * Update beam flags for a file (or survey or all files) to match
          the current processed version of the swath data
          --update-file=file
          --update-survey=survey
          --update-all-files */
      else if (strcmp("update-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_UPDATE_FILE;
            num_mods++;
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tupdate-file command ignored\n\n");
        }
      }
      else if (strcmp("update-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            mods[num_mods].mode = MOD_MODE_UPDATE_SURVEY;
            num_mods++;
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tupdate-survey command ignored\n\n");
        }
      }
      else if (strcmp("update-all-files", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UPDATE_ALL_FILES;
          num_mods++;
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\tupdate-all-files command ignored\n\n");
        }
      }

      /*-------------------------------------------------------
       * Import or export list of ties
          --import-tie-list=file
          --export-tie-list=file */
      else if (strcmp("import-tie-list", options[option_index].name) == 0) {
        snprintf(import_tie_list_path, sizeof(mb_path), "%s", optarg);
        import_tie_list_set = true;
      }
      else if (strcmp("export-tie-list", options[option_index].name) == 0) {
        snprintf(export_tie_list_path, sizeof(mb_path), "%s", optarg);
        export_tie_list_set = true;
      }

      /*-------------------------------------------------------
       * Triangulate sections in preparation for contouring
          --triangulate
          --triangulate-section=file:section
          --triangulate-scale=scale */
      else if (strcmp("triangulate", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_TRIANGULATE;
          num_mods++;
          triangulate = TRIANGULATE_NEW;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\ttriangulate command ignored\n\n");
        }
      }
      else if (strcmp("triangulate-all", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_TRIANGULATE;
          num_mods++;
          triangulate = TRIANGULATE_ALL;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\ttriangulate-all command ignored\n\n");
        }
      }
      else if (strcmp("triangulate-section", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%d:%d", &mods[num_mods].file1, &mods[num_mods].section1)) == 2) {
            mods[num_mods].mode = MOD_MODE_TRIANGULATE_SECTION;
            num_mods++;
            triangulate = TRIANGULATE_ALL;
          }
          else {
            fprintf(stderr, "Failure to parse --triangulate-section=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--triangulate-section=%s command ignored\n\n", optarg);
        }
      }
      else if (strcmp("triangulate-scale", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          int nscan;
          if ((nscan = sscanf(optarg, "%lf", &triangle_scale)) != 1) {
            fprintf(stderr, "Failure to parse --triangulate-scale=%s\n\tmod command ignored\n\n", optarg);
          }
        }
        else {
          fprintf(stderr, "Maximum number of mod commands reached:\n\t--triangulate-scale=%s command ignored\n\n", optarg);
        }
      }

      /*-------------------------------------------------------*/
      // unset ties or skip crossings where one or both sections is too short
      // (section->distance < 0.25 * project->section_length)
      else if (strcmp("unset-short-section-ties", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_UNSET_SHORT_SECTION_TIES;
          int nscan;
          if ((nscan = sscanf(optarg, "%lf/%d", &minimum_section_length, &minimum_section_soundings)) >= 1) {
            num_mods++;
          }
          else {
            fprintf(stderr, "Minimum section length not parsed:\n\tunset-short-section-ties command ignored\n\n");
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tunset-short-section-ties command ignored\n\n");
        }
      }
      else if (strcmp("skip-short-section-crossings", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_SKIP_SHORT_SECTION_CROSSINGS;
          int nscan;
          if ((nscan = sscanf(optarg, "%lf/%d", &minimum_section_length, &minimum_section_soundings)) >= 1) {
            num_mods++;
          }
          else {
            fprintf(stderr, "Minimum section length not parsed:\n\tskip-short-section-crossings command ignored\n\n");
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tskip-short-section-crossings command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/
      // remove sections that are too short by adding them to the
      // prior section
      else if (strcmp("remove-short-sections", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_REMOVE_SHORT_SECTIONS;
          int nscan;
          if ((nscan = sscanf(optarg, "%lf/%d", &minimum_section_length, &minimum_section_soundings)) >= 1) {
            num_mods++;
          }
          else {
            fprintf(stderr, "Minimum section length not parsed:\n\tremove-short-sections command ignored\n\n");
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tremove-short-sections command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/
      // remove specified file
      else if (strcmp("remove-file", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_REMOVE_FILE;
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].file1)) == 1) {
            num_mods++;
          }
          else {
            fprintf(stderr, "Remove file not parsed:\n\tremove-file command ignored\n\n");
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tremove-file command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/
      // remove all files of the specified survey (file->survey, not block)
      else if (strcmp("remove-survey", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_REMOVE_SURVEY;
          int nscan;
          if ((nscan = sscanf(optarg, "%d", &mods[num_mods].survey1)) == 1) {
            num_mods++;
          }
          else {
            fprintf(stderr, "Remove survey not parsed:\n\tremove-survey command ignored\n\n");
          }
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tremove-survey command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/
      // regenerate the *.mb166 files (navigation for each swath file)
      // - needed because MBnavadjust was mistakenly including navigation
      //   from nav records as well as ping records
      else if (strcmp("remake-mb166-files", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_REMAKE_MB166_FILES;
          num_mods++;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tremake-mb166-files command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/
      // reset S_NAV sensordepth values from the *.mb166 files
      else if (strcmp("fix-sensordepth", options[option_index].name) == 0) {
        if (num_mods < NUMBER_MODS_MAX) {
          mods[num_mods].mode = MOD_MODE_FIX_SENSORDEPTH;
          num_mods++;
        }
        else {
          fprintf(stderr,
                  "Maximum number of mod commands reached:\n\tfix-sensordepth command ignored\n\n");
        }
      }

      /*-------------------------------------------------------*/

      break;
    case '?':
      errflg++;
    }

  /* if error flagged then print it and exit */
  if (errflg) {
    fprintf(stderr, "usage: %s\n", usage_message);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    error = MB_ERROR_BAD_USAGE;
    exit(error);
  }

  /* print starting message */
  if (verbose == 1 || help) {
    fprintf(stderr, "\nProgram %s\n", program_name);
    fprintf(stderr, "MB-system Version %s\n", MB_VERSION);
  }

  /* print starting debug statements */
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  Program <%s>\n", program_name);
    fprintf(stderr, "dbg2  MB-system Version %s\n", MB_VERSION);
    fprintf(stderr, "dbg2  Control Parameters:\n");
    fprintf(stderr, "dbg2       verbose:                    %d\n", verbose);
    fprintf(stderr, "dbg2       help:                       %d\n", help);
    fprintf(stderr, "dbg2       project_inputbase_set:      %d\n", project_inputbase_set);
    fprintf(stderr, "dbg2       project_inputbase_path:     %s\n", project_inputbase_path);
    fprintf(stderr, "dbg2       project_inputadd_set:       %d\n", project_inputadd_set);
    fprintf(stderr, "dbg2       project_inputadd_path:      %s\n", project_inputadd_path);
    fprintf(stderr, "dbg2       project_output_set:         %d\n", project_output_set);
    fprintf(stderr, "dbg2       project_output_path:        %s\n", project_output_path);
    fprintf(stderr, "dbg2       import_tie_list_set:        %d\n", import_tie_list_set);
    fprintf(stderr, "dbg2       import_tie_list_path:       %s\n", import_tie_list_path);
    fprintf(stderr, "dbg2       export_tie_list_set:        %d\n", export_tie_list_set);
    fprintf(stderr, "dbg2       export_tie_list_path:       %s\n", export_tie_list_path);
    fprintf(stderr, "dbg2       num_mods:                   %d\n", num_mods);
    fprintf(stderr, "dbg2       mod# mode survey1 file1 section1 survey2 file2 section2 "
                    "xoffset yoffset zoffset xsigma ysigma zsigma dt\n");
    for (int i = 0; i < num_mods; i++) {
      fprintf(stderr, "dbg2       mods[%d]: %d  %d %d %d   %d %d %d  %f %f %f  %f %f %f  %f\n", i, mods[i].mode,
              mods[i].survey1, mods[i].file1, mods[i].section1, mods[i].survey2, mods[i].file2, mods[i].section2,
              mods[i].xoffset, mods[i].yoffset, mods[i].zoffset, mods[i].xsigma, mods[i].ysigma, mods[i].zsigma,
              mods[i].dt);
    }
  }

  /* if help desired then print it and exit */
  if (help) {
    fprintf(stderr, "\n%s\n", help_message);
    fprintf(stderr, "\nusage: %s\n", usage_message);
    exit(error);
  }

  }

  /* figure out mbnavadjust project merge mode */
  if (project_create_set && (project_inputbase_set || project_inputadd_set)) {
    fprintf(stderr, "--create-project cannot be combined with --input.\n");
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_BAD_USAGE);
  }
  if (!project_create_set && !project_inputbase_set) {
    fprintf(stderr, "No input base project has been set.\n");
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    exit(MB_ERROR_BAD_USAGE);
  }

  int mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_NONE;
  bool update_datalist = false;

  if (project_create_set) {
    strcpy(project_output_path, project_create_path);
    project_output_set = true;
    mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_CREATE;
  }
  else if (project_inputbase_set && !project_inputadd_set && !project_output_set) {
    strcpy(project_output_path, project_inputbase_path);
    bool triangulate_only = false;
    if (triangulate != TRIANGULATE_NONE && !import_tie_list_set) {
      triangulate_only = true;
      for (int imod = 0; imod < num_mods; imod++) {
        if (mods[imod].mode != MOD_MODE_TRIANGULATE
            && mods[imod].mode != MOD_MODE_TRIANGULATE_SECTION) {
              triangulate_only = false;
        }
      }
    }
    if (!triangulate_only) {
      project_output_set = true;
      mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_MODIFY;
    }
    else {
      mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_TRIANGULATE;
    }

  }
  else if (project_inputbase_set && !project_inputadd_set && project_output_set) {
    project_output_set = true;
    mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_COPY;
    update_datalist = true;
  }
  else if (project_inputbase_set && project_inputadd_set && !project_output_set) {
    strcpy(project_output_path, project_inputbase_path);
    project_output_set = true;
    mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_ADD;
    update_datalist = true;
  }
  else if (project_inputbase_set && project_inputadd_set && project_output_set &&
    strcmp(project_output_path, project_inputadd_path) == 0) {
    fprintf(stderr, "The output project:\n\t%s\nis identical to the input add project:\n\t%s\n", project_output_path,
            project_inputadd_path);
    fprintf(stderr, "The output project must either be the input base project or a new project.\n");
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    error = MB_ERROR_BAD_USAGE;
    exit(error);
  }
  else if (project_inputbase_set && project_inputadd_set && project_output_set &&
    strcmp(project_output_path, project_inputbase_path) == 0) {
    mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_ADD;
  }
  else if (project_inputbase_set && project_inputadd_set && project_output_set) {
    mbnavadjustmerge_mode = MBNAVADJUSTMERGE_MODE_MERGE;
  }

  struct mbna_project project_inputbase;
  memset(&project_inputbase, 0, sizeof(struct mbna_project));
  struct mbna_project project_inputadd;
  memset(&project_inputadd, 0, sizeof(struct mbna_project));
  struct mbna_project project_output;
  memset(&project_output, 0, sizeof(struct mbna_project));

  int status = MB_SUCCESS;

  /* if merging two projects then read the first, create new output project */
  if (mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_MERGE || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_COPY) {
    /* read the input base project */
    status = mbnavadjust_read_project(verbose, project_inputbase_path, &project_inputbase, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nInput base project loaded:\n\t%s\n", project_inputbase_path);
      fprintf(stderr, "\t%d files\n\t%d crossings\n\t%d ties\n", project_inputbase.num_files,
              project_inputbase.num_crossings, project_inputbase.num_ties);
    }
    else {
      fprintf(stderr, "Load failure for input base project:\n\t%s\n", project_inputbase_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }

    status = mbnavadjust_new_project(
        verbose, project_output_path, project_inputbase.section_length, project_inputbase.section_soundings,
        project_inputbase.cont_int, project_inputbase.col_int, project_inputbase.tick_int, project_inputbase.label_int,
        project_inputbase.decimation, project_inputbase.smoothing, project_inputbase.zoffsetwidth, &project_output, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nOutput project created:\n\t%s\n", project_output_path);
    }
    else {
      fprintf(stderr, "Creation failure for output project:\n\t%s\n", project_output_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }

    /* copy the input base project to the output project */
    int num_tri_copied = 0;
    int num_sections_copied = 0;
    // project_output.open = project_inputbase.open;
    // strcpy(project_output.name, project_inputbase.name);
    // strcpy(project_output.path, project_inputbase.path);
    // strcpy(project_output.home, project_inputbase.home);
    // strcpy(project_output.datadir, project_inputbase.datadir);
    // strcpy(project_output.logfile, project_inputbase.logfile);
    project_output.num_files = project_inputbase.num_files;
    project_output.num_files_alloc = 0;
    project_output.files = NULL;
    project_output.num_surveys = project_inputbase.num_surveys;
    project_output.num_blocks = project_inputbase.num_blocks;
    project_output.num_snavs = project_inputbase.num_snavs;
    project_output.num_pings = project_inputbase.num_pings;
    project_output.num_beams = project_inputbase.num_beams;
    project_output.num_crossings = project_inputbase.num_crossings;
    project_output.num_crossings_alloc = 0;
    project_output.num_crossings_analyzed = project_inputbase.num_crossings_analyzed;
    project_output.num_goodcrossings = project_inputbase.num_goodcrossings;
    project_output.num_truecrossings = project_inputbase.num_truecrossings;
    project_output.num_truecrossings_analyzed = project_inputbase.num_truecrossings_analyzed;
    project_output.crossings = NULL;
    project_output.num_ties = project_inputbase.num_ties;
    project_output.num_globalties = project_inputbase.num_globalties;
    project_output.num_globalties_analyzed = project_inputbase.num_globalties_analyzed;
    project_output.num_refgrids = project_inputbase.num_refgrids;
    for (int iref_grid=0; iref_grid < project_output.num_refgrids; iref_grid++) {
      strncpy(project_output.refgrid_names[iref_grid], project_inputbase.refgrid_names[iref_grid], sizeof(mb_path));
      project_output.refgrid_bounds[0][iref_grid] = project_inputbase.refgrid_bounds[0][iref_grid];
      project_output.refgrid_bounds[1][iref_grid] = project_inputbase.refgrid_bounds[1][iref_grid];
      project_output.refgrid_bounds[2][iref_grid] = project_inputbase.refgrid_bounds[2][iref_grid];
      project_output.refgrid_bounds[3][iref_grid] = project_inputbase.refgrid_bounds[3][iref_grid];
    }

    project_output.section_length = project_inputbase.section_length;
    project_output.section_soundings = project_inputbase.section_soundings;
    project_output.cont_int = project_inputbase.cont_int;
    project_output.col_int = project_inputbase.col_int;
    project_output.tick_int = project_inputbase.tick_int;
    project_output.label_int = project_inputbase.label_int;
    project_output.decimation = project_inputbase.decimation;
    project_output.precision = project_inputbase.precision;
    project_output.smoothing = project_inputbase.smoothing;
    project_output.zoffsetwidth = project_inputbase.zoffsetwidth;
    project_output.triangle_scale = project_inputbase.triangle_scale;
    // project_output.inversion_status = project_inputbase.inversion_status;
    // project_output.refgrid_status = project_inputbase.refgrid_status;
    // project_output.refgrid_select = project_inputbase.refgrid_select;
    // project_output.grid_status = project_inputbase.grid_status;
    // project_output.modelplot = project_inputbase.modelplot;
    // project_output.modelplot_style = project_inputbase.modelplot_style;
        // project_output.modelplot_uptodate = false;
    // project_output.logfp;

    /* allocate and copy the files */
    if (project_output.num_files > 0) {
      status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mbna_file) * (project_output.num_files),
                          (void **)&project_output.files, &error);
      if (status == MB_SUCCESS && project_output.files != NULL) {
        /* copy the file data */
        project_output.num_files_alloc = project_output.num_files;
        memcpy(project_output.files, project_inputbase.files, project_output.num_files * sizeof(struct mbna_file));

        /* copy the sections in the files */
        for (int i = 0; i < project_output.num_files && status == MB_SUCCESS; i++) {
          /* allocate and then copy the sections in this file */
          project_output.files[i].sections = NULL;
          if (project_output.files[i].num_sections > 0) {
            status = mb_mallocd(verbose, __FILE__, __LINE__,
                                sizeof(struct mbna_section) * (project_output.files[i].num_sections),
                                (void **)&project_output.files[i].sections, &error);
            if (status == MB_SUCCESS && project_output.files[i].sections != NULL) {
              project_output.files[i].num_sections_alloc = project_output.files[i].num_sections;
              memcpy(project_output.files[i].sections, project_inputbase.files[i].sections,
                     project_output.files[i].num_sections * sizeof(struct mbna_section));
            }
          }
        }
      }
      else {
        project_output.num_files_alloc = 0;
        status = MB_FAILURE;
        error = MB_ERROR_MEMORY_FAIL;
      }
    }
    if (status == MB_FAILURE) {
      fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
      exit(0);
    }

    /* allocate and copy the crossings */
    if (project_output.num_crossings > 0) {
      status = mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mbna_crossing) * (project_output.num_crossings),
                          (void **)&project_output.crossings, &error);
      if (status == MB_SUCCESS && project_output.crossings != NULL) {
        project_output.num_crossings_alloc = project_output.num_crossings;
        memcpy(project_output.crossings, project_inputbase.crossings,
               project_output.num_crossings * sizeof(struct mbna_crossing));
      }
      else {
        project_output.num_crossings_alloc = 0;
        status = MB_FAILURE;
        error = MB_ERROR_MEMORY_FAIL;
      }
    }
    if (status == MB_FAILURE) {
      fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
      exit(0);
    }

    /* now concatenate the log.txt from the input project with the log.txt for the new output project */
    // fprintf(stderr, "Executing in shell: %s\n", command);
    {
      mb_command command = "";
      char qout[2 * MB_PATH_MAXLINE + 2];
      const char *outdir = shell_word(project_output.datadir, qout, sizeof(qout));
      snprintf(command, sizeof(command), "mv %s/log.txt %s/logorg.txt", outdir, outdir);
      /* int shellstatus = */ mbnavadjust_system(verbose, command);
    }
    // fprintf(stderr, "Executing in shell: %s\n", command);
    {
      mb_command command = "";
      char qin[2 * MB_PATH_MAXLINE + 2];
      char qout[2 * MB_PATH_MAXLINE + 2];
      const char *outdir = shell_word(project_output.datadir, qout, sizeof(qout));
      snprintf(command, sizeof(command), "cat %s/log.txt %s/logorg.txt > %s/log.txt", shell_word(project_inputbase.datadir, qin, sizeof(qin)),
               outdir, outdir);
      /* int shellstatus = */ mbnavadjust_system(verbose, command);
    }

    /* now fix the data file paths to be relative to the new project location */
    for (int i = 0; i < project_output.num_files; i++) {
      strcpy(project_output.files[i].file, project_output.files[i].path);
      status = mb_get_relative_path(verbose, project_output.files[i].file, project_output.path, &error);
    }

    /* now copy the actual data files from the input project to the new output project */
    for (int i = 0; i < project_output.num_files; i++) {
      /* copy the file navigation */
      {
        mb_command srcfile = "";
        mb_command dstfile = "";
        sprintf(srcfile, "%s/nvs_%4.4d.mb166", project_inputbase.datadir, i);
        sprintf(dstfile, "%s/nvs_%4.4d.mb166", project_output.datadir, i);
        mb_copyfile(verbose, srcfile, dstfile, &error);
      }

      /* copy all the section files */
      for (int j = 0; j < project_output.files[i].num_sections; j++) {
        /* copy the section file */
        mb_command srcfile = "";
        mb_command dstfile = "";
        sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71", project_inputbase.datadir, i, j);
        sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71", project_output.datadir, i, j);
        int copy_error = MB_ERROR_NO_ERROR;
        int copy_status = mb_copyfile(verbose, srcfile, dstfile, &error);
        if (copy_status == MB_SUCCESS) {
        	sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71.inf", project_inputbase.datadir, i, j);
        	sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71.inf", project_output.datadir, i, j);
        	copy_status = mb_copyfile(verbose, srcfile, dstfile, &error);
        }
        if (copy_status == MB_SUCCESS) {
        	sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71.fnv", project_inputbase.datadir, i, j);
        	sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71.fnv", project_output.datadir, i, j);
        	copy_status = mb_copyfile(verbose, srcfile, dstfile, &error);
        }
        if (copy_status != MB_SUCCESS) {
		  		fprintf(stderr, "Section file copy failure for input base project (which is also the intended output):\n\t%s\n",
				  	srcfile);
		  		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		  		error = MB_ERROR_BAD_USAGE;
		  		exit(error);
        } else {
          num_sections_copied++;
        }

        /* copy the triangle file if it exists */
        struct stat file_status;
        sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71.tri", project_inputbase.datadir, i, j);
        sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71.tri", project_output.datadir, i, j);
        copy_status = mb_copyfile(verbose, srcfile, dstfile, &copy_error);
        if (copy_status == MB_SUCCESS) {
		  		num_tri_copied++;
        }
      }
    }

    /* copy the actual reference grid files from the input project to the new output project */
    for (int irefgrid = 0; irefgrid < project_output.num_refgrids; irefgrid++) {
        /* copy the ref_grid file */
        mb_command srcfile = "";
        mb_command dstfile = "";
        sprintf(srcfile, "%s/%s", project_inputbase.datadir, project_inputbase.refgrid_names[irefgrid]);
        sprintf(dstfile, "%s/%s", project_output.datadir, project_inputbase.refgrid_names[irefgrid]);
        mb_copyfile(verbose, srcfile, dstfile, &error);
    }

    fprintf(stderr, "\nCopied input base project to output project:\n\t%s\n", project_output_path);
    fprintf(stderr, "\t%d files\n\t%d sections\n\t%d crossings\n\t%d ties\n\t%d triangle files\n", 
    				project_inputbase.num_files, num_sections_copied, 
    				project_inputbase.num_crossings, project_inputbase.num_ties, num_tri_copied);
    fprintf(stderr, "\t%d files total\n\t%d crossings total\n\t%d ties total\n", 
    				project_output.num_files, project_output.num_crossings, project_output.num_ties);
  }

  /* else if adding the second project to the first, or just modifying the first,
      or just making triangle files, open the first as the output project */
  else if (mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_ADD
            || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_MODIFY
            || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_TRIANGULATE ) {

    /* read the input base project in as the output project */
    status = mbnavadjust_read_project(verbose, project_output_path, &project_output, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nInput base project loaded as output:\n\t%s\n", project_output_path);
      fprintf(stderr, "\t%d files\n\t%d crossings\n\t%d ties\n", project_output.num_files, project_output.num_crossings,
              project_output.num_ties);
    }
    else {
      fprintf(stderr, "Load failure for input base project (which is also the intended output):\n\t%s\n",
              project_output_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }
  }

  /* else creating a brand new project from scratch */
  else if (mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_CREATE) {
    status = mbnavadjust_new_project(verbose, project_output_path, set_section_length, set_section_soundings,
                                     set_cont_int, set_col_int, set_tick_int, set_label_int, set_decimation,
                                     set_smoothing, set_zoffsetwidth, &project_output, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nCreated new project:\n\t%s\n", project_output_path);
    }
    else {
      fprintf(stderr, "Creation failure for new project:\n\t%s\n", project_output_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }
  }

  /* apply any project settings changes before importing data or checking for
      crossings, since section splitting during import depends on section_length
      and section_soundings */
  if (settings_mask != 0) {
    mbnavadjust_apply_settings(verbose, &project_output, settings_mask, set_section_length, set_section_soundings,
                               set_cont_int, set_col_int, set_tick_int, set_label_int, set_decimation, set_smoothing,
                               set_zoffsetwidth, &error);
  }

  /* if adding or merging projects read the input add project
      then add the input add project to the output project */
  if (mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_ADD || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_MERGE) {
    status = mbnavadjust_read_project(verbose, project_inputadd_path, &project_inputadd, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nInput add project loaded:\n\t%s\n", project_inputadd_path);
      fprintf(stderr, "\t%d files\n\t%d crossings\n\t%d ties\n", project_inputadd.num_files, project_inputadd.num_crossings,
              project_inputadd.num_ties);
    }
    else {
      fprintf(stderr, "Load failure for input add project:\n\t%s\n", project_inputadd_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }

    /* allocate space for additional files */
    if (project_inputadd.num_files > 0) {
      /* allocate space for the files in project_inputadd */
      status = mb_reallocd(verbose, __FILE__, __LINE__,
                           sizeof(struct mbna_file) * (project_output.num_files + project_inputadd.num_files),
                           (void **)&project_output.files, &error);
      if (status == MB_FAILURE) {
        fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
        exit(0);
      }
    }

    /* copy the file data from project_inputadd to project_output */
    project_output.num_files_alloc = project_output.num_files + project_inputadd.num_files;
    memcpy(&project_output.files[project_output.num_files], project_inputadd.files,
           project_inputadd.num_files * sizeof(struct mbna_file));
    int num_tri_copied = 0;
    int num_sections_copied = 0;

    /* map the reference grids of the input add project onto those of the
        output project, reusing a grid of the same name and never exceeding
        the fixed MBNA_REFGRID_NUM_MAX reference grid arrays */
    int refgrid_add_map[MBNA_REFGRID_NUM_MAX];
    const int num_refgrids_base = project_output.num_refgrids;
    int num_refgrids_output = project_output.num_refgrids;
    const int num_refgrids_add = MIN(project_inputadd.num_refgrids, MBNA_REFGRID_NUM_MAX);
    for (int irefgrid = 0; irefgrid < num_refgrids_add; irefgrid++) {
      refgrid_add_map[irefgrid] = -1;
      for (int jrefgrid = 0; jrefgrid < num_refgrids_output && refgrid_add_map[irefgrid] < 0; jrefgrid++) {
        if (strncmp(project_output.refgrid_names[jrefgrid], project_inputadd.refgrid_names[irefgrid], sizeof(mb_path)) == 0)
          refgrid_add_map[irefgrid] = jrefgrid;
      }
      if (refgrid_add_map[irefgrid] < 0) {
        if (num_refgrids_output < MBNA_REFGRID_NUM_MAX) {
          refgrid_add_map[irefgrid] = num_refgrids_output;
          strncpy(project_output.refgrid_names[num_refgrids_output], project_inputadd.refgrid_names[irefgrid], sizeof(mb_path));
          project_output.refgrid_bounds[0][num_refgrids_output] = project_inputadd.refgrid_bounds[0][irefgrid];
          project_output.refgrid_bounds[1][num_refgrids_output] = project_inputadd.refgrid_bounds[1][irefgrid];
          project_output.refgrid_bounds[2][num_refgrids_output] = project_inputadd.refgrid_bounds[2][irefgrid];
          project_output.refgrid_bounds[3][num_refgrids_output] = project_inputadd.refgrid_bounds[3][irefgrid];
          num_refgrids_output++;
        }
        else {
          fprintf(stderr, "Warning: maximum number of reference grids (%d) exceeded - reference grid %s not added\n",
                  MBNA_REFGRID_NUM_MAX, project_inputadd.refgrid_names[irefgrid]);
        }
      }
    }

    /* copy the sections in the files */
    for (int i = 0; i < project_inputadd.num_files && status == MB_SUCCESS; i++) {
      const int j = project_output.num_files + i;
      project_output.files[j].id += project_output.num_files;
      project_output.files[j].block += project_output.num_blocks;
      project_output.files[j].survey += project_output.num_surveys;

      /* allocate and then copy the sections in this file */
      project_output.files[j].sections = NULL;
      if (project_output.files[j].num_sections > 0) {
        status =
            mb_mallocd(verbose, __FILE__, __LINE__, sizeof(struct mbna_section) * (project_output.files[j].num_sections),
                       (void **)&project_output.files[j].sections, &error);
        if (status == MB_FAILURE) {
          fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
          exit(0);
        }
        if (project_output.files[j].sections != NULL) {
          project_output.files[j].num_sections_alloc = project_output.files[j].num_sections;
          memcpy(project_output.files[j].sections, project_inputadd.files[i].sections,
                 project_output.files[j].num_sections * sizeof(struct mbna_section));
        }
      }
      for (int k = 0; k < project_output.files[j].num_sections; k++) {
        /* section->file_id was copied verbatim from project_inputadd, where it
            held that file's index within project_inputadd (i) - it must be
            remapped to this file's new index (j) within project_output, per
            the same file_id = <file index> convention used elsewhere (see e.g.
            mbnavadjust_io.c's file/section renumbering) */
        project_output.files[j].sections[k].file_id = j;
        project_output.files[j].sections[k].global_start_ping += project_output.num_pings;
        project_output.files[j].sections[k].global_start_snav += project_output.num_snavs;
        if (project_output.files[j].sections[k].globaltie.refgrid_id >= 0) {
          const int refgrid_id = project_output.files[j].sections[k].globaltie.refgrid_id;
          project_output.files[j].sections[k].globaltie.refgrid_id =
              (refgrid_id < num_refgrids_add) ? refgrid_add_map[refgrid_id] : -1;
        }
      }
    }

    /* allocate and copy the crossings */
    if (project_inputadd.num_crossings > 0) {
      status = mb_reallocd(verbose, __FILE__, __LINE__,
                           sizeof(struct mbna_crossing) * (project_output.num_crossings + project_inputadd.num_crossings),
                           (void **)&project_output.crossings, &error);
      if (status == MB_FAILURE) {
        fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
        exit(0);
      }
      if (project_output.crossings != NULL) {
        project_output.num_crossings_alloc = project_output.num_crossings + project_inputadd.num_crossings;
        memcpy(&project_output.crossings[project_output.num_crossings], project_inputadd.crossings,
               project_inputadd.num_crossings * sizeof(struct mbna_crossing));
      }
      else {
        project_output.num_crossings_alloc = 0;
        status = MB_FAILURE;
        error = MB_ERROR_MEMORY_FAIL;
      }
      for (int i = 0; i < project_inputadd.num_crossings; i++) {
        const int j = project_output.num_crossings + i;
        project_output.crossings[j].file_id_1 = project_inputadd.crossings[i].file_id_1 + project_output.num_files;
        project_output.crossings[j].file_id_2 = project_inputadd.crossings[i].file_id_2 + project_output.num_files;
        for (int k = 0; k < project_output.crossings[j].num_ties; k++) {
          project_output.crossings[j].ties[k].block_1 += project_output.num_blocks;
          project_output.crossings[j].ties[k].block_2 += project_output.num_blocks;
        }
      }
    }
    if (status == MB_FAILURE) {
      fprintf(stderr, "Die at line:%d file:%s\n", __LINE__, __FILE__);
      exit(0);
    }

    /* now concatenate the log.txt from the inputadd project with the log.txt for the new output project */
    {
      mb_command command = "";
      char qin[2 * MB_PATH_MAXLINE + 2];
      char qout[2 * MB_PATH_MAXLINE + 2];
      const char *outdir = shell_word(project_output.datadir, qout, sizeof(qout));
      snprintf(command, sizeof(command), "cat %s/log.txt %s/logorg.txt > %s/log.txt", shell_word(project_inputadd.datadir, qin, sizeof(qin)),
               outdir, outdir);
      // fprintf(stderr, "Executing in shell: %s\n", command);
      /* int shellstatus = */ mbnavadjust_system(verbose, command);
    }

    /* now fix the data file paths to be relative to the new project location */
    for (int i = 0; i < project_inputadd.num_files; i++) {
      const int k = project_output.num_files + i;
      strcpy(project_output.files[k].file, project_output.files[k].path);
      status = mb_get_relative_path(verbose, project_output.files[k].file, project_output.path, &error);
    }

    /* now copy the actual data files from the input project to the new output project */
    for (int i = 0; i < project_inputadd.num_files; i++) {
      const int k = project_output.num_files + i;

      /* copy the file navigation */
      {
        mb_command srcfile = "";
        mb_command dstfile = "";
        sprintf(srcfile, "%s/nvs_%4.4d.mb166", project_inputadd.datadir, i);
        sprintf(dstfile, "%s/nvs_%4.4d.mb166", project_output.datadir, k);
        mb_copyfile(verbose, srcfile, dstfile, &error);
      }

      /* copy all the section files */
      for (int j = 0; j < project_inputadd.files[i].num_sections; j++) {
        /* copy the section file */
        mb_command srcfile = "";
        mb_command dstfile = "";
        sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71", project_inputadd.datadir, i, j);
        sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71", project_output.datadir, k, j);
        int copy_error = MB_ERROR_NO_ERROR;
        int copy_status = mb_copyfile(verbose, srcfile, dstfile, &error);
        if (copy_status != MB_SUCCESS) {
		  fprintf(stderr, "Section file copy failure for input add project:\n\t%s\n",
				  srcfile);
		  fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		  error = MB_ERROR_BAD_USAGE;
		  exit(error);
        }
        else {
          num_sections_copied++;
        }

        /* copy the triangle file if it exists */
        sprintf(srcfile, "%s/nvs_%4.4d_%4.4d.mb71.tri", project_inputadd.datadir, i, j);
        sprintf(dstfile, "%s/nvs_%4.4d_%4.4d.mb71.tri", project_output.datadir, k, j);
        copy_status = mb_copyfile(verbose, srcfile, dstfile, &copy_error);
        if (copy_status == MB_SUCCESS) {
		  		num_tri_copied++;
        }
      }
    }

    /* copy the actual reference grid files from the input project to the new output project */
    for (int irefgrid = 0; irefgrid < num_refgrids_add; irefgrid++) {
      /* copy the ref_grid file only if it was added to the output project above */
      if (refgrid_add_map[irefgrid] < num_refgrids_base)
        continue;
      mb_command srcfile = "";
      mb_command dstfile = "";
      sprintf(srcfile, "%s/%s", project_inputadd.datadir, project_inputadd.refgrid_names[irefgrid]);
      sprintf(dstfile, "%s/%s", project_output.datadir, project_inputadd.refgrid_names[irefgrid]);
      mb_copyfile(verbose, srcfile, dstfile, &error);
    }

    fprintf(stderr, "\nCopied input add project to output project:\n\t%s\n", project_output_path);
    fprintf(stderr, "\t%d files\n\t%d sections\n\t%d crossings\n\t%d ties\n\t%d triangle files\n", 
    				project_inputadd.num_files, num_sections_copied, 
    				project_inputadd.num_crossings, project_inputadd.num_ties, num_tri_copied);

    /* update all of the global counters */
    project_output.num_files += project_inputadd.num_files;
    project_output.num_surveys += project_inputadd.num_surveys;
    project_output.num_blocks += project_inputadd.num_blocks;
    project_output.num_snavs += project_inputadd.num_snavs;
    project_output.num_pings += project_inputadd.num_pings;
    project_output.num_beams += project_inputadd.num_beams;
    project_output.num_crossings += project_inputadd.num_crossings;
    project_output.num_crossings_analyzed += project_inputadd.num_crossings_analyzed;
    project_output.num_goodcrossings += project_inputadd.num_goodcrossings;
    project_output.num_truecrossings += project_inputadd.num_truecrossings;
    project_output.num_truecrossings_analyzed += project_inputadd.num_truecrossings_analyzed;
    project_output.num_ties += project_inputadd.num_ties;
    project_output.num_globalties += project_inputadd.num_globalties;
    project_output.num_globalties_analyzed += project_inputadd.num_globalties_analyzed;
    project_output.num_refgrids = num_refgrids_output;

    /* finally, check for any redundant reference grids, removing extras from the project */
    if (project_output.num_refgrids > 1) {
      int num_refgrids_deleted = 0;
      bool refgrid_delete[MBNA_REFGRID_NUM_MAX];
      int refgrid_renumber[MBNA_REFGRID_NUM_MAX];
      for (int irefgrid = 0; irefgrid < project_output.num_refgrids; irefgrid++) {
        refgrid_delete[irefgrid] = false;
        refgrid_renumber[irefgrid] = irefgrid;
      }
      for (int irefgrid = project_output.num_refgrids - 1; irefgrid > 0; irefgrid--) {
        for (int jrefgrid = 0; jrefgrid < irefgrid && !refgrid_delete[irefgrid]; jrefgrid++) {
          if (strncmp(project_output.refgrid_names[irefgrid], project_output.refgrid_names[jrefgrid], sizeof(mb_path)) == 0) {
            refgrid_delete[irefgrid] = true;
            refgrid_renumber[irefgrid] = jrefgrid;
            num_refgrids_deleted++;
            for (int krefgrid = irefgrid + 1; krefgrid < project_output.num_refgrids; krefgrid++) {
              if (refgrid_renumber[krefgrid] > irefgrid) {
                refgrid_renumber[krefgrid]--;
              }
            }
          }
        }
      }
      if (num_refgrids_deleted > 0) {
        for (int irefgrid = 1; irefgrid < project_output.num_refgrids; irefgrid++) {
          if (refgrid_delete[irefgrid]) {
            for (int jrefgrid = irefgrid; jrefgrid < project_output.num_refgrids - 1; jrefgrid++) {
              strncpy(project_output.refgrid_names[jrefgrid], project_output.refgrid_names[jrefgrid + 1], sizeof(mb_path));
            }
          }
        }
        project_output.num_refgrids -= num_refgrids_deleted;
        for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          struct mbna_file *file = &(project_output.files[ifile]);
          for (int isection = 0; isection < project_output.files[ifile].num_sections; isection++) {
            struct mbna_section *section = &(file->sections[isection]);
            if (section->globaltie.refgrid_id >= 0) {
              section->globaltie.refgrid_id = refgrid_renumber[section->globaltie.refgrid_id];
            }
          }
        }
      }
    }
  }

  /* (re)compute the output project's lon/lat bounds and the meters-per-degree scale
     factors derived from them. The COPY/MERGE/ADD setup above assembles project_output's
     files and sections field-by-field rather than through mbnavadjust_read_project(), so
     project_output.lon_min/lon_max/lat_min/lat_max/mtodeglon/mtodeglat are still whatever
     mbnavadjust_new_project() initialized them to (0.0) - they are never carried over from
     project_inputbase or recomputed from the copied section data. Left at 0.0, any global
     tie or crossing tie offset that happens to be recorded in meters gets divided by a
     mtodeglon/mtodeglat of 0.0 downstream (e.g. mbnavadjust_invertnav.c), producing Inf or,
     for an exactly-zero offset, NaN that then poisons the whole navigation inversion. */
  if (mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_COPY || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_MERGE
      || mbnavadjustmerge_mode == MBNAVADJUSTMERGE_MODE_ADD) {
    bool first_bounds = true;
    for (int ifile = 0; ifile < project_output.num_files; ifile++) {
      struct mbna_file *file0 = &project_output.files[ifile];
      if (file0->status != MBNA_FILE_FIXEDNAV) {
        for (int isection = 0; isection < file0->num_sections; isection++) {
          struct mbna_section *section0 = &file0->sections[isection];
          if (!(isnan(section0->lonmin) || isnan(section0->lonmax) || isnan(section0->latmin) ||
                isnan(section0->latmax))) {
            if (first_bounds) {
              project_output.lon_min = section0->lonmin;
              project_output.lon_max = section0->lonmax;
              project_output.lat_min = section0->latmin;
              project_output.lat_max = section0->latmax;
              first_bounds = false;
            }
            else {
              project_output.lon_min = MIN(project_output.lon_min, section0->lonmin);
              project_output.lon_max = MAX(project_output.lon_max, section0->lonmax);
              project_output.lat_min = MIN(project_output.lat_min, section0->latmin);
              project_output.lat_max = MAX(project_output.lat_max, section0->latmax);
            }
          }
        }
      }
    }
    mb_coor_scale(verbose, 0.5 * (project_output.lat_min + project_output.lat_max),
                  &project_output.mtodeglon, &project_output.mtodeglat);
  }

  struct mbna_file *file1;
  struct mbna_section *section1;
  struct mbna_file *file2;
  struct mbna_section *section2;
  struct mbna_file *file;
  struct mbna_section *section;
  struct mbna_crossing *crossing;
  struct mbna_tie *tie;

  bool found_crossing = false;
  int current_crossing;

  double mtodeglon;
  double mtodeglat;

  /* apply any specified changes to the output project */
  for (int imod = 0; imod < num_mods; imod++) {
    switch (mods[imod].mode) {

    case MOD_MODE_SET_GLOBAL_TIE:
      fprintf(stderr, "\nCommand set-global-tie=%4.4d:%4.4d:%4.4d/%.3f/%.3f/%.3f/%.3f/%.3f/%.3f\n", mods[imod].file1,
              mods[imod].section1, mods[imod].snav2, mods[imod].xoffset, mods[imod].yoffset, mods[imod].zoffset,
              mods[imod].xsigma, mods[imod].ysigma, mods[imod].zsigma);

      /* if this file, section, and snav exists apply the global tie as XYZ
          - if the file and section exist but the snav does not then
          unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          mb_coor_scale(verbose, 0.5 * (section1->latmin + section1->latmax), &mtodeglon, &mtodeglat);
          if (mods[imod].snav1 >= 0 && mods[imod].snav1 < section1->num_snav) {
            section1->globaltie.status = MBNA_TIE_XYZ;
            section1->globaltie.snav = mods[imod].snav1;
            section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
            section1->globaltie.offset_x = mods[imod].xoffset * mtodeglon;
            section1->globaltie.offset_y = mods[imod].yoffset * mtodeglat;
            section1->globaltie.offset_x_m = mods[imod].xoffset;
            section1->globaltie.offset_y_m = mods[imod].yoffset;
            section1->globaltie.offset_z_m = mods[imod].zoffset;
            section1->globaltie.sigmar1 = mods[imod].xsigma;
            section1->globaltie.sigmar2 = mods[imod].ysigma;
            section1->globaltie.sigmar3 = mods[imod].zsigma;
            section1->globaltie.sigmax1[0] = 1.0;
            section1->globaltie.sigmax1[1] = 0.0;
            section1->globaltie.sigmax1[2] = 0.0;
            section1->globaltie.sigmax2[0] = 0.0;
            section1->globaltie.sigmax2[1] = 1.0;
            section1->globaltie.sigmax2[2] = 0.0;
            section1->globaltie.sigmax3[0] = 0.0;
            section1->globaltie.sigmax3[1] = 0.0;
            section1->globaltie.sigmax3[2] = 1.0;
            mbnavadjustmerge_floor_globaltie_sigmas(&section1->globaltie);
          }
          else {
            section1->globaltie.status = MBNA_TIE_NONE;
            section1->globaltie.snav = MBNA_SELECT_NONE;
                        section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
            section1->globaltie.offset_x = 0.0;
            section1->globaltie.offset_y = 0.0;
            section1->globaltie.offset_x_m = 0.0;
            section1->globaltie.offset_y_m = 0.0;
            section1->globaltie.offset_z_m = 0.0;
            section1->globaltie.sigmar1 = 0.0;
            section1->globaltie.sigmar2 = 0.0;
            section1->globaltie.sigmar3 = 0.0;
            section1->globaltie.sigmax1[0] = 0.0;
            section1->globaltie.sigmax1[1] = 0.0;
            section1->globaltie.sigmax1[2] = 0.0;
            section1->globaltie.sigmax2[0] = 0.0;
            section1->globaltie.sigmax2[1] = 0.0;
            section1->globaltie.sigmax2[2] = 0.0;
            section1->globaltie.sigmax3[0] = 0.0;
            section1->globaltie.sigmax3[1] = 0.0;
            section1->globaltie.sigmax3[2] = 0.0;
          }
          section1->globaltie.inversion_offset_x = 0.0;
          section1->globaltie.inversion_offset_y = 0.0;
          section1->globaltie.inversion_offset_x_m = 0.0;
          section1->globaltie.inversion_offset_y_m = 0.0;
          section1->globaltie.inversion_offset_z_m = 0.0;
          section1->globaltie.dx_m = 0.0;
          section1->globaltie.dy_m = 0.0;
          section1->globaltie.dz_m = 0.0;
          section1->globaltie.sigma_m = 0.0;
          section1->globaltie.dr1_m = 0.0;
          section1->globaltie.dr2_m = 0.0;
          section1->globaltie.dr3_m = 0.0;
          section1->globaltie.rsigma_m = 0.0;
        }
      }
      break;

    case MOD_MODE_SET_GLOBAL_TIE_RELATIVE:
      fprintf(stderr, "\nCommand set-global-tie-relative=%4.4d:%4.4d:%4.4d/%.3f/%.3f/%.3f/%.3f/%.3f/%.3f\n", mods[imod].file1,
              mods[imod].section1, mods[imod].snav2, mods[imod].xoffset, mods[imod].yoffset, mods[imod].zoffset,
              mods[imod].xsigma, mods[imod].ysigma, mods[imod].zsigma);

      /* if this file, section, and snav exists apply the global tie as XYZ
          relative to the current navigation model
          - if the file and section exist but the snav does not then
          unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          mb_coor_scale(verbose, 0.5 * (section1->latmin + section1->latmax), &mtodeglon, &mtodeglat);
          if (mods[imod].snav1 >= 0 && mods[imod].snav1 < section1->num_snav) {
            section1->globaltie.status = MBNA_TIE_XYZ;
            section1->globaltie.snav = mods[imod].snav1;
            section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
            section1->globaltie.offset_x = section1->snav_lon_offset[section1->globaltie.snav] + mods[imod].xoffset * mtodeglon;
            section1->globaltie.offset_y = section1->snav_lat_offset[section1->globaltie.snav] + mods[imod].yoffset * mtodeglat;
            section1->globaltie.offset_x_m = section1->globaltie.offset_x / mtodeglon;
            section1->globaltie.offset_y_m = section1->globaltie.offset_y / mtodeglat;
            section1->globaltie.offset_z_m = section1->snav_z_offset[section1->globaltie.snav] + mods[imod].zoffset;
            section1->globaltie.sigmar1 = mods[imod].xsigma;
            section1->globaltie.sigmar2 = mods[imod].ysigma;
            section1->globaltie.sigmar3 = mods[imod].zsigma;
            section1->globaltie.sigmax1[0] = 1.0;
            section1->globaltie.sigmax1[1] = 0.0;
            section1->globaltie.sigmax1[2] = 0.0;
            section1->globaltie.sigmax2[0] = 0.0;
            section1->globaltie.sigmax2[1] = 1.0;
            section1->globaltie.sigmax2[2] = 0.0;
            section1->globaltie.sigmax3[0] = 0.0;
            section1->globaltie.sigmax3[1] = 0.0;
            section1->globaltie.sigmax3[2] = 1.0;
            mbnavadjustmerge_floor_globaltie_sigmas(&section1->globaltie);
          }
          else {
            section1->globaltie.status = MBNA_TIE_NONE;
            section1->globaltie.snav = MBNA_SELECT_NONE;
            section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
            section1->globaltie.offset_x = 0.0;
            section1->globaltie.offset_y = 0.0;
            section1->globaltie.offset_x_m = 0.0;
            section1->globaltie.offset_y_m = 0.0;
            section1->globaltie.offset_z_m = 0.0;
            section1->globaltie.sigmar1 = 0.0;
            section1->globaltie.sigmar2 = 0.0;
            section1->globaltie.sigmar3 = 0.0;
            section1->globaltie.sigmax1[0] = 0.0;
            section1->globaltie.sigmax1[1] = 0.0;
            section1->globaltie.sigmax1[2] = 0.0;
            section1->globaltie.sigmax2[0] = 0.0;
            section1->globaltie.sigmax2[1] = 0.0;
            section1->globaltie.sigmax2[2] = 0.0;
            section1->globaltie.sigmax3[0] = 0.0;
            section1->globaltie.sigmax3[1] = 0.0;
            section1->globaltie.sigmax3[2] = 0.0;
          }
          section1->globaltie.inversion_offset_x = 0.0;
          section1->globaltie.inversion_offset_y = 0.0;
          section1->globaltie.inversion_offset_x_m = 0.0;
          section1->globaltie.inversion_offset_y_m = 0.0;
          section1->globaltie.inversion_offset_z_m = 0.0;
          section1->globaltie.dx_m = 0.0;
          section1->globaltie.dy_m = 0.0;
          section1->globaltie.dz_m = 0.0;
          section1->globaltie.sigma_m = 0.0;
          section1->globaltie.dr1_m = 0.0;
          section1->globaltie.dr2_m = 0.0;
          section1->globaltie.dr3_m = 0.0;
          section1->globaltie.rsigma_m = 0.0;
        }
      }
      break;

    case MOD_MODE_SET_GLOBAL_TIE_XYZ:
      fprintf(stderr, "\nCommand set-global-tie-xyz=%4.4d:%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].snav2);

      /* if this file, section, and snav exists apply the global tie as XYZ
          if the file and section exist but the snav does not then
          unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          if (mods[imod].snav1 >= 0 && mods[imod].snav1 < section1->num_snav) {
            section1->globaltie.status = MBNA_TIE_XYZ;
            section1->globaltie.snav = mods[imod].snav1;
            mbnavadjustmerge_default_globaltie_sigmas(&section1->globaltie);
          }
          else {
            section1->globaltie.status = MBNA_TIE_NONE;
            section1->globaltie.snav = MBNA_SELECT_NONE;
          }
        }
      }
      break;

    case MOD_MODE_SET_GLOBAL_TIE_XY:
      fprintf(stderr, "\nCommand set-global-tie-xyonly=%4.4d:%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].snav2);

      /* if this file, section, and snav exists apply the global tie as XY-only
          if the file and section exist but the snav does not then
          unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          if (mods[imod].snav1 >= 0 && mods[imod].snav1 < section1->num_snav) {
            section1->globaltie.status = MBNA_TIE_XY;
            section1->globaltie.snav = mods[imod].snav1;
            mbnavadjustmerge_default_globaltie_sigmas(&section1->globaltie);
          }
          else {
            section1->globaltie.status = MBNA_TIE_NONE;
            section1->globaltie.snav = MBNA_SELECT_NONE;
          }
        }
      }
      break;

    case MOD_MODE_SET_GLOBAL_TIE_Z:
      fprintf(stderr, "\nCommand set-global-tie-zonly=%4.4d:%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].snav2);

      /* if this file, section, and snav exists apply the global tie as Z-only
          if the file and section exist but the snav does not then
          unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          if (mods[imod].snav1 >= 0 && mods[imod].snav1 < section1->num_snav) {
            section1->globaltie.status = MBNA_TIE_Z;
            section1->globaltie.snav = mods[imod].snav1;
            mbnavadjustmerge_default_globaltie_sigmas(&section1->globaltie);
          }
          else {
            section1->globaltie.status = MBNA_TIE_NONE;
            section1->globaltie.snav = MBNA_SELECT_NONE;
          }
        }
      }
      break;

    case MOD_MODE_SET_ALL_GLOBAL_TIES_XYZ:
      fprintf(stderr, "\nCommand set-all-global-ties-xyz\n");

      /* set all existing global ties to XYZ */
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          file = &project_output.files[ifile];
          for (int isection = 0; isection < file->num_sections; isection++) {
              section1 = &file->sections[isection];
              if (section1->globaltie.status != MBNA_TIE_NONE) {
                  section1->globaltie.status = MBNA_TIE_XYZ;
              }
          }
      }
      break;

    case MOD_MODE_SET_ALL_GLOBAL_TIES_XY:
      fprintf(stderr, "\nCommand set-all-global-ties-xyonly\n");

      /* set all existing global ties to XY-only */
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          file = &project_output.files[ifile];
          for (int isection = 0; isection < file->num_sections; isection++) {
              section1 = &file->sections[isection];
              if (section1->globaltie.status != MBNA_TIE_NONE) {
                  section1->globaltie.status = MBNA_TIE_XY;
              }
          }
      }
      break;

    case MOD_MODE_SET_ALL_GLOBAL_TIES_Z:
      fprintf(stderr, "\nCommand set-all-global-ties-zonly\n");

      /* set all existing global ties to Z-only */
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          file = &project_output.files[ifile];
          for (int isection = 0; isection < file->num_sections; isection++) {
              section1 = &file->sections[isection];
              if (section1->globaltie.status != MBNA_TIE_NONE) {
                  section1->globaltie.status = MBNA_TIE_Z;
              }
          }
      }
      break;

    case MOD_MODE_UNSET_GLOBAL_TIE:
      fprintf(stderr, "\nCommand unset-global-tie=%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1);

      /* if this file and section exists unset the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          section1->globaltie.status = MBNA_TIE_NONE;
                    section1->globaltie.snav = MBNA_SELECT_NONE;
                    section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
                    section1->globaltie.offset_x = 0.0;
                    section1->globaltie.offset_y = 0.0;
                    section1->globaltie.offset_x_m = 0.0;
                    section1->globaltie.offset_y_m = 0.0;
                    section1->globaltie.offset_z_m = 0.0;
                    section1->globaltie.sigmar1 = 0.0;
                    section1->globaltie.sigmar2 = 0.0;
                    section1->globaltie.sigmar3 = 0.0;
                    section1->globaltie.sigmax1[0] = 0.0;
                    section1->globaltie.sigmax1[1] = 0.0;
                    section1->globaltie.sigmax1[2] = 0.0;
                    section1->globaltie.sigmax2[0] = 0.0;
                    section1->globaltie.sigmax2[1] = 0.0;
                    section1->globaltie.sigmax2[2] = 0.0;
                    section1->globaltie.sigmax3[0] = 0.0;
                    section1->globaltie.sigmax3[1] = 0.0;
                    section1->globaltie.sigmax3[2] = 0.0;
                    section1->globaltie.inversion_offset_x = 0.0;
                    section1->globaltie.inversion_offset_y = 0.0;
                    section1->globaltie.inversion_offset_x_m = 0.0;
                    section1->globaltie.inversion_offset_y_m = 0.0;
                    section1->globaltie.inversion_offset_z_m = 0.0;
                    section1->globaltie.dx_m = 0.0;
                    section1->globaltie.dy_m = 0.0;
                    section1->globaltie.dz_m = 0.0;
                    section1->globaltie.sigma_m = 0.0;
                    section1->globaltie.dr1_m = 0.0;
                    section1->globaltie.dr2_m = 0.0;
                    section1->globaltie.dr3_m = 0.0;
                    section1->globaltie.rsigma_m = 0.0;
        }
      }
      break;

    case MOD_MODE_UNSET_ALL_GLOBAL_TIES:
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          file = &project_output.files[ifile];
          for (int isection = 0; isection < file->num_sections; isection++) {
              section1 = &file->sections[isection];
              if (section1->globaltie.status != MBNA_TIE_NONE) {
                  section1->globaltie.status = MBNA_TIE_NONE;
                  section1->globaltie.snav = 0;
                  section1->globaltie.status = MBNA_TIE_NONE;
                  section1->globaltie.snav = MBNA_SELECT_NONE;
                  section1->globaltie.inversion_status = MBNA_INVERSION_NONE;
                  section1->globaltie.offset_x = 0.0;
                  section1->globaltie.offset_y = 0.0;
                  section1->globaltie.offset_x_m = 0.0;
                  section1->globaltie.offset_y_m = 0.0;
                  section1->globaltie.offset_z_m = 0.0;
                  section1->globaltie.sigmar1 = 0.0;
                  section1->globaltie.sigmar2 = 0.0;
                  section1->globaltie.sigmar3 = 0.0;
                  section1->globaltie.sigmax1[0] = 0.0;
                  section1->globaltie.sigmax1[1] = 0.0;
                  section1->globaltie.sigmax1[2] = 0.0;
                  section1->globaltie.sigmax2[0] = 0.0;
                  section1->globaltie.sigmax2[1] = 0.0;
                  section1->globaltie.sigmax2[2] = 0.0;
                  section1->globaltie.sigmax3[0] = 0.0;
                  section1->globaltie.sigmax3[1] = 0.0;
                  section1->globaltie.sigmax3[2] = 0.0;
                  section1->globaltie.inversion_offset_x = 0.0;
                  section1->globaltie.inversion_offset_y = 0.0;
                  section1->globaltie.inversion_offset_x_m = 0.0;
                  section1->globaltie.inversion_offset_y_m = 0.0;
                  section1->globaltie.inversion_offset_z_m = 0.0;
                  section1->globaltie.dx_m = 0.0;
                  section1->globaltie.dy_m = 0.0;
                  section1->globaltie.dz_m = 0.0;
                  section1->globaltie.sigma_m = 0.0;
                  section1->globaltie.dr1_m = 0.0;
                  section1->globaltie.dr2_m = 0.0;
                  section1->globaltie.dr3_m = 0.0;
                  section1->globaltie.rsigma_m = 0.0;
              }
          }
      }
      break;

    case MOD_MODE_SHIFT_GLOBAL_TIE:
      fprintf(stderr, "\nCommand shift-global-tie=%4.4d:%4.4d/%.3f/%.3f/%.3f\n", 
                      mods[imod].file1, mods[imod].section1, 
                      mods[imod].xoffset, mods[imod].yoffset, mods[imod].zoffset);

      /* if this file and section exists and global tie exists shift the global tie */
      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = (struct mbna_file *)&project_output.files[mods[imod].file1];
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          section1 = (struct mbna_section *)&file1->sections[mods[imod].section1];
          if (section1->globaltie.status != MBNA_TIE_NONE) {
            section1->globaltie.offset_x_m += mods[imod].xoffset;
            section1->globaltie.offset_y_m += mods[imod].yoffset;
            section1->globaltie.offset_z_m += mods[imod].zoffset;
            mb_coor_scale(verbose, 0.5 * (section1->latmin + section1->latmax),
                                    &mtodeglon, &mtodeglat);
            section1->globaltie.offset_x = section1->globaltie.offset_x_m * mtodeglon;
            section1->globaltie.offset_y = section1->globaltie.offset_y_m * mtodeglat;
          }
        }
      }
      break;

    case MOD_MODE_SHIFT_ALL_GLOBAL_TIES:
      fprintf(stderr, "\nCommand shift-all-global-ties=%.3f/%.3f/%.3f\n", 
                      mods[imod].xoffset, mods[imod].yoffset, mods[imod].zoffset);

      /* loop over all sections shifting any global ties */
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          file1 = &project_output.files[ifile];
          for (int isection = 0; isection < file1->num_sections; isection++) {
              section1 = &file1->sections[isection];

              if (section1->globaltie.status != MBNA_TIE_NONE) {
                section1->globaltie.offset_x_m += mods[imod].xoffset;
                section1->globaltie.offset_y_m += mods[imod].yoffset;
                section1->globaltie.offset_z_m += mods[imod].zoffset;
                mb_coor_scale(verbose, 0.5 * (section1->latmin + section1->latmax),
                                        &mtodeglon, &mtodeglat);
                section1->globaltie.offset_x = section1->globaltie.offset_x_m * mtodeglon;
                section1->globaltie.offset_y = section1->globaltie.offset_y_m * mtodeglat;
              }
          }
      }
      break;

    case MOD_MODE_ADD_CROSSING:
      fprintf(stderr, "\nCommand add-crossing=%4.4d:%4.4d/%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].file2, mods[imod].section2);

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
        }
      }

      /* if the crossing does not exist, create it - but only if the
          file/section references are actually valid */
      if (!found_crossing) {
        if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files &&
            mods[imod].file2 >= 0 && mods[imod].file2 < project_output.num_files &&
            mods[imod].section1 >= 0 && mods[imod].section1 < project_output.files[mods[imod].file1].num_sections &&
            mods[imod].section2 >= 0 && mods[imod].section2 < project_output.files[mods[imod].file2].num_sections) {
          /* allocate mbna_crossing array if needed */
          bool alloc_ok = true;
          if (project_output.num_crossings_alloc <= project_output.num_crossings) {
            struct mbna_crossing *crossings_tmp = (struct mbna_crossing *)realloc(
                project_output.crossings,
                sizeof(struct mbna_crossing) * mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc));
            if (crossings_tmp != NULL) {
              project_output.crossings = crossings_tmp;
              project_output.num_crossings_alloc = mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc);
            }
            else {
              alloc_ok = false;
              status = MB_FAILURE;
              error = MB_ERROR_MEMORY_FAIL;
            }
          }

          if (alloc_ok) {
            /* add crossing to list */
            crossing = (struct mbna_crossing *)&project_output.crossings[project_output.num_crossings];
            crossing->status = MBNA_CROSSING_STATUS_NONE;
            crossing->truecrossing = false;
            crossing->overlap = 0;
            crossing->file_id_1 = mods[imod].file1;
            crossing->section_1 = mods[imod].section1;
            crossing->file_id_2 = mods[imod].file2;
            crossing->section_2 = mods[imod].section2;
            crossing->num_ties = 0;
            current_crossing = project_output.num_crossings;
            project_output.num_crossings++;

            /* only look up file1/file2 (for the block numbers in the message
                below) after crossing->file_id_1/2 have actually been assigned */
            file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
            file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
            fprintf(stderr, "Added crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                    crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          }
        }
        else {
          fprintf(stderr, "Invalid add-crossing=%4.4d:%4.4d/%4.4d:%4.4d - file/section out of range, crossing not added\n",
                  mods[imod].file1, mods[imod].section1, mods[imod].file2, mods[imod].section2);
        }
      }
      break;

    case MOD_MODE_IMPORT_DATA:
      fprintf(stderr, "\nCommand import%s=%s%s%d\n", mods[imod].flag1 ? "-as-survey" : "", mods[imod].path1,
              mods[imod].format1 >= 0 ? ":" : " (format:", mods[imod].format1);
      status = mbnavadjust_import_data(verbose, &project_output, mods[imod].path1, mods[imod].format1,
                                       mods[imod].flag1, &error);
      if (status == MB_SUCCESS) {
        fprintf(stderr, "Import succeeded:\n\t%s\n\t%d files total\n", mods[imod].path1, project_output.num_files);
      }
      else {
        fprintf(stderr, "Import failed:\n\t%s\n", mods[imod].path1);
      }
      break;

    case MOD_MODE_FIND_CROSSINGS:
      fprintf(stderr, "\nCommand find-crossings\n");
      status = mbnavadjust_findcrossings(verbose, &project_output, &error);
      fprintf(stderr, "Found crossings:\n\t%d crossings\n\t%d true crossings\n", project_output.num_crossings,
              project_output.num_truecrossings);
      break;

    case MOD_MODE_AUTOPICK:
      fprintf(stderr, "\nCommand autopick%s crossing-type:%d scope:%d survey:%d survey2:%d file:%d section:%d "
              "overlap-threshold:%.1f\n",
              mods[imod].flag1 ? "" : "-horizontal", autopick_crossing_type, autopick_scope_mode,
              autopick_survey_select, autopick_survey_select2, autopick_file_select, autopick_section_select,
              autopick_overlap_threshold);
      status = mbnavadjust_autopick(verbose, &project_output, autopick_crossing_type, autopick_scope_mode,
                                    autopick_survey_select, autopick_survey_select1, autopick_survey_select2,
                                    autopick_file_select, autopick_section_select, autopick_overlap_threshold,
                                    mods[imod].flag1, NULL, &error);
      fprintf(stderr, "Autopick complete:\n\t%d crossings\n\t%d ties\n", project_output.num_crossings,
              project_output.num_ties);
      break;

    case MOD_MODE_INVERT_NAVIGATION:
      fprintf(stderr, "\nCommand invert-navigation\n");
      status = mbnavadjust_invertnav(verbose, &project_output);
      fprintf(stderr, "Inversion complete:\n\tinversion status:%d\n", project_output.inversion_status);
      break;

    case MOD_MODE_UPDATE_GRIDS:
      fprintf(stderr, "\nCommand update-grids\n");
      status = mbnavadjust_updategrid(verbose, &project_output);
      fprintf(stderr, "Grid update complete:\n\tgrid status:%d\n", project_output.grid_status);
      break;

    case MOD_MODE_APPLY_NAVIGATION:
      fprintf(stderr, "\nCommand apply-navigation\n");
      status = mbnavadjust_applynav(verbose, &project_output);
      fprintf(stderr, "Navigation applied.\n");
      break;

    case MOD_MODE_SET_TIE_VALUES_ALL:
    case MOD_MODE_SET_TIE_VALUES_XYZ:
    case MOD_MODE_SET_TIE_VALUES_Z:
      if (mods[imod].mode == MOD_MODE_SET_TIE_VALUES_ALL)
        fprintf(stderr, "\nCommand set-tie=%4.4d:%4.4d/%4.4d:%4.4d/%.3f/%.3f/%.3f/%.3f/%.3f/%.3f\n", mods[imod].file1,
              mods[imod].section1, mods[imod].file2, mods[imod].section2, mods[imod].xoffset, mods[imod].yoffset,
              mods[imod].zoffset, mods[imod].xsigma, mods[imod].ysigma, mods[imod].zsigma);
      else if (mods[imod].mode == MOD_MODE_SET_TIE_VALUES_XYZ)
        fprintf(stderr, "\nCommand set-tie=%4.4d:%4.4d/%4.4d:%4.4d/%.3f/%.3f/%.3f\n", mods[imod].file1,
              mods[imod].section1, mods[imod].file2, mods[imod].section2, mods[imod].xoffset, mods[imod].yoffset,
              mods[imod].zoffset);
      else if (mods[imod].mode == MOD_MODE_SET_TIE_VALUES_Z)
        fprintf(stderr, "\nCommand set-tie=%4.4d:%4.4d/%4.4d:%4.4d///%.3f\n", mods[imod].file1,
              mods[imod].section1, mods[imod].file2, mods[imod].section2, mods[imod].zoffset);

      /* validate file/section indices before using them to index
          project_output.files[]/sections[] below - mirrors the guard
          used for --add-crossing above */
      if (mods[imod].file1 < 0 || mods[imod].file1 >= project_output.num_files ||
          mods[imod].file2 < 0 || mods[imod].file2 >= project_output.num_files ||
          mods[imod].section1 < 0 || mods[imod].section1 >= project_output.files[mods[imod].file1].num_sections ||
          mods[imod].section2 < 0 || mods[imod].section2 >= project_output.files[mods[imod].file2].num_sections) {
        fprintf(stderr, "Invalid set-tie=%4.4d:%4.4d/%4.4d:%4.4d - file/section out of range, tie not set\n",
                mods[imod].file1, mods[imod].section1, mods[imod].file2, mods[imod].section2);
        break;
      }

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
      }

      /* if the crossing does not exist, create it */
      bool crossing_ok = found_crossing;
      if (!found_crossing) {
        /* allocate mbna_crossing array if needed */
        bool alloc_ok = true;
        if (project_output.num_crossings_alloc <= project_output.num_crossings) {
          struct mbna_crossing *crossings_tmp = (struct mbna_crossing *)realloc(
              project_output.crossings,
              sizeof(struct mbna_crossing) * mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc));
          if (crossings_tmp != NULL) {
            project_output.crossings = crossings_tmp;
            project_output.num_crossings_alloc = mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc);
          }
          else {
            alloc_ok = false;
            status = MB_FAILURE;
            error = MB_ERROR_MEMORY_FAIL;
          }
        }

        /* add crossing to list - but only if the array growth above (if
            any was needed) actually succeeded */
        if (alloc_ok) {
          current_crossing = project_output.num_crossings;
          crossing = (struct mbna_crossing *)&project_output.crossings[current_crossing];
          crossing->status = MBNA_CROSSING_STATUS_NONE;
          crossing->truecrossing = false;
          crossing->overlap = 0;
          crossing->file_id_1 = mods[imod].file1;
          crossing->section_1 = mods[imod].section1;
          crossing->file_id_2 = mods[imod].file2;
          crossing->section_2 = mods[imod].section2;
          crossing->num_ties = 0;
          current_crossing = project_output.num_crossings;
          project_output.num_crossings++;
          crossing_ok = true;

          /* only look up file1/file2 (for the block numbers in the message
              below) after crossing->file_id_1/2 have actually been assigned */
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Added crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
        }
      }

      /* if the tie does not exist, create it - guard against a prior
          allocation failure above having left crossing unset/stale */
      bool existing_tie = true;
      if (crossing_ok && crossing->num_ties == 0) {

        existing_tie = false;

        /* add tie and set number */
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        section1 = (struct mbna_section *)&file1->sections[crossing->section_1];
        section2 = (struct mbna_section *)&file2->sections[crossing->section_2];
        crossing->num_ties++;
        project_output.num_ties++;
        tie = &crossing->ties[0];

        if (crossing->status == MBNA_CROSSING_STATUS_NONE) {
          project_output.num_crossings_analyzed++;
          if (crossing->truecrossing)
            project_output.num_truecrossings_analyzed++;
        }
        crossing->status = MBNA_CROSSING_STATUS_SET;

        /* use midpoint nav points */
        tie->snav_1 = section1->num_snav / 2;
        tie->snav_2 = section2->num_snav / 2;

        fprintf(stderr, "Added tie: %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d\n", current_crossing, 0,
                file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block, crossing->file_id_2,
                crossing->section_2, tie->snav_2);
      }

      /* set the tie parameters */
      for (int itie = 0; crossing_ok && itie < crossing->num_ties; itie++) {
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        section1 = (struct mbna_section *)&file1->sections[crossing->section_1];
        section2 = (struct mbna_section *)&file2->sections[crossing->section_2];
        tie = &crossing->ties[itie];
        tie->status = MBNA_TIE_XYZ;
        tie->snav_1_time_d = section1->snav_time_d[tie->snav_1];
        tie->snav_2_time_d = section2->snav_time_d[tie->snav_2];
        mb_coor_scale(verbose, 0.25 * (section1->latmin + section1->latmax + section2->latmin + section2->latmax),
                      &mtodeglon, &mtodeglat);
        if (!existing_tie || mods[imod].mode == MOD_MODE_SET_TIE_VALUES_ALL
          || mods[imod].mode == MOD_MODE_SET_TIE_VALUES_XYZ) {
          tie->offset_x = mods[imod].xoffset * mtodeglon;
          tie->offset_y = mods[imod].yoffset * mtodeglat;
          tie->offset_x_m = mods[imod].xoffset;
          tie->offset_y_m = mods[imod].yoffset;
        }
        tie->offset_z_m = mods[imod].zoffset;
        if (!existing_tie || mods[imod].mode == MOD_MODE_SET_TIE_VALUES_ALL) {
          tie->sigmar1 = mods[imod].xsigma;
          tie->sigmax1[0] = 1.0;
          tie->sigmax1[1] = 0.0;
          tie->sigmax1[2] = 0.0;
          tie->sigmar2 = mods[imod].ysigma;
          tie->sigmax2[0] = 0.0;
          tie->sigmax2[1] = 1.0;
          tie->sigmax2[2] = 0.0;
          tie->sigmar3 = mods[imod].zsigma;
          tie->sigmax3[0] = 0.0;
          tie->sigmax3[1] = 0.0;
          tie->sigmax3[2] = 1.0;
        }
        tie->inversion_offset_x = section2->snav_lon_offset[tie->snav_2] - section1->snav_lon_offset[tie->snav_1];
        tie->inversion_offset_y = section2->snav_lat_offset[tie->snav_2] - section1->snav_lat_offset[tie->snav_1];
        tie->inversion_offset_x_m = tie->inversion_offset_x / mtodeglon;
        tie->inversion_offset_y_m = tie->inversion_offset_y / mtodeglat;
        tie->inversion_offset_z_m = section2->snav_z_offset[tie->snav_2] - section1->snav_z_offset[tie->snav_1];
        tie->inversion_status = MBNA_INVERSION_NONE;
        if (project_output.inversion_status == MBNA_INVERSION_CURRENT)
          project_output.inversion_status = MBNA_INVERSION_OLD;
        project_output.grid_status = MBNA_GRID_OLD;

        /* augment tie counts for snavs only for a newly added tie */
        if (!existing_tie) {
          section1->snav_num_ties[tie->snav_1]++;
          section2->snav_num_ties[tie->snav_2]++;
        }

        fprintf(stderr,
                "Set tie offsets:       %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                current_crossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m, tie->offset_z_m);
      }

      break;

    case MOD_MODE_SET_TIE_XYZ:
      fprintf(stderr, "\nCommand set-tie-xyz=%4.4d:%4.4d/%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].file2, mods[imod].section2);

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
      }

      /* set the tie parameters */
      if (found_crossing) {
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          tie->status = MBNA_TIE_XYZ;

          fprintf(stderr,
                  "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                  current_crossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                  file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                  tie->offset_z_m);
        }
      }

      break;

    case MOD_MODE_SET_TIE_XY:
      fprintf(stderr, "\nCommand set-tie-xy=%4.4d:%4.4d/%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].file2, mods[imod].section2);

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
      }

      /* set the tie parameters */
      if (found_crossing) {
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          tie->status = MBNA_TIE_XY;

          fprintf(stderr,
                  "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                  current_crossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                  file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                  tie->offset_z_m);
        }
      }

      break;

    case MOD_MODE_SET_TIE_Z:
      fprintf(stderr, "\nCommand set-tie-z=%4.4d:%4.4d/%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].file2, mods[imod].section2);

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
          crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        }
      }

      /* set the tie parameters */
      if (found_crossing) {
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          tie->status = MBNA_TIE_Z;

          fprintf(stderr,
                  "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                  current_crossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                  file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                  tie->offset_z_m);
        }
      }

      break;

    case MOD_MODE_SET_TIES_XYZ_ALL:
      fprintf(stderr, "\nCommand set-ties-xyz-all=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ties, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          if (tie->status != MBNA_TIE_XYZ) {
            tie->status = MBNA_TIE_XYZ;

            fprintf(
                stderr,
                "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_ALL:
      fprintf(stderr, "\nCommand set-ties-xy-all=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ties, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          if (tie->status != MBNA_TIE_XY) {
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_Z_ALL:
      fprintf(stderr, "\nCommand set-ties-z-all=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ties, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          if (tie->status != MBNA_TIE_Z) {
            tie->status = MBNA_TIE_Z;

            fprintf(
                stderr,
                "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XYZ_FILE:
      fprintf(stderr, "\nCommand set-ties-xyz-with-file=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ones with specified file, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_1 == mods[imod].file1 || crossing->file_id_2 == mods[imod].file2) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XYZ;

            fprintf(
                stderr,
                "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_FILE:
      fprintf(stderr, "\nCommand set-ties-xy-with-file=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ones with specified file, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_1 == mods[imod].file1 || crossing->file_id_2 == mods[imod].file2) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_Z_FILE:
      fprintf(stderr, "\nCommand set-ties-z-with-file=%4.4d\n", mods[imod].file1);

      /* loop over all crossings looking for ones with specified file, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_1 == mods[imod].file1 || crossing->file_id_2 == mods[imod].file2) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_Z;

            fprintf(
                stderr,
                "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XYZ_SURVEY:
      fprintf(stderr, "\nCommand set-ties-xyz-with-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 ||
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XYZ;

            fprintf(
                stderr,
                "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_SURVEY:
      fprintf(stderr, "\nCommand set-ties-xy-with-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 ||
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_Z_SURVEY:
      fprintf(stderr, "\nCommand set-ties-z-with-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 ||
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_Z;

            fprintf(
                stderr,
                "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XYZ_BYSURVEY:
      fprintf(stderr, "\nCommand set-ties-xyz-by-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XYZ;

            fprintf(
                stderr,
                "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_BYSURVEY:
      fprintf(stderr, "\nCommand set-ties-xy-by-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_Z_BYSURVEY:
      fprintf(stderr, "\nCommand set-ties-z-by-survey=%2.2d\n", mods[imod].survey1);

      /* loop over all crossings looking for ones with specified survey, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
            project_output.files[crossing->file_id_2].block == mods[imod].survey1) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_Z;

            fprintf(
                stderr,
                "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XYZ_BLOCK:
      fprintf(stderr, "\nCommand set-ties-xyz-by-block=%2.2d/%2.2d\n", mods[imod].survey1, mods[imod].survey2);

      /* loop over all crossings looking for ones with specified surveys, then set the tie modes */
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_2].block == mods[imod].survey2) ||
            (project_output.files[crossing->file_id_2].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_1].block == mods[imod].survey2)) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XYZ;

            fprintf(
                stderr,
                "Set tie mode XYZ:      %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_BLOCK:
      fprintf(stderr, "\nCommand set-ties-xy-by-block=%2.2d/%2.2d\n", mods[imod].survey1, mods[imod].survey2);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_2].block == mods[imod].survey2) ||
            (project_output.files[crossing->file_id_2].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_1].block == mods[imod].survey2)) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_Z_BLOCK:
      fprintf(stderr, "\nCommand set-ties-z-by-block=%2.2d/%2.2d\n", mods[imod].survey1, mods[imod].survey2);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_2].block == mods[imod].survey2) ||
            (project_output.files[crossing->file_id_2].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_1].block == mods[imod].survey2)) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_Z;

            fprintf(
                stderr,
                "Set tie mode Z-only:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_ZOFFSET_BLOCK:
      fprintf(stderr, "\nCommand set-ties-zoffset-by-block=%2.2d/%2.2d/%f\n", mods[imod].survey1, mods[imod].survey2,
              mods[imod].zoffset);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_2].block == mods[imod].survey2) ||
            (project_output.files[crossing->file_id_2].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_1].block == mods[imod].survey2)) {
          for (int itie = 0; itie < crossing->num_ties; itie++) {
            tie = &crossing->ties[itie];
            tie->offset_z_m = mods[imod].zoffset;

            fprintf(stderr,
                    "Set tie zoffset:   %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                    icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                    file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m,
                    tie->offset_y_m, tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_SET_TIES_XY_BY_TIME:
      fprintf(stderr, "\nCommand set-ties-xyonly-by-time=%f\n", mods[imod].dt);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          fprintf(stderr,
                  "Testing by time:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                  icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                  crossing->file_id_2, crossing->section_2, tie->snav_2, tie->snav_2_time_d, tie->snav_1_time_d,
                  fabs(tie->snav_2_time_d - tie->snav_1_time_d));
          if (fabs(tie->snav_2_time_d - tie->snav_1_time_d) >= mods[imod].dt) {
            tie = &crossing->ties[itie];
            tie->status = MBNA_TIE_XY;

            fprintf(
                stderr,
                "Set tie mode XY-only:  %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                icrossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                tie->offset_z_m);
          }
        }
      }
      break;

    case MOD_MODE_UNSET_TIE:
      fprintf(stderr, "\nCommand unset-tie=%4.4d:%4.4d/%4.4d:%4.4d\n", mods[imod].file1, mods[imod].section1,
              mods[imod].file2, mods[imod].section2);

      /* check to see if this crossing already exists */
      found_crossing = false;
      for (int icrossing = 0; icrossing < project_output.num_crossings && !found_crossing; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->file_id_2 == mods[imod].file1 && crossing->file_id_1 == mods[imod].file2 &&
            crossing->section_2 == mods[imod].section1 && crossing->section_1 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
        }
        else if (crossing->file_id_1 == mods[imod].file1 && crossing->file_id_2 == mods[imod].file2 &&
                 crossing->section_1 == mods[imod].section1 && crossing->section_2 == mods[imod].section2) {
          found_crossing = true;
          current_crossing = icrossing;
        }
      }

      /* unset the ties associated with this crossing */
      if (found_crossing && crossing->num_ties > 0) {
        mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);

        fprintf(stderr, "Unset tie:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
      }
      break;

    case MOD_MODE_UNSET_TIES_FILE:
      fprintf(stderr, "\nCommand unset-ties-with-file=%d\n", mods[imod].file1);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        if (crossing->num_ties > 0
            && (crossing->file_id_1 == mods[imod].file1
                || crossing->file_id_2 == mods[imod].file1)) {
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Unset tie(s) of crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);
        }
      }
      break;

    case MOD_MODE_UNSET_TIES_SURVEY:
      fprintf(stderr, "\nCommand unset-ties-with-survey=%d\n", mods[imod].survey1);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        if (crossing->num_ties > 0
            && (project_output.files[crossing->file_id_1].block == mods[imod].survey1 ||
                project_output.files[crossing->file_id_2].block == mods[imod].survey1)) {
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Unset tie(s) of crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);
        }
      }
      break;

    case MOD_MODE_UNSET_TIES_BYSURVEY:
      fprintf(stderr, "\nCommand unset-ties-by-survey=%d\n", mods[imod].survey1);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        if (crossing->num_ties > 0
            && (project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
                project_output.files[crossing->file_id_2].block == mods[imod].survey1)) {
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Unset tie(s) of crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);
        }
      }
      break;

    case MOD_MODE_UNSET_TIES_BLOCK:
      fprintf(stderr, "\nCommand unset-ties-by-block=%d/%d\n", mods[imod].survey1, mods[imod].survey2);

      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        if (crossing->num_ties > 0
            && ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
                  project_output.files[crossing->file_id_2].block == mods[imod].survey2)
              || (project_output.files[crossing->file_id_1].block == mods[imod].survey2 &&
                  project_output.files[crossing->file_id_2].block == mods[imod].survey1))) {
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Unset tie(s) of crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);
        }
      }
      break;

    case MOD_MODE_UNSET_TIES_ALL:
      fprintf(stderr, "\nCommand unset-ties-all\n");

	  int num_crossings_unset = 0;
	  int num_ties_unset = 0;
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        if (crossing->num_ties > 0) {
          file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
          file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
          fprintf(stderr, "Unset tie(s) of crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
	  	  	num_crossings_unset ++;
	  	  	num_ties_unset += crossing->num_ties;
          mbnavadjustmerge_unset_crossing_ties(&project_output, crossing);
        }
      }
      fprintf(stderr, "  %d crossings unset\n", num_crossings_unset);
      fprintf(stderr, "  %d ties unset\n", num_ties_unset);
      break;

    case MOD_MODE_SKIP_UNSET_CROSSINGS:
      fprintf(stderr, "\nCommand skip-unset-crossings\n");

      int num_crossings_skipped = 0;
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->num_ties == 0) {
          crossing->status = MBNA_CROSSING_STATUS_SKIP;
          num_crossings_skipped++;
          //fprintf(stderr, "Set crossing status to skip:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", icrossing,
          //        file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
          //        crossing->section_2);
        }
      }
      fprintf(stderr, "  %d crossings skipped\n", num_crossings_skipped);
      break;

    case MOD_MODE_UNSET_SKIPPED_CROSSINGS:
      fprintf(stderr, "\nCommand unset-skipped-crossings\n");

	  num_crossings_unset = 0;
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (crossing->status == MBNA_CROSSING_STATUS_SKIP) {
          crossing->status = MBNA_CROSSING_STATUS_NONE;
	  	  num_crossings_unset++;
          // fprintf(stderr, "Unset skipped crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", icrossing,
          //         file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
          //         crossing->section_2);
        }
      }
      fprintf(stderr, "  %d crossings unset\n", num_crossings_unset);
      break;

    case MOD_MODE_UNSET_SKIPPED_CROSSINGS_BLOCK:
      fprintf(stderr, "\nCommand unset-skipped-crossings-by-block=%2.2d/%2.2d\n", mods[imod].survey1, mods[imod].survey2);

	  num_crossings_unset = 0;
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if ((project_output.files[crossing->file_id_1].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_2].block == mods[imod].survey2) ||
            (project_output.files[crossing->file_id_2].block == mods[imod].survey1 &&
             project_output.files[crossing->file_id_1].block == mods[imod].survey2)) {
          if (crossing->status == MBNA_CROSSING_STATUS_SKIP) {
            crossing->status = MBNA_CROSSING_STATUS_NONE;
	  	    num_crossings_unset++;
          	// fprintf(stderr, "Unset skipped crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", icrossing,
            //       file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
            //       crossing->section_2);
          }
        }
      }
      fprintf(stderr, "  %d crossings unset\n", num_crossings_unset);
      break;

    case MOD_MODE_UNSET_SKIPPED_CROSSINGS_BETWEEN_SURVEYS:
      fprintf(stderr, "\nCommand unset-skipped-crossings-between-surveys\n");

 	 num_crossings_unset = 0;
     for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
        file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
        if (project_output.files[crossing->file_id_1].block != project_output.files[crossing->file_id_2].block) {
          if (crossing->status == MBNA_CROSSING_STATUS_SKIP) {
            crossing->status = MBNA_CROSSING_STATUS_NONE;
	  	    num_crossings_unset++;
            fprintf(stderr, "Unset skipped crossing:   %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", icrossing,
                  file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
                  crossing->section_2);
          }
        }
      }
      fprintf(stderr, "  %d crossings unset\n", num_crossings_unset);
      break;

    case MOD_MODE_INSERT_DISCONTINUITY:
      fprintf(stderr, "\nCommand insert-discontinuity=%2.2d:%2.2d\n", mods[imod].file1, mods[imod].section1);

      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = &(project_output.files[mods[imod].file1]);
        section1 = &(file1->sections[mods[imod].section1]);
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          if (section1->continuity) {
            section1->continuity = false;
            fprintf(stderr, "Set discontinuity before survey:file:section :   %2.2d:%4.4d:%4.4d\n", file1->block,
                    mods[imod].file1, mods[imod].section1);
          } else {
            fprintf(stderr, "Discontinuity already exists before survey:file:section :   %2.2d:%4.4d:%4.4d\n", file1->block,
                    mods[imod].file1, mods[imod].section1);
          }
        }
      }
      break;

    case MOD_MODE_REMOVE_DISCONTINUITY:
      fprintf(stderr, "\nCommand remove-discontinuity=%2.2d:%2.2d\n", mods[imod].file1, mods[imod].section1);

      if (mods[imod].file1 >= 0 && mods[imod].file1 < project_output.num_files) {
        file1 = &(project_output.files[mods[imod].file1]);
        section1 = &(file1->sections[mods[imod].section1]);
        if (mods[imod].section1 >= 0 && mods[imod].section1 < file1->num_sections) {
          if (!section1->continuity) {
            section1->continuity = true;
            fprintf(stderr, "Removed discontinuity before survey:file:section :   %2.2d:%4.4d:%4.4d\n", file1->block,
                    mods[imod].file1, mods[imod].section1);
          } else {
            fprintf(stderr, "Discontinuity already exists before survey:file:section :   %2.2d:%4.4d:%4.4d\n", file1->block,
                    mods[imod].file1, mods[imod].section1);
          }
        }
      }
      break;

    case MOD_MODE_MERGE_SURVEYS:
      fprintf(stderr, "\nCommand merge-surveys=%2.2d/%2.2d\n", mods[imod].survey1, mods[imod].survey2);

      /* this command actually merges two adjacent BLOCKS (file1->block),
          not surveys - a single survey can span multiple blocks when it
          contains internal navigation discontinuities, so num_blocks can
          exceed num_surveys and is the counter that must be validated
          against and decremented here, not num_surveys */
      if (mods[imod].survey1 >= 0 && mods[imod].survey1 < project_output.num_blocks
          && mods[imod].survey2 >= 0 && mods[imod].survey2 < project_output.num_blocks
          && mods[imod].survey2 == mods[imod].survey1 + 1) {
        // loop over files, resetting block id for all files with blocks >= survey2 to be one less
        for (int ifile=0; ifile < project_output.num_files; ifile++) {
          file1 = &(project_output.files[ifile]);
          if (file1->block > mods[imod].survey1) {
            if (file1->block == mods[imod].survey2) {
              file1->sections[0].continuity = true;
            }
            file1->block--;
            fprintf(stderr, "Reset file %d to be in block %d instead of %d\n", ifile, file1->block, file1->block +1);
          }
        }
        project_output.num_blocks--;
      }
      break;

    case MOD_MODE_UPDATE_FILE:
      fprintf(stderr, "\nCommand update-file=%2.2d\n", mods[imod].file1);
      status = mbnavadjust_update_file(verbose, &project_output, mods[imod].file1, &error);
      break;

    case MOD_MODE_UPDATE_SURVEY:
      fprintf(stderr, "\nCommand update-survey=%2.2d\n", mods[imod].file1);
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        struct mbna_file *file = &project_output.files[ifile];
        if (file->block == mods[imod].file1) {
		  status = mbnavadjust_update_file(verbose, &project_output, ifile, &error);
		  if (status == MB_SUCCESS) {
			fprintf(stderr, "Updated beam flags for file %d of %d: %s\n",
					  ifile, project_output.num_files, project_output.files[ifile].file);
		  }
		  else {
			fprintf(stderr, "**FAILED to update beam flags for file %d of %d: %s\n",
					  ifile, project_output.num_files, project_output.files[ifile].file);
		  }
	    }
      }
      break;

    case MOD_MODE_UPDATE_ALL_FILES:
      fprintf(stderr, "\nCommand update-all-files\n");
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        status = mbnavadjust_update_file(verbose, &project_output, ifile, &error);
        if (status == MB_SUCCESS) {
          fprintf(stderr, "Updated beam flags for file %d of %d: %s\n",
          			ifile, project_output.num_files, project_output.files[ifile].file);
        }
        else {
          fprintf(stderr, "**FAILED to update beam flags for file %d of %d: %s\n",
          			ifile, project_output.num_files, project_output.files[ifile].file);
        }
      }
      break;

    case MOD_MODE_TRIANGULATE:
      // loop over all files and sections making the triangles for contouring
      project_output.triangle_scale = triangle_scale;
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        mb_pathplus trianglefile;
        struct stat file_status;
        file = &(project_output.files[ifile]);
        for (int isection = 0; isection < file->num_sections; isection++) {
          section = &(file->sections[isection]);
          struct mbna_swathraw *swathraw = NULL;
          struct swath *swath = NULL;
          sprintf(trianglefile, "%s/nvs_%4.4d_%4.4d.mb71.tri", project_output.datadir, ifile, isection);
          const int fstat = stat(trianglefile, &file_status);

          // if triangle file needs to be made (either specified or doesn't exist yet)
          // then load the section, which makes a triangle file if it is missing
          if (triangulate == TRIANGULATE_ALL
                || !(fstat == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR
                      && file_status.st_size > 0)) {
            if (fstat == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
              unlink(trianglefile);
            }
            if (verbose)
              fprintf(stderr,"Triangulating section %2.2d:%4.4d ", ifile, isection);
            status = mbnavadjust_section_load(verbose, &project_output, ifile, isection,
                                              (void **)&swathraw, (void **)&swath, &error);
            status = mbnavadjust_section_unload(verbose, (void **)&swathraw, (void **)&swath, &error);
          }
          else {
            fprintf(stderr,"Skip triangulating section %2.2d:%4.4d - already exists\n", ifile, isection);
          }
        }
      }
      break;

    case MOD_MODE_TRIANGULATE_SECTION:

      // validate file/section indices before using them to index
      // project_output.files[]/sections[] below - mirrors the guard
      // used for --add-crossing
      if (mods[imod].file1 < 0 || mods[imod].file1 >= project_output.num_files ||
          mods[imod].section1 < 0 || mods[imod].section1 >= project_output.files[mods[imod].file1].num_sections) {
        fprintf(stderr, "Invalid triangulate-section=%4.4d:%4.4d - file/section out of range, section not triangulated\n",
                mods[imod].file1, mods[imod].section1);
        break;
      }

      // load the section - triangles will be created if they don't already exist
      project_output.triangle_scale = triangle_scale;
      file1 = &(project_output.files[mods[imod].file1]);
      section1 = &(file1->sections[mods[imod].section1]);
      struct mbna_swathraw *swathraw = NULL;
      struct swath *swath = NULL;
      if (verbose) {
         fprintf(stderr,"Triangulating section %2.2d:%4.4d ", mods[imod].file1, mods[imod].section1);
      }
      status = mbnavadjust_section_load(verbose, &project_output, mods[imod].file1, mods[imod].section1,
                                          (void **)&swathraw, (void **)&swath, &error);
      status = mbnavadjust_section_unload(verbose, (void **)&swathraw, (void **)&swath, &error);
      break;

    case MOD_MODE_UNSET_SHORT_SECTION_TIES:
      fprintf(stderr, "\nCommand unset-short-section-ties\n");

      // loop over all crossings, unsetting ties of crossings with short sections
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &project_output.crossings[icrossing];
        file1 = &project_output.files[crossing->file_id_1];
        section1 = &file1->sections[crossing->section_1];
        file2 = &project_output.files[crossing->file_id_2];
        section2 = &file2->sections[crossing->section_2];
        if (crossing->num_ties > 0 &&
            ((section1->distance < 0.25 * minimum_section_length 
                && section1->num_beams < minimum_section_soundings)
            || (section2->distance < 0.25 * minimum_section_length 
                && section2->num_beams < minimum_section_soundings))) {
          fprintf(stderr, "Unset tie(s) of crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          crossing->num_ties = 0;
          crossing->status = MBNA_CROSSING_STATUS_NONE;
        }
      }
      break;

    case MOD_MODE_SKIP_SHORT_SECTION_CROSSINGS:

      // loop over all crossings, skipping crossings with short sections
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &project_output.crossings[icrossing];
        file1 = &project_output.files[crossing->file_id_1];
        section1 = &file1->sections[crossing->section_1];
        file2 = &project_output.files[crossing->file_id_2];
        section2 = &file2->sections[crossing->section_2];
        if (crossing->status != MBNA_CROSSING_STATUS_SKIP
            && ((section1->distance < 0.25 * minimum_section_length 
                && section1->num_beams < minimum_section_soundings)
            || (section2->distance < 0.25 * minimum_section_length 
                && section2->num_beams < minimum_section_soundings))) {
          fprintf(stderr, "Skip crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", icrossing, file1->block,
                  crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2, crossing->section_2);
          crossing->num_ties = 0;
          crossing->status = MBNA_CROSSING_STATUS_SKIP;
        }
      }
      break;

    case MOD_MODE_REMOVE_SHORT_SECTIONS:

      // loop over all files and sections, merging short sections with the
      // immediately prior sections
      status = mbnavadjust_remove_short_sections(verbose, &project_output, 
                    minimum_section_length, minimum_section_soundings, &error);
      break;

    case MOD_MODE_REMOVE_FILE:
      fprintf(stderr, "\nCommand remove-file=%2.2d\n", mods[imod].file1);

      // validate the file index before removing the file
      if (mods[imod].file1 < 0 || mods[imod].file1 >= project_output.num_files) {
        fprintf(stderr, "Invalid remove-file=%d - file index out of range, file not removed\n", mods[imod].file1);
        break;
      }

      // remove specified file - later file ids shift down by one
      fprintf(stderr, "Removing file %d: %s\n", mods[imod].file1, project_output.files[mods[imod].file1].path);
      status = mbnavadjust_remove_file_by_id(verbose, &project_output,
                    mods[imod].file1, &error);
      break;

    case MOD_MODE_REMOVE_SURVEY:
      fprintf(stderr, "\nCommand remove-survey=%2.2d\n", mods[imod].survey1);

      // validate the survey index before removing the survey
      if (mods[imod].survey1 < 0 || mods[imod].survey1 >= project_output.num_surveys) {
        fprintf(stderr, "Invalid remove-survey=%d - survey index out of range, survey not removed\n", mods[imod].survey1);
        break;
      }

      // remove all files of the specified survey - later survey and file ids shift down
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        if (project_output.files[ifile].survey == mods[imod].survey1)
          fprintf(stderr, "Removing file %d: %s\n", ifile, project_output.files[ifile].path);
      }
      status = mbnavadjust_remove_survey(verbose, &project_output,
                    mods[imod].survey1, &error);
      break;

    case MOD_MODE_REMAKE_MB166_FILES:

      // loop over all files copying *.fnv files from the source files and
      // renaming them *.mb166 files
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        file = &(project_output.files[ifile]);
        mb_pathplus srcfile, dstfile;
        sprintf(srcfile, "%s.fnv", file->path);
        sprintf(dstfile, "%s/nvs_%4.4d.mb166", project_output.datadir, ifile);
        struct stat file_status;
        if (stat(srcfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR
                      && file_status.st_size > 0) {
          mb_copyfile(verbose, srcfile, dstfile, &error);
        }
         else if (stat(file->path, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR
                      && file_status.st_size > 0) {
          mb_command command;
          char qfile[2 * MB_PATH_MAXLINE + 2];
          char qout[2 * MB_PATH_MAXLINE + 2];
          snprintf(command, sizeof(command), "mblist -I %s -OtMXYHScRPr=X=Y+X+Y > %s/nvs_%4.4d.mb166",
                   shell_word(file->path, qfile, sizeof(qfile)), shell_word(project_output.datadir, qout, sizeof(qout)), ifile);
          fprintf(stderr, "Executing in shell: %s\n", command);
          /* int shellstatus = */ mbnavadjust_system(verbose, command);
        }
      }
      break;

    case MOD_MODE_FIX_SENSORDEPTH:

      // reset S_NAV sensordepth values from the *.mb166 files
      for (int ifile = 0; ifile < project_output.num_files; ifile++) {
        file = &(project_output.files[ifile]);
        mb_pathplus npath;
        FILE *nfp = NULL;
        sprintf(npath, "%s/nvs_%4.4d.mb166", project_output.datadir, ifile);
        struct stat file_status;
        if (stat(npath, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR
                      && file_status.st_size > 0 && (nfp = fopen(npath, "r")) != NULL) {
          mb_command buffer;
          char *result;
          int time_i[7];
          double seconds, time_d, navlon, navlat, heading, speed, draft, roll, pitch, heave = 0.0;
          double *nav_time_d, *nav_lon, *nav_lat, *nav_sensordepth = NULL;
          int nnav_alloc = 0;
          while ((result = fgets(buffer, sizeof(buffer), nfp)) == buffer)
            nnav_alloc++;
          rewind(nfp);
          if (nnav_alloc > 0) {
            mb_mallocd(verbose, __FILE__, __LINE__, nnav_alloc * sizeof(double), (void **)&nav_time_d, &error);
            mb_mallocd(verbose, __FILE__, __LINE__, nnav_alloc * sizeof(double), (void **)&nav_lon, &error);
            mb_mallocd(verbose, __FILE__, __LINE__, nnav_alloc * sizeof(double), (void **)&nav_lat, &error);
            mb_mallocd(verbose, __FILE__, __LINE__, nnav_alloc * sizeof(double), (void **)&nav_sensordepth, &error);
            if (error > MB_ERROR_NO_ERROR) {
              error = MB_ERROR_MEMORY_FAIL;
              exit(error);
            }
          }
          if (nnav_alloc > 0 && error == MB_ERROR_NO_ERROR) {
            fprintf(stderr, "Resetting snav_lon, snav_lat, and snav_sensordepth values for file %s\n", file->path);
            bool done = false;
            int nnav = 0;
            while (!done) {
              int nscan = 0;
              if ((result = fgets(buffer, sizeof(buffer), nfp)) != buffer) {
                done = true;
              }
              else if ((nscan = sscanf(buffer, "%d %d %d %d %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &time_i[0],
                                       &time_i[1], &time_i[2], &time_i[3], &time_i[4], &seconds, &time_d, &navlon, &navlat,
                                       &heading, &speed, &draft, &roll, &pitch, &heave)) >= 11) {
                nav_time_d[nnav] = time_d;
                nav_lon[nnav] = navlon;
                nav_lat[nnav] = navlat;
                nav_sensordepth[nnav] = draft - heave;
                nnav++;
              }
            }

            /* now recalculate the lon lat and sensordepth for each s_nav based on the time_d */
            int inavtime = 0;
            for (int isection = 0; isection < file->num_sections; isection++) {
              section = &file->sections[isection];
              for (int isnav = 0; isnav < section->num_snav; isnav++) {
                mb_linear_interp_longitude(verbose, nav_time_d - 1, nav_lon - 1, nnav, section->snav_time_d[isnav], &section->snav_lon[isnav], &inavtime, &error);
                mb_linear_interp_latitude(verbose, nav_time_d - 1, nav_lat - 1, nnav, section->snav_time_d[isnav], &section->snav_lat[isnav], &inavtime, &error);
                mb_linear_interp(verbose, nav_time_d - 1, nav_sensordepth - 1, nnav, section->snav_time_d[isnav], &section->snav_sensordepth[isnav], &inavtime, &error);
              }
            }
            mb_freed(verbose, __FILE__, __LINE__, (void **)&nav_time_d, &error);
            mb_freed(verbose, __FILE__, __LINE__, (void **)&nav_lon, &error);
            mb_freed(verbose, __FILE__, __LINE__, (void **)&nav_lat, &error);
            mb_freed(verbose, __FILE__, __LINE__, (void **)&nav_sensordepth, &error);
            nav_time_d = NULL;
            nav_lon = NULL;
            nav_lat = NULL;
            nav_sensordepth = NULL;
          }
          else {
            fprintf(stderr, "Skipped resetting lon, lat, and sensordepth values for file %s\n", file->path);
          }
        fclose(nfp);
        }
      }
      break;

    }
  }

  /* if specified import ties from a tie list file */
  if (import_tie_list_set) {
    FILE *tfp;
    if ((tfp = fopen(import_tie_list_path, "r")) == NULL) {
      fprintf(stderr, "Unable to open tie list file %s for reading\n", import_tie_list_path);
      status = MB_FAILURE;
      error = MB_ERROR_OPEN_FAIL;
      exit(error);
    }

    int num_import_tie;
    int num_import_globaltie;
    int import_status = IMPORT_NONE;
    int import_tie_status;
    mb_path import_tie_file_1_path;
    mb_path import_tie_file_2_path;
    mb_path import_tie_file_1_name;
    mb_path import_tie_file_2_name;
    double import_tie_snav_1_time_d;
    double import_tie_snav_2_time_d;
    double import_tie_offset_x_m;
    double import_tie_offset_y_m;
    double import_tie_offset_z_m;
    double import_tie_sigmar1;
    double import_tie_sigmax1[3];
    double import_tie_sigmar2;
    double import_tie_sigmax2[3];
    double import_tie_sigmar3;
    double import_tie_sigmax3[3];
    int import_tie_file_1;
    int import_tie_file_2;
    int import_tie_section_1_id;
    int import_tie_section_2_id;
    int import_tie_snav_1;
    int import_tie_snav_2;
    int num_old_ties, num_new_ties;
    mb_path import_globaltie_file_path;
    mb_path import_globaltie_file_name;
    int import_globaltie_status;
    int import_globaltie_file;
    int import_globaltie_section_id;
    int import_globaltie_snav;
    double import_globaltie_snav_time_d;
    double import_globaltie_offset_x_m;
    double import_globaltie_offset_y_m;
    double import_globaltie_offset_z_m;
    double import_globaltie_offset_xsigma;
    double import_globaltie_offset_ysigma;
    double import_globaltie_offset_zsigma;

    mb_command buffer;
    char *result = NULL;
    mb_pathplusplus filename = "";
    bool found = false;
    int itie_set, isnav;
    double timediff, timediffmin;
    mb_path tmp_mb_path = "";
    int tmp_int;
    double tmp_double;

    /* read and process the ties */
    bool done = false;
    num_import_tie = 0;
    num_import_globaltie = 0;
    while (!done) {
      import_status = IMPORT_NONE;

      /* read the next line  */
      if ((result = fgets(buffer, sizeof(buffer), tfp)) != buffer) {
        done = true;
      }
      else if (strncmp(buffer, "TIE", 3) == 0) {
        /* read the first line of the next tie */
        int nscan;
        if ((nscan = sscanf(buffer, "TIE %1023s %1023s %d %lf %lf %lf %lf %lf", import_tie_file_1_path, import_tie_file_2_path,
                            &import_tie_status, &import_tie_snav_1_time_d, &import_tie_snav_2_time_d,
                            &import_tie_offset_x_m, &import_tie_offset_y_m, &import_tie_offset_z_m)) == 8) {
          /* read the second line of the next tie */
          if ((result = fgets(buffer, sizeof(buffer), tfp)) != buffer) {
            done = true;
          }
          else if ((nscan = sscanf(buffer, "COV %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &import_tie_sigmar1,
                                   &(import_tie_sigmax1[0]), &(import_tie_sigmax1[1]), &(import_tie_sigmax1[2]),
                                   &import_tie_sigmar2, &(import_tie_sigmax2[0]), &(import_tie_sigmax2[1]),
                                   &(import_tie_sigmax2[2]), &import_tie_sigmar3, &(import_tie_sigmax3[0]),
                                   &(import_tie_sigmax3[1]), &(import_tie_sigmax3[2]))) == 12) {
            import_status = IMPORT_TIE;
          }
        }
      }
      else if (strncmp(buffer, "GLOBALTIE", 9) == 0) {
        int nscan;
        if ((nscan = sscanf(buffer, "GLOBALTIE %1023s %d %lf %lf %lf %lf %lf %lf %lf", import_globaltie_file_path,
                            &import_globaltie_status, &import_globaltie_snav_time_d, &import_globaltie_offset_x_m,
                            &import_globaltie_offset_y_m, &import_globaltie_offset_z_m, &import_globaltie_offset_xsigma,
                            &import_globaltie_offset_ysigma, &import_globaltie_offset_zsigma)) == 9) {
          import_status = IMPORT_GLOBALTIE;
        }
      }

      /* apply the new global tie if it has been read */
      if (!done && import_status == IMPORT_GLOBALTIE) {
        fprintf(stderr, "\nAttempting to import global tie from list: \n\t%s\n%1d %16.6f %13.8f %13.8f %13.8f\n",
                import_globaltie_file_path, import_globaltie_status, import_globaltie_snav_time_d,
                import_globaltie_offset_x_m, import_globaltie_offset_y_m, import_globaltie_offset_z_m);

        /* figure out the file and section */
        found = false;
        {
          char *slash = mbnavadjustmerge_lastslash(import_globaltie_file_path);
          strcpy(import_globaltie_file_name, slash ? slash + 1 : import_globaltie_file_path);
        }
        for (int ifile = 0; ifile < project_output.num_files && !found; ifile++) {
          /* compare the file name rather than the path */
          file = &(project_output.files[ifile]);
          {
            char *slash = mbnavadjustmerge_lastslash(file->path);
            strcpy(filename, slash ? slash + 1 : file->path);
          }
          if (strcmp(import_globaltie_file_name, filename) == 0) {
            import_globaltie_file = ifile;

            /* found the file, now find the section and snav */
            for (int isection = 0; isection < file->num_sections; isection++) {
              section = &(file->sections[isection]);
              if (import_globaltie_snav_time_d >= section->btime_d &&
                  import_globaltie_snav_time_d <= section->etime_d) {
                /* now pick the closest snav */
                found = true;
                import_globaltie_section_id = isection;
                timediffmin = fabs(section->etime_d - section->btime_d);
                import_globaltie_snav = 0;
                for (isnav = 0; isnav < section->num_snav; isnav++) {
                  timediff = fabs(import_globaltie_snav_time_d - section->snav_time_d[isnav]);
                  if (timediff < timediffmin) {
                    import_globaltie_snav = isnav;
                    timediffmin = timediff;
                  }
                }
              }
            }
          }
        }

        /* if global tie found then count, otherwise ignore */
        if (found) {
          fprintf(stderr, "Success!!\nImport global tie from list: %4.4d:%4.4d:%2.2d %.3f/%.3f/%.3f  %.3f/%.3f/%.3f\n",
                  import_globaltie_file, import_globaltie_section_id, import_globaltie_snav,
                  import_globaltie_offset_x_m, import_globaltie_offset_y_m, import_globaltie_offset_z_m,
                  import_globaltie_offset_xsigma, import_globaltie_offset_ysigma, import_globaltie_offset_zsigma);

          /* count the imported global ties */
          num_import_globaltie++;

          /* apply the global tie */
          file = &(project_output.files[import_globaltie_file]);
          section = &(file->sections[import_globaltie_section_id]);
          section->globaltie.status = import_globaltie_status;
          section->globaltie.snav = import_globaltie_snav;
                    section->globaltie.inversion_status = MBNA_INVERSION_NONE;
          section->globaltie.offset_x_m = import_globaltie_offset_x_m;
          section->globaltie.offset_y_m = import_globaltie_offset_y_m;
          section->globaltie.offset_z_m = import_globaltie_offset_z_m;
          section->globaltie.sigmar1 = import_globaltie_offset_xsigma;
          section->globaltie.sigmar2 = import_globaltie_offset_ysigma;
          section->globaltie.sigmar3 = import_globaltie_offset_zsigma;
          mbnavadjustmerge_floor_globaltie_sigmas(&section->globaltie);
          mb_coor_scale(verbose, 0.5 * (section->latmin + section->latmax), &mtodeglon, &mtodeglat);
          section->globaltie.offset_x = section->globaltie.offset_x_m * mtodeglon;
          section->globaltie.offset_y = section->globaltie.offset_y_m * mtodeglat;
          section->globaltie.inversion_offset_x = 0.0;
          section->globaltie.inversion_offset_y = 0.0;
          section->globaltie.inversion_offset_x_m = 0.0;
          section->globaltie.inversion_offset_y_m = 0.0;
          section->globaltie.inversion_offset_z_m = 0.0;
          section->globaltie.dx_m = 0.0;
          section->globaltie.dy_m = 0.0;
          section->globaltie.dz_m = 0.0;
          section->globaltie.sigma_m = 0.0;
          section->globaltie.dr1_m = 0.0;
          section->globaltie.dr2_m = 0.0;
          section->globaltie.dr3_m = 0.0;
          section->globaltie.rsigma_m = 0.0;
        }
        else {
          fprintf(stderr, "Failure!!\n");
        }
      }

      /* apply the new tie if it has been read */
      if (!done && import_status == IMPORT_TIE) {
        fprintf(stderr, "\nAttempting to import tie from list: \n\t%s\n\t%s\n%1d %16.6f %16.6f %13.8f %13.8f %13.8f\n",
                import_tie_file_1_path, import_tie_file_2_path, import_tie_status, import_tie_snav_1_time_d,
                import_tie_snav_2_time_d, import_tie_offset_x_m, import_tie_offset_y_m, import_tie_offset_z_m);

        /* figure out the file and block ids for the first file */
        found = false;
        {
          char *slash = mbnavadjustmerge_lastslash(import_tie_file_1_path);
          strcpy(import_tie_file_1_name, slash ? slash + 1 : import_tie_file_1_path);
        }
        for (int ifile = 0; ifile < project_output.num_files; ifile++) {
          /* compare the file name rather than the path */
          file1 = &(project_output.files[ifile]);
          {
            char *slash = mbnavadjustmerge_lastslash(file1->path);
            strcpy(filename, slash ? slash + 1 : file1->path);
          }
          if (strcmp(import_tie_file_1_name, filename) == 0) {
            import_tie_file_1 = ifile;

            /* found the file, now find the section and snav */
            for (int isection = 0; isection < file1->num_sections; isection++) {
              section1 = &(file1->sections[isection]);
              if (import_tie_snav_1_time_d >= section1->btime_d && import_tie_snav_1_time_d <= section1->etime_d) {
                /* now pick the closest snav */
                found = true;
                import_tie_section_1_id = isection;
                timediffmin = fabs(section1->etime_d - section1->btime_d);
                import_tie_snav_1 = 0;
                for (isnav = 0; isnav < section1->num_snav; isnav++) {
                  timediff = fabs(import_tie_snav_1_time_d - section1->snav_time_d[isnav]);
                  if (timediff < timediffmin) {
                    import_tie_snav_1 = isnav;
                    timediffmin = timediff;
                  }
                }
              }
            }
          }
        }

        /* figure out the file and block ids for the second file */
        if (found) {
          found = false;
          {
            char *slash = mbnavadjustmerge_lastslash(import_tie_file_2_path);
            strcpy(import_tie_file_2_name, slash ? slash + 1 : import_tie_file_2_path);
          }
          for (int ifile = 0; ifile < project_output.num_files; ifile++) {
            /* compare the file name rather than the path */
            file2 = &(project_output.files[ifile]);
            {
              char *slash = mbnavadjustmerge_lastslash(file2->path);
              strcpy(filename, slash ? slash + 1 : file2->path);
            }
            if (strcmp(import_tie_file_2_name, filename) == 0) {
              import_tie_file_2 = ifile;

              /* found the file, now find the section and snav */
              for (int isection = 0; isection < file2->num_sections; isection++) {
                section2 = &(file2->sections[isection]);
                if (import_tie_snav_2_time_d >= section2->btime_d &&
                    import_tie_snav_2_time_d <= section2->etime_d) {
                  /* now pick the closest snav */
                  found = true;
                  import_tie_section_2_id = isection;
                  timediffmin = fabs(section2->etime_d - section2->btime_d);
                  import_tie_snav_2 = 0;
                  for (isnav = 0; isnav < section2->num_snav; isnav++) {
                    timediff = fabs(import_tie_snav_2_time_d - section2->snav_time_d[isnav]);
                    if (timediff < timediffmin) {
                      import_tie_snav_2 = isnav;
                      timediffmin = timediff;
                    }
                  }
                }
              }
            }
          }
        }

        if (!found) {
          fprintf(stderr, "Failure!!\n");
        }

        else if (found) {
          /* swap the order of the nav points if necessary */
          if (import_tie_file_1 > import_tie_file_2 ||
              (import_tie_file_1 == import_tie_file_2 && import_tie_section_1_id > import_tie_section_2_id)) {
            strcpy(tmp_mb_path, import_tie_file_1_path);
            strcpy(import_tie_file_1_path, import_tie_file_2_path);
            strcpy(import_tie_file_2_path, tmp_mb_path);
            tmp_double = import_tie_snav_1_time_d;
            import_tie_snav_1_time_d = import_tie_snav_2_time_d;
            import_tie_snav_2_time_d = tmp_double;
            tmp_int = import_tie_file_1;
            import_tie_file_1 = import_tie_file_2;
            import_tie_file_2 = tmp_int;
            tmp_int = import_tie_section_1_id;
            import_tie_section_1_id = import_tie_section_2_id;
            import_tie_section_2_id = tmp_int;
            tmp_int = import_tie_snav_1;
            import_tie_snav_1 = import_tie_snav_2;
            import_tie_snav_2 = tmp_int;
            import_tie_offset_x_m *= -1.0;
            import_tie_offset_y_m *= -1.0;
            import_tie_offset_z_m *= -1.0;
            import_tie_sigmax1[0] *= -1.0;
            import_tie_sigmax1[1] *= -1.0;
            import_tie_sigmax1[2] *= -1.0;
            import_tie_sigmax2[0] *= -1.0;
            import_tie_sigmax2[1] *= -1.0;
            import_tie_sigmax2[2] *= -1.0;
            import_tie_sigmax3[0] *= -1.0;
            import_tie_sigmax3[1] *= -1.0;
            import_tie_sigmax3[2] *= -1.0;
          }

          fprintf(
              stderr,
              "Success!!\nImport tie from list: %4.4d:%4.4d:%2.2d %4.4d:%4.4d:%2.2d  %.3f/%.3f/%.3f  %.3f/%.3f/%.3f\n",
              import_tie_file_1, import_tie_section_1_id, import_tie_snav_1, import_tie_file_2, import_tie_section_2_id,
              import_tie_snav_2, import_tie_offset_x_m, import_tie_offset_y_m, import_tie_offset_z_m,
              import_tie_sigmar1, import_tie_sigmar2, import_tie_sigmar3);
          /* count the imported ties */
          num_import_tie++;

          /* check to see if this crossing already exists */
          found = false;
          for (int icrossing = 0; icrossing < project_output.num_crossings && !found; icrossing++) {
            crossing = &(project_output.crossings[icrossing]);
            if (crossing->file_id_2 == import_tie_file_1 && crossing->file_id_1 == import_tie_file_2 &&
                crossing->section_2 == import_tie_section_1_id && crossing->section_1 == import_tie_section_2_id) {
              found = true;
              current_crossing = icrossing;
              crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
            }
            else if (crossing->file_id_1 == import_tie_file_1 && crossing->file_id_2 == import_tie_file_2 &&
                     crossing->section_1 == import_tie_section_1_id &&
                     crossing->section_2 == import_tie_section_2_id) {
              found = true;
              current_crossing = icrossing;
              crossing = (struct mbna_crossing *)&project_output.crossings[icrossing];
            }
          }

          /* if the crossing does not exist, create it */
          bool crossing_ok = found;
          if (found) {
            file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
            file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
            fprintf(stderr, "Found existing crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing,
                    file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
                    crossing->section_2);
          }
          else if (!found) {
            /* allocate mbna_crossing array if needed */
            bool alloc_ok = true;
            if (project_output.num_crossings_alloc <= project_output.num_crossings) {
              struct mbna_crossing *crossings_tmp = (struct mbna_crossing *)realloc(
                  project_output.crossings,
                  sizeof(struct mbna_crossing) * mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc));
              if (crossings_tmp != NULL) {
                project_output.crossings = crossings_tmp;
                project_output.num_crossings_alloc = mbnavadjust_crossings_enlarged(project_output.num_crossings_alloc);
              }
              else {
                alloc_ok = false;
                status = MB_FAILURE;
                error = MB_ERROR_MEMORY_FAIL;
              }
            }

            /* add crossing to list - but only if the array growth above
                (if any was needed) actually succeeded */
            if (alloc_ok) {
              current_crossing = project_output.num_crossings;
              crossing = (struct mbna_crossing *)&project_output.crossings[current_crossing];
              crossing->status = MBNA_CROSSING_STATUS_NONE;
              crossing->truecrossing = false;
              crossing->overlap = 0;
              crossing->file_id_1 = import_tie_file_1;
              crossing->section_1 = import_tie_section_1_id;
              crossing->file_id_2 = import_tie_file_2;
              crossing->section_2 = import_tie_section_2_id;
              crossing->num_ties = 0;
              current_crossing = project_output.num_crossings;
              project_output.num_crossings++;
              crossing_ok = true;

              /* only look up file1/file2 (for the block numbers in the
                  message below) after crossing->file_id_1/2 have actually
                  been assigned */
              file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
              file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
              fprintf(stderr, "Added crossing: %d  %2.2d:%4.4d:%4.4d   %2.2d:%4.4d:%4.4d\n", current_crossing,
                      file1->block, crossing->file_id_1, crossing->section_1, file2->block, crossing->file_id_2,
                      crossing->section_2);
            }
          }

          /* check if this tie already exists */
          found = false;
          int itie = 0; // Used after for
          if (crossing_ok && crossing->num_ties > 0) {
            for (; itie < crossing->num_ties; itie++) {
              tie = &crossing->ties[itie];
              if (tie->snav_1 == import_tie_snav_1 && tie->snav_2 == import_tie_snav_2) {
                found = true;
                itie_set = itie;
              }
            }
          }

          /* get the files and sections of this crossing */
          if (crossing_ok) {
            file1 = (struct mbna_file *)&project_output.files[crossing->file_id_1];
            file2 = (struct mbna_file *)&project_output.files[crossing->file_id_2];
            section1 = (struct mbna_section *)&file1->sections[crossing->section_1];
            section2 = (struct mbna_section *)&file2->sections[crossing->section_2];
          }

          /* skip this tie if the crossing could not be found or created */
          if (!crossing_ok) {
            fprintf(stderr, "Unable to add crossing for imported tie - tie ignored\n");
          }

          /* if the tie exists change it */
          else if (found) {
            /* set nav points */
            tie = &crossing->ties[itie_set];
            tie->snav_1 = import_tie_snav_1;
            tie->snav_2 = import_tie_snav_2;
            fprintf(stderr, "Reset existing tie: %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d\n",
                    current_crossing, 0, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                    file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2);
          }

          /* do not exceed the maximum number of ties per crossing */
          else if (crossing->num_ties >= MBNA_SNAV_NUM) {
            fprintf(stderr, "Crossing %d already has the maximum %d ties - imported tie ignored\n",
                    current_crossing, MBNA_SNAV_NUM);
            crossing_ok = false;
          }

          /* if the tie does not exist, create it */
          else {
            /* add tie and set number */
            itie_set = crossing->num_ties;
            crossing->num_ties++;
            project_output.num_ties++;
            tie = &crossing->ties[itie_set];

            if (crossing->status == MBNA_CROSSING_STATUS_NONE) {
              project_output.num_crossings_analyzed++;
              if (crossing->truecrossing)
                project_output.num_truecrossings_analyzed++;
            }
            crossing->status = MBNA_CROSSING_STATUS_SET;

            /* set nav points */
            tie->snav_1 = import_tie_snav_1;
            tie->snav_2 = import_tie_snav_2;

            /* augment tie counts for snavs */
            (section1->snav_num_ties[tie->snav_1])++;
            (section2->snav_num_ties[tie->snav_2])++;

            fprintf(stderr, "Added tie: %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d\n", current_crossing,
                    0, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1, file2->block,
                    crossing->file_id_2, crossing->section_2, tie->snav_2);
          }

          /* set the tie parameters */
          if (crossing_ok) {
            tie = &crossing->ties[itie_set];

            tie->status = -import_tie_status;
            tie->snav_1_time_d = section1->snav_time_d[tie->snav_1];
            tie->snav_2_time_d = section2->snav_time_d[tie->snav_2];
            mb_coor_scale(verbose, 0.25 * (section1->latmin + section1->latmax + section2->latmin + section2->latmax),
                          &mtodeglon, &mtodeglat);
            tie->offset_x = import_tie_offset_x_m * mtodeglon;
            tie->offset_y = import_tie_offset_y_m * mtodeglat;
            tie->offset_x_m = import_tie_offset_x_m;
            tie->offset_y_m = import_tie_offset_y_m;
            tie->offset_z_m = import_tie_offset_z_m;
            tie->sigmar1 = import_tie_sigmar1;
            tie->sigmax1[0] = import_tie_sigmax1[0];
            tie->sigmax1[1] = import_tie_sigmax1[1];
            tie->sigmax1[2] = import_tie_sigmax1[2];
            tie->sigmar2 = import_tie_sigmar2;
            tie->sigmax2[0] = import_tie_sigmax2[0];
            tie->sigmax2[1] = import_tie_sigmax2[1];
            tie->sigmax2[2] = import_tie_sigmax2[2];
            tie->sigmar3 = import_tie_sigmar3;
            tie->sigmax3[0] = import_tie_sigmax3[0];
            tie->sigmax3[1] = import_tie_sigmax3[1];
            tie->sigmax3[2] = import_tie_sigmax3[2];
            tie->inversion_offset_x = section2->snav_lon_offset[tie->snav_2] - section1->snav_lon_offset[tie->snav_1];
            tie->inversion_offset_y = section2->snav_lat_offset[tie->snav_2] - section1->snav_lat_offset[tie->snav_1];
            tie->inversion_offset_x_m = tie->inversion_offset_x / mtodeglon;
            tie->inversion_offset_y_m = tie->inversion_offset_y / mtodeglat;
            tie->inversion_offset_z_m = section2->snav_z_offset[tie->snav_2] - section1->snav_z_offset[tie->snav_1];
            tie->inversion_status = MBNA_INVERSION_NONE;
            if (project_output.inversion_status == MBNA_INVERSION_CURRENT)
              project_output.inversion_status = MBNA_INVERSION_OLD;
            project_output.grid_status = MBNA_GRID_OLD;

            fprintf(stderr,
                    "Set tie offsets:       %d:%d  %2.2d:%4.4d:%4.4d:%2.2d   %2.2d:%4.4d:%4.4d:%2.2d  %.3f %.3f %.3f\n",
                    current_crossing, itie, file1->block, crossing->file_id_1, crossing->section_1, tie->snav_1,
                    file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2, tie->offset_x_m, tie->offset_y_m,
                    tie->offset_z_m);
          }
        }
      }
    }

    /* now loop over all crossings. Imported ties have a negative status.
     * In cases where a crossing only has imported ties, set the status positive.
     * In cases where a crossing has both pre-existing and imported ties, then
     * delete the pre-existing ties, and set the status of the remaining
     * imported ties positive.
     */
    if (num_import_tie > 0) {
      for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
        crossing = &(project_output.crossings[icrossing]);
        num_old_ties = 0;
        num_new_ties = 0;
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          if (tie->status > 0)
            num_old_ties++;
          if (tie->status < 0)
            num_new_ties++;
        }
        if (num_old_ties > 0 && num_new_ties > 0) {
          for (int itie = crossing->num_ties - 1; itie >= 0; itie--) {
            tie = &crossing->ties[itie];
            if (tie->status > 0) {
              fprintf(stderr,
                      "Removed duplicate pre-existing tie: crossing %d ( tie %d of %d): %2.2d:%4.4d:%4.4d:%2.2d   "
                      "%2.2d:%4.4d:%4.4d:%2.2d\n",
                      icrossing, itie, crossing->num_ties, file1->block, crossing->file_id_1, crossing->section_1,
                      tie->snav_1, file2->block, crossing->file_id_2, crossing->section_2, tie->snav_2);

              /* reset tie counts for snavs */
              file1 = &project_output.files[crossing->file_id_1];
              section1 = &file1->sections[crossing->section_1];
              section1->snav_num_ties[tie->snav_1]--;
              file2 = &project_output.files[crossing->file_id_2];
              section2 = &file2->sections[crossing->section_2];
              section2->snav_num_ties[tie->snav_2]--;

              /* delete tie and set number - copy the entire struct mbna_tie
                  (not just a subset of fields) so sigmar, sigmax, inversion_*,
                  dx_m, dy_m, dz_m, sigma_m, dr*_m, rsigma_m, block_*, isurveyplotindex
                  etc. are not left stale/duplicated after the shift */
              for (int i = itie; i < crossing->num_ties - 1; i++) {
                crossing->ties[i] = crossing->ties[i + 1];
              }
              crossing->num_ties--;
              project_output.num_ties--;
            }
          }
        }
        for (int itie = 0; itie < crossing->num_ties; itie++) {
          tie = &crossing->ties[itie];
          if (tie->status < 0) {
            tie->status = -tie->status;
          }
        }
      }
    }
    fprintf(stderr, "Imported %d crossing ties\n", num_import_tie);
    fprintf(stderr, "Imported %d global ties\n\n", num_import_globaltie);
  }

  /* if specified output ties to a tie list file */
  if (export_tie_list_set) {
    FILE *tfp;
    if ((tfp = fopen(export_tie_list_path, "w")) == NULL) {
      fprintf(stderr, "Unable to open tie list file %s for writing\n", export_tie_list_path);
      status = MB_FAILURE;
      error = MB_ERROR_OPEN_FAIL;
      exit(error);
    }

    /* output navigation crossing ties */
    for (int icrossing = 0; icrossing < project_output.num_crossings; icrossing++) {
      crossing = &(project_output.crossings[icrossing]);
      file1 = &(project_output.files[crossing->file_id_1]);
      file2 = &(project_output.files[crossing->file_id_2]);
      section1 = &(file1->sections[crossing->section_1]);
      section2 = &(file2->sections[crossing->section_2]);
      for (int itie = 0; itie < crossing->num_ties; itie++) {
        tie = &(crossing->ties[itie]);
        fprintf(tfp, "TIE %s %s %1d %16.6f %16.6f %13.8f %13.8f %13.8f\n", project_output.files[crossing->file_id_1].path,
                project_output.files[crossing->file_id_2].path, tie->status, section1->snav_time_d[tie->snav_1],
                section2->snav_time_d[tie->snav_2], tie->offset_x_m, tie->offset_y_m, tie->offset_z_m);
        fprintf(tfp, "COV %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f\n",
                tie->sigmar1, tie->sigmax1[0], tie->sigmax1[1], tie->sigmax1[2], tie->sigmar2, tie->sigmax2[0],
                tie->sigmax2[1], tie->sigmax2[2], tie->sigmar3, tie->sigmax3[0], tie->sigmax3[1], tie->sigmax3[2]);
      }
    }

    /* output global ties */
    for (int ifile = 0; ifile < project_output.num_files; ifile++) {
      file = &project_output.files[ifile];
      for (int isection = 0; isection < file->num_sections; isection++) {
        section = &file->sections[isection];
        if (section->globaltie.status != MBNA_TIE_NONE) {
          fprintf(tfp, "GLOBALTIE %s %1d %16.6f %13.8f %13.8f %13.8f %13.8f %13.8f %13.8f\n", file->path,
                  section->globaltie.status, section->snav_time_d[section->globaltie.snav],
                  section->globaltie.offset_x_m, section->globaltie.offset_y_m, section->globaltie.offset_z_m,
                  section->globaltie.sigmar1, section->globaltie.sigmar2, section->globaltie.sigmar3);
        }
      }
    }

    fclose(tfp);
  }

  /* write out the new project file */
  if (project_output_set) {
    status = mbnavadjust_write_project(verbose, &project_output, __FILE__, __LINE__, __FUNCTION__, &error);
    if (status == MB_SUCCESS) {
      fprintf(stderr, "\nOutput project written:\n\t%s\n", project_output_path);
      fprintf(stderr, "\t%d files\n\t%d crossings\n\t%d ties\n", project_output.num_files, project_output.num_crossings,
              project_output.num_ties);
    }
    else {
      fprintf(stderr, "Write failure for output project:\n\t%s\n", project_output_path);
      fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
      error = MB_ERROR_BAD_USAGE;
      exit(error);
    }

    if (update_datalist) {
      FILE *tfp;
      mb_pathplusplus filename = "";

      /* update datalist and ancillary files */
      sprintf(filename, "%s/%s.dir/datalist.mb-1", project_output.path, project_output.name);
      if ((tfp = fopen(filename, "w")) != NULL) {
        for (int i = 0; i < project_output.num_files; i++) {
            file1 = &project_output.files[i];
            for (int j = 0; j < file1->num_sections; j++) {
                fprintf(tfp, "%s/nvs_%4.4d_%4.4d.mb71 71\n", project_output.datadir, file1->id, j);
            }
        }
        fclose(tfp);
      }
      {
        mb_pathplusplus dir = "";
        char qdir[2 * MB_PATHPLUSPLUS_MAXLINE + 2];
        mb_command command = "";
        snprintf(dir, sizeof(dir), "%s/%s.dir", project_output.path, project_output.name);
        snprintf(command, sizeof(command), "cd %s ; mbdatalist -Idatalist.mb-1 -O -Z -V", shell_word(dir, qdir, sizeof(qdir)));
        /* int shellstatus = */ mbnavadjust_system(verbose, command);
      }
      sprintf(filename, "%s/%s.dir/mbgrid.cmd", project_output.path, project_output.name);
      if ((tfp = fopen(filename, "w")) != NULL) {
          fprintf(tfp, "mbgrid -I datalistp.mb-1 \\\n\t-A2 -F5 -N -C2 \\\n\t-O ProjectTopo\n\n");
          fclose(tfp);
      }
    }
  }

  /* check memory */
  if (verbose >= 4)
    status = mb_memory_list(verbose, &error);

  /* print output debug statements */
  if (verbose >= 2) {
    fprintf(stderr, "\ndbg2  Program <%s> completed\n", program_name);
    fprintf(stderr, "dbg2  Ending status:\n");
    fprintf(stderr, "dbg2       status:  %d\n", status);
  }

  /* end it all */
  exit(error);
}
/*--------------------------------------------------------------------*/
