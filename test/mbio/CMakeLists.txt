##find_package(GTest REQUIRED)
message("In test/mbio")

set(tests mb_defaults_test mb_error_test mb_format_test mb_history_test
          mb_jstar_test mb_mem_test mb_process_bathyslope_test mb_process_bs_level_test mb_process_bs_pattern_test
          mb_process_incidence_test mb_process_point_in_quad_test mb_process_paths_test mb_proj_test mb_read_init_test mb_rt_test
          mb_segy_test mb_time_test mbr_kemkmall_index_test)

list(APPEND tests mbr_reson7k3_catalog_bounds_test)
list(APPEND tests mbr_reson7k3_catalog_pointer_test)

list(APPEND tests mbr_reson7k3_catalog_test)

foreach(test ${tests})
  add_executable(${test} ${test}.cc)
  target_compile_features(${test} PRIVATE cxx_std_17)
  target_include_directories(${test} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ../../src)
  target_link_libraries(${test} PRIVATE mbio GTest::gmock_main)
  add_test(NAME ${test} COMMAND ${test})
endforeach()
