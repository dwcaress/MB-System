#------------------------------------------------------------------------------
#    The MB-system:  CMakeLists.txt   27 June 2023
#
#    Copyright (c) 2023-2024 by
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

message("In src/photo")

find_package(OpenCV REQUIRED)

set(executables
    mbphotomosaic
    mbgetphotocorrection
    mbphotogrammetry
    mbimagecorrect
    mbphoto2tiles
    mbtiff2png
    mbimagelist)

foreach(executable ${executables})
  add_executable(${executable} ${executable}.cc)
  target_compile_features(${executable} PRIVATE cxx_std_17)
  target_link_libraries(${executable} PRIVATE mbio mbaux OpenCV::OpenCV)
endforeach()

# mbphoto2tiles logs as mbmesh and mbglb2tiles do, with the header-only logger of mbmesh
target_include_directories(mbphoto2tiles PRIVATE ${CMAKE_SOURCE_DIR}/src/mbmesh/include)
# and writes the tiles of the surface with the Draco compression that mbmesh, mbgrd2gltf and mbglb2tiles share (src/mbdraco)
target_link_libraries(mbphoto2tiles PRIVATE mbdraco)

set(scripts mbm_makeimagelist)

install(TARGETS ${executables} DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS ${scripts} DESTINATION ${CMAKE_INSTALL_BINDIR})
