#------------------------------------------------------------------------------
#    The MB-system:  CMakeLists.txt   9 November 2026
#
#    Copyright (c) 2026 by
#    Christian dos Santos Ferreira
#      MARUM
#      University of Bremen
#      Bremen Germany
#    David W. Caress (caress@mbari.org)
#      Monterey Bay Aquarium Research Institute
#      Moss Landing, California, USA
#    Dale N. Chayes
#      Center for Coastal and Ocean Mapping
#      University of New Hampshire
#      Durham, New Hampshire, USA
#
#    MB-System was created by Caress and Chayes in 1992 at the
#      Lamont-Doherty Earth Observatory
#      Columbia University
#      Palisades, NY 10964
#
#    See README.md file for copying and redistribution conditions.
#------------------------------------------------------------------------------

# The window and embedding tests of mbwcdview, run by test/python/mbwcdview_test.py, which writes the synthetic files.

if(APPLE)
  list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(mbwcdview_window_test mbwcdview_window_test.cc)

set_target_properties(mbwcdview_window_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

# mbrenderer for the test hooks of the start-up check
target_link_libraries(mbwcdview_window_test PRIVATE mbwcdview-ui mbrenderer)

add_executable(mbwcdview_embed_test mbwcdview_embed_test.cc)

set_target_properties(mbwcdview_embed_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

target_link_libraries(mbwcdview_embed_test PRIVATE mbwcdview-ui)
