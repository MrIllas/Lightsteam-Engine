"""Stage pinned native dependencies inside .mac-build. No system installations."""
from pathlib import Path
import hashlib
import mmap
import os
import platform
import shutil
import struct
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT / ".mac-build"
PREFIX = CACHE / "prefix"
ARCH = {"x86_64": "x64", "arm64": "arm64"}[platform.machine()]
JOBS = os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "2")


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def download(name, url, checksum):
    file = CACHE / "downloads" / name
    file.parent.mkdir(parents=True, exist_ok=True)
    if not file.exists():
        print(f"Downloading {name}", flush=True)
        temp = file.with_suffix(file.suffix + ".part")
        run("curl", "--fail", "--location", "--retry", "3", "--output", temp, url)
        temp.replace(file)
    digest = hashlib.sha512() if len(checksum) == 128 else hashlib.sha256()
    with file.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != checksum:
        raise ValueError(f"{file} did not match the pinned checksum. Remove it and retry.")
    return file


def tools():
    if not (CACHE / "tools/cmake/data/bin/cmake").exists() or not (CACHE / "tools/bin/ninja").exists():
        run(sys.executable, "-m", "pip", "install", "--target", CACHE / "tools", "--upgrade",
            "--only-binary=:all:", "cmake==3.31.10", "ninja==1.13.2")
    if not (CACHE / "dotnet/sdk/10.0.405").exists():
        sha = {
            "x64": "7bfabbb3225bf94932bbc22e2bd736b4198c4411845de25e0f20c890acc018d3748932e243110a378d328e4fef46869e484d74078b180fbf596f5ded22db77e5",
            "arm64": "4930fde3d05c805ea811953d18fdad639dc5b06d865a24a5cbfa19552ec136b5cd30795d73c9cac5df4ec7e3f8c9236df154d2edb3ee3adbee0156f674cf4543",
        }
        name = f"dotnet-sdk-10.0.405-osx-{ARCH}.tar.gz"
        archive = download(name, "https://builds.dotnet.microsoft.com/dotnet/Sdk/10.0.405/" + name, sha[ARCH])
        (CACHE / "dotnet").mkdir(exist_ok=True)
        run("tar", "-xf", archive, "-C", CACHE / "dotnet")


def framework(name, url, checksum):
    destination = PREFIX / "Frameworks" / (name + ".framework")
    if (destination / name).exists():
        return
    archive = download("sdl.dmg" if name == "SDL3" else "ttf.dmg", url, checksum)
    mount = CACHE / "mount"
    run("hdiutil", "attach", "-readonly", "-nobrowse", "-mountpoint", mount, archive)
    try:
        source, = mount.glob(f"*.xcframework/macos*/{name}.framework")
        run("ditto", source, destination)
    finally:
        run("hdiutil", "detach", mount)


def vulkan():
    # The pinned Qt installer contains a solid 7z SDK payload. Extract the
    # redistributable runtime files only, without modifying /usr/local.
    files = {
        "macOS/lib/libdxcompiler.dylib": "lib/libdxcompiler.dylib",
        "macOS/include/dxc/WinAdapter.h": "include/WinAdapter.h",
        "Applications/vkcube.app/Contents/Frameworks/libMoltenVK.dylib": "lib/libMoltenVK.dylib",
    }
    if all((PREFIX / name).exists() for name in files.values()):
        return
    archive = download("sdk.zip", "https://sdk.lunarg.com/sdk/download/1.4.370.0/mac/vulkansdk-macos-1.4.370.0.zip",
                       "9129b49478ec1712354b67b48bc862875cde6616eb8477a994c41b3d8aac8348")
    with zipfile.ZipFile(archive) as sdk:
        path = sdk.extract("vulkansdk-macOS-1.4.370.0.app/Contents/Resources/installer.dat", CACHE)
    with open(path, "rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        offset = 0
        while True:
            start = data.find(bytes.fromhex("377abcaf271c"), offset)
            if start < 0:
                raise ValueError("Missing Vulkan SDK payload")
            pos, size = struct.unpack_from("<QQ", data, start + 12)
            offset = start + 32 + pos + size
            if offset - start > 100_000_000 and offset <= len(data):
                payload = CACHE / "downloads" / f"{start}.7z"
                payload.write_bytes(data[start:offset])
                break
    (CACHE / "sdk").mkdir(exist_ok=True)
    run("tar", "-xf", payload, "-C", CACHE / "sdk", *files.keys())
    for source, target in files.items():
        shutil.copy2(CACHE / "sdk" / source, PREFIX / target)


def mathgeolib():
    # The vendored Windows fork forces WIN32 even when targeting other systems.
    # Compile a private copy so relative includes also see the macOS definitions.
    source = ROOT / "Source/External/MathGeoLib/include"
    for path in source.rglob("*"):
        if not path.is_file():
            continue
        relative = path.relative_to(source)
        target = CACHE / "compat/MathGeoLib/include" / relative
        data = path.read_bytes()
        if relative.as_posix() in ("MathBuildConfig.h", "Time/Clock.h"):
            data = data.replace(b"#define WIN32", b"// Use the POSIX implementation.")
        data = data.replace(b"sprintf_s(", b"snprintf(")
        if not target.exists() or target.read_bytes() != data:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)


def library(name, lib, url, checksum, *options):
    if (PREFIX / "lib" / lib).exists():
        return
    source = CACHE / name
    source.mkdir(exist_ok=True)
    archive = download(name + ".tar.gz", url, checksum)
    run("tar", "-xf", archive, "-C", source, "--strip-components=1", "--exclude", "*/test/*", "--exclude", "*/port/*")
    if name == "devil":
        source /= "DevIL"
        # This release hardcodes SHARED for the utility library.
        project = source / "src-ILU/CMakeLists.txt"
        project.write_text(project.read_text().replace("add_library(ILU SHARED", "add_library(ILU STATIC"))
    build = CACHE / (name + "-build")
    run("cmake", "-G", "Ninja", "-S", source, "-B", build,
        "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_INSTALL_PREFIX={PREFIX}", f"-DCMAKE_PREFIX_PATH={PREFIX}",
        "-DBUILD_SHARED_LIBS=OFF", *options)
    run("cmake", "--build", build, "--parallel", JOBS, "--target", "install")


if __name__ == "__main__":
    for directory in ["lib", "include", "Frameworks"]:
        (PREFIX / directory).mkdir(exist_ok=True, parents=True)
    tools()
    mathgeolib()
    framework("SDL3", "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.dmg",
              "9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231")
    framework("SDL3_ttf", "https://github.com/libsdl-org/SDL_ttf/releases/download/release-3.2.2/SDL3_ttf-3.2.2.dmg",
              "2c7035eba9e63df137dbe95d2672f4c52e68d76bf6dd7c47a325f29bb6ba3cf7")
    vulkan()
    library("phys", "libphysfs.a", "https://codeload.github.com/icculus/physfs/tar.gz/refs/tags/release-3.2.0",
            "1991500eaeb8d5325e3a8361847ff3bf8e03ec89252b7915e1f25b3f8ab5d560",
            "-DPHYSFS_BUILD_SHARED=OFF", "-DPHYSFS_BUILD_TEST=OFF", "-DPHYSFS_BUILD_DOCS=OFF")
    library("png", "libpng.a", "https://codeload.github.com/pnggroup/libpng/tar.gz/refs/tags/v1.6.59",
            "2540302a1844ad2b2b501977abecfa850f265f97b78f065a712ab4074a89f5b5",
            "-DPNG_SHARED=OFF", "-DPNG_FRAMEWORK=OFF", "-DPNG_TESTS=OFF", "-DPNG_TOOLS=OFF")
    library("devil", "libILU.a", "https://codeload.github.com/DentonW/DevIL/tar.gz/refs/tags/v1.8.0",
            "52129f247b26fcb5554643c9e6bbee75c4b9717735fdbf3c6ebff08cee38ad37",
            f"-DPNG_PNG_INCLUDE_DIR={PREFIX}/include", f"-DPNG_LIBRARY_RELEASE={PREFIX}/lib/libpng.a",
            "-DIL_NO_TIF=ON", "-DIL_NO_JPG=ON", "-DIL_NO_JP2=ON", "-DIL_NO_EXR=ON",
            "-DIL_NO_MNG=ON", "-DIL_NO_LCMS=ON", "-DIL_NO_PNG=OFF")
    library("assimp", "libassimp.a", "https://codeload.github.com/assimp/assimp/tar.gz/refs/tags/v6.0.6",
            "5f7ed412b76575621df0525a762b31da5874afff352b3a890c6308db4ac7204c",
            "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG", "-DASSIMP_NO_EXPORT=ON",
            "-DASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT=OFF", "-DASSIMP_BUILD_FBX_IMPORTER=ON",
            "-DASSIMP_BUILD_COLLADA_IMPORTER=ON", "-DASSIMP_BUILD_OBJ_IMPORTER=ON",
            "-DASSIMP_BUILD_TESTS=OFF", "-DASSIMP_BUILD_ASSIMP_TOOLS=OFF", "-DASSIMP_WARNINGS_AS_ERRORS=OFF")
