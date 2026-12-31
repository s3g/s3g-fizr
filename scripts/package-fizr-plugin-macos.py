#!/usr/bin/env python3
"""Package the tested universal macOS VST3 and CLAP for another Mac."""
import argparse
import hashlib
import plistlib
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAC = ROOT / "desktop" / "macos"

def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def copy_tree(source, target):
    shutil.copytree(source, target, ignore=shutil.ignore_patterns(".DS_Store", "._*"))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="tested single-config Release build")
    parser.add_argument("output", type=Path, help="destination directory")
    stage = parser.add_mutually_exclusive_group(required=True)
    stage.add_argument("--release", action="store_true", help="public release")
    stage.add_argument("--rc", type=int, help="release candidate number")
    stage.add_argument("--test", type=int, help="private test build number")
    args = parser.parse_args()
    label = "rc" if args.rc is not None else "test"
    serial = args.rc if args.rc is not None else args.test
    if serial is not None and serial < 1:
        parser.error("build number must be positive")
    build = args.build.resolve()
    output = args.output.resolve()
    version = None
    bundles = {}
    for ext in ("vst3", "clap"):
        bundle = build / "plugins" / f"s3g FIZR.{ext}"
        plist = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
        current = plist["CFBundleShortVersionString"]
        if (not re.fullmatch(r"\d+\.\d+\.\d+", current)
                or (version and current != version)
                or plist["CFBundleIdentifier"] != f"com.s3g.fizr.{ext}"):
            parser.error(f"unexpected identity in {bundle}")
        version = current
        executable = bundle / "Contents/MacOS/s3g FIZR"
        subprocess.run(["lipo", str(executable), "-verify_arch", "arm64", "x86_64"], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", "--all-architectures", str(bundle)], check=True)
        if any(p.is_symlink() for p in bundle.rglob("*")):
            parser.error(f"unexpected symbolic link in {bundle}")
        bundles[ext] = bundle
    suffix = "" if args.release else f"-{label}.{serial}"
    name = f"s3g-FIZR-plugin-{version}{suffix}-macOS-universal"
    output.mkdir(parents=True, exist_ok=True)
    archive = output / (name + ".zip")
    checksum = output / (archive.name + ".sha256")
    if archive.exists() or checksum.exists():
        parser.error("build name already exists; choose a new directory or build number")
    with tempfile.TemporaryDirectory(dir=output) as temporary:
        stage = Path(temporary) / name
        (stage / "Checksums").mkdir(parents=True)
        (stage / "Examples").mkdir()
        for ext, bundle in bundles.items():
            copy_tree(bundle, stage / "Plugins" / bundle.name)
            (stage / "Checksums" / f"{ext}.sha256").write_text(sha256(bundle / "Contents/MacOS/s3g FIZR") + "\n")
        (stage / "Package.version").write_text(version + "\n")
        for filename in ("Install FIZR Plugin.command", "START HERE.txt"):
            shutil.copy2(MAC / filename, stage / filename)
        (stage / "Install FIZR Plugin.command").chmod(0o755)
        shutil.copyfile(build / "Hollow Exchange.fizr", stage / "Examples/Hollow Exchange.fizr")
        for filename in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
            shutil.copyfile(ROOT / filename, stage / filename)
        copy_tree(ROOT / "docs", stage / "docs")
        for rel in ("assets/fonts/OFL.txt", "assets/licenses/Thru-Reverb-LICENSE.txt"):
            target = stage / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / rel, target)
        staged_zip = Path(temporary) / archive.name
        subprocess.run(["/usr/bin/zip", "-q", "-X", "-r", str(staged_zip), name], cwd=temporary, check=True)
        digest = sha256(staged_zip)
        staged_zip.rename(archive)
        checksum.write_text(f"{digest}  {archive.name}\n")
    print(archive)
    print(checksum)

if __name__ == "__main__":
    main()
