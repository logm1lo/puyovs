"""Tests tools/gen-sbom.py --components: good lists merge, anything malformed is refused.

Calls shipped_components() directly, so it needs neither git nor a checkout (git refuses
checkouts owned by another user, as in the CI containers).
Run by ctest (Tests/CMakeLists.txt) or directly: python3 -I tools/test_gen_sbom.py
"""

import importlib.util
import json
import sys
import tempfile
from pathlib import Path

# No __pycache__ next to the scripts.
sys.dont_write_bytecode = True
GEN = Path(__file__).resolve().parent / "gen-sbom.py"
spec = importlib.util.spec_from_file_location("gen_sbom", GEN)
gen_sbom = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen_sbom)

GOOD = {"name": "Qt", "version": "6.12.1", "package": "windows", "license": "LGPL-3.0-only",
        "purl": "pkg:generic/qt@6.12.1", "url": "https://www.qt.io/"}

failures = []


def expect(name, ok, tmp, *lists):
    """Returns the components when ok, else checks that the lists are refused."""
    paths = []
    for i, content in enumerate(lists):
        f = Path(tmp) / f"{name.replace(' ', '_')}{i}.json"
        f.write_bytes(content if isinstance(content, bytes) else json.dumps(content).encode())
        paths.append(str(f))
    try:
        result = gen_sbom.shipped_components(paths)
    except (SystemExit, ValueError) as e:
        if ok:
            failures.append(f"{name}: refused: {e}")
        return None
    if not ok:
        failures.append(f"{name}: accepted, expected a refusal")
    return result


with tempfile.TemporaryDirectory() as tmp:
    shipped = expect("good lists", True, tmp, [GOOD, dict(GOOD)],
                     [{"name": "zlib1g", "version": "1:1.3", "package": "appimage"}])
    if shipped is not None:
        refs = sorted(c["bom-ref"] for c in shipped)
        if refs != ["appimage:zlib1g@1:1.3", "windows:Qt@6.12.1"]:
            failures.append(f"good lists: unexpected components {refs}")
        if any(c.get("licenses") == [{"expression": None}] for c in shipped):
            failures.append("good lists: null license expression in output")

    expect("not a list", False, tmp, {"name": "x"})
    expect("entry not an object", False, tmp, ["x"])
    expect("unknown key", False, tmp, [dict(GOOD, extra="x")])
    expect("missing version", False, tmp, [{k: v for k, v in GOOD.items() if k != "version"}])
    expect("null optional value", False, tmp, [dict(GOOD, license=None)])
    expect("number value", False, tmp, [dict(GOOD, version=6)])
    expect("empty value", False, tmp, [dict(GOOD, name="")])
    expect("control character", False, tmp, [dict(GOOD, name="Qt\nx")])
    expect("value too long", False, tmp, [dict(GOOD, url="x" * 513)])
    expect("unknown package", False, tmp, [dict(GOOD, package="macos")])
    expect("file over 1 MiB", False, tmp, b"[" + b" " * (1 << 20) + b"]")
    expect("not JSON", False, tmp, b"\xff\xfe")
    expect("too many components", False, tmp,
           [dict(GOOD, name=f"lib{i}") for i in range(2001)])

if failures:
    print("\n".join(failures))
    sys.exit(1)
print("ok  gen-sbom.py --components: good lists merge, malformed ones are refused")
