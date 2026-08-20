#!/usr/bin/env python3
import os
import sys
import shutil
import subprocess
from pathlib import Path

def run(cmd, check=True, cwd=None):
    print(f"==> Executing: {' '.join(cmd) if isinstance(cmd, list) else cmd}")
    res = subprocess.run(cmd, shell=isinstance(cmd, str), check=check, text=True, capture_output=True, cwd=cwd)
    if res.stdout:
        print(res.stdout.strip())
    if res.stderr and res.returncode != 0:
        print(res.stderr.strip(), file=sys.stderr)
    return res

def main():
    root_dir = Path(__file__).resolve().parent
    build_dir = root_dir / "build"
    build_dir.mkdir(exist_ok=True)

    # 1. CMake Configure & Build
    print("\n--- [1/6] Compiling Wildfire Video Editor in Release Mode ---")
    qt_candidates = [
        "/opt/homebrew/opt/qt@6",
        "/opt/homebrew/opt/qt",
        "/usr/local/opt/qt@6",
        "/usr/local/opt/qt",
    ]
    qt_prefix = "/opt/homebrew/opt/qt"
    for cand in qt_candidates:
        if os.path.exists(cand):
            qt_prefix = cand
            break

    ffmpeg_candidates = [
        "/opt/homebrew/opt/ffmpeg",
        "/opt/homebrew",
        "/usr/local/opt/ffmpeg",
        "/usr/local",
    ]
    ffmpeg_prefix = "/opt/homebrew/opt/ffmpeg"
    for cand in ffmpeg_candidates:
        if os.path.exists(cand):
            ffmpeg_prefix = cand
            break

    run([
        "cmake", "-B", str(build_dir), "-S", str(root_dir),
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_PREFIX_PATH={qt_prefix};{ffmpeg_prefix};/opt/homebrew;/usr/local"
    ])

    run(["cmake", "--build", str(build_dir), "--config", "Release", "--parallel"])

    app_bundle = build_dir / "WildfireVideoEditor.app"
    if not app_bundle.exists():
        print(f"Error: {app_bundle} not found!", file=sys.stderr)
        sys.exit(1)

    macos_dir = app_bundle / "Contents" / "MacOS"
    frameworks_dir = app_bundle / "Contents" / "Frameworks"
    plugins_dir = app_bundle / "Contents" / "PlugIns"
    binary_path = macos_dir / "WildfireVideoEditor"

    frameworks_dir.mkdir(parents=True, exist_ok=True)
    plugins_dir.mkdir(parents=True, exist_ok=True)

    # 2. Run macdeployqt
    print("\n--- [2/6] Deploying Qt Frameworks & Plugins via macdeployqt ---")
    macdeployqt_candidates = [
        f"{qt_prefix}/bin/macdeployqt",
        "/opt/homebrew/opt/qt@6/bin/macdeployqt",
        "/opt/homebrew/opt/qt/bin/macdeployqt",
        "/usr/local/opt/qt@6/bin/macdeployqt",
        "/usr/local/opt/qt/bin/macdeployqt",
        "macdeployqt",
    ]
    macdeployqt_bin = None
    for cand in macdeployqt_candidates:
        if shutil.which(cand) or os.path.exists(cand):
            macdeployqt_bin = cand
            break

    if macdeployqt_bin:
        run([macdeployqt_bin, str(app_bundle), "-libpath=/opt/homebrew/lib", "-libpath=/usr/local/lib"], check=False)
    else:
        print("macdeployqt not found, proceeding with dynamic library resolution...")

    # 3. Resolve all FFmpeg & third-party dylib dependencies recursively
    print("\n--- [3/6] Resolving and Copying Dynamic Libraries into Frameworks ---")
    visited = set()

    def get_dependencies(target_file):
        try:
            out = subprocess.check_output(["otool", "-L", str(target_file)], text=True)
            deps = []
            for line in out.strip().splitlines()[1:]:
                dep = line.strip().split()[0]
                if dep.startswith("/opt/homebrew") or dep.startswith("/usr/local"):
                    deps.append(dep)
            return deps
        except Exception:
            return []

    def collect_and_copy(target):
        for dep in get_dependencies(target):
            real_dep = os.path.realpath(dep)
            libname = os.path.basename(dep)
            dest = frameworks_dir / libname
            if dest not in visited:
                visited.add(dest)
                if not dest.exists() and os.path.exists(real_dep):
                    print(f"   -> Copying dependency: {libname}")
                    shutil.copy2(real_dep, dest)
                    os.chmod(dest, 0o755)
                    collect_and_copy(dest)

    collect_and_copy(binary_path)

    for item in list(frameworks_dir.glob("*.dylib")):
        collect_and_copy(item)

    # 4. Rewrite Mach-O IDs and RPATH references
    print("\n--- [4/6] Rewriting Mach-O Install Names & RPATHs for Portability ---")
    run(["install_name_tool", "-add_rpath", "@executable_path/../Frameworks", str(binary_path)], check=False)

    # Rewriting dylibs
    all_dylibs = list(frameworks_dir.glob("*.dylib"))
    for dylib in all_dylibs:
        libname = dylib.name
        run(["install_name_tool", "-id", f"@rpath/{libname}", str(dylib)], check=False)
        for dep in get_dependencies(dylib):
            depname = os.path.basename(dep)
            run(["install_name_tool", "-change", dep, f"@rpath/{depname}", str(dylib)], check=False)

    # Rewriting main binary
    for dep in get_dependencies(binary_path):
        depname = os.path.basename(dep)
        run(["install_name_tool", "-change", dep, f"@rpath/{depname}", str(binary_path)], check=False)

    # Rewriting any plugin dylibs
    for plugin in plugins_dir.rglob("*.dylib"):
        os.chmod(plugin, 0o755)
        for dep in get_dependencies(plugin):
            depname = os.path.basename(dep)
            run(["install_name_tool", "-change", dep, f"@rpath/{depname}", str(plugin)], check=False)

    # 5. Ad-Hoc Code Signing
    print("\n--- [5/6] Performing Deep Ad-Hoc Code Signing ---")
    run(["codesign", "--force", "--deep", "--sign", "-", str(app_bundle)])

    # 6. Create Distribution Archive
    print("\n--- [6/6] Creating Standalone Distributable Portable Archive ---")
    zip_path = build_dir / "WildfireVideoEditor-macOS-Portable.zip"
    if zip_path.exists():
        zip_path.unlink()

    run(["ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", str(app_bundle), str(zip_path)])

    print("\n" + "="*78)
    print(" SUCCESS: Standalone Portable macOS Application Ready!")
    print(f" Standalone App:     {app_bundle}")
    print(f" Portable Archive:   {zip_path}")
    print("="*78 + "\n")

if __name__ == "__main__":
    main()
