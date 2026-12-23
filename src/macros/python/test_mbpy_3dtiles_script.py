#!/usr/bin/env python3
"""Check the commands of mbpy_3dtiles_script.py against the example commands of a LASS survey, and the helpers that set
the GeoOrigin and the lift. Needs no program of MB-System; the one check that reads a grid needs gmt and is left out without it."""
import os
import shlex
import shutil
import struct
import time
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import mbpy_3dtiles_script as script

ORIGIN = (-122.304, 36.3928, -842.845)
G = "--geoorigin=-122.304,36.3928,-842.845"
X = ["--x3dom-url", "./x3dom-full.js"]


def check(name, ok, detail=""):
    print(f"  [{'PASS' if ok else 'FAIL'}] {name}" + (f"  ({detail})" if detail and not ok else ""))
    return ok


def touch(path: Path):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.touch()


def write_mb251(path: str, lon: float, lat: float, depth: float, pings: int = 3, half_width: float = 0.4, step: float = 0.02):
    """A swath file of format 251 (soundings of photogrammetry, mbr_photgram.c) of a flat seafloor depth meters below the sensor, which is at the sea surface, in a number of
    pings 1e-5 degrees apart to the northeast, so that the bounds of the file, which are those of the pings, are an area. Little-endian: the 16-byte header, then for each ping the
    size of the record, DDPG, the time, longitude, latitude and sensor depth as doubles, the heading, roll, pitch, speed and altitude as floats, the number of soundings, each as
    across, along and depth (doubles) and the beam flag (0, a good sounding) and red, green and blue (bytes), then END! and a 16-bit checksum of the record."""
    n = int(round(2 * half_width / step)) + 1
    soundings = [(-half_width + i * step, -half_width + j * step, depth) for i in range(n) for j in range(n)]
    out = b'##PHOTGRAM##V001'
    for k in range(pings):
        body = struct.pack('<4sddddfffffI', b'DDPG', 1.5e9 + k, lon + k * 1e-5, lat + k * 1e-5, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, len(soundings))
        for across, along, z in soundings:
            body += struct.pack('<dddBBBB', across, along, z, 0, 0, 0, 0)
        body += b'END!'
        record = struct.pack('<I', len(body) + 6) + body
        out += record + struct.pack('<H', sum(record) & 0xFFFF)
    with open(path, 'wb') as f:
        f.write(out)


def main():
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        survey = Path(tmp) / "survey"
        for d in ("multibeam", "lidar"):
            touch(survey / d / "ZTopo.grd")
            touch(survey / d / "datalistp.mb-1")

        print("\n=== both subdirectories ===")
        options = script.TilesOptions(survey_directory=str(survey), geoorigin=ORIGIN, lift_meters=856.0)
        lines = [c.line() for c in script.plan(options)]
        mbmesh = lambda d: f"mbmesh --input {d}/datalistp.mb-1 --html --cesium-html --threads 8 {G} -L 0.1 --raw-mesh-glb --pointcloud-glb --track-glb --label-chunks --output {d}/mbmesh_output"
        expected = [
            f"mbgrd2gltf --input multibeam/ZTopo.grd --html --cesium-html {G} --output multibeam/ZTopo",
            f"mbgrd2gltf --input lidar/ZTopo.grd --html --cesium-html {G} --output lidar/ZTopo",
            mbmesh("multibeam"), mbmesh("lidar"),
            "mbglb2tiles --input multibeam/ZTopo.glb --html --cesium-html --x3dom-url ./x3dom-full.js --lift=856 --output multibeam/ZTopo_tileset",
            "mbglb2tiles --input lidar/ZTopo.glb --html --cesium-html --x3dom-url ./x3dom-full.js --lift=856 --output lidar/ZTopo_tileset",
            "mbglb2tiles --input multibeam/mbmesh_output/mesh.glb --html --cesium-html --x3dom-url ./x3dom-full.js --lift=856",
            "mbglb2tiles --input lidar/mbmesh_output/mesh.glb --html --cesium-html --x3dom-url ./x3dom-full.js --lift=856",
            f"mbmesh --input . --html --cesium-html {G} --x3dom-url ./x3dom-full.js",
        ]
        ok &= check("the commands are those of the example, in its order", lines == expected, "\n".join(lines))

        print("\n=== only the lidar has a datalist, the multibeam has no grid ===")
        (survey / "multibeam" / "ZTopo.grd").unlink()
        (survey / "lidar" / "datalistp.mb-1").unlink()
        lines = [c.line() for c in script.plan(options)]
        ok &= check("a missing file leaves out its commands only",
                    [l.split()[0] + " " + l.split()[2] for l in lines] == ["mbgrd2gltf lidar/ZTopo.grd", "mbmesh multibeam/datalistp.mb-1",
                                                                          "mbglb2tiles lidar/ZTopo.glb", "mbglb2tiles multibeam/mbmesh_output/mesh.glb", "mbmesh ."],
                    "\n".join(lines))
        ok &= check("a subdirectory that is not there is left out", script.existing_subdirectories(
            script.TilesOptions(survey_directory=str(survey), subdirectories=("lidar", "multibeam", "sidescan"))) == ["lidar", "multibeam"])

        try:
            script.plan(script.TilesOptions(survey_directory=str(survey), geoorigin=ORIGIN))
            raised = False
        except ValueError:
            raised = True
        ok &= check("without a lift thert  is no plan: no program is left to decide its own", raised)
        ok &= check("the lift is attached with an equals sign, which the programs need to take it", script.lift_option(968.0) == ["--lift=968"], str(script.lift_option(968.0)))

        print("\n=== missing inputs ===")
        other_survey = Path(tmp) / "other_survey"
        touch(other_survey / "multibeam" / "ZTopo.grd")
        touch(other_survey / "multibeam" / "datalistp.mb-1")
        touch(other_survey / "lidar" / "datalistp.mb-1")
        warn_options = script.TilesOptions(survey_directory=str(other_survey))
        warnings = script.missing_inputs(warn_options)
        ok &= check("a subdirectory with a datalist and no grid is warned about", len(warnings) == 1 and "lidar/ZTopo.grd not found" in warnings[0] and "no ZTopo.glb" in warnings[0], "\n".join(warnings))
        (other_survey / "multibeam" / "datalistp.mb-1").unlink()
        warnings = script.missing_inputs(warn_options)
        ok &= check("a missing datalist is warned about too", any("multibeam/datalistp.mb-1 not found" in w and "no mesh" in w for w in warnings), "\n".join(warnings))
        touch(other_survey / "multibeam" / "datalistp.mb-1")
        touch(other_survey / "lidar" / "ZTopo.grd")
        ok &= check("nothing is warned about when the inputs are there", script.missing_inputs(warn_options) == [], "\n".join(script.missing_inputs(warn_options)))

        print("\n=== the images ===")
        imaged = Path(tmp) / "imaged"
        touch(imaged / "multibeam" / "ZTopo.grd")
        touch(imaged / "images" / "imagelist.mb-2")
        options = script.TilesOptions(survey_directory=str(imaged), geoorigin=ORIGIN, lift_meters=856.0, survey_page=False, cesium_html=False)
        commands = script.plan(options)
        images = [c for c in commands if c.program == "mbphoto2tiles"]
        ok &= check("a subdirectory images with an imagelist gets one mbphoto2tiles, with the GeoOrigin of the others and no lift (it is only for a surface), after the tilesets",
                    len(images) == 1 and commands[-1] is images[0] and images[0].line() ==
                    f"mbphoto2tiles --input images/imagelist.mb-2 --topography-grid multibeam/ZTopo.grd --poses-file images/poses.txt --glb images/image_planes.glb --max-overlap=0.1 {G}",
                    "\n".join(c.line() for c in commands))
        ok &= check("its outputs are the GLB and the poses, and no tileset of the image planes; its inputs the imagelist and the grid",
                    images[0].outputs == ["images/image_planes.glb", "images/poses.txt"] and
                    images[0].inputs == ["images/imagelist.mb-2", "multibeam/ZTopo.grd"], str(images[0]))
        (imaged / "multibeam" / "ZTopo.grd").unlink()
        touch(imaged / "multibeam" / "datalistp.mb-1")
        line = [c.line() for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("without a grid the planes are at the standoff: no --topography-grid", "--topography-grid" not in line, line)
        options.imagelist_name = "images/imagelist.mb-2"
        warned = script.missing_inputs(options)
        ok &= check("an imagelist given with the images subdirectory in its path is a warning that says what to use instead",
                    any("images/images/imagelist.mb-2 not found" in w and "--imagelist imagelist.mb-2" in w for w in warned), str(warned))
        options.imagelist_name = "imagelist.mb-2"
        options.max_overlap = 0.25
        line = [c.line() for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("--max-overlap of the macro is passed on", "--glb images/image_planes.glb --max-overlap=0.25 " in line, line)
        options.extra_mbphoto2tiles = ["--max-overlap=0.5"]
        line = [c.line() for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("a --max-overlap in --mbphoto2tiles-args decides, with none of the macro's", line.count("--max-overlap") == 1 and "--max-overlap=0.5" in line, line)
        options.extra_mbphoto2tiles, options.max_overlap = [], 0.1
        options.images_subdirectory = None
        ok &= check("images_subdirectory None leaves the images out", not any(c.program == "mbphoto2tiles" for c in script.plan(options)))
        options.images_subdirectory = "images"
        options.survey_page = True
        commands = script.plan(options)
        ok &= check("the survey page is stale when the images are made again", commands[-1].program == "mbmesh" and "images/image_planes.glb" in commands[-1].inputs, str(commands[-1]))
        (imaged / "images" / "imagelist.mb-2").unlink()
        ok &= check("without the imagelist there is no mbphoto2tiles", not any(c.program == "mbphoto2tiles" for c in script.plan(options)))

        print("\n=== the imagelist with the corrections: imagelistc.mb-2 ===")
        corrected = Path(tmp) / "corrected"
        touch(corrected / "multibeam" / "ZTopo.grd")
        touch(corrected / "images" / "imagelist.mb-2")
        options = script.TilesOptions(survey_directory=str(corrected), geoorigin=ORIGIN, lift_meters=856.0, survey_page=False, cesium_html=False)
        line = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("without an imagelistc.mb-2 the imagelist is imagelist.mb-2", "--input images/imagelist.mb-2 " in line.line(), line.line())
        (corrected / "images" / "imagelistc.mb-2").write_text("#STEREOCAMERA\n##\n#PARAMETER --correction-file=ImageCorrectionStereo.yml\n#PARAMETER --dark-image-ignore=25.0\nimagelist.mb-2\n")
        line = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("with an imagelistc.mb-2 it is the imagelist", "--input images/imagelistc.mb-2 " in line.line(), line.line())
        ok &= check("a correction file that is not there is not an input; the imagelists are", line.inputs == ["images/imagelistc.mb-2", "images/imagelist.mb-2", "multibeam/ZTopo.grd"], str(line.inputs))
        touch(corrected / "images" / "ImageCorrectionStereo.yml")
        line = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("the correction file of the imagelist is an input, so that a new table makes the images again",
                    line.inputs == ["images/imagelistc.mb-2", "images/ImageCorrectionStereo.yml", "images/imagelist.mb-2", "multibeam/ZTopo.grd"], str(line.inputs))
        options.imagelist_name = "imagelist.mb-2"
        line = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("--imagelist decides over imagelistc.mb-2", "--input images/imagelist.mb-2 " in line.line() and line.inputs == ["images/imagelist.mb-2", "multibeam/ZTopo.grd"], line.line())
        options.imagelist_name = None
        options.images_subdirectory = None
        ok &= check("images_subdirectory None leaves the images out whatever imagelist there is", not any(c.program == "mbphoto2tiles" for c in script.plan(options)))

        print("\n=== the surface of the images: --surface-grid ===")
        touch(imaged / "images" / "imagelist.mb-2")
        touch(imaged / "multibeam" / "ZTopo.grd")
        touch(imaged / "lidar" / "ZTopo.grd")
        (imaged / "multibeam" / "datalistp.mb-1").unlink()
        options = script.TilesOptions(survey_directory=str(imaged), geoorigin=ORIGIN, lift_meters=856.0, survey_page=False, cesium_html=False)
        plain = [c.line() for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("without --surface-grid there is no surface: the planes are at the range to the reference grid", "--surface-tileset" not in plain and "--topography-grid multibeam/ZTopo.grd" in plain, plain)
        options.surface_grid = "multibeam/ZTopo.grd"
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("--surface-grid drapes the mosaic over that grid, as the tileset mosaic_on_multibeam of the images subdirectory",
                    command.line() == f"mbphoto2tiles --input images/imagelist.mb-2 --topography-grid multibeam/ZTopo.grd --poses-file images/poses.txt --glb images/image_planes.glb "
                                      f"--surface-tileset images/mosaic_on_multibeam --max-overlap=0.1 --threads 8 {G} --lift=856" and
                    command.outputs[-1] == "images/mosaic_on_multibeam/tileset.json" and "multibeam/ZTopo.grd" in command.inputs, command.line())
        options.threads = 3
        ok &= check("--threads of the macro is passed on to mbphoto2tiles for the tiles of the surface",
                    " --threads 3 " in [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0].line())
        options.extra_mbphoto2tiles = ["--threads=2"]
        line = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0].line()
        ok &= check("a --threads in --mbphoto2tiles-args decides, with none of the macro's", line.count("--threads") == 1 and "--threads=2" in line, line)
        options.extra_mbphoto2tiles, options.threads = [], 8
        options.surface_grid = "lidar/ZTopo.grd"
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("the grid of another subdirectory is the surface and sets the distance of each image: mosaic_on_lidar",
                    "--topography-grid lidar/ZTopo.grd" in command.line() and "--surface-tileset images/mosaic_on_lidar " in command.line() and "lidar/ZTopo.grd" in command.inputs, command.line())
        options.surface_name = "seafloor"
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("--surface-name names the tileset", "--surface-tileset images/seafloor " in command.line() and command.outputs[-1] == "images/seafloor/tileset.json", command.line())
        options.surface_name = None
        ok &= check("the name is mosaic_on_ and the first directory of the path, or the name of the grid if there is none",
                    [script.surface_name_of(script.TilesOptions(surface_grid=g)) for g in ("multibeam/ZTopo.grd", "./lidar/deep/ZTopo.grd", "photogrammetry/ZTopo.grd", "ZTopo.grd")] ==
                    ["mosaic_on_multibeam", "mosaic_on_lidar", "mosaic_on_photogrammetry", "mosaic_on_ZTopo"])
        options.surface_grid = "multibeam/nothing.grd"
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("a surface grid that is not there is a warning and makes no surface; the planes keep the reference grid",
                    "--surface-tileset" not in command.line() and "--topography-grid multibeam/ZTopo.grd" in command.line() and
                    any("multibeam/nothing.grd not found" in w and "no surface" in w for w in script.missing_inputs(options)), str(script.missing_inputs(options)))
        options.surface_grid = None
        (imaged / "photogrammetry").mkdir()
        (imaged / "photogrammetry" / "datalist.mb-1").write_text("a.mb251 251 1.0\nb.mb251 251 1.0\n")
        touch(imaged / "photogrammetry" / "a.mb251")
        touch(imaged / "photogrammetry" / "b.mb251")
        ok &= check("a photogrammetry datalist is not gridded unless asked for", not any(c.program == "mbgrid" for c in script.plan(options)))

        print("\n=== --photogrammetry-grid: the grid of the photogrammetry soundings (experimental) ===")
        options.photogrammetry_subdirectory = "photogrammetry"
        commands = script.plan(options)
        programs = [c.program for c in commands]
        grid_command = [c for c in commands if c.program == "mbgrid"]
        ok &= check("a photogrammetry datalist gets one mbgrid, of topography, a mean, with no gap fill and NaN for no data, first",
                    len(grid_command) == 1 and programs[0] == "mbgrid" and grid_command[0].line() ==
                    "mbgrid -I photogrammetry/datalist.mb-1 -O photogrammetry/ZTopo -A2 -F1 -C0 -G3 -N '-E0.0625/0.0625/meters!'", "\n".join(c.line() for c in commands))
        ok &= check("its output is the grid; its inputs are the datalist and the swath files",
                    grid_command[0].outputs == ["photogrammetry/ZTopo.grd"] and grid_command[0].inputs == ["photogrammetry/datalist.mb-1", "photogrammetry/a.mb251", "photogrammetry/b.mb251"],
                    str(grid_command[0]))
        ok &= check("the grid gets mbgrd2gltf and mbglb2tiles like the others, after mbgrid, and no mbmesh; mbphoto2tiles does not use it unless --surface-grid says so",
                    programs == ["mbgrid", "mbgrd2gltf", "mbgrd2gltf", "mbgrd2gltf", "mbglb2tiles", "mbglb2tiles", "mbglb2tiles", "mbphoto2tiles"] and
                    "mbgrd2gltf --input photogrammetry/ZTopo.grd" in commands[3].line() and commands[3].inputs == ["photogrammetry/ZTopo.grd"] and
                    commands[6].outputs[0] == "photogrammetry/ZTopo_tileset/tileset.json" and "--lift=856" in commands[6].line() and
                    "--surface-tileset" not in commands[7].line() and "--topography-grid multibeam/ZTopo.grd" in commands[7].line(), "\n".join(c.line() for c in commands))
        options.surface_grid = "photogrammetry/ZTopo.grd"
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("--surface-grid photogrammetry/ZTopo.grd drapes the mosaic over the grid that mbgrid makes: mosaic_on_photogrammetry",
                    "--topography-grid photogrammetry/ZTopo.grd" in command.line() and "--surface-tileset images/mosaic_on_photogrammetry " in command.line() and
                    command.inputs[-1] == "photogrammetry/ZTopo.grd", command.line())
        options.photogrammetry_subdirectory = None
        command = [c for c in script.plan(options) if c.program == "mbphoto2tiles"][0]
        ok &= check("a photogrammetry grid that is not made and not there is no surface", "--surface-tileset" not in command.line(), command.line())
        options.photogrammetry_subdirectory = "photogrammetry"
        options.photogrammetry_spacing, options.extra_mbgrid = 0.05, ["-F2"]
        line = [c.line() for c in script.plan(options) if c.program == "mbgrid"][0]
        ok &= check("the spacing is attached to the units, and --mbgrid-args come last", "'-E0.05/0.05/meters!' -F2" in line and line.endswith("-F2"), line)
        options.photogrammetry_spacing, options.extra_mbgrid = 0.0625, []
        (imaged / "photogrammetry" / "datalist.mb-1").unlink()
        ok &= check("a photogrammetry subdirectory with neither a datalist nor a grid is warned about",
                    any("photogrammetry/datalist.mb-1 not found" in w and "no grid of the photogrammetry" in w for w in script.missing_inputs(options)), str(script.missing_inputs(options)))
        touch(imaged / "photogrammetry" / "ZTopo.grd")
        commands = script.plan(options)
        ok &= check("a grid that is there without a datalist is not made again, and is used as the surface",
                    not any(c.program == "mbgrid" for c in commands) and "--surface-tileset images/mosaic_on_photogrammetry " in [c for c in commands if c.program == "mbphoto2tiles"][0].line() and
                    not any("photogrammetry" in w for w in script.missing_inputs(options)), str(script.missing_inputs(options)))
        (imaged / "images" / "imagelist.mb-2").unlink()
        (imaged / "photogrammetry" / "datalist.mb-1").write_text("a.mb251 251 1.0\n")
        commands = script.plan(options)
        ok &= check("without the imagelist the grid is still made, with its GLB and tileset, and there is no mbphoto2tiles",
                    [c.line().split()[0] + " " + c.line().split()[2] for c in commands] ==
                    ["mbgrid photogrammetry/datalist.mb-1", "mbgrd2gltf multibeam/ZTopo.grd", "mbgrd2gltf lidar/ZTopo.grd", "mbgrd2gltf photogrammetry/ZTopo.grd",
                     "mbglb2tiles multibeam/ZTopo.glb", "mbglb2tiles lidar/ZTopo.glb", "mbglb2tiles photogrammetry/ZTopo.glb"],
                    "\n".join(c.line() for c in commands))

        if shutil.which("mbgrid") and shutil.which("mbdatalist") and shutil.which("gmt"):
            print("\n=== mbgrid of a swath file of format 251, run ===")
            real = Path(tmp) / "real"
            (real / "photogrammetry").mkdir(parents=True)
            (real / "images").mkdir()
            (real / "images" / "imagelist.mb-2").write_text("")
            write_mb251(str(real / "photogrammetry" / "flat.mb251"), -122.3, 36.39, 5.0)
            (real / "photogrammetry" / "datalist.mb-1").write_text("flat.mb251 251 1.0\n")
            real_options = script.TilesOptions(survey_directory=str(real), geoorigin=ORIGIN, lift_meters=856.0, survey_page=False, cesium_html=False, photogrammetry_subdirectory="photogrammetry")
            # mbgrid takes the bounds from the .inf file of each swath file
            subprocess.run(["mbdatalist", "-I", "photogrammetry/datalist.mb-1", "-N"], cwd=real, capture_output=True, check=True)
            command = [c for c in script.plan(real_options) if c.program == "mbgrid"][0]
            done = subprocess.run(shlex.split(command.line()), cwd=real, capture_output=True, text=True)
            made = real / "photogrammetry" / "ZTopo.grd"
            ok &= check("mbgrid makes the grid of the command", done.returncode == 0 and made.is_file(), done.stdout[-500:] + done.stderr[-500:])
            if made.is_file():
                extent = script.read_grid_extent(str(made))
                ok &= check("it is topography (positive up: a seafloor 5 m below the sensor is at -5), over the area of the soundings",
                            abs(extent.z_mean + 5.0) < 0.01 and abs(extent.z_min + 5.0) < 0.01 and extent.west <= -122.3 <= extent.east and extent.south <= 36.39 <= extent.north,
                            str(extent))
                size = subprocess.run(["gmt", "grdinfo", "-C", str(made)], capture_output=True, text=True).stdout.split()
                ok &= check("the spacing is 6.25 cm: 5.63e-7 degrees of latitude",
                            abs(float(size[8]) * 111000.0 - 0.0625) < 0.001, " ".join(size))

        print("\n=== options ===")
        touch(survey / "multibeam" / "ZTopo.grd")
        options = script.TilesOptions(survey_directory=str(survey), subdirectories=("multibeam",), geoorigin=ORIGIN, lift_meters=12.5, threads=2, lod=None,
                                      label_chunks=False, x3dom_url=None, extra_mbmesh=["--decimate", "0.05"], survey_page=False, cesium_html=False)
        lines = [c.line() for c in script.plan(options)]
        ok &= check("the options change the commands",
                    lines[1] == f"mbmesh --input multibeam/datalistp.mb-1 --html --threads 2 {G} --raw-mesh-glb --pointcloud-glb --track-glb --output multibeam/mbmesh_output --decimate 0.05" and
                    lines[2] == "mbglb2tiles --input multibeam/ZTopo.glb --html --lift=12.5 --output multibeam/ZTopo_tileset" and len(lines) == 4, "\n".join(lines))
        options.cesium_html, options.cesium_url = True, "./cesium"
        lines = [c.line() for c in script.plan(options)]
        ok &= check("--cesium-html and --cesium-url are in every command that writes a page",
                    all("--cesium-html --cesium-url ./cesium" in l for l in lines) and len(lines) == 4, "\n".join(lines))
        options.cesium_html, options.cesium_url = False, None
        lines = [c.line() for c in script.plan(options)]
        ok &= check("without them no command has an option for CesiumJS", not any("cesium" in l for l in lines), "\n".join(lines))
        text = script.script_text(options, script.plan(options))
        ok &= check("without the survey page there is no publish_list.txt", "publish_list.txt" not in text)
        ok &= check("the script stops on an error and starts in the survey directory", "set -euo pipefail" in text and f"cd {os.path.abspath(survey)}" in text)
        try:
            script.plan(script.TilesOptions(survey_directory=str(survey)))
            ok &= check("no GeoOrigin is an error", False)
        except ValueError:
            ok &= check("no GeoOrigin is an error", True)

        print("\n=== more options for the survey page ===")
        options = script.TilesOptions(survey_directory=str(survey), subdirectories=("multibeam",), geoorigin=ORIGIN, lift_meters=856.0, cesium_html=False,
                                      extra_mbmesh=["--decimate", "0.05"], extra_survey_page=["--geoviewpoint=-122.4,36.6,-900,-122.39,36.61,-950"])
        commands = script.plan(options)
        page = commands[-1].line()
        ok &= check("the options of the survey page are in its command only",
                    page == f"mbmesh --input . --html {G} --x3dom-url ./x3dom-full.js --geoviewpoint=-122.4,36.6,-900,-122.39,36.61,-950"
                    and not any("--geoviewpoint" in c.line() for c in commands[:-1]), "\n".join(c.line() for c in commands))
        ok &= check("--mbmesh-args do not reach the survey page", "--decimate" not in page and any("--decimate" in c.line() for c in commands[:-1]))

        print("\n=== freshness: the shellscript with stand-in programs ===")
        fresh = Path(tmp) / "fresh"
        for d in ("multibeam", "lidar"):
            touch(fresh / d / "ZTopo.grd")
            (fresh / d / "datalistp.mb-1").write_text("$PROCESSED\ndatalist.mb-1 -1\n")
            (fresh / d / "datalist.mb-1").write_text("swath1.mb88 88 1.0\n")
            touch(fresh / d / "swath1.mb88")
            touch(fresh / d / "swath1p.mb88")
        bin_dir = Path(tmp) / "bin"
        bin_dir.mkdir()
        # Each stand-in writes what its program writes, appends its command to a log, and does nothing else
        stand_in = """#!/bin/bash
echo "$(basename $0) $*" >> "$STAND_IN_LOG"
args=("$@")
value() { for ((i = 0; i < ${#args[@]}; i++)); do [ "${args[$i]}" = "$1" ] && echo "${args[$((i + 1))]}"; done; }
case "$(basename $0)" in
  mbgrd2gltf) o=$(value --output); touch "$o.glb" "$o.html" "$o_cesium.html" "${o}_cesium.html" ;;
  mbmesh)
    i=$(value --input)
    if [ "$i" = "." ]; then
      # a survey page that refers to a script and a style sheet, a log, a GLB, a tileset (once with the quotes of an HTML attribute) and a script of another web site
      { echo "<script src='./x3dom-full.js'></script><link rel='stylesheet' href='./x3dom.css'>"
        echo "<a href='multibeam/ZTopo.log'>log</a> uri: 'multibeam/ZTopo.glb' uri: 'multibeam/ZTopo_tileset/tileset.json'"
        echo "uri: '&quot;lidar/mbmesh_output/tileset/tileset.json&quot;' <script src='https://example.org/x.js'></script>"; } > mbmesh_survey.html
      touch mbmesh_survey_cesium.html
    else o=$(value --output); mkdir -p "$o"; touch "$o/mesh.glb" "$o/raw_mesh.glb" "$o/pointcloud.glb" "$o/track.glb" "$o.html" "${o}_cesium.html"; fi ;;
  mbglb2tiles)
    o=$(value --output); [ -z "$o" ] && o="$(dirname $(value --input))/tileset"
    mkdir -p "$o"; touch "$o/tileset.json" "$o.html" "${o}_cesium.html" ;;
esac
"""
        for name in ("mbgrd2gltf", "mbmesh", "mbglb2tiles"):
            (bin_dir / name).write_text(stand_in)
            (bin_dir / name).chmod(0o755)
        log = Path(tmp) / "stand_in.log"
        env = dict(os.environ, PATH=f"{bin_dir}:{os.environ['PATH']}", STAND_IN_LOG=str(log))
        fresh_options = script.TilesOptions(survey_directory=str(fresh), geoorigin=ORIGIN, lift_meters=856.0)
        script_path = Path(tmp) / "fresh.sh"
        script.generate_and_write(fresh_options, str(script_path))

        def run(extra_env=None):
            log.write_text("")
            result = subprocess.run(["bash", str(script_path)], capture_output=True, text=True, env=dict(env, **(extra_env or {})))
            return result, [line.split()[0] + " " + " ".join(line.split()[1:3]) for line in log.read_text().splitlines()]

        result, ran = run()
        ok &= check("a first run makes everything: 2 grids, 2 meshes, 2 tilesets of the grids, 2 of the meshes, the survey page", result.returncode == 0 and len(ran) == 9, result.stderr + "\n".join(ran))
        listed = (fresh / "publish_list.txt").read_text().split() if (fresh / "publish_list.txt").exists() else []
        ok &= check("publish_list.txt has the pages, and what they refer to on this web site, with the tilesets as directories",
                    set(listed) == {"mbmesh_survey.html", "mbmesh_survey_cesium.html", "x3dom-full.js", "x3dom.css", "multibeam/ZTopo.log", "multibeam/ZTopo.glb",
                                    "multibeam/ZTopo_tileset", "lidar/mbmesh_output/tileset"} and len(listed) == 8, str(listed))
        ok &= check("a run says how to copy publish_list.txt, with rsync and with tar",
                    "rsync -av -r --files-from=publish_list.txt . user@server:/path/to/directory/" in result.stdout and
                    "tar -cf survey_3dtiles.tar -T publish_list.txt" in result.stdout, result.stdout)
        result, ran = run()
        ok &= check("a second run makes nothing, and says so", result.returncode == 0 and ran == [] and "Up to date, not made again" in result.stdout, result.stderr + "\n".join(ran))
        ok &= check("a run that makes nothing still says how to copy publish_list.txt", "rsync -av -r --files-from=publish_list.txt" in result.stdout and "tar -cf" in result.stdout, result.stdout)
        # An input made newer: the grid of multibeam. Its GLB, its tileset and the survey page are stale; nothing else is.
        later = time.time() + 100
        os.utime(fresh / "multibeam" / "ZTopo.grd", (later, later))
        result, ran = run()
        ok &= check("a newer grid makes its GLB, then its tileset, then the survey page, and nothing else",
                    ran == ["mbgrd2gltf --input multibeam/ZTopo.grd", "mbglb2tiles --input multibeam/ZTopo.glb", "mbmesh --input ."], "\n".join(ran))
        past = time.time() - 1000   # an input is made newer than its outputs by touching it into the future, and old again once it has been used
        os.utime(fresh / "multibeam" / "ZTopo.grd", (past, past))
        # A swath file made newer: the mesh of lidar is made again, then its tileset, then the survey page
        later += 100
        os.utime(fresh / "lidar" / "swath1p.mb88", (later, later))
        result, ran = run()
        ok &= check("a newer swath file makes the mesh of its subdirectory, its tileset and the survey page",
                    ran == ["mbmesh --input lidar/datalistp.mb-1", "mbglb2tiles --input lidar/mbmesh_output/mesh.glb", "mbmesh --input ."], "\n".join(ran))
        os.utime(fresh / "lidar" / "swath1p.mb88", (past, past))
        # A missing page makes the command that writes it run again
        (fresh / "multibeam" / "ZTopo_cesium.html").unlink()
        result, ran = run()
        ok &= check("a missing output makes its command run again, and what depends on it", ran[:1] == ["mbgrd2gltf --input multibeam/ZTopo.grd"], "\n".join(ran))
        result, ran = run({"FORCE": "1"})
        ok &= check("FORCE=1 makes everything again", len(ran) == 9, "\n".join(ran))
        forced = script.TilesOptions(survey_directory=str(fresh), geoorigin=ORIGIN, lift_meters=856.0, force=True)
        script.generate_and_write(forced, str(script_path))
        result, ran = run()
        ok &= check("a shellscript made with --force makes everything again", len(ran) == 9, "\n".join(ran))
        # What -V says, as freshness(): after a full run all is up to date; an input made newer makes its commands, and what follows from them, run
        fresh_commands = script.plan(fresh_options)
        script_path_run = subprocess.run(["bash", str(script_path)], capture_output=True, text=True, env=env)
        ok &= check("-V: after a run every command is up to date", [r for r, _ in script.freshness(fresh_options, fresh_commands)] == [False] * 9 and
                    all("newer than inputs" in why for _, why in script.freshness(fresh_options, fresh_commands)))
        later = time.time() + 100
        os.utime(fresh / "multibeam" / "ZTopo.grd", (later, later))
        status = script.freshness(fresh_options, fresh_commands)
        ok &= check("-V: a newer grid makes its GLB run, and then what follows from it, with the reasons",
                    [(c.program, c.args[1], r) for c, (r, _) in zip(fresh_commands, status) if r] ==
                    [("mbgrd2gltf", "multibeam/ZTopo.grd", True), ("mbglb2tiles", "multibeam/ZTopo.glb", True), ("mbmesh", ".", True)] and
                    "multibeam/ZTopo.grd is newer than multibeam/ZTopo.glb" in status[0][1] and "made again by an earlier command" in status[4][1], str(status))
        (fresh / "lidar" / "ZTopo_cesium.html").unlink()
        os.utime(fresh / "multibeam" / "ZTopo.grd", (past, past))
        status = script.freshness(fresh_options, fresh_commands)
        ok &= check("-V: a missing output is the reason, by name", status[1] == (True, "lidar/ZTopo_cesium.html is missing"), str(status[1]))
        forced_options = script.TilesOptions(survey_directory=str(fresh), geoorigin=ORIGIN, lift_meters=856.0, force=True)
        ok &= check("-V with --force: every command runs", all(r and why == "--force" for r, why in script.freshness(forced_options, script.plan(forced_options))))
        ok &= check("the inputs of mbmesh are the datalist and the files it names, the processed ones too",
                    script.datalist_files(str(fresh / "lidar" / "datalistp.mb-1")) ==
                    [str(fresh / "lidar" / n) for n in ("datalistp.mb-1", "datalist.mb-1", "swath1.mb88", "swath1p.mb88")])
        blank = Path(tmp) / "a survey"
        for name in ("leg 2/line 88 a.mb88", "leg 2/line 88 ap.mb88", "line.mb88"):
            touch(blank / name)
        (blank / "datalist.mb-1").write_text("line.mb88 88 1.0\nleg 2/my list.mb-1 -1\n")
        (blank / "leg 2" / "my list.mb-1").write_text("P:line 88 a.mb88 88 1.0\nmissing line.mb88 88 1.0\n")
        ok &= check("a datalist and the files and datalists that it names may have blanks in their paths",
                    script.datalist_files(str(blank / "datalist.mb-1")) ==
                    [str(blank / n) for n in ("datalist.mb-1", "line.mb88", "leg 2/my list.mb-1", "leg 2/line 88 a.mb88", "leg 2/line 88 ap.mb88")])

        print("\n=== GeoOrigin and lift ===")
        info = "x.grd\t-122.31\t-122.3\t36.39\t36.4\t-846.2\t-800\t0.001\t0.001\t11\t11\t-842.845\t10\t842.9\t0\t0\n"
        extent = script.parse_grdinfo(info)
        ok &= check("gmt grdinfo -C -L2 is read", (extent.west, extent.z_min, extent.z_mean) == (-122.31, -846.2, -842.845))
        ok &= check("the GeoOrigin is the center and the mean height", all(abs(a - b) < 1e-9 for a, b in zip(script.geoorigin_of([extent]), (-122.305, 36.395, -842.845))))
        other = script.GridExtent(-122.29, -122.28, 36.40, 36.42, -700, -600, -650.0)
        ok &= check("the GeoOrigin of several grids is the center of the area they cover and the mean of their mean heights",
                    all(abs(a - b) < 1e-9 for a, b in zip(script.geoorigin_of([extent, other]), (-122.295, 36.405, -746.4225))))
        ok &= check("the lift puts the lowest point 10 m above the ellipsoid, to a meter", script.lift_of([extent]) == 857.0 and
                    script.lift_of([extent, script.GridExtent(0, 0, 0, 0, -100, 0, 0)]) == 857.0 and script.lift_of([script.GridExtent(0, 0, 0, 0, 30, 40, 35)]) == 0.0)
        ok &= check("numbers are written without trailing zeros", script.geoorigin_option((-122.3040, 36.39280, -842.8450)) == G)

        if shutil.which("gmt"):
            print("\n=== gmt ===")
            grid = Path(tmp) / "g.grd"
            subprocess.run(["gmt", "grdmath", "-R-122.31/-122.30/36.39/36.40", "-I0.001", "-846", "=", str(grid)], check=True, capture_output=True)
            extent = script.read_grid_extent(str(grid))
            ok &= check("a grid is read with gmt grdinfo", abs(extent.z_mean + 846) < 1e-6 and abs(script.geoorigin_of([extent])[0] + 122.305) < 1e-9)

    print("\n" + ("ALL CHECKS PASSED" if ok else "SOME CHECKS FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
