bin_PROGRAMS = mbphotomosaic mbgetphotocorrection mbphotogrammetry mbimagecorrect mbtiff2png mbphoto2tiles
# bin_PROGRAMS += mbimagelist
bin_SCRIPTS = mbm_makeimagelist

include_HEADERS =

AM_CPPFLAGS =
AM_CPPFLAGS += -I${top_srcdir}/src/mbio
AM_CPPFLAGS += -I${top_srcdir}/src/mbaux
AM_CPPFLAGS += ${opencv4_CPPFLAGS}

AM_LDFLAGS =

LIBS =
LIBS += $(top_builddir)/src/mbio/libmbio.la
LIBS += $(top_builddir)/src/mbaux/libmbaux.la
LIBS += ${opencv4_LIBS}

mbphotomosaic_SOURCES = mbphotomosaic.cc
mbgetphotocorrection_SOURCES = mbgetphotocorrection.cc
mbphotogrammetry_SOURCES = mbphotogrammetry.cc
mbimagecorrect_SOURCES = mbimagecorrect.cc
# mbimagelist_SOURCES = mbimagelist.cc
mbtiff2png_SOURCES = mbtiff2png.cc
mbphoto2tiles_SOURCES = mbphoto2tiles.cc
# the header-only logger of mbmesh, which needs C++17
mbphoto2tiles_CXXFLAGS = -std=c++17
mbphoto2tiles_CPPFLAGS = $(AM_CPPFLAGS) -I${top_srcdir}/src/mbmesh/include
# and the Draco compression of the tiles of the surface, shared with mbmesh, mbgrd2gltf and mbglb2tiles (src/mbdraco)
mbphoto2tiles_CPPFLAGS += -I${top_srcdir}/src/mbdraco
mbphoto2tiles_LDADD = $(top_builddir)/src/mbdraco/libmbdraco.la
