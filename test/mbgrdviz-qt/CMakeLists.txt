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

# Tests of mbgrdviz-qt. mbgrdviz_qt_test runs without drawing (null backend,
# offscreen platform): the main window menus, sites and routes saved and read
# again through the shared mbgrdviz core, and the navigation of 40 copies of a
# real file; with --gl (the legacy OpenGL backend) or --rhi (QRhi), which need a
# display and are not run by ctest, also the comparison with files the Motif
# mbgrdviz saved; each mode exits with 77 (skipped) where the build lacks its
# backend; without drawing it also checks that a tool it starts gets
# --renderer's value as MB_RENDERER.
# mbgrdviz_qt_test.py checks the usage text, a bad option and --renderer
# (60 s per run).

if(APPLE)
  list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(mbgrdviz_qt_test mbgrdviz_qt_test.cc)
set_target_properties(mbgrdviz_qt_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbgrdviz_qt_test PRIVATE mbgrdviz-qt-ui)
target_include_directories(mbgrdviz_qt_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../mbview-qt")

add_test(NAME mbgrdviz_qt_test COMMAND mbgrdviz_qt_test ${CMAKE_CURRENT_BINARY_DIR}
         "${CMAKE_SOURCE_DIR}/test/utilities/testdata/mb56/nbp1403-filtered-em120.mb56" 56)
set_tests_properties(mbgrdviz_qt_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME mbgrdviz_qt_usage_test COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/mbgrdviz_qt_test.py")
  set_tests_properties(mbgrdviz_qt_usage_test PROPERTIES ENVIRONMENT "MBGRDVIZ_QT=$<TARGET_FILE:mbgrdviz-qt>"
                                                         TIMEOUT 120)
endif()

# mbgrdviz inside another program's window (null backend, offscreen platform)
add_executable(mbgrdviz_qt_embed_test mbgrdviz_qt_embed_test.cc)
set_target_properties(mbgrdviz_qt_embed_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbgrdviz_qt_embed_test PRIVATE mbgrdviz-qt-ui)
add_test(NAME mbgrdviz_qt_embed_test COMMAND mbgrdviz_qt_embed_test)
set_tests_properties(mbgrdviz_qt_embed_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
