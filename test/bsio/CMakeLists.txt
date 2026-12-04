message("In test/bsio")

# These tests require memory-backed XDR and POSIX environment APIs.
if(WIN32)
  return()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL Linux)
  find_package(TIRPC REQUIRED)
endif()

set(tests
    mbbs_swapbytes_test
    mbbs_memalloc_test
    mbbs_tm_test
    mbbs_misc_test
    mbbs_iomr_test
    mbbs_io_test
    mbbs_wrhdrfields_test
    mbbs_wrsampflags_test
    mbbs_fault_inject_test)

foreach(test ${tests})
  add_executable(${test} ${test}.cc)
  target_compile_features(${test} PRIVATE cxx_std_17)
  target_include_directories(${test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${test} PRIVATE mbbsio GTest::gmock_main)
  if(CMAKE_SYSTEM_NAME STREQUAL Linux)
    target_link_libraries(${test} PRIVATE TIRPC::TIRPC)
  endif()
  if(WIN32)
    target_link_libraries(${test} PRIVATE mb_xdr_win32)
  endif()
  add_test(NAME ${test} COMMAND ${test})
endforeach()

if(CMAKE_SYSTEM_NAME STREQUAL Linux)
  set_target_properties(mbbs_fault_inject_test PROPERTIES ENABLE_EXPORTS ON)
  target_link_libraries(mbbs_fault_inject_test PRIVATE ${CMAKE_DL_LIBS})
endif()
