/*--------------------------------------------------------------------
 *    The MB-system:	mbbackclass.cc	13/12/2026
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
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * MBBACKCLASS classifies backscatter grids with sediment samples (grabs,
 * cores or video stations) and validates the result. Each sample has a
 * position and a class, given as a label or computed from its gravel and mud
 * weight percentages. The level of a backscatter grid (a beam amplitude or
 * sidescan mosaic from mbmosaic) at a sample is the median of the smoothed
 * grid within a radius around it. Each class gets the mean level of its
 * samples, and each grid cell the class with the nearest mean: the class map.
 * Leave-one-out validation predicts each sample from the class means of the
 * other samples only and reports the accuracy, Cohen's kappa, the confusion
 * matrix and bootstrap intervals of both.
 *
 * Several survey areas (--area, each with its own grids) share one class fit.
 * Several level grids per area (for instance mosaics from two processing
 * chains) are validated with the same samples and listed side by side.
 *
 * The level grids of an area can also be used together (--combine, for
 * instance mosaics of several sonar frequencies): a linear discriminant, the
 * nearest class mean in the levels scaled by their scatter within the classes.
 * Samples of one station (--group-column) are left out together in the
 * validation. With polygons of known seafloor (--training-areas) the classes
 * are also fitted to the grid cells inside them, and all samples outside the
 * polygons test the result.
 *
 * With a grid of acoustic themes (from mbbackara --theme-grid) each theme
 * of an area gets the class most common among its samples; themes from
 * different areas are different themes. The theme map holds each cell's
 * theme class, 0 for themes without samples, and leave-one-out validation
 * predicts each sample from the other samples in its theme.
 *
 * For plotting it writes a categorical colour table of the class numbers and
 * the positions of the samples used, and prints the mbm_grdplot commands
 * that draw the class maps with them.
 */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <getopt.h>
#include <random>
#include <string>
#include <vector>

#include "mb_aux.h"
#include "mb_define.h"
#include "mb_status.h"

constexpr char program_name[] = "mbbackclass";
constexpr char help_message[] =
    "mbbackclass classifies backscatter grids with sediment samples. Each class\n"
    "gets the mean level of its samples in the smoothed grid, and each grid cell\n"
    "the class with the nearest mean. Leave-one-out validation reports the\n"
    "accuracy, kappa and confusion matrix of the classification. Several areas\n"
    "(--area) share one class fit; several level grids per area are compared.\n"
    "With --combine the level grids of an area are also used together, and with\n"
    "--training-areas the classes are also fitted to polygons of known seafloor.\n"
    "With a theme grid from mbbackara each acoustic theme gets the class most\n"
    "common among its samples.";
constexpr char usage_message[] =
    "mbbackclass\n"
    "\t--samples=file {-Sfile}\n"
    "\t--label-column=name {-Lname} | --grain-columns=gravel,sand,mud {-Ggravel,sand,mud}\n"
    "\t--level-grid=file {-Ifile}\n"
    "\t--area=name {-Aname}\n"
    "\t--bootstrap=count {-Bcount}\n"
    "\t--class-map=file {-Cfile}\n"
    "\t--combine {-M}\n"
    "\t--grain-rule=gravel/mud {-Qgravel/mud}\n"
    "\t--group-column=name {-Kname}\n"
    "\t--help {-H}\n"
    "\t--id-column=name {-Dname}\n"
    "\t--output=root {-Oroot}\n"
    "\t--position-columns=lon,lat {-Plon,lat}\n"
    "\t--radius=metres {-Rmetres}\n"
    "\t--smooth=cells {-Wcells}\n"
    "\t--theme-grid=file {-Tfile}\n"
    "\t--training-areas=file {-Yfile}\n"
    "\t--verbose {-V}\n";

/* most areas, level grids per area and classes */
constexpr int MBBC_AREAS_MAX = 100;
constexpr int MBBC_LEVELS_MAX = 10;
constexpr int MBBC_CLASSES_MAX = 50;

/* a sample's level needs this many grid cells with data within the radius */
constexpr int MBBC_MIN_CELLS = 5;

/* defaults: smoothing window (cells), radius (m), bootstrap resamples and seed */
constexpr int MBBC_SMOOTH_DEFAULT = 5;
constexpr int MBBC_SMOOTH_MAX = 101;
constexpr double MBBC_RADIUS_DEFAULT = 25.0;
constexpr int MBBC_BOOTSTRAP_DEFAULT = 2000;
constexpr uint64_t MBBC_BOOTSTRAP_SEED = 20261213;

/* metres per degree of longitude at the equator and of latitude */
constexpr double MBBC_M_PER_DEG_LON = 111320.0;
constexpr double MBBC_M_PER_DEG_LAT = 110540.0;

/* class names of the grain size rule, in order of increasing grain size */
constexpr const char *MBBC_GRAIN_CLASSES[3] = {"mud-rich", "sand", "coarse"};

/* the largest theme number of a theme grid */
constexpr int MBBC_THEMES_MAX = 1000;

/* colours of the colour table: themes without samples, the grain size
   classes, and the label classes (repeated beyond the list) */
constexpr const char *MBBC_COLOR_NONE = "200/200/200";
constexpr const char *MBBC_GRAIN_COLORS[3] = {"123/93/58", "242/210/122", "217/83/79"};
constexpr const char *MBBC_LABEL_COLORS[12] = {"31/119/180", "255/127/14",  "44/160/44",   "214/39/40",
                                               "148/103/189", "140/86/75",  "227/119/194", "127/127/127",
                                               "188/189/34",  "23/190/207", "0/0/128",     "128/128/0"};

/* the variance (dB^2) added to each level of a discriminant, so that classes
   without any scatter can be told apart */
constexpr double MBBC_VARIANCE_MIN = 1.0e-6;

/* the samples per class at least needed for a class in the map */
constexpr int MBBC_MAP_MIN_SAMPLES = 2;

/* a grid read with mb_read_gmt_grd, values in the internal order
   k = column * n_rows + row (rows from the south), nodata as NAN */
struct Grid {
	std::string file;
	int n_columns = 0;
	int n_rows = 0;
	double xmin = 0.0;
	double xmax = 0.0;
	double ymin = 0.0;
	double ymax = 0.0;
	double dx = 0.0;
	double dy = 0.0;
	std::vector<float> value;
};

struct Area {
	std::string name;
	std::vector<Grid> level; /* level grids, smoothed after reading */
	Grid theme;              /* theme grid (file empty if none) */
	int nthemes = 0;         /* largest theme number in the theme grid */
};

struct Sample {
	std::string id;
	double lon = 0.0;
	double lat = 0.0;
	int cls = -1;          /* class index */
	int area = -1;         /* area index */
	std::vector<double> level;  /* level per level grid, NAN if none */
	std::vector<int> predicted; /* leave-one-out class per level grid, -1 if none */
	int theme = -1;             /* theme of the sample's cell, -1 if none */
	int predicted_theme = -1;   /* leave-one-out class from the theme, -1 if none */
	int predicted_combined = -1; /* leave-one-out class from all level grids, -1 if none */
	std::vector<int> trained;   /* class from the training areas per level grid, then from all, -1 if none */
	bool in_training = false;   /* inside a training area */
	std::string group;          /* station, empty if none */
	std::string status;
};

/* a seafloor type of the training areas: its polygons and the sample class it
   belongs to (several types may belong to one class) */
struct Training {
	std::string name;
	std::string class_name;
	int cls = -1;
	std::vector<std::vector<std::pair<double, double>>> polygon;
	std::vector<std::vector<double>> x; /* the levels of the cells inside */
};

/* a linear discriminant: the means of the types and the inverse of the
   covariance within the types, shared by all */
struct Discriminant {
	std::vector<std::vector<double>> mean; /* empty for types without data */
	std::vector<std::vector<double>> inverse;
};

/*--------------------------------------------------------------------*/
static std::string mbbc_trim(const std::string &s) {
	const size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return "";
	const size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}
static std::string mbbc_lower(std::string s) {
	for (char &ch : s)
		ch = (char)tolower((unsigned char)ch);
	return s;
}
/* splits a line of a comma- or tab-separated file (double quotes protect
   separators) or, for separator ' ', of a whitespace-separated file */
static std::vector<std::string> mbbc_split(const std::string &line, char sep) {
	std::vector<std::string> fields;
	if (sep == ' ') {
		size_t i = 0;
		while (i < line.size()) {
			while (i < line.size() && isspace((unsigned char)line[i]))
				i++;
			if (i >= line.size())
				break;
			const size_t j = i;
			while (i < line.size() && !isspace((unsigned char)line[i]))
				i++;
			fields.push_back(line.substr(j, i - j));
		}
		return fields;
	}
	std::string field;
	bool quoted = false;
	for (size_t i = 0; i < line.size(); i++) {
		const char ch = line[i];
		if (quoted) {
			if (ch == '"' && i + 1 < line.size() && line[i + 1] == '"') {
				field += '"';
				i++;
			}
			else if (ch == '"')
				quoted = false;
			else
				field += ch;
		}
		else if (ch == '"')
			quoted = true;
		else if (ch == sep) {
			fields.push_back(mbbc_trim(field));
			field.clear();
		}
		else if (ch != '\r' && ch != '\n')
			field += ch;
	}
	fields.push_back(mbbc_trim(field));
	return fields;
}
static int mbbc_column(const std::vector<std::string> &header, const std::string &name) {
	for (size_t i = 0; i < header.size(); i++)
		if (mbbc_lower(header[i]) == mbbc_lower(name))
			return (int)i;
	return -1;
}
static bool mbbc_number(const std::string &s, double *value) {
	const std::string t = mbbc_trim(s);
	if (t.empty())
		return false;
	char *end = nullptr;
	*value = strtod(t.c_str(), &end);
	return end != nullptr && *end == '\0' && std::isfinite(*value);
}
/* reads a grid; geographic grids only */
static bool mbbc_read_grid(int verbose, const std::string &file, Grid *grid) {
	mb_path path;
	snprintf(path, sizeof(path), "%s", file.c_str());
	int projection_mode;
	mb_path projection_id = "";
	float nodata;
	int nxy;
	double zmin, zmax;
	float *data = nullptr;
	int error = MB_ERROR_NO_ERROR;
	if (mb_read_gmt_grd(verbose, path, &projection_mode, projection_id, &nodata, &nxy, &grid->n_columns, &grid->n_rows,
	                    &zmin, &zmax, &grid->xmin, &grid->xmax, &grid->ymin, &grid->ymax, &grid->dx, &grid->dy, &data,
	                    nullptr, nullptr, &error) != MB_SUCCESS || data == nullptr) {
		fprintf(stderr, "\nUnable to read the grid %s\n", file.c_str());
		return false;
	}
	grid->file = file;
	bool ok = true;
	if (projection_mode != MB_PROJECTION_GEOGRAPHIC) {
		fprintf(stderr, "\nThe grid %s is projected (%s): mbbackclass needs geographic grids\n", file.c_str(),
		        projection_id);
		ok = false;
	}
	else if (grid->n_columns < 2 || grid->n_rows < 2 || !(grid->dx > 0.0) || !(grid->dy > 0.0) ||
	         nxy != grid->n_columns * grid->n_rows) {
		fprintf(stderr, "\nThe grid %s has fewer than two rows or columns\n", file.c_str());
		ok = false;
	}
	else {
		grid->value.assign(data, data + nxy);
		for (float &v : grid->value)
			if (v == nodata)
				v = NAN;
	}
	mb_freed(verbose, __FILE__, __LINE__, (void **)&data, &error);
	return ok;
}
/* moving mean over n x n cells (n odd), the edge cells repeated beyond the
   grid; a cell gets a value when more than half the window holds data */
static void mbbc_smooth(Grid *grid, int n) {
	if (n <= 1)
		return;
	const int h = n / 2;
	const int nc = grid->n_columns;
	const int nr = grid->n_rows;
	std::vector<double> sum((size_t)nc * nr, 0.0);
	std::vector<int> count((size_t)nc * nr, 0);
	/* along the columns (rows varying), then along the rows */
	for (int i = 0; i < nc; i++)
		for (int j = 0; j < nr; j++) {
			double s = 0.0;
			int m = 0;
			for (int d = -h; d <= h; d++) {
				const int jj = std::min(std::max(j + d, 0), nr - 1);
				const float v = grid->value[(size_t)i * nr + jj];
				if (std::isfinite(v)) {
					s += v;
					m++;
				}
			}
			sum[(size_t)i * nr + j] = s;
			count[(size_t)i * nr + j] = m;
		}
	for (int i = 0; i < nc; i++)
		for (int j = 0; j < nr; j++) {
			double s = 0.0;
			int m = 0;
			for (int d = -h; d <= h; d++) {
				const int ii = std::min(std::max(i + d, 0), nc - 1);
				s += sum[(size_t)ii * nr + j];
				m += count[(size_t)ii * nr + j];
			}
			grid->value[(size_t)i * nr + j] = 2 * m > n * n ? (float)(s / m) : NAN;
		}
}
/* the median of the cells within radius metres of a position, NAN with fewer
   than MBBC_MIN_CELLS cells holding data or outside the grid */
static double mbbc_level_at(const Grid &grid, double lon, double lat, double radius) {
	const double c = cos(lat * M_PI / 180.0);
	const int i = (int)nearbyint((lon - grid.xmin) / grid.dx);
	const int j = (int)nearbyint((lat - grid.ymin) / grid.dy);
	if (i < 0 || i >= grid.n_columns || j < 0 || j >= grid.n_rows)
		return NAN;
	const int ni = (int)(radius / (grid.dx * MBBC_M_PER_DEG_LON * c)) + 1;
	const int nj = (int)(radius / (grid.dy * MBBC_M_PER_DEG_LAT)) + 1;
	std::vector<double> v;
	for (int ii = std::max(0, i - ni); ii <= std::min(grid.n_columns - 1, i + ni); ii++)
		for (int jj = std::max(0, j - nj); jj <= std::min(grid.n_rows - 1, j + nj); jj++) {
			const double x = (grid.xmin + ii * grid.dx - lon) * MBBC_M_PER_DEG_LON * c;
			const double y = (grid.ymin + jj * grid.dy - lat) * MBBC_M_PER_DEG_LAT;
			const float z = grid.value[(size_t)ii * grid.n_rows + jj];
			if (std::isfinite(z) && x * x + y * y <= radius * radius)
				v.push_back(z);
		}
	if ((int)v.size() < MBBC_MIN_CELLS)
		return NAN;
	std::sort(v.begin(), v.end());
	const size_t m = v.size() / 2;
	return v.size() % 2 == 1 ? v[m] : 0.5 * (v[m - 1] + v[m]);
}
static bool mbbc_inside(const Grid &grid, double lon, double lat) {
	return lon >= grid.xmin && lon <= grid.xmax && lat >= grid.ymin && lat <= grid.ymax;
}
/* the class with the nearest mean (the first in class order on a tie), -1 if none */
static int mbbc_nearest(double level, const std::vector<double> &mean) {
	int best = -1;
	for (size_t c = 0; c < mean.size(); c++)
		if (std::isfinite(mean[c]) && (best < 0 || fabs(level - mean[c]) < fabs(level - mean[best])))
			best = (int)c;
	return best;
}
/* fits a discriminant to the levels x of the types t, using the level grids in
   use; false if there are too few data for the covariance */
static bool mbbc_fit(const std::vector<std::vector<double>> &x, const std::vector<int> &t, int ntypes,
                     const std::vector<int> &use, Discriminant *d) {
	const int nf = (int)use.size();
	std::vector<int> n(ntypes, 0);
	d->mean.assign(ntypes, std::vector<double>());
	for (size_t i = 0; i < x.size(); i++) {
		if (n[t[i]]++ == 0)
			d->mean[t[i]].assign(nf, 0.0);
		for (int f = 0; f < nf; f++)
			d->mean[t[i]][f] += x[i][use[f]];
	}
	int free = (int)x.size();
	for (int k = 0; k < ntypes; k++)
		if (n[k] > 0) {
			free--;
			for (int f = 0; f < nf; f++)
				d->mean[k][f] /= n[k];
		}
	if (free < nf)
		return false;
	/* the covariance beside the unit matrix, for the inversion */
	std::vector<std::vector<double>> a(nf, std::vector<double>(2 * nf, 0.0));
	for (size_t i = 0; i < x.size(); i++)
		for (int f = 0; f < nf; f++)
			for (int g = 0; g < nf; g++)
				a[f][g] += (x[i][use[f]] - d->mean[t[i]][f]) * (x[i][use[g]] - d->mean[t[i]][g]) / free;
	for (int f = 0; f < nf; f++) {
		a[f][f] += MBBC_VARIANCE_MIN;
		a[f][nf + f] = 1.0;
	}
	for (int f = 0; f < nf; f++) {
		int pivot = f;
		for (int g = f + 1; g < nf; g++)
			if (fabs(a[g][f]) > fabs(a[pivot][f]))
				pivot = g;
		if (!(fabs(a[pivot][f]) > 0.0))
			return false;
		std::swap(a[f], a[pivot]);
		const double p = a[f][f];
		for (double &v : a[f])
			v /= p;
		for (int g = 0; g < nf; g++)
			if (g != f) {
				const double q = a[g][f];
				for (int h = 0; h < 2 * nf; h++)
					a[g][h] -= q * a[f][h];
			}
	}
	d->inverse.assign(nf, std::vector<double>(nf, 0.0));
	for (int f = 0; f < nf; f++)
		for (int g = 0; g < nf; g++)
			d->inverse[f][g] = a[f][nf + g];
	return true;
}
/* the type with the nearest mean in the discriminant */
static int mbbc_classify(const Discriminant &d, const std::vector<double> &x, const std::vector<int> &use) {
	const size_t nf = use.size();
	int best = -1;
	double dbest = 0.0;
	for (size_t k = 0; k < d.mean.size(); k++) {
		if (d.mean[k].empty())
			continue;
		double s = 0.0;
		for (size_t f = 0; f < nf; f++)
			for (size_t g = 0; g < nf; g++)
				s += (x[use[f]] - d.mean[k][f]) * d.inverse[f][g] * (x[use[g]] - d.mean[k][g]);
		if (best < 0 || s < dbest) {
			best = (int)k;
			dbest = s;
		}
	}
	return best;
}
/* the levels of all level grids of an area at cell i, j of the first one (the
   nearest cell of the others); false if one of the grids in use has no data */
static bool mbbc_cell_levels(const Area &area, int i, int j, const std::vector<int> &use, std::vector<double> *x) {
	const Grid &first = area.level[0];
	const double lon = first.xmin + i * first.dx;
	const double lat = first.ymin + j * first.dy;
	x->assign(area.level.size(), NAN);
	for (int g : use) {
		const Grid &grid = area.level[g];
		const int ii = g == 0 ? i : (int)nearbyint((lon - grid.xmin) / grid.dx);
		const int jj = g == 0 ? j : (int)nearbyint((lat - grid.ymin) / grid.dy);
		if (ii < 0 || ii >= grid.n_columns || jj < 0 || jj >= grid.n_rows)
			return false;
		(*x)[g] = grid.value[(size_t)ii * grid.n_rows + jj];
		if (!std::isfinite((*x)[g]))
			return false;
	}
	return true;
}
/* the first training type with a polygon around a position, -1 if none */
static int mbbc_training_at(const std::vector<Training> &training, double lon, double lat) {
	for (size_t k = 0; k < training.size(); k++)
		for (const auto &p : training[k].polygon) {
			bool inside = false;
			for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
				if ((p[i].second > lat) != (p[j].second > lat) &&
				    lon < (p[j].first - p[i].first) * (lat - p[i].second) / (p[j].second - p[i].second) + p[i].first)
					inside = !inside;
			if (inside)
				return (int)k;
		}
	return -1;
}
/* reads the training areas: polygons of longitude latitude lines, each after a
   line "> type" or "> type = class" */
static bool mbbc_read_training(const char *file, std::vector<Training> *training) {
	FILE *fp = fopen(file, "r");
	if (fp == nullptr) {
		fprintf(stderr, "\nUnable to open the training areas %s\n", file);
		return false;
	}
	char line[MB_PATH_MAXLINE];
	int nline = 0;
	int current = -1;
	bool ok = true;
	while (ok && fgets(line, sizeof(line), fp) != nullptr) {
		nline++;
		const std::string s = mbbc_trim(line);
		if (s.empty() || s[0] == '#')
			continue;
		if (s[0] == '>') {
			const size_t eq = s.find('=');
			const std::string name = mbbc_trim(s.substr(1, eq == std::string::npos ? eq : eq - 1));
			const std::string cls = eq == std::string::npos ? name : mbbc_trim(s.substr(eq + 1));
			current = -1;
			for (size_t k = 0; k < training->size(); k++)
				if (mbbc_lower((*training)[k].name) == mbbc_lower(name))
					current = (int)k;
			if (name.empty() || cls.empty() ||
			    (current >= 0 && mbbc_lower((*training)[current].class_name) != mbbc_lower(cls)) ||
			    (current < 0 && (int)training->size() >= MBBC_CLASSES_MAX)) {
				fprintf(stderr, "\nLine %d of the training areas %s names no type, gives a type a second class, or is "
				                "the type number %d\n",
				        nline, file, MBBC_CLASSES_MAX + 1);
				ok = false;
				break;
			}
			if (current < 0) {
				Training t;
				t.name = name;
				t.class_name = cls;
				training->push_back(t);
				current = (int)training->size() - 1;
			}
			(*training)[current].polygon.push_back(std::vector<std::pair<double, double>>());
			continue;
		}
		double lon, lat;
		if (current < 0 || (sscanf(s.c_str(), "%lf %lf", &lon, &lat) != 2 && sscanf(s.c_str(), "%lf,%lf", &lon, &lat) != 2) ||
		    !std::isfinite(lon) || !std::isfinite(lat)) {
			fprintf(stderr, "\nLine %d of the training areas %s is not a position in a polygon started by \"> type = class\"\n",
			        nline, file);
			ok = false;
			break;
		}
		(*training)[current].polygon.back().push_back(std::make_pair(lon, lat));
	}
	fclose(fp);
	for (const Training &t : *training)
		for (const auto &p : t.polygon)
			if (ok && p.size() < 3) {
				fprintf(stderr, "\nA polygon of %s in the training areas %s has fewer than 3 positions\n", t.name.c_str(), file);
				ok = false;
			}
	if (ok && training->empty()) {
		fprintf(stderr, "\nThe training areas %s hold no polygon\n", file);
		ok = false;
	}
	return ok;
}
/* accuracy and Cohen's kappa of predictions (pairs of true and predicted class) */
static void mbbc_agreement(const std::vector<int> &truth, const std::vector<int> &pred, int nclasses, double *accuracy,
                           double *kappa) {
	const size_t n = truth.size();
	*accuracy = NAN;
	*kappa = NAN;
	if (n == 0)
		return;
	std::vector<double> pt(nclasses, 0.0), pp(nclasses, 0.0);
	double po = 0.0;
	for (size_t i = 0; i < n; i++) {
		if (truth[i] == pred[i])
			po += 1.0;
		pt[truth[i]] += 1.0;
		pp[pred[i]] += 1.0;
	}
	po /= n;
	double pe = 0.0;
	for (int c = 0; c < nclasses; c++)
		pe += pt[c] / n * pp[c] / n;
	*accuracy = po;
	if (pe < 1.0)
		*kappa = (po - pe) / (1.0 - pe);
}
/* percentile p (0-100) of the finite values, linear between ranks */
static double mbbc_percentile(std::vector<double> v, double p) {
	v.erase(std::remove_if(v.begin(), v.end(), [](double x) { return !std::isfinite(x); }), v.end());
	if (v.empty())
		return NAN;
	std::sort(v.begin(), v.end());
	const double r = p / 100.0 * (v.size() - 1);
	const size_t lo = (size_t)floor(r);
	const size_t hi = std::min(lo + 1, v.size() - 1);
	return v[lo] + (r - lo) * (v[hi] - v[lo]);
}
/* writes accuracy, kappa, their bootstrap intervals (samples of one group
   drawn together) and the confusion matrix */
static void mbbc_report_agreement(FILE *fp, const char *what, const std::vector<int> &truth,
                                  const std::vector<int> &pred, const std::vector<int> &group,
                                  const std::vector<std::string> &classes, int nboot, double *accuracy_out) {
	const int nclasses = (int)classes.size();
	double accuracy, kappa;
	mbbc_agreement(truth, pred, nclasses, &accuracy, &kappa);
	*accuracy_out = accuracy;
	fprintf(fp, "%s: %zu samples, accuracy %.2f", what, truth.size(), accuracy);
	std::vector<double> ba, bk;
	if (nboot > 0 && !truth.empty()) {
		std::mt19937_64 rng(MBBC_BOOTSTRAP_SEED);
		std::vector<int> ids;
		std::vector<std::vector<size_t>> members;
		for (size_t i = 0; i < truth.size(); i++) {
			const size_t k = (size_t)(std::find(ids.begin(), ids.end(), group[i]) - ids.begin());
			if (k == ids.size()) {
				ids.push_back(group[i]);
				members.push_back(std::vector<size_t>());
			}
			members[k].push_back(i);
		}
		std::vector<int> t, p;
		for (int b = 0; b < nboot; b++) {
			t.clear();
			p.clear();
			for (size_t i = 0; i < members.size(); i++)
				for (size_t k : members[(size_t)(rng() % members.size())]) {
					t.push_back(truth[k]);
					p.push_back(pred[k]);
				}
			double a, kk;
			mbbc_agreement(t, p, nclasses, &a, &kk);
			ba.push_back(a);
			bk.push_back(kk);
		}
		fprintf(fp, " (90%%: %.2f-%.2f)", mbbc_percentile(ba, 5.0), mbbc_percentile(ba, 95.0));
	}
	if (std::isfinite(kappa))
		fprintf(fp, ", kappa %.2f", kappa);
	else
		fprintf(fp, ", kappa n/a");
	if (!bk.empty())
		fprintf(fp, " (90%%: %.2f-%.2f)", mbbc_percentile(bk, 5.0), mbbc_percentile(bk, 95.0));
	fprintf(fp, "\n");
	fprintf(fp, "  confusion matrix (rows: sample class, columns: predicted class)\n");
	fprintf(fp, "  %-16s", "");
	for (int c = 0; c < nclasses; c++)
		fprintf(fp, " %10.10s", classes[c].c_str());
	fprintf(fp, "\n");
	for (int r = 0; r < nclasses; r++) {
		fprintf(fp, "  %-16.16s", classes[r].c_str());
		for (int c = 0; c < nclasses; c++) {
			int m = 0;
			for (size_t i = 0; i < truth.size(); i++)
				if (truth[i] == r && pred[i] == c)
					m++;
			fprintf(fp, " %10d", m);
		}
		fprintf(fp, "\n");
	}
}
/*--------------------------------------------------------------------*/

int main(int argc, char **argv) {
	int verbose = 0;
	mb_path samples_file = "";
	mb_path output_root = "mbbackclass";
	mb_path class_map_file = "";
	std::string label_column;
	std::string grain_columns[3];
	bool grain = false;
	double grain_gravel = 5.0;
	double grain_mud = 10.0;
	std::string position_columns[2];
	std::string id_column;
	std::string group_column;
	mb_path training_file = "";
	bool combine = false;
	double radius = MBBC_RADIUS_DEFAULT;
	int smooth = MBBC_SMOOTH_DEFAULT;
	int nboot = MBBC_BOOTSTRAP_DEFAULT;
	std::vector<Area> areas;

	static struct option options[] = {{"area", required_argument, nullptr, 0},
	                                  {"bootstrap", required_argument, nullptr, 0},
	                                  {"class-map", required_argument, nullptr, 0},
	                                  {"combine", no_argument, nullptr, 0},
	                                  {"grain-columns", required_argument, nullptr, 0},
	                                  {"grain-rule", required_argument, nullptr, 0},
	                                  {"group-column", required_argument, nullptr, 0},
	                                  {"help", no_argument, nullptr, 0},
	                                  {"id-column", required_argument, nullptr, 0},
	                                  {"label-column", required_argument, nullptr, 0},
	                                  {"level-grid", required_argument, nullptr, 0},
	                                  {"output", required_argument, nullptr, 0},
	                                  {"position-columns", required_argument, nullptr, 0},
	                                  {"radius", required_argument, nullptr, 0},
	                                  {"samples", required_argument, nullptr, 0},
	                                  {"smooth", required_argument, nullptr, 0},
	                                  {"theme-grid", required_argument, nullptr, 0},
	                                  {"training-areas", required_argument, nullptr, 0},
	                                  {"verbose", no_argument, nullptr, 0},
	                                  {nullptr, 0, nullptr, 0}};
	bool help = false;
	bool errflg = false;
	int c;
	int option_index;
	while ((c = getopt_long(argc, argv, "A:a:B:b:C:c:D:d:G:g:HhI:i:K:k:L:l:MmO:o:P:p:Q:q:R:r:S:s:T:t:VvW:w:Y:y:", options,
	                        &option_index)) != -1) {
		const char *name = c == 0 ? options[option_index].name : nullptr;
		if ((name != nullptr && strcmp(name, "area") == 0) || c == 'A' || c == 'a') {
			if ((int)areas.size() < MBBC_AREAS_MAX) {
				Area area;
				area.name = std::string(optarg).substr(0, MB_PATH_MAXLINE / 4);
				areas.push_back(area);
			}
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "bootstrap") == 0) || c == 'B' || c == 'b') {
			if (sscanf(optarg, "%d", &nboot) != 1 || nboot < 0)
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "class-map") == 0) || c == 'C' || c == 'c')
			snprintf(class_map_file, sizeof(class_map_file), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "combine") == 0) || c == 'M' || c == 'm')
			combine = true;
		else if ((name != nullptr && strcmp(name, "group-column") == 0) || c == 'K' || c == 'k')
			group_column = optarg;
		else if ((name != nullptr && strcmp(name, "training-areas") == 0) || c == 'Y' || c == 'y')
			snprintf(training_file, sizeof(training_file), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "grain-columns") == 0) || c == 'G' || c == 'g') {
			const std::vector<std::string> f = mbbc_split(optarg, ',');
			if (f.size() == 3 && !f[0].empty() && !f[1].empty() && !f[2].empty()) {
				for (int k = 0; k < 3; k++)
					grain_columns[k] = f[k];
				grain = true;
			}
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "grain-rule") == 0) || c == 'Q' || c == 'q') {
			if (sscanf(optarg, "%lf/%lf", &grain_gravel, &grain_mud) != 2 || grain_gravel < 0.0 || grain_mud < 0.0)
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "help") == 0) || c == 'H' || c == 'h')
			help = true;
		else if ((name != nullptr && strcmp(name, "id-column") == 0) || c == 'D' || c == 'd')
			id_column = optarg;
		else if ((name != nullptr && strcmp(name, "label-column") == 0) || c == 'L' || c == 'l')
			label_column = optarg;
		else if ((name != nullptr && strcmp(name, "level-grid") == 0) || c == 'I' || c == 'i') {
			if (areas.empty())
				areas.push_back(Area());
			if ((int)areas.back().level.size() < MBBC_LEVELS_MAX) {
				Grid grid;
				grid.file = std::string(optarg).substr(0, MB_PATH_MAXLINE - 1);
				areas.back().level.push_back(grid);
			}
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "output") == 0) || c == 'O' || c == 'o')
			snprintf(output_root, sizeof(output_root), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "position-columns") == 0) || c == 'P' || c == 'p') {
			const std::vector<std::string> f = mbbc_split(optarg, ',');
			if (f.size() == 2 && !f[0].empty() && !f[1].empty()) {
				position_columns[0] = f[0];
				position_columns[1] = f[1];
			}
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "radius") == 0) || c == 'R' || c == 'r') {
			if (sscanf(optarg, "%lf", &radius) != 1 || !(radius > 0.0))
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "samples") == 0) || c == 'S' || c == 's')
			snprintf(samples_file, sizeof(samples_file), "%s", optarg);
		else if ((name != nullptr && strcmp(name, "smooth") == 0) || c == 'W' || c == 'w') {
			if (sscanf(optarg, "%d", &smooth) != 1 || smooth < 0 || smooth > MBBC_SMOOTH_MAX ||
			    (smooth > 1 && smooth % 2 == 0))
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "theme-grid") == 0) || c == 'T' || c == 't') {
			if (areas.empty())
				areas.push_back(Area());
			if (areas.back().theme.file.empty())
				areas.back().theme.file = std::string(optarg).substr(0, MB_PATH_MAXLINE - 1);
			else
				errflg = true;
		}
		else if ((name != nullptr && strcmp(name, "verbose") == 0) || c == 'V' || c == 'v')
			verbose++;
		else
			errflg = true;
	}
	if (!help && (strlen(samples_file) == 0 || grain == !label_column.empty()))
		errflg = true;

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
	if (verbose >= 2) {
		fprintf(stderr, "\ndbg2  Program <%s>\n", program_name);
		fprintf(stderr, "dbg2  MB-system Version %s\n", MB_VERSION);
		fprintf(stderr, "dbg2  Control Parameters:\n");
		fprintf(stderr, "dbg2       verbose:          %d\n", verbose);
		fprintf(stderr, "dbg2       samples_file:     %s\n", samples_file);
		fprintf(stderr, "dbg2       label_column:     %s\n", label_column.c_str());
		fprintf(stderr, "dbg2       grain:            %d %s,%s,%s %f/%f\n", grain, grain_columns[0].c_str(),
		        grain_columns[1].c_str(), grain_columns[2].c_str(), grain_gravel, grain_mud);
		fprintf(stderr, "dbg2       group_column:     %s\n", group_column.c_str());
		fprintf(stderr, "dbg2       training_file:    %s\n", training_file);
		fprintf(stderr, "dbg2       combine:          %d\n", combine);
		fprintf(stderr, "dbg2       class_map_file:   %s\n", class_map_file);
		fprintf(stderr, "dbg2       output_root:      %s\n", output_root);
		fprintf(stderr, "dbg2       radius:           %f\n", radius);
		fprintf(stderr, "dbg2       smooth:           %d\n", smooth);
		fprintf(stderr, "dbg2       nboot:            %d\n", nboot);
		for (size_t a = 0; a < areas.size(); a++)
			for (size_t g = 0; g < areas[a].level.size(); g++)
				fprintf(stderr, "dbg2       area %zu %s level %zu: %s\n", a, areas[a].name.c_str(), g,
				        areas[a].level[g].file.c_str());
		for (size_t a = 0; a < areas.size(); a++)
			fprintf(stderr, "dbg2       area %zu %s theme: %s\n", a, areas[a].name.c_str(), areas[a].theme.file.c_str());
	}

	/* every area needs the same number of level grids */
	int nlevels = areas.empty() ? 0 : (int)areas[0].level.size();
	for (const Area &area : areas)
		if ((int)area.level.size() != nlevels || nlevels == 0) {
			fprintf(stderr, "\nEvery area needs a level grid (--level-grid), and all areas the same number\n");
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_BAD_USAGE);
		}
	if (combine && nlevels < 2) {
		fprintf(stderr, "\nUsing level grids together (--combine) needs at least two per area\n");
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_BAD_USAGE);
	}
	for (size_t a = 0; a < areas.size(); a++) {
		if (areas[a].name.empty() && areas.size() > 1)
			areas[a].name = "area" + std::to_string(a + 1);
		for (size_t b = 0; b < a; b++)
			if (areas[a].name == areas[b].name) {
				fprintf(stderr, "\nTwo areas are named %s\n", areas[a].name.c_str());
				fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
				exit(MB_ERROR_BAD_USAGE);
			}
	}

	/* the class map: "label = class" lines */
	std::vector<std::string> classes;
	std::vector<std::pair<std::string, int>> class_map;
	if (grain) {
		for (int k = 0; k < 3; k++)
			classes.push_back(MBBC_GRAIN_CLASSES[k]);
	}
	else if (strlen(class_map_file) > 0) {
		FILE *fp = fopen(class_map_file, "r");
		if (fp == nullptr) {
			fprintf(stderr, "\nUnable to open the class map %s\n", class_map_file);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_OPEN_FAIL);
		}
		char line[MB_PATH_MAXLINE];
		int nline = 0;
		bool bad = false;
		while (fgets(line, sizeof(line), fp) != nullptr) {
			nline++;
			const std::string s = mbbc_trim(line);
			if (s.empty() || s[0] == '#')
				continue;
			const size_t eq = s.find('=');
			const std::string label = eq == std::string::npos ? "" : mbbc_trim(s.substr(0, eq));
			const std::string cls = eq == std::string::npos ? "" : mbbc_trim(s.substr(eq + 1));
			if (label.empty() || cls.empty()) {
				fprintf(stderr, "\nLine %d of the class map %s is not \"label = class\"\n", nline, class_map_file);
				bad = true;
				break;
			}
			int k = -1;
			for (size_t i = 0; i < classes.size(); i++)
				if (classes[i] == cls)
					k = (int)i;
			if (k < 0) {
				if ((int)classes.size() >= MBBC_CLASSES_MAX) {
					fprintf(stderr, "\nThe class map %s names more than %d classes\n", class_map_file, MBBC_CLASSES_MAX);
					bad = true;
					break;
				}
				classes.push_back(cls);
				k = (int)classes.size() - 1;
			}
			class_map.push_back(std::make_pair(mbbc_lower(label), k));
		}
		fclose(fp);
		if (bad || class_map.empty()) {
			if (!bad)
				fprintf(stderr, "\nThe class map %s holds no classes\n", class_map_file);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_BAD_FORMAT);
		}
	}

	/* the samples */
	FILE *sfp = fopen(samples_file, "r");
	if (sfp == nullptr) {
		fprintf(stderr, "\nUnable to open the sample file %s\n", samples_file);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_OPEN_FAIL);
	}
	std::vector<Sample> samples;
	int nrows = 0;
	int nskip_position = 0;
	int nskip_class = 0;
	std::vector<std::string> unmapped;
	{
		std::vector<std::string> header;
		char sep = ',';
		bool sep_known = false;
		int col_lon = -1, col_lat = -1, col_id = -1, col_group = -1, col_label = -1, col_grain[3] = {-1, -1, -1};
		std::string line;
		char buffer[4096];
		bool bad = false;
		while (!bad && fgets(buffer, sizeof(buffer), sfp) != nullptr) {
			line = buffer;
			while (strchr(buffer, '\n') == nullptr && fgets(buffer, sizeof(buffer), sfp) != nullptr)
				line += buffer;
			/* a quoted field may hold line breaks: read on while a quote is open */
			while (sep_known && sep != ' ' && std::count(line.begin(), line.end(), '"') % 2 == 1 &&
			       fgets(buffer, sizeof(buffer), sfp) != nullptr) {
				line += buffer;
				while (strchr(buffer, '\n') == nullptr && fgets(buffer, sizeof(buffer), sfp) != nullptr)
					line += buffer;
			}
			const std::string t = mbbc_trim(line);
			if (t.empty() || t[0] == '#')
				continue;
			if (header.empty()) {
				sep = t.find(',') != std::string::npos ? ',' : (t.find('\t') != std::string::npos ? '\t' : ' ');
				sep_known = true;
				header = mbbc_split(t, sep);
				if (!position_columns[0].empty()) {
					col_lon = mbbc_column(header, position_columns[0]);
					col_lat = mbbc_column(header, position_columns[1]);
				}
				else {
					const char *pairs[4][2] = {{"X", "Y"}, {"LON", "LAT"}, {"LONG", "LAT"}, {"LONGITUDE", "LATITUDE"}};
					for (int k = 0; k < 4 && (col_lon < 0 || col_lat < 0); k++) {
						col_lon = mbbc_column(header, pairs[k][0]);
						col_lat = mbbc_column(header, pairs[k][1]);
					}
				}
				col_id = id_column.empty() ? 0 : mbbc_column(header, id_column);
				if (!group_column.empty())
					col_group = mbbc_column(header, group_column);
				if (grain)
					for (int k = 0; k < 3; k++)
						col_grain[k] = mbbc_column(header, grain_columns[k]);
				else
					col_label = mbbc_column(header, label_column);
				if (col_lon < 0 || col_lat < 0 || col_id < 0 || (!group_column.empty() && col_group < 0) ||
				    (grain && (col_grain[0] < 0 || col_grain[2] < 0)) ||
				    (!grain && col_label < 0)) {
					fprintf(stderr, "\nThe sample file %s lacks a column named in the options (position, id, %s%s)\n",
					        samples_file, group_column.empty() ? "" : "group, ", grain ? "grain sizes" : "label");
					bad = true;
				}
				continue;
			}
			nrows++;
			const std::vector<std::string> f = mbbc_split(t, sep);
			auto field = [&f](int k) { return k >= 0 && k < (int)f.size() ? f[k] : std::string(); };
			Sample s;
			s.id = field(col_id);
			s.group = field(col_group);
			if (!mbbc_number(field(col_lon), &s.lon) || !mbbc_number(field(col_lat), &s.lat) || fabs(s.lat) > 90.0) {
				nskip_position++;
				continue;
			}
			if (grain) {
				double gravel, mud;
				if (!mbbc_number(field(col_grain[0]), &gravel) || !mbbc_number(field(col_grain[2]), &mud)) {
					nskip_class++;
					continue;
				}
				s.cls = gravel >= grain_gravel ? 2 : (mud >= grain_mud ? 0 : 1);
			}
			else {
				const std::string label = field(col_label);
				if (label.empty()) {
					nskip_class++;
					continue;
				}
				if (!class_map.empty()) {
					const std::string low = mbbc_lower(label);
					for (const auto &m : class_map)
						if (m.first == low)
							s.cls = m.second;
					if (s.cls < 0) {
						if (std::find(unmapped.begin(), unmapped.end(), label) == unmapped.end())
							unmapped.push_back(label);
						nskip_class++;
						continue;
					}
				}
				else {
					for (size_t k = 0; k < classes.size(); k++)
						if (classes[k] == label)
							s.cls = (int)k;
					if (s.cls < 0) {
						if ((int)classes.size() >= MBBC_CLASSES_MAX) {
							fprintf(stderr, "\nThe sample file %s holds more than %d labels: merge them with --class-map\n",
							        samples_file, MBBC_CLASSES_MAX);
							bad = true;
							break;
						}
						classes.push_back(label);
						s.cls = (int)classes.size() - 1;
					}
				}
			}
			samples.push_back(s);
		}
		fclose(sfp);
		if (bad || header.empty()) {
			if (!bad)
				fprintf(stderr, "\nThe sample file %s has no header line\n", samples_file);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_BAD_FORMAT);
		}
	}
	const int nclasses = (int)classes.size();

	/* samples of one group (station) are left out together; a sample without a
	   group is a group of its own */
	std::vector<int> group(samples.size(), -1);
	for (size_t i = 0; i < samples.size(); i++) {
		group[i] = (int)i;
		for (size_t k = 0; k < i && !samples[i].group.empty(); k++)
			if (samples[k].group == samples[i].group) {
				group[i] = group[k];
				break;
			}
	}
	const std::string loo = group_column.empty() ? "leave-one-out" : "leave-one-group-out";

	/* the training areas */
	std::vector<Training> training;
	if (strlen(training_file) > 0) {
		bool ok = mbbc_read_training(training_file, &training);
		for (Training &t : training) {
			for (int k = 0; k < nclasses; k++)
				if (mbbc_lower(classes[k]) == mbbc_lower(t.class_name))
					t.cls = k;
			if (ok && t.cls < 0) {
				fprintf(stderr, "\nThe training areas %s hold the class %s, which no sample can have\n", training_file,
				        t.class_name.c_str());
				ok = false;
			}
		}
		if (!ok) {
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_BAD_FORMAT);
		}
	}
	if (verbose > 0)
		fprintf(stderr, "%d sample rows read from %s: %zu with a position and a class\n", nrows, samples_file,
		        samples.size());

	/* the grids, smoothed */
	for (Area &area : areas)
		for (Grid &grid : area.level) {
			if (!mbbc_read_grid(verbose, grid.file, &grid)) {
				fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
				exit(MB_ERROR_OPEN_FAIL);
			}
			mbbc_smooth(&grid, smooth);
			if (verbose > 0)
				fprintf(stderr, "Level grid %s: %d x %d cells\n", grid.file.c_str(), grid.n_columns, grid.n_rows);
		}
	/* the theme grids: themes are the whole numbers 1 to MBBC_THEMES_MAX */
	bool any_theme = false;
	for (Area &area : areas) {
		if (area.theme.file.empty())
			continue;
		any_theme = true;
		const std::string file = area.theme.file;
		if (!mbbc_read_grid(verbose, file, &area.theme)) {
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_OPEN_FAIL);
		}
		for (float &v : area.theme.value) {
			if (std::isfinite(v) && v >= 0.5 && v < MBBC_THEMES_MAX + 0.5) {
				v = (float)nearbyint(v);
				area.nthemes = std::max(area.nthemes, (int)v);
			}
			else
				v = NAN;
		}
		if (verbose > 0)
			fprintf(stderr, "Theme grid %s: %d x %d cells, %d themes\n", file.c_str(), area.theme.n_columns,
			        area.theme.n_rows, area.nthemes);
	}

	/* each sample's area (the first whose first level grid holds the position)
	   and levels; used are the samples with a level in every level grid */
	std::vector<int> used;
	int noutside = 0;
	int nnolevel = 0;
	for (size_t i = 0; i < samples.size(); i++) {
		Sample &s = samples[i];
		for (size_t a = 0; a < areas.size() && s.area < 0; a++)
			if (mbbc_inside(areas[a].level[0], s.lon, s.lat))
				s.area = (int)a;
		s.level.assign(nlevels, NAN);
		s.predicted.assign(nlevels, -1);
		if (s.area < 0) {
			s.status = "outside";
			noutside++;
			continue;
		}
		bool all = true;
		for (int g = 0; g < nlevels; g++) {
			s.level[g] = mbbc_level_at(areas[s.area].level[g], s.lon, s.lat, radius);
			if (!std::isfinite(s.level[g]))
				all = false;
		}
		if (!all) {
			s.status = "too_few_cells";
			nnolevel++;
			continue;
		}
		s.status = "used";
		used.push_back((int)i);
	}
	if (used.empty()) {
		fprintf(stderr, "\nNo sample has a level in every level grid\n");
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_NO_DATA_LOADED);
	}

	/* class means per level grid, from all used samples, and the leave-one-out
	   predictions */
	std::vector<std::vector<double>> mean(nlevels, std::vector<double>(nclasses, NAN));
	std::vector<std::vector<double>> sd(nlevels, std::vector<double>(nclasses, NAN));
	std::vector<int> count(nclasses, 0);
	for (int i : used)
		count[samples[i].cls]++;
	for (int g = 0; g < nlevels; g++) {
		std::vector<double> sum(nclasses, 0.0), sum2(nclasses, 0.0);
		for (int i : used) {
			sum[samples[i].cls] += samples[i].level[g];
			sum2[samples[i].cls] += samples[i].level[g] * samples[i].level[g];
		}
		for (int k = 0; k < nclasses; k++)
			if (count[k] > 0) {
				mean[g][k] = sum[k] / count[k];
				if (count[k] > 1)
					sd[g][k] = sqrt(std::max(0.0, (sum2[k] - sum[k] * sum[k] / count[k]) / (count[k] - 1)));
			}
		for (int i : used) {
			std::vector<double> m = sum;
			std::vector<int> n = count;
			for (int j : used)
				if (group[j] == group[i]) {
					m[samples[j].cls] -= samples[j].level[g];
					n[samples[j].cls]--;
				}
			for (int k = 0; k < nclasses; k++)
				m[k] = n[k] > 0 ? m[k] / n[k] : NAN;
			samples[i].predicted[g] = mbbc_nearest(samples[i].level[g], m);
		}
	}

	std::vector<int> all_levels;
	for (int g = 0; g < nlevels; g++)
		all_levels.push_back(g);

	/* the same with all level grids together */
	if (combine) {
		for (int i : used) {
			std::vector<std::vector<double>> x;
			std::vector<int> t;
			for (int j : used)
				if (group[j] != group[i]) {
					x.push_back(samples[j].level);
					t.push_back(samples[j].cls);
				}
			Discriminant d;
			if (mbbc_fit(x, t, nclasses, all_levels, &d))
				samples[i].predicted_combined = mbbc_classify(d, samples[i].level, all_levels);
		}
	}

	/* the types of the training areas, fitted to the cells inside them, and the
	   class they give to the samples outside: per level grid, then all together */
	std::vector<std::vector<int>> trained_use;
	std::vector<Discriminant> trained_fit;
	if (!training.empty()) {
		std::vector<double> x;
		for (const Area &area : areas)
			for (int i = 0; i < area.level[0].n_columns; i++)
				for (int j = 0; j < area.level[0].n_rows; j++) {
					const int k = mbbc_training_at(training, area.level[0].xmin + i * area.level[0].dx,
					                               area.level[0].ymin + j * area.level[0].dy);
					if (k >= 0 && mbbc_cell_levels(area, i, j, all_levels, &x))
						training[k].x.push_back(x);
				}
		std::vector<std::vector<double>> xs;
		std::vector<int> t;
		for (size_t k = 0; k < training.size(); k++) {
			if ((int)training[k].x.size() < MBBC_MIN_CELLS) {
				fprintf(stderr, "\nThe training areas of %s hold fewer than %d cells with data in every level grid\n",
				        training[k].name.c_str(), MBBC_MIN_CELLS);
				fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
				exit(MB_ERROR_NO_DATA_LOADED);
			}
			xs.insert(xs.end(), training[k].x.begin(), training[k].x.end());
			t.insert(t.end(), training[k].x.size(), (int)k);
		}
		for (int g = 0; g < nlevels; g++)
			trained_use.push_back(std::vector<int>(1, g));
		if (combine)
			trained_use.push_back(all_levels);
		for (const std::vector<int> &use : trained_use) {
			Discriminant d;
			if (!mbbc_fit(xs, t, (int)training.size(), use, &d)) {
				fprintf(stderr, "\nUnable to fit the classes to the training areas %s\n", training_file);
				fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
				exit(MB_ERROR_NO_DATA_LOADED);
			}
			trained_fit.push_back(d);
		}
		for (int i : used) {
			samples[i].in_training = mbbc_training_at(training, samples[i].lon, samples[i].lat) >= 0;
			samples[i].trained.assign(trained_use.size(), -1);
			if (!samples[i].in_training)
				for (size_t u = 0; u < trained_use.size(); u++)
					samples[i].trained[u] =
					    training[mbbc_classify(trained_fit[u], samples[i].level, trained_use[u])].cls;
		}
	}

	/* the class map of each area from its first level grid; classes with too
	   few samples are left out */
	std::vector<double> map_mean = mean[0];
	std::vector<std::string> left_out;
	for (int k = 0; k < nclasses; k++)
		if (count[k] < MBBC_MAP_MIN_SAMPLES) {
			map_mean[k] = NAN;
			left_out.push_back(classes[k]);
		}
	std::vector<std::string> map_files;
	std::vector<std::vector<long>> map_cells(areas.size(), std::vector<long>(nclasses, 0));
	for (size_t a = 0; a < areas.size(); a++) {
		const Grid &grid = areas[a].level[0];
		std::vector<float> cls(grid.value.size(), MB_DEFAULT_GRID_NODATA);
		for (size_t k = 0; k < grid.value.size(); k++)
			if (std::isfinite(grid.value[k])) {
				const int n = mbbc_nearest(grid.value[k], map_mean);
				if (n >= 0) {
					cls[k] = (float)(n + 1);
					map_cells[a][n]++;
				}
			}
		std::string file = std::string(output_root) + (areas[a].name.empty() ? "" : "_" + areas[a].name) + "_level.grd";
		mb_path path;
		snprintf(path, sizeof(path), "%s", file.c_str());
		mb_path projection = "Geographic";
		int error = MB_ERROR_NO_ERROR;
		if (mb_write_gmt_grd(verbose, path, cls.data(), MB_DEFAULT_GRID_NODATA, grid.n_columns, grid.n_rows, grid.xmin,
		                     grid.xmax, grid.ymin, grid.ymax, 1.0, (double)nclasses, grid.dx, grid.dy,
		                     "Longitude (degrees)", "Latitude (degrees)", "Class",
		                     "Sediment classes from the backscatter level", projection, argc, argv,
		                     &error) != MB_SUCCESS) {
			fprintf(stderr, "\nUnable to write the class map %s\n", path);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_WRITE_FAIL);
		}
		map_files.push_back(file);
	}

	/* the class maps from all level grids together and from the training areas
	   (the last fit: all level grids with --combine, else the first only) */
	std::vector<std::string> more_files;
	std::vector<std::vector<long>> more_cells;
	std::string combined_note;
	auto write_map = [&](const Area &area, const char *suffix, const char *title, const Discriminant &d,
	                     const std::vector<int> &use, const std::vector<int> &type_class) {
		const Grid &grid = area.level[0];
		std::vector<float> cls(grid.value.size(), MB_DEFAULT_GRID_NODATA);
		std::vector<long> cells(nclasses, 0);
		std::vector<double> x;
		for (int i = 0; i < grid.n_columns; i++)
			for (int j = 0; j < grid.n_rows; j++)
				if (mbbc_cell_levels(area, i, j, use, &x)) {
					const int k = type_class[mbbc_classify(d, x, use)];
					cls[(size_t)i * grid.n_rows + j] = (float)(k + 1);
					cells[k]++;
				}
		const std::string file = std::string(output_root) + (area.name.empty() ? "" : "_" + area.name) + suffix;
		mb_path path;
		snprintf(path, sizeof(path), "%s", file.c_str());
		mb_path projection = "Geographic";
		int error = MB_ERROR_NO_ERROR;
		if (mb_write_gmt_grd(verbose, path, cls.data(), MB_DEFAULT_GRID_NODATA, grid.n_columns, grid.n_rows, grid.xmin,
		                     grid.xmax, grid.ymin, grid.ymax, 1.0, (double)nclasses, grid.dx, grid.dy,
		                     "Longitude (degrees)", "Latitude (degrees)", "Class", title, projection, argc, argv,
		                     &error) != MB_SUCCESS) {
			fprintf(stderr, "\nUnable to write the class map %s\n", path);
			fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
			exit(MB_ERROR_WRITE_FAIL);
		}
		more_files.push_back(file);
		more_cells.push_back(cells);
	};
	if (combine) {
		std::vector<std::vector<double>> x;
		std::vector<int> t;
		std::vector<int> same;
		for (int k = 0; k < nclasses; k++)
			same.push_back(k);
		for (int i : used)
			if (count[samples[i].cls] >= MBBC_MAP_MIN_SAMPLES) {
				x.push_back(samples[i].level);
				t.push_back(samples[i].cls);
			}
		Discriminant d;
		if (mbbc_fit(x, t, nclasses, all_levels, &d))
			for (const Area &area : areas)
				write_map(area, "_combined.grd", "Sediment classes from all level grids together", d, all_levels, same);
		else
			combined_note = "No class map from all level grids together: too few samples for the discriminant";
	}
	if (!training.empty()) {
		std::vector<int> type_class;
		for (const Training &t : training)
			type_class.push_back(t.cls);
		const size_t u = combine ? trained_use.size() - 1 : 0;
		for (const Area &area : areas)
			write_map(area, "_trained.grd", "Sediment classes from training areas", trained_fit[u], trained_use[u],
			          type_class);
	}

	/* themes: each theme of an area gets the class most common among its
	   samples (on a tie the class with more samples overall, then the lower
	   class number); leave-one-out from the other samples of the theme */
	std::vector<std::vector<std::vector<int>>> theme_count(areas.size());
	std::vector<std::vector<int>> theme_class(areas.size());
	auto majority = [&](const std::vector<int> &n) {
		int best = -1;
		for (int k = 0; k < nclasses; k++)
			if (n[k] > 0 && (best < 0 || n[k] > n[best] || (n[k] == n[best] && count[k] > count[best])))
				best = k;
		return best;
	};
	std::vector<std::string> theme_files(areas.size());
	std::vector<std::vector<long>> theme_cells(areas.size());
	std::vector<std::vector<long>> theme_map_cells(areas.size(), std::vector<long>(nclasses + 1, 0));
	if (any_theme) {
		for (size_t a = 0; a < areas.size(); a++) {
			theme_count[a].assign(areas[a].nthemes + 1, std::vector<int>(nclasses, 0));
			theme_class[a].assign(areas[a].nthemes + 1, -1);
			theme_cells[a].assign(areas[a].nthemes + 1, 0);
		}
		for (int i : used) {
			Sample &s = samples[i];
			const Grid &grid = areas[s.area].theme;
			if (grid.file.empty() || grid.value.empty())
				continue;
			const int ii = (int)nearbyint((s.lon - grid.xmin) / grid.dx);
			const int jj = (int)nearbyint((s.lat - grid.ymin) / grid.dy);
			if (ii < 0 || ii >= grid.n_columns || jj < 0 || jj >= grid.n_rows)
				continue;
			const float v = grid.value[(size_t)ii * grid.n_rows + jj];
			if (std::isfinite(v)) {
				s.theme = (int)v;
				theme_count[s.area][s.theme][s.cls]++;
			}
		}
		for (size_t a = 0; a < areas.size(); a++)
			for (int th = 1; th <= areas[a].nthemes; th++)
				theme_class[a][th] = majority(theme_count[a][th]);
		for (int i : used) {
			Sample &s = samples[i];
			if (s.theme < 1)
				continue;
			std::vector<int> n = theme_count[s.area][s.theme];
			for (int j : used)
				if (group[j] == group[i] && samples[j].area == s.area && samples[j].theme == s.theme)
					n[samples[j].cls]--;
			s.predicted_theme = majority(n);
		}
		for (size_t a = 0; a < areas.size(); a++) {
			const Grid &grid = areas[a].theme;
			if (grid.file.empty())
				continue;
			std::vector<float> cls(grid.value.size(), MB_DEFAULT_GRID_NODATA);
			for (size_t k = 0; k < grid.value.size(); k++)
				if (std::isfinite(grid.value[k])) {
					const int th = (int)grid.value[k];
					cls[k] = (float)(theme_class[a][th] + 1);
					theme_cells[a][th]++;
					theme_map_cells[a][theme_class[a][th] + 1]++;
				}
			theme_files[a] =
			    std::string(output_root) + (areas[a].name.empty() ? "" : "_" + areas[a].name) + "_theme.grd";
			mb_path path;
			snprintf(path, sizeof(path), "%s", theme_files[a].c_str());
			mb_path projection = "Geographic";
			int error = MB_ERROR_NO_ERROR;
			if (mb_write_gmt_grd(verbose, path, cls.data(), MB_DEFAULT_GRID_NODATA, grid.n_columns, grid.n_rows,
			                     grid.xmin, grid.xmax, grid.ymin, grid.ymax, 0.0, (double)nclasses, grid.dx, grid.dy,
			                     "Longitude (degrees)", "Latitude (degrees)", "Class",
			                     "Sediment classes of the acoustic themes (0: no samples)", projection, argc, argv,
			                     &error) != MB_SUCCESS) {
				fprintf(stderr, "\nUnable to write the theme class map %s\n", path);
				fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
				exit(MB_ERROR_WRITE_FAIL);
			}
		}
	}

	/* the report */
	const std::string report_file = std::string(output_root) + "_report.txt";
	FILE *rfp = fopen(report_file.c_str(), "w");
	if (rfp == nullptr) {
		fprintf(stderr, "\nUnable to open the report %s\n", report_file.c_str());
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_OPEN_FAIL);
	}
	fprintf(rfp, "## Sediment classification report generated by program %s\n", program_name);
	fprintf(rfp, "## MB-system Version %s\n", MB_VERSION);
	fprintf(rfp, "## Report format: 1.0\n");
	fprintf(rfp, "## Command:");
	for (int i = 0; i < argc; i++)
		fprintf(rfp, " %s", argv[i]);
	fprintf(rfp, "\n\n");
	fprintf(rfp, "Samples: %s, %d rows; %zu with a position and a class", samples_file, nrows, samples.size());
	if (nskip_position > 0)
		fprintf(rfp, "; %d without a position", nskip_position);
	if (nskip_class > 0)
		fprintf(rfp, "; %d without a %s", nskip_class, grain ? "gravel or mud percentage" : "known label");
	fprintf(rfp, "\n");
	if (!unmapped.empty()) {
		fprintf(rfp, "Labels not in the class map %s:", class_map_file);
		for (const std::string &u : unmapped)
			fprintf(rfp, " \"%s\"", u.c_str());
		fprintf(rfp, "\n");
	}
	fprintf(rfp, "Used: %zu samples with a level in every level grid; %d outside all areas, %d with fewer than %d cells "
	             "holding data within %.1f m\n",
	        used.size(), noutside, nnolevel, MBBC_MIN_CELLS, radius);
	if (grain)
		fprintf(rfp, "Classes from grain sizes (%s, %s): coarse if gravel >= %g %%, else mud-rich if mud >= %g %%, else "
		             "sand\n",
		        grain_columns[0].c_str(), grain_columns[2].c_str(), grain_gravel, grain_mud);
	else
		fprintf(rfp, "Classes from the labels in column %s%s%s\n", label_column.c_str(),
		        strlen(class_map_file) > 0 ? ", merged by the class map " : "", class_map_file);
	if (!group_column.empty()) {
		std::vector<int> g;
		for (int i : used)
			if (std::find(g.begin(), g.end(), group[i]) == g.end())
				g.push_back(group[i]);
		fprintf(rfp, "Groups from column %s: %zu; the samples of a group are left out together, and drawn together for "
		             "the intervals\n",
		        group_column.c_str(), g.size());
	}
	fprintf(rfp, "Level at a sample: median of the grid, smoothed over %d x %d cells, within %.1f m\n\n", smooth > 1 ? smooth : 1,
	        smooth > 1 ? smooth : 1, radius);
	for (size_t a = 0; a < areas.size(); a++) {
		int n = 0;
		for (int i : used)
			if (samples[i].area == (int)a)
				n++;
		fprintf(rfp, "Area %s: %d samples used\n", areas[a].name.empty() ? "(one area)" : areas[a].name.c_str(), n);
		for (int g = 0; g < nlevels; g++)
			fprintf(rfp, "  level grid %d: %s\n", g + 1, areas[a].level[g].file.c_str());
	}
	fprintf(rfp, "\nClass  number  samples\n");
	for (int k = 0; k < nclasses; k++)
		fprintf(rfp, "%-16s %4d %6d\n", classes[k].c_str(), k + 1, count[k]);
	if (nclasses * 5 > (int)used.size())
		fprintf(rfp, "Warning: %d classes for %zu samples; with fewer than about 5 samples per class the accuracies "
		             "mean little (merge classes with --class-map)\n",
		        nclasses, used.size());
	std::vector<double> accuracy(nlevels, NAN);
	/* the samples with a prediction, against it */
	auto report = [&](const std::string &what, const std::function<int(const Sample &)> &predicted, double *result) {
		std::vector<int> truth, pred, grp;
		for (int i : used)
			if (predicted(samples[i]) >= 0) {
				truth.push_back(samples[i].cls);
				pred.push_back(predicted(samples[i]));
				grp.push_back(group[i]);
			}
		mbbc_report_agreement(rfp, what.c_str(), truth, pred, grp, classes, nboot, result);
	};
	for (int g = 0; g < nlevels; g++) {
		fprintf(rfp, "\nLevel grid %d\n", g + 1);
		std::vector<int> order;
		for (int k = 0; k < nclasses; k++) {
			if (std::isfinite(mean[g][k]))
				order.push_back(k);
			fprintf(rfp, "  %-16s mean %8.2f dB", classes[k].c_str(), mean[g][k]);
			if (std::isfinite(sd[g][k]))
				fprintf(rfp, "  sd %6.2f dB", sd[g][k]);
			fprintf(rfp, "\n");
		}
		std::sort(order.begin(), order.end(), [&](int x, int y) { return mean[g][x] < mean[g][y]; });
		if (order.size() > 1) {
			fprintf(rfp, "  class limits (dB):");
			for (size_t k = 1; k < order.size(); k++)
				fprintf(rfp, " %s | %.2f | %s%s", classes[order[k - 1]].c_str(), 0.5 * (mean[g][order[k - 1]] + mean[g][order[k]]),
				        classes[order[k]].c_str(), k + 1 < order.size() ? ";" : "");
			fprintf(rfp, "\n");
		}
		report("  " + loo, [g](const Sample &s) { return s.predicted[g]; }, &accuracy[g]);
	}
	double combined_accuracy = NAN;
	if (combine) {
		fprintf(rfp, "\nAll level grids together (linear discriminant)\n");
		report("  " + loo, [](const Sample &s) { return s.predicted_combined; }, &combined_accuracy);
	}
	for (int g = 1; g < nlevels; g++) {
		fprintf(rfp, "\nSamples predicted differently with level grid %d than with level grid 1:", g + 1);
		int n = 0;
		for (int i : used)
			if (samples[i].predicted[g] != samples[i].predicted[0]) {
				fprintf(rfp, "\n  %s (%s): %s -> %s", samples[i].id.c_str(), classes[samples[i].cls].c_str(),
				        samples[i].predicted[0] >= 0 ? classes[samples[i].predicted[0]].c_str() : "none",
				        samples[i].predicted[g] >= 0 ? classes[samples[i].predicted[g]].c_str() : "none");
				n++;
			}
		fprintf(rfp, "%s\n", n == 0 ? " none" : "");
	}
	std::vector<double> trained_accuracy(trained_use.size(), NAN);
	if (!training.empty()) {
		int n = 0;
		for (int i : used)
			if (samples[i].in_training)
				n++;
		fprintf(rfp, "\nTraining areas: %s\n", training_file);
		for (const Training &t : training) {
			fprintf(rfp, "  %s (class %s): %zu cells, mean level", t.name.c_str(), classes[t.cls].c_str(), t.x.size());
			for (int g = 0; g < nlevels; g++)
				fprintf(rfp, " %.2f", trained_fit[g].mean[&t - &training[0]][0]);
			fprintf(rfp, " dB\n");
		}
		fprintf(rfp, "  %d samples inside the training areas are left out below\n", n);
		for (size_t u = 0; u < trained_use.size(); u++)
			report(u < (size_t)nlevels ? "  samples against training areas, level grid " + std::to_string(u + 1)
			                           : std::string("  samples against training areas, all level grids together"),
			       [u](const Sample &s) { return s.trained[u]; }, &trained_accuracy[u]);
	}
	double theme_accuracy = NAN;
	if (any_theme) {
		for (size_t a = 0; a < areas.size(); a++) {
			if (areas[a].theme.file.empty())
				continue;
			long total = 0;
			for (int th = 1; th <= areas[a].nthemes; th++)
				total += theme_cells[a][th];
			fprintf(rfp, "\nThemes of area %s: %s\n", areas[a].name.empty() ? "(one area)" : areas[a].name.c_str(),
			        areas[a].theme.file.c_str());
			fprintf(rfp, "  theme      cells   share  samples (");
			for (int k = 0; k < nclasses; k++)
				fprintf(rfp, "%s%s", classes[k].c_str(), k + 1 < nclasses ? "/" : ")  class\n");
			for (int th = 1; th <= areas[a].nthemes; th++) {
				if (theme_cells[a][th] == 0)
					continue;
				std::string n;
				for (int k = 0; k < nclasses; k++)
					n += std::to_string(theme_count[a][th][k]) + (k + 1 < nclasses ? "/" : "");
				fprintf(rfp, "  %5d %10ld %6.1f %%  %-20s %s\n", th, theme_cells[a][th],
				        total > 0 ? 100.0 * theme_cells[a][th] / total : 0.0, n.c_str(),
				        theme_class[a][th] >= 0 ? classes[theme_class[a][th]].c_str() : "none (no samples: sample here)");
			}
		}
		std::vector<int> truth, pred, grp;
		int nalone = 0;
		int nnotheme = 0;
		for (int i : used) {
			if (samples[i].theme < 1)
				nnotheme++;
			else if (samples[i].predicted_theme < 0)
				nalone++;
			else {
				truth.push_back(samples[i].cls);
				pred.push_back(samples[i].predicted_theme);
				grp.push_back(group[i]);
			}
		}
		fprintf(rfp, "\nThemes, all areas\n");
		mbbc_report_agreement(rfp, ("  " + loo).c_str(), truth, pred, grp, classes, nboot, &theme_accuracy);
		fprintf(rfp, "  not predictable: %d samples alone in their theme%s, %d without a theme\n", nalone,
		        group_column.empty() ? "" : " (with their group)", nnotheme);
	}
	fprintf(rfp, "\nClass maps from level grid 1 (nearest class mean):\n");
	if (!left_out.empty()) {
		fprintf(rfp, "  left out (fewer than %d samples):", MBBC_MAP_MIN_SAMPLES);
		for (const std::string &l : left_out)
			fprintf(rfp, " %s", l.c_str());
		fprintf(rfp, "\n");
	}
	for (size_t a = 0; a < areas.size(); a++) {
		long total = 0;
		for (int k = 0; k < nclasses; k++)
			total += map_cells[a][k];
		fprintf(rfp, "  %s:", map_files[a].c_str());
		for (int k = 0; k < nclasses; k++)
			fprintf(rfp, " %s %.1f %%%s", classes[k].c_str(), total > 0 ? 100.0 * map_cells[a][k] / total : 0.0,
			        k + 1 < nclasses ? "," : "");
		fprintf(rfp, "\n");
	}
	if (!more_files.empty())
		fprintf(rfp, "Class maps from %s%s%s:\n", more_files.size() > areas.size() || training.empty() ? "all level grids together" : "",
		        more_files.size() > areas.size() ? " and from " : "", training.empty() ? "" : "the training areas");
	if (!combined_note.empty())
		fprintf(rfp, "%s\n", combined_note.c_str());
	for (size_t m = 0; m < more_files.size(); m++) {
		long total = 0;
		for (int k = 0; k < nclasses; k++)
			total += more_cells[m][k];
		fprintf(rfp, "  %s:", more_files[m].c_str());
		for (int k = 0; k < nclasses; k++)
			fprintf(rfp, " %s %.1f %%%s", classes[k].c_str(), total > 0 ? 100.0 * more_cells[m][k] / total : 0.0,
			        k + 1 < nclasses ? "," : "");
		fprintf(rfp, "\n");
	}
	if (any_theme) {
		fprintf(rfp, "Class maps from the themes (class of the theme's samples):\n");
		for (size_t a = 0; a < areas.size(); a++) {
			if (theme_files[a].empty())
				continue;
			long total = 0;
			for (int k = 0; k <= nclasses; k++)
				total += theme_map_cells[a][k];
			fprintf(rfp, "  %s:", theme_files[a].c_str());
			for (int k = 1; k <= nclasses; k++)
				fprintf(rfp, " %s %.1f %%,", classes[k - 1].c_str(), total > 0 ? 100.0 * theme_map_cells[a][k] / total : 0.0);
			fprintf(rfp, " no samples (0) %.1f %%\n", total > 0 ? 100.0 * theme_map_cells[a][0] / total : 0.0);
		}
	}
	const bool report_ok = !ferror(rfp);
	if (fclose(rfp) != 0 || !report_ok) {
		fprintf(stderr, "\nUnable to write the report %s\n", report_file.c_str());
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_WRITE_FAIL);
	}

	/* one line per sample */
	const std::string list_file = std::string(output_root) + "_samples.txt";
	FILE *lfp = fopen(list_file.c_str(), "w");
	if (lfp == nullptr) {
		fprintf(stderr, "\nUnable to open the sample list %s\n", list_file.c_str());
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_OPEN_FAIL);
	}
	fprintf(lfp, "## Sample list generated by program %s\n", program_name);
	fprintf(lfp, "## Sample list format: 1.0\n");
	fprintf(lfp, "# id\tarea\tlongitude\tlatitude\tclass");
	for (int g = 0; g < nlevels; g++)
		fprintf(lfp, "\tlevel_%d\tpredicted_%d", g + 1, g + 1);
	if (!group_column.empty())
		fprintf(lfp, "\tgroup");
	if (combine)
		fprintf(lfp, "\tpredicted_combined");
	for (size_t u = 0; u < trained_use.size(); u++)
		fprintf(lfp, "\ttrained_%s", u < (size_t)nlevels ? std::to_string(u + 1).c_str() : "combined");
	if (any_theme)
		fprintf(lfp, "\ttheme\tpredicted_theme");
	fprintf(lfp, "\tstatus\n");
	for (const Sample &s : samples) {
		fprintf(lfp, "%s\t%s\t%.8f\t%.8f\t%s", s.id.c_str(),
		        s.area >= 0 ? (areas[s.area].name.empty() ? "-" : areas[s.area].name.c_str()) : "-", s.lon, s.lat,
		        classes[s.cls].c_str());
		for (int g = 0; g < nlevels; g++) {
			if (std::isfinite(s.level[g]))
				fprintf(lfp, "\t%.3f", s.level[g]);
			else
				fprintf(lfp, "\tNaN");
			fprintf(lfp, "\t%s", s.predicted[g] >= 0 ? classes[s.predicted[g]].c_str() : "-");
		}
		if (!group_column.empty())
			fprintf(lfp, "\t%s", s.group.empty() ? "-" : s.group.c_str());
		if (combine)
			fprintf(lfp, "\t%s", s.predicted_combined >= 0 ? classes[s.predicted_combined].c_str() : "-");
		for (size_t u = 0; u < trained_use.size(); u++)
			fprintf(lfp, "\t%s", u < s.trained.size() && s.trained[u] >= 0 ? classes[s.trained[u]].c_str() : "-");
		if (any_theme) {
			if (s.theme >= 1)
				fprintf(lfp, "\t%d", s.theme);
			else
				fprintf(lfp, "\t-");
			fprintf(lfp, "\t%s", s.predicted_theme >= 0 ? classes[s.predicted_theme].c_str() : "-");
		}
		fprintf(lfp, "\t%s\n", s.status.c_str());
	}
	const bool list_ok = !ferror(lfp);
	if (fclose(lfp) != 0 || !list_ok) {
		fprintf(stderr, "\nUnable to write the sample list %s\n", list_file.c_str());
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_WRITE_FAIL);
	}

	/* the colour table of the class numbers and the sample positions, for
	   plotting the class maps with mbm_grdplot */
	const std::string cpt_file = std::string(output_root) + ".cpt";
	const std::string xy_file = std::string(output_root) + "_samples.xy";
	FILE *cfp = fopen(cpt_file.c_str(), "w");
	FILE *xfp = cfp != nullptr ? fopen(xy_file.c_str(), "w") : nullptr;
	if (cfp == nullptr || xfp == nullptr) {
		fprintf(stderr, "\nUnable to open the colour table %s or the sample positions %s\n", cpt_file.c_str(),
		        xy_file.c_str());
		if (cfp != nullptr)
			fclose(cfp);
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_OPEN_FAIL);
	}
	fprintf(cfp, "# Colour table of the class numbers generated by program %s\n", program_name);
	fprintf(cfp, "# COLOR_MODEL = RGB\n");
	if (any_theme)
		fprintf(cfp, "0\t%s\t;no samples\n", MBBC_COLOR_NONE);
	for (int k = 0; k < nclasses; k++)
		fprintf(cfp, "%d\t%s\t;%s\n", k + 1, grain ? MBBC_GRAIN_COLORS[k] : MBBC_LABEL_COLORS[k % 12], classes[k].c_str());
	fprintf(cfp, "N\t255/255/255\n");
	fprintf(xfp, "# Positions of the samples used by program %s: longitude latitude\n", program_name);
	for (int i : used)
		fprintf(xfp, "%.8f %.8f\n", samples[i].lon, samples[i].lat);
	const bool cpt_ok = !ferror(cfp) && !ferror(xfp);
	if (fclose(cfp) != 0 || fclose(xfp) != 0 || !cpt_ok) {
		fprintf(stderr, "\nUnable to write the colour table %s or the sample positions %s\n", cpt_file.c_str(),
		        xy_file.c_str());
		fprintf(stderr, "\nProgram <%s> Terminated\n", program_name);
		exit(MB_ERROR_WRITE_FAIL);
	}
	fprintf(stdout, "Plot the class maps with:\n");
	std::vector<std::string> plot_maps = map_files;
	plot_maps.insert(plot_maps.end(), more_files.begin(), more_files.end());
	for (const std::string &f : theme_files)
		if (!f.empty())
			plot_maps.push_back(f);
	for (const std::string &f : plot_maps) {
		const std::string plot_root = f.substr(0, f.size() - 4) + "_plot";
		fprintf(stdout, "  mbm_grdplot -I%s -G1 -W%s -MXSc0.15 -MXGblack -MXI%s -O%s -V\n", f.c_str(),
		        cpt_file.c_str(), xy_file.c_str(), plot_root.c_str());
		fprintf(stdout, "  ./%s.cmd\n", plot_root.c_str());
	}

	if (verbose > 0) {
		fprintf(stderr, "%zu samples used in %zu areas; %s accuracy:", used.size(), areas.size(), loo.c_str());
		for (int g = 0; g < nlevels; g++)
			fprintf(stderr, " %.2f", accuracy[g]);
		if (combine)
			fprintf(stderr, ", together %.2f", combined_accuracy);
		if (!training.empty())
			fprintf(stderr, "; from the training areas:");
		for (double v : trained_accuracy)
			fprintf(stderr, " %.2f", v);
		if (any_theme)
			fprintf(stderr, ", themes %.2f", theme_accuracy);
		fprintf(stderr, "\nReport %s, sample list %s, class maps", report_file.c_str(), list_file.c_str());
		for (const std::string &f : map_files)
			fprintf(stderr, " %s", f.c_str());
		for (const std::string &f : more_files)
			fprintf(stderr, " %s", f.c_str());
		for (const std::string &f : theme_files)
			if (!f.empty())
				fprintf(stderr, " %s", f.c_str());
		fprintf(stderr, "\n");
	}

	exit(MB_ERROR_NO_ERROR);
}
/*--------------------------------------------------------------------*/
