#!/usr/bin/env python3
"""
Packs lib/detect/include/weights.h's ai8xize-generated KERNELS/BIAS_0..3
macros into weights.bin, the SD-card file cnn_load_weights()/cnn_load_bias()
(lib/detect/src/cnn.c) read at boot instead of the compiled-in arrays those
macros used to back directly. See cnn.h's doc comment on
cnn_weight_reader_fn for why: baking ~291 KB of weight/bias data into FLASH
was blowing this firmware's app-flash budget.

This does NOT re-encode the data - it extracts the exact same bytes the old
`static const uint32_t kernels[] = KERNELS;` / `static const uint8_t
bias_N[] = BIAS_N;` arrays in cnn.c used to compile to, by compiling those
same macros in a throwaway translation unit and reading the resulting
object file's sections. That keeps this script from ever needing its own
(possibly buggy, possibly stale) understanding of ai8xize's macro syntax -
the real C preprocessor and compiler do that part, exactly as they did
before this change.

Output format (all fields little-endian, matching MAX78000's native
endianness):
    uint32_t magic    (MAGIC below)
    uint32_t version  (FORMAT_VERSION below)
    uint32_t crc32     (JAMCRC-style: compute_crc32()'s convention in
                        lib/crc/crc32.cpp - init 0xFFFFFFFF, NO final
                        complement, i.e. NOT the same number
                        zlib.crc32()/binascii.crc32() return directly -
                        see jamcrc() below) over everything that follows
    <kernels stream bytes, exactly what KERNELS expanded to>
    <bias_0 bytes><bias_1 bytes><bias_2 bytes><bias_3 bytes>

Usage: lib/detect/tools/pack_weights.py [-o OUTPUT] [--cc COMPILER]
"""
import argparse
import pathlib
import struct
import subprocess
import sys
import tempfile

MAGIC = 0x574D4431  # 'WMD1' - arbitrary, just a format sentinel
FORMAT_VERSION = 1

THIS_DIR = pathlib.Path(__file__).resolve().parent
DETECT_INCLUDE = THIS_DIR.parent / "include"
WEIGHTS_H = DETECT_INCLUDE / "weights.h"

EXTRACTOR_SRC = """\
#include <stdint.h>
#include "weights.h"
const uint32_t pack_kernels[] = KERNELS;
const uint8_t  pack_bias_0[]  = BIAS_0;
const uint8_t  pack_bias_1[]  = BIAS_1;
const uint8_t  pack_bias_2[]  = BIAS_2;
const uint8_t  pack_bias_3[]  = BIAS_3;
"""


def jamcrc(data: bytes, crc: int = 0xFFFFFFFF) -> int:
    """Bit-for-bit port of lib/crc/crc32.cpp's compute_crc32() - same
    algorithm, same default seed, same lack of a final complement. Do not
    swap this for zlib.crc32()/binascii.crc32(): those return the
    standard CRC-32 value, which is bitwise NOT this one."""
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1) & 0xFFFFFFFF)
    return crc & 0xFFFFFFFF


def extract_symbol(obj_path: pathlib.Path, section: str, objcopy: str) -> bytes:
    with tempfile.NamedTemporaryFile(suffix=".bin") as tmp:
        subprocess.run(
            [objcopy, f"--dump-section={section}={tmp.name}", str(obj_path)],
            check=True,
        )
        return pathlib.Path(tmp.name).read_bytes()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "-o", "--output", type=pathlib.Path,
        default=THIS_DIR / "weights.bin",
        help="output path (default: lib/detect/tools/weights.bin)",
    )
    parser.add_argument(
        "--cc", default="arm-none-eabi-gcc",
        help="compiler to extract the macro-expanded arrays with "
             "(default: arm-none-eabi-gcc - the same compiler that used "
             "to compile these arrays directly into cnn.c; any C "
             "compiler works since these are plain integer literals with "
             "no architecture-specific content, confirmed by inspection "
             "of weights.h)",
    )
    parser.add_argument(
        "--objcopy", default=None,
        help="objcopy to use (default: derived from --cc)",
    )
    args = parser.parse_args()

    if not WEIGHTS_H.is_file():
        print(f"error: {WEIGHTS_H} not found", file=sys.stderr)
        return 1

    objcopy = args.objcopy
    if objcopy is None:
        objcopy = args.cc.replace("gcc", "objcopy") if "gcc" in args.cc else "objcopy"

    with tempfile.TemporaryDirectory() as tmp_dir:
        tmp_dir_path = pathlib.Path(tmp_dir)
        src_path = tmp_dir_path / "extractor.c"
        obj_path = tmp_dir_path / "extractor.o"
        src_path.write_text(EXTRACTOR_SRC)

        subprocess.run(
            [
                args.cc, "-c", "-O0", "-fdata-sections",
                f"-I{DETECT_INCLUDE}",
                "-o", str(obj_path), str(src_path),
            ],
            check=True,
        )

        kernels = extract_symbol(obj_path, ".rodata.pack_kernels", objcopy)
        bias_0 = extract_symbol(obj_path, ".rodata.pack_bias_0", objcopy)
        bias_1 = extract_symbol(obj_path, ".rodata.pack_bias_1", objcopy)
        bias_2 = extract_symbol(obj_path, ".rodata.pack_bias_2", objcopy)
        bias_3 = extract_symbol(obj_path, ".rodata.pack_bias_3", objcopy)

    expected_bias_lens = (224, 224, 255, 208)
    actual_bias_lens = (len(bias_0), len(bias_1), len(bias_2), len(bias_3))
    if actual_bias_lens != expected_bias_lens:
        print(
            f"error: bias array lengths {actual_bias_lens} don't match "
            f"cnn_load_bias()'s hardcoded {expected_bias_lens} - weights.h "
            "and cnn.c have drifted apart (e.g. a model swap that updated "
            "one but not the other); re-check both before packing.",
            file=sys.stderr,
        )
        return 1

    payload = kernels + bias_0 + bias_1 + bias_2 + bias_3
    crc = jamcrc(payload)

    header = struct.pack("<III", MAGIC, FORMAT_VERSION, crc)
    args.output.write_bytes(header + payload)

    print(f"wrote {args.output} ({len(header) + len(payload)} bytes)")
    print(f"  kernels stream: {len(kernels)} bytes")
    print(f"  bias_0..3:      {sum(actual_bias_lens)} bytes {actual_bias_lens}")
    print(f"  crc32 (jamcrc): 0x{crc:08x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
