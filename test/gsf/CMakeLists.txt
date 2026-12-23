set(tests dump_gsf_test r2sonic_gsf_test)

foreach(test ${tests})
  add_test(NAME ${test} COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/${test}.py")
endforeach()

# synthetic R2Sonic multifrequency GSF writer used by r2sonic_gsf_test.py
add_executable(r2sonic_gsf_synthetic r2sonic_gsf_synthetic.cc)
target_include_directories(r2sonic_gsf_synthetic PUBLIC ../../src/gsf)
target_link_libraries(r2sonic_gsf_synthetic PRIVATE mbgsf)
