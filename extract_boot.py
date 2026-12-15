#!/usr/bin/env python3
"""Extract a single partition image from an OTA payload.bin stored inside a
zip, without ever writing payload.bin to disk (streamed via ZipExtFile)."""
import sys
import zipfile

from payload_dumper.dumper import Dumper

OZIP = "10010111_24922_OPD2407_11_A_OTA_0390_all_omAfwS.ozip"
ENTRY = "payload.bin"
PARTITION = sys.argv[1] if len(sys.argv) > 1 else "boot"
OUT = sys.argv[2] if len(sys.argv) > 2 else "fwmeta"

with zipfile.ZipFile(OZIP) as zf:
    with zf.open(ENTRY) as pf:  # seekable view into the zip entry
        d = Dumper(pf, out=OUT, images=PARTITION, workers=1)
        d.run()
print("done:", PARTITION, "->", OUT)
