# Source Directory: **src/gsf/**

This directory contains the source files for the Generic Sensor Format (GSF)
library (libgsf). This library has been written and maintained by
[Leidos](https://leidos.com/) (formerly [Science Applications International
Corporation](saic.com); SAIC) through contracts with the U.S. Navy
since 1994. Within MB-System, this library is used to support the reading and
writing of seafloor mapping data in GSF files as format 121.

The source files have been modified from the Leidos release to achieve
portability and conformance to modern C and C++ standards. These source files
have been released by Leidos under the terms of the LGPLv2.1, which is different
than the GPL3 licensing applied to most of the source files in MB-System
distributions.

Information about the library, including the history and licensing, can be found
in the file [src/gsf/gsf_lib.pdf](gsf_lib.pdf).

See:

- [https://www.leidos.com/products/ocean-marine](https://www.leidos.com/products/ocean-marine)
- [https://en.wikipedia.org/wiki/Generic_sensor_format](https://en.wikipedia.org/wiki/Generic_sensor_format)

## Changes relative to the Leidos GSF 3.11 release

MB-System carries GSF-v03.11 as released by Leidos (December 2024), with the
changes listed below. Importing a later Leidos release overwrites these
files, so every change here must be checked against the new release and
reapplied if Leidos has not made an equivalent fix. Changes made inside the
source files are marked with comments containing "MB-System".

To list the differences yourself, convert the line endings of the Leidos
files to LF and compare them with this directory, e.g. with
`diff -r --strip-trailing-cr <leidos release> src/gsf`.

### Files

- Added by MB-System (not in the Leidos release): `README.md`,
  `CMakeLists.txt`, `Makefile.am`, `Makefile.in`, `LGPL_2-1.pdf`,
  `dump_gsf.c` (an SAIC example program kept from earlier GSF
  distributions) and the change summaries for versions 3.06, 3.07, 3.09
  and 3.10.
- Not imported from the Leidos release: `gsf.gcc` and `tools.ini` (Leidos
  build files; MB-System builds the library with CMake or Autotools).
- Line endings: Leidos ships `gsf.c`, `gsf.h`, `gsf_dec.c` and `gsf_enc.c`
  with CRLF line endings. They are stored here with LF line endings. Convert
  CRLF (and any CR-only) line endings to LF when importing.
- Identical to the Leidos release: `gsf.h`, `gsf_enc.c`, `gsf_enc.h`,
  `gsf_geo.c`, `gsf_indx.h`, `gsf_info.c` (apart from line endings), and the
  PDF documents `gsf_lib.pdf`, `gsf_spec.pdf` and
  `gsf_version_03_11_change_summary.pdf`.

### Portability and build changes

1. `gsf.c`, `gsf_indx.c` (2017): the block that redefines `fopen`, `fseek`
   and `ftell` as `fopen64`, `fseeko64` and `ftello64` (or `_fseeki64` and
   `_ftelli64` for MSVC) is enclosed in `#ifndef USE_DEFAULT_FILE_FUNCTIONS`.
   In `gsfStat()` (`gsf.c`), `#ifdef USE_DEFAULT_FILE_FUNCTIONS` selects
   plain `struct stat` and `stat()` instead of `_stati64()` or `stat64()`.
   The MB-System build files define `USE_DEFAULT_FILE_FUNCTIONS`, so the
   standard (large file aware) functions are used on all platforms.
2. `gsf_ft.h` (2019): `MAX_GSF_SF_MULT_VALUE` is the literal `4294967295`
   instead of `ULONG_MAX`, because `ULONG_MAX` is 2^64 - 1 on 64-bit Linux and
   macOS but the scale factor multiplier is stored in four bytes.
3. `gsf.c`, `gsfNumberParams()` (2026, commit 60d24b1ff): the result of
   `strchr()` on the `const char *params` argument is held in a
   `const char *` (compiler warning fix).
4. `gsf_indx.c` (2026, commit 60d24b1ff): new static function
   `ReadIndexRec()` wraps `fread()` and sets `gsfError` to
   `GSF_INDEX_FILE_READ_ERROR` on a short read. Every `fread()` of the index
   file in `gsfOpenIndex()`, `gsfCreateIndexFile()` and `gsfAppendIndexFile()`
   uses it and returns -1 (closing the index file where the original code
   would have continued). In `gsfOpenIndex()`, a failed read of the index
   version string is treated like an old index file: the index file is
   recreated.
5. `gsf_indx.c`, `is_path()` (2026, issue #1605, commit 20e82981d):
   `info.st_mode & S_IFDIR` is replaced by `S_ISDIR(info.st_mode)`, because
   strict `-std=c99` builds with glibc do not define `S_IFDIR`.

### Fixes for corrupt or malicious GSF files (2026, issue #1741)

These changes make the decoders reject records whose counts or sizes do not
fit in the record, instead of reading past the end of the static record
buffer or writing past the end of heap arrays. They do not change how valid
records are decoded.

6. `gsf_dec.h`, `gsf_dec.c`, `gsf.c`: `gsfDecodeSoundVelocityProfile()`,
   `gsfDecodeProcessingParameters()`, `gsfDecodeSensorParameters()` and
   `gsfDecodeComment()` take a new last argument `int record_size`, and
   `gsfUnpackStream()` passes `dataSize`, as it already does for
   `gsfDecodeSwathBathymetryPing()`.
7. `gsfDecodeComment()`: return -1 with `GSF_COMMENT_RECORD_DECODE_FAILED`
   if `comment_length` is negative or larger than the bytes left in the
   record.
8. `gsfDecodeSoundVelocityProfile()`: return -1 with
   `GSF_SVP_RECORD_DECODE_FAILED` if `number_points` is negative or more than
   (bytes left in the record) / 8.
9. `gsfDecodeProcessingParameters()` and `gsfDecodeSensorParameters()`:
   return -1 (`GSF_PROCESS_PARAM_RECORD_DECODE_FAILED` or
   `GSF_SENSOR_PARAM_RECORD_DECODE_FAILED`) if `number_parameters` exceeds
   `GSF_MAX_PROCESSING_PARAMETERS` or `GSF_MAX_SENSOR_PARAMETERS`. The check
   is made before the count is stored in the file table, because
   `gsfFree()` loops over `param[]` with the stored count. Also return -1 if
   a `param_size` is negative or larger than the bytes left in the record.
10. `gsf.c`, `gsfFree()`: the loops that free `process_parameters.param[]`
    and `sensor_parameters.param[]` also stop at
    `GSF_MAX_PROCESSING_PARAMETERS` and `GSF_MAX_SENSOR_PARAMETERS`.
11. `gsf_dec.c`, `gsfDecodeSwathBathymetryPing()`:
    - `scaleTable[subrecord_id - 1]` is only read for beam array subrecord
      ids (1 to `GSF_MAX_PING_ARRAY_SUBRECORDS`). The original code indexed
      it for every subrecord, including the scale factor subrecord (id 100)
      and the sensor specific subrecords, which reads past the end of the
      31 element array on every ping. For other ids `field_size` is set to
      `GSF_FIELD_SIZE_DEFAULT`; it is only used by the beam array
      subrecords.
    - For a compressed beam array subrecord, return -1 with
      `GSF_MB_PING_RECORD_DECODE_FAILED` if `subrecord_size` is larger than
      the bytes left in the record (`DecodeCompressedArray()` and
      `DecodeCompressedUnsignedShortArray()` read `subrecord_size` bytes).
    - `DecodeBRBIntensity()` is passed the bytes left in the record.
12. `gsf_dec.c`, `DecodeBRBIntensity()`: new last argument `int max_size`.
    Return -1 with `GSF_MB_PING_RECORD_DECODE_FAILED` if `bits_per_sample`
    is not 12 and gives more than four bytes per sample (each sample is
    stored in an `unsigned int`, so larger sizes wrote past the end of the
    samples array), or if a beam header (12 bytes) or a beam's samples do
    not fit in `max_size`.
13. `gsf.c`: `streamBuff` is enlarged from `GSF_MAX_RECORD_SIZE` to
    `GSF_MAX_RECORD_SIZE + GSF_STREAM_BUFF_PAD` (`4 * 32768 + 8192` bytes).
    The uncompressed beam array decoders read `number_beams` values (at most
    32767 values of at most four bytes) without checking them against the
    record size, so an array near the end of a maximum size record could
    read past the end of `streamBuff`. Record sizes are still limited to
    `GSF_MAX_RECORD_SIZE`.
14. `gsf_compress.c`:
    - `DecodeCompressedArray()`: return -1 with `GSF_COMPRESSION_FAILED` if
      `compressed_size - 1 <= 0`, as `DecodeCompressedUnsignedShortArray()`
      already does.
    - `UncompressIntArray()`: return 0 (failure) if the model order `p` read
      from the file is negative or larger than either array length.
    - `S16Decode()`: new last argument `n`, the number of values the output
      array can hold. Each word is unpacked into a scratch array and copied
      only if it fits; otherwise `n + 1` is returned and
      `UncompressIntArray()` fails. The original code wrote up to 14 values
      per input word with no limit, overflowing the output array (this
      replaces the TODO comment in the original function).
