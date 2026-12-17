#------------------------------------------------------------------------------
#    The MB-system:  CMakeLists.txt   16 June 2025
#
#    Copyright (c) 2023-2025 by
#    David W. Caress (caress@mbari.org)
#      Monterey Bay Aquarium Research Institute
#      Moss Landing, California, USA
#    Dale N. Chayes 
#      Center for Coastal and Ocean Mapping
#      University of New Hampshire
#      Durham, New Hampshire, USA
#    Christian dos Santos Ferreira
#      MARUM
#      University of Bremen
#      Bremen Germany
#      
#    MB-System was created by Caress and Chayes in 1992 at the
#      Lamont-Doherty Earth Observatory
#      Columbia University
#      Palisades, NY 10964
#
#    See README.md file for copying and redistribution conditions.
#------------------------------------------------------------------------------
#
# To build MB-System from source using CMake do (example):
#
# mkdir build
# cd build
# cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ..
#
# CMAKE_BUILD_TYPE can be: empty, Debug, Release, RelWithDebInfo or MinSizeRel
#
#------------------------------------------------------------------------------
#
# Three optional documentation targets are not part of the default build (the
# "all" target) and must be built explicitly. All require Homebrew (or
# equivalent) installs of pandoc and weasyprint; htmldocs additionally
# requires groff and perl. If any required tool is missing, CMake prints a
# status message at configure time and the target is simply unavailable.
#
#   brew install pandoc weasyprint groff
#
# - changelog: regenerates the top-level ChangeLog.html and ChangeLog.pdf
#   from ChangeLog.md (via pandoc + weasyprint), replacing the previously
#   manual MacDown export workflow.
#
#     cmake --build . --target changelog
#
# - buildandinstall: regenerates the top-level BuildAndInstall.pdf from
#   BuildAndInstall.md (via pandoc + weasyprint, using ChangeLog_style.css plus
#   the print overrides in src/htmlsrc/BuildAndInstall_print.css), replacing
#   the previously manual MacDown export workflow.
#
#     cmake --build . --target buildandinstall
#
# - htmldocs: regenerates src/html/*.html and src/html/*.pdf from the man
#   pages in src/man/ plus ChangeLog.md/COPYING.md/GPL.md (via man2html,
#   groff, and pandoc + weasyprint), replacing the previously manual
#   make_mbhtml workflow.
#
#     cmake --build . --target htmldocs
#
#------------------------------------------------------------------------------

message("----------------------------------------------------------")
message("MB-System")
message("CMake Build System")
message("David Caress (Monterey Bay Aquarium Research Institute)")
message("Johannes Schauer (University of Weurzburg)")
message("Tom O'Reilly (Monterey Bay Aquarium Research Institute)")
message("----------------------------------------------------------")
message("CMake version: ${CMAKE_VERSION}")
message("Set install directory using -DCMAKE_INSTALL_PREFIX=directory (default is /usr/local)")
message("The default build mode is release (optimized for performance, not debuggable).")
message("Enable debugging with -DCMAKE_BUILD_TYPE=Debug")
message("Build shared/static libraries with -DBUILD_SHARED_LIBS=ON/OFF")
message("Disable building graphical utilities with -DbuildGUIs=OFF")
message("Disable building TRN software with -DbuildTRN=OFF")
message("Disable building photomosaicing software with -DbuildOpenCV=OFF")
message("Disable supporting GSF format data with -DbuildGSF=OFF")
message("Build Qt-based GUIs with -DbuildQt=ON")
message("Build the Qt6 tools (mbwcdview, mbvelocitytool-qt, mbedit-qt, mbnavedit-qt, mbgrdviz-qt, mbeditviz-qt, mbnavadjust-qt) with -DbuildQt6Tools=ON")
message("Draw the graphics of the Qt6 tools with OpenGL instead of QRhi with -DbuildQt6Rhi=OFF")
message("Also build the OpenGL drawing of the Qt6 tools (MB_RENDERER=legacy-gl) with -DbuildQt6LegacyGL=ON (default except on macOS)")
message("Choose the application icons of the Qt6 tools with -Dqt6IconStyle=vintage (default) or -Dqt6IconStyle=apple")
message("Build deprecated programs with -DbuildDeprecated=ON")
message("Disable unit tests with -DbuildTests=OFF (run unit tests with make test)")
message("Specify OTPS install location with -DotpsDir=directory")
message("Print out all CMake variables with -Dverbose=1")
message("----------------------------------------------------------")

# Define minimum CMake version required
cmake_minimum_required(VERSION 3.16)

# Export compile commands for IDE tools
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Define project
project(MB-System 
        DESCRIPTION "Open Source software for the processing and display of seafloor mapping data"
        HOMEPAGE_URL https://www.mbari.org/technology/mb-system/ 
        LANGUAGES C CXX )

# Disallow in-source builds
get_filename_component (srcdir "${CMAKE_SOURCE_DIR}" REALPATH)
get_filename_component (bindir "${CMAKE_BINARY_DIR}" REALPATH)
if (${srcdir} STREQUAL ${bindir})
  message(FATAL_ERROR "In-source builds are not allowed. "
  "Please create a directory and run cmake from there, passing the path "
  "to this source directory as the last argument. This process created "
  "the file `CMakeCache.txt' and the directory `CMakeFiles' in ${srcdir}. "
  "Please remove them.")
endif (${srcdir} STREQUAL ${bindir})

add_compile_definitions(CMAKE_BUILD_SYSTEM=1)

# Platform system libraries linked by MB-System libraries and programs.
# libm and pthreads are separate libraries on POSIX systems and on MinGW,
# but MSVC has the math functions built into its C runtime and has no
# libm or libpthread to link against.
if(MSVC)
  set(MB_SYSLIBS "")
else()
  set(MB_SYSLIBS m pthread)
endif()

if (CMAKE_C_BYTE_ORDER STREQUAL "LITTLE_ENDIAN")
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DBYTESWAPPED")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DBYTESWAPPED")
endif()

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/build-utils")
option(BUILD_SHARED_LIBS "Build and link with shared libraries" ON)

option(buildGSF "build GSF library" ON)
option(buildGUIs "build graphical tools" ON)
option(buildOpenCV "build OpenCV tools" ON)
option(buildTRN "build MBTRN tools" ON)
option(buildTRNLCM "build MBTRN LCM tools" OFF)
option(buildTrnNoRand "build with TRN_NORAND (random seed disabled)" OFF)
option(buildPCL "build point-cloud-library tools" OFF)
option(buildQt "build Qt tools" OFF)
option(buildQt6Tools "build the Qt6 tools (mbwcdview, mbvelocitytool-qt, mbedit-qt, mbnavedit-qt, mbview-qt, mbgrdviz-qt, mbeditviz-qt, mbnavadjust-qt)" OFF)
option(buildQt6Rhi "draw the graphics of the Qt6 tools with QRhi (Metal, Direct3D, OpenGL) when Qt 6.8 or later, Qt Shader Tools and Qt's private Gui headers are found" ON)
set(qt6IconStyle "vintage" CACHE STRING "application icons of the Qt6 tools: vintage (after the MB-System logo) or apple (glossy macOS style)")
set_property(CACHE qt6IconStyle PROPERTY STRINGS vintage apple)
if(APPLE)
  option(buildQt6LegacyGL "also build the OpenGL drawing of the Qt6 tools, chosen with MB_RENDERER=legacy-gl" OFF)
else()
  option(buildQt6LegacyGL "also build the OpenGL drawing of the Qt6 tools, chosen with MB_RENDERER=legacy-gl" ON)
endif()
option(buildTests "build unit tests exercised by make test" ON)
option(buildGeoGCTP "build with GCTP GeoCon implementation" OFF)
option(buildGeoPROJ "build with PROJ GeoCon implementation" ON)

if (DEFINED CACHE{otpsDir})
  set(otpsDir $CACHE{otpsDir})
else()
  set(otpsDir "/usr/local/src/otps")
endif()

if(APPLE)
	execute_process(
		COMMAND sw_vers -productVersion
		OUTPUT_VARIABLE MACOS_VERSION
		OUTPUT_STRIP_TRAILING_WHITESPACE
		ERROR_QUIET
	)
	find_program(MACOS_HAVE_HOMEBREW NAMES brew)
	find_program(MACOS_HAVE_MACPORTS NAMES port)
	
	if(${MACOS_VERSION} VERSION_LESS "16")
		if (MACOS_HAVE_MACPORTS)
			set(MACOS_USE_MACPORTS TRUE)
			set(MACOS_USE_HOMEBREW FALSE)
		elseif (MACOS_HAVE_HOMEBREW)
			set(MACOS_USE_MACPORTS FALSE)
			set(MACOS_USE_HOMEBREW TRUE)
		else()
			set(MACOS_USE_MACPORTS FALSE)
			set(MACOS_USE_HOMEBREW FALSE)
		endif()
		message("MacOS 15 Sequoia or prior detected")
	else()
		if (MACOS_HAVE_HOMEBREW)
			set(MACOS_USE_MACPORTS FALSE)
			set(MACOS_USE_HOMEBREW TRUE)
		elseif (MACOS_HAVE_MACPORTS)
			set(MACOS_USE_MACPORTS TRUE)
			set(MACOS_USE_HOMEBREW FALSE)
		else()
			set(MACOS_USE_MACPORTS FALSE)
			set(MACOS_USE_HOMEBREW FALSE)
		endif()
		message("MacOS 26 Tahoe or later detected")
	endif()
	if(MACOS_HAVE_HOMEBREW)
		message("MacOS: package manager Homebrew is installed")
	endif()
	if(MACOS_HAVE_MACPORTS)
		message("MacOS: package manager MacPorts is installed")
	endif()
	if(MACOS_USE_HOMEBREW)
		message("MacOS: using packages installed with Homebrew")
	endif()
	if(MACOS_USE_MACPORTS)
		message("MacOS: using packages installed with MacPorts")
	endif()

	option(macosUseMbMesa "MacOS+Homebrew: use the private mb-mesa/mb-mesa-glu kegs (a pinned Mesa version) for OpenGL instead of the standard Homebrew mesa/mesa-glu formulae" OFF)
	# MBMESA_PREFIX/MBMESAGLU_PREFIX can be passed directly (eg. by the
	# mbsystem-beta Homebrew formula, via Formula["mb-mesa"].opt_prefix in
	# Ruby) - this must work without shelling out to `brew`, because the
	# `brew` command itself is NOT on PATH inside a Homebrew build sandbox.
	# Falling back to `brew --prefix` below is only for interactive/manual
	# builds run from a normal shell, where `brew` is reachable.
	if(macosUseMbMesa)
		if(NOT DEFINED MBMESA_PREFIX)
			execute_process(
				COMMAND brew --prefix mb-mesa
				OUTPUT_VARIABLE MBMESA_PREFIX
				OUTPUT_STRIP_TRAILING_WHITESPACE
				RESULT_VARIABLE MBMESA_PREFIX_RESULT
				ERROR_QUIET
			)
			if(NOT MBMESA_PREFIX_RESULT EQUAL 0)
				message(FATAL_ERROR "macosUseMbMesa is ON but MBMESA_PREFIX was not set and "
					"'brew --prefix mb-mesa' failed - either pass -DMBMESA_PREFIX=<path> "
					"directly, or install dwcaress/mbsystem/mb-mesa")
			endif()
		endif()
		if(NOT EXISTS "${MBMESA_PREFIX}")
			message(FATAL_ERROR "macosUseMbMesa is ON but MBMESA_PREFIX ('${MBMESA_PREFIX}') "
				"does not exist")
		endif()
		message("MacOS: using private mb-mesa keg at ${MBMESA_PREFIX} for OpenGL "
			"(remove this option once the standard mesa formula is fixed upstream)")

		# mb-mesa-glu is built against mb-mesa's own libGL. Using it here is not
		# optional: linking mbview against mb-mesa's libGL while pulling GLU from
		# the standard mesa-glu (built against the standard mesa) loads two
		# separate libGL images in the same process, so GLU calls (eg.
		# gluPerspective) silently no-op against an unbound GL context - this is
		# what caused mbgrdviz's 3D perspective view to render blank.
		if(NOT DEFINED MBMESAGLU_PREFIX)
			execute_process(
				COMMAND brew --prefix mb-mesa-glu
				OUTPUT_VARIABLE MBMESAGLU_PREFIX
				OUTPUT_STRIP_TRAILING_WHITESPACE
				RESULT_VARIABLE MBMESAGLU_PREFIX_RESULT
				ERROR_QUIET
			)
			if(NOT MBMESAGLU_PREFIX_RESULT EQUAL 0)
				message(FATAL_ERROR "macosUseMbMesa is ON but MBMESAGLU_PREFIX was not set and "
					"'brew --prefix mb-mesa-glu' failed - either pass -DMBMESAGLU_PREFIX=<path> "
					"directly, or install dwcaress/mbsystem/mb-mesa-glu")
			endif()
		endif()
		if(NOT EXISTS "${MBMESAGLU_PREFIX}")
			message(FATAL_ERROR "macosUseMbMesa is ON but MBMESAGLU_PREFIX "
				"('${MBMESAGLU_PREFIX}') does not exist")
		endif()
		message("MacOS: using private mb-mesa-glu keg at ${MBMESAGLU_PREFIX} for GLU")
	endif()
	message("----------------------------------------------------------")

endif()

set(CMAKE_INSTALL_SHARE share) 
set(CMAKE_INSTALL_MANPAGES share/man)
set(CMAKE_INSTALL_DOC share/doc)
set(levitusDir "share/mbsystem")

include(GNUInstallDirs)
include(CTest)

# uninstall target
if(NOT TARGET uninstall)
  add_custom_target(uninstall COMMAND xargs rm -vf < install_manifest.txt)
endif()

# set RPATH
if (NOT CMAKE_INSTALL_RPATH)
	set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_FULL_LIBDIR}")
endif()
if(APPLE)
	set(CMAKE_MACOSX_RPATH ON)
endif()

# Windows gives a program 1 MB of stack (Linux and macOS 8 MB); the main()
# of some programs (mbfilter, mbauvloglist, mbnavadjustmerge) needs more
if(MINGW)
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--stack,8388608")
endif()

# Libraries
if(buildGSF)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DENABLE_GSF")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DENABLE_GSF")
  add_subdirectory(src/gsf)
endif()
add_subdirectory(src/mbaux)
add_subdirectory(src/mbbitpack)
add_subdirectory(src/mbio)
add_subdirectory(src/bsio)
add_subdirectory(src/surf)

# GMT modules
add_subdirectory(src/gmt)

# Executables
add_subdirectory(src/utilities)
add_subdirectory(src/svptools)
add_subdirectory(src/macros)
add_subdirectory(src/python)
add_subdirectory(src/mbdraco)
add_subdirectory(src/mbgrd2gltf)
add_subdirectory(src/mbmesh)
add_subdirectory(src/mbglb2tiles)
add_subdirectory(src/otps)
# src/mbnavadjust always builds the mbnavadjust_core library and the
# Motif/X11-free mbnavadjustmerge CLI; the mbnavadjust GUI (and
# mbnavadjustfine) are gated internally by that directory's own
# CMakeLists.txt via buildGUIs.
add_subdirectory(src/mbnavadjust)
if(buildGUIs)
  add_subdirectory(src/mbview)
  add_subdirectory(src/mbedit)
  add_subdirectory(src/mbgrdviz)
  add_subdirectory(src/mbeditviz)
  add_subdirectory(src/mbnavedit)
  add_subdirectory(src/mbvelocitytool)
endif()
if(buildOpenCV)
  add_subdirectory(src/photo)
endif()
if(buildTRN)
  add_subdirectory(src/mbtrnframe)
  add_subdirectory(src/mbtrn)
  add_subdirectory(src/mbtrnav)
  add_subdirectory(src/mbtrnutils)
  if(buildTRNLCM)
    add_subdirectory(src/mbtrnav/opt/rov)
  endif()
endif()
if(buildQt)
  set(MIN_VTK_VERSION "9.3")
  add_subdirectory(src/qt-guilib)
  add_subdirectory(src/qt-mbgrdviz)
  add_subdirectory(src/qt-mbgrdviz-3)  
  add_subdirectory(src/qt-mbedit)
  add_subdirectory(src/qt-mbedit-widgets)
  add_subdirectory(src/pointCloudEditor)
endif()
if(buildQt6Tools)
  add_subdirectory(src/mbicons-qt)
  add_subdirectory(src/mbvelocitytool-qt)
  add_subdirectory(src/mbedit-qt)
  add_subdirectory(src/mbnavedit-qt)
  add_subdirectory(src/mbview-qt)
  add_subdirectory(src/mbgrdviz-qt)
  add_subdirectory(src/mbeditviz-qt)
  add_subdirectory(src/mbnavadjust-qt)
  add_subdirectory(src/mbwcdview)
endif()
if(buildDeprecated)
  add_subdirectory(src/deprecated)
endif()

if(buildTests)
  add_subdirectory(third_party)
  add_subdirectory(test/mbio)
  add_subdirectory(test/mbaux)
  add_subdirectory(test/bsio)
  add_subdirectory(test/utilities)
  add_subdirectory(test/svptools)
  add_subdirectory(test/python)
  if(buildQt6Tools)
    add_subdirectory(test/mbvelocitytool-qt)
    add_subdirectory(test/mbedit-qt)
    add_subdirectory(test/mbnavedit-qt)
    add_subdirectory(test/mbview-qt)
    add_subdirectory(test/mbgrdviz-qt)
    add_subdirectory(test/mbeditviz-qt)
    add_subdirectory(test/mbnavadjust-qt)
    add_subdirectory(test/mbwcdview)
  endif()
  if(buildGSF)
    add_subdirectory(test/gsf)
  endif()
  add_subdirectory(test/mbgrd2gltf)
  add_subdirectory(test/otps)
  add_subdirectory(test/mbnavadjust)
  if(buildGUIs)
    add_subdirectory(test/mbedit)
    add_subdirectory(test/mbgrdviz)
    add_subdirectory(test/mbeditviz)
    add_subdirectory(test/mbnavedit)
    add_subdirectory(test/mbvelocitytool)
  endif()
  if(buildOpenCV)
    add_subdirectory(test/photo)
  endif()
  if(buildDeprecated)
    add_subdirectory(test/deprecated)
  endif()
endif()

add_subdirectory(src/man)
add_subdirectory(src/html)
add_subdirectory(src/share)
# src/htmlsrc provides the optional "htmldocs" target that regenerates the
# man page HTML/PDF documentation installed from src/html; it depends on the
# mbformat target built above in src/utilities.
add_subdirectory(src/htmlsrc)

# Optional target to regenerate ChangeLog.html and ChangeLog.pdf from
# ChangeLog.md, replacing the previously-manual MacDown export workflow.
# Not part of the default build - run explicitly via:
#   cmake --build . --target changelog
find_program(PANDOC_EXECUTABLE pandoc)
find_program(WEASYPRINT_EXECUTABLE weasyprint)
if(PANDOC_EXECUTABLE AND WEASYPRINT_EXECUTABLE)
  add_custom_command(
    OUTPUT ${CMAKE_SOURCE_DIR}/ChangeLog.html
    COMMAND ${PANDOC_EXECUTABLE} ${CMAKE_SOURCE_DIR}/ChangeLog.md
            -f gfm -t html5 --standalone
            --metadata title=ChangeLog
            --css=${CMAKE_SOURCE_DIR}/src/htmlsrc/ChangeLog_style.css
            --embed-resources
            -o ${CMAKE_SOURCE_DIR}/ChangeLog.html
    DEPENDS ${CMAKE_SOURCE_DIR}/ChangeLog.md ${CMAKE_SOURCE_DIR}/src/htmlsrc/ChangeLog_style.css
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating ChangeLog.html from ChangeLog.md via pandoc"
    VERBATIM)
  add_custom_command(
    OUTPUT ${CMAKE_SOURCE_DIR}/ChangeLog.pdf
    COMMAND ${WEASYPRINT_EXECUTABLE} ${CMAKE_SOURCE_DIR}/ChangeLog.html ${CMAKE_SOURCE_DIR}/ChangeLog.pdf
    DEPENDS ${CMAKE_SOURCE_DIR}/ChangeLog.html
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating ChangeLog.pdf from ChangeLog.html via weasyprint"
    VERBATIM)
  add_custom_target(changelog
    DEPENDS ${CMAKE_SOURCE_DIR}/ChangeLog.html ${CMAKE_SOURCE_DIR}/ChangeLog.pdf)

  # BuildAndInstall.pdf: only the PDF is kept in the repository, so the
  # intermediate HTML is written to the build directory.
  add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/BuildAndInstall.html
    COMMAND ${PANDOC_EXECUTABLE} ${CMAKE_SOURCE_DIR}/BuildAndInstall.md
            -f gfm -t html5 --standalone
            "--metadata=pagetitle:How to Download, Build, and Install MB-System"
            --css=${CMAKE_SOURCE_DIR}/src/htmlsrc/ChangeLog_style.css
            --css=${CMAKE_SOURCE_DIR}/src/htmlsrc/BuildAndInstall_print.css
            --embed-resources
            -o ${CMAKE_BINARY_DIR}/BuildAndInstall.html
    DEPENDS ${CMAKE_SOURCE_DIR}/BuildAndInstall.md
            ${CMAKE_SOURCE_DIR}/src/htmlsrc/ChangeLog_style.css
            ${CMAKE_SOURCE_DIR}/src/htmlsrc/BuildAndInstall_print.css
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating BuildAndInstall.html from BuildAndInstall.md via pandoc"
    VERBATIM)
  add_custom_command(
    OUTPUT ${CMAKE_SOURCE_DIR}/BuildAndInstall.pdf
    COMMAND ${WEASYPRINT_EXECUTABLE} ${CMAKE_BINARY_DIR}/BuildAndInstall.html ${CMAKE_SOURCE_DIR}/BuildAndInstall.pdf
    DEPENDS ${CMAKE_BINARY_DIR}/BuildAndInstall.html
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating BuildAndInstall.pdf from BuildAndInstall.html via weasyprint"
    VERBATIM)
  add_custom_target(buildandinstall
    DEPENDS ${CMAKE_SOURCE_DIR}/BuildAndInstall.pdf)
else()
  message(STATUS "pandoc and/or weasyprint not found - 'changelog' and "
                  "'buildandinstall' build targets unavailable "
                  "(install via: brew install pandoc weasyprint)")
endif()

message("----------------------------------------------------------")
message("CMAKE_SYSTEM_NAME: ${CMAKE_SYSTEM_NAME}")
message("CMAKE_C_COMPILER_ID: ${CMAKE_C_COMPILER_ID}")
if(APPLE)
	message("MacOS Version: ${MACOS_VERSION}")
	if(${MACOS_VERSION} VERSION_LESS "16")
		message("MacOS Sequoia or earlier")
	else()
		message("MacOS Tahoe or later")
	endif()
	if(MACOS_USE_HOMEBREW)
		message("MacOS: Homebrew used")
	else()
		message("MacOS: Homebrew not used")
	endif()
	if(MACOS_USE_MACPORTS)
		message("MacOS: MacPorts used")
	else()
		message("MacOS: MacPorts not used")
	endif()
endif()
message("CMAKE_SOURCE_DIR: ${CMAKE_SOURCE_DIR}")
message("CMAKE_MODULE_PATH: ${CMAKE_MODULE_PATH}")
message("CMAKE_INSTALL_PREFIX: ${CMAKE_INSTALL_PREFIX}")
message("CMAKE_INSTALL_FULL_LIBDIR: ${CMAKE_INSTALL_FULL_LIBDIR}")
message("CMAKE_INSTALL_FULL_INCLUDEDIR: ${CMAKE_INSTALL_FULL_INCLUDEDIR}")
message("CMAKE_INSTALL_FULL_BINDIR: ${CMAKE_INSTALL_FULL_BINDIR}")
message("CMAKE_INSTALL_FULL_DOCDIR: ${CMAKE_INSTALL_FULL_DOCDIR}")
message("CMAKE_INSTALL_FULL_DATADIR: ${CMAKE_INSTALL_FULL_DATADIR}")
message("CMAKE_INSTALL_FULL_DATAROOTDIR: ${CMAKE_INSTALL_FULL_DATAROOTDIR}")
message("CMAKE_SYSTEM_PREFIX_PATH: ${CMAKE_SYSTEM_PREFIX_PATH}")
message("CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES: ${CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES}")
message("CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES: ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES}")
message("BYTESWAPPED: ${BYTESWAPPED}")
message("CMAKE_C_FLAGS: ${CMAKE_C_FLAGS}")
message("CMAKE_CXX_FLAGS: ${CMAKE_CXX_FLAGS}")
message("CMAKE_INSTALL_RPATH: ${CMAKE_INSTALL_RPATH}")
if(APPLE)
	message("CMAKE_MACOSX_RPATH: ${CMAKE_MACOSX_RPATH}")
endif()
message(OTPS directory: ${otpsDir})

# For debugging: print all set variables
message("----------------------------------------------------------")

if (verbose)
  message("All CMake variables:")
  message(" ")
  get_cmake_property(_variableNames VARIABLES)
  foreach (_variableName ${_variableNames})
    message(STATUS "${_variableName}=${${_variableName}}")
  endforeach()
  message("----------------------------------------------------------")
endif()
