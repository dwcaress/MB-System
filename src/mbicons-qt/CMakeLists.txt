#------------------------------------------------------------------------------
#    The MB-system:  CMakeLists.txt   5 December 2026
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

# mbicons-qt: the application icons of the Qt6 tools (CMake only, built with
# -DbuildQt6Tools=ON before the tools). Two styles, chosen with the option
# qt6IconStyle: vintage (the default, after the MB-System logo) and apple (the
# same pictures on a glossy macOS-style tile). svg/<style>/<tool>.svg is the
# source of icons/<style>/<size>x<size>/<tool>.png, made by render_icons.sh and
# kept in the repository. A tool's CMakeLists.txt calls
#   mb_qt_app_icon(<target> <tool> "<one-line description>")
# and its main() calls mbicons::set_application_icon("<tool>") right after
# the QApplication is made (mb_icons_qt.h).

if(APPLE)
  list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
endif()

find_package(Qt6 REQUIRED COMPONENTS Gui)

add_library(mbicons-qt STATIC mb_icons_qt.cc mb_icons_qt.h)
target_include_directories(mbicons-qt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mbicons-qt PUBLIC Qt6::Gui)

if(NOT qt6IconStyle STREQUAL "vintage" AND NOT qt6IconStyle STREQUAL "apple")
  message(FATAL_ERROR "qt6IconStyle is ${qt6IconStyle}; use vintage or apple")
endif()
message(STATUS "Qt6 tool icons: ${qt6IconStyle}")
set(MB_QT_ICONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/icons/${qt6IconStyle}" CACHE INTERNAL "Directory of the Qt6 tool icons")
set(MB_QT_ICON_SIZES 16 22 24 32 48 64 128 256 512 CACHE INTERNAL "Sizes of the Qt6 tool icons")

# Embeds the icons of <tool> in <target> under :/mbicons/<tool>/ and links the
# helper. On freedesktop systems (Linux, BSD) it also installs the icons in
# the hicolor theme and a desktop entry <tool>.desktop: the desktop shows the
# installed icon for the Wayland application id set by the helper.
function(mb_qt_app_icon target tool comment)
  set(files "")
  foreach(size IN LISTS MB_QT_ICON_SIZES)
    list(APPEND files "${MB_QT_ICONS_DIR}/${size}x${size}/${tool}.png")
  endforeach()
  qt6_add_resources(${target} mbicons_app_icon PREFIX "/mbicons/${tool}" BASE "${MB_QT_ICONS_DIR}" FILES
                    ${files})
  target_link_libraries(${target} PRIVATE mbicons-qt)
  if(UNIX AND NOT APPLE)
    foreach(size IN LISTS MB_QT_ICON_SIZES)
      install(FILES "${MB_QT_ICONS_DIR}/${size}x${size}/${tool}.png"
              DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${size}x${size}/apps)
    endforeach()
    set(MB_ICON_TOOL "${tool}")
    set(MB_ICON_COMMENT "${comment}")
    set(MB_ICON_EXEC "${CMAKE_INSTALL_FULL_BINDIR}/${tool}")
    configure_file("${CMAKE_SOURCE_DIR}/src/mbicons-qt/mbicons-qt.desktop.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/${tool}.desktop" @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${tool}.desktop" DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
  endif()
endfunction()
