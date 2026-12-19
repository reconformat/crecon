"""
Checks melds written by crecon with recon-spec's reference reader.

    python tests/conformance/check_wall2meld.py RECON_SPEC_DIR WALL2MELD [DUMP]

Every wall fixture is converted with WALL2MELD (recon-wall2meld), uncompressed, with -z (gzip,
shuffled), -z -n (gzip) and -j (bzip2), and
the meld is read by recon-spec's tools/reference_reader.py, written from CLARIFICATIONS.md alone:
it must give the fixture's expected.json (as a meld). With DUMP (recon-dump), crecon's own reader
must give it too. Needs msgpack (pip install msgpack). Exit status is the number of failures.

Copyright (c) 2026 CAE Tech Limited
SPDX-License-Identifier: MIT
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile


def main(argv: list[str]) -> int:
    if len(argv) not in (2, 3):
        print(__doc__)
        return 2
    spec, wall2meld = argv[0], argv[1]
    dump = argv[2] if len(argv) == 3 else None
    sys.path.insert(0, os.path.join(spec, "tools"))
    from compare import compare  # noqa: E402
    import reference_reader  # noqa: E402

    fixtures = os.path.join(spec, "fixtures")
    with open(os.path.join(fixtures, "index.json"), encoding="utf-8") as fp:
        index = json.load(fp)["fixtures"]
    failed = 0
    checked = 0
    with tempfile.TemporaryDirectory() as tmp:
        for f in index:
            if not f["file"].endswith(".wll") or f.get("error") or "expected" not in f:
                continue
            with open(os.path.join(fixtures, f["expected"]), encoding="utf-8") as fp:
                expected = json.load(fp)
            expected["format"] = "meld"
            for flags in ([], ["-z"], ["-z", "-n"], ["-j"]):
                name = "%s %s" % (f["name"], " ".join(flags) or "uncompressed")
                out = os.path.join(tmp, f["name"] + "".join(flags) + ".mld")
                proc = subprocess.run([wall2meld] + flags + [os.path.join(fixtures, f["file"]), out],
                                      capture_output=True)
                if proc.returncode != 0:
                    failed += 1
                    print("FAIL %s: recon-wall2meld exited %d: %s"
                          % (name, proc.returncode, proc.stderr.decode("utf-8", "replace").strip()))
                    continue
                with open(out, "rb") as fp:
                    data = fp.read()
                try:
                    problems = compare(expected, reference_reader.read_meld(data))
                except Exception as e:  # noqa: BLE001 - any failure to read is a failure
                    problems = ["reference reader: %s" % (e,)]
                if dump is not None:
                    proc = subprocess.run([dump, out], capture_output=True)
                    if proc.returncode != 0:
                        problems.append("recon-dump exited %d" % proc.returncode)
                    else:
                        problems += ["recon-dump: " + p for p in compare(expected, json.loads(proc.stdout))]
                checked += 1
                if problems:
                    failed += 1
                    print("FAIL %s" % name)
                    for p in problems[:10]:
                        print("     " + p)
                else:
                    print("ok   %s" % name)
    print("%d of %d melds read as expected" % (checked - failed, checked))
    return failed


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
