#------------------------------------------------------------------------------
#    The MB-system:  CMakeLists.txt   7 November 2026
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

# Tests of mbeditviz-qt. mbeditviz_qt_test runs without drawing (null backend,
# offscreen platform): ctest checks the windows without data, with --copies it
# loads, grids and unloads 40 copies of a real file and erases and restores
# soundings of an area picked in the map, and with --bounds it checks the port
# and starboard points of pings with usable beams (mb56), with null beams only
# (mb172) and without beams (mb192); --data does the same as --copies with a
# datalist (not run by ctest).
# mbeditviz_qt_test.py checks the usage text and --renderer (60 s per run).

if(APPLE)
  list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(mbeditviz_qt_test mbeditviz_qt_test.cc)
set_target_properties(mbeditviz_qt_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbeditviz_qt_test PRIVATE mbeditviz-qt-ui)
target_include_directories(mbeditviz_qt_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../mbview-qt")

add_test(NAME mbeditviz_qt_test COMMAND mbeditviz_qt_test)
set_tests_properties(mbeditviz_qt_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME mbeditviz_qt_data_test COMMAND mbeditviz_qt_test --copies
         "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56 40)
set_tests_properties(mbeditviz_qt_data_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
add_test(NAME mbeditviz_qt_bounds_test COMMAND mbeditviz_qt_test --bounds
         "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56
         "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb172/TN136HS.309.snipped.mb172" 172
         "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb192/TN136HS.309.snipped.mb192" 192)
set_tests_properties(mbeditviz_qt_bounds_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

# mbeditviz inside another program's window (null backend, offscreen platform;
# with --data and a datalist also swath data, not run by ctest)
add_executable(mbeditviz_qt_embed_test mbeditviz_qt_embed_test.cc)
set_target_properties(mbeditviz_qt_embed_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbeditviz_qt_embed_test PRIVATE mbeditviz-qt-ui)
add_test(NAME mbeditviz_qt_embed_test COMMAND mbeditviz_qt_embed_test)
set_tests_properties(mbeditviz_qt_embed_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME mbeditviz_qt_usage_test COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/mbeditviz_qt_test.py")
  set_tests_properties(mbeditviz_qt_usage_test PROPERTIES ENVIRONMENT
                       "MBEDITVIZ_QT=$<TARGET_FILE:mbeditviz-qt>;QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()

# footprint gridding with a real multibeam file read through its .fbt file: the
# type and beam widths of the sonar, the weights of each sounding in the grid, and the
# depths and standard deviations of the cells
add_executable(mbeditviz_qt_footprint_test mbeditviz_qt_footprint_test.cc)
set_target_properties(mbeditviz_qt_footprint_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbeditviz_qt_footprint_test PRIVATE mbeditviz-qt-ui)
add_test(NAME mbeditviz_qt_footprint_test
         COMMAND mbeditviz_qt_footprint_test $<TARGET_FILE:mbinfo> $<TARGET_FILE:mbcopy>
                 "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56 2.0 1.0)
set_tests_properties(mbeditviz_qt_footprint_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# the depth and the standard deviation of each cell of the grid with the simple mean
# and with shoal bias, compared with the soundings of three copies of a real file, for
# new grids and after edits, and a grid with too many cells
add_executable(mbeditviz_qt_cells_test mbeditviz_qt_cells_test.cc)
set_target_properties(mbeditviz_qt_cells_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbeditviz_qt_cells_test PRIVATE mbeditviz-qt-ui)
target_include_directories(mbeditviz_qt_cells_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../mbview-qt")
add_test(NAME mbeditviz_qt_cells_test
         COMMAND mbeditviz_qt_cells_test "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56)
set_tests_properties(mbeditviz_qt_cells_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# the positions of the soundings in the grid, and the grid with footprints, from
# one thread and from several, with the pings of a real file 40 times over, then
# the grid after edits of soundings, one by one and together, and what the sparse
# voxel filter flags; with a datalist instead of --repeat also with other swath
# data (not run by ctest)
add_executable(mbeditviz_qt_threads_test mbeditviz_qt_threads_test.cc)
set_target_properties(mbeditviz_qt_threads_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbeditviz_qt_threads_test PRIVATE mbeditviz-qt-ui)
add_test(NAME mbeditviz_qt_threads_test
         COMMAND mbeditviz_qt_threads_test --repeat $<TARGET_FILE:mbinfo>
                 "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56 40)
set_tests_properties(mbeditviz_qt_threads_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
