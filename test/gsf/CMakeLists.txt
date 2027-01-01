set(tests dump_gsf_test r2sonic_gsf_test gsf_beam_angles_test gsf_kongsberg_test gsf_missing_tables_test
    gsf_ignored_pings_test gsf_insert_test)

foreach(test ${tests})
  add_test(NAME ${test} COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/${test}.py")
endforeach()

# pings written back by mbprocess, tested with one ping of a real EM304 file
add_test(NAME gsf_process_test COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/gsf_process_test.py")

# beams at the same distance across the track, tested with one ping of a real EM304 file
add_test(NAME gsf_slopes_test COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/gsf_slopes_test.py")

# synthetic R2Sonic multifrequency GSF writer used by r2sonic_gsf_test.py
add_executable(r2sonic_gsf_synthetic r2sonic_gsf_synthetic.cc)
target_include_directories(r2sonic_gsf_synthetic PUBLIC ../../src/gsf)
target_link_libraries(r2sonic_gsf_synthetic PRIVATE mbgsf)

# synthetic GSF writer used by gsf_beam_angles_test.py
add_executable(gsf_beam_angles_synthetic gsf_beam_angles_synthetic.cc)
target_include_directories(gsf_beam_angles_synthetic PUBLIC ../../src/gsf)
target_link_libraries(gsf_beam_angles_synthetic PRIVATE mbgsf)

# puts soundings into a ping with mb_insert(), used by gsf_insert_test.py
add_executable(gsf_insert gsf_insert.cc)
target_link_libraries(gsf_insert PRIVATE mbio)
