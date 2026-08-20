#!/usr/bin/env python3
import os
import sys
import glob
import shutil
import subprocess
from pathlib import Path

def main():
    root_dir = Path(__file__).resolve().parent
    build_dir = root_dir / "build"
    dist_dir = root_dir / "dist_windows"

    if dist_dir.exists():
        shutil.rmtree(dist_dir)
    dist_dir.mkdir(parents=True, exist_ok=True)

    print("\n--- [1/4] Locating Compiled Windows Executable ---")
    exe_candidates = [
        build_dir / "Release" / "WildfireVideoEditor.exe",
        build_dir / "WildfireVideoEditor.exe",
        build_dir / "bin" / "Release" / "WildfireVideoEditor.exe",
        build_dir / "bin" / "WildfireVideoEditor.exe",
    ]
    
    target_exe = None
    for cand in exe_candidates:
        if cand.exists():
            target_exe = cand
            break

    if not target_exe:
        found = list(build_dir.glob("**/WildfireVideoEditor.exe"))
        if found:
            target_exe = found[0]

    if not target_exe or not target_exe.exists():
        print(f"Error: Could not locate WildfireVideoEditor.exe in {build_dir}", file=sys.stderr)
        sys.exit(1)

    print(f"   -> Found executable: {target_exe}")
    dest_exe = dist_dir / "WildfireVideoEditor.exe"
    shutil.copy2(target_exe, dest_exe)

    print("\n--- [2/4] Deploying Qt 6 Runtime Dependencies via windeployqt ---")
    windeployqt_candidates = [
        "windeployqt",
        "windeployqt.exe",
        "C:/Qt/6.6.3/msvc2019_64/bin/windeployqt.exe",
    ]
    # Check all C:/Qt/*/*/bin/windeployqt.exe
    for p in glob.glob("C:/Qt/*/*/bin/windeployqt.exe"):
        windeployqt_candidates.append(p)

    windeployqt_bin = None
    for cand in windeployqt_candidates:
        if shutil.which(cand) or os.path.exists(cand):
            windeployqt_bin = cand
            break

    if windeployqt_bin:
        print(f"   -> Running windeployqt: {windeployqt_bin}")
        cmd = [
            windeployqt_bin,
            str(dest_exe),
            "--no-compiler-runtime",
            "--no-translations",
            "--verbose=1"
        ]
        subprocess.run(cmd, check=False)
    else:
        print("Warning: windeployqt not found, skipping windeployqt pass...")

    print("\n--- [3/4] Copying FFmpeg Dynamic Link Libraries (*.dll) ---")
    ffmpeg_dir = os.environ.get("FFMPEG_DIR", "")
    dll_sources = []
    if ffmpeg_dir and os.path.exists(ffmpeg_dir):
        dll_sources.extend(glob.glob(os.path.join(ffmpeg_dir, "bin", "*.dll")))
        dll_sources.extend(glob.glob(os.path.join(ffmpeg_dir, "*.dll")))
    
    # Also check local extracted ffmpeg folders
    for match in glob.glob(str(root_dir / "ffmpeg*" / "**" / "*.dll"), recursive=True):
        dll_sources.append(match)

    for dll in dll_sources:
        fname = os.path.basename(dll)
        dest = dist_dir / fname
        if not dest.exists():
            print(f"   -> Copying FFmpeg DLL: {fname}")
            shutil.copy2(dll, dest)

    print("\n--- [4/4] Creating Standalone Portable Windows Zip Archive ---")
    zip_path = root_dir / "WildfireVideoEditor-Windows-Portable"
    shutil.make_archive(str(zip_path), "zip", dist_dir)
    print(f"SUCCESS: Generated {zip_path}.zip")

if __name__ == "__main__":
    main()
