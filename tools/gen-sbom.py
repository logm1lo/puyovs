#!/usr/bin/env python3
"""Writes a CycloneDX 1.5 SBOM (JSON) for PuyoVS's bundled dependencies.

Uses only the standard library and git. Submodules are read from `git submodule status`; vendored
copies without a git history are listed from the table below and must be updated by hand when
they change (docs/security/dependencies.md has the same table).

usage: tools/gen-sbom.py [--version X.Y.Z] [-o sbom.cdx.json]
"""
import argparse
import datetime
import json
import subprocess
import sys
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# path -> (name, purl base, license, upstream)
SUBMODULES = {
    "ThirdParty/enet/enet": ("enet", "pkg:github/lsalzman/enet", "MIT", "https://github.com/lsalzman/enet"),
    "ThirdParty/glm/glm": ("glm", "pkg:github/g-truc/glm", "MIT", "https://github.com/g-truc/glm"),
    "ThirdParty/jsoncpp/jsoncpp": ("jsoncpp", "pkg:github/open-source-parsers/jsoncpp", "MIT", "https://github.com/open-source-parsers/jsoncpp"),
    "ThirdParty/ogg/ogg": ("libogg", "pkg:github/xiph/ogg", "BSD-3-Clause", "https://github.com/xiph/ogg"),
    "ThirdParty/vorbis/vorbis": ("libvorbis", "pkg:github/xiph/vorbis", "BSD-3-Clause", "https://github.com/xiph/vorbis"),
    "ThirdParty/libspng/libspng": ("libspng", "pkg:github/randy408/libspng", "BSD-2-Clause", "https://github.com/randy408/libspng"),
    "ThirdParty/sdl-ttf/sdl-ttf": ("SDL_ttf", "pkg:github/libsdl-org/SDL_ttf", "Zlib", "https://github.com/libsdl-org/SDL_ttf"),
    "ThirdParty/sdl/sdl": ("SDL2", "pkg:github/libsdl-org/SDL", "Zlib", "https://github.com/libsdl-org/SDL"),
    "ThirdParty/zlib-ng/zlib-ng": ("zlib-ng", "pkg:github/zlib-ng/zlib-ng", "Zlib", "https://github.com/zlib-ng/zlib-ng"),
}

# Copied into the tree, no git metadata: (name, version, license, upstream, location)
VENDORED = [
    ("vgmstream", "r992 (2012, estimated)", "ISC", "https://github.com/vgmstream/vgmstream", "ThirdParty/vgmstream"),
    ("stb_vorbis", "0.99996 (2007)", "MIT OR Unlicense", "https://github.com/nothings/stb", "Audiolib/minivorbis.cpp"),
    ("minimp3 (Bellard/Fiedler)", "2007", "LGPL-2.1-or-later", "https://keyj.emphy.de/minimp3/", "Audiolib/minimp3.c"),
    ("speex resampler", "unknown", "BSD-3-Clause", "https://github.com/xiph/speexdsp", "Audiolib/speex"),
    ("TinyThread++", "1.1", "Zlib", "https://tinythreadpp.bitsnbites.eu/", "Audiolib/tinythread.cpp"),
    ("FreeType (via SDL_ttf external)", "2.13.2", "FTL OR GPL-2.0-only", "https://freetype.org/", "ThirdParty/sdl-ttf/sdl-ttf/external/freetype"),
]


def git(*args, cwd=ROOT):
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, check=True).stdout


def submodule_components():
    out = []
    for line in git("submodule", "status").splitlines():
        parts = line.strip().lstrip("+-U").split()
        if len(parts) < 2 or parts[1] not in SUBMODULES:
            continue
        sha, path = parts[0], parts[1]
        name, purl, lic, url = SUBMODULES[path]
        try:
            described = git("describe", "--tags", "--always", sha, cwd=ROOT / path).strip()
        except subprocess.CalledProcessError:
            described = sha
        out.append({
            "type": "library",
            "bom-ref": f"{purl}@{sha}",
            "name": name,
            "version": described,
            "purl": f"{purl}@{sha}",
            "licenses": [{"expression": lic}],
            "hashes": [{"alg": "SHA-1", "content": sha}],
            "externalReferences": [{"type": "vcs", "url": url}],
            "properties": [{"name": "puyovs:path", "value": path}],
        })
    return out


def vendored_components():
    return [{
        "type": "library",
        "bom-ref": f"vendored:{loc}",
        "name": name,
        "version": version,
        "licenses": [{"expression": lic}],
        "externalReferences": [{"type": "website", "url": url}],
        "properties": [{"name": "puyovs:path", "value": loc}, {"name": "puyovs:vendored", "value": "true"}],
    } for name, version, lic, url, loc in VENDORED]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", default="32.0.0")
    ap.add_argument("-o", "--output", default="-")
    args = ap.parse_args()

    head = git("rev-parse", "HEAD").strip()
    bom = {
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "serialNumber": f"urn:uuid:{uuid.uuid4()}",
        "version": 1,
        "metadata": {
            "timestamp": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "component": {
                "type": "application",
                "bom-ref": "puyovs",
                "name": "PuyoVS",
                "version": args.version,
                "licenses": [{"expression": "GPL-3.0-or-later"}],
                "properties": [{"name": "puyovs:commit", "value": head}],
            },
        },
        "components": submodule_components() + vendored_components(),
    }
    text = json.dumps(bom, indent=2) + "\n"
    if args.output == "-":
        sys.stdout.write(text)
    else:
        Path(args.output).write_text(text)


if __name__ == "__main__":
    main()
