#!/usr/bin/env python3
"""Package a tested Windows x64 FIZR build with its format-specific resources."""
import argparse
import hashlib
import re
import struct
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def binary_in(build, filename):
    matches = [p for p in (build / "plugins").rglob(filename) if p.is_file()]
    if len(matches) != 1:
        raise ValueError(f"Expected one {filename} in {build / 'plugins'}, found {matches}")
    path = matches[0]
    with path.open("rb") as f:
        if f.read(2) != b"MZ":
            raise ValueError(f"Invalid Windows binary: {path}")
        f.seek(60)
        f.seek(struct.unpack("<I", f.read(4))[0])
        if f.read(6) != b"PE\0\0\x64\x86":
            raise ValueError(f"Expected x64 PE: {path}")
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    version = re.search(r"project\(FIZRDesktop VERSION ([\d.]+)", (ROOT / "desktop/CMakeLists.txt").read_text()).group(1)
    name = f"s3g-FIZR-plugin-{version}-Windows-x64-experimental"
    vst = binary_in(args.build, "s3g FIZR.vst3")
    clap = binary_in(args.build, "s3g FIZR.clap")
    bundle = vst.parents[2]
    if vst.relative_to(bundle).as_posix() != "Contents/x86_64-win/s3g FIZR.vst3" or bundle.name != vst.name:
        raise ValueError(f"Unexpected VST3 bundle layout: {vst}")
    args.output.mkdir(exist_ok=True, parents=True)
    archive = args.output / (name + ".zip")
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
        def add(path, dest):
            z.write(path, name + "/" + dest)

        for base in [bundle / "Contents/Resources", clap.parent]:
            for resource in ["Fonts/IBMPlexMono-Regular.ttf", "Fonts/IBMPlexMono-Medium.ttf",
                             "Licenses/FIZR.txt", "Licenses/IBM-Plex.txt", "Licenses/Thru-Reverb.txt",
                             "Licenses/CLAP.txt", "Licenses/clap-wrapper.txt", "Licenses/VST3.txt", "Licenses/VSTGUI.txt"]:
                if not (base / resource).is_file():
                    raise ValueError(f"Missing {resource} in {base}")
        for path in sorted(bundle.rglob("*")):
            if path.is_file():
                add(path, "VST3/" + path.relative_to(bundle.parent).as_posix())
        add(clap, "CLAP/s3g FIZR/" + clap.name)
        for directory in ["Fonts", "Licenses"]:
            for path in sorted((clap.parent / directory).glob("*")):
                if path.is_file():
                    add(path, "CLAP/s3g FIZR/" + path.relative_to(clap.parent).as_posix())
        add(ROOT / "desktop/windows/START HERE.txt", "START HERE.txt")
        for filename in ["LICENSE", "THIRD_PARTY_NOTICES.md"]:
            add(ROOT / filename, filename)
        add(args.build / "Hollow Exchange.fizr", "Examples/Hollow Exchange.fizr")
        for path in sorted((ROOT / "docs").rglob("*")):
            if path.is_file() and not path.name.startswith("."):
                add(path, path.relative_to(ROOT).as_posix())
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_suffix(".zip.sha256").write_bytes(f"{digest}  {archive.name}\n".encode("ascii"))
    print(archive)


if __name__ == "__main__":
    main()
