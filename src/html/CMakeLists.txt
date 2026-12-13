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

message("In src/html")

set(HTML
    ChangeLog.html
    COPYING.html
    GPL.html
    index.html
    mbsystem_logo_small.gif
    mbsystem_logo.gif
    mbsystem_version.txt
    mbsystem_man_list.html
    mbsystem_formats.html
    mbsystem.html
    mbio.html
    mb7k2jstar.html
    mb7k2ss.html
    mb7kpreprocess.html
    mbabsorption.html
    mbareaclean.html
    mbauvloglist.html
    mbauvnavusbl.html
    mbbackangle.html
    mbbackara.html
    mbbackclass.html
    mbbackpattern.html
    mbclean.html
    mbconfig.html
    mbcontour.html
    mbcopy.html
    mbctdlist.html
    mbdatalist.html
    mbdefaults.html
    mbdumpesf.html
    mbedit.html
    mbeditviz.html
    mbextractsegy.html
    mbfilter.html
    mbfnv2navlab.html
    mbformat.html
    mbgetesf.html
    mbglb2tiles.html
    mbgpstide.html
	mbgrd2gltf.html
    mbgrd2obj.html
    mbgrdtiff.html
    mbgrdviz.html
    mbgrid.html
    mbhistogram.html
    mbhistory.html
    mbhsdump.html
    mbhysweeppreprocess.html
    mbimagelist.html
    mbinfo.html
    mbkongsbergpreprocess.html
    mblevitus.html
    mblist.html
    mbm_arc2grd.html
    mbm_bpr.html
    mbm_copy.html
    mbm_fmtvel.html
    mbm_grd2arc.html
    mbm_grd2geovrml.html
    mbm_grd3dplot.html
    mbm_grdcut.html
    mbm_grdinfo.html
    mbm_grdplot.html
    mbm_grdtiff.html
    mbm_grid.html
    mbm_histplot.html
    mbm_makedatalist.html
    mbm_phins2fnv.html
    mbm_rollerror.html
    mbm_tmap.html
    mbm_trnplot.html
    mbmakedatalist.html
    mbmakeplatform.html
    mbm_makesvp.html
    mbm_multicopy.html
    mbm_multidatalist.html
    mbm_multiprocess.html
    mbm_plot.html
    mbm_route2mission.html
    mbm_stat.html
    mbm_utm.html
    mbm_xbt.html
    mbm_xyplot.html
    mbmapscale.html
    mbmesh.html
    mbminirovnav.html
    mbmesh.html
    mbmosaic.html
    mbnavadjust.html
    mbnavadjustmerge.html
    mbnavedit.html
    mbnavlab2fnv.html
    mbnavlist.html
    mbneptune2esf.html
    mbotps.html
    mbotpsold.html
    mbphins2fnv.html
    mbpreprocess.html
    mbprocess.html
    mbpy_3dtiles.html
    mbpy_grd3dplot.html
    mbpy_grdplot.html
    mbpy_grdtiff.html
    mbpy_histplot.html
    mbpy_plot.html
    mbpy_wcdview.html
    mbpy_xyplot.html
    mbrollbias.html
    mbrolltimelag.html
    mbroutetime.html
    mbsegygrid.html
    mbsegyinfo.html
    mbsegylist.html
    mbsegypsd.html
    mbset.html
    mbsslayout.html
    mbstripnan.html
    mbsvpbest.html
    mbsvpextract.html
    mbsvplist.html
    mbsvpselect.html
    mbswath.html
    mbswath2las.html
    mbswplspreprocess.html
    mbtiff2png.html
    mbtime.html
    mbusbl2fnv.html
    mbvelocitytool.html
    mbvoxelclean.html)

set(PDF
    ChangeLog.pdf
    GPL.pdf
    COPYING.pdf
    mbsystem.pdf
    mbio.pdf
    mb7k2jstar.pdf
    mb7k2ss.pdf
    mb7kpreprocess.pdf
    mbabsorption.pdf
    mbareaclean.pdf
    mbauvloglist.pdf
    mbauvnavusbl.pdf
    mbbackangle.pdf
    mbbackara.pdf
    mbbackclass.pdf
    mbbackpattern.pdf
    mbclean.pdf
    mbconfig.pdf
    mbcontour.pdf
    mbcopy.pdf
    mbctdlist.pdf
    mbdatalist.pdf
    mbdefaults.pdf
    mbdumpesf.pdf
    mbedit.pdf
    mbeditviz.pdf
    mbextractsegy.pdf
    mbfilter.pdf
    mbfnv2navlab.pdf
    mbformat.pdf
    mbgetesf.pdf
    mbglb2tiles.pdf
    mbgpstide.pdf
	mbgrd2gltf.pdf
    mbgrd2obj.pdf
    mbgrdtiff.pdf
    mbgrdviz.pdf
    mbgrid.pdf
    mbhistogram.pdf
    mbhistory.pdf
    mbhsdump.pdf
    mbhysweeppreprocess.pdf
    mbimagelist.pdf
    mbinfo.pdf
    mbkongsbergpreprocess.pdf
    mblevitus.pdf
    mblist.pdf
    mbm_phins2fnv.pdf
    mbm_rollerror.pdf
    mbm_tmap.pdf
    mbm_trnplot.pdf
    mbmakedatalist.pdf
    mbmakeplatform.pdf
    mbm_arc2grd.pdf
    mbm_bpr.pdf
    mbm_copy.pdf
    mbm_fmtvel.pdf
    mbm_grd2arc.pdf
    mbm_grd2geovrml.pdf
    mbm_grd3dplot.pdf
    mbm_grdcut.pdf
    mbm_grdinfo.pdf
    mbm_grdplot.pdf
    mbm_grdtiff.pdf
    mbm_grid.pdf
    mbm_histplot.pdf
    mbm_makedatalist.pdf
    mbm_makesvp.pdf
    mbm_multicopy.pdf
    mbm_multidatalist.pdf
    mbm_multiprocess.pdf
    mbm_plot.pdf
    mbm_route2mission.pdf
    mbm_stat.pdf
    mbm_utm.pdf
    mbm_xbt.pdf
    mbm_xyplot.pdf
    mbmapscale.pdf
    mbmesh.pdf
    mbminirovnav.pdf
    mbmesh.pdf
    mbmosaic.pdf
    mbnavadjust.pdf
    mbnavadjustmerge.pdf
    mbnavedit.pdf
    mbnavlab2fnv.pdf
    mbnavlist.pdf
    mbneptune2esf.pdf
    mbotps.pdf
    mbotpsold.pdf
    mbphins2fnv.pdf
    mbpreprocess.pdf
    mbprocess.pdf
    mbpy_3dtiles.pdf
    mbpy_grd3dplot.pdf
    mbpy_grdplot.pdf
    mbpy_grdtiff.pdf
    mbpy_histplot.pdf
    mbpy_plot.pdf
    mbpy_wcdview.pdf
    mbpy_xyplot.pdf
    mbrollbias.pdf
    mbrolltimelag.pdf
    mbroutetime.pdf
    mbsegygrid.pdf
    mbsegyinfo.pdf
    mbsegylist.pdf
    mbsegypsd.pdf
    mbset.pdf
    mbsslayout.pdf
    mbstripnan.pdf
    mbsvpbest.pdf
    mbsvpextract.pdf
    mbsvplist.pdf
    mbsvpselect.pdf
    mbswath.pdf
    mbswath2las.pdf
    mbswplspreprocess.pdf
    mbtiff2png.pdf
    mbtime.pdf
    mbusbl2fnv.pdf
    mbvelocitytool.pdf
    mbvoxelclean.pdf)

if(buildTRN)
  list(APPEND HTML
      mbgrd2octree.html
      mbgrdtilemaker.html
      mbtrnpp.html)
  list(APPEND PDF
      mbgrd2octree.pdf
      mbgrdtilemaker.pdf
      mbtrnpp.pdf)
endif()

if(buildOpenCV)
  list(APPEND HTML
      mbgetphotocorrection.html
      mbimagecorrect.html
      mbm_makeimagelist.html
      mbphoto2tiles.html
      mbphotogrammetry.html
      mbphotomosaic.html)
  list(APPEND PDF
      mbgetphotocorrection.pdf
      mbimagecorrect.pdf
      mbm_makeimagelist.pdf
      mbphoto2tiles.pdf
      mbphotogrammetry.pdf
      mbphotomosaic.pdf)
endif()

if(buildQt6Tools)
  list(APPEND HTML
      mbedit-qt.html
      mbeditviz-qt.html
      mbgrdviz-qt.html
      mbnavadjust-qt.html
      mbnavedit-qt.html
      mbvelocitytool-qt.html
      mbwcdview.html)
  list(APPEND PDF
      mbedit-qt.pdf
      mbeditviz-qt.pdf
      mbgrdviz-qt.pdf
      mbnavadjust-qt.pdf
      mbnavedit-qt.pdf
      mbvelocitytool-qt.pdf
      mbwcdview.pdf)
endif()

install(FILES ${HTML} ${PDF} DESTINATION ${CMAKE_INSTALL_DOC}/mbsystem/html)
