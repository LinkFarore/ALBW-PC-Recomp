#!/usr/bin/env python3
"""Turn a process manifest (tools/process/build_process_manifest.py) into the
template the program ships (config/albw-<region>.process.json): the same file
without the paths of the machine it was made on.

    python3 tools/region/make_process_template.py MANIFEST.json OUT.json
"""
import json
import sys

m = json.load(open(sys.argv[1]))
src = m.pop("source")
m["source_template"] = {k: src[k] for k in ("code_bin_sha256", "code_bin_size", "layout_authority",
                                             "romfs_service_size")}
with open(sys.argv[2], "w") as f:
    json.dump(m, f, indent=1)
    f.write("\n")
