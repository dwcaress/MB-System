set(tests
    em3002_backscatter_test
    fnv_swath_edges_test
    kmall_backscatter_test
    kongsberg_sidescan_test
    mb7k2jstar_test
    mbabsorption_test
    mbareaclean_test
    mbauvloglist_test
    mbbackangle_test
    mbbackclass_test
    mbbackara_test
    mbbackpattern_test
    mbclean_test
    mbconfig_test
    mbcopy_test
    mbctdlist_test
    mbdatalist_test
    mbdefaults_test
    mbdumpesf_test
    mbextractsegy_test
    mbfilter_test
    mbfnv2navlab_test
    mbformat_test
    mbgetesf_test
    mbgpstide_test
    mbgrid_test
    mbhistogram_test
    mbhistory_test
    mbinfo_test
    mbio_comments_test
    mblevitus_test
    mblist_test
    mbmakedatalist_test
    mbmakeplatform_test
    mbmapscale_test
    mbminirovnav_test
    mbmosaic_test
    mbnavlab2fnv_test
    mbnavlist_test
    mbphins2fnv_test
    mbpreprocess_test
    mbprocess_test
    mbrolltimelag_test
    mbroutetime_test
    mbsegygrid_test
    mbsegyinfo_test
    mbsegylist_test
    mbsegypsd_test
    mbset_test
    mbsslayout_test
    mbsvpbest_test
    mbsvpextract_test
    mbsvplist_test
    mbsvpselect_test
    mbswath2las_test
    mbtime_test
    mbusbl2fnv_test
    mbvoxelclean_test
    mgd77_header_test
    proj_files_test
    r2sonic_format_test
    simrad2_dual_head_test)

foreach(test ${tests})
  add_test(NAME ${test} COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/${test}.py")
endforeach()

# synthetic swath data writer used by the CUBE tests in mbgrid_test.py
add_executable(mbcube_synthetic mbcube_synthetic.cc)
target_include_directories(mbcube_synthetic PUBLIC ../../src/mbio)
target_link_libraries(mbcube_synthetic PRIVATE mbio)
