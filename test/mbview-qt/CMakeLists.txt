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

# Tests of the mbview-qt library. ctest runs the checks without drawing (null
# backend, offscreen platform). mbview_qt_test --gl checks drawing and picks with
# the legacy OpenGL backend and --rhi with the QRhi backend, each where it is
# built, and --show opens a window to use by hand; they need a display and are
# not run by ctest.

if(APPLE)
  list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)

# the OpenGL modes of the three tests use QOpenGLWidget, where the legacy
# OpenGL drawing is built (src/mbview-qt sets MBVQ_GL)
set(mbvq_test_gl)
if(MBVQ_GL)
  find_package(Qt6 REQUIRED COMPONENTS OpenGLWidgets)
  set(mbvq_test_gl Qt6::OpenGLWidgets)
endif()

set(CMAKE_AUTOMOC ON)

add_executable(mbview_qt_test mbview_qt_test.cc mbview_qt_test_core.c)
set_target_properties(mbview_qt_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbview_qt_test PRIVATE mbview-qt mbaux mbio Qt6::Widgets ${mbvq_test_gl} ${MB_SYSLIBS})

add_test(NAME mbview_qt_test COMMAND mbview_qt_test --null)
set_tests_properties(mbview_qt_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The mouse buttons that Shift and Control stand for, without a window.
add_executable(mbview_qt_input_test mbview_qt_input_test.cc)
set_target_properties(mbview_qt_input_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbview_qt_input_test PRIVATE mbview-qt mbio Qt6::Widgets ${mbvq_test_gl} ${MB_SYSLIBS})

add_test(NAME mbview_qt_input_test COMMAND mbview_qt_input_test)
set_tests_properties(mbview_qt_input_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The 3D soundings window: ctest runs the checks without drawing;
# --gl and --time (where the legacy OpenGL drawing is built), --rhi (the QRhi
# backend, where it is built) and --show need a display.
add_executable(mbview_qt_soundings_test mbview_qt_soundings_test.cc)
set_target_properties(mbview_qt_soundings_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbview_qt_soundings_test PRIVATE mbview-qt mbio Qt6::Widgets ${mbvq_test_gl} ${MB_SYSLIBS})

add_test(NAME mbview_qt_soundings_test COMMAND mbview_qt_soundings_test --null)
set_tests_properties(mbview_qt_soundings_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# the same for screens of other pixel ratios, where the cursor that shows the
# reach of the Erase and Restore modes has another size
foreach(ratio 1.5 2)
  add_test(NAME mbview_qt_soundings_test_ratio${ratio} COMMAND mbview_qt_soundings_test --null)
  set_tests_properties(mbview_qt_soundings_test_ratio${ratio} PROPERTIES
                       ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=${ratio}" TIMEOUT 60)
endforeach()

# Maps and the 3D soundings editor inside another program's window: ctest runs
# the checks without drawing; --gl (where the legacy OpenGL drawing is built)
# needs a display.
add_executable(mbview_qt_embed_test mbview_qt_embed_test.cc)
set_target_properties(mbview_qt_embed_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbview_qt_embed_test PRIVATE mbview-qt mbio Qt6::Widgets ${mbvq_test_gl} ${MB_SYSLIBS})

add_test(NAME mbview_qt_embed_test COMMAND mbview_qt_embed_test --null)
set_tests_properties(mbview_qt_embed_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The choice of the backend from the command line, in every build: --option
# checks the option --renderer of the programs on argument lists, its
# precedence over MB_RENDERER and the lines on stderr, in processes of its own
# (--choose), without a window and with its own watchdog. The start-up check:
# --decide its decision with scripted probes on the four platforms, --restart
# the restart by exec (POSIX) and as a waited child, --check the programs'
# path through the check with the test hooks, each row in a process of its own
# (a row this build cannot reach is skipped), and, with QRhi, --platform the
# real platform and probe on the offscreen platform. --check --row10, --probe
# and --chain need a display; ctest does not run them.
add_executable(mbview_qt_choice_test mbview_qt_choice_test.cc)
set_target_properties(mbview_qt_choice_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(mbview_qt_choice_test PRIVATE mbview-qt mbaux mbio Qt6::Widgets ${mbvq_test_gl} ${MB_SYSLIBS})

add_test(NAME mbview_qt_choice_option COMMAND mbview_qt_choice_test --option)
set_tests_properties(mbview_qt_choice_option PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
add_test(NAME mbview_qt_choice_decide COMMAND mbview_qt_choice_test --decide)
add_test(NAME mbview_qt_choice_restart COMMAND mbview_qt_choice_test --restart)
add_test(NAME mbview_qt_choice_check COMMAND mbview_qt_choice_test --check)
set_tests_properties(mbview_qt_choice_decide mbview_qt_choice_restart mbview_qt_choice_check
                     PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# The QRhi backend, where it is built (src/mbview-qt sets MBVQ_RHI): four
# headless modes on the offscreen platform, each with its own watchdog, and on
# Windows --check-device, the device that the start-up check leaves open. The
# Metal mode returns 77 (skipped) where no Metal QRhi can be made,
# --check-device where no Direct3D 11 one can. --display, --quit and the two
# benches, --bench and --bench-soundings (frame times, also of the legacy
# OpenGL backend where the legacy OpenGL drawing is built), draw in a window
# and need a display; they are not run by ctest.
if(MBVQ_RHI)
  add_executable(mbview_qt_rhi_test mbview_qt_rhi_test.cc)
  set_target_properties(mbview_qt_rhi_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  target_link_libraries(mbview_qt_rhi_test PRIVATE mbview-qt mbaux mbio Qt6::Widgets ${MB_SYSLIBS})
  add_test(NAME mbview_qt_rhi_model COMMAND mbview_qt_rhi_test --model)
  add_test(NAME mbview_qt_rhi_widgets COMMAND mbview_qt_rhi_test --widgets)
  add_test(NAME mbview_qt_rhi_null COMMAND mbview_qt_rhi_test --render-null)
  set_tests_properties(mbview_qt_rhi_model mbview_qt_rhi_widgets mbview_qt_rhi_null
                       PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
  # the widgets again at a pixel ratio of 2, where the profile view's cap is
  # half as wide
  add_test(NAME mbview_qt_rhi_widgets_ratio2 COMMAND mbview_qt_rhi_test --widgets)
  set_tests_properties(mbview_qt_rhi_widgets_ratio2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=2"
                                                               TIMEOUT 60)
  add_test(NAME mbview_qt_choice_platform COMMAND mbview_qt_choice_test --platform)
  set_tests_properties(mbview_qt_choice_platform PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
  if(APPLE)
    add_test(NAME mbview_qt_rhi_metal COMMAND mbview_qt_rhi_test --render-metal)
    set_tests_properties(mbview_qt_rhi_metal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60
                                                        SKIP_RETURN_CODE 77)
  endif()
  if(WIN32)
    # not offscreen, where no view gets a QRhi; it shows no window
    add_test(NAME mbview_qt_rhi_check_device COMMAND mbview_qt_rhi_test --check-device)
    set_tests_properties(mbview_qt_rhi_check_device PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows" TIMEOUT 60
                                                               SKIP_RETURN_CODE 77)
  endif()
endif()
