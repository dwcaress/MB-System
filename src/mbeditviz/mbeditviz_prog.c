/*--------------------------------------------------------------------
 *    The MB-system:  mbeditviz_prog.c    5/1/2007
 *
 *    Copyright (c) 2007-2025 by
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
 * MBeditviz is an interactive swath bathymetry editor and patch
 * test tool for  MB-System.
 * It can work with any data format supported by the MBIO library.
 * This include file contains global control parameters shared with
 * the Motif interface code.
 *
 * Author:  D. W. Caress
 * Date:  May 1, 2007
 */

#include <ctype.h>
#include <getopt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "mb_aux.h"
#include "mb_define.h"
#include "mb_format.h"
#include "mb_io.h"
#include "mb_status.h"
#include "mbsys_singlebeam.h"

/* Need to include windows.h BEFORE the the Xm stuff otherwise VC14+ barf with conflicts */
#if defined(_MSC_VER) && (_MSC_VER >= 1900)
#include <windows.h>
#endif

#ifndef MBVIEW_NO_MOTIF
#include <X11/StringDefs.h>
#include <Xm/Xm.h>
#endif
#include "mbview.h"
#include "mbv_ui.h"

#define MBEDITVIZ_DECLARE_GLOBALS
#include "mbeditviz.h"

/* maximum iterations of each bias optimization search loop */
#define MBEV_BIAS_ITERATION_MAX 100

/* No isinf() os VS, so make one */
#ifdef _MSC_VER
#  define isinf(x) (!_finite(x))
#endif

/// Show message
int (*showMessage)(char *message);

/// Hide message
int (*hideMessage)(void);

/// Update GUI
void (*updateGui)(void);

/// Show error dialog
int (*showErrorDialog)(char *s1, char *s2, char *s3);

/* id variables - set in mbeditviz_init() */
char *program_name = NULL;
char *help_message = NULL;
char *usage_message = NULL;

/* status variables */
char *error_message;
mb_path message = "";

/* data file parameters */
void *datalist;

/* MBIO control parameters */
int mbdef_pings;
int mbdef_format;
int mbdef_lonflip;
double mbdef_bounds[4];
int mbdef_btime_i[7];
int mbdef_etime_i[7];
double mbdef_btime_d;
double mbdef_etime_d;
double mbdef_speedmin;
double mbdef_timegap;
bool mbdef_uselockfiles;

/*--------------------------------------------------------------------*/
int mbeditviz_init(int argc, char **argv,
                   char *programName,
                   char *helpMsg,
                   char *usageMsg,
                   int (*showMessageArg)(char *),
                   int (*hideMessageArg)(void),
                   void (*updateGuiArg)(void),
                   int (*showErrorDialogArg)(char *, char *, char *)) {

  program_name = strdup(programName);
  help_message = strdup(helpMsg);
  usage_message = strdup(usageMsg);

  showMessage = showMessageArg;
  hideMessage = hideMessageArg;
  updateGui = updateGuiArg;
  showErrorDialog = showErrorDialogArg;

  mbev_status = MB_SUCCESS;
  mbev_error = MB_ERROR_NO_ERROR;
  mbev_verbose = 0;

  mbev_mode_output = MBEV_OUTPUT_MODE_EDIT;
  mbev_grid_algorithm = MBEV_GRID_ALGORITH_FOOTPRINT;
  mbev_num_files = 0;
  mbev_num_files_alloc = 0;
  mbev_num_files_loaded = 0;
  mbev_num_pings_loaded = 0;
  mbev_num_esf_open = 0;
  mbev_num_soundings_loaded = 0;
  mbev_num_soundings_secondary = 0;
  for (int i = 0; i < 4; i++) {
    mbev_bounds[i] = 0.0;
  }
  mbev_files = NULL;
  mbev_grid.status = MBEV_GRID_NONE;
  mbev_grid.projection_id[0] = 0;
  for (int i = 0; i < 4; i++) {
    mbev_grid.bounds[i] = 0.0;
    mbev_grid.boundsutm[i] = 0.0;
  }
  mbev_grid.dx = 0.0;
  mbev_grid.dy = 0.0;
  mbev_grid.n_columns = 0;
  mbev_grid.n_rows = 0;
  mbev_grid.min = 0.0;
  mbev_grid.max = 0.0;
  mbev_grid.smin = 0.0;
  mbev_grid.smax = 0.0;
  mbev_grid.nodatavalue = 0.0;
  mbev_grid.sum = NULL;
  mbev_grid.wgt = NULL;
  mbev_grid.sumsq = NULL;
  mbev_grid.val = NULL;
  mbev_grid.sgm = NULL;
  for (int i = 0; i < 4; i++) {
    mbev_grid_bounds[i] = 0.0;
    mbev_grid_boundsutm[i] = 0.0;
  }
  mbev_grid_cellsize = 0.0;
  mbev_grid_n_columns = 0;
  mbev_grid_n_rows = 0;
  mbev_selected.displayed = false;
  mbev_selected.xorigin = 0.0;
  mbev_selected.yorigin = 0.0;
  mbev_selected.zorigin = 0.0;
  mbev_selected.bearing = 0.0;
  mbev_selected.xmin = 0.0;
  mbev_selected.ymin = 0.0;
  mbev_selected.zmin = 0.0;
  mbev_selected.xmax = 0.0;
  mbev_selected.ymax = 0.0;
  mbev_selected.zmax = 0.0;
  mbev_selected.sinbearing = 0.0;
  mbev_selected.cosbearing = 0.0;
  mbev_selected.scale = 0.0;
  mbev_selected.zscale = 0.0;
  mbev_selected.num_soundings = 0;
  mbev_selected.num_soundings_unflagged = 0;
  mbev_selected.num_soundings_flagged = 0;
  mbev_selected.num_soundings_alloc = 0;
  mbev_selected.soundings = NULL;
  mbev_rollbias = 0.0;
  mbev_pitchbias = 0.0;
  mbev_headingbias = 0.0;
  mbev_timelag = 0.0;
  mbev_snell = 1.0;
  mbev_sizemultiplier = 2;
  mbev_nsoundingthreshold = 5;

  /* set mbio default values */
  mb_lonflip(mbev_verbose, &mbdef_lonflip);
  mb_uselockfiles(mbev_verbose, &mbdef_uselockfiles);
  mbdef_pings = 1;
  mbdef_format = 0;
  mbdef_bounds[0] = -360.;
  mbdef_bounds[1] = 360.;
  mbdef_bounds[2] = -90.;
  mbdef_bounds[3] = 90.;
  mbdef_btime_i[0] = 1962;
  mbdef_btime_i[1] = 2;
  mbdef_btime_i[2] = 21;
  mbdef_btime_i[3] = 10;
  mbdef_btime_i[4] = 30;
  mbdef_btime_i[5] = 0;
  mbdef_btime_i[6] = 0;
  mbdef_etime_i[0] = 2062;
  mbdef_etime_i[1] = 2;
  mbdef_etime_i[2] = 21;
  mbdef_etime_i[3] = 10;
  mbdef_etime_i[4] = 30;
  mbdef_etime_i[5] = 0;
  mbdef_etime_i[6] = 0;
  mbdef_speedmin = 0.0;
  mbdef_timegap = 1000000000.0;

  bool input_file_set = false;
  bool delete_input_file = false;
  mb_path ifile = "";

  {
  int errflg = 0;
  int c;
  int help = 0;

  static struct option options[] = {{"verbose", no_argument, NULL, 0},
                                     {"help", no_argument, NULL, 0},
                                     {"delete-input-file", no_argument, NULL, 0},
                                     {"format", required_argument, NULL, 0},
                                     {"input", required_argument, NULL, 0},
                                     {"simple-mean-grid", no_argument, NULL, 0},
                                     {NULL, 0, NULL, 0}};
  int option_index;

  while ((c = getopt_long(argc, argv, "VvHhF:f:GgI:i:Rr", options, &option_index)) != -1)
    switch (c) {
    /* long options all return c=0 */
    case 0:
      if (strcmp("verbose", options[option_index].name) == 0) {
        mbev_verbose++;
      }
      else if (strcmp("help", options[option_index].name) == 0) {
        help++;
      }
      else if (strcmp("delete-input-file", options[option_index].name) == 0) {
        delete_input_file = true;
      }
      else if (strcmp("format", options[option_index].name) == 0) {
        sscanf(optarg, "%d", &mbdef_format);
      }
      else if (strcmp("input", options[option_index].name) == 0) {
        snprintf(ifile, sizeof(ifile), "%s", optarg);
        input_file_set = true;
      }
      else if (strcmp("simple-mean-grid", options[option_index].name) == 0) {
        mbev_grid_algorithm = MBEV_GRID_ALGORITHM_SIMPLEMEAN;
      }
      break;
    case 'H':
    case 'h':
      help++;
      break;
    case 'V':
    case 'v':
      mbev_verbose++;
      break;
    case 'F':
    case 'f':
      sscanf(optarg, "%d", &mbdef_format);
      break;
    case 'G':
    case 'g':
      mbev_grid_algorithm = MBEV_GRID_ALGORITHM_SIMPLEMEAN;
      break;
    case 'I':
    case 'i':
      snprintf(ifile, sizeof(ifile), "%s", optarg);
      input_file_set = true;
      break;
    case 'R':
    case 'r':
      delete_input_file = true;
      break;
    case '?':
      errflg++;
    }

  /* if error flagged then print it and exit */
  if (errflg) {
    fprintf(stderr, "usage: %s\n", usage_message);
    fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
    mbev_error = MB_ERROR_BAD_USAGE;
    exit(mbev_error);
  }

  /* print starting message */
  if (mbev_verbose == 1 || help) {
    fprintf(stderr, "\nProgram %s\n", program_name);
    fprintf(stderr, "MB-system Version %s\n", MB_VERSION);
  }

  /* print starting debug statements */
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Program <%s>\n", program_name);
    fprintf(stderr, "dbg2  MB-system Version %s\n", MB_VERSION);
    fprintf(stderr, "dbg2  Control Parameters:\n");
    fprintf(stderr, "dbg2       mbev_verbose:        %d\n", mbev_verbose);
    fprintf(stderr, "dbg2       help:                %d\n", help);
    fprintf(stderr, "dbg2       input_file_set:      %d\n", input_file_set);
    fprintf(stderr, "dbg2       delete_input_file:   %d\n", delete_input_file);
    fprintf(stderr, "dbg2       input file:          %s\n", ifile);
  }

  /* if help desired then print it and exit */
  if (help) {
    fprintf(stderr, "\n%s\n", help_message);
    fprintf(stderr, "\nusage: %s\n", usage_message);
    exit(mbev_error);
  }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       argc:      %d\n", argc);
    for (int i = 0; i < argc; i++)
      fprintf(stderr, "dbg2       argv[%d]:    %s\n", i, argv[i]);
  }

  /* If specified read input data */
  if (input_file_set) {
    mbev_status = mbeditviz_open_data(ifile, mbdef_format);
    if (delete_input_file) {
      if (remove(ifile) != 0)
        fprintf(stderr, "Unable to delete input file %s\n", ifile);
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBeditviz function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:        %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:  %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_get_format(char *file, int *form) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       file:        %s\n", file);
    fprintf(stderr, "dbg2       format:      %d\n", *form);
  }

  /* get filenames */
  /* look for MB suffix convention */
  char tmp[MB_PATH_MAXLINE];
  int tform;
  if ((mbev_status = mb_get_format(mbev_verbose, file, tmp, &tform, &mbev_error)) == MB_SUCCESS) {
    *form = tform;
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       format:      %d\n", *form);
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_open_data(char *path, int format) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       file:        %s\n", path);
    fprintf(stderr, "dbg2       format:      %d\n", format);
  }

  /* get format if required */
  if (format == 0)
    mb_get_format(mbev_verbose, path, NULL, &format, &mbev_error);

  double weight;
  int filestatus;
  char fileraw[MB_PATH_MAXLINE];
  char fileprocessed[MB_PATH_MAXLINE];
  char dfile[MB_PATH_MAXLINE];

  /* loop until all inf files are read */
  bool done = false;
  while (!done) {
    if (format > 0) {
      mbev_status = mbeditviz_import_file(path, format);
      done = true;
    }
    else if (format == -1) {
      if ((mbev_status = mb_datalist_open(mbev_verbose, &datalist, path, MB_DATALIST_LOOK_NO, &mbev_error)) == MB_SUCCESS) {
        while (!done) {
          if ((mbev_status = mb_datalist_read2(mbev_verbose, datalist, &filestatus, fileraw, fileprocessed, dfile,
                                               &format, &weight, &mbev_error)) == MB_SUCCESS) {
            mbev_status = mbeditviz_import_file(fileraw, format);
          }
          else {
            mbev_status = mb_datalist_close(mbev_verbose, &datalist, &mbev_error);
            done = true;
          }
        }
      }
      else {
        /* could not open the datalist - do not loop forever retrying */
        done = true;
      }
    }
    else {
      /* format unrecognized (e.g. 0, or any other value not handled
          above) - bail out instead of spinning forever */
      mbev_status = MB_FAILURE;
      mbev_error = MB_ERROR_BAD_FORMAT;
      done = true;
    }
  }
  (*hideMessage)();
  (*updateGui)();

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_import_file(char *path, int format) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       path:        %s\n", path);
    fprintf(stderr, "dbg2       format:      %d\n", format);
  }

  /* turn on message */
  char *root = (char *)strrchr(path, '/');
  if (root == NULL)
    root = path;
  else
    root++;
  if (mbev_num_files % 100 == 0) {
    snprintf(message, sizeof(message), "Importing format %d data from %s", format, root);
    (*showMessage)(message);
  }

  /* allocate mbpr_file_struct array if needed */
  mbev_status = MB_SUCCESS;
  if (mbev_num_files_alloc <= mbev_num_files) {
    void *nptr = realloc(mbev_files, sizeof(struct mbev_file_struct) * (mbev_num_files_alloc + MBEV_ALLOC_NUM));
    if (nptr != NULL) {
      mbev_files = (struct mbev_file_struct *)nptr;
      mbev_num_files_alloc += MBEV_ALLOC_NUM;
    } else {
      /* realloc() failure leaves the original block untouched and still
          owned by mbev_files - freeing it here would discard every
          already-loaded file (and leak each one's own pings/esf/async
          arrays in the process) while leaving mbev_num_files non-zero
          and mbev_files NULL, so any later loop over mbev_files[] would
          dereference NULL. Just report the failure and keep the
          existing array intact. */
      mbev_status = MB_FAILURE;
      mbev_error = MB_ERROR_MEMORY_FAIL;
    }
  }

  /* set new file structure */
  if (mbev_status == MB_SUCCESS) {
    struct mbev_file_struct *file = &(mbev_files[mbev_num_files]);

    /* zero every field first - a freshly grown slot comes from a plain
        realloc() and is uninitialized, and a slot reused after a prior
        deletion is zeroed by mbeditviz_delete_file() but this does not
        rely on that; either way every field must start from a known
        state rather than relying on the explicit sets below to cover
        every field that matters (e.g. processed_info_loaded and the
        async_sensordepth arrays have no non-zero default and were
        previously left uninitialized here) */
    memset(file, 0, sizeof(struct mbev_file_struct));

    file->load_status = false;
    file->load_status_shown = false;
    file->locked = false;
    file->esf_exists = false;
    snprintf(file->path, sizeof(file->path), "%s", path);
    snprintf(file->name, sizeof(file->name), "%s", root);
    file->format = format;
    file->raw_info_loaded = false;
    file->esf_open = false;
    file->esf_changed = false;
    file->n_async_heading = 0;
    file->n_async_heading_alloc = 0;
    file->async_heading_time_d = NULL;
    file->async_heading_heading = NULL;
    file->n_async_attitude = 0;
    file->n_async_attitude_alloc = 0;
    file->async_attitude_time_d = NULL;
    file->async_attitude_roll = NULL;
    file->async_attitude_pitch = NULL;
    file->n_sync_attitude = 0;
    file->n_sync_attitude_alloc = 0;
    file->sync_attitude_time_d = NULL;
    file->sync_attitude_roll = NULL;
    file->sync_attitude_pitch = NULL;

    /* load info */
    mbev_status = mb_get_info(mbev_verbose, file->path, &(file->raw_info), mbdef_lonflip, &mbev_error);
    if (mbev_status == MB_SUCCESS) {
      file->raw_info_loaded = true;
      mbev_num_files++;
    }
    else {
      fprintf(stderr, "Unable to load file %s because of missing *.inf file\n", file->path);
    }

    /* load processing parameters */
    if (mbev_status == MB_SUCCESS) {
      mbev_status = mb_pr_readpar(mbev_verbose, file->path, false, &(file->process), &mbev_error);
      if (!file->process.mbp_format_specified) {
        file->process.mbp_format_specified = true;
        file->process.mbp_format = file->format;
      }
    }

    /* load processed file info */
    if (mbev_status == MB_SUCCESS) {
      struct stat file_status;
      const int fstatus = stat(file->process.mbp_ofile, &file_status);
      if (fstatus == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
        mbev_status =
            mb_get_info(mbev_verbose, file->process.mbp_ofile, &(file->processed_info), mbdef_lonflip, &mbev_error);
        if (mbev_status == MB_SUCCESS)
          file->processed_info_loaded = true;
      }
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
/* Make sure the reverse edit save file (*.resf) generated by mbprocess
 * exists and is up to date for a file whose processed version will be
 * loaded. The *.resf file is written by mbprocess along with the processed
 * file, and allows mbeditviz to recreate the original raw beam states. If
 * the *.resf file is missing, or older than either the raw file or the
 * processed file, mbprocess is rerun to regenerate both. This must be done
 * before mbeditviz locks the raw file, because mbprocess sets its own lock
 * on the raw file and will refuse to process a file that is already locked.
 * Running mbprocess first also ensures the processed file subsequently read
 * by mbeditviz is the same one the *.resf file corresponds to. */
static void mbeditviz_check_resf(struct mbev_file_struct *file) {
  if (!file->processed_info_loaded)
    return;

  struct stat file_status;
  const time_t rawmodtime =
      (stat(file->path, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) ? file_status.st_mtime : 0;
  const time_t ofilemodtime =
      (stat(file->process.mbp_ofile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) ? file_status.st_mtime : 0;
  mb_pathplus resffile = "";
  snprintf(resffile, sizeof(resffile), "%s.resf", file->path);
  const time_t resfmodtime =
      (stat(resffile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) ? file_status.st_mtime : 0;

  if (resfmodtime > 0 && resfmodtime >= rawmodtime && resfmodtime >= ofilemodtime)
    return;

  mb_pathplusplus command = "";
  snprintf(command, sizeof(command), "mbprocess -I \"%s\" -P", file->path);
  fprintf(stderr, "Generating *.resf file by rerunning mbprocess:\n\t%s\n", command);
  const int shellstatus = system(command);

  /* check that the *.resf file now exists and is up to date - mbprocess returns
      a zero exit status even if it declines to process a locked file */
  const time_t newresfmodtime =
      (stat(resffile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) ? file_status.st_mtime : 0;
  if (shellstatus != 0 || newresfmodtime == 0 || newresfmodtime < rawmodtime || newresfmodtime < ofilemodtime) {
    fprintf(stderr, "WARNING: Unable to generate an up to date reverse edit save file:\n\t%s\n", resffile);
    fprintf(stderr, "\tThe original beam flag states of %s cannot be recreated;\n", file->path);
    fprintf(stderr, "\tthe beam flags of the processed file will be treated as the original states.\n");
  }
}
/*--------------------------------------------------------------------*/
/* free up to three asynchronous data arrays (any may be NULL) so that a
 * fallback source can allocate them anew without leaking */
static void mbeditviz_free_async_arrays(double **array1, double **array2, double **array3) {
  double **arrays[3] = {array1, array2, array3};
  for (int i = 0; i < 3; i++) {
    if (arrays[i] != NULL && *arrays[i] != NULL) {
      free(*arrays[i]);
      *arrays[i] = NULL;
    }
  }
}
/*--------------------------------------------------------------------*/
int mbeditviz_load_file(int ifile, bool assertLock) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       ifile:       %d\n", ifile);
  }

  struct mbev_file_struct *file;

  /* lock the file if it needs loading */
  mbev_status = MB_SUCCESS;
  mbev_error = MB_ERROR_NO_ERROR;
  if (ifile >= 0 && ifile < mbev_num_files && !mbev_files[ifile].load_status &&
      mbev_files[ifile].raw_info.nrecords > 0) {
    file = &(mbev_files[ifile]);

    /* make sure the *.resf file is up to date before locking the file,
        because mbprocess will not process a locked file */
    mbeditviz_check_resf(file);

    /* try to lock file */
    if (assertLock && mbdef_uselockfiles) {
      mbev_status = mb_pr_lockswathfile(mbev_verbose, file->path, MBP_LOCK_EDITBATHY, program_name, &mbev_error);
    } else {
      bool locked;
      int lock_purpose;
      mb_path lock_program = "";
      mb_path lock_user = "";
      mb_path lock_cpu = "";
      char lock_date[25] = "";
      mbev_status = mb_pr_lockinfo(mbev_verbose, file->path, &locked, &lock_purpose, lock_program, lock_user, lock_cpu,
                                   lock_date, &mbev_error);

      /* if locked get lock info */
      if (mbev_error == MB_ERROR_FILE_LOCKED) {
        fprintf(stderr, "\nFile %s locked but lock ignored\n", file->path);
        fprintf(stderr, "File locked by <%s> running <%s>\n", lock_user, lock_program);
        fprintf(stderr, "on cpu <%s> at <%s>\n", lock_cpu, lock_date);
        mbev_error = MB_ERROR_NO_ERROR;
        mbev_status = MB_SUCCESS;
      }
    }

    /* if locked let the user know file can't be opened */
    if (mbev_status == MB_FAILURE) {
      /* turn off message */
      (*hideMessage)();

      mb_pathplusplus error1 = "";
      mb_pathplusplus error2 = "";
      mb_pathplusplus error3 = "";

      /* if locked get lock info */
      if (mbev_error == MB_ERROR_FILE_LOCKED) {
        // const int lock_status =
        bool locked;
        int lock_purpose;
        mb_path lock_program = "";
        mb_path lock_user = "";
        mb_path lock_cpu = "";
        char lock_date[25] = "";
        mb_pr_lockinfo(mbev_verbose, file->path, &locked, &lock_purpose, lock_program, lock_user, lock_cpu,
                                     lock_date, &mbev_error);

        snprintf(error1, sizeof(error1), "Unable to open input file:");
        snprintf(error2, sizeof(error2), "File locked by <%s> running <%s>", lock_user, lock_program);
        snprintf(error3, sizeof(error3), "on cpu <%s> at <%s>", lock_cpu, lock_date);
        fprintf(stderr, "\nUnable to open input file:\n");
        fprintf(stderr, "  %s\n", file->path);
        fprintf(stderr, "File locked by <%s> running <%s>\n", lock_user, lock_program);
        fprintf(stderr, "on cpu <%s> at <%s>\n", lock_cpu, lock_date);
      }

      /* else if unable to create lock file there is a permissions problem */
      else if (mbev_error == MB_ERROR_OPEN_FAIL) {
        snprintf(error1, sizeof(error1), "Unable to create lock file");
        snprintf(error2, sizeof(error2), "for intended input file:");
        snprintf(error3, sizeof(error3), "- Likely permissions issue");
        fprintf(stderr, "Unable to create lock file\n");
        fprintf(stderr, "for intended input file:\n");
        fprintf(stderr, "  %s\n", file->path);
        fprintf(stderr, "- Likely permissions issue\n");
      }

      /* put up error dialog */
      (*showErrorDialog)(error1, error2, error3);
    }
  }

  /* load the file if it needs loading and has now been locked */
  if (mbev_status == MB_SUCCESS && ifile >= 0 && ifile < mbev_num_files && !mbev_files[ifile].load_status &&
      mbev_files[ifile].raw_info.nrecords > 0) {
    file = &(mbev_files[ifile]);

    /* allocate memory for pings */
    if (file->raw_info.nrecords > 0) {
      file->pings = (struct mbev_ping_struct *)malloc(sizeof(struct mbev_ping_struct) * (file->raw_info.nrecords + 1));
      if (file->pings != NULL) {
        file->num_pings_alloc = file->raw_info.nrecords + 1;
        memset(file->pings, 0, sizeof(struct mbev_ping_struct) * (file->num_pings_alloc));
        file->num_pings = 0;
      }
      else {
        file->num_pings_alloc = 0;
        file->num_pings = 0;
        mbev_status = MB_FAILURE;
        mbev_error = MB_ERROR_MEMORY_FAIL;
      }
    }

    mb_path swathfile = "";
    int format;
    void *imbio_ptr = NULL;
    int beams_bath;
    int beams_amp;
    int pixels_ss;

    /* open the file for reading */
    if (mbev_status == MB_SUCCESS) {
      /* read processed file if available, raw otherwise (fbt if possible) */
      if (file->processed_info_loaded)
        strcpy(swathfile, file->process.mbp_ofile);
      else
        strcpy(swathfile, file->path);
      format = file->format;
      file->esf_open = false;
      file->esf_changed = false;
      mb_get_shortest_path(mbev_verbose, swathfile, &mbev_error);

      /* use fbt file if possible */
      mb_get_fbt(mbev_verbose, swathfile, &format, &mbev_error);

      /* initialize reading the swath file */

      if ((mbev_status = mb_read_init(mbev_verbose, swathfile, format, mbdef_pings, mbdef_lonflip, mbdef_bounds,
                                      mbdef_btime_i, mbdef_etime_i, mbdef_speedmin, mbdef_timegap, &imbio_ptr,
                                      &mbdef_btime_d, &mbdef_etime_d, &beams_bath, &beams_amp, &pixels_ss, &mbev_error)) !=
          MB_SUCCESS) {
        mb_error(mbev_verbose, mbev_error, &error_message);
        fprintf(stderr, "\nMBIO Error returned from function <mb_read_init>:\n%s\n", error_message);
        fprintf(stderr, "\nSwath sonar File <%s> not initialized for reading\n", file->path);
      }
    }

    char *beamflag = NULL;
    double *bath = NULL;
    double *amp = NULL;
    double *bathacrosstrack = NULL;
    double *bathalongtrack = NULL;
    double *ss = NULL;
    double *ssacrosstrack = NULL;
    double *ssalongtrack = NULL;

    /* allocate memory for data arrays */
    if (mbev_status == MB_SUCCESS) {
      beamflag = NULL;
      bath = NULL;
      amp = NULL;
      bathacrosstrack = NULL;
      bathalongtrack = NULL;
      ss = NULL;
      ssacrosstrack = NULL;
      ssalongtrack = NULL;
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(char), (void **)&beamflag,
                                        &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double), (void **)&bath,
                                        &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status =
            mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_AMPLITUDE, sizeof(double), (void **)&amp, &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
                                        (void **)&bathacrosstrack, &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_BATHYMETRY, sizeof(double),
                                        (void **)&bathalongtrack, &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status =
            mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double), (void **)&ss, &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
                                        (void **)&ssacrosstrack, &mbev_error);
      if (mbev_error == MB_ERROR_NO_ERROR)
        mbev_status = mb_register_array(mbev_verbose, imbio_ptr, MB_MEM_TYPE_SIDESCAN, sizeof(double),
                                        (void **)&ssalongtrack, &mbev_error);

      /* if error initializing memory then don't read the file */
      if (mbev_error != MB_ERROR_NO_ERROR) {
        mb_error(mbev_verbose, mbev_error, &error_message);
        fprintf(stderr, "\nMBIO Error allocating data arrays:\n%s\n", error_message);
      }
    }

    struct mbev_ping_struct *ping;
    struct stat file_status;
    FILE *afp;
    mb_path asyncfile = "";
    mb_pathplus resffile = "";
    mb_path buffer = "";
    char *result = NULL;
    int nread;
    int n_unused;

    /* mbio read and write values */
    void *istore_ptr = NULL;
    int kind;
    double draft;
    char comment[MB_COMMENT_MAXLINE];

    int sensorhead = 0;
    int sensorhead_status = MB_SUCCESS;
    int sensorhead_error = MB_ERROR_NO_ERROR;
    int time_i[7];
    double mtodeglon, mtodeglat;
    double heading, sensordepth;
    double rolldelta, pitchdelta;
    int icenter, iport, istbd;
    double centerdistance, portdistance, stbddistance;
    int iping, ibeam, iedit;
    float value_float = 0.0;
    int read_size = 0;
    int index = 0;

    /* read the data */
    if (mbev_status == MB_SUCCESS) {
      file->num_pings = 0;
      while (mbev_error <= MB_ERROR_NO_ERROR) {
        /* stop if the ping array (sized from the *.inf file's reported
            record count) is already full - guards against a stale or
            incorrect *.inf undercounting the actual number of records
            and overflowing file->pings */
        if (file->num_pings >= file->num_pings_alloc) {
          fprintf(stderr,
                  "\nWarning: file %s contains more pings than reported by its *.inf file; truncating at %d pings\n",
                  file->path, file->num_pings);
          break;
        }

        /* get pointer to next ping */
        ping = &(file->pings[file->num_pings]);

        /* read a ping of data */
        mbev_status = mb_get_all(mbev_verbose, imbio_ptr, &istore_ptr, &kind, ping->time_i, &ping->time_d, &ping->navlon,
                                 &ping->navlat, &ping->speed, &ping->heading, &ping->distance, &ping->altitude,
                                 &ping->sensordepth, &ping->beams_bath, &beams_amp, &pixels_ss, beamflag, bath, amp,
                                 bathacrosstrack, bathalongtrack, ss, ssacrosstrack, ssalongtrack, comment, &mbev_error);

        /* ignore minor errors */
        if (kind == MB_DATA_DATA && (mbev_error == MB_ERROR_TIME_GAP || mbev_error == MB_ERROR_OUT_BOUNDS ||
                                     mbev_error == MB_ERROR_OUT_TIME || mbev_error == MB_ERROR_SPEED_TOO_SMALL)) {
          mbev_status = MB_SUCCESS;
          mbev_error = MB_ERROR_NO_ERROR;
        }

        /* check for multiplicity of pings */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA) {
          sensorhead_status = mb_sensorhead(mbev_verbose, imbio_ptr, istore_ptr, &sensorhead, &sensorhead_error);
          if (sensorhead_status == MB_SUCCESS) {
            ping->multiplicity = sensorhead;
          }
          else if (file->num_pings > 0 && fabs(ping->time_d - file->pings[file->num_pings - 1].time_d) < MB_ESF_MAXTIMEDIFF) {
            ping->multiplicity = file->pings[file->num_pings - 1].multiplicity + 1;
          }
          else {
            ping->multiplicity = 0;
          }
        }

        /* allocate memory for pings */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA) {
          if ((ping->beamflag = (char *)malloc(ping->beams_bath)) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->beamflagorg = (char *)malloc(ping->beams_bath)) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->beamcolor = (int *)malloc(sizeof(int) * ping->beams_bath)) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bath = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->amp = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathacrosstrack = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathalongtrack = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathcorr = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathlon = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathlat = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathx = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if ((ping->bathy = (double *)malloc(sizeof(double) * (ping->beams_bath))) == NULL)
            mbev_error = MB_ERROR_MEMORY_FAIL;
          if (mbev_error == MB_ERROR_MEMORY_FAIL) {
            fprintf(stderr, "MEMORY FAILURE in mbeditviz_load_file\n");
            mbev_status = MB_FAILURE;
            if (ping->beamflag != NULL) {
              free(ping->beamflag);
              ping->beamflag = NULL;
            }
            if (ping->beamflagorg != NULL) {
              free(ping->beamflagorg);
              ping->beamflagorg = NULL;
            }
            if (ping->beamcolor != NULL) {
              free(ping->beamcolor);
              ping->beamcolor = NULL;
            }
            if (ping->bath != NULL) {
              free(ping->bath);
              ping->bath = NULL;
            }
            if (ping->amp != NULL) {
              free(ping->amp);
              ping->amp = NULL;
            }
            if (ping->bathacrosstrack != NULL) {
              free(ping->bathacrosstrack);
              ping->bathacrosstrack = NULL;
            }
            if (ping->bathalongtrack != NULL) {
              free(ping->bathalongtrack);
              ping->bathalongtrack = NULL;
            }
            if (ping->bathcorr != NULL) {
              free(ping->bathcorr);
              ping->bathcorr = NULL;
            }
            if (ping->bathlon != NULL) {
              free(ping->bathlon);
              ping->bathlon = NULL;
            }
            if (ping->bathlat != NULL) {
              free(ping->bathlat);
              ping->bathlat = NULL;
            }
            if (ping->bathx != NULL) {
              free(ping->bathx);
              ping->bathx = NULL;
            }
            if (ping->bathy != NULL) {
              free(ping->bathy);
              ping->bathy = NULL;
            }
          }
        }
        /* fprintf(stderr,"num_pings:%d ping:%p beamflags: %p
         * %p\n",file->num_pings,ping,ping->beamflag,ping->beamflagorg); */

        /* copy data into ping arrays */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA) {
          mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias, mbev_timelag, &heading,
                                  &sensordepth, &rolldelta, &pitchdelta);
          mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);

          for (ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
            ping->beamflag[ibeam] = beamflag[ibeam];
            ping->beamflagorg[ibeam] = beamflag[ibeam];
            ping->beamcolor[ibeam] = MBV_COLOR_BLACK;
            if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam]) &&
                (isnan(bath[ibeam]) || isnan(bathacrosstrack[ibeam]) || isnan(bathalongtrack[ibeam]))) {
              ping->beamflag[ibeam] = MB_FLAG_NULL;
              fprintf(stderr, "\nEncountered NaN value in swath data from file: %s\n", swathfile);
              fprintf(stderr, "     Ping time: %4.4d/%2.2d/%2.2d %2.2d:%2.2d:%2.2d.%6.6d\n", ping->time_i[0],
                      ping->time_i[1], ping->time_i[2], ping->time_i[3], ping->time_i[4], ping->time_i[5],
                      ping->time_i[6]);
              fprintf(stderr, "     Beam bathymetry: %d %f %f %f\n", ibeam, ping->bath[ibeam],
                      ping->bathacrosstrack[ibeam], ping->bathalongtrack[ibeam]);
            }
            if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam])) {
              /* copy bath */
              ping->bath[ibeam] = bath[ibeam];
              if (beams_amp == ping->beams_bath)
                ping->amp[ibeam] = amp[ibeam];
              else
                ping->amp[ibeam] = 0.0;
              ping->bathacrosstrack[ibeam] = bathacrosstrack[ibeam];
              ping->bathalongtrack[ibeam] = bathalongtrack[ibeam];

              /* apply rotations and calculate position */
              mbeditviz_beam_position(ping->navlon, ping->navlat, mtodeglon, mtodeglat,
                                      ping->bath[ibeam] - ping->sensordepth, ping->bathacrosstrack[ibeam],
                                      ping->bathalongtrack[ibeam], sensordepth, rolldelta, pitchdelta, heading,
                                      &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
            }
          }

        	/* check for dual profile (e.g. dual swath mode on Kongsberg multibeams) */
					ping->dualprofile = false;
					ping->dualprofilebeam = 0;
					double xtrack_min = 0.0;
					double xtrack_max = 0.0;
					double xtrack_absmax = 0.0;
					bool first = true;
					for (int j = 0; j < ping->beams_bath; j++) {
						if (mb_beam_ok(ping->beamflag[j])) {
							if (first) {
								xtrack_min = ping->bathacrosstrack[j];
								xtrack_max = ping->bathacrosstrack[j];
								first = false;
							}
							else {
								xtrack_min = MIN(xtrack_min, ping->bathacrosstrack[j]);
								xtrack_max = MAX(xtrack_max, ping->bathacrosstrack[j]);
							}
						}
					}
					if (first) {
						for (int j = 0; j < ping->beams_bath; j++) {
							if (!mb_beam_check_flag_unusable2(ping->beamflag[j])) {
								if (first) {
									xtrack_min = ping->bathacrosstrack[j];
									xtrack_max = ping->bathacrosstrack[j];
									first = false;
								}
								else {
									xtrack_min = MIN(xtrack_min, ping->bathacrosstrack[j]);
									xtrack_max = MAX(xtrack_max, ping->bathacrosstrack[j]);
								}
							}
						}
					}
					first = true;
					double xtrack_old = 0.0;
					xtrack_absmax = MAX(fabs(xtrack_min), fabs(xtrack_max));
					for (int j = 0; j < ping->beams_bath; j++) {
						if (!mb_beam_check_flag_unusable2(ping->beamflag[j])) {
							if (first) {
								xtrack_old = ping->bathacrosstrack[j];
								first = false;
							}
							else {
								double xtrack_diff = ping->bathacrosstrack[j] - xtrack_old;
								if (xtrack_diff < 0.0 && fabs(xtrack_diff) > 0.5 * xtrack_absmax) {
									ping->dualprofile = true;
									ping->dualprofilebeam = j;
								}
								xtrack_old = ping->bathacrosstrack[j];
							}
						}
					}
        }

        /* extract some more values */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA) {
          mbev_status = mb_extract_nav(mbev_verbose, imbio_ptr, istore_ptr, &kind, ping->time_i, &ping->time_d,
                                       &ping->navlon, &ping->navlat, &ping->speed, &ping->heading, &draft, &ping->roll,
                                       &ping->pitch, &ping->heave, &mbev_error);
        }

        /* get swathbounds */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA) {
          if (format == MBF_MBPRONAV) {
            mbev_status = mbsys_singlebeam_swathbounds(mbev_verbose, imbio_ptr, istore_ptr, &kind, &ping->portlon,
                                                       &ping->portlat, &ping->stbdlon, &ping->stbdlat, &mbev_error);
            // if (ping->portlon != ping->stbdlon || ping->portlat != ping->stbdlat)
            //  swathbounds = true;
          }

          else {
          	mbev_status = mb_swathbounds(mbev_verbose, false, ping->beams_bath, 0, 
          																ping->beamflag, ping->bathacrosstrack,
          																NULL, NULL, &iport, &icenter, &istbd, 
          																NULL, NULL, NULL, &mbev_error);

            mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
            /* only usable beams have positions: for a ping without one mb_swathbounds()
               returns the middle beam, and for a ping without beams it sets no index */
            if (ping->beams_bath > 0 && !mb_beam_check_flag_unusable(ping->beamflag[icenter])) {
              ping->portlon = ping->bathlon[iport];
              ping->portlat = ping->bathlat[iport];
              ping->stbdlon = ping->bathlon[istbd];
              ping->stbdlat = ping->bathlat[istbd];
            }
            else {
              ping->portlon = ping->navlon;
              ping->portlat = ping->navlat;
              ping->stbdlon = ping->navlon;
              ping->stbdlat = ping->navlat;
            }
          }
        }

        /* set the topo_type and beamwidths with the first ping: fbt and GSF files
           have them in the pings, not known yet when the file is opened */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA && file->num_pings == 0) {
          struct mb_io_struct *imb_io_ptr = (struct mb_io_struct *)imbio_ptr;
          file->beamwidth_xtrack = imb_io_ptr->beamwidth_xtrack;
          file->beamwidth_ltrack = imb_io_ptr->beamwidth_ltrack;
          mbev_status = mb_sonartype(mbev_verbose, imbio_ptr, istore_ptr, &file->topo_type, &mbev_error);
        }

        /* increment counters */
        if (mbev_error == MB_ERROR_NO_ERROR && kind == MB_DATA_DATA)
          file->num_pings++;

        /* print debug statements */
        if (mbev_verbose >= 2) {
          fprintf(stderr, "\ndbg2  Ping read in program <%s>\n", program_name);
          fprintf(stderr, "dbg2       kind:           %d\n", kind);
          fprintf(stderr, "dbg2       error:          %d\n", mbev_error);
          fprintf(stderr, "dbg2       status:         %d\n", mbev_status);
        }
        if (mbev_verbose >= 2 && kind == MB_DATA_COMMENT) {
          fprintf(stderr, "dbg2       comment:        %s\n", comment);
        }
        if (mbev_verbose >= 2 && mbev_error <= 0 && kind == MB_DATA_DATA) {
          fprintf(stderr, "dbg2       time_i:         %4d/%2d/%2d %2.2d:%2.2d:%2.2d.%6.6d\n", ping->time_i[0],
                  ping->time_i[1], ping->time_i[2], ping->time_i[3], ping->time_i[4], ping->time_i[5], ping->time_i[6]);
          fprintf(stderr, "dbg2       time_d:         %f\n", ping->time_d);
          fprintf(stderr, "dbg2       navlon:         %f\n", ping->navlon);
          fprintf(stderr, "dbg2       navlat:         %f\n", ping->navlat);
          fprintf(stderr, "dbg2       speed:          %f\n", ping->speed);
          fprintf(stderr, "dbg2       heading:        %f\n", ping->heading);
          fprintf(stderr, "dbg2       distance:       %f\n", ping->distance);
          fprintf(stderr, "dbg2       beams_bath:     %d\n", ping->beams_bath);
          fprintf(stderr, "dbg2       beams_amp:      %d\n", beams_amp);
          fprintf(stderr, "dbg2       pixels_ss:      %d\n", pixels_ss);
        }
      }

      /* close the file */
      mbev_status = mb_close(mbev_verbose, &imbio_ptr, &mbev_error);

      /* if processed file read, then reset the beam edits to the original raw state
       * by reading in an *.resf (reverse edit save file) generated by mbprocess */
      if (file->processed_info_loaded) {
        /* the *.resf file was regenerated if needed by mbeditviz_check_resf()
            before the file was locked - now read and apply the reverse edits */
        snprintf(resffile, sizeof(resffile), "%s.resf", file->path);
        mbev_status = mb_esf_open(mbev_verbose, program_name, resffile,
                      true, MBP_ESF_NOWRITE, &(file->esf),
                      &mbev_error);
        if (mbev_status == MB_SUCCESS) {
          file->esf_open = true;
          mbev_num_esf_open++;
          if (mbev_verbose > 0)
            fprintf(stderr, "%d reverse edits read from %s...\n", file->esf.nedit, resffile);
        }
        else {
          file->esf_open = false;
          mbev_status = MB_SUCCESS;
          mbev_error = MB_ERROR_NO_ERROR;
        }
        if (file->esf_open) {
          /* loop over pings applying edits */
          (*showMessage)("MBeditviz is recreating original beam states...");
          if (mbev_verbose > 0)
            fprintf(stderr, "MBeditviz is applying %d reverse edits\n", file->esf.nedit);
          for (iping = 0; iping < file->num_pings; iping++) {
            ping = &(file->pings[iping]);

            /* apply edits for this ping */
            mb_esf_apply(mbev_verbose, &(file->esf), ping->time_d, ping->multiplicity, ping->beams_bath,
                         ping->beamflag, &mbev_error);
            for (ibeam = 0; ibeam < ping->beams_bath; ibeam++)
              ping->beamflagorg[ibeam] = ping->beamflag[ibeam];

            /* update message every 250 records */
            if (iping % 250 == 0) {
              snprintf(message, sizeof(message), "MBeditviz: reverse edits applied to %d of %d records so far...", iping,
                      file->num_pings);
              (*showMessage)(message);
            }
          }

          /* close the esf */
          if (file->esf_open) {
            mb_esf_close(mbev_verbose, &file->esf, &mbev_error);
            file->esf_open = false;
            mbev_num_esf_open--;
          }
        }
      }

      /* attempt to load bathymetry edits */
      mbev_status = mb_esf_load(mbev_verbose, program_name, file->path, true, MBP_ESF_NOWRITE, file->esffile,
                                &(file->esf), &mbev_error);
      if (mbev_status == MB_SUCCESS) {
        file->esf_open = true;
        mbev_num_esf_open++;
      }
      else {
        file->esf_open = false;
        mbev_status = MB_SUCCESS;
        mbev_error = MB_ERROR_NO_ERROR;
      }
      if (file->esf_open) {
        /* loop over pings applying edits */
        if (mbev_verbose > 0)
          fprintf(stderr, "MBeditviz is applying %d saved edits from version %d esf file %s\n", file->esf.nedit,
                  file->esf.version, file->path);
        (*showMessage)("MBeditviz is applying saved edits...");
        for (iping = 0; iping < file->num_pings; iping++) {
          ping = &(file->pings[iping]);

          /* apply edits for this ping */
          mb_esf_apply(mbev_verbose, &(file->esf), ping->time_d, ping->multiplicity, ping->beams_bath, ping->beamflag,
                       &mbev_error);
          for (ibeam = 0; ibeam < ping->beams_bath; ibeam++)
            ping->beamflagorg[ibeam] = ping->beamflag[ibeam];

          /* update message every 250 records */
          if (iping % 250 == 0) {
            snprintf(message, sizeof(message), "MBeditviz: saved edits applied to %d of %d records so far...", iping, file->num_pings);
            (*showMessage)(message);
          }
        }

        /* check for unused edits */
        n_unused = 0;
        for (iedit = 0; iedit < file->esf.nedit; iedit++) {
          if (file->esf.edit[iedit].use == 0) {
            n_unused++;
            mb_get_date(mbev_verbose, file->esf.edit[iedit].time_d, time_i);
            fprintf(stderr, "Unused beam edit: %f %4.4d/%2.2d/%2.2d %2.2d:%2.2d:%2.2d.%6.6d beam:%d action:%d\n",
                    file->esf.edit[iedit].time_d, time_i[0], time_i[1], time_i[2], time_i[3], time_i[4], time_i[5],
                    time_i[6], file->esf.edit[iedit].beam, file->esf.edit[iedit].action);
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Total unused beam edits for file %s: %d\n", swathfile, n_unused);

        /* close the esf */
        if (file->esf_open) {
          mb_esf_close(mbev_verbose, &file->esf, &mbev_error);
          file->esf_open = false;
          mbev_num_esf_open--;
        }
      }
    }

    /* load asynchronous data if available */
    if (mbev_status == MB_SUCCESS) {
      /* try to load asynchronous heading data from .bah file */
      snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".bah");
      if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR &&
          file_status.st_size > 0) {
        /* allocate space for asynchronous heading */
        file->n_async_heading = file_status.st_size / (sizeof(double) + sizeof(float));
        file->n_async_heading_alloc = 0;
        if (file->n_async_heading > 0) {
          if ((file->async_heading_time_d = (double *)malloc(sizeof(double) * (file->n_async_heading))) != NULL &&
              (file->async_heading_heading = (double *)malloc(sizeof(double) * (file->n_async_heading))) != NULL) {
            file->n_async_heading_alloc = file->n_async_heading;
          }
          else if (file->async_heading_time_d != NULL) {
            free(file->async_heading_time_d);
            file->async_heading_time_d = NULL;
          }
        }
        file->n_async_heading = 0;

        /* read the asynchronous heading data */
        if ((afp = fopen(asyncfile, "rb")) != NULL) {
          read_size = sizeof(double) + sizeof(float);
          for (int i = 0; i < file->n_async_heading_alloc; i++) {
            if (fread(buffer, read_size, 1, afp) != 1)
              break;
            index = 0;
            mb_get_binary_double(true, &buffer[index], &file->async_heading_time_d[i]);
            index += 8;
            mb_get_binary_float(true, &buffer[index], &value_float);
            // index += 4;
            file->async_heading_heading[i] = value_float;
            file->n_async_heading++;
          }
          fclose(afp);
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d heading data from file %s\n", file->n_async_heading, asyncfile);
      }

      /* if necessary try to load heading data from ath file */
      if (file->n_async_heading <= 0) {
        mbeditviz_free_async_arrays(&file->async_heading_time_d, &file->async_heading_heading, NULL);
        snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".ath");
        if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
          /* count the asynchronous heading data */
          file->n_async_heading = 0;
          file->n_async_heading_alloc = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while ((result = fgets(buffer, MBP_FILENAMESIZE, afp)) == buffer)
              if (buffer[0] != '#')
                file->n_async_heading++;
            fclose(afp);
          }

          /* allocate space for asynchronous heading */
          if (file->n_async_heading > 0) {
            if ((file->async_heading_time_d = (double *)malloc(sizeof(double) * (file->n_async_heading))) != NULL) {
              if ((file->async_heading_heading = (double *)malloc(sizeof(double) * (file->n_async_heading))) !=
                  NULL) {
                file->n_async_heading_alloc = file->n_async_heading;
              }
              else if (file->async_heading_time_d != NULL) {
                free(file->async_heading_time_d);
                file->async_heading_time_d = NULL;
              }
            }
          }

          /* read the asynchronous heading data */
          file->n_async_heading = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while (file->n_async_heading < file->n_async_heading_alloc
                   && (result = fgets(buffer, sizeof(buffer), afp)) == buffer) {
              if (buffer[0] != '#') {
                nread = sscanf(buffer, "%lf %lf", &(file->async_heading_time_d[file->n_async_heading]),
                               &(file->async_heading_heading[file->n_async_heading]));
                if (nread == 2)
                  file->n_async_heading++;
              }
            }
            fclose(afp);
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d heading data from file %s\n", file->n_async_heading, asyncfile);
      }

      /* if heading data not loaded from file extract from ping data */
      if (file->n_async_heading <= 0) {
        mbeditviz_free_async_arrays(&file->async_heading_time_d, &file->async_heading_heading, NULL);
        if (file->num_pings > 0) {
          if ((file->async_heading_time_d = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
            if ((file->async_heading_heading = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
              file->n_async_heading = file->num_pings;
              file->n_async_heading_alloc = file->n_async_heading;
            }
            else if (file->async_heading_time_d != NULL) {
              free(file->async_heading_time_d);
              file->async_heading_time_d = NULL;
            }
          }
          for (iping = 0; iping < file->n_async_heading; iping++) {
            ping = &(file->pings[iping]);
            file->async_heading_time_d[iping] = ping->time_d;
            file->async_heading_heading[iping] = ping->heading;
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d heading data from ping data of file %s\n", file->n_async_heading, file->path);
      }

      /* try to load asynchronous sensordepth data from .bas file */
      snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".bas");
      if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR &&
          file_status.st_size > 0) {
        /* allocate space for asynchronous sensordepth */
        file->n_async_sensordepth = file_status.st_size / (sizeof(double) + sizeof(float));
        file->n_async_sensordepth_alloc = 0;
        if (file->n_async_sensordepth > 0) {
          if ((file->async_sensordepth_time_d = (double *)malloc(sizeof(double) * (file->n_async_sensordepth))) != NULL &&
              (file->async_sensordepth_sensordepth = (double *)malloc(sizeof(double) * (file->n_async_sensordepth))) !=
                  NULL) {
            file->n_async_sensordepth_alloc = file->n_async_sensordepth;
          }
          else if (file->async_sensordepth_time_d != NULL) {
            free(file->async_sensordepth_time_d);
            file->async_sensordepth_time_d = NULL;
          }
        }
        file->n_async_sensordepth = 0;

        /* read the asynchronous sensordepth data */
        if ((afp = fopen(asyncfile, "rb")) != NULL) {
          read_size = sizeof(double) + sizeof(float);
          for (int i = 0; i < file->n_async_sensordepth_alloc; i++) {
            if (fread(buffer, read_size, 1, afp) != 1)
              break;
            index = 0;
            mb_get_binary_double(true, &buffer[index], &file->async_sensordepth_time_d[i]);
            index += 8;
            mb_get_binary_float(true, &buffer[index], &value_float);
            // index += 4;
            file->async_sensordepth_sensordepth[i] = value_float;
            file->n_async_sensordepth++;
          }
          fclose(afp);
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d sensordepth data from file %s\n", file->n_async_sensordepth, asyncfile);
      }

      /* if necessary try to load sensordepth data from ats file */
      if (file->n_async_sensordepth <= 0) {
        mbeditviz_free_async_arrays(&file->async_sensordepth_time_d, &file->async_sensordepth_sensordepth, NULL);
        snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".ats");
        if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
          /* count the asynchronous sensordepth data */
          file->n_async_sensordepth = 0;
          file->n_async_sensordepth_alloc = 0;
          /* free any sensordepth arrays allocated by an earlier attempt
              (e.g. a partially successful .bas load above) before this
              block reassigns the pointers via malloc() below, so that
              attempt's buffer is not leaked */
          if (file->async_sensordepth_time_d != NULL) {
            free(file->async_sensordepth_time_d);
            file->async_sensordepth_time_d = NULL;
          }
          if (file->async_sensordepth_sensordepth != NULL) {
            free(file->async_sensordepth_sensordepth);
            file->async_sensordepth_sensordepth = NULL;
          }
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while ((result = fgets(buffer, MBP_FILENAMESIZE, afp)) == buffer)
              if (buffer[0] != '#')
                file->n_async_sensordepth++;
            fclose(afp);
          }

          /* allocate space for asynchronous sensordepth */
          if (file->n_async_sensordepth > 0) {
            if ((file->async_sensordepth_time_d = (double *)malloc(sizeof(double) * (file->n_async_sensordepth))) !=
                NULL) {
              if ((file->async_sensordepth_sensordepth =
                       (double *)malloc(sizeof(double) * (file->n_async_sensordepth))) != NULL) {
                file->n_async_sensordepth_alloc = file->n_async_sensordepth;
              }
              else if (file->async_sensordepth_time_d != NULL) {
                free(file->async_sensordepth_time_d);
                file->async_sensordepth_time_d = NULL;
              }
            }
          }

          /* read the asynchronous sensordepth data */
          file->n_async_sensordepth = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while (file->n_async_sensordepth < file->n_async_sensordepth_alloc
                   && (result = fgets(buffer, sizeof(buffer), afp)) == buffer) {
              if (buffer[0] != '#') {
                nread = sscanf(buffer, "%lf %lf", &(file->async_sensordepth_time_d[file->n_async_sensordepth]),
                               &(file->async_sensordepth_sensordepth[file->n_async_sensordepth]));
                if (nread == 2)
                  file->n_async_sensordepth++;
              }
            }
            fclose(afp);
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d sensordepth data from file %s\n", file->n_async_sensordepth, asyncfile);
      }

      /* if sensordepth data not loaded from file extract from ping data */
      if (file->n_async_sensordepth <= 0) {
        mbeditviz_free_async_arrays(&file->async_sensordepth_time_d, &file->async_sensordepth_sensordepth, NULL);
        if (file->num_pings > 0) {
          if ((file->async_sensordepth_time_d = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
            if ((file->async_sensordepth_sensordepth = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
              file->n_async_sensordepth = file->num_pings;
              file->n_async_sensordepth_alloc = file->n_async_sensordepth;
            }
            else if (file->async_sensordepth_time_d != NULL) {
              free(file->async_sensordepth_time_d);
              file->async_sensordepth_time_d = NULL;
            }
          }
          for (iping = 0; iping < file->n_async_sensordepth; iping++) {
            ping = &(file->pings[iping]);
            file->async_sensordepth_time_d[iping] = ping->time_d;
            file->async_sensordepth_sensordepth[iping] = ping->sensordepth;
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d sensordepth data from ping data of file %s\n", file->n_async_sensordepth,
                  file->path);
      }

      /* try to load asynchronous attitude data from .baa file */
      snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".baa");
      if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR &&
          file_status.st_size > 0) {
        /* allocate space for asynchronous attitude */
        file->n_async_attitude = file_status.st_size / (sizeof(double) + 2 * sizeof(float));
        file->n_async_attitude_alloc = 0;
        if (file->n_async_attitude > 0) {
          if ((file->async_attitude_time_d = (double *)malloc(sizeof(double) * (file->n_async_attitude))) != NULL &&
              (file->async_attitude_roll = (double *)malloc(sizeof(double) * (file->n_async_attitude))) != NULL &&
              (file->async_attitude_pitch = (double *)malloc(sizeof(double) * (file->n_async_attitude))) != NULL) {
            file->n_async_attitude_alloc = file->n_async_attitude;
          }
          else {
            if (file->async_attitude_time_d != NULL) {
              free(file->async_attitude_time_d);
              file->async_attitude_time_d = NULL;
            }
            if (file->async_attitude_roll != NULL) {
              free(file->async_attitude_roll);
              file->async_attitude_roll = NULL;
            }
          }
        }
        file->n_async_attitude = 0;

        /* read the asynchronous attitude data */
        if ((afp = fopen(asyncfile, "rb")) != NULL) {
          read_size = sizeof(double) + 2 * sizeof(float);
          for (int i = 0; i < file->n_async_attitude_alloc; i++) {
            if (fread(buffer, read_size, 1, afp) != 1)
              break;
            {
              index = 0;
              mb_get_binary_double(true, &buffer[index], &file->async_attitude_time_d[i]);
              index += 8;
              mb_get_binary_float(true, &buffer[index], &value_float);
              index += 4;
              file->async_attitude_roll[i] = value_float;
              mb_get_binary_float(true, &buffer[index], &value_float);
              // index += 4;
              file->async_attitude_pitch[i] = value_float;
              file->n_async_attitude++;
            }
            // fprintf(stderr,"Attitude: %d  %.6f %.3f
            // %.3f\n",i,file->async_attitude_time_d[i],file->async_attitude_roll[i],file->async_attitude_pitch[i]);
          }
          fclose(afp);
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from file %s\n", file->n_async_attitude, asyncfile);
      }

      /* if necessary try to load asynchronous attitude data from ata file */
      if (file->n_async_attitude <= 0) {
        mbeditviz_free_async_arrays(&file->async_attitude_time_d, &file->async_attitude_roll, &file->async_attitude_pitch);
        snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".ata");
        if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
          /* count the asynchronous attitude data */
          file->n_async_attitude = 0;
          file->n_async_attitude_alloc = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while ((result = fgets(buffer, MBP_FILENAMESIZE, afp)) == buffer)
              if (buffer[0] != '#')
                file->n_async_attitude++;
            fclose(afp);
          }

          /* allocate space for asynchronous attitude */
          if (file->n_async_attitude > 0) {
            if ((file->async_attitude_time_d = (double *)malloc(sizeof(double) * (file->n_async_attitude))) != NULL) {
              if ((file->async_attitude_roll = (double *)malloc(sizeof(double) * (file->n_async_attitude))) !=
                  NULL) {
                if ((file->async_attitude_pitch = (double *)malloc(sizeof(double) * (file->n_async_attitude))) !=
                    NULL) {
                  file->n_async_attitude_alloc = file->n_async_attitude;
                }
                else {
                  if (file->async_attitude_time_d != NULL) {
                    free(file->async_attitude_time_d);
                    file->async_attitude_time_d = NULL;
                  }
                  if (file->async_attitude_roll != NULL) {
                    free(file->async_attitude_roll);
                    file->async_attitude_roll = NULL;
                  }
                }
              }
              else if (file->async_attitude_time_d != NULL) {
                free(file->async_attitude_time_d);
                file->async_attitude_time_d = NULL;
              }
            }
          }

          /* read the asynchronous attitude data */
          file->n_async_attitude = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while (file->n_async_attitude < file->n_async_attitude_alloc
                   && (result = fgets(buffer, sizeof(buffer), afp)) == buffer) {
              if (buffer[0] != '#') {
                nread = sscanf(buffer, "%lf %lf %lf", &(file->async_attitude_time_d[file->n_async_attitude]),
                               &(file->async_attitude_roll[file->n_async_attitude]),
                               &(file->async_attitude_pitch[file->n_async_attitude]));
                if (nread == 3)
                  file->n_async_attitude++;
              }
            }
            fclose(afp);
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from file %s\n", file->n_async_attitude, asyncfile);
      }

      /* if attitude data not loaded from file extract from ping data */
      if (file->n_async_attitude <= 0) {
        mbeditviz_free_async_arrays(&file->async_attitude_time_d, &file->async_attitude_roll, &file->async_attitude_pitch);
        if (file->num_pings > 0) {
          if ((file->async_attitude_time_d = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
            if ((file->async_attitude_roll = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
              if ((file->async_attitude_pitch = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
                file->n_async_attitude = file->num_pings;
                file->n_async_attitude_alloc = file->n_async_attitude;
              }
              else {
                if (file->async_attitude_time_d != NULL) {
                  free(file->async_attitude_time_d);
                  file->async_attitude_time_d = NULL;
                }
                if (file->async_attitude_roll != NULL) {
                  free(file->async_attitude_roll);
                  file->async_attitude_roll = NULL;
                }
              }
            }
            else if (file->async_attitude_time_d != NULL) {
              free(file->async_attitude_time_d);
              file->async_attitude_time_d = NULL;
            }
          }
          for (iping = 0; iping < file->n_async_attitude; iping++) {
            ping = &(file->pings[iping]);
            file->async_attitude_time_d[iping] = ping->time_d;
            file->async_attitude_roll[iping] = ping->roll;
            file->async_attitude_pitch[iping] = ping->pitch;
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from ping data of file %s\n", file->n_async_attitude, file->path);
      }

      /* try to load synchronous attitude data from .bsa file */
      snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".bsa");
      if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR &&
          file_status.st_size > 0) {
        /* allocate space for synchronous attitude */
        file->n_sync_attitude = file_status.st_size / (sizeof(double) + 2 * sizeof(float));
        file->n_sync_attitude_alloc = 0;
        if (file->n_sync_attitude > 0) {
          if ((file->sync_attitude_time_d = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) != NULL &&
              (file->sync_attitude_roll = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) != NULL &&
              (file->sync_attitude_pitch = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) != NULL) {
            file->n_sync_attitude_alloc = file->n_sync_attitude;
          }
          else {
            if (file->sync_attitude_time_d != NULL) {
              free(file->sync_attitude_time_d);
              file->sync_attitude_time_d = NULL;
            }
            if (file->sync_attitude_roll != NULL) {
              free(file->sync_attitude_roll);
              file->sync_attitude_roll = NULL;
            }
          }
        }
        file->n_sync_attitude = 0;

        /* read the synchronous attitude data */
        if ((afp = fopen(asyncfile, "rb")) != NULL) {
          read_size = sizeof(double) + 2 * sizeof(float);
          for (int i = 0; i < file->n_sync_attitude_alloc; i++) {
            if (fread(buffer, read_size, 1, afp) != 1)
              break;
            {
              index = 0;
              mb_get_binary_double(true, &buffer[index], &file->sync_attitude_time_d[i]);
              index += 8;
              mb_get_binary_float(true, &buffer[index], &value_float);
              index += 4;
              file->sync_attitude_roll[i] = value_float;
              mb_get_binary_float(true, &buffer[index], &value_float);
              // index += 4;
              file->sync_attitude_pitch[i] = value_float;
              file->n_sync_attitude++;
            }
          }
          fclose(afp);
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from file %s\n", file->n_sync_attitude, asyncfile);
      }

      /* if necessary try to load synchronous attitude data from sta file */
      if (file->n_sync_attitude <= 0) {
        mbeditviz_free_async_arrays(&file->sync_attitude_time_d, &file->sync_attitude_roll, &file->sync_attitude_pitch);
        snprintf(asyncfile, sizeof(asyncfile), "%s%s", file->path, ".sta");
        if (stat(asyncfile, &file_status) == 0 && (file_status.st_mode & S_IFMT) != S_IFDIR) {
          /* count the synchronous attitude data */
          file->n_sync_attitude = 0;
          file->n_sync_attitude_alloc = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while ((result = fgets(buffer, MBP_FILENAMESIZE, afp)) == buffer)
              if (buffer[0] != '#')
                file->n_sync_attitude++;
            fclose(afp);
          }

          /* allocate space for synchronous attitude */
          if (file->n_sync_attitude > 0) {
            if ((file->sync_attitude_time_d = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) != NULL) {
              if ((file->sync_attitude_roll = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) != NULL) {
                if ((file->sync_attitude_pitch = (double *)malloc(sizeof(double) * (file->n_sync_attitude))) !=
                    NULL) {
                  file->n_sync_attitude_alloc = file->n_sync_attitude;
                }
                else {
                  if (file->sync_attitude_time_d != NULL) {
                    free(file->sync_attitude_time_d);
                    file->sync_attitude_time_d = NULL;
                  }
                  if (file->sync_attitude_roll != NULL) {
                    free(file->sync_attitude_roll);
                    file->sync_attitude_roll = NULL;
                  }
                }
              }
              else if (file->sync_attitude_time_d != NULL) {
                free(file->sync_attitude_time_d);
                file->sync_attitude_time_d = NULL;
              }
            }
          }

          /* read the synchronous attitude data */
          file->n_sync_attitude = 0;
          if ((afp = fopen(asyncfile, "r")) != NULL) {
            while (file->n_sync_attitude < file->n_sync_attitude_alloc
                   && (result = fgets(buffer, sizeof(buffer), afp)) == buffer) {
              if (buffer[0] != '#') {
                nread = sscanf(buffer, "%lf %lf %lf", &(file->sync_attitude_time_d[file->n_sync_attitude]),
                               &(file->sync_attitude_roll[file->n_sync_attitude]),
                               &(file->sync_attitude_pitch[file->n_sync_attitude]));
                if (nread == 3)
                  file->n_sync_attitude++;
              }
            }
            fclose(afp);
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from file %s\n", file->n_sync_attitude, asyncfile);
      }

      /* if attitude data not loaded from file extract from ping data */
      if (file->n_sync_attitude <= 0) {
        mbeditviz_free_async_arrays(&file->sync_attitude_time_d, &file->sync_attitude_roll, &file->sync_attitude_pitch);
        if (file->num_pings > 0) {
          if ((file->sync_attitude_time_d = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
            if ((file->sync_attitude_roll = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
              if ((file->sync_attitude_pitch = (double *)malloc(sizeof(double) * (file->num_pings))) != NULL) {
                file->n_sync_attitude = file->num_pings;
                file->n_sync_attitude_alloc = file->n_sync_attitude;
              }
              else {
                if (file->sync_attitude_time_d != NULL) {
                  free(file->sync_attitude_time_d);
                  file->sync_attitude_time_d = NULL;
                }
                if (file->sync_attitude_roll != NULL) {
                  free(file->sync_attitude_roll);
                  file->sync_attitude_roll = NULL;
                }
              }
            }
            else if (file->sync_attitude_time_d != NULL) {
              free(file->sync_attitude_time_d);
              file->sync_attitude_time_d = NULL;
            }
          }
          for (iping = 0; iping < file->n_sync_attitude; iping++) {
            ping = &(file->pings[iping]);
            file->sync_attitude_time_d[iping] = ping->time_d;
            file->sync_attitude_roll[iping] = ping->roll;
            file->sync_attitude_pitch[iping] = ping->pitch;
          }
        }
        if (mbev_verbose > 0)
          fprintf(stderr, "Loaded %d attitude data from ping data of file %s\n", file->n_sync_attitude, file->path);
      }
    }

    if (mbev_verbose > 0)
      fprintf(stderr, "loaded swathfile:%s file->processed_info_loaded:%d file->process.mbp_edit_mode:%d\n\n", swathfile,
              file->processed_info_loaded, file->process.mbp_edit_mode);
    else
      fprintf(stderr, "loaded swathfile:%s\n", swathfile);

    /* set the load status */
    if (mbev_status == MB_SUCCESS) {
      file->load_status = true;
      mbev_num_files_loaded++;
    }

    /* release the memory (and any lock) of a file that failed to load */
    else {
      file->load_status = true;
      mbev_num_files_loaded++;
      mbeditviz_unload_file(ifile, assertLock);
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_apply_biasesandtimelag(struct mbev_file_struct *file, struct mbev_ping_struct *ping, double rollbias, double pitchbias,
                            double headingbias, double timelag, double *heading, double *sensordepth, double *rolldelta,
                            double *pitchdelta) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       file:        %p\n", file);
    fprintf(stderr, "dbg2       ping:        %p\n", ping);
    fprintf(stderr, "dbg2       rollbias:    %f\n", rollbias);
    fprintf(stderr, "dbg2       pitchbias:   %f\n", pitchbias);
    fprintf(stderr, "dbg2       headingbias: %f\n", headingbias);
    fprintf(stderr, "dbg2       timelag:     %f\n", timelag);
  }

  double time_d;
  int iheading = 0;
  int isensordepth = 0;
  int iattitude = 0;
  double rollasync, pitchasync, headingasync;

  /* apply timelag to get new values of lon, lat, heading, rollbias, pitchbias */
  if (file != NULL && ping != NULL) {
    /* get adjusted time for interpolation in asyncronous time series */
    time_d = ping->time_d + timelag;

    /* if asyncronous sensordepth available, interpolate new value */
    // int intstat;
    if (timelag != 0.0 && file->n_async_sensordepth > 0) {
      /* intstat = */ mb_linear_interp(mbev_verbose, file->async_sensordepth_time_d - 1, file->async_sensordepth_sensordepth - 1,
                                 file->n_async_sensordepth, time_d, sensordepth, &isensordepth, &mbev_error);
    }
    else {
      *sensordepth = ping->sensordepth;
    }

    /* if asyncronous heading available, interpolate new value */
    if (timelag != 0.0 && file->n_async_heading > 0) {
      /* intstat = */ mb_linear_interp_heading(mbev_verbose, file->async_heading_time_d - 1, file->async_heading_heading - 1,
                                         file->n_async_heading, time_d, &headingasync, &iheading, &mbev_error);
    }
    else {
      headingasync = ping->heading;
    }

    /* if asynchronous roll and pitch available, interpolate new values */
    if (timelag != 0.0 && file->n_async_attitude > 0) {
      /* intstat = */ mb_linear_interp(mbev_verbose, file->async_attitude_time_d - 1, file->async_attitude_roll - 1,
                                 file->n_async_attitude, time_d, &rollasync, &iattitude, &mbev_error);
      /* intstat = */ mb_linear_interp(mbev_verbose, file->async_attitude_time_d - 1, file->async_attitude_pitch - 1,
                                 file->n_async_attitude, time_d, &pitchasync, &iattitude, &mbev_error);
    }
    else {
      rollasync = ping->roll;
      pitchasync = ping->pitch;
    }

    /* Calculate attitude delta altogether */
    mb_platform_math_attitude_offset_corrected_by_nav(
        mbev_verbose, ping->roll, ping->pitch, 0.0, // In: Old Pitch and Roll applied
        rollbias, pitchbias, headingbias,           // In: New Bias to apply
        rollasync, pitchasync, headingasync,        // In: New nav attitude to apply
        rolldelta, pitchdelta, heading,             // Out: Calculated rolldelta, pitchdelta and heading
        &mbev_error);

    /*
    fprintf(stderr,"sensordepth: %f %f   %f %d\n", *sensordepth, ping->sensordepth,*sensordepth-ping->sensordepth, isensordepth);
    fprintf(stderr,"heading:    %f %f   %f  %f %d\n", *heading, headingasync, ping->heading, *heading-ping->heading,
    iheading); fprintf(stderr,"rolldelta:  %f %f   roll:%f %f   %d\n", *rolldelta, rollbias, rollasync, ping->roll,
    iattitude); fprintf(stderr,"pitchdelta: %f %f   pitch:%f %f   %d\n", *pitchdelta, pitchbias, pitchasync, ping->pitch,
    iattitude);*/
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2       heading:    %f\n", *heading);
    fprintf(stderr, "dbg2       sensordepth: %f\n", *sensordepth);
    fprintf(stderr, "dbg2       rolldelta:  %f\n", *rolldelta);
    fprintf(stderr, "dbg2       pitchdelta: %f\n", *pitchdelta);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/

int mbeditviz_snell_correction(double snell, double roll, double *beam_xtrack,
                 double *beam_ltrack, double *beam_z) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       snell:       %f\n", snell);
    fprintf(stderr, "dbg2       roll:        %f\n", roll);
    fprintf(stderr, "dbg2       beam_xtrack: %f\n", *beam_xtrack);
    fprintf(stderr, "dbg2       beam_ltrack: %f\n", *beam_ltrack);
    fprintf(stderr, "dbg2       beam_z:      %f\n", *beam_z);
  }

  double range, alphar, betar;

  /* if beamforming sound speed correction to be applied */
  if (snell != 1.0) {
    /* check for bad input values */
    if (isnan(snell) || isinf(snell)
      || isnan(roll) || isinf(roll)
      || isnan(*beam_xtrack) || isinf(*beam_xtrack)
      || isnan(*beam_ltrack) || isinf(*beam_ltrack)
      || isnan(*beam_z) || isinf(*beam_z)) {
    fprintf(stderr,"\nNaN or Inf input in mbeditviz_snell_correction: snell:%f roll:%f BEAM: %f %f %f\n",
        snell, roll, *beam_xtrack, *beam_ltrack, *beam_z);
    }
    /* get range and angles in
        roll-pitch frame */
    range = sqrt((*beam_xtrack) * (*beam_xtrack) + (*beam_ltrack) * (*beam_ltrack) + (*beam_z) * (*beam_z));
    if (isnan(range) || isinf(range)
      || isnan(*beam_xtrack) || isinf(*beam_xtrack)
      || isnan(*beam_ltrack) || isinf(*beam_ltrack)
      || isnan(*beam_z) || isinf(*beam_z)) {
      fprintf(stderr,"NaN range in mbeditviz_snell_correction: range:%f BEAM: %f %f %f\n",
          range, *beam_xtrack, *beam_ltrack, *beam_z);
    }
    if (fabs(range) < 0.001) {
      alphar = 0.0;
      betar = 0.5 * M_PI;
    }
    else {
      alphar = asin(MAX(-1.0, MIN(1.0, ((*beam_ltrack) / range))));
      betar = acos(MAX(-1.0, MIN(1.0, ((*beam_xtrack) / range / cos(alphar)))));
    }
    if ((*beam_z) < 0.0)
      betar = 2.0 * M_PI - betar;
//fprintf(stderr,"mbeditviz_mb3dsoundings_bias: ifile:%d iping:%d ibeam:%d  XYZR: %f %f %f %f   alphar:%f betar:%f ",
//ifile,iping,ibeam,(*beam_xtrack),beam_ltrack,beam_z,range,alphar,betar);

    /* subtract off the roll + roll correction */
    betar -= DTR * roll;

    /* apply the beamforming sound speed correction using Snell's law */
//fprintf(stderr,"| ping->roll:%f rolldelta:%f betar:%f |",
//ping->roll,rolldelta,betar);
    betar = asin(MAX(-1.0, MIN(1.0, snell * sin(betar - 0.5 * M_PI)))) + 0.5 * M_PI;

    /* add back in the roll + roll correction */
    betar += DTR * roll;

    /* recalculate bathymetry  using new angles */
    *beam_ltrack = range * sin(alphar);
    *beam_xtrack = range * cos(alphar) * cos(betar);
    *beam_z = range * cos(alphar) * sin(betar);
//range = sqrt(beam_xtrack * beam_xtrack + beam_ltrack * beam_ltrack + beam_z * beam_z);
//fprintf(stderr," mbev_snell:%f  betar:%f XYZR: %f %f %f %f \n",mbev_snell,betar,beam_xtrack,beam_ltrack,beam_z,range);
    if (isnan(*beam_xtrack) || isinf(*beam_xtrack)
      || isnan(*beam_ltrack) || isinf(*beam_ltrack)
      || isnan(*beam_z) || isinf(*beam_z)) {
    fprintf(stderr,"NaN result in mbeditviz_snell_correction: range:%f alphar:%f %f betar:%f %f   BEAM: %f %f %f\n",
        range, alphar, RTD*alphar, betar, RTD*betar, *beam_xtrack, *beam_ltrack, *beam_z);
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:          %d\n", mbev_error);
    fprintf(stderr, "dbg2       beam_xtrack:    %f\n", *beam_xtrack);
    fprintf(stderr, "dbg2       beam_ltrack:    %f\n", *beam_ltrack);
    fprintf(stderr, "dbg2       labeam_zt:      %f\n", *beam_z);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:    %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/

int mbeditviz_beam_position(double navlon, double navlat, double mtodeglon, double mtodeglat, double rawbath, double acrosstrack,
                            double alongtrack, double sensordepth, double rolldelta, double pitchdelta, double heading,
                            double *bathcorr, double *lon, double *lat) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       navlon:      %f\n", navlon);
    fprintf(stderr, "dbg2       navlat:      %f\n", navlat);
    fprintf(stderr, "dbg2       mtodeglon:   %f\n", mtodeglon);
    fprintf(stderr, "dbg2       mtodeglat:   %f\n", mtodeglat);
    fprintf(stderr, "dbg2       rawbath:     %f\n", rawbath);
    fprintf(stderr, "dbg2       acrosstrack: %f\n", acrosstrack);
    fprintf(stderr, "dbg2       alongtrack:  %f\n", alongtrack);
    fprintf(stderr, "dbg2       sensordepth:  %f\n", sensordepth);
    fprintf(stderr, "dbg2       rolldelta:   %f\n", rolldelta);
    fprintf(stderr, "dbg2       pitchdelta:  %f\n", pitchdelta);
    fprintf(stderr, "dbg2       heading:     %f\n", heading);
  }

  /* initial sounding rawbath is relative to sensor (sensor depth subtracted)
   * rotate sounding by
       rolldelta:  Roll relative to previous correction and bias included
       pitchdelta: Pitch relative to previous correction and bias included
       heading:    Heading absolute (bias included) */
  double newbath;
  double neweasting;
  double newnorthing;
  mb_platform_math_attitude_rotate_beam(mbev_verbose, acrosstrack, alongtrack, rawbath, rolldelta, pitchdelta, heading,
                                        &neweasting, &newnorthing, &newbath, &mbev_error);

  /* add sensordepth to get full corrected bathymetry */
  *bathcorr = newbath + sensordepth;

  /* locate lon lat position */
  *lon = navlon + mtodeglon * neweasting;
  *lat = navlat + mtodeglat * newnorthing;

  if (isnan(*bathcorr) || isinf(*bathcorr)) {
    fprintf(stderr, "\nFunction mbeditviz_beam_position(): Calculated NaN bathcorr\n");
    fprintf(stderr, "     navlon:      %f\n", navlon);
    fprintf(stderr, "     navlat:      %f\n", navlat);
    fprintf(stderr, "     mtodeglon:   %f\n", mtodeglon);
    fprintf(stderr, "     mtodeglat:   %f\n", mtodeglat);
    fprintf(stderr, "     bath:        %f\n", rawbath);
    fprintf(stderr, "     acrosstrack: %f\n", acrosstrack);
    fprintf(stderr, "     alongtrack:  %f\n", alongtrack);
    fprintf(stderr, "     sensordepth:  %f\n", sensordepth);
    fprintf(stderr, "     rolldelta:   %f\n", rolldelta);
    fprintf(stderr, "     pitchdelta:  %f\n", pitchdelta);
    fprintf(stderr, "     heading:     %f\n", heading);
    fprintf(stderr, "     newbath:     %f\n", newbath);
    fprintf(stderr, "     bathcorr:    %f\n", *bathcorr);
    fprintf(stderr, "     lon:         %f\n", *lon);
    fprintf(stderr, "     lat:         %f\n", *lat);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2       bathcorr:    %f\n", *bathcorr);
    fprintf(stderr, "dbg2       lon:         %f\n", *lon);
    fprintf(stderr, "dbg2       lat:         %f\n", *lat);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_unload_file(int ifile, bool assertUnlock) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       ifile:       %d\n", ifile);
  }

  /* unload the file */
  if (ifile >= 0 && ifile < mbev_num_files && mbev_files[ifile].load_status) {

    struct mbev_ping_struct *ping;
    int lock_error = MB_ERROR_NO_ERROR;

    /* release memory */
    struct mbev_file_struct *file = &(mbev_files[ifile]);
    if (file->pings != NULL) {
      for (int iping = 0; iping < file->num_pings; iping++) {
        ping = &(file->pings[iping]);
        if (ping->beamflag != NULL) {
          free(ping->beamflag);
          ping->beamflag = NULL;
        }
        if (ping->beamflagorg != NULL) {
          free(ping->beamflagorg);
          ping->beamflagorg = NULL;
        }
        if (ping->beamcolor != NULL) {
          free(ping->beamcolor);
          ping->beamcolor = NULL;
        }
        if (ping->bath != NULL) {
          free(ping->bath);
          ping->bath = NULL;
        }
        if (ping->amp != NULL) {
          free(ping->amp);
          ping->amp = NULL;
        }
        if (ping->bathacrosstrack != NULL) {
          free(ping->bathacrosstrack);
          ping->bathacrosstrack = NULL;
        }
        if (ping->bathalongtrack != NULL) {
          free(ping->bathalongtrack);
          ping->bathalongtrack = NULL;
        }
        if (ping->bathcorr != NULL) {
          free(ping->bathcorr);
          ping->bathcorr = NULL;
        }
        if (ping->bathlon != NULL) {
          free(ping->bathlon);
          ping->bathlon = NULL;
        }
        if (ping->bathlat != NULL) {
          free(ping->bathlat);
          ping->bathlat = NULL;
        }
        if (ping->bathx != NULL) {
          free(ping->bathx);
          ping->bathx = NULL;
        }
        if (ping->bathy != NULL) {
          free(ping->bathy);
          ping->bathy = NULL;
        }
      }
      free(file->pings);
      file->pings = NULL;

      file->n_async_heading = 0;
      file->n_async_heading_alloc = 0;
      if (file->async_heading_time_d != NULL) {
        free(file->async_heading_time_d);
        file->async_heading_time_d = NULL;
      }
      if (file->async_heading_heading != NULL) {
        free(file->async_heading_heading);
        file->async_heading_heading = NULL;
      }
      file->n_async_sensordepth = 0;
      file->n_async_sensordepth_alloc = 0;
      if (file->async_sensordepth_time_d != NULL) {
        free(file->async_sensordepth_time_d);
        file->async_sensordepth_time_d = NULL;
      }
      if (file->async_sensordepth_sensordepth != NULL) {
        free(file->async_sensordepth_sensordepth);
        file->async_sensordepth_sensordepth = NULL;
      }
      file->n_async_attitude = 0;
      file->n_async_attitude_alloc = 0;
      if (file->async_attitude_time_d != NULL) {
        free(file->async_attitude_time_d);
        file->async_attitude_time_d = NULL;
      }
      if (file->async_attitude_roll != NULL) {
        free(file->async_attitude_roll);
        file->async_attitude_roll = NULL;
      }
      if (file->async_attitude_pitch != NULL) {
        free(file->async_attitude_pitch);
        file->async_attitude_pitch = NULL;
      }
      file->n_sync_attitude = 0;
      file->n_sync_attitude_alloc = 0;
      if (file->sync_attitude_time_d != NULL) {
        free(file->sync_attitude_time_d);
        file->sync_attitude_time_d = NULL;
      }
      if (file->sync_attitude_roll != NULL) {
        free(file->sync_attitude_roll);
        file->sync_attitude_roll = NULL;
      }
      if (file->sync_attitude_pitch != NULL) {
        free(file->sync_attitude_pitch);
        file->sync_attitude_pitch = NULL;
      }
    }

    /* reset load status */
    file->load_status = false;
    mbev_num_files_loaded--;

    /* unlock the file */
    if (assertUnlock && mbdef_uselockfiles) {
      // const int lock_status =
      mb_pr_unlockswathfile(mbev_verbose, file->path, MBP_LOCK_EDITBATHY, program_name, &lock_error);
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_delete_file(int ifile) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       ifile:       %d\n", ifile);
  }

  /* unload the file if needed */
  if (ifile >= 0 && ifile < mbev_num_files && mbev_files[ifile].load_status) {
    bool assertUnlock = true;
    mbeditviz_unload_file(ifile, assertUnlock);
  }

  /* delete the file */
  if (ifile >= 0 && ifile < mbev_num_files) {
    for (int i = ifile; i < mbev_num_files - 1; i++) {
      mbev_files[i] = mbev_files[i + 1];
    }
    mbev_num_files--;

    /* zero the now-vacated trailing slot so it holds no leftover pointers -
        after the shift above it is a byte-for-byte duplicate of what is now
        the last live file, and if left uncleared a later mbeditviz_import_file()
        call reusing this slot could alias its pointers/counts with that file */
    memset(&mbev_files[mbev_num_files], 0, sizeof(struct mbev_file_struct));
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_get_grid_bounds() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  double depth_max;
  double altitude_min;
  double altitude_max;
  double reference_lon;
  double reference_lat;

  /* find lon lat bounds of loaded files */
  if (mbev_num_files_loaded > 0) {
    bool first = true;
    // double depth_min;
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        struct mb_info_struct *info;
        if (file->processed_info_loaded)
          info = &(file->processed_info);
        else
          info = &(file->raw_info);
        if (first) {
          mbev_grid_bounds[0] = info->lon_min;
          mbev_grid_bounds[1] = info->lon_max;
          mbev_grid_bounds[2] = info->lat_min;
          mbev_grid_bounds[3] = info->lat_max;
          // depth_min = info->depth_min;
          depth_max = info->depth_max;
          altitude_min = info->altitude_min;
          altitude_max = info->altitude_max;
          first = false;
          /*fprintf(stderr,"Processed:%d Name:%s Bounds: %f %f %f %F   File Bounds: %f %f %f %f\n",
          file->processed_info_loaded,file->name,
          mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
          info->lon_min,info->lon_max,info->lat_min,info->lat_max);*/
        }
        else {
          mbev_grid_bounds[0] = MIN(mbev_grid_bounds[0], info->lon_min);
          mbev_grid_bounds[1] = MAX(mbev_grid_bounds[1], info->lon_max);
          mbev_grid_bounds[2] = MIN(mbev_grid_bounds[2], info->lat_min);
          mbev_grid_bounds[3] = MAX(mbev_grid_bounds[3], info->lat_max);
          // depth_min = MIN(depth_min, info->depth_min);
          depth_max = MIN(depth_max, info->depth_max);
          altitude_min = MIN(altitude_min, info->altitude_min);
          altitude_max = MIN(altitude_max, info->altitude_max);
          /*fprintf(stderr,"Processed:%d Name:%s Bounds: %f %f %f %F   File Bounds: %f %f %f %f\n",
          file->processed_info_loaded,file->name,
          mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
          info->lon_min,info->lon_max,info->lat_min,info->lat_max);*/
        }
      }
    }
  }
  if (mbev_num_files_loaded <= 0 || mbev_grid_bounds[1] <= mbev_grid_bounds[0] || mbev_grid_bounds[3] <= mbev_grid_bounds[2]) {
    mbev_status = MB_FAILURE;
    mbev_error = MB_ERROR_BAD_PARAMETER;
  }
  else {
    mbev_status = MB_SUCCESS;
    mbev_error = MB_ERROR_NO_ERROR;
  }


  void *pjptr;

  /* get projection */
  if (mbev_status == MB_SUCCESS) {
    /* get projection */
    reference_lon = 0.5 * (mbev_grid_bounds[0] + mbev_grid_bounds[1]);
    reference_lat = 0.5 * (mbev_grid_bounds[2] + mbev_grid_bounds[3]);
    if (reference_lon < 180.0)
      reference_lon += 360.0;
    if (reference_lon >= 180.0)
      reference_lon -= 360.0;
    const int utm_zone = (int)(((reference_lon + 183.0) / 6.0) + 0.5);
    mb_path projection_id;
    if (reference_lat >= 0.0)
      snprintf(projection_id, sizeof(projection_id), "UTM%2.2dN", utm_zone);
    else
      snprintf(projection_id, sizeof(projection_id), "UTM%2.2dS", utm_zone);
    const int proj_status = mb_proj_init(mbev_verbose, projection_id, &(pjptr), &mbev_error);
    if (proj_status != MB_SUCCESS) {
      mbev_status = MB_FAILURE;
      mbev_error = MB_ERROR_BAD_PARAMETER;
    }
  }

  /* get grid cell size and dimensions */
  if (mbev_status == MB_SUCCESS) {
    /* get projected bounds */

    /* first point */
    double xx;
    double yy;
    mb_proj_forward(mbev_verbose, pjptr, mbev_grid_bounds[0], mbev_grid_bounds[2], &xx, &yy, &mbev_error);
    mbev_grid_boundsutm[0] = xx;
    mbev_grid_boundsutm[1] = xx;
    mbev_grid_boundsutm[2] = yy;
    mbev_grid_boundsutm[3] = yy;
    // fprintf(stderr,"Grid bounds: %f %f %f %f    %f %f %f %f\n",
    // mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
    // mbev_grid_boundsutm[0],mbev_grid_boundsutm[1],mbev_grid_boundsutm[2],mbev_grid_boundsutm[3]);

    /* second point */
    mb_proj_forward(mbev_verbose, pjptr, mbev_grid_bounds[1], mbev_grid_bounds[2], &xx, &yy, &mbev_error);
    mbev_grid_boundsutm[0] = MIN(mbev_grid_boundsutm[0], xx);
    mbev_grid_boundsutm[1] = MAX(mbev_grid_boundsutm[1], xx);
    mbev_grid_boundsutm[2] = MIN(mbev_grid_boundsutm[2], yy);
    mbev_grid_boundsutm[3] = MAX(mbev_grid_boundsutm[3], yy);
    // fprintf(stderr,"Grid bounds: %f %f %f %f    %f %f %f %f\n",
    // mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
    // mbev_grid_boundsutm[0],mbev_grid_boundsutm[1],mbev_grid_boundsutm[2],mbev_grid_boundsutm[3]);

    /* third point */
    mb_proj_forward(mbev_verbose, pjptr, mbev_grid_bounds[0], mbev_grid_bounds[3], &xx, &yy, &mbev_error);
    mbev_grid_boundsutm[0] = MIN(mbev_grid_boundsutm[0], xx);
    mbev_grid_boundsutm[1] = MAX(mbev_grid_boundsutm[1], xx);
    mbev_grid_boundsutm[2] = MIN(mbev_grid_boundsutm[2], yy);
    mbev_grid_boundsutm[3] = MAX(mbev_grid_boundsutm[3], yy);
    // fprintf(stderr,"Grid bounds: %f %f %f %f    %f %f %f %f\n",
    // mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
    // mbev_grid_boundsutm[0],mbev_grid_boundsutm[1],mbev_grid_boundsutm[2],mbev_grid_boundsutm[3]);

    /* fourth point */
    mb_proj_forward(mbev_verbose, pjptr, mbev_grid_bounds[1], mbev_grid_bounds[3], &xx, &yy, &mbev_error);
    mbev_grid_boundsutm[0] = MIN(mbev_grid_boundsutm[0], xx);
    mbev_grid_boundsutm[1] = MAX(mbev_grid_boundsutm[1], xx);
    mbev_grid_boundsutm[2] = MIN(mbev_grid_boundsutm[2], yy);
    mbev_grid_boundsutm[3] = MAX(mbev_grid_boundsutm[3], yy);
    // fprintf(stderr,"Grid bounds: %f %f %f %f    %f %f %f %f\n",
    // mbev_grid_bounds[0],mbev_grid_bounds[1],mbev_grid_bounds[2],mbev_grid_bounds[3],
    // mbev_grid_boundsutm[0],mbev_grid_boundsutm[1],mbev_grid_boundsutm[2],mbev_grid_boundsutm[3]);

    /* get grid spacing */
    // fprintf(stderr,"altitude: %f %f\n", altitude_min, altitude_max);
    if (altitude_max > 0.0)
      mbev_grid_cellsize = 0.02 * altitude_max;
    else if (depth_max > 0.0)
      mbev_grid_cellsize = 0.02 * depth_max;
    else
      mbev_grid_cellsize = (mbev_grid_boundsutm[1] - mbev_grid_boundsutm[0]) / 250;

    /* get grid dimensions */
    mbev_grid_n_columns = (mbev_grid_boundsutm[1] - mbev_grid_boundsutm[0]) / mbev_grid_cellsize + 1;
    mbev_grid_n_rows = (mbev_grid_boundsutm[3] - mbev_grid_boundsutm[2]) / mbev_grid_cellsize + 1;
    mbev_grid_boundsutm[1] = mbev_grid_boundsutm[0] + (mbev_grid_n_columns - 1) * mbev_grid_cellsize;
    mbev_grid_boundsutm[3] = mbev_grid_boundsutm[2] + (mbev_grid_n_rows - 1) * mbev_grid_cellsize;
    fprintf(stderr, "\nGrid bounds (longitude latitude): %.7f %.7f %.7f %.7f\n", mbev_grid_bounds[0], mbev_grid_bounds[1],
            mbev_grid_bounds[2], mbev_grid_bounds[3]);
    fprintf(stderr, "Grid bounds (eastings northings): %.3f %.3f %.3f %.3f\n", mbev_grid_boundsutm[0], mbev_grid_boundsutm[1],
            mbev_grid_boundsutm[2], mbev_grid_boundsutm[3]);
    fprintf(stderr, "Altitude range: %.3f %.3f\n", altitude_min, altitude_max);
    fprintf(stderr, "Cell size:%.3f\nGrid Dimensions: %d %d\n\n", mbev_grid_cellsize, mbev_grid_n_columns, mbev_grid_n_rows);

    /* release projection */
    mb_proj_free(mbev_verbose, &(pjptr), &mbev_error);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}

/*--------------------------------------------------------------------*/
/* releases the arrays of the grid */
static void mbeditviz_free_grid(void) {
  free(mbev_grid.sum);
  free(mbev_grid.wgt);
  free(mbev_grid.sumsq);
  free(mbev_grid.val);
  free(mbev_grid.sgm);
  mbev_grid.sum = NULL;
  mbev_grid.wgt = NULL;
  mbev_grid.sumsq = NULL;
  mbev_grid.val = NULL;
  mbev_grid.sgm = NULL;
}

/* allocates the arrays of the grid, all of them or, if there is not enough memory, none */
static bool mbeditviz_allocate_grid(void) {
  const size_t ncells = (size_t)mbev_grid.n_columns * (size_t)mbev_grid.n_rows;
  mbev_grid.sum = (double *)calloc(ncells, sizeof(double));
  mbev_grid.wgt = (double *)calloc(ncells, sizeof(double));
  mbev_grid.sumsq = (double *)calloc(ncells, sizeof(double));
  mbev_grid.val = (float *)calloc(ncells, sizeof(float));
  mbev_grid.sgm = (float *)calloc(ncells, sizeof(float));
  if (mbev_grid.sum != NULL && mbev_grid.wgt != NULL && mbev_grid.sumsq != NULL && mbev_grid.val != NULL &&
      mbev_grid.sgm != NULL)
    return true;
  mbeditviz_free_grid();
  return false;
}

/*--------------------------------------------------------------------*/
int mbeditviz_setup_grid() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  /* find lon lat bounds of loaded files */
  if (mbev_num_files_loaded > 0) {
    /* get grid bounds */
    mbev_grid.bounds[0] = mbev_grid_bounds[0];
    mbev_grid.bounds[1] = mbev_grid_bounds[1];
    mbev_grid.bounds[2] = mbev_grid_bounds[2];
    mbev_grid.bounds[3] = mbev_grid_bounds[3];

    /* get grid spacing */
    mbev_grid.dx = mbev_grid_cellsize;
    mbev_grid.dy = mbev_grid_cellsize;
  }
  if (mbev_num_files_loaded <= 0 || mbev_grid.bounds[1] <= mbev_grid.bounds[0] || mbev_grid.bounds[3] <= mbev_grid.bounds[2]) {
    mbev_status = MB_FAILURE;
    mbev_error = MB_ERROR_BAD_PARAMETER;
  }
  else {
    mbev_status = MB_SUCCESS;
    mbev_error = MB_ERROR_NO_ERROR;
  }

  /* get projection */
  if (mbev_status == MB_SUCCESS) {
    /* get projection */
    double reference_lon = 0.5 * (mbev_grid.bounds[0] + mbev_grid.bounds[1]);
    const double reference_lat = 0.5 * (mbev_grid.bounds[2] + mbev_grid.bounds[3]);
    if (reference_lon < 180.0)
      reference_lon += 360.0;
    if (reference_lon >= 180.0)
      reference_lon -= 360.0;
    int utm_zone = (int)(((reference_lon + 183.0) / 6.0) + 0.5);
    if (reference_lat >= 0.0)
      snprintf(mbev_grid.projection_id, sizeof(mb_path), "UTM%2.2dN", utm_zone);
    else
      snprintf(mbev_grid.projection_id, sizeof(mb_path), "UTM%2.2dS", utm_zone);
    const int proj_status = mb_proj_init(mbev_verbose, mbev_grid.projection_id, &(mbev_grid.pjptr), &mbev_error);
    if (proj_status != MB_SUCCESS) {
      mbev_status = MB_FAILURE;
      mbev_error = MB_ERROR_BAD_PARAMETER;
    }
  }

  /* get grid cell size and dimensions */
  if (mbev_status == MB_SUCCESS) {
    /* get projected bounds */

    /* first point */
    double xx;
    double yy;
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[0], mbev_grid.bounds[2], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = xx;
    mbev_grid.boundsutm[1] = xx;
    mbev_grid.boundsutm[2] = yy;
    mbev_grid.boundsutm[3] = yy;

    /* second point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[1], mbev_grid.bounds[2], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* third point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[0], mbev_grid.bounds[3], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* fourth point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[1], mbev_grid.bounds[3], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* get grid dimensions */
    mbev_grid.n_columns = (mbev_grid.boundsutm[1] - mbev_grid.boundsutm[0]) / mbev_grid.dx + 1;
    mbev_grid.n_rows = (mbev_grid.boundsutm[3] - mbev_grid.boundsutm[2]) / mbev_grid.dy + 1;
    mbev_grid.boundsutm[1] = mbev_grid.boundsutm[0] + (mbev_grid.n_columns - 1) * mbev_grid.dx;
    mbev_grid.boundsutm[3] = mbev_grid.boundsutm[2] + (mbev_grid.n_rows - 1) * mbev_grid.dy;
    /*fprintf(stderr,"Grid bounds: %f %f %f %f    %f %f %f %f\n",
    mbev_grid.bounds[0],mbev_grid.bounds[1],mbev_grid.bounds[2],mbev_grid.bounds[3],
    mbev_grid.boundsutm[0],mbev_grid.boundsutm[1],mbev_grid.boundsutm[2],mbev_grid.boundsutm[3]);
    fprintf(stderr,"cell size:%f %f dimensions: %d %d\n",
    mbev_grid.dx,mbev_grid.dy,mbev_grid.n_columns,mbev_grid.n_rows);*/
  }

  /* allocate memory for grid */
  if (mbev_status == MB_SUCCESS) {
    /* Guard against bogus bounds (e.g. from a nav outlier in one of the
       loaded files) or a too-small cell size producing a grid whose
       column*row cell count overflows a 32-bit int. Left unchecked, that
       overflow previously wrapped to a small positive number, so the
       mallocs below "succeeded" with an undersized buffer while the
       (correct, huge) n_columns/n_rows were still used to index into it,
       causing out-of-bounds writes and a crash instead of a clean failure. */
    const size_t ncells = (size_t)mbev_grid.n_columns * (size_t)mbev_grid.n_rows;
    if (mbev_grid.n_columns <= 0 || mbev_grid.n_rows <= 0 || ncells > MBEV_GRID_MAX_CELLS) {
      fprintf(stderr, "\nMBeditviz: Requested grid is too large (%d columns x %d rows = %zu cells, max %d).\n"
                      "This is usually caused by a bad navigation fix in the loaded data producing\n"
                      "unreasonable grid bounds, or by too small a grid cell size. Aborting the grid.\n",
              mbev_grid.n_columns, mbev_grid.n_rows, ncells, MBEV_GRID_MAX_CELLS);
      mbev_error = MB_ERROR_MEMORY_FAIL;
      mbev_status = MB_FAILURE;
    }
    else if (!mbeditviz_allocate_grid()) {
      mbev_error = MB_ERROR_MEMORY_FAIL;
      mbev_status = MB_FAILURE;
    }

    /* without a grid the projection is not needed either */
    if (mbev_status != MB_SUCCESS) {
      int error = MB_ERROR_NO_ERROR;
      mb_proj_free(mbev_verbose, &(mbev_grid.pjptr), &error);
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}

/*--------------------------------------------------------------------*/
/* The pings of a file shared out over threads: parts of 8 pings, and 10000
   positions (about 1 ms of work) are worth a thread. */
#define MBEV_PROJECT_PINGS 8
#define MBEV_PROJECT_POSITIONS 10000
struct mbev_project_struct {
  const struct mbev_file_struct *file;
  /* the grid's projection, with several threads a copy of it for each */
  void *pjptrs[MBV_UI_THREADS_MAX];
};

/* projects the pings of one part into the grid coordinates */
static void mbeditviz_project_pings(void *context, int part, int thread) {
  const struct mbev_project_struct *project = (const struct mbev_project_struct *)context;
  void *pjptr = project->pjptrs[thread];
  int error = MB_ERROR_NO_ERROR;

  const int iping_end = MIN((part + 1) * MBEV_PROJECT_PINGS, project->file->num_pings);
  for (int iping = part * MBEV_PROJECT_PINGS; iping < iping_end; iping++) {
    struct mbev_ping_struct *ping = &(project->file->pings[iping]);
    mb_proj_forward(mbev_verbose, pjptr, ping->navlon, ping->navlat, &ping->navlonx, &ping->navlaty, &error);
    for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
      if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam])) {
        mb_proj_forward(mbev_verbose, pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam], &ping->bathx[ibeam],
                        &ping->bathy[ibeam], &error);
      }
    }
  }
}

/*--------------------------------------------------------------------*/
int mbeditviz_project_soundings() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  /* project all soundings into the grid coordinates */
  if (mbev_status == MB_SUCCESS) {
    /* where the user interface uses several threads each gets a copy of the
       projection, made once for all files; a projection that cannot be copied
       is left to one thread */
    struct mbev_project_struct project;
    void *contexts[MBV_UI_THREADS_MAX];
    int error = MB_ERROR_NO_ERROR;
    const int num_copies = mbev_verbose < 2 ? mbv_ui_threads(SIZE_MAX, 1) : 1;
    const bool copied = num_copies > 1 && mb_proj_copy(mbev_verbose, mbev_grid.pjptr, num_copies, contexts, project.pjptrs,
                                                       &error) == MB_SUCCESS;
    if (!copied)
      project.pjptrs[0] = mbev_grid.pjptr;

    /* loop over loaded files */
    int filecount = 0;
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        filecount++;
        snprintf(message, sizeof(message), "Projecting file %d of %d...", filecount, mbev_num_files_loaded);
        (*showMessage)(message);
        size_t num_positions = (size_t)file->num_pings;
        for (int iping = 0; iping < file->num_pings; iping++)
          num_positions += (size_t)file->pings[iping].beams_bath;
        project.file = file;
        const int threads = copied ? MIN(mbv_ui_threads(num_positions, MBEV_PROJECT_POSITIONS), num_copies) : 1;
        mbv_ui_run_parts(threads, (file->num_pings + MBEV_PROJECT_PINGS - 1) / MBEV_PROJECT_PINGS, mbeditviz_project_pings,
                         &project);
      }
    }

    if (copied)
      mb_proj_copy_free(mbev_verbose, num_copies, contexts, project.pjptrs, &error);
    mbev_error = MB_ERROR_NO_ERROR;
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}

/*--------------------------------------------------------------------*/
/* the cell of a sounding, false if it is outside the grid */
static bool mbeditviz_beam_cell(const struct mbev_ping_struct *ping, int ibeam, int *i, int *j) {
  *i = (ping->bathx[ibeam] - mbev_grid.boundsutm[0] + 0.5 * mbev_grid.dx) / mbev_grid.dx;
  *j = (ping->bathy[ibeam] - mbev_grid.boundsutm[2] + 0.5 * mbev_grid.dy) / mbev_grid.dy;
  return *i >= 0 && *i < mbev_grid.n_columns && *j >= 0 && *j < mbev_grid.n_rows;
}

/* the footprint of a beam on the seafloor */
struct mbev_footprint_struct {
  double dxn; /* direction of the beam on the map */
  double dyn;
  double hwidth;  /* half of the footprint in this direction (meters) */
  double hlength; /* half of the footprint across it (meters) */
  int dix;        /* columns and rows it reaches to each side of the cell of */
  int diy;        /* its sounding, and one more */
};

/* works out the footprint of a beam, false if its sounding is gridded without:
   footprint gridding is for multibeam sonars, and not for flat beams, whose
   footprints would be endless */
static bool mbeditviz_beam_footprint(const struct mbev_file_struct *file, const struct mbev_ping_struct *ping, int ibeam,
                                     struct mbev_footprint_struct *foot) {
  if (file->topo_type != MB_TOPOGRAPHY_TYPE_MULTIBEAM || mbev_grid.algorithm != MBEV_GRID_ALGORITHM_FOOTPRINT)
    return false;
  const double foot_dx = ping->bathx[ibeam] - ping->navlonx;
  const double foot_dy = ping->bathy[ibeam] - ping->navlaty;
  const double foot_lateral = sqrt(foot_dx * foot_dx + foot_dy * foot_dy);
  const double beam_altitude = ping->bathcorr[ibeam] - ping->sensordepth;
  const double foot_theta = RTD * atan2(foot_lateral, beam_altitude);
  /* half of the beam widths, 1 degree if they are unknown or cannot be right */
  double foot_dtheta = 1.0, foot_dphi = 1.0;
  if (file->beamwidth_xtrack > 0.0 && file->beamwidth_xtrack <= MBEV_FOOT_BEAMWIDTH_MAX)
    foot_dtheta = 0.5 * file->beamwidth_xtrack;
  if (file->beamwidth_ltrack > 0.0 && file->beamwidth_ltrack <= MBEV_FOOT_BEAMWIDTH_MAX)
    foot_dphi = 0.5 * file->beamwidth_ltrack;
  if (!(foot_theta + foot_dtheta < MBEV_FOOT_THETA_MAX))
    return false;

  foot->dxn = foot_lateral > 0.0 ? foot_dx / foot_lateral : 1.0;
  foot->dyn = foot_lateral > 0.0 ? foot_dy / foot_lateral : 0.0;
  const double foot_range = sqrt(foot_lateral * foot_lateral + beam_altitude * beam_altitude);
  foot->hwidth = beam_altitude * tan(DTR * (foot_theta + foot_dtheta)) - foot_lateral;
  foot->hlength = foot_range * tan(DTR * foot_dphi);
  foot->dix = hypot(foot->hwidth * foot->dxn, foot->hlength * foot->dyn) / mbev_grid.dx + 1;
  foot->diy = hypot(foot->hwidth * foot->dyn, foot->hlength * foot->dxn) / mbev_grid.dy + 1;
  return true;
}

/*--------------------------------------------------------------------*/
/* The weights of a sounding in the bins of its footprint are worked out for up
   to 32 rows of a column at once, in short loops that compilers turn into
   instructions for several values. */
#define MBEV_FOOT_ROWS 32

/* approximate error function altered from numerical recipies, for n values */
static void mbeditviz_erf(int n, const double *x, double *erf_d) {
  double t[4 * MBEV_FOOT_ROWS];
  for (int i = 0; i < n; i++) {
    const double z = fabs(x[i]);
    t[i] = 1.0 / (1.0 + 0.5 * z);
    erf_d[i] = -z * z - 1.26551223 +
               t[i] * (1.00002368 +
                    t[i] * (0.37409196 +
                         t[i] * (0.09678418 +
                              t[i] * (-0.18628806 +
                                   t[i] * (0.27886807 + t[i] * (-1.13520398 + t[i] * (1.48851587 + t[i] * (-0.82215223 + t[i] * 0.17087277))))))));
  }
  for (int i = 0; i < n; i++)
    erf_d[i] = exp(erf_d[i]);
  for (int i = 0; i < n; i++) {
    double erfc_d = t[i] * erf_d[i];
    erfc_d = x[i] >= 0.0 ? erfc_d : 2.0 - erfc_d;
    erf_d[i] = 1.0 - erfc_d;
  }
}

/* calculates the integrated weights over the bins of a column from row jj1 to jj2
   given the footprint of a sounding, and gives the number of bins that the
   sounding affects, their rows and weights; xx0 is the distance of the centers
   of the bins from the sounding center along x */
static int mbeditviz_bin_weights(const struct mbev_footprint_struct *foot, double xx0, double bathy, int jj1, int jj2,
                                 int *rows, double *weights) {
  /* The weighting function is
      w(x, y) = (1 / (PI * a * b)) * exp(-(x**2/a**2 + y**2/b**2))
      in the footprint coordinate system, where the x axis
      is along the horizontal projection of the beam and the
      y axix is perpendicular to that. The integral of the
      weighting function over an simple rectangle defined
      by corners (x1, y1), (x2, y1), (x1, y2), (x2, y2) is
          x2 y2
      W = I  I { w(x, y) } dx dy
          x1 y1

        = 1 / 4 * ( erfc(x1/a) - erfc(x2/a)) * ( erfc(y1/a) - erfc(y2/a))
      where erfc(u) is the complementary error function.
      Each bin is represented as a simple integral in geographic
      coordinates, but is rotated in the footprint coordinate system.
      I can't figure out how to evaluate this integral over a
      rotated rectangle,  and so I am crudely and incorrectly
      approximating the integrated weight value by evaluating it over
      the same sized rectangle centered at the same location.
      Maybe someday I'll figure out how to do it correctly.
      DWC 11/18/99 */

  const double foot_a = foot->hwidth;
  const double foot_b = foot->hlength;
  const double bdx = 0.5 * mbev_grid.dx;
  const double bdy = 0.5 * mbev_grid.dy;

  /* two corners of a bin from its center, as parts of the footprint; the other
     two lie opposite */
  const double cx1 = (bdx * foot->dxn + bdy * foot->dyn) / foot_a;
  const double cy1 = (-bdx * foot->dyn + bdy * foot->dxn) / foot_b;
  const double cx2 = (bdx * foot->dxn - bdy * foot->dyn) / foot_a;
  const double cy2 = (-bdx * foot->dyn - bdy * foot->dxn) / foot_b;
  const double scale_a = 1.0 / foot_a;
  const double scale_b = 1.0 / foot_b;

  /* the center of each bin in meters from the sounding center, in footprint
     coordinates, and the squared distance of its nearest corner, 1.0 at the 1/e
     distance of the footprint */
  double pcx[MBEV_FOOT_ROWS], pcy[MBEV_FOOT_ROWS], corner[MBEV_FOOT_ROWS];
  const int n = jj2 - jj1 + 1;
  for (int m = 0; m < n; m++) {
    const double yy0 = (mbev_grid.boundsutm[2] + (jj1 + m) * mbev_grid.dy - bathy);
    pcx[m] = xx0 * foot->dxn + yy0 * foot->dyn;
    pcy[m] = -xx0 * foot->dyn + yy0 * foot->dxn;
    const double x = pcx[m] * scale_a;
    const double y = pcy[m] * scale_b;
    const double r1 = (x + cx1) * (x + cx1) + (y + cy1) * (y + cy1);
    const double r2 = (x - cx1) * (x - cx1) + (y - cy1) * (y - cy1);
    const double r3 = (x + cx2) * (x + cx2) + (y + cy2) * (y + cy2);
    const double r4 = (x - cx2) * (x - cx2) + (y - cy2) * (y - cy2);
    const double r12 = MIN(r1, r2);
    const double r34 = MIN(r3, r4);
    corner[m] = MIN(r12, r34);
  }

  /* use if any corner is inside the footprint 1/e distance, or if the integrated
     weight is large, more than 0.05; it cannot be if w(0, 0) times the area of the
     bin is not, nor if the bin is more than 1.17 times the 1/e distance from the
     sounding center, so that the many other bins outside need no integral */
  const bool large = 4.0 * bdx * bdy > 0.05 * M_PI * foot_a * foot_b;
  const double xmax = bdx + 1.17 * foot_a;
  const double ymax = bdy + 1.17 * foot_b;
  int num = 0;
  bool inside[MBEV_FOOT_ROWS];
  for (int m = 0; m < n; m++) {
    const bool corner_inside = corner[m] <= 1.0;
    if (corner_inside || (large && fabs(pcx[m]) < xmax && fabs(pcy[m]) < ymax)) {
      rows[num] = jj1 + m;
      pcx[num] = pcx[m];
      pcy[num] = pcy[m];
      inside[num] = corner_inside;
      num++;
    }
  }

  /* get integrated weights */
  double ends[4 * MBEV_FOOT_ROWS], erf_d[4 * MBEV_FOOT_ROWS];
  for (int m = 0; m < num; m++) {
    ends[4 * m] = (pcx[m] + bdx) / foot_a;
    ends[4 * m + 1] = (pcx[m] - bdx) / foot_a;
    ends[4 * m + 2] = (pcy[m] + bdy) / foot_b;
    ends[4 * m + 3] = (pcy[m] - bdy) / foot_b;
  }
  mbeditviz_erf(4 * num, ends, erf_d);
  int num_used = 0;
  for (int m = 0; m < num; m++) {
    const double weight = 0.25 * (erf_d[4 * m] - erf_d[4 * m + 1]) * (erf_d[4 * m + 2] - erf_d[4 * m + 3]);
    if (inside[m] || weight > 0.05) {
      rows[num_used] = rows[m];
      weights[num_used] = MAX(weight, MBEV_FOOT_WEIGHT_MIN);
      num_used++;
    }
  }
  return num_used;
}

/*--------------------------------------------------------------------*/
/* Footprint gridding of a file shared out over threads: each part is some
   columns of the grid, into which all soundings of the file are gridded in
   their order, so that the grid is the same as from one thread. 2000 soundings
   (about 2 ms of work) are worth a thread. */
#define MBEV_GRID_PINGS 16
#define MBEV_GRID_SOUNDINGS 2000
#define MBEV_GRID_PARTS_PER_THREAD 8
struct mbev_columns_struct {
  int first; /* the columns that the soundings of a ping or file change */
  int last;
  int dix; /* the most columns to one side of the cell of a sounding */
};
struct mbev_gridding_struct {
  struct mbev_file_struct *file;
  struct mbev_columns_struct *pings; /* the columns of each ping */
  struct mbev_columns_struct columns; /* the columns of the file */
  int num_parts;
};

/* what a thread notes while it recalculates the cells that soundings change */
struct mbev_recalc_struct {
  double min; /* the range of the depths and of the standard deviations */
  double max;
  double smin;
  double smax;
  bool *changed; /* marks the cells, NULL if the map gets each at once */
};

static int mbeditviz_grid_beam_columns(struct mbev_file_struct *file, struct mbev_ping_struct *ping, int ibeam, bool beam_ok,
                                       struct mbev_recalc_struct *recalc, int column_first, int column_last);

/* adds the columns that a sounding changes to those of others */
static void mbeditviz_beam_columns(const struct mbev_file_struct *file, const struct mbev_ping_struct *ping, int ibeam,
                                   struct mbev_columns_struct *columns) {
  int i, j;
  if (mbeditviz_beam_cell(ping, ibeam, &i, &j)) {
    struct mbev_footprint_struct foot;
    const int dix = mbeditviz_beam_footprint(file, ping, ibeam, &foot) ? foot.dix : 0;
    columns->first = MIN(columns->first, MAX(i - dix, 0));
    columns->last = MAX(columns->last, MIN(i + dix, mbev_grid.n_columns - 1));
    columns->dix = MAX(columns->dix, dix);
  }
}

/* finds the columns that the soundings of the pings of one part change */
static void mbeditviz_find_columns(void *context, int part, int thread) {
  (void)thread;
  const struct mbev_gridding_struct *gridding = (const struct mbev_gridding_struct *)context;
  const int iping_end = MIN((part + 1) * MBEV_GRID_PINGS, gridding->file->num_pings);
  for (int iping = part * MBEV_GRID_PINGS; iping < iping_end; iping++) {
    const struct mbev_ping_struct *ping = &(gridding->file->pings[iping]);
    struct mbev_columns_struct columns = {mbev_grid.n_columns, -1, 0};
    for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
      if (mb_beam_ok(ping->beamflag[ibeam]))
        mbeditviz_beam_columns(gridding->file, ping, ibeam, &columns);
    }
    gridding->pings[iping] = columns;
  }
}

/* grids the soundings of the file into the columns of one part */
static void mbeditviz_grid_columns(void *context, int part, int thread) {
  (void)thread;
  const struct mbev_gridding_struct *gridding = (const struct mbev_gridding_struct *)context;
  const long long num_columns = gridding->columns.last - gridding->columns.first + 1;
  const int first = gridding->columns.first + (int)(num_columns * part / gridding->num_parts);
  const int last = gridding->columns.first + (int)(num_columns * (part + 1) / gridding->num_parts) - 1;
  for (int iping = 0; iping < gridding->file->num_pings; iping++) {
    const struct mbev_columns_struct *columns = &(gridding->pings[iping]);
    if (columns->last >= first && columns->first <= last) {
      struct mbev_ping_struct *ping = &(gridding->file->pings[iping]);
      /* a sounding is less than two columns from its cell */
      const double x_first = mbev_grid.boundsutm[0] + (first - columns->dix - 2) * mbev_grid.dx;
      const double x_last = mbev_grid.boundsutm[0] + (last + columns->dix + 2) * mbev_grid.dx;
      for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
        if (mb_beam_ok(ping->beamflag[ibeam]) && ping->bathx[ibeam] >= x_first && ping->bathx[ibeam] <= x_last)
          mbeditviz_grid_beam_columns(gridding->file, ping, ibeam, true, NULL, first, last);
      }
    }
  }
}

/* grids a file with several threads, false if it is left to one */
static bool mbeditviz_grid_file_threads(struct mbev_file_struct *file) {
  if (file->topo_type != MB_TOPOGRAPHY_TYPE_MULTIBEAM || mbev_grid.algorithm != MBEV_GRID_ALGORITHM_FOOTPRINT ||
      mbev_verbose >= 2)
    return false;
  size_t num_soundings = 0;
  for (int iping = 0; iping < file->num_pings; iping++)
    num_soundings += (size_t)file->pings[iping].beams_bath;
  const int threads = mbv_ui_threads(num_soundings, MBEV_GRID_SOUNDINGS);
  if (threads <= 1)
    return false;
  struct mbev_gridding_struct gridding = {file, NULL, {mbev_grid.n_columns, -1, 0}, 0};
  gridding.pings = (struct mbev_columns_struct *)malloc((size_t)file->num_pings * sizeof(struct mbev_columns_struct));
  if (gridding.pings == NULL)
    return false;

  mbv_ui_run_parts(threads, (file->num_pings + MBEV_GRID_PINGS - 1) / MBEV_GRID_PINGS, mbeditviz_find_columns, &gridding);
  for (int iping = 0; iping < file->num_pings; iping++) {
    gridding.columns.first = MIN(gridding.columns.first, gridding.pings[iping].first);
    gridding.columns.last = MAX(gridding.columns.last, gridding.pings[iping].last);
  }
  gridding.num_parts = MIN(threads * MBEV_GRID_PARTS_PER_THREAD, gridding.columns.last - gridding.columns.first + 1);
  if (gridding.num_parts > 0)
    mbv_ui_run_parts(threads, gridding.num_parts, mbeditviz_grid_columns, &gridding);
  free(gridding.pings);
  return true;
}

/*--------------------------------------------------------------------*/
/* works out the depth and the standard deviation of a cell from its sums and its
   weight; with shoal bias it has its depth already, that of its shoalest sounding */
static void mbeditviz_calc_cell(size_t kk) {
  const double mean = mbev_grid.sum[kk] / mbev_grid.wgt[kk];
  if (mbev_grid.algorithm != MBEV_GRID_ALGORITHM_SHOALBIAS)
    mbev_grid.val[kk] = mean;
  mbev_grid.sgm[kk] = sqrt(fabs(mbev_grid.sumsq[kk] / mbev_grid.wgt[kk] - mean * mean));
}

/*--------------------------------------------------------------------*/
int mbeditviz_make_grid() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  fprintf(stderr, "\nGenerating Grid:\n----------------\n");
  fprintf(stderr, "Grid bounds (longitude latitude): %.7f %.7f %.7f %.7f\n",
          mbev_grid_bounds[0], mbev_grid_bounds[1],
          mbev_grid_bounds[2], mbev_grid_bounds[3]);
  fprintf(stderr, "Grid bounds (eastings northings): %.3f %.3f %.3f %.3f\n",
          mbev_grid_boundsutm[0], mbev_grid_boundsutm[1],
          mbev_grid_boundsutm[2], mbev_grid_boundsutm[3]);
  fprintf(stderr, "Cell size:%.3f\nGrid Dimensions: %d %d\n",
          mbev_grid_cellsize, mbev_grid_n_columns, mbev_grid_n_rows);
  if (mbev_grid_algorithm == MBEV_GRID_ALGORITHM_SIMPLEMEAN)
    fprintf(stderr, "Algorithm: Simple Mean\n");
  else if (mbev_grid_algorithm == MBEV_GRID_ALGORITHM_FOOTPRINT)
    fprintf(stderr, "Algorithm: Footprint\n");
  else //if (mbev_grid_algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS)
    fprintf(stderr, "Algorithm: Shoal Bias\n");
  fprintf(stderr, "Interpolation: %d\n\n", mbev_grid_interpolation);

  /* if the preceding mbeditviz_setup_grid() call failed (e.g. it refused
     to allocate an unreasonably large grid), the grid arrays are NULL or
     stale - bail out here instead of using them */
  if (mbev_status != MB_SUCCESS || mbev_grid.sum == NULL || mbev_grid.wgt == NULL || mbev_grid.sumsq == NULL ||
      mbev_grid.val == NULL || mbev_grid.sgm == NULL) {
    fprintf(stderr, "\nMBeditviz: Grid arrays not available - skipping grid generation.\n");
    mbev_status = MB_FAILURE;
    return (mbev_status);
  }

  mbev_grid.algorithm = mbev_grid_algorithm;

  /* zero the grid arrays */
  const size_t sumbytes = (size_t)mbev_grid.n_columns * (size_t)mbev_grid.n_rows * sizeof(double);
  memset(mbev_grid.sum, 0, sumbytes);
  memset(mbev_grid.wgt, 0, sumbytes);
  memset(mbev_grid.sumsq, 0, sumbytes);

  /* loop over loaded files */
  int filecount = 0;
  for (int ifile = 0; ifile < mbev_num_files; ifile++) {
    struct mbev_file_struct *file = &mbev_files[ifile];
    if (file->load_status) {
      filecount++;
      snprintf(message, sizeof(message), "Gridding file %d of %d...", filecount, mbev_num_files_loaded);
      (*showMessage)(message);
      if (mbeditviz_grid_file_threads(file))
        continue;
      for (int iping = 0; iping < file->num_pings; iping++) {
        struct mbev_ping_struct *ping = &(file->pings[iping]);
        for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
          if (mb_beam_ok(ping->beamflag[ibeam])) {
            mbeditviz_grid_beam(file, ping, ibeam, true, false);
          }
        }
      }
    }
  }
  mbev_grid.nodatavalue = MBEV_NODATA;
  bool first = true;
  for (int i = 0; i < mbev_grid.n_columns; i++)
    for (int j = 0; j < mbev_grid.n_rows; j++) {
      const size_t k = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;
      if (mbev_grid.wgt[k] > 0.0) {
        mbeditviz_calc_cell(k);
        if (first) {
          mbev_grid.min = mbev_grid.val[k];
          mbev_grid.max = mbev_grid.val[k];
          mbev_grid.smin = mbev_grid.sgm[k];
          mbev_grid.smax = mbev_grid.sgm[k];
          first = false;
        }
        else {
          mbev_grid.min = MIN(mbev_grid.min, mbev_grid.val[k]);
          mbev_grid.max = MAX(mbev_grid.max, mbev_grid.val[k]);
          mbev_grid.smin = MIN(mbev_grid.smin, mbev_grid.sgm[k]);
          mbev_grid.smax = MAX(mbev_grid.smax, mbev_grid.sgm[k]);
        }
      }
      else {
        mbev_grid.val[k] = mbev_grid.nodatavalue;
        mbev_grid.sgm[k] = mbev_grid.nodatavalue;
      }
    }
  if (mbev_grid.status == MBEV_GRID_NONE)
    mbev_grid.status = MBEV_GRID_NOTVIEWED;

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}

/*--------------------------------------------------------------------*/
int mbeditviz_grid_beam(struct mbev_file_struct *file, struct mbev_ping_struct *ping, int ibeam,
                        bool beam_ok,
                        bool apply_now
                        ) {
  struct mbev_recalc_struct recalc = {mbev_grid.min, mbev_grid.max, mbev_grid.smin, mbev_grid.smax, NULL};
  mbeditviz_grid_beam_columns(file, ping, ibeam, beam_ok, apply_now ? &recalc : NULL, 0, mbev_grid.n_columns - 1);
  mbev_grid.min = recalc.min;
  mbev_grid.max = recalc.max;
  mbev_grid.smin = recalc.smin;
  mbev_grid.smax = recalc.smax;
  return (mbev_status);
}

/* recalculates a cell from its sums and its weight */
static void mbeditviz_recalc_cell(int i, int j, struct mbev_recalc_struct *recalc) {
  const size_t kk = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;
  if (mbev_grid.wgt[kk] > 0.0) {
    mbeditviz_calc_cell(kk);
    recalc->min = MIN(recalc->min, mbev_grid.val[kk]);
    recalc->max = MAX(recalc->max, mbev_grid.val[kk]);
    recalc->smin = MIN(recalc->smin, mbev_grid.sgm[kk]);
    recalc->smax = MAX(recalc->smax, mbev_grid.sgm[kk]);
  }
  else {
    mbev_grid.val[kk] = mbev_grid.nodatavalue;
    mbev_grid.sgm[kk] = mbev_grid.nodatavalue;
  }

  /* update grid in mbview display, now or with the other cells */
  if (recalc->changed == NULL)
    mbview_updateprimarygridcell(mbev_verbose, 0, i, j, mbev_grid.val[kk], &mbev_error);
  else
    recalc->changed[kk] = true;
}

/* grids a sounding into some columns of the grid only, and recalculates the cells
   it changes unless recalc is NULL */
static int mbeditviz_grid_beam_columns(struct mbev_file_struct *file, struct mbev_ping_struct *ping, int ibeam, bool beam_ok,
                                       struct mbev_recalc_struct *recalc, int column_first, int column_last) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       file:       %p\n", file);
    fprintf(stderr, "dbg2       ping:       %p\n", ping);
    fprintf(stderr, "dbg2       ibeam:      %d\n", ibeam);
    fprintf(stderr, "dbg2       beam_ok:    %d\n", beam_ok);
    fprintf(stderr, "dbg2       apply_now:  %d\n", recalc != NULL);
    fprintf(stderr, "dbg2       columns:    %d %d\n", column_first, column_last);
  }

  /* find location of beam center, proceed if beam in grid */
  int i, j;
  if (mbeditviz_beam_cell(ping, ibeam, &i, &j)) {
    struct mbev_footprint_struct foot;
    const bool footprint = mbeditviz_beam_footprint(file, ping, ibeam, &foot);

    /* simple and shoal bias gridding modes, in the columns asked for */
    if (!footprint && i >= column_first && i <= column_last) {
      /* get location in grid arrays */
      const size_t kk = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;

      if (isnan(ping->bathcorr[ibeam])) {
        fprintf(stderr, "\nFunction mbeditviz_grid_beam(): Encountered NaN value in swath data from file: %s\n",
                file->path);
        fprintf(stderr, "     Ping time: %4.4d/%2.2d/%2.2d %2.2d:%2.2d:%2.2d.%6.6d\n", ping->time_i[0], ping->time_i[1],
                ping->time_i[2], ping->time_i[3], ping->time_i[4], ping->time_i[5], ping->time_i[6]);
        fprintf(stderr, "     Beam bathymetry: beam:%d flag:%d bath:<%f %f> acrosstrack:%f alongtrack:%f\n", ibeam,
                ping->beamflag[ibeam], ping->bath[ibeam], ping->bathcorr[ibeam], ping->bathacrosstrack[ibeam],
                ping->bathalongtrack[ibeam]);
      }

      /* with shoal bias the cell has the depth of its shoalest sounding; if an edit flags
         that one, mbeditviz_find_shoalest() finds the next at the end of the edit */
      if (mbev_grid.algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS && beam_ok) {
        const float topo = -ping->bathcorr[ibeam];
        if (mbev_grid.wgt[kk] <= 0.0 || topo > mbev_grid.val[kk])
          mbev_grid.val[kk] = topo;
      }

      /* add to weights and sums */
      if (beam_ok) {
        mbev_grid.wgt[kk] += 1.0;
        mbev_grid.sum[kk] += (-ping->bathcorr[ibeam]);
        mbev_grid.sumsq[kk] += ping->bathcorr[ibeam] * ping->bathcorr[ibeam];
      }
      else {
        mbev_grid.wgt[kk] -= 1.0;
        mbev_grid.sum[kk] -= (-ping->bathcorr[ibeam]);
        mbev_grid.sumsq[kk] -= ping->bathcorr[ibeam] * ping->bathcorr[ibeam];
        if (mbev_grid.wgt[kk] < MBEV_GRID_WEIGHT_TINY)
          mbev_grid.wgt[kk] = 0.0;
      }

      /* recalculate grid cell if desired */
      if (recalc != NULL)
        mbeditviz_recalc_cell(i, j, recalc);
    }

    /* else footprint gridding algorithm */
    else if (footprint) {
      /* get range of bins around footprint to examine */
      const int ix1 = MAX(i - foot.dix, column_first);
      const int ix2 = MIN(i + foot.dix, column_last);
      const int iy1 = MAX(j - foot.diy, 0);
      const int iy2 = MIN(j + foot.diy, mbev_grid.n_rows - 1);

      /* loop over neighborhood of bins */
      for (int ii = ix1; ii <= ix2; ii++) {
        const double xx = (mbev_grid.boundsutm[0] + ii * mbev_grid.dx - ping->bathx[ibeam]);
        for (int jj1 = iy1; jj1 <= iy2; jj1 += MBEV_FOOT_ROWS) {
          /* get weights integrated over the bins that the beam affects */
          int rows[MBEV_FOOT_ROWS];
          double weights[MBEV_FOOT_ROWS];
          const int num = mbeditviz_bin_weights(&foot, xx, ping->bathy[ibeam], jj1, MIN(jj1 + MBEV_FOOT_ROWS - 1, iy2), rows,
                                                weights);

          /* apply using weight */
          for (int m = 0; m < num; m++) {
            const int jj = rows[m];
            const double weight = weights[m];

            /* get location in grid arrays */
            const size_t kk = (size_t)ii * (size_t)mbev_grid.n_rows + (size_t)jj;

            /* add to weights and sums */
            if (beam_ok) {
              mbev_grid.wgt[kk] += weight;
              mbev_grid.sum[kk] += weight * (-ping->bathcorr[ibeam]);
              mbev_grid.sumsq[kk] += weight * ping->bathcorr[ibeam] * ping->bathcorr[ibeam];
            }
            else {
              mbev_grid.wgt[kk] -= weight;
              mbev_grid.sum[kk] -= weight * (-ping->bathcorr[ibeam]);
              mbev_grid.sumsq[kk] -= weight * ping->bathcorr[ibeam] * ping->bathcorr[ibeam];
              if (mbev_grid.wgt[kk] < MBEV_GRID_WEIGHT_TINY)
                mbev_grid.wgt[kk] = 0.0;
            }

            /* recalculate grid cell if desired */
            if (recalc != NULL)
              mbeditviz_recalc_cell(ii, jj, recalc);
          }
        }
      }
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}

/*--------------------------------------------------------------------*/
/* If mbev_collect_edits is set, and always with shoal bias, the soundings of an edit
   in the 3D soundings window are collected and then gridded together. They are shared
   out over threads as those of a file are: each part is some columns of the grid, into
   which all of them are gridded in their order, so that the grid is the same as if they
   were gridded one by one. The map gets the changed cells once, at the end of the edit.
   250 soundings are worth a thread. */
#define MBEV_EDITS_GROUP 64
#define MBEV_EDITS_SOUNDINGS 250
struct mbev_edit_struct {
  int ifile;
  int iping;
  int ibeam;
  bool beam_ok;
};
struct mbev_edits_struct {
  int num;
  struct mbev_edit_struct edits[MBEV_EDITS_NUM];
  struct mbev_columns_struct groups[MBEV_EDITS_NUM / MBEV_EDITS_GROUP]; /* the columns that each 64 of them change */
  struct mbev_columns_struct columns;                                   /* the columns that all of them change */
  int num_parts;
  struct mbev_recalc_struct recalcs[MBV_UI_THREADS_MAX * MBEV_GRID_PARTS_PER_THREAD]; /* the notes of each part */
  bool flagged; /* some of them are flagged */
  int first;    /* the columns with cells that the map still has to get */
  int last;
  bool changed[]; /* these cells */
};
static struct mbev_edits_struct *mbev_edits = NULL;

/* finds the columns that the soundings of one group change */
static void mbeditviz_find_edit_columns(void *context, int part, int thread) {
  (void)thread;
  struct mbev_edits_struct *edits = (struct mbev_edits_struct *)context;
  const int iedit_end = MIN((part + 1) * MBEV_EDITS_GROUP, edits->num);
  struct mbev_columns_struct columns = {mbev_grid.n_columns, -1, 0};
  for (int iedit = part * MBEV_EDITS_GROUP; iedit < iedit_end; iedit++) {
    const struct mbev_edit_struct *edit = &(edits->edits[iedit]);
    const struct mbev_file_struct *file = &mbev_files[edit->ifile];
    mbeditviz_beam_columns(file, &(file->pings[edit->iping]), edit->ibeam, &columns);
  }
  edits->groups[part] = columns;
}

/* grids the collected soundings into the columns of one part */
static void mbeditviz_grid_edit_columns(void *context, int part, int thread) {
  (void)thread;
  struct mbev_edits_struct *edits = (struct mbev_edits_struct *)context;
  const long long num_columns = edits->columns.last - edits->columns.first + 1;
  const int first = edits->columns.first + (int)(num_columns * part / edits->num_parts);
  const int last = edits->columns.first + (int)(num_columns * (part + 1) / edits->num_parts) - 1;
  struct mbev_recalc_struct recalc = {mbev_grid.min, mbev_grid.max, mbev_grid.smin, mbev_grid.smax, edits->changed};
  for (int igroup = 0; igroup * MBEV_EDITS_GROUP < edits->num; igroup++) {
    const struct mbev_columns_struct *columns = &(edits->groups[igroup]);
    if (columns->last >= first && columns->first <= last) {
      /* a sounding is less than two columns from its cell */
      const double x_first = mbev_grid.boundsutm[0] + (first - columns->dix - 2) * mbev_grid.dx;
      const double x_last = mbev_grid.boundsutm[0] + (last + columns->dix + 2) * mbev_grid.dx;
      const int iedit_end = MIN((igroup + 1) * MBEV_EDITS_GROUP, edits->num);
      for (int iedit = igroup * MBEV_EDITS_GROUP; iedit < iedit_end; iedit++) {
        const struct mbev_edit_struct *edit = &(edits->edits[iedit]);
        struct mbev_file_struct *file = &mbev_files[edit->ifile];
        struct mbev_ping_struct *ping = &(file->pings[edit->iping]);
        if (ping->bathx[edit->ibeam] >= x_first && ping->bathx[edit->ibeam] <= x_last)
          mbeditviz_grid_beam_columns(file, ping, edit->ibeam, edit->beam_ok, &recalc, first, last);
      }
    }
  }
  edits->recalcs[part] = recalc;
}

/* grids the collected soundings */
static void mbeditviz_grid_edits(struct mbev_edits_struct *edits) {
  const int threads = mbev_verbose < 2 ? mbv_ui_threads((size_t)edits->num, MBEV_EDITS_SOUNDINGS) : 1;
  const int num_groups = (edits->num + MBEV_EDITS_GROUP - 1) / MBEV_EDITS_GROUP;
  mbv_ui_run_parts(threads, num_groups, mbeditviz_find_edit_columns, edits);
  edits->columns.first = mbev_grid.n_columns;
  edits->columns.last = -1;
  for (int igroup = 0; igroup < num_groups; igroup++) {
    edits->columns.first = MIN(edits->columns.first, edits->groups[igroup].first);
    edits->columns.last = MAX(edits->columns.last, edits->groups[igroup].last);
  }
  const int num_columns = edits->columns.last - edits->columns.first + 1;
  if (num_columns > 0) {
    edits->num_parts = threads > 1 ? MIN(threads * MBEV_GRID_PARTS_PER_THREAD, num_columns) : 1;
    mbv_ui_run_parts(threads, edits->num_parts, mbeditviz_grid_edit_columns, edits);
    for (int part = 0; part < edits->num_parts; part++) {
      mbev_grid.min = MIN(mbev_grid.min, edits->recalcs[part].min);
      mbev_grid.max = MAX(mbev_grid.max, edits->recalcs[part].max);
      mbev_grid.smin = MIN(mbev_grid.smin, edits->recalcs[part].smin);
      mbev_grid.smax = MAX(mbev_grid.smax, edits->recalcs[part].smax);
    }
    edits->first = MIN(edits->first, edits->columns.first);
    edits->last = MAX(edits->last, edits->columns.last);
  }
  edits->num = 0;
}

/* collects a sounding of an edit, false if there is no memory for it */
static bool mbeditviz_collect_edit(int ifile, int iping, int ibeam, bool beam_ok) {
  if (mbev_edits == NULL) {
    mbev_edits = (struct mbev_edits_struct *)calloc(
        1, sizeof(struct mbev_edits_struct) + (size_t)mbev_grid.n_columns * (size_t)mbev_grid.n_rows * sizeof(bool));
    if (mbev_edits == NULL)
      return false;
    mbev_edits->first = mbev_grid.n_columns;
    mbev_edits->last = -1;
  }
  const struct mbev_edit_struct edit = {ifile, iping, ibeam, beam_ok};
  mbev_edits->edits[mbev_edits->num] = edit;
  mbev_edits->flagged = mbev_edits->flagged || !beam_ok;
  mbev_edits->num++;
  if (mbev_edits->num == MBEV_EDITS_NUM)
    mbeditviz_grid_edits(mbev_edits);
  return true;
}

/* true if a good sounding of a ping is in one of the changed cells; with apply it
   looks at all of them instead and gives the cells the depths of those that are shoaler */
static bool mbeditviz_search_ping(const struct mbev_edits_struct *edits, const struct mbev_ping_struct *ping, bool apply) {
  /* a sounding is less than two columns from its cell */
  const double x_first = mbev_grid.boundsutm[0] + (edits->first - 2) * mbev_grid.dx;
  const double x_last = mbev_grid.boundsutm[0] + (edits->last + 2) * mbev_grid.dx;
  for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
    int i, j;
    if (mb_beam_ok(ping->beamflag[ibeam]) && ping->bathx[ibeam] >= x_first && ping->bathx[ibeam] <= x_last &&
        mbeditviz_beam_cell(ping, ibeam, &i, &j)) {
      const size_t kk = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;
      const float topo = -ping->bathcorr[ibeam];
      if (edits->changed[kk] && !apply)
        return true;
      if (edits->changed[kk] && topo > mbev_grid.val[kk])
        mbev_grid.val[kk] = topo;
    }
  }
  return false;
}

/* finds the first and the last ping of a file with soundings in the changed cells */
static void mbeditviz_search_file(void *context, int ifile, int thread) {
  (void)thread;
  const struct mbev_edits_struct *edits = (const struct mbev_edits_struct *)context;
  struct mbev_file_struct *file = &mbev_files[ifile];
  int first = 0;
  int last = file->load_status ? file->num_pings - 1 : -1;
  while (first <= last && !mbeditviz_search_ping(edits, &(file->pings[first]), false))
    first++;
  while (last > first && !mbeditviz_search_ping(edits, &(file->pings[last]), false))
    last--;
  file->changed_first = first;
  file->changed_last = last;
}

/* With shoal bias the sums of a cell do not give its depth. After an edit that flags
   soundings the changed cells get their depths from all soundings that are good now:
   threads find the first and the last ping of each file with soundings in these
   cells, then one thread goes through the pings in between. 200000 soundings (about
   0.2 ms of work) are worth a thread. */
#define MBEV_SEARCH_SOUNDINGS 200000
static void mbeditviz_find_shoalest(struct mbev_edits_struct *edits) {
  const size_t cell_first = (size_t)edits->first * (size_t)mbev_grid.n_rows;
  const size_t cell_end = (size_t)(edits->last + 1) * (size_t)mbev_grid.n_rows;
  for (size_t kk = cell_first; kk < cell_end; kk++)
    if (edits->changed[kk])
      mbev_grid.val[kk] = mbev_grid.nodatavalue;
  mbv_ui_run_parts(mbv_ui_threads((size_t)mbev_num_soundings_loaded, MBEV_SEARCH_SOUNDINGS), mbev_num_files,
                   mbeditviz_search_file, edits);
  for (int ifile = 0; ifile < mbev_num_files; ifile++) {
    const struct mbev_file_struct *file = &mbev_files[ifile];
    for (int iping = file->changed_first; iping <= file->changed_last; iping++)
      mbeditviz_search_ping(edits, &(file->pings[iping]), true);
  }
  for (size_t kk = cell_first; kk < cell_end; kk++)
    if (edits->changed[kk] && mbev_grid.val[kk] != mbev_grid.nodatavalue)
      mbev_grid.min = MIN(mbev_grid.min, mbev_grid.val[kk]);
}

/* grids the soundings left at the end of an edit and updates the map: first the
   depths of the changed cells, then their slopes and those of the cells beside
   them, which are worked out from these depths */
static void mbeditviz_apply_edits(struct mbev_edits_struct *edits) {
  if (edits->num > 0)
    mbeditviz_grid_edits(edits);
  if (edits->flagged && mbev_grid.algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS)
    mbeditviz_find_shoalest(edits);
  edits->flagged = false;
  const size_t n_rows = (size_t)mbev_grid.n_rows;
  for (int i = edits->first; i <= edits->last; i++)
    for (int j = 0; j < mbev_grid.n_rows; j++) {
      const size_t kk = (size_t)i * n_rows + (size_t)j;
      if (edits->changed[kk])
        mbview_updateprimarygridcell(mbev_verbose, 0, i, j, mbev_grid.val[kk], &mbev_error);
    }
  for (int i = MAX(edits->first - 1, 0); i <= MIN(edits->last + 1, mbev_grid.n_columns - 1); i++)
    for (int j = 0; j < mbev_grid.n_rows; j++) {
      const size_t kk = (size_t)i * n_rows + (size_t)j;
      if (edits->changed[kk] || (i > 0 && edits->changed[kk - n_rows]) ||
          (i < mbev_grid.n_columns - 1 && edits->changed[kk + n_rows]) || (j > 0 && edits->changed[kk - 1]) ||
          (j < mbev_grid.n_rows - 1 && edits->changed[kk + 1]))
        mbview_updateprimarygridcell(mbev_verbose, 0, i, j, mbev_grid.val[kk], &mbev_error);
    }
  if (edits->last >= edits->first)
    memset(&(edits->changed[(size_t)edits->first * n_rows]), 0, (size_t)(edits->last - edits->first + 1) * n_rows * sizeof(bool));
  edits->first = mbev_grid.n_columns;
  edits->last = -1;
}

/*--------------------------------------------------------------------*/
int mbeditviz_make_grid_simple() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  double depth_min, depth_max;
  double altitude_min, altitude_max;
  bool first;

  /* find lon lat bounds of loaded files */
  if (mbev_num_files_loaded > 0) {
    first = true;
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        struct mb_info_struct *info;
        if (file->processed_info_loaded)
          info = &(file->processed_info);
        else
          info = &(file->raw_info);
        if (first) {
          mbev_grid.bounds[0] = info->lon_min;
          mbev_grid.bounds[1] = info->lon_max;
          mbev_grid.bounds[2] = info->lat_min;
          mbev_grid.bounds[3] = info->lat_max;
          depth_min = info->depth_min;
          depth_max = info->depth_max;
          altitude_min = info->altitude_min;
          altitude_max = info->altitude_max;
          first = false;
          if (mbev_verbose > 0)
            fprintf(stderr, "Processed:%d Name:%s Bounds: %f %f %f %F   File Bounds: %f %f %f %f\n",
                    file->processed_info_loaded, file->name, mbev_grid.bounds[0], mbev_grid.bounds[1],
                    mbev_grid.bounds[2], mbev_grid.bounds[3], info->lon_min, info->lon_max, info->lat_min,
                    info->lat_max);
        }
        else {
          mbev_grid.bounds[0] = MIN(mbev_grid.bounds[0], info->lon_min);
          mbev_grid.bounds[1] = MAX(mbev_grid.bounds[1], info->lon_max);
          mbev_grid.bounds[2] = MIN(mbev_grid.bounds[2], info->lat_min);
          mbev_grid.bounds[3] = MAX(mbev_grid.bounds[3], info->lat_max);
          depth_min = MIN(depth_min, info->depth_min);
          depth_max = MIN(depth_max, info->depth_max);
          altitude_min = MIN(altitude_min, info->altitude_min);
          altitude_max = MIN(altitude_max, info->altitude_max);
          if (mbev_verbose > 0)
            fprintf(stderr, "Processed:%d Name:%s Bounds: %f %f %f %F   File Bounds: %f %f %f %f\n",
                    file->processed_info_loaded, file->name, mbev_grid.bounds[0], mbev_grid.bounds[1],
                    mbev_grid.bounds[2], mbev_grid.bounds[3], info->lon_min, info->lon_max, info->lat_min,
                    info->lat_max);
        }
      }
    }
  }

  if (mbev_num_files_loaded <= 0 || mbev_grid.bounds[1] <= mbev_grid.bounds[0] || mbev_grid.bounds[3] <= mbev_grid.bounds[2]) {
    mbev_status = MB_FAILURE;
    mbev_error = MB_ERROR_BAD_PARAMETER;
  }
  else {
    mbev_status = MB_SUCCESS;
    mbev_error = MB_ERROR_NO_ERROR;
  }

  /* get projection */
  if (mbev_status == MB_SUCCESS) {
    /* get projection */
    double reference_lon = 0.5 * (mbev_grid.bounds[0] + mbev_grid.bounds[1]);
    const double reference_lat = 0.5 * (mbev_grid.bounds[2] + mbev_grid.bounds[3]);
    if (reference_lon < 180.0)
      reference_lon += 360.0;
    if (reference_lon >= 180.0)
      reference_lon -= 360.0;
    int utm_zone = (int)(((reference_lon + 183.0) / 6.0) + 0.5);
    if (reference_lat >= 0.0)
      snprintf(mbev_grid.projection_id, sizeof(mb_path), "UTM%2.2dN", utm_zone);
    else
      snprintf(mbev_grid.projection_id, sizeof(mb_path), "UTM%2.2dS", utm_zone);
    const int proj_status = mb_proj_init(mbev_verbose, mbev_grid.projection_id, &(mbev_grid.pjptr), &mbev_error);
    if (proj_status != MB_SUCCESS) {
      mbev_status = MB_FAILURE;
      mbev_error = MB_ERROR_BAD_PARAMETER;
    }
  }

  double xx, yy;
  int iping, ibeam;
  int filecount;

  /* get grid cell size and dimensions */
  if (mbev_status == MB_SUCCESS) {
    /* get projected bounds */

    /* first point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[0], mbev_grid.bounds[2], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = xx;
    mbev_grid.boundsutm[1] = xx;
    mbev_grid.boundsutm[2] = yy;
    mbev_grid.boundsutm[3] = yy;

    /* second point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[1], mbev_grid.bounds[2], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* third point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[0], mbev_grid.bounds[3], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* fourth point */
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, mbev_grid.bounds[1], mbev_grid.bounds[3], &xx, &yy, &mbev_error);
    mbev_grid.boundsutm[0] = MIN(mbev_grid.boundsutm[0], xx);
    mbev_grid.boundsutm[1] = MAX(mbev_grid.boundsutm[1], xx);
    mbev_grid.boundsutm[2] = MIN(mbev_grid.boundsutm[2], yy);
    mbev_grid.boundsutm[3] = MAX(mbev_grid.boundsutm[3], yy);

    /* get grid spacing */
    mbev_grid.dx = 0.14 * altitude_max;
    mbev_grid.dy = 0.14 * altitude_max;
    if (altitude_max > 0.0) {
      mbev_grid.dx = 0.02 * altitude_max;
      mbev_grid.dy = 0.02 * altitude_max;
    }
    else if (depth_max > 0.0) {
      mbev_grid.dx = 0.02 * depth_max;
      mbev_grid.dy = 0.02 * depth_max;
    }
    else {
      mbev_grid.dx = (mbev_grid.boundsutm[1] - mbev_grid.boundsutm[0]) / 250;
      mbev_grid.dy = (mbev_grid.boundsutm[1] - mbev_grid.boundsutm[0]) / 250;
    }

    /* get grid dimensions */
    mbev_grid.n_columns = (mbev_grid.boundsutm[1] - mbev_grid.boundsutm[0]) / mbev_grid.dx + 1;
    mbev_grid.n_rows = (mbev_grid.boundsutm[3] - mbev_grid.boundsutm[2]) / mbev_grid.dy + 1;
    mbev_grid.boundsutm[1] = mbev_grid.boundsutm[0] + (mbev_grid.n_columns - 1) * mbev_grid.dx;
    mbev_grid.boundsutm[3] = mbev_grid.boundsutm[2] + (mbev_grid.n_rows - 1) * mbev_grid.dy;
    if (mbev_verbose > 0)
      fprintf(stderr, "Grid bounds: %f %f %f %f    %f %f %f %f\n", mbev_grid.bounds[0], mbev_grid.bounds[1],
              mbev_grid.bounds[2], mbev_grid.bounds[3], mbev_grid.boundsutm[0], mbev_grid.boundsutm[1],
              mbev_grid.boundsutm[2], mbev_grid.boundsutm[3]);
    if (mbev_verbose > 0)
      fprintf(stderr, "cell size:%f %f dimensions: %d %d\n", mbev_grid.dx, mbev_grid.dy, mbev_grid.n_columns, mbev_grid.n_rows);
  }

  /* allocate memory for grid */
  if (mbev_status == MB_SUCCESS) {
    /* see mbeditviz_setup_grid() for why this check is needed: an
       unreasonable bounds/cell-size combination can produce a cell count
       that overflows a 32-bit int, silently undersizing these mallocs
       while indexing still uses the full (correct) n_columns/n_rows. */
    const size_t ncells = (size_t)mbev_grid.n_columns * (size_t)mbev_grid.n_rows;
    if (mbev_grid.n_columns <= 0 || mbev_grid.n_rows <= 0 || ncells > MBEV_GRID_MAX_CELLS) {
      fprintf(stderr, "\nMBeditviz: Requested grid is too large (%d columns x %d rows = %zu cells, max %d).\n"
                      "This is usually caused by a bad navigation fix in the loaded data producing\n"
                      "unreasonable grid bounds, or by too small a grid cell size. Aborting the grid.\n",
              mbev_grid.n_columns, mbev_grid.n_rows, ncells, MBEV_GRID_MAX_CELLS);
      mbev_error = MB_ERROR_MEMORY_FAIL;
      mbev_status = MB_FAILURE;
    }
    else if (!mbeditviz_allocate_grid()) {
      mbev_error = MB_ERROR_MEMORY_FAIL;
      mbev_status = MB_FAILURE;
    }
  }

  /* make grid */
  if (mbev_status == MB_SUCCESS) {
    mbev_grid.algorithm = MBEV_GRID_ALGORITHM_SIMPLEMEAN;

    /* loop over loaded files */
    filecount = 0;
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        filecount++;
        snprintf(message, sizeof(message), "Gridding file %d of %d...", filecount, mbev_num_files_loaded);
        (*showMessage)(message);
        for (iping = 0; iping < file->num_pings; iping++) {
          struct mbev_ping_struct *ping = &(file->pings[iping]);
          for (ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
            if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam])) {
              mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam],
                              &ping->bathx[ibeam], &ping->bathy[ibeam], &mbev_error);
            }
            if (mb_beam_ok(ping->beamflag[ibeam])) {
              const int i = (ping->bathx[ibeam] - mbev_grid.boundsutm[0] + 0.5 * mbev_grid.dx) / mbev_grid.dx;
              const int j = (ping->bathy[ibeam] - mbev_grid.boundsutm[2] + 0.5 * mbev_grid.dy) / mbev_grid.dy;
              if (i >= 0 && i < mbev_grid.n_columns && j >= 0 && j < mbev_grid.n_rows) {
                const size_t k = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;
                mbev_grid.sum[k] += (-ping->bathcorr[ibeam]);
                mbev_grid.wgt[k] += 1.0;
                mbev_grid.sumsq[k] += ping->bathcorr[ibeam] * ping->bathcorr[ibeam];
              }
            }
          }
        }
      }
    }
    mbev_grid.nodatavalue = MBEV_NODATA;
    first = true;
    for (int i = 0; i < mbev_grid.n_columns; i++)
      for (int j = 0; j < mbev_grid.n_rows; j++) {
        const size_t k = (size_t)i * (size_t)mbev_grid.n_rows + (size_t)j;
        if (mbev_grid.wgt[k] > 0.0) {
          mbeditviz_calc_cell(k);
          if (first) {
            mbev_grid.min = mbev_grid.val[k];
            mbev_grid.max = mbev_grid.val[k];
            mbev_grid.smin = mbev_grid.sgm[k];
            mbev_grid.smax = mbev_grid.sgm[k];
            first = false;
          }
          else {
            mbev_grid.min = MIN(mbev_grid.min, mbev_grid.val[k]);
            mbev_grid.max = MAX(mbev_grid.max, mbev_grid.val[k]);
            mbev_grid.smin = MIN(mbev_grid.smin, mbev_grid.sgm[k]);
            mbev_grid.smax = MAX(mbev_grid.smax, mbev_grid.sgm[k]);
          }
        }
        else {
          mbev_grid.val[k] = mbev_grid.nodatavalue;
          mbev_grid.sgm[k] = mbev_grid.nodatavalue;
        }
      }
    mbev_grid.status = MBEV_GRID_NOTVIEWED;
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_destroy_grid() {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_destroy_grid status:%d\n", mbev_status);

  struct mbev_file_struct *file;
  struct mbev_ping_struct *ping;
  int action;
  int ifile, iping, ibeam;

  /* loop over all files and output edits as necessary */
  for (ifile = 0; ifile < mbev_num_files; ifile++) {
    file = &mbev_files[ifile];
    if (mbev_verbose > 0)
      fprintf(stderr, "ifile:%d load_status:%d esf_open:%d esf_changed:%d\n",
              ifile, file->load_status, file->esf_open, file->esf_changed);
    if (file->load_status) {
      /* Browse Only mode is read-only: save edits only in edit mode (as the
       * live edit path does); an esf left open from an earlier edit mode
       * session is still closed below */
      for (iping = 0; iping < file->num_pings && mbev_mode_output == MBEV_OUTPUT_MODE_EDIT; iping++) {
        ping = &(file->pings[iping]);
        for (ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
          if (ping->beamflag[ibeam] != ping->beamflagorg[ibeam]) {
            if (!file->esf_open) {
              // if too many esf files are open, close as many as needed
              if (mbev_num_esf_open >= MBEV_NUM_ESF_OPEN_MAX) {
                /* close the first open esf file found */
                for (int itfile = 0; itfile < mbev_num_files && mbev_num_esf_open >= MBEV_NUM_ESF_OPEN_MAX; itfile++) {
                  struct mbev_file_struct *tfile = &mbev_files[itfile];
                  if (tfile->load_status && tfile->esf_open) {
                    mb_esf_close(mbev_verbose, &tfile->esf, &mbev_error);
                    tfile->esf_open = false;
                    mbev_num_esf_open--;
                  }
                }
              }

              mbev_status = mb_esf_load(mbev_verbose, program_name, file->path,
                                        false, MBP_ESF_APPEND, file->esffile,
                                        &(file->esf), &mbev_error);
              if (mbev_status == MB_SUCCESS) {
                file->esf_open = true;
                mbev_num_esf_open++;
              }
              else {
                file->esf_open = false;
                mbev_status = MB_SUCCESS;
                mbev_error = MB_ERROR_NO_ERROR;
              }
            }

            if (mb_beam_ok(ping->beamflag[ibeam]))
              action = MBP_EDIT_UNFLAG;
            else if (mb_beam_check_flag_filter2(ping->beamflag[ibeam]))
              action = MBP_EDIT_FILTER;
            else if (mb_beam_check_flag_filter(ping->beamflag[ibeam]))
              action = MBP_EDIT_FILTER;
            else if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam]))
              action = MBP_EDIT_FLAG;
            else
              action = MBP_EDIT_ZERO;
            
            /* save the edits to the esf stream */
            if (file->esf_open) {
              if (mbev_verbose > 0)
                fprintf(stderr, "mb_esf_save: ifile:%d time_d:%.6f iping:%d multiplicity:%d ibeam:%d %d action:%d\n",
                        ifile, ping->time_d, iping, ping->multiplicity, ibeam,
                        ibeam + ping->multiplicity * MB_ESF_MULTIPLICITY_FACTOR, action);
              mb_esf_save(mbev_verbose, &(file->esf), ping->time_d,
                          ibeam + ping->multiplicity * MB_ESF_MULTIPLICITY_FACTOR, action, &mbev_error);
            }
            else {
              fprintf(stderr, "Error: Unable to save edit to edit save file: ifile:%d time_d:%.6f iping:%d multiplicity:%d ibeam:%d %d action:%d\n",
                        ifile, ping->time_d, iping, ping->multiplicity, ibeam,
                        ibeam + ping->multiplicity * MB_ESF_MULTIPLICITY_FACTOR, action);
            }
          }
        }
      }

      /* update the process structure */
      file->process.mbp_edit_mode = MBP_EDIT_ON;
      strcpy(file->process.mbp_editfile, file->esf.esffile);

      /* close the esf file */
      if (file->esf_open) {
        mb_esf_close(mbev_verbose, &(file->esf), &mbev_error);
        file->esf_open = false;
        mbev_num_esf_open--;

        /* update mbprocess parameter file */
        mb_pr_writepar(mbev_verbose, file->path, &(file->process), &mbev_error);
      }
    }
  }

  /* deallocate memory and reset status */
  if (mbev_grid.status != MBEV_GRID_NONE) {
    /* deallocate arrays */
    mbeditviz_free_grid();
    free(mbev_edits);
    mbev_edits = NULL;

    /* release projection */
    mb_proj_free(mbev_verbose, &(mbev_grid.pjptr), &mbev_error);

    /* reset parameters */
    memset(mbev_grid.projection_id, 0, MB_PATH_MAXLINE);
    for (int i = 0; i < 4; i++) {
      mbev_grid.bounds[i] = 0.0;
      mbev_grid.boundsutm[i] = 0.0;
    }
    mbev_grid.dx = 0.0;
    mbev_grid.dy = 0.0;
    mbev_grid.n_columns = 0;
    mbev_grid.n_rows = 0;

    /* reset status */
    mbev_grid.status = MBEV_GRID_NONE;
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status: %d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
/* The size of an array of num_alloc soundings that is full. It grows by half
   of its size: growing by a fixed amount copies all soundings again and again
   where the system cannot enlarge an array in its place. */
static int mbev_soundings_enlarged(int num_alloc) {
  return num_alloc + MAX(MBEV_ALLOCK_NUM, num_alloc / 2);
}
/*--------------------------------------------------------------------*/
int mbeditviz_selectregion(size_t instance) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       instance:     %zu\n", instance);
  }

  struct mbview_struct *mbviewdata = NULL;

  /* check data source for selected area */
  mbev_status = mbview_getdataptr(mbev_verbose, instance, &mbviewdata, &mbev_error);

  /* check if area is currently defined */
  if (mbev_status == MB_SUCCESS && mbviewdata->region_type == MBV_REGION_QUAD) {

    /* get area */
    struct mbview_region_struct *region = (struct mbview_region_struct *)&mbviewdata->region;

    /* get region bounds */
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectregion: rollbias:%f pitchbias:%f headingbias:%f timelag:%f snell:%f\n", mbev_rollbias,
              mbev_pitchbias, mbev_headingbias, mbev_timelag, mbev_snell);
    if (mbev_verbose > 0)
      fprintf(stderr, "REGION: %f %f   %f %f   %f %f   %f %f\n", region->cornerpoints[0].xgrid,
              region->cornerpoints[0].ygrid, region->cornerpoints[1].xgrid, region->cornerpoints[2].ygrid,
              region->cornerpoints[2].xgrid, region->cornerpoints[2].ygrid, region->cornerpoints[3].xgrid,
              region->cornerpoints[3].ygrid);
    double xmin = region->cornerpoints[0].xgrid;
    double xmax = region->cornerpoints[0].xgrid;
    double ymin = region->cornerpoints[0].ygrid;
    double ymax = region->cornerpoints[0].ygrid;
    double zmin = region->cornerpoints[0].zdata;
    double zmax = region->cornerpoints[0].zdata;
    for (int i = 1; i < 4; i++) {
      xmin = MIN(xmin, region->cornerpoints[i].xgrid);
      xmax = MAX(xmax, region->cornerpoints[i].xgrid);
      ymin = MIN(ymin, region->cornerpoints[i].ygrid);
      ymax = MAX(ymax, region->cornerpoints[i].ygrid);
      zmin = MIN(zmin, region->cornerpoints[i].zdata);
      zmax = MAX(zmax, region->cornerpoints[i].zdata);
    }

    /* get sounding bounds */
    mbev_selected.xorigin = 0.5 * (xmin + xmax);
    mbev_selected.yorigin = 0.5 * (ymin + ymax);
    mbev_selected.zorigin = 0.5 * (zmin + zmax);
    double dx = xmax - xmin;
    double dy = ymax - ymin;
    mbev_selected.xmin = -0.5 * dx;
    mbev_selected.ymin = -0.5 * dy;
    mbev_selected.xmax = 0.5 * dx;
    mbev_selected.ymax = 0.5 * dy;
    mbev_selected.bearing = 90.0;
    mbev_selected.sinbearing = sin(DTR * mbev_selected.bearing);
    mbev_selected.cosbearing = cos(DTR * mbev_selected.bearing);
    const double dxy = sqrt((xmax - xmin) * (xmax - xmin) + (ymax - ymin) * (ymax - ymin));
    mbev_selected.scale = dxy > 0.0 ? 2.0 / dxy : 1.0;
    mbev_selected.num_soundings = 0;
    mbev_selected.num_soundings_unflagged = 0;
    mbev_selected.num_soundings_flagged = 0;
    bool soundings_alloc_failed = false;

    /* loop over all files */
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        for (int iping = 0; iping < file->num_pings; iping++) {
          struct mbev_ping_struct *ping = &(file->pings[iping]);
          double heading;
          double sensordepth;
          double rolldelta;
          double pitchdelta;
          mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias,
                                  mbev_timelag, &heading, &sensordepth, &rolldelta, &pitchdelta);
          double mtodeglon;
          double mtodeglat;
          mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
          for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
            if (mb_beam_check_flag_usable2(ping->beamflag[ibeam])
              || (mbviewdata->state21 && mb_beam_check_flag_multipick(ping->beamflag[ibeam]))) {
              if (ping->bathx[ibeam] >= xmin && ping->bathx[ibeam] <= xmax && ping->bathy[ibeam] >= ymin &&
                  ping->bathy[ibeam] <= ymax) {
                /* allocate memory if needed */
                if (mbev_selected.num_soundings >= mbev_selected.num_soundings_alloc) {
                  if (soundings_alloc_failed)
                    continue;
                  const int num_soundings_alloc_new = mbev_soundings_enlarged(mbev_selected.num_soundings_alloc);
                  void *tmp_soundings = realloc(mbev_selected.soundings,
                              num_soundings_alloc_new * sizeof(struct mb3dsoundings_sounding_struct));
                  if (tmp_soundings != NULL) {
                    mbev_selected.soundings = tmp_soundings;
                    mbev_selected.num_soundings_alloc = num_soundings_alloc_new;
                  }
                  else {
                    /* realloc() failure leaves the previous block (if any)
                        untouched and still owned by mbev_selected.soundings;
                        report the failure once and stop growing the
                        selection rather than write through a NULL pointer
                        or silently retry the same failing allocation for
                        every remaining beam */
                    soundings_alloc_failed = true;
                    fprintf(stderr, "\nUnable to allocate memory for selected soundings - selection truncated at %d soundings\n",
                            mbev_selected.num_soundings);
                    (*showErrorDialog)("Unable to allocate memory", "for the selected soundings -",
                                       "selection has been truncated.");
                    continue;
                  }
                }

                /* same beam ids */
                mbev_selected.soundings[mbev_selected.num_soundings].ifile = ifile;
                mbev_selected.soundings[mbev_selected.num_soundings].iping = iping;
                mbev_selected.soundings[mbev_selected.num_soundings].ibeam = ibeam;
                if (ping->dualprofile && ibeam >= ping->dualprofilebeam) {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 1;
                } else {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 0;
                }
                mbev_selected.soundings[mbev_selected.num_soundings].beamflag = ping->beamflag[ibeam];
                mbev_selected.soundings[mbev_selected.num_soundings].beamflagorg = ping->beamflagorg[ibeam];
                mbev_selected.soundings[mbev_selected.num_soundings].beamcolor = ping->beamcolor[ibeam];

                /* get sounding relative to sonar */
                double beam_xtrack = ping->bathacrosstrack[ibeam];
                double beam_ltrack = ping->bathalongtrack[ibeam];
                double beam_z = ping->bath[ibeam] - ping->sensordepth;

                /* if beamforming sound speed correction to be applied */
                if (mbev_snell != 1.0) {
                  mbeditviz_snell_correction(mbev_snell, (ping->roll + rolldelta),
                                 &beam_xtrack, &beam_ltrack, &beam_z);
                }

                /* apply rotations and recalculate position */
                mbeditviz_beam_position(
                    ping->navlon, ping->navlat, mtodeglon, mtodeglat, beam_z,
                    beam_xtrack, beam_ltrack, sensordepth, rolldelta, pitchdelta,
                    heading, &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
                mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam],
                                &ping->bathx[ibeam], &ping->bathy[ibeam], &mbev_error);

                /* get local position in selected region */
                const double x = ping->bathx[ibeam] - mbev_selected.xorigin;
                const double y = ping->bathy[ibeam] - mbev_selected.yorigin;
                const double xx = x * mbev_selected.sinbearing + y * mbev_selected.cosbearing;
                const double yy = -x * mbev_selected.cosbearing + y * mbev_selected.sinbearing;
                mbev_selected.soundings[mbev_selected.num_soundings].x = xx;
                mbev_selected.soundings[mbev_selected.num_soundings].y = yy;
                /*mbev_selected.soundings[mbev_selected.num_soundings].x
                    = xx * mbev_selected.cosbearing - yy * mbev_selected.sinbearing;
                mbev_selected.soundings[mbev_selected.num_soundings].y
                    = xx * mbev_selected.sinbearing + yy * mbev_selected.cosbearing;*/
                mbev_selected.soundings[mbev_selected.num_soundings].z = -ping->bathcorr[ibeam];
                if (mbev_selected.num_soundings == 0) {
                  zmin = -ping->bathcorr[ibeam];
                  zmax = -ping->bathcorr[ibeam];
                }
                else {
                  zmin = MIN(zmin, -ping->bathcorr[ibeam]);
                  zmax = MAX(zmax, -ping->bathcorr[ibeam]);
                }
                mbev_selected.soundings[mbev_selected.num_soundings].a = ping->amp[ibeam];

                /* get sounding color to be used if displayed colored by topography */
                mbview_colorvalue_instance(instance,
                      mbev_selected.soundings[mbev_selected.num_soundings].z,
                      &(mbev_selected.soundings[mbev_selected.num_soundings].r),
                      &(mbev_selected.soundings[mbev_selected.num_soundings].g),
                      &(mbev_selected.soundings[mbev_selected.num_soundings].b));

                /*fprintf(stderr,"SELECTED SOUNDING: %d %d %d  %f %f  |  %d %f %f %f\n",
                ifile,iping,ibeam,ping->bathx[ibeam],ping->bathy[ibeam],
                mbev_selected.num_soundings,
                mbev_selected.soundings[mbev_selected.num_soundings].x,
                mbev_selected.soundings[mbev_selected.num_soundings].y,
                mbev_selected.soundings[mbev_selected.num_soundings].z);*/
                /* keep the counts right */
                mbev_selected.num_soundings++;
                if (mb_beam_ok(ping->beamflag[ibeam]))
                  mbev_selected.num_soundings_unflagged++;
                else
                  mbev_selected.num_soundings_flagged++;
              }
            }
          }
        }
      }
    }

    /* get zscaling */
    mbev_selected.zscale = mbev_selected.scale;
    const double dz = zmax - zmin;
    mbev_selected.zorigin = 0.5 * (zmin + zmax);
    mbev_selected.zmin = -0.5 * dz;
    mbev_selected.zmax = 0.5 * dz;
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectregion: num_soundings:%d\n", mbev_selected.num_soundings);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_selectarea(size_t instance) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       instance:     %zu\n", instance);
  }

  /* check data source for selected area */
  struct mbview_struct *mbviewdata;
  mbev_status = mbview_getdataptr(mbev_verbose, instance, &mbviewdata, &mbev_error);

  /* check if area is currently defined */
  if (mbev_status == MB_SUCCESS && mbviewdata->area_type == MBV_AREA_QUAD) {
    /* get area */
    struct mbview_area_struct *area = (struct mbview_area_struct *)&mbviewdata->area;
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectarea: rollbias:%f pitchbias:%f headingbias:%f timelag:%f snell:%f\n", mbev_rollbias,
              mbev_pitchbias, mbev_headingbias, mbev_timelag, mbev_snell);
    if (mbev_verbose > 0)
      fprintf(stderr, "AREA: %f %f   %f %f   %f %f   %f %f\n", area->cornerpoints[0].xgrid, area->cornerpoints[0].ygrid,
              area->cornerpoints[1].xgrid, area->cornerpoints[2].ygrid, area->cornerpoints[2].xgrid,
              area->cornerpoints[2].ygrid, area->cornerpoints[3].xgrid, area->cornerpoints[3].ygrid);

    /* get sounding bounds */
    mbev_selected.xorigin = 0.5 * (area->endpoints[0].xgrid + area->endpoints[1].xgrid);
    mbev_selected.yorigin = 0.5 * (area->endpoints[0].ygrid + area->endpoints[1].ygrid);
    mbev_selected.zorigin = 0.5 * (area->endpoints[0].zdata + area->endpoints[1].zdata);
    mbev_selected.xmin = -0.5 * area->length;
    mbev_selected.ymin = -0.5 * area->width;
    mbev_selected.xmax = 0.5 * area->length;
    mbev_selected.ymax = 0.5 * area->width;
    mbev_selected.bearing = area->bearing;
    mbev_selected.sinbearing = sin(DTR * mbev_selected.bearing);
    mbev_selected.cosbearing = cos(DTR * mbev_selected.bearing);
    const double dxy = sqrt(area->length * area->length + area->width * area->width);
    mbev_selected.scale = dxy > 0.0 ? 2.0 / dxy : 1.0;
    mbev_selected.num_soundings = 0;
    mbev_selected.num_soundings_unflagged = 0;
    mbev_selected.num_soundings_flagged = 0;
    bool soundings_alloc_failed = false;

    /* z bounds default to the area center if no soundings are selected */
    double zmin = mbev_selected.zorigin;
    double zmax = mbev_selected.zorigin;
    // double heading, sensordepth;
    // double rolldelta, pitchdelta;

    /* loop over all files */
    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      if (file->load_status) {
        for (int iping = 0; iping < file->num_pings; iping++) {
          struct mbev_ping_struct *ping = &(file->pings[iping]);
          double heading;
          double sensordepth;
          double rolldelta;
          double pitchdelta;
          mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias,
                                  mbev_timelag, &heading, &sensordepth, &rolldelta, &pitchdelta);
          double mtodeglon;
          double mtodeglat;
          mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
          for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
            if (mb_beam_check_flag_usable2(ping->beamflag[ibeam])
              || (mbviewdata->state21 && mb_beam_check_flag_multipick(ping->beamflag[ibeam]))) {
              double x = ping->bathx[ibeam] - mbev_selected.xorigin;
              double y = ping->bathy[ibeam] - mbev_selected.yorigin;
              double yy = -x * mbev_selected.cosbearing + y * mbev_selected.sinbearing;
              double xx = x * mbev_selected.sinbearing + y * mbev_selected.cosbearing;
              if (xx >= mbev_selected.xmin && xx <= mbev_selected.xmax && yy >= mbev_selected.ymin &&
                  yy <= mbev_selected.ymax) {
                /* allocate memory if needed */
                if (mbev_selected.num_soundings >= mbev_selected.num_soundings_alloc) {
                  if (soundings_alloc_failed)
                    continue;
                  const int num_soundings_alloc_new = mbev_soundings_enlarged(mbev_selected.num_soundings_alloc);
                  void *tmp_soundings = realloc(mbev_selected.soundings,
                              num_soundings_alloc_new * sizeof(struct mb3dsoundings_sounding_struct));
                  if (tmp_soundings != NULL) {
                    mbev_selected.soundings = tmp_soundings;
                    mbev_selected.num_soundings_alloc = num_soundings_alloc_new;
                  }
                  else {
                    /* realloc() failure leaves the previous block (if any)
                        untouched and still owned by mbev_selected.soundings;
                        report the failure once and stop growing the
                        selection rather than write through a NULL pointer
                        or silently retry the same failing allocation for
                        every remaining beam */
                    soundings_alloc_failed = true;
                    fprintf(stderr, "\nUnable to allocate memory for selected soundings - selection truncated at %d soundings\n",
                            mbev_selected.num_soundings);
                    (*showErrorDialog)("Unable to allocate memory", "for the selected soundings -",
                                       "selection has been truncated.");
                    continue;
                  }
                }

                /* same beam ids */
                mbev_selected.soundings[mbev_selected.num_soundings].ifile = ifile;
                mbev_selected.soundings[mbev_selected.num_soundings].iping = iping;
                mbev_selected.soundings[mbev_selected.num_soundings].ibeam = ibeam;
                if (ping->dualprofile && ibeam >= ping->dualprofilebeam) {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 1;
                } else {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 0;
                }
                mbev_selected.soundings[mbev_selected.num_soundings].beamflag = ping->beamflag[ibeam];
                mbev_selected.soundings[mbev_selected.num_soundings].beamflagorg = ping->beamflagorg[ibeam];
                mbev_selected.soundings[mbev_selected.num_soundings].beamcolor = ping->beamcolor[ibeam];

                /* get sounding relative to sonar */
                double beam_xtrack = ping->bathacrosstrack[ibeam];
                double beam_ltrack = ping->bathalongtrack[ibeam];
                double beam_z = ping->bath[ibeam] - ping->sensordepth;

                /* if beamforming sound speed correction to be applied */
                if (mbev_snell != 1.0) {
                  mbeditviz_snell_correction(mbev_snell, (ping->roll + rolldelta),
                                 &beam_xtrack, &beam_ltrack, &beam_z);
                }

                /* apply rotations and recalculate position */
                mbeditviz_beam_position(
                    ping->navlon, ping->navlat, mtodeglon, mtodeglat, beam_z,
                    beam_xtrack, beam_ltrack, sensordepth, rolldelta, pitchdelta,
                    heading, &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
                mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam],
                                &ping->bathx[ibeam], &ping->bathy[ibeam], &mbev_error);
                x = ping->bathx[ibeam] - mbev_selected.xorigin;
                y = ping->bathy[ibeam] - mbev_selected.yorigin;
                yy = -x * mbev_selected.cosbearing + y * mbev_selected.sinbearing;
                xx = x * mbev_selected.sinbearing + y * mbev_selected.cosbearing;

                /* get local position in selected region */
                mbev_selected.soundings[mbev_selected.num_soundings].x = xx;
                mbev_selected.soundings[mbev_selected.num_soundings].y = yy;
                mbev_selected.soundings[mbev_selected.num_soundings].z = -ping->bathcorr[ibeam];
                if (mbev_selected.num_soundings == 0) {
                  zmin = -ping->bathcorr[ibeam];
                  zmax = -ping->bathcorr[ibeam];
                }
                else {
                  zmin = MIN(zmin, -ping->bathcorr[ibeam]);
                  zmax = MAX(zmax, -ping->bathcorr[ibeam]);
                }
                mbev_selected.soundings[mbev_selected.num_soundings].a = ping->amp[ibeam];

                /* get sounding color to be used if displayed colored by topography */
                mbview_colorvalue_instance(instance,
                      mbev_selected.soundings[mbev_selected.num_soundings].z,
                      &(mbev_selected.soundings[mbev_selected.num_soundings].r),
                      &(mbev_selected.soundings[mbev_selected.num_soundings].g),
                      &(mbev_selected.soundings[mbev_selected.num_soundings].b));

                /*fprintf(stderr,"SELECTED SOUNDING: %d %d %d  %f %f  |  %d %f %f %f\n",
                ifile,iping,ibeam,ping->bathx[ibeam],ping->bathy[ibeam],
                mbev_selected.num_soundings,
                mbev_selected.soundings[mbev_selected.num_soundings].x,
                mbev_selected.soundings[mbev_selected.num_soundings].y,
                mbev_selected.soundings[mbev_selected.num_soundings].z);*/
                mbev_selected.num_soundings++;
                if (mb_beam_ok(ping->beamflag[ibeam]))
                  mbev_selected.num_soundings_unflagged++;
                else
                  mbev_selected.num_soundings_flagged++;
              }
            }
          }
        }
      }
    }

    /* get zscaling */
    mbev_selected.zscale = mbev_selected.scale;
    const double dz = zmax - zmin;
    mbev_selected.zorigin = 0.5 * (zmin + zmax);
    mbev_selected.zmin = -0.5 * dz;
    mbev_selected.zmax = 0.5 * dz;
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectarea: num_soundings:%d\n", mbev_selected.num_soundings);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
int mbeditviz_selectnav(size_t instance) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       instance:     %zu\n", instance);
  }
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_selectnav: \n");

  /* check shared data source for selected nav */
  struct mbview_shareddata_struct *mbviewshared;
  mbev_status = mbview_getsharedptr(mbev_verbose, &mbviewshared, &mbev_error);
  struct mbview_struct *mbviewdata;
  mbev_status = mbview_getdataptr(mbev_verbose, instance, &mbviewdata, &mbev_error);

  /* check if any nav is currently selected */
  if (mbev_status == MB_SUCCESS) {
    /* reset sounding count */
    mbev_selected.num_soundings = 0;
    mbev_selected.num_soundings_unflagged = 0;
    mbev_selected.num_soundings_flagged = 0;
    bool soundings_alloc_failed = false;

    /* get sounding bearing */
    mbev_selected.bearing = 90.0;
    mbev_selected.sinbearing = sin(DTR * mbev_selected.bearing);
    mbev_selected.cosbearing = cos(DTR * mbev_selected.bearing);

    /* loop over all files to get bounds */
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectnav: rollbias:%f pitchbias:%f headingbias:%f timelag:%f snell:%f\n", mbev_rollbias,
              mbev_pitchbias, mbev_headingbias, mbev_timelag, mbev_snell);
    int inavcount = 0;
    struct mbview_navpointw_struct *navpts;
    double xmin = 0.0;
    double xmax = 0.0;
    double ymin = 0.0;
    double ymax = 0.0;
    double zmin = 0.0;
    double zmax = 0.0;
    // double heading, sensordepth;
    // double rolldelta, pitchdelta;

    for (int ifile = 0; ifile < mbev_num_files; ifile++) {
      struct mbev_file_struct *file = &mbev_files[ifile];
      /* mbview nav is only added for loaded files with pings */
      if (file->load_status && file->num_pings > 0 && inavcount < mbviewshared->nnav) {
        navpts = (struct mbview_navpointw_struct *)mbviewshared->navs[inavcount].navpts;
        const int npings = MIN(file->num_pings, mbviewshared->navs[inavcount].npoints);
        for (int iping = 0; iping < npings; iping++) {
          if (navpts[iping].selected) {
            struct mbev_ping_struct *ping = &(file->pings[iping]);
            double heading;
            double sensordepth;
            double rolldelta;
            double pitchdelta;
            mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias,
                                    mbev_timelag, &heading, &sensordepth, &rolldelta, &pitchdelta);
            double mtodeglon;
            double mtodeglat;
            mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
            for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
							if (mb_beam_check_flag_usable2(ping->beamflag[ibeam])
								|| (mbviewdata->state21 && mb_beam_check_flag_multipick(ping->beamflag[ibeam]))) {
								/* allocate memory if needed */
								if (mbev_selected.num_soundings >= mbev_selected.num_soundings_alloc) {
									if (soundings_alloc_failed)
										continue;
									const int num_soundings_alloc_new = mbev_soundings_enlarged(mbev_selected.num_soundings_alloc);
									void *tmp_soundings = realloc(mbev_selected.soundings,
											num_soundings_alloc_new * sizeof(struct mb3dsoundings_sounding_struct));
									if (tmp_soundings != NULL) {
										mbev_selected.soundings = tmp_soundings;
										mbev_selected.num_soundings_alloc = num_soundings_alloc_new;
									}
									else {
										/* realloc() failure leaves the previous block (if any)
										    untouched and still owned by mbev_selected.soundings;
										    report the failure once and stop growing the
										    selection rather than write through a NULL pointer
										    or silently retry the same failing allocation for
										    every remaining beam */
										soundings_alloc_failed = true;
										fprintf(stderr, "\nUnable to allocate memory for selected soundings - selection truncated at %d soundings\n",
												mbev_selected.num_soundings);
										(*showErrorDialog)("Unable to allocate memory", "for the selected soundings -",
															"selection has been truncated.");
										continue;
									}
								}
	
								/* same beam ids */
								mbev_selected.soundings[mbev_selected.num_soundings].ifile = ifile;
								mbev_selected.soundings[mbev_selected.num_soundings].iping = iping;
								mbev_selected.soundings[mbev_selected.num_soundings].ibeam = ibeam;
                if (ping->dualprofile && ibeam >= ping->dualprofilebeam) {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 1;
                } else {
                	mbev_selected.soundings[mbev_selected.num_soundings].iprofile = 0;
                }
								mbev_selected.soundings[mbev_selected.num_soundings].beamflag = ping->beamflag[ibeam];
								mbev_selected.soundings[mbev_selected.num_soundings].beamflagorg = ping->beamflagorg[ibeam];
								mbev_selected.soundings[mbev_selected.num_soundings].beamcolor = ping->beamcolor[ibeam];
	
								/* get sounding relative to sonar */
								double beam_xtrack = ping->bathacrosstrack[ibeam];
								double beam_ltrack = ping->bathalongtrack[ibeam];
								double beam_z = ping->bath[ibeam] - ping->sensordepth;
	
								/* if beamforming sound speed correction to be applied */
								if (mbev_snell != 1.0) {
									mbeditviz_snell_correction(mbev_snell, (ping->roll + rolldelta),
																 &beam_xtrack, &beam_ltrack, &beam_z);
								}

              /* apply rotations and recalculate position */
              mbeditviz_beam_position(
                  ping->navlon, ping->navlat, mtodeglon, mtodeglat, beam_z,
                  beam_xtrack, beam_ltrack, sensordepth, rolldelta, pitchdelta,
                  heading, &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
              mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam],
                              &ping->bathx[ibeam], &ping->bathy[ibeam], &mbev_error);

              /* get local position in selected region */
              mbev_selected.soundings[mbev_selected.num_soundings].x = ping->bathx[ibeam];
              mbev_selected.soundings[mbev_selected.num_soundings].y = ping->bathy[ibeam];
              mbev_selected.soundings[mbev_selected.num_soundings].z = -ping->bathcorr[ibeam];
              if (mbev_selected.num_soundings == 0) {
                xmin = ping->bathx[ibeam];
                xmax = ping->bathx[ibeam];
                ymin = ping->bathy[ibeam];
                ymax = ping->bathy[ibeam];
                zmin = -ping->bathcorr[ibeam];
                zmax = -ping->bathcorr[ibeam];
              }
              else {
                xmin = MIN(xmin, ping->bathx[ibeam]);
                xmax = MAX(xmax, ping->bathx[ibeam]);
                ymin = MIN(ymin, ping->bathy[ibeam]);
                ymax = MAX(ymax, ping->bathy[ibeam]);
                zmin = MIN(zmin, -ping->bathcorr[ibeam]);
                zmax = MAX(zmax, -ping->bathcorr[ibeam]);
              }
              mbev_selected.soundings[mbev_selected.num_soundings].a = ping->amp[ibeam];

              /* get sounding color to be used if displayed colored by topography */
              mbview_colorvalue_instance(instance,
                    mbev_selected.soundings[mbev_selected.num_soundings].z,
                    &(mbev_selected.soundings[mbev_selected.num_soundings].r),
                    &(mbev_selected.soundings[mbev_selected.num_soundings].g),
                    &(mbev_selected.soundings[mbev_selected.num_soundings].b));

              /*fprintf(stderr,"SELECTED SOUNDING: %d %d %d  %f %f  |  %d %f %f %f\n",
              ifile,iping,ibeam,ping->bathx[ibeam],ping->bathy[ibeam],
              mbev_selected.num_soundings,
              mbev_selected.soundings[mbev_selected.num_soundings].x,
              mbev_selected.soundings[mbev_selected.num_soundings].y,
              mbev_selected.soundings[mbev_selected.num_soundings].z);*/
              mbev_selected.num_soundings++;
              if (mb_beam_ok(ping->beamflag[ibeam]))
                mbev_selected.num_soundings_unflagged++;
              else
                mbev_selected.num_soundings_flagged++;
              }
            }
          }
        }

        inavcount++;
      }
    }

    /* get origin and scaling */
    const double dx = xmax - xmin;
    const double dy = ymax - ymin;
    const double dz = zmax - zmin;
    mbev_selected.xorigin = 0.5 * (xmin + xmax);
    mbev_selected.yorigin = 0.5 * (ymin + ymax);
    mbev_selected.zorigin = 0.5 * (zmin + zmax);
    const double dxy = sqrt(dy * dy + dx * dx);
    mbev_selected.scale = dxy > 0.0 ? 2.0 / dxy : 1.0;
    mbev_selected.zscale = mbev_selected.scale;
    mbev_selected.xmin = -0.5 * dx;
    mbev_selected.xmax = 0.5 * dx;
    mbev_selected.ymin = -0.5 * dy;
    mbev_selected.ymax = 0.5 * dy;
    mbev_selected.zmin = -0.5 * dz;
    mbev_selected.zmax = 0.5 * dz;
    for (int i = 0; i < mbev_selected.num_soundings; i++) {
      mbev_selected.soundings[i].x = mbev_selected.soundings[i].x - mbev_selected.xorigin;
      mbev_selected.soundings[i].y = mbev_selected.soundings[i].y - mbev_selected.yorigin;
    }
    if (mbev_verbose > 0)
      fprintf(stderr, "mbeditviz_selectnav: num_soundings:%d\n", mbev_selected.num_soundings);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }

  return (mbev_status);
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_dismiss() {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_dismiss\n");

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
  }

  /* release the memory of the soundings */
  mbev_selected.displayed = false;
  if (mbev_selected.num_soundings_alloc > 0) {
    if (mbev_selected.soundings != NULL) {
      free(mbev_selected.soundings);
      mbev_selected.soundings = NULL;
    }
    mbev_selected.xorigin = 0.0;
    mbev_selected.yorigin = 0.0;
    mbev_selected.zorigin = 0.0;
    mbev_selected.bearing = 0.0;
    mbev_selected.xmin = 0.0;
    mbev_selected.ymin = 0.0;
    mbev_selected.zmin = 0.0;
    mbev_selected.xmax = 0.0;
    mbev_selected.ymax = 0.0;
    mbev_selected.zmax = 0.0;
    mbev_selected.sinbearing = 0.0;
    mbev_selected.cosbearing = 0.0;
    mbev_selected.scale = 0.0;
    mbev_selected.zscale = 0.0;
    mbev_selected.num_soundings = 0;
    mbev_selected.num_soundings_unflagged = 0;
    mbev_selected.num_soundings_flagged = 0;
    mbev_selected.num_soundings_alloc = 0;
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_edit(int ifile, int iping, int ibeam, char beamflag, int flush) {
  /* fprintf(stderr,"mbeditviz_mb3dsoundings_edit:%d %d %d beamflag:%d flush:%d\n",
  ifile, iping, ibeam, beamflag, flush); */

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       ifile:       %d\n", ifile);
    fprintf(stderr, "dbg2       iping:       %d\n", iping);
    fprintf(stderr, "dbg2       ibeam:       %d\n", ibeam);
    fprintf(stderr, "dbg2       beamflag:    %d\n", beamflag);
    fprintf(stderr, "dbg2       flush:       %d\n", flush);
  }

  /* apply current edit event */
  if (flush != MB3DSDG_EDIT_FLUSHPREVIOUS) {
    struct mbev_file_struct *file = &mbev_files[ifile];
    struct mbev_ping_struct *ping = &(file->pings[iping]);

    /* set esf change flag for file */
    file->esf_changed = true;

    /* check for real flag state change */
    if (mb_beam_ok(ping->beamflag[ibeam]) != mb_beam_ok(beamflag)) {
      /* apply change to grid, now or with the other soundings of the edit; with shoal bias
         always with them, because the next shoalest sounding of a cell is found at the end */
      const bool collect = mbev_collect_edits || mbev_grid.algorithm == MBEV_GRID_ALGORITHM_SHOALBIAS;
      if (!collect || !mbeditviz_collect_edit(ifile, iping, ibeam, mb_beam_ok(beamflag)))
        mbeditviz_grid_beam(file, ping, ibeam, mb_beam_ok(beamflag), true);
    }

    /* output edits if desired */
    if (mbev_mode_output == MBEV_OUTPUT_MODE_EDIT) {
      /* open esf and ess files if not already open */
      if (!file->esf_open) {
        // if too many esf files are open, close as many as needed
        if (mbev_num_esf_open >= MBEV_NUM_ESF_OPEN_MAX) {
          /* close the first open esf file found */
          for (int itfile = 0; itfile < mbev_num_files && mbev_num_esf_open >= MBEV_NUM_ESF_OPEN_MAX; itfile++) {
            struct mbev_file_struct *tfile = &mbev_files[itfile];
            if (tfile->load_status && tfile->esf_open) {
              mb_esf_close(mbev_verbose, &tfile->esf, &mbev_error);
              tfile->esf_open = false;
              mbev_num_esf_open--;
            }
          }
        }

        mbev_status = mb_esf_load(mbev_verbose, program_name, file->path, false, MBP_ESF_APPEND, file->esffile,
                                  &(file->esf), &mbev_error);
        if (mbev_status == MB_SUCCESS) {
          file->esf_open = true;
          mbev_num_esf_open++;
        }
        else {
          file->esf_open = false;
          mbev_status = MB_SUCCESS;
          mbev_error = MB_ERROR_NO_ERROR;
        }
      }

      /* save the edits to the esf stream */
      if (file->esf_open) {
        int action;
        if (mb_beam_ok(beamflag))
          action = MBP_EDIT_UNFLAG;
        else if (mb_beam_check_flag_filter2(beamflag))
          action = MBP_EDIT_FILTER;
        else if (mb_beam_check_flag_filter(beamflag))
          action = MBP_EDIT_FILTER;
        else if (!mb_beam_check_flag_unusable(beamflag))
          action = MBP_EDIT_FLAG;
        else
          action = MBP_EDIT_ZERO;
        mb_ess_save(mbev_verbose, &(file->esf), ping->time_d, ibeam + ping->multiplicity * MB_ESF_MULTIPLICITY_FACTOR,
                    action, &mbev_error);
      }
    }

    /* save new beamflag */
    ping->beamflag[ibeam] = beamflag;
  }

  /* redisplay grid if flush specified */
  if (flush != MB3DSDG_EDIT_NOFLUSH) {
    if (mbev_edits != NULL)
      mbeditviz_apply_edits(mbev_edits);
    mbview_plothigh(0);
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_info(int ifile, int iping, int ibeam, char *infostring) {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_info:%d %d %d\n", ifile, iping, ibeam);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       ifile:       %d\n", ifile);
    fprintf(stderr, "dbg2       iping:       %d\n", iping);
    fprintf(stderr, "dbg2       ibeam:       %d\n", ibeam);
  }

  /* generate info string */
  struct mbev_file_struct *file = &mbev_files[ifile];
  struct mbev_ping_struct *ping = &(file->pings[iping]);
  snprintf(infostring, sizeof(mb_path), 
          "Beam %d of %d   Ping %d of %d   File:%s\nPing Time: %4.4d/%2.2d/%2.2d %2.2d:%2.2d:%2.2d.%6.6d %f\nLon:%.6f Lat:%.6f "
          "Depth:%.3f X:%.3f L:%.3f A:%.3f",
          ibeam, ping->beams_bath, iping, file->num_pings, file->name, ping->time_i[0], ping->time_i[1], ping->time_i[2],
          ping->time_i[3], ping->time_i[4], ping->time_i[5], ping->time_i[6], ping->time_d, ping->bathlon[ibeam],
          ping->bathlat[ibeam], ping->bath[ibeam], ping->bathacrosstrack[ibeam], ping->bathalongtrack[ibeam], ping->amp[ibeam]);
  //fprintf(stderr, "\nbathcorr:%f bath:%f sensordepth:%f", ping->bathcorr[ibeam], ping->bath[ibeam], ping->sensordepth);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2       infostring: %s\n", infostring);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_bias(double rollbias, double pitchbias, double headingbias, double timelag, double snell) {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_bias:%f %f %f %f %f\n", rollbias, pitchbias, headingbias, timelag, snell);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       rollbias:    %f\n", rollbias);
    fprintf(stderr, "dbg2       pitchbias:   %f\n", pitchbias);
    fprintf(stderr, "dbg2       headingbias: %f\n", headingbias);
    fprintf(stderr, "dbg2       timelag:     %f\n", timelag);
    fprintf(stderr, "dbg2       snell:       %f\n", snell);
  }

  /* copy bias parameters */
  mbev_rollbias = rollbias;
  mbev_pitchbias = pitchbias;
  mbev_headingbias = headingbias;
  mbev_timelag = timelag;
  mbev_snell = snell;
  int ifilelast = -1;
  int ipinglast = -1;

  double zmin = 0.0;
  double zmax = 0.0;

  double heading = 0.0;
  double sensordepth = 0.0;
  double rolldelta = 0.0;
  double pitchdelta = 0.0;
  double mtodeglon = 0.0;
  double mtodeglat = 0.0;

  /* apply bias parameters */
  for (int i = 0; i < mbev_selected.num_soundings; i++) {
    const int ifile = mbev_selected.soundings[i].ifile;
    const int iping = mbev_selected.soundings[i].iping;
    const int ibeam = mbev_selected.soundings[i].ibeam;
    struct mbev_file_struct *file = &mbev_files[ifile];
    struct mbev_ping_struct *ping = &(file->pings[iping]);

    if (ifile != ifilelast || iping != ipinglast) {
      mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias,
                              mbev_timelag, &heading, &sensordepth, &rolldelta, &pitchdelta);
      mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
      ifilelast = ifile;
      ipinglast = iping;
    }

    /* get sounding relative to sonar */
    double beam_xtrack = ping->bathacrosstrack[ibeam];
    double beam_ltrack = ping->bathalongtrack[ibeam];
    double beam_z = ping->bath[ibeam] - ping->sensordepth;

    /* if beamforming sound speed correction to be applied */
    if (mbev_snell != 1.0) {
      mbeditviz_snell_correction(mbev_snell, (ping->roll + rolldelta),
                     &beam_xtrack, &beam_ltrack, &beam_z);
    }

    /* apply rotations and recalculate position */
    mbeditviz_beam_position(ping->navlon, ping->navlat, mtodeglon, mtodeglat, beam_z,
                            beam_xtrack, beam_ltrack, sensordepth, rolldelta, pitchdelta,
                            heading, &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
    mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam], &ping->bathx[ibeam],
                    &ping->bathy[ibeam], &mbev_error);
    const double x = ping->bathx[ibeam] - mbev_selected.xorigin;
    const double y = ping->bathy[ibeam] - mbev_selected.yorigin;
    const double xx = x * mbev_selected.sinbearing + y * mbev_selected.cosbearing;
    const double yy = -x * mbev_selected.cosbearing + y * mbev_selected.sinbearing;

    /* get local position in selected region */
    mbev_selected.soundings[i].x = xx;
    mbev_selected.soundings[i].y = yy;
    mbev_selected.soundings[i].z = -ping->bathcorr[ibeam];
    if (i == 0) {
      zmin = -ping->bathcorr[ibeam];
      zmax = -ping->bathcorr[ibeam];
    }
    else {
      zmin = MIN(zmin, -ping->bathcorr[ibeam]);
      zmax = MAX(zmax, -ping->bathcorr[ibeam]);
    }
  }

  /* get zscaling */
  mbev_selected.zscale = mbev_selected.scale;
  const double dz = zmax - zmin;
  mbev_selected.zorigin = 0.5 * (zmin + zmax);
  mbev_selected.zmin = -0.5 * dz;
  mbev_selected.zmax = 0.5 * dz;
  /* sounding z values stay absolute (relative to zorigin only in the
   * display), as set by the select functions, so recoloring by topography
   * and the sparse voxel filter keep working after a bias change */

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_biasapply(double rollbias, double pitchbias, double headingbias, double timelag, double snell) {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_biasapply:%f %f %f %f %f\n", rollbias, pitchbias, headingbias, timelag, snell);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       rollbias:    %f\n", rollbias);
    fprintf(stderr, "dbg2       pitchbias:   %f\n", pitchbias);
    fprintf(stderr, "dbg2       headingbias: %f\n", headingbias);
    fprintf(stderr, "dbg2       timelag:     %f\n", timelag);
    fprintf(stderr, "dbg2       snell:       %f\n", snell);
  }

  /* copy bias parameters */
  mbev_rollbias = rollbias;
  mbev_pitchbias = pitchbias;
  mbev_headingbias = headingbias;
  mbev_timelag = timelag;
  mbev_snell = snell;

  /* turn message on */
  snprintf(message, sizeof(message), "Regridding using new bias parameters %f %f %f %f %f\n", mbev_rollbias, mbev_pitchbias, mbev_headingbias,
          mbev_timelag, mbev_snell);
  (*showMessage)(message);

  // double heading, sensordepth;
  // double rolldelta, pitchdelta;
  // double mtodeglon, mtodeglat;
  // double beam_xtrack, beam_ltrack, beam_z;

  /* apply bias parameters to swath data */
  for (int ifile = 0; ifile < mbev_num_files; ifile++) {
    struct mbev_file_struct *file = &mbev_files[ifile];
    if (file->load_status) {
      for (int iping = 0; iping < file->num_pings; iping++) {
        struct mbev_ping_struct *ping = &(file->pings[iping]);
        double heading, sensordepth;
        double rolldelta, pitchdelta;
        mbeditviz_apply_biasesandtimelag(file, ping, mbev_rollbias, mbev_pitchbias, mbev_headingbias,
                                mbev_timelag, &heading, &sensordepth, &rolldelta, &pitchdelta);
        double mtodeglon, mtodeglat;
        mb_coor_scale(mbev_verbose, ping->navlat, &mtodeglon, &mtodeglat);
        for (int ibeam = 0; ibeam < ping->beams_bath; ibeam++) {
          if (!mb_beam_check_flag_unusable(ping->beamflag[ibeam])) {
            /* get sounding relative to sonar */
            double beam_xtrack = ping->bathacrosstrack[ibeam];
            double beam_ltrack = ping->bathalongtrack[ibeam];
            double beam_z = ping->bath[ibeam] - ping->sensordepth;

            /* if beamforming sound speed correction to be applied */
            if (mbev_snell != 1.0) {
              mbeditviz_snell_correction(mbev_snell, (ping->roll + rolldelta),
                             &beam_xtrack, &beam_ltrack, &beam_z);
            }

            /* apply rotations and recalculate position */
            mbeditviz_beam_position(ping->navlon, ping->navlat, mtodeglon, mtodeglat,
                        beam_z, beam_xtrack, beam_ltrack, sensordepth, rolldelta, pitchdelta, heading,
                        &(ping->bathcorr[ibeam]), &(ping->bathlon[ibeam]), &(ping->bathlat[ibeam]));
            mb_proj_forward(mbev_verbose, mbev_grid.pjptr, ping->bathlon[ibeam], ping->bathlat[ibeam],
                    &ping->bathx[ibeam], &ping->bathy[ibeam], &mbev_error);
          }
        }
      }
    }
  }

  /* recalculate grid */
  mbeditviz_make_grid();

  /* update the grid to mbview */
  mbview_updateprimarygrid(mbev_verbose, 0, mbev_grid.n_columns, mbev_grid.n_rows, mbev_grid.val, &mbev_error);
  mbview_updatesecondarygrid(mbev_verbose, 0, mbev_grid.n_columns, mbev_grid.n_rows, mbev_grid.sgm, &mbev_error);

  /* turn message of */
  (*hideMessage)();

  /* redisplay grid */
  mbview_plothigh(0);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_flagsparsevoxels(int sizemultiplier, int nsoundingthreshold)

{
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_flagsparsevoxels: sizemultiplier:%d nsoundingthreshold:%d\n", sizemultiplier,
            nsoundingthreshold);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       sizemultiplier:        %d\n", sizemultiplier);
    fprintf(stderr, "dbg2       nsoundingthreshold:    %d\n", nsoundingthreshold);
  }

  /* copy bias parameters */
  mbev_sizemultiplier = sizemultiplier;
  mbev_nsoundingthreshold = nsoundingthreshold;

  /* turn message on */
  snprintf(message, sizeof(message), "Filtering sparse (n<%d) voxels (%dXcell)", nsoundingthreshold, sizemultiplier);
  (*showMessage)(message);
  fprintf(stderr, "\nFlagging soundings in sparse voxels:\n");
  fprintf(stderr, "\tvoxel size: %d x cell size = %f meters\n", sizemultiplier, sizemultiplier * mbev_grid_cellsize);
  fprintf(stderr, "\tflag threshold: n < %d soundings within 3X3X3 voxel volume\n", nsoundingthreshold);

  /* get number of voxels */
  const double dx = sizemultiplier * mbev_grid_cellsize;
  const double dy = sizemultiplier * mbev_grid_cellsize;
  const double dz = sizemultiplier * mbev_grid_cellsize;
  int n_columns = (mbev_selected.xmax - mbev_selected.xmin) / dx;
  int n_rows = (mbev_selected.ymax - mbev_selected.ymin) / dy;
  int nz = (mbev_selected.zmax - mbev_selected.zmin) / dz;
  int cn_columns = n_columns / 10 + 1;
  int cn_rows = n_rows / 10 + 1;
  int cnz = nz / 10 + 1;
  n_columns = 10 * cn_columns;
  n_rows = 10 * cn_rows;
  nz = 10 * cnz;
  int nvoxels_occupied = 0;
  // fprintf(stderr,"Volume Bounds: %f %f  %f %f  %f %f  dxyz:%f  Dims: %d %d %d\n",
  // mbev_selected.xmin,mbev_selected.xmax,mbev_selected.ymin,mbev_selected.ymax,mbev_selected.zmin,mbev_selected.zmax,
  // dx,n_columns,n_rows,nz);

  /* allocate arrays for lists of occupied voxels */
  // fprintf(stderr,"\nArray pointers before: %p %p %p\n",ncoarsevoxels,ncoarsevoxels_alloc,coarsevoxels);
  size_t alloc_size = cn_columns * cn_rows * cnz * sizeof(int);
  // fprintf(stderr,"Alloc sizes: %zu ", alloc_size);
  int *ncoarsevoxels = NULL;
  if ((mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, alloc_size, (void **)&ncoarsevoxels, &mbev_error)) ==
      MB_SUCCESS)
    memset(ncoarsevoxels, 0, alloc_size);
  int *ncoarsevoxels_alloc = NULL;
  if (mbev_status == MB_SUCCESS
      && (mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, alloc_size, (void **)&ncoarsevoxels_alloc, &mbev_error)) ==
      MB_SUCCESS)
    memset(ncoarsevoxels_alloc, 0, alloc_size);
  alloc_size = cn_columns * cn_rows * cnz * sizeof(int *);
  // fprintf(stderr," %zu\n", alloc_size);
  int **coarsevoxels = NULL;
  if (mbev_status == MB_SUCCESS
      && (mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, alloc_size, (void **)&coarsevoxels, &mbev_error)) ==
      MB_SUCCESS)
    memset(coarsevoxels, 0, alloc_size);

  /* each list has an index: the place of each of the 10 x 10 x 10 voxels of the
   * coarse voxel in the list, counted from 1, or 0 if it is not in the list */
  alloc_size = cn_columns * cn_rows * cnz * sizeof(short *);
  short **coarseindex = NULL;
  if (mbev_status == MB_SUCCESS
      && (mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, alloc_size, (void **)&coarseindex, &mbev_error)) ==
      MB_SUCCESS)
    memset(coarseindex, 0, alloc_size);
  const int voxel_size = (mbev_nsoundingthreshold + 5);
  const int nvoxels_alloc_chunk = 10 * 10 * 2; /* figure occupied voxels likely to number about twice a horizontal slice of a coarse voxel */
  // fprintf(stderr,"Array pointers after: %p %p %p\n",ncoarsevoxels,ncoarsevoxels_alloc,coarsevoxels);

  /* loop over all soundings setting occupied voxels as needed */
  if (mbev_status == MB_SUCCESS) {
    for (int isounding = 0; isounding < mbev_selected.num_soundings && mbev_status == MB_SUCCESS; isounding++) {
      struct mb3dsoundings_sounding_struct *sounding = &mbev_selected.soundings[isounding];
      if (mb_beam_ok(sounding->beamflag)) {
        const int i = (sounding->x - mbev_selected.xmin) / dx;
        const int j = (sounding->y - mbev_selected.ymin) / dy;
        const int k = (sounding->z - mbev_selected.zorigin - mbev_selected.zmin) / dz;

        /* loop over the neighborhood (+/- 1) of the voxel containing
         * this sounding, setting occupancy for the containing voxel and
         * neighbor occupancy for the surrounding voxels */
        const int i0 = MAX(i - 1, 0);
        const int i1 = MIN(i + 1, n_columns - 1);
        const int j0 = MAX(j - 1, 0);
        const int j1 = MIN(j + 1, n_rows - 1);
        const int k0 = MAX(k - 1, 0);
        const int k1 = MIN(k + 1, nz - 1);
        for (int iii = i0; iii <= i1 && mbev_status == MB_SUCCESS; iii++) {
          for (int jjj = j0; jjj <= j1 && mbev_status == MB_SUCCESS; jjj++) {
            for (int kkk = k0; kkk <= k1 && mbev_status == MB_SUCCESS; kkk++) {
              /* is this the occupied voxel or a neighbor */
              bool occupied_voxel = i == iii && j == jjj && k == kkk;

              /* get coarse voxel of this (occupied or neighbor) voxel */
              const int ii = iii / 10;
              const int jj = jjj / 10;
              const int kk = kkk / 10;
              const int ll = ii + jj * cn_columns + kk * cn_columns * cn_rows;

              /* look for voxel already set in the appropriate coarse voxel */
              int *voxels = NULL;
              int *voxel;
              int nvoxels = ncoarsevoxels[ll];
              int nvoxels_alloc = ncoarsevoxels_alloc[ll];
              voxels = coarsevoxels[ll];

              const int iindex = iii % 10 + 10 * (jjj % 10) + 100 * (kkk % 10);
              int ivoxeluse = coarseindex[ll] != NULL ? coarseindex[ll][iindex] - 1 : -1;
              const bool found = ivoxeluse >= 0;

              /* if needed allocate more space for a new voxel to the list */
              if (!found && nvoxels_alloc <= nvoxels) {
                nvoxels_alloc += nvoxels_alloc_chunk;
                alloc_size = nvoxels_alloc * voxel_size * sizeof(int);
                mbev_status = mb_reallocd(mbev_verbose, __FILE__, __LINE__, alloc_size,
                                          (void **)&coarsevoxels[ll], &mbev_error);

                if (mbev_status == MB_SUCCESS) {
                  voxels = coarsevoxels[ll];
                  alloc_size = nvoxels_alloc_chunk * voxel_size * sizeof(int);
                  memset(&voxels[ncoarsevoxels_alloc[ll] * voxel_size], 0, alloc_size);
                  ncoarsevoxels_alloc[ll] = nvoxels_alloc;
                }

                /* a new list needs its index */
                if (mbev_status == MB_SUCCESS && coarseindex[ll] == NULL) {
                  alloc_size = 10 * 10 * 10 * sizeof(short);
                  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, alloc_size, (void **)&coarseindex[ll],
                                           &mbev_error);
                  if (mbev_status == MB_SUCCESS)
                    memset(coarseindex[ll], 0, alloc_size);
                }
              }

              /* if needed add a new voxel to the list */
              if (mbev_status == MB_SUCCESS && !found) {
                ivoxeluse = nvoxels;
                voxel = &voxels[ivoxeluse * voxel_size];
                voxel[0] = iii;
                voxel[1] = jjj;
                voxel[2] = kkk;
                voxel[3] = 0;
                voxel[4] = 0;
                nvoxels++;
                ncoarsevoxels[ll] = nvoxels;
                coarseindex[ll][iindex] = (short)nvoxels;
              }

              /* add sounding to voxel list */
              if (mbev_status == MB_SUCCESS) {
                voxel = &voxels[ivoxeluse * voxel_size];
                if (occupied_voxel) {
                  int nsoundingsinvoxel = voxel[3];
                  if (nsoundingsinvoxel < mbev_nsoundingthreshold) {
                    voxel[5 + nsoundingsinvoxel] = isounding;
                  }
                  voxel[3]++;
                  if (voxel[3] == 1)
                    nvoxels_occupied++;
                }
                else {
                  voxel[4]++;
                }
              }
              // fprintf(stderr,"Pt:%f %f %f  IJK:%d %d %d CIJK:%d %d %d LL:%d  NVOX:%d:%d Found:%d IVOXUSE:%d\n",
              // sounding->x,sounding->y,sounding->z,i,j,k,ii,jj,kk,ll,nvoxels,nvoxels_alloc,found,ivoxeluse);
            }
          }
        }
      }

      if (isounding % 100000 == 0 && isounding > 0) {
        /* update message */
        snprintf(message, sizeof(message), "Processed %d of %d soundings, %d voxels occupied", isounding, mbev_selected.num_soundings,
                (int)nvoxels_occupied);
        (*showMessage)(message);
        fprintf(stderr, "%s\n", message);
      }
    }
  }

  /* turn message on */
  snprintf(message, sizeof(message), "Filtering sparse (n<%d) voxels (%dXcell)", nsoundingthreshold, sizemultiplier);
  (*showMessage)(message);
  fprintf(stderr, "%s\n", message);

  /* loop over all coarse voxels, within each coarse voxel loop over all
   * occupied voxels and flag soundings in any that have less
   * than the minimum number of soundings */
  if (mbev_status == MB_SUCCESS) {
    /* count occupied voxels */
    int ncoarsevoxelstot = 0;
    int nvoxelstot = 0;
    for (int ll = 0; ll < cn_columns * cn_rows * cnz; ll++) {
      if (ncoarsevoxels[ll] > 0) {
        ncoarsevoxelstot++;
        int *voxels = coarsevoxels[ll];
        for (int ivoxel = 0; ivoxel < ncoarsevoxels[ll]; ivoxel++) {
          int *voxel = &voxels[ivoxel * voxel_size];
          if (voxel[3] > 0)
            nvoxelstot++;
        }
      }
    }
    fprintf(stderr, "Number of occupied coarse voxels: %10d of %10d\n", ncoarsevoxelstot, cn_columns * cn_rows * cnz);
    fprintf(stderr, "Number of occupied voxels:        %10d of %10d\n", nvoxelstot, n_columns * n_rows * nz);

    /* loop over all occupied voxels */
    int nflagged = 0;
    int nvoxels = 0;
    for (int ll = 0; ll < cn_columns * cn_rows * cnz; ll++) {
      int *voxels = coarsevoxels[ll];
      for (int ivoxel = 0; ivoxel < ncoarsevoxels[ll]; ivoxel++) {
        int *voxel = &voxels[ivoxel * voxel_size];
        if (voxel[3] > 0 && (voxel[3] + voxel[4]) < mbev_nsoundingthreshold) {
          for (int i = 0; i < voxel[3]; i++) {
            int isounding = voxel[5 + i];
            struct mb3dsoundings_sounding_struct *sounding = &mbev_selected.soundings[isounding];
            sounding->beamflag = MB_FLAG_FLAG + MB_FLAG_MANUAL;

            /* apply the flag in the primary application */
            mbeditviz_mb3dsoundings_edit(sounding->ifile, sounding->iping, sounding->ibeam, sounding->beamflag,
                                         MB3DSDG_EDIT_NOFLUSH);

            mbev_selected.num_soundings_unflagged--;
            mbev_selected.num_soundings_flagged++;
            nflagged++;
          }
          // fprintf(stderr,"Flagged %d soundings in voxel %d:%d:%d\n", voxel[3],voxel[0], voxel[1], voxel[2]);
        }
        if (voxel[3] > 0)
          nvoxels++;
        if (nvoxels % 10000 == 0) {
          /* update message */
          snprintf(message, sizeof(message), "Processed %d of %d occupied voxels, %d soundings flagged", (int)nvoxels,
                  (int)nvoxels_occupied, nflagged);
          (*showMessage)(message);
          fprintf(stderr, "%s\n", message);
        }
      }
    }

    /* flush all edit events */
    mbeditviz_mb3dsoundings_edit(0, 0, 0, MB_FLAG_NULL, MB3DSDG_EDIT_FLUSHPREVIOUS);
  }

  /* deallocate arrays */
  if (coarsevoxels != NULL && coarseindex != NULL) {
    for (int ll = 0; ll < cn_columns * cn_rows * cnz; ll++) {
      if (coarsevoxels[ll] != NULL)
        mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&coarsevoxels[ll], &mbev_error);
      if (coarseindex[ll] != NULL)
        mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&coarseindex[ll], &mbev_error);
    }
  }
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&ncoarsevoxels, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&ncoarsevoxels_alloc, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&coarsevoxels, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&coarseindex, &mbev_error);

  /* turn message of */
  (*hideMessage)();

  /* redisplay grid */
  mbview_plothigh(0);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_colorsoundings(int color) {

  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_colorsoundings:%d\n", color);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       color:       %d\n", color);
  }

  /* apply the specified color to all unflagged, currently selected soundings
      (currently selected soundings are displayed in the 3D soundings view) */
  for (int isounding = 0; isounding < mbev_selected.num_soundings; isounding++) {
    struct mb3dsoundings_sounding_struct *sounding = &mbev_selected.soundings[isounding];
    if (mb_beam_ok(sounding->beamflag)) {
      sounding->beamcolor = color;
      mbev_files[sounding->ifile].pings[sounding->iping].beamcolor[sounding->ibeam] = color;
    }
  }

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:      %d\n", mbev_error);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:%d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_optimizebiasvaluesold(int mode, double *rollbias_best, double *pitchbias_best, double *headingbias_best,
                                                double *timelag_best, double *snell_best) {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_optimizebiasvaluesold: %d\n", mode);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       mode:       %d\n", mode);
    fprintf(stderr, "dbg2       rollbias_best:       %f\n", *rollbias_best);
    fprintf(stderr, "dbg2       pitchbias_best:      %f\n", *pitchbias_best);
    fprintf(stderr, "dbg2       headingbias_best:    %f\n", *headingbias_best);
    fprintf(stderr, "dbg2       timelag_best:        %f\n", *timelag_best);
    fprintf(stderr, "dbg2       snell_best:          %f\n", *snell_best);
  }

  /* get and save initial bias values */
  // const double rollbias_org = *rollbias_best;
  // const double pitchbias_org = *pitchbias_best;
  // const double headingbias_org = *headingbias_best;
  // const double timelag_org = *timelag_best;
  // const double snell_org = *snell_best;

  /* create grid of bins to calculate variance */
  const double local_grid_dx = 2 * mbev_grid.dx;
  const double local_grid_dy = 2 * mbev_grid.dy;
  const double local_grid_xmin = mbev_selected.xmin - 0.25 * (mbev_selected.xmax - mbev_selected.xmin);
  double local_grid_xmax = mbev_selected.xmax + 0.25 * (mbev_selected.xmax - mbev_selected.xmin);
  const double local_grid_ymin = mbev_selected.ymin - 0.25 * (mbev_selected.ymax - mbev_selected.ymin);
  double local_grid_ymax = mbev_selected.ymax + 0.25 * (mbev_selected.ymax - mbev_selected.ymin);
  const int local_grid_n_columns = (local_grid_xmax - local_grid_xmin) / local_grid_dx + 1;
  const int local_grid_n_rows = (local_grid_ymax - local_grid_ymin) / local_grid_dy + 1;
  local_grid_xmax = local_grid_xmin + local_grid_n_columns * local_grid_dx;
  local_grid_ymax = local_grid_ymin + local_grid_n_rows * local_grid_dy;

  /* allocate arrays for calculating variance */
  const size_t size_double = local_grid_n_columns * local_grid_n_rows * sizeof(double);
  const size_t size_int = local_grid_n_columns * local_grid_n_rows * sizeof(int);
  double *local_grid_first = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_first, &mbev_error);
  double *local_grid_sum = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_sum, &mbev_error);
  double *local_grid_sum2 = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_sum2, &mbev_error);
  double *local_grid_variance = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_variance, &mbev_error);
  int *local_grid_num = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_int, (void **)&local_grid_num, &mbev_error);

  /* now loop over all different values of bias parameters looking for the
   * combination that minimizes the overall variance
   * - if a good set of values is found (measured by variace reduction)
   * then set the values and apply them before returning */
  fprintf(stderr,"\nMBeditviz: Optimizing Bias Parameters\n");
  fprintf(stderr,"  Number of selected soundings: %d\n", mbev_selected.num_soundings);
  if (mode == MB3DSDG_OPTIMIZEBIASVALUES_R)
    fprintf(stderr,"  Mode: Roll Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_P)
    fprintf(stderr,"  Mode: Pitch Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_H)
    fprintf(stderr,"  Mode: Heading Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_P + MB3DSDG_OPTIMIZEBIASVALUES_P)
    fprintf(stderr,"  Mode: Roll Bias and Pitch Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_P + MB3DSDG_OPTIMIZEBIASVALUES_P + MB3DSDG_OPTIMIZEBIASVALUES_H)
    fprintf(stderr,"  Mode: Roll Bias and Pitch Bias and Heading Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_T)
    fprintf(stderr,"  Mode: Time Lag\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_S)
    fprintf(stderr,"  Mode: Snell Correction\n");
  fprintf(stderr,"------------------------\n");

  /* set flag to set best total variance on first calculation */
  bool first = true;

  /* Roll bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_R) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double rollbias_start, rollbias_end, drollbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* start with coarse roll bias */
    int niterate = 11;
    rollbias_start = *rollbias_best - 5.0;
    rollbias_end = *rollbias_best + 5.0;
    drollbias = (rollbias_end - rollbias_start) / (niterate - 1);
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      rollbias = rollbias_start + i * drollbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *rollbias_best = rollbias;
        variance_total_best = variance_total;
	    
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "COARSE ROLLBIAS:    | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: r:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            rollbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", rollbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }

    /* now do fine roll bias */
    niterate = 19;
    rollbias_start = *rollbias_best - 0.9;
    rollbias_end = *rollbias_best + 0.9;
    drollbias = (rollbias_end - rollbias_start) / (niterate - 1);
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      rollbias = rollbias_start + i * drollbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *rollbias_best = rollbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE ROLLBIAS:      | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: r:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            rollbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Roll Bias:%.2f StdDev: %.3f %.3f", rollbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Pitch bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_P) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double pitchbias_start, pitchbias_end, dpitchbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* start with coarse pitch bias */
    rollbias = *rollbias_best;
    int niterate = 11;
    pitchbias_start = *pitchbias_best - 5.0;
    pitchbias_end = *pitchbias_best + 5.0;
    dpitchbias = (pitchbias_end - pitchbias_start) / (niterate - 1);
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      pitchbias = pitchbias_start + i * dpitchbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *pitchbias_best = pitchbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "COARSE PITCHBIAS:     | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: p:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            pitchbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Pitch Bias:%.2f StdDev: %.3f %.3f", pitchbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }

    /* now do fine pitch bias */
    rollbias = *rollbias_best;
    niterate = 19;
    pitchbias_start = *pitchbias_best - 0.9;
    pitchbias_end = *pitchbias_best + 0.9;
    dpitchbias = (pitchbias_end - pitchbias_start) / (niterate - 1);
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      pitchbias = pitchbias_start + i * dpitchbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *pitchbias_best = pitchbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE PITCHBIAS:     | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: p:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            pitchbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Pitch Bias:%.2f StdDev: %.3f %.3f", pitchbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Heading bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_H) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double headingbias_start, headingbias_end, dheadingbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* start with coarse heading bias */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    int niterate = 11;
    headingbias_start = *headingbias_best - 5.0;
    headingbias_end = *headingbias_best + 5.0;
    dheadingbias = (headingbias_end - headingbias_start) / (niterate - 1);
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      headingbias = headingbias_start + i * dheadingbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *headingbias_best = headingbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "COARSE HEADINGBIAS: | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: h:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            headingbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", headingbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }

    /* now do fine heading bias */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    niterate = 19;
    headingbias_start = *headingbias_best - 0.9;
    headingbias_end = *headingbias_best + 0.9;
    dheadingbias = (headingbias_end - headingbias_start) / (niterate - 1);
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      headingbias = headingbias_start + i * dheadingbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *headingbias_best = headingbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE HEADINGBIAS:   | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: h:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            headingbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Heading Bias:%.2f StdDev: %.3f %.3f", headingbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Redo roll bias if doing a combination of bias parameters */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_R && mode != MB3DSDG_OPTIMIZEBIASVALUES_R) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double rollbias_start, rollbias_end, drollbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* now do fine roll bias */
    int niterate = 19;
    rollbias_start = *rollbias_best - 0.9;
    rollbias_end = *rollbias_best + 0.9;
    drollbias = (rollbias_end - rollbias_start) / (niterate - 1);
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      rollbias = rollbias_start + i * drollbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *rollbias_best = rollbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE ROLLBIAS:      | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: r:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            rollbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Roll Bias:%.2f StdDev: %.3f %.3f", rollbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Redo pitch bias if doing a combination of bias parameters */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_P && mode != MB3DSDG_OPTIMIZEBIASVALUES_P) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double pitchbias_start, pitchbias_end, dpitchbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* now do fine pitch bias */
    rollbias = *rollbias_best;
    int niterate = 19;
    pitchbias_start = *pitchbias_best - 0.9;
    pitchbias_end = *pitchbias_best + 0.9;
    dpitchbias = (pitchbias_end - pitchbias_start) / (niterate - 1);
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      pitchbias = pitchbias_start + i * dpitchbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *pitchbias_best = pitchbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE PITCHBIAS:     | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: p:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            pitchbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Pitch Bias:%.2f StdDev: %.3f %.3f", pitchbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Redo heading bias if doing a combination of bias parameters */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_H && mode != MB3DSDG_OPTIMIZEBIASVALUES_H) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		double headingbias_start, headingbias_end, dheadingbias;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* now do fine heading bias */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    int niterate = 19;
    headingbias_start = *headingbias_best - 0.9;
    headingbias_end = *headingbias_best + 0.9;
    dheadingbias = (headingbias_end - headingbias_start) / (niterate - 1);
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      headingbias = headingbias_start + i * dheadingbias;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *headingbias_best = headingbias;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE HEADINGBIAS:   | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: h:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            headingbias, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Heading Bias:%.2f StdDev: %.3f %.3f", headingbias, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Time lag */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_T) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* start with coarse time lag */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    int niterate = 21;
          double timelag_start = *timelag_best - 1.0;
    double timelag_end = *timelag_best + 1.0;
    double dtimelag = (timelag_end - timelag_start) / (niterate - 1);
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      timelag = timelag_start + i * dtimelag;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *timelag_best = timelag;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "COARSE TIME LAG:    | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: t:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            timelag, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Time Lag:%.2f StdDev: %.3f %.3f", timelag, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }

    /* now do fine time lag */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    niterate = 19;
    timelag_start = *timelag_best - 0.09;
    timelag_end = *timelag_best + 0.09;
    dtimelag = (timelag_end - timelag_start) / (niterate - 1);
    timelag = *timelag_best;
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      timelag = timelag_start + i * dtimelag;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *timelag_best = timelag;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE TIME LAG:      | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: t:%5.2f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            timelag, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Time Lag:%.2f StdDev: %.3f %.3f", timelag, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* Snell */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_S) {
		mb_path message_string = "";
		double variance_total;
		double variance_total_best = 0.0;
		int variance_num = 0;
		double rollbias;
		double pitchbias;
		double headingbias;
		double timelag;
		double snell;
		char *marker1 = "       ";
		char *marker2 = " ******";
		char *marker = NULL;

    /* start with coarse snell */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    int niterate = 21;
    double snell_start = *snell_best - 0.1;
    double snell_end = *snell_best + 0.1;
    double dsnell = (snell_end - snell_start) / (niterate - 1);
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      snell = snell_start + i * dsnell;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *snell_best = snell;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "COARSE SNELL:       | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: s:%5.3f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            snell, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Snell correction:%.4f StdDev: %.3f %.3f", snell, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }

    /* now do fine snell */
    rollbias = *rollbias_best;
    pitchbias = *pitchbias_best;
    headingbias = *headingbias_best;
    timelag = *timelag_best;
    niterate = 19;
    snell_start = *snell_best - 0.009;
    snell_end = *snell_best + 0.009;
    dsnell = (snell_end - snell_start) / (niterate - 1);
    snell = *snell_best;
    for (int i = 0; i < niterate; i++) {
      snell = snell_start + i * dsnell;
      mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_total);
      if (variance_num > 0 && (variance_total < variance_total_best || first)) {
        first = false;
        *snell_best = snell;
        variance_total_best = variance_total;
        marker = marker2;
      }
      else
        marker = marker1;
      fprintf(stderr, "FINE SNELL:         | Best: r:%5.2f p:%5.2f h:%5.2f t:%5.2f s:%5.3f  var:%12.5f | Test: s:%5.3f  N:%d Var:%12.5f %s\n",
            *rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best, variance_total_best,
            snell, variance_num, variance_total, marker);
      snprintf(message_string, sizeof(message_string), "Optimizing biases: Snell correction:%.4f StdDev: %.3f %.3f", timelag, variance_total,
              variance_total_best);
      (*showMessage)(message_string);
    }
  }

  /* turn off message dialog */
  (*hideMessage)();

  /* deallocate arrays for calculating variance */
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_first, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum2, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_num, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_variance, &mbev_error);

  mbeditviz_mb3dsoundings_bias(*rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:              %d\n", mbev_error);
    fprintf(stderr, "dbg2       rollbias_best:      %f\n", *rollbias_best);
    fprintf(stderr, "dbg2       pitchbias_best:     %f\n", *pitchbias_best);
    fprintf(stderr, "dbg2       headingbias_best:   %f\n", *headingbias_best);
    fprintf(stderr, "dbg2       timelag_best:       %f\n", *timelag_best);
    fprintf(stderr, "dbg2       snell_best:         %f\n", *snell_best);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:        %d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_optimizebiasvalues(int mode, double *rollbias_best, double *pitchbias_best, double *headingbias_best,
                                                double *timelag_best, double *snell_best) {
  if (mbev_verbose > 0)
    fprintf(stderr, "mbeditviz_mb3dsoundings_optimizebiasvalues: %d\n", mode);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       mode:       %d\n", mode);
    fprintf(stderr, "dbg2       rollbias_best:       %f\n", *rollbias_best);
    fprintf(stderr, "dbg2       pitchbias_best:      %f\n", *pitchbias_best);
    fprintf(stderr, "dbg2       headingbias_best:    %f\n", *headingbias_best);
    fprintf(stderr, "dbg2       timelag_best:        %f\n", *timelag_best);
    fprintf(stderr, "dbg2       snell_best:          %f\n", *snell_best);
  }

  /* get and save initial bias values */
  // const double rollbias_org = *rollbias_best;
  // const double pitchbias_org = *pitchbias_best;
  // const double headingbias_org = *headingbias_best;
  // const double timelag_org = *timelag_best;
  // const double snell_org = *snell_best;

  /* create grid of bins to calculate variance */
  const double local_grid_dx = 2 * mbev_grid.dx;
  const double local_grid_dy = 2 * mbev_grid.dy;
  const double local_grid_xmin = mbev_selected.xmin - 0.25 * (mbev_selected.xmax - mbev_selected.xmin);
  double local_grid_xmax = mbev_selected.xmax + 0.25 * (mbev_selected.xmax - mbev_selected.xmin);
  const double local_grid_ymin = mbev_selected.ymin - 0.25 * (mbev_selected.ymax - mbev_selected.ymin);
  double local_grid_ymax = mbev_selected.ymax + 0.25 * (mbev_selected.ymax - mbev_selected.ymin);
  const int local_grid_n_columns = (local_grid_xmax - local_grid_xmin) / local_grid_dx + 1;
  const int local_grid_n_rows = (local_grid_ymax - local_grid_ymin) / local_grid_dy + 1;
  local_grid_xmax = local_grid_xmin + local_grid_n_columns * local_grid_dx;
  local_grid_ymax = local_grid_ymin + local_grid_n_rows * local_grid_dy;

  /* allocate arrays for calculating variance */
  const size_t size_double = local_grid_n_columns * local_grid_n_rows * sizeof(double);
  const size_t size_int = local_grid_n_columns * local_grid_n_rows * sizeof(int);
  double *local_grid_first = NULL;
  mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_first, &mbev_error);
  double *local_grid_sum = NULL;
  if (mbev_status == MB_SUCCESS)
    mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_sum, &mbev_error);
  double *local_grid_sum2 = NULL;
  if (mbev_status == MB_SUCCESS)
    mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_sum2, &mbev_error);
  double *local_grid_variance = NULL;
  if (mbev_status == MB_SUCCESS)
    mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_double, (void **)&local_grid_variance, &mbev_error);
  int *local_grid_num = NULL;
  if (mbev_status == MB_SUCCESS)
    mbev_status = mb_mallocd(mbev_verbose, __FILE__, __LINE__, size_int, (void **)&local_grid_num, &mbev_error);

  /* if any of the five allocations above failed, free whatever did
      succeed and abort the optimization rather than run the
      roll/pitch/heading/timelag/snell search loops (which memset() and
      write into these buffers via mbeditviz_mb3dsoundings_getbiasvariance)
      against partially-allocated or NULL buffers */
  if (mbev_status != MB_SUCCESS) {
    mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_first, &mbev_error);
    mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum, &mbev_error);
    mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum2, &mbev_error);
    mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_variance, &mbev_error);
    mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_num, &mbev_error);
    fprintf(stderr, "\nUnable to allocate memory for bias optimization grids - optimization aborted\n");
    (*showErrorDialog)("Unable to allocate memory", "for bias optimization grids -", "optimization aborted.");
    return;
  }

  /* now loop over all different values of bias parameters looking for the
   * combination that minimizes the overall variance
   * - if a good set of values is found (measured by variace reduction)
   * then set the values and apply them before returning */
  fprintf(stderr,"\nMBeditviz: Optimizing Bias Parameters\n");
  fprintf(stderr,"  Number of selected soundings: %d\n", mbev_selected.num_soundings);
if (mode == MB3DSDG_OPTIMIZEBIASVALUES_R)
    fprintf(stderr,"  Mode: Roll Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_P)
    fprintf(stderr,"  Mode: Pitch Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_H)
    fprintf(stderr,"  Mode: Heading Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_RP)
    fprintf(stderr,"  Mode: Roll Bias and Pitch Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_RPH)
    fprintf(stderr,"  Mode: Roll Bias and Pitch Bias and Heading Bias\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_T)
    fprintf(stderr,"  Mode: Time Lag\n");
  else if (mode == MB3DSDG_OPTIMIZEBIASVALUES_S)
    fprintf(stderr,"  Mode: Snell Correction\n");
  fprintf(stderr,"------------------------\n");

  bool first = true;
  mb_path message_string = "";
  double variance_best = 0.0;
  char *marker1 = "  ";
  char *marker2 = "**";
  char *marker = NULL;

  /* Roll bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_R) {
  	/* define starting values and initial search width */
  	double drollbias = 1.0;
  	double target_width = 0.01;
  	double rollbias = *rollbias_best;
  	double rollbias_a = *rollbias_best - drollbias;
  	double rollbias_b = *rollbias_best;
  	double rollbias_c = *rollbias_best + drollbias;
  	double pitchbias = *pitchbias_best;
    double headingbias = *headingbias_best;
    double timelag = *timelag_best;
    double snell = *snell_best;
    int variance_num = 0;
    double variance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    double variance_c = 0.0;
    bool done = false;
    
    /* look for an initial bracket of a minimum */
    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias_a,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_a);
	*rollbias_best = rollbias_a;
	variance_best = variance_a;
	marker = marker2;
	fprintf(stderr, "ROLLBIAS:    | %6.3f  N:%d StDev:%6.3f %s |\n", rollbias_a, variance_num, sqrt(variance_a), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", 
			rollbias_a, sqrt(variance_a), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias_b,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_b);
	if (variance_num > 0 && (variance_b < variance_best)) {
	  *rollbias_best = rollbias_b;
	  variance_best = variance_b;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "ROLLBIAS:    | %6.3f  N:%d StDev:%6.3f %s |\n", rollbias_b, variance_num, sqrt(variance_b), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", 
			rollbias_b, sqrt(variance_b), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias_c,
          pitchbias, headingbias, timelag, snell, &variance_num, &variance_c);
	if (variance_num > 0 && (variance_c < variance_best)) {
	  *rollbias_best = rollbias_c;
	  variance_best = variance_c;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "ROLLBIAS:    | %6.3f  N:%d StDev:%6.3f %s |\n", rollbias_c, variance_num, sqrt(variance_c), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", rollbias_c, variance_c,
			variance_best);
	(*showMessage)(message_string);

    if (variance_num > 0) {
      int niter = 0;
      if (variance_a > variance_b && variance_b < variance_c) {
      	done = true;
      }
      while (!done) {
        if (variance_a < variance_b) {
          rollbias_c = rollbias_b;
          variance_c = variance_b;
          rollbias_b = rollbias_a;
          variance_b = variance_a;
          rollbias_a = rollbias_b - drollbias;
		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias_a,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance_a);
		  rollbias = rollbias_a;
		  variance = variance_a;
		  if (variance_num > 0 && (variance_a < variance_best)) {
			*rollbias_best = rollbias_a;
			variance_best = variance_a;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
        else { // variance_b > variance_c
          rollbias_a = rollbias_b;
          variance_a = variance_b;
          rollbias_b = rollbias_c;
          variance_b = variance_c;
          rollbias_c = rollbias_b + drollbias;
 		  	mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias_c,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance_c);
		  rollbias = rollbias_c;
		  variance = variance_c;
		  if (variance_num > 0 && (variance_c < variance_best)) {
				*rollbias_best = rollbias_c;
				variance_best = variance_c;
				marker = marker2;
		  }
		  else
				marker = marker1;
      }
		fprintf(stderr, "ROLLBIAS:    | %6.3f  N:%d StDev:%6.3f %s | R: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n", 
				rollbias, variance_num, sqrt(variance), marker, 
				rollbias_a, rollbias_b, rollbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", 
		  			rollbias, sqrt(variance), sqrt(variance_best));
        if (variance_a > variance_b && variance_b < variance_c) {
      	  done = true;
        }

        /* give up expanding if there is no valid variance or no minimum can be
         * bracketed (e.g. constant or zero variance) */
        niter++;
        if (variance_num <= 0 || (variance_a == variance_b && variance_b == variance_c)
            || niter >= MBEV_BIAS_ITERATION_MAX) {
          done = true;
        }
      }

	  /* Now iterate on reducing the bracket size */
	  done = (variance_num <= 0);
	  niter = 0;
	  while (!done) {
	  	if (variance_a > variance_c) {
	  	  rollbias = rollbias_a + GOLDEN_MEAN_LARGE * (rollbias_b - rollbias_a);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*rollbias_best = rollbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    rollbias_c = rollbias_b;
		    variance_c = variance_b;
		    rollbias_b = rollbias;
		    variance_b = variance;
		  }
		  else {
		    rollbias_a = rollbias;
		    variance_a = variance;
		  }
	  	}
	  	else {
	  	  rollbias = rollbias_b + GOLDEN_MEAN_SMALL * (rollbias_c - rollbias_b);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*rollbias_best = rollbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    rollbias_a = rollbias_b;
		    variance_a = variance_b;
		    rollbias_b = rollbias;
		    variance_b = variance;
		  }
		  else {
		    rollbias_c = rollbias;
		    variance_c = variance;
		  }
	  	}
		fprintf(stderr, "ROLLBIAS:    | %6.3f  N:%d StDev:%6.3f %s | R: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n",
				rollbias, variance_num, sqrt(variance), marker, 
				rollbias_a, rollbias_b, rollbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Roll Bias:%.2f StdDev: %.3f %.3f", 
		  			rollbias, sqrt(variance), sqrt(variance_best));
		(*showMessage)(message_string);
	  	niter++;
	  	if (rollbias_c - rollbias_a < target_width || variance_num <= 0 || niter >= MBEV_BIAS_ITERATION_MAX) {
	  	  done = true;
	  	}
	  }
	}
  fprintf(stderr, "------------------------\n");
  fprintf(stderr, " Best: H:%5.2f R:%5.2f P:%5.2f T:%6.3f S:%6.3f  StDev:%6.3f\n",
  					*headingbias_best, *rollbias_best, *pitchbias_best, *timelag_best, *snell_best, sqrt(variance_best));
  fprintf(stderr, "------------------------\n");
  }

  /* Pitch bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_P) {
  	/* define starting values and initial search width */
  	double dpitchbias = 1.0;
  	double target_width = 0.01;
  	double rollbias = *rollbias_best;
    double pitchbias = *pitchbias_best;
  	double pitchbias_a = *pitchbias_best - dpitchbias;
  	double pitchbias_b = *pitchbias_best;
  	double pitchbias_c = *pitchbias_best + dpitchbias;
    double headingbias = *headingbias_best;
    double timelag = *timelag_best;
    double snell = *snell_best;
    int variance_num = 0;
    double variance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    double variance_c = 0.0;
    bool done = false;
    
    /* look for an initial bracket of a minimum */
    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias_a, headingbias, timelag, snell, &variance_num, &variance_a);
	*pitchbias_best = pitchbias_a;
	variance_best = variance_a;
	marker = marker2;
	fprintf(stderr, "PITCHBIAS:   | %6.3f  N:%d StDev:%6.3f %s |\n", pitchbias_a, variance_num, sqrt(variance_a), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Pitch Bias:%.2f StdDev: %.3f %.3f", 
			pitchbias_a, sqrt(variance_a), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias_b, headingbias, timelag, snell, &variance_num, &variance_b);
	if (variance_num > 0 && (variance_b < variance_best)) {
	  *pitchbias_best = pitchbias_b;
	  variance_best = variance_b;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "PITCHBIAS:   | %6.3f  N:%d StDev:%6.3f %s |\n", pitchbias_b, variance_num, sqrt(variance_b), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Pitch Bias:%.2f StdDev: %.3f %.3f", 
			pitchbias_b, sqrt(variance_b), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias_c, headingbias, timelag, snell, &variance_num, &variance_c);
	if (variance_num > 0 && (variance_c < variance_best)) {
	  *pitchbias_best = pitchbias_c;
	  variance_best = variance_c;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "PITCHBIAS:   | %6.3f  N:%d StDev:%6.3f %s |\n", pitchbias_c, variance_num, sqrt(variance_c), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Pitch Bias:%.2f StdDev: %.3f %.3f", 
			pitchbias_c, sqrt(variance_c), sqrt(variance_best));
	(*showMessage)(message_string);

    if (variance_num > 0) {
      int niter = 0;
      if (variance_a > variance_b && variance_b < variance_c) {
      	done = true;
      }
      while (!done) {
        if (variance_a < variance_b) {
          pitchbias_c = pitchbias_b;
          variance_c = variance_b;
          pitchbias_b = pitchbias_a;
          variance_b = variance_a;
          pitchbias_a = pitchbias_b - dpitchbias;
		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias_a, headingbias, timelag, snell, &variance_num, &variance_a);
		  pitchbias = pitchbias_a;
		  variance = variance_a;
		  if (variance_num > 0 && (variance_a < variance_best)) {
			*pitchbias_best = pitchbias_a;
			variance_best = variance_a;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
        else { // variance_b > variance_c
          pitchbias_a = pitchbias_b;
          variance_a = variance_b;
          pitchbias_b = pitchbias_c;
          variance_b = variance_c;
          pitchbias_c = pitchbias_b + dpitchbias;
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias_c, headingbias, timelag, snell, &variance_num, &variance_c);
		  pitchbias = pitchbias_c;
		  variance = variance_c;
		  if (variance_num > 0 && (variance_c < variance_best)) {
			*pitchbias_best = pitchbias_c;
			variance_best = variance_c;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
		fprintf(stderr, "PITCHBIAS:   | %6.3f  N:%d StDev:%6.3f %s | P: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n", 
				pitchbias, variance_num, sqrt(variance), marker, 
				pitchbias_a, pitchbias_b, pitchbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Pitch Bias:%.2f StdDev: %.3f %.3f", 
		  			pitchbias, sqrt(variance), sqrt(variance_best));
        if (variance_a > variance_b && variance_b < variance_c) {
      	  done = true;
        }

        /* give up expanding if there is no valid variance or no minimum can be
         * bracketed (e.g. constant or zero variance) */
        niter++;
        if (variance_num <= 0 || (variance_a == variance_b && variance_b == variance_c)
            || niter >= MBEV_BIAS_ITERATION_MAX) {
          done = true;
        }
      }

	  /* Now iterate on reducing the bracket size */
	  done = (variance_num <= 0);
	  niter = 0;
	  while (!done) {
	  	if (variance_a > variance_c) {
	  	  pitchbias = pitchbias_a + GOLDEN_MEAN_LARGE * (pitchbias_b - pitchbias_a);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*pitchbias_best = pitchbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    pitchbias_c = pitchbias_b;
		    variance_c = variance_b;
		    pitchbias_b = pitchbias;
		    variance_b = variance;
		  }
		  else {
		    pitchbias_a = pitchbias;
		    variance_a = variance;
		  }
	  	}
	  	else {
	  	  pitchbias = pitchbias_b + GOLDEN_MEAN_SMALL * (pitchbias_c - pitchbias_b);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*pitchbias_best = pitchbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    pitchbias_a = pitchbias_b;
		    variance_a = variance_b;
		    pitchbias_b = pitchbias;
		    variance_b = variance;
		  }
		  else {
		    pitchbias_c = pitchbias;
		    variance_c = variance;
		  }
	  	}
		fprintf(stderr, "PITCHBIAS:   | %6.3f  N:%d StDev:%6.3f %s | P: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n",
				pitchbias, variance_num, sqrt(variance), marker, 
				pitchbias_a, pitchbias_b, pitchbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Pitch Bias:%.2f StdDev: %.3f %.3f", 
		  			pitchbias, sqrt(variance), sqrt(variance_best));
		(*showMessage)(message_string);
	  	niter++;
	  	if (pitchbias_c - pitchbias_a < target_width || variance_num <= 0 || niter >= MBEV_BIAS_ITERATION_MAX) {
	  	  done = true;
	  	}
	  }
	}
  fprintf(stderr, "------------------------\n");
  fprintf(stderr, " Best: H:%5.2f R:%5.2f P:%5.2f T:%6.3f S:%6.3f  StDev:%6.3f\n",
  					*headingbias_best, *rollbias_best, *pitchbias_best, *timelag_best, *snell_best, sqrt(variance_best));
  fprintf(stderr, "------------------------\n");
  }

  /* Heading bias */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_H) {
  	/* define starting values and initial search width */
  	double rollbias = *rollbias_best;
    double pitchbias = *pitchbias_best;
  	double dheadingbias = 1.0;
  	double target_width = 0.05;
  	double headingbias = *headingbias_best;
  	double headingbias_a = *headingbias_best - dheadingbias;
  	double headingbias_b = *headingbias_best;
  	double headingbias_c = *headingbias_best + dheadingbias;
    double timelag = *timelag_best;
    double snell = *snell_best;
    int variance_num = 0;
    double variance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    double variance_c = 0.0;
    bool done = false;
        
    /* look for an initial bracket of a minimum */
    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias_a, timelag, snell, &variance_num, &variance_a);
	*headingbias_best = headingbias_a;
	variance_best = variance_a;
	marker = marker2;
	fprintf(stderr, "HEADINGBIAS: | %6.3f  N:%d StDev:%6.3f %s |\n", headingbias_a, variance_num, sqrt(variance_a), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", 
			headingbias_a, sqrt(variance_a), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias_b, timelag, snell, &variance_num, &variance_b);
	if (variance_num > 0 && (variance_b < variance_best)) {
	  *headingbias_best = headingbias_b;
	  variance_best = variance_b;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "HEADINGBIAS: | %6.3f  N:%d StDev:%6.3f %s |\n", headingbias_b, variance_num, sqrt(variance_b), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", 
			headingbias_b, sqrt(variance_b), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias_c, timelag, snell, &variance_num, &variance_c);
	if (variance_num > 0 && (variance_c < variance_best)) {
	  *headingbias_best = headingbias_c;
	  variance_best = variance_c;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "HEADINGBIAS: | %6.3f  N:%d StDev:%6.3f %s |\n", headingbias_c, variance_num, sqrt(variance_c), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", 
			headingbias_c, sqrt(variance_c), sqrt(variance_best));
	(*showMessage)(message_string);

    if (variance_num > 0) {
      int niter = 0;
      if (variance_a > variance_b && variance_b < variance_c) {
      	done = true;
      }
      while (!done) {
        if (variance_a < variance_b) {
          headingbias_c = headingbias_b;
          variance_c = variance_b;
          headingbias_b = headingbias_a;
          variance_b = variance_a;
          headingbias_a = headingbias_b - dheadingbias;
		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias_a, timelag, snell, &variance_num, &variance_a);
		  headingbias = headingbias_a;
		  variance = variance_a;
		  if (variance_num > 0 && (variance_a < variance_best)) {
			*headingbias_best = headingbias_a;
			variance_best = variance_a;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
        else { // variance_b > variance_c
          headingbias_a = headingbias_b;
          variance_a = variance_b;
          headingbias_b = headingbias_c;
          variance_b = variance_c;
          headingbias_c = headingbias_b + dheadingbias;
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias_c, timelag, snell, &variance_num, &variance_c);
		  headingbias = headingbias_c;
		  variance = variance_c;
		  if (variance_num > 0 && (variance_c < variance_best)) {
			*headingbias_best = headingbias_c;
			variance_best = variance_c;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
		fprintf(stderr, "HEADINGBIAS: | %6.3f  N:%d StDev:%6.3f %s | H: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n", 
				headingbias, variance_num, sqrt(variance), marker, 
				headingbias_a, headingbias_b, headingbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", 
		  			headingbias, sqrt(variance), sqrt(variance_best));
        if (variance_a > variance_b && variance_b < variance_c) {
      	  done = true;
        }

        /* give up expanding if there is no valid variance or no minimum can be
         * bracketed (e.g. constant or zero variance) */
        niter++;
        if (variance_num <= 0 || (variance_a == variance_b && variance_b == variance_c)
            || niter >= MBEV_BIAS_ITERATION_MAX) {
          done = true;
        }
      }

	  /* Now iterate on reducing the bracket size */
	  done = (variance_num <= 0);
	  niter = 0;
	  while (!done) {
	  	if (variance_a > variance_c) {
	  	  headingbias = headingbias_a + GOLDEN_MEAN_LARGE * (headingbias_b - headingbias_a);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*headingbias_best = headingbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    headingbias_c = headingbias_b;
		    variance_c = variance_b;
		    headingbias_b = headingbias;
		    variance_b = variance;
		  }
		  else {
		    headingbias_a = headingbias;
		    variance_a = variance;
		  }
	  	}
	  	else {
	  	  headingbias = headingbias_b + GOLDEN_MEAN_SMALL * (headingbias_c - headingbias_b);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
				pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*headingbias_best = headingbias;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    headingbias_a = headingbias_b;
		    variance_a = variance_b;
		    headingbias_b = headingbias;
		    variance_b = variance;
		  }
		  else {
		    headingbias_c = headingbias;
		    variance_c = variance;
		  }
	  	}
		fprintf(stderr, "HEADINGBIAS: | %6.3f  N:%d StDev:%6.3f %s | h: < %5.3f %5.3f %5.3f > | stdev: < %6.3f  %6.3f %6.3f > |\n",
				headingbias, variance_num, sqrt(variance), marker, 
				headingbias_a, headingbias_b, headingbias_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Heading Bias:%.2f StdDev: %.3f %.3f", 
		  			headingbias, sqrt(variance), sqrt(variance_best));
		(*showMessage)(message_string);
	  	niter++;
	  	if (headingbias_c - headingbias_a < target_width || variance_num <= 0 || niter >= MBEV_BIAS_ITERATION_MAX) {
	  	  done = true;
	  	}
	  }
	}
  fprintf(stderr, "------------------------\n");
  fprintf(stderr, " Best: H:%5.2f R:%5.2f P:%5.2f T:%6.3f S:%6.3f  StDev:%6.3f\n",
  					*headingbias_best, *rollbias_best, *pitchbias_best, *timelag_best, *snell_best, sqrt(variance_best));
  fprintf(stderr, "------------------------\n");
  }

  /* Time Lag */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_T) {
  	/* define starting values and initial search width */
  	double rollbias = *rollbias_best;
    double pitchbias = *pitchbias_best;
  	double headingbias = *headingbias_best;
  	double dtimelag = 1.0;
  	double target_width = 0.05;
  	double timelag_a = *timelag_best - dtimelag;
  	double timelag_b = *timelag_best;
  	double timelag_c = *timelag_best + dtimelag;
    double timelag = *timelag_best;
    double snell = *snell_best;
    int variance_num = 0;
    double variance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    double variance_c = 0.0;
    bool done = false;
    
    /* look for an initial bracket of a minimum */
    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag_a, snell, &variance_num, &variance_a);
	*timelag_best = timelag_a;
	variance_best = variance_a;
	marker = marker2;
	fprintf(stderr, "TIMELAG:     | %6.3f  N:%d StDev:%6.3f %s |\n", timelag_a, variance_num, sqrt(variance_a), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Time Lag:%.2f StdDev: %.3f %.3f", 
			timelag_a, sqrt(variance_a), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag_b, snell, &variance_num, &variance_b);
	if (variance_num > 0 && (variance_b < variance_best)) {
	  *timelag_best = timelag_b;
	  variance_best = variance_b;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "TIMELAG:     | %6.3f  N:%d StDev:%6.3f %s |\n", timelag_b, variance_num, sqrt(variance_b), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Time Lag:%.2f StdDev: %.3f %.3f", 
			timelag_b, sqrt(variance_b), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag_c, snell, &variance_num, &variance_c);
	if (variance_num > 0 && (variance_c < variance_best)) {
	  *timelag_best = timelag_c;
	  variance_best = variance_c;
	}
	else
	  marker = marker1;
	fprintf(stderr, "TIMELAG:     | %6.3f  N:%d StDev:%6.3f %s |\n", timelag_c, variance_num, sqrt(variance_c), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Time Lag:%.2f StdDev: %.3f %.3f", 
			timelag_c, sqrt(variance_c), sqrt(variance_best));
	(*showMessage)(message_string);

    if (variance_num > 0) {
      int niter = 0;
      if (variance_a > variance_b && variance_b < variance_c) {
      	done = true;
      }
      while (!done) {
        if (variance_a < variance_b) {
          timelag_c = timelag_b;
          variance_c = variance_b;
          timelag_b = timelag_a;
          variance_b = variance_a;
          timelag_a = timelag_b - dtimelag;
		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag_a, snell, &variance_num, &variance_a);
		  timelag = timelag_a;
		  variance = variance_a;
		  if (variance_num > 0 && (variance_a < variance_best)) {
			*timelag_best = timelag_a;
			variance_best = variance_a;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
        else { // variance_b > variance_c
          timelag_a = timelag_b;
          variance_a = variance_b;
          timelag_b = timelag_c;
          variance_b = variance_c;
          timelag_c = timelag_b + dtimelag;
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag_c, snell, &variance_num, &variance_c);
		  timelag = timelag_c;
		  variance = variance_c;
		  if (variance_num > 0 && (variance_c < variance_best)) {
			*timelag_best = timelag_c;
			variance_best = variance_c;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
		fprintf(stderr, "TIMELAG:     | %6.3f  N:%d StDev:%6.3f %s | T: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n", 
				timelag, variance_num, sqrt(variance), marker, 
				timelag_a, timelag_b, timelag_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Time Lag:%.2f StdDev: %.3f %.3f", 
		  			timelag, sqrt(variance), sqrt(variance_best));
        if (variance_a > variance_b && variance_b < variance_c) {
      	  done = true;
        }

        /* give up expanding if there is no valid variance or no minimum can be
         * bracketed (e.g. constant or zero variance) */
        niter++;
        if (variance_num <= 0 || (variance_a == variance_b && variance_b == variance_c)
            || niter >= MBEV_BIAS_ITERATION_MAX) {
          done = true;
        }
      }

	  /* Now iterate on reducing the bracket size */
	  done = (variance_num <= 0);
	  niter = 0;
	  while (!done) {
	  	if (variance_a > variance_c) {
	  	  timelag = timelag_a + GOLDEN_MEAN_LARGE * (timelag_b - timelag_a);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*timelag_best = timelag;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    timelag_c = timelag_b;
		    variance_c = variance_b;
		    timelag_b = timelag;
		    variance_b = variance;
		  }
		  else {
		    timelag_a = timelag;
		    variance_a = variance;
		  }
	  	}
	  	else {
	  	  timelag = timelag_b + GOLDEN_MEAN_SMALL * (timelag_c - timelag_b);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*timelag_best = timelag;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    timelag_a = timelag_b;
		    variance_a = variance_b;
		    timelag_b = timelag;
		    variance_b = variance;
		  }
		  else {
		    timelag_c = timelag;
		    variance_c = variance;
		  }
	  	}
		fprintf(stderr, "TIMELAG:     | %6.3f  N:%d StDev:%6.3f %s | T: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n",
				timelag, variance_num, sqrt(variance), marker, 
				timelag_a, timelag_b, timelag_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Time Lag:%.2f StdDev: %.3f %.3f", 
		  			timelag, sqrt(variance), sqrt(variance_best));
		(*showMessage)(message_string);
	  	niter++;
	  	if (timelag_c - timelag_a < target_width || variance_num <= 0 || niter >= MBEV_BIAS_ITERATION_MAX) {
	  	  done = true;
	  	}
	  }
	}
  fprintf(stderr, "------------------------\n");
  fprintf(stderr, " Best: H:%5.2f R:%5.2f P:%5.2f T:%6.3f S:%6.3f  StDev:%6.3f\n",
  					*headingbias_best, *rollbias_best, *pitchbias_best, *timelag_best, *snell_best, sqrt(variance_best));
  fprintf(stderr, "------------------------\n");
  }

  /* Snell */
  if (mode & MB3DSDG_OPTIMIZEBIASVALUES_S) {
  	/* define starting values and initial search width */
  	double rollbias = *rollbias_best;
    double pitchbias = *pitchbias_best;
  	double headingbias = *headingbias_best;
    double timelag = *timelag_best;
  	double dsnell = 0.01;
  	double target_width = 0.001;
  	double snell_a = *snell_best - dsnell;
  	double snell_b = *snell_best;
  	double snell_c = *snell_best + dsnell;
    double snell = *snell_best;
    int variance_num = 0;
    double variance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    double variance_c = 0.0;
    bool done = false;
    
    /* look for an initial bracket of a minimum */
    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell_a, &variance_num, &variance_a);
	*snell_best = snell_a;
	variance_best = variance_a;
	marker = marker2;
	fprintf(stderr, "SNELL:       | %6.3f  N:%d StDev:%6.3f %s |\n", snell_a, variance_num, sqrt(variance_a), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Snell Factor:%.2f StdDev: %.3f %.3f", 
			snell_a, sqrt(variance_a), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell_b, &variance_num, &variance_b);
	if (variance_num > 0 && (variance_b < variance_best)) {
	  *snell_best = snell_b;
	  variance_best = variance_b;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "SNELL:       | %6.3f  N:%d StDev:%6.3f %s |\n", snell_b, variance_num, sqrt(variance_b), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Snell Factor:%.2f StdDev: %.3f %.3f", 
			snell_b, sqrt(variance_b), sqrt(variance_best));
	(*showMessage)(message_string);

    mbeditviz_mb3dsoundings_getbiasvariance(
          local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
          local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          pitchbias, headingbias, timelag, snell_c, &variance_num, &variance_c);
	if (variance_num > 0 && (variance_c < variance_best)) {
	  *snell_best = snell_c;
	  variance_best = variance_c;
	  marker = marker2;
	}
	else
	  marker = marker1;
	fprintf(stderr, "SNELL:       | %6.3f  N:%d StDev:%6.3f %s |\n", snell_c, variance_num, sqrt(variance_c), marker);
	snprintf(message_string, sizeof(message_string), "Optimizing Snell Factor:%.2f StdDev: %.3f %.3f", 
			snell_c, sqrt(variance_c), sqrt(variance_best));
	(*showMessage)(message_string);

    if (variance_num > 0) {
      int niter = 0;
      if (variance_a > variance_b && variance_b < variance_c) {
      	done = true;
      }
      while (!done) {
        if (variance_a < variance_b) {
          snell_c = snell_b;
          variance_c = variance_b;
          snell_b = snell_a;
          variance_b = variance_a;
          snell_a = snell_b - dsnell;
		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell_a, &variance_num, &variance_a);
		  snell = snell_a;
		  variance = variance_a;
		  if (variance_num > 0 && (variance_a < variance_best)) {
			*snell_best = snell_a;
			variance_best = variance_a;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
        else { // variance_b > variance_c
          snell_a = snell_b;
          variance_a = variance_b;
          snell_b = snell_c;
          variance_b = variance_c;
          snell_c = snell_b + dsnell;
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell_c, &variance_num, &variance_c);
		  snell = snell_c;
		  variance = variance_c;
		  if (variance_num > 0 && (variance_c < variance_best)) {
			*snell_best = snell_c;
			variance_best = variance_c;
			marker = marker2;
		  }
		  else
			marker = marker1;
        }
		fprintf(stderr, "SNELL:       | %6.3f  N:%d StDev:%6.3f %s | S: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n", 
				snell, variance_num, sqrt(variance), marker, 
				snell_a, snell_b, snell_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Snell Factor:%.2f StdDev: %.3f %.3f", 
		  			snell, sqrt(variance), sqrt(variance_best));
        if (variance_a > variance_b && variance_b < variance_c) {
      	  done = true;
        }

        /* give up expanding if there is no valid variance or no minimum can be
         * bracketed (e.g. constant or zero variance) */
        niter++;
        if (variance_num <= 0 || (variance_a == variance_b && variance_b == variance_c)
            || niter >= MBEV_BIAS_ITERATION_MAX) {
          done = true;
        }
      }

	  /* Now iterate on reducing the bracket size */
	  done = (variance_num <= 0);
	  niter = 0;
	  while (!done) {
	  	if (variance_a > variance_c) {
	  	  snell = snell_a + GOLDEN_MEAN_LARGE * (snell_b - snell_a);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*snell_best = snell;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    snell_c = snell_b;
		    variance_c = variance_b;
		    snell_b = snell;
		    variance_b = variance;
		  }
		  else {
		    snell_a = snell;
		    variance_a = variance;
		  }
	  	}
	  	else {
	  	  snell = snell_b + GOLDEN_MEAN_SMALL * (snell_c - snell_b);
 		  mbeditviz_mb3dsoundings_getbiasvariance(
				local_grid_xmin, local_grid_xmax, local_grid_ymin, local_grid_ymax, local_grid_n_columns, local_grid_n_rows, local_grid_dx,
				local_grid_dy, local_grid_first, local_grid_sum, local_grid_sum2, local_grid_variance, local_grid_num, rollbias,
          		pitchbias, headingbias, timelag, snell, &variance_num, &variance);
		  if (variance_num > 0 && (variance < variance_best)) {
			*snell_best = snell;
			variance_best = variance;
			marker = marker2;
		  }
		  else
			marker = marker1;
		  if (variance < variance_b) {
		    snell_a = snell_b;
		    variance_a = variance_b;
		    snell_b = snell;
		    variance_b = variance;
		  }
		  else {
		    snell_c = snell;
		    variance_c = variance;
		  }
	  	}
		fprintf(stderr, "SNELL:       | %6.3f  N:%d StDev:%6.3f %s | S: < %6.3f %6.3f %6.3f > | StDev: < %6.3f  %6.3f %6.3f > |\n",
				snell, variance_num, sqrt(variance), marker, 
				snell_a, snell_b, snell_c, 
				sqrt(variance_a), sqrt(variance_b), sqrt(variance_c));
		snprintf(message_string, sizeof(message_string), "Optimizing Snell Factor:%.2f StdDev: %.3f %.3f", 
		  			snell, sqrt(variance), sqrt(variance_best));
		(*showMessage)(message_string);
	  	niter++;
	  	if (snell_c - snell_a < target_width || variance_num <= 0 || niter >= MBEV_BIAS_ITERATION_MAX) {
	  	  done = true;
	  	}
	  }
	}
  fprintf(stderr, "------------------------\n");
  fprintf(stderr, " Best: H:%5.2f R:%5.2f P:%5.2f T:%6.3f S:%6.3f  StDev:%6.3f\n",
  					*headingbias_best, *rollbias_best, *pitchbias_best, *timelag_best, *snell_best, sqrt(variance_best));
  fprintf(stderr, "------------------------\n");
  }

  /* turn off message dialog */
  (*hideMessage)();

  /* deallocate arrays for calculating variance */
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_first, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_sum2, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_num, &mbev_error);
  mbev_status = mb_freed(mbev_verbose, __FILE__, __LINE__, (void **)&local_grid_variance, &mbev_error);

  mbeditviz_mb3dsoundings_bias(*rollbias_best, *pitchbias_best, *headingbias_best, *timelag_best, *snell_best);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:              %d\n", mbev_error);
    fprintf(stderr, "dbg2       rollbias_best:      %f\n", *rollbias_best);
    fprintf(stderr, "dbg2       pitchbias_best:     %f\n", *pitchbias_best);
    fprintf(stderr, "dbg2       headingbias_best:   %f\n", *headingbias_best);
    fprintf(stderr, "dbg2       timelag_best:       %f\n", *timelag_best);
    fprintf(stderr, "dbg2       snell_best:         %f\n", *snell_best);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:        %d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
void mbeditviz_mb3dsoundings_getbiasvariance(double local_grid_xmin, double local_grid_xmax, double local_grid_ymin,
                                             double local_grid_ymax, int local_grid_n_columns, int local_grid_n_rows, double local_grid_dx,
                                             double local_grid_dy, double *local_grid_first, double *local_grid_sum,
                                             double *local_grid_sum2, double *local_grid_variance, int *local_grid_num,
                                             double rollbias, double pitchbias, double headingbias, double timelag, double snell,
                                             int *variance_num, double *variance_total) {
  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  Function <%s> called\n", __func__);
    fprintf(stderr, "dbg2  Input arguments:\n");
    fprintf(stderr, "dbg2       local_grid_xmin:     %f\n", local_grid_xmin);
    fprintf(stderr, "dbg2       local_grid_xmax:     %f\n", local_grid_xmax);
    fprintf(stderr, "dbg2       local_grid_ymin:     %f\n", local_grid_ymin);
    fprintf(stderr, "dbg2       local_grid_ymax:     %f\n", local_grid_ymax);
    fprintf(stderr, "dbg2       local_grid_n_columns:       %d\n", local_grid_n_columns);
    fprintf(stderr, "dbg2       local_grid_n_rows:       %d\n", local_grid_n_rows);
    fprintf(stderr, "dbg2       local_grid_dx:       %f\n", local_grid_dx);
    fprintf(stderr, "dbg2       local_grid_dy:       %f\n", local_grid_dy);
    fprintf(stderr, "dbg2       local_grid_first:    %p\n", local_grid_first);
    fprintf(stderr, "dbg2       local_grid_sum:      %p\n", local_grid_sum);
    fprintf(stderr, "dbg2       local_grid_sum2:     %p\n", local_grid_sum2);
    fprintf(stderr, "dbg2       local_grid_variance: %p\n", local_grid_variance);
    fprintf(stderr, "dbg2       local_grid_num:      %p\n", local_grid_num);
    fprintf(stderr, "dbg2       rollbias:            %f\n", rollbias);
    fprintf(stderr, "dbg2       pitchbias:           %f\n", pitchbias);
    fprintf(stderr, "dbg2       headingbias:         %f\n", headingbias);
    fprintf(stderr, "dbg2       timelag:             %f\n", timelag);
    fprintf(stderr, "dbg2       snell:               %f\n", snell);
  }

  /* apply the current bias parameters to the selected soundings */
  mbeditviz_mb3dsoundings_bias(rollbias, pitchbias, headingbias, timelag, snell);

  /* initialize variance */
  *variance_total = 0.0;
  *variance_num = 0;
  const size_t size_double = local_grid_n_columns * local_grid_n_rows * sizeof(double);
  const size_t size_int = local_grid_n_columns * local_grid_n_rows * sizeof(int);
  memset(local_grid_first, 0, size_double);
  memset(local_grid_sum, 0, size_double);
  memset(local_grid_sum2, 0, size_double);
  memset(local_grid_variance, 0, size_double);
  memset(local_grid_num, 0, size_int);

  /* calculate variance of soundings in each bin, and then the total variance */
  for (int isounding = 0; isounding < mbev_selected.num_soundings; isounding++) {
    struct mb3dsoundings_sounding_struct *sounding = &mbev_selected.soundings[isounding];
    if (mb_beam_ok(sounding->beamflag)) {
      const int i = (sounding->x - local_grid_xmin) / local_grid_dx;
      const int j = (sounding->y - local_grid_ymin) / local_grid_dy;
      if (i >= 0 && i < local_grid_n_columns && j >= 0 && j < local_grid_n_rows) {
        const int k = i * local_grid_n_rows + j;
        if (local_grid_num[k] == 0)
          local_grid_first[k] = sounding->z;
        const double z = sounding->z - local_grid_first[k];
        local_grid_sum[k] += z;
        local_grid_sum2[k] += z * z;
        local_grid_num[k] += 1;
      }
    }
  }
  for (int i = 0; i < local_grid_n_columns; i++) {
    for (int j = 0; j < local_grid_n_rows; j++) {
      const int k = i * local_grid_n_rows + j;
      if (local_grid_num[k] > 0) {
        local_grid_variance[k] =
            (local_grid_sum2[k] - (local_grid_sum[k] * local_grid_sum[k] / local_grid_num[k])) / local_grid_num[k];
        (*variance_num)++;
        (*variance_total) += local_grid_variance[k];
      }
    }
  }
  if (*variance_num > 0)
    (*variance_total) /= (*variance_num);
  // fprintf(stderr,"variance_num:%d variance_total:%f\n",*variance_num,*variance_total);

  if (mbev_verbose >= 2) {
    fprintf(stderr, "\ndbg2  MBIO function <%s> completed\n", __func__);
    fprintf(stderr, "dbg2  Return values:\n");
    fprintf(stderr, "dbg2       error:               %d\n", mbev_error);
    fprintf(stderr, "dbg2       variance_num:  %d\n", *variance_num);
    fprintf(stderr, "dbg2       variance_total:      %f\n", *variance_total);
    fprintf(stderr, "dbg2  Return status:\n");
    fprintf(stderr, "dbg2       mbev_status:         %d\n", mbev_status);
  }
}
/*--------------------------------------------------------------------*/
