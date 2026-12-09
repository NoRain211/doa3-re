# SPDX-License-Identifier: GPL-3.0-or-later
"""The Android build behind build_game.py --android.

It compiles the lifted program into the runner for each ABI, packages the
runners into one debug-signed APK, and can install that APK and the play folder
on a device over adb. The APK holds code generated from the player's disc, so
like the desktop runner it is built on the player's computer and never shared.

The Android SDK packages come from Google's repository and are checked against
the SHA-1 its index lists, as sdkmanager checks them; downloading them accepts
the Android SDK License Agreement (https://developer.android.com/studio/terms).
shaderc, which the presenter loads to compile shaders while the game runs, is
built from source archives pinned by SHA-256.
"""
import hashlib
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
import zipfile

from build_game import build_jobs, rename_retrying
from extract_iso import run_logged

ROOT = Path(__file__).resolve().parents[1]
HOME = ROOT / "private" / "android"
PACKAGE = "io.github.norain211.doa3re"
MIN_SDK = 28  # Android 9
TARGET_SDK = 36
ABIS = ("arm64-v8a", "x86_64")  # phones, and x86-64 emulators such as BlueStacks
HOST = {"win32": "windows", "darwin": "macosx"}.get(sys.platform, "linux")
GOOGLE = "https://dl.google.com/android/repository/"
# Folder under private/android: the archive and its SHA-1 for each host, or for every host (None).
SDK_PACKAGES = {
    "ndk": {
        "windows": ("android-ndk-r30-windows.zip", "9bf167a1985fa7d4a036186b78f702eab9179408"),
        "linux": ("android-ndk-r30-linux.zip", "5107f898313790e449e87eee2183d9a20602dee9"),
        "macosx": ("android-ndk-r30-darwin.zip", "c060be96767eefbb8e0a27796d6f43115fc1a0c4"),
    },
    "build-tools": {
        "windows": ("build-tools_r36.1_windows.zip", "95f048ae758dad90617975fe3f787f038b03338c"),
        "linux": ("build-tools_r36.1_linux.zip", "936a0d6bd5ae3e2118a7567dddbc95ff67ed46e9"),
        "macosx": ("build-tools_r36.1_macosx.zip", "d365b05ca1810ca92b428b92717865ad4188b5e1"),
    },
    "platform-tools": {
        "windows": ("platform-tools_r37.0.3-win.zip", "7fea85bc18d0480bc81d3603952d666f49496e5a"),
        "linux": ("platform-tools_r37.0.3-linux.zip", "e1579b288a7ae4e9bc28dedec6a154d78b3c04ed"),
        "macosx": ("platform-tools_r37.0.3-darwin.zip", "d48920e2650321710b4d15d3acd9e277d59cd55b"),
    },
    # CMake with Ninja, which the NDK's CMake toolchain uses.
    "cmake": {
        "windows": ("cmake-4.1.2-windows.zip", "06bc3fe29aa49297dcc11a2ffe3a999445df05ae"),
        "linux": ("cmake-4.1.2-linux.zip", "c8c4f1c19b75c56f28b9dcf1af928d25cf1a1471"),
        "macosx": ("cmake-4.1.2-darwin.zip", "a0578a0543942c7eb35822c88a516b87e5b9867a"),
    },
    "platform": {None: ("platform-36_r02.zip", "2c1a80dd4d9f7d0e6dd336ec603d9b5c55a6f576")},
}
# shaderc v2026.4 and the dependency commits its DEPS file names; tests and
# examples are skipped, so it needs no others. Folder in the tree, repository, commit, SHA-256.
SHADERC = [
    ("", "google/shaderc", "b64fd42c4a2a9d501c47aca5d3571f7673a5e9cc",
     "b0f73c2f50df5f24e78fae6d04f1e95131c65ea3ea13fd8998a317a5d632a51f"),
    ("third_party/glslang", "KhronosGroup/glslang", "e1b562a8bed273a02f30b59b66a5d499793cede5",
     "907174a24713c6202c146f164bf81783f1fbc79c8cb821a30f18f159eb980312"),
    ("third_party/spirv-tools", "KhronosGroup/SPIRV-Tools", "ef96ed763b43b59b33b31b362f09a02b729fa1c9",
     "82c62146083fd558735a3171cf97cfc47903ca7d368482e87f94bd44883c0f00"),
    ("third_party/spirv-headers", "KhronosGroup/SPIRV-Headers", "04fd3caa1e8267e4d95c806cad901181728e1006",
     "392f4801409aad9c4f1b77745f179952fd6264e4c8bd0fc1bc45dfa6807bf6d0"),
]


def manifest(version_name):
    """AndroidManifest.xml. SDL's own SDLActivity is the activity; it loads
    libSDL3.so and libmain.so and runs the runner's SDL_main."""
    return f"""<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="{PACKAGE}" android:versionCode="1" android:versionName="{version_name}">
    <uses-feature android:name="android.hardware.vulkan.version" android:version="0x400003" android:required="true" />
    <uses-feature android:name="android.hardware.touchscreen" android:required="false" />
    <uses-feature android:name="android.hardware.gamepad" android:required="false" />
    <uses-feature android:name="android.hardware.usb.host" android:required="false" />
    <uses-permission android:name="android.permission.VIBRATE" />
    <!-- Netplay: the matchmaker, punch-through, relay and UPnP are all UDP. -->
    <uses-permission android:name="android.permission.INTERNET" />
    <application android:label="DOA3" android:hasCode="true" android:extractNativeLibs="true"
        android:theme="@android:style/Theme.NoTitleBar.Fullscreen" android:hardwareAccelerated="true">
        <activity android:name="org.libsdl.app.SDLActivity" android:exported="true"
            android:launchMode="singleInstance" android:alwaysRetainTaskState="true"
            android:screenOrientation="sensorLandscape" android:preferMinimalPostProcessing="true"
            android:configChanges="layoutDirection|locale|fontScale|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
"""


def executable(folder, name, windows_suffix=".exe"):
    return folder / (name + windows_suffix if HOST == "windows" else name)


def download(url, path, expected, algorithm):
    urllib.request.urlretrieve(url, path)
    digest = hashlib.new(algorithm)
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != expected:
        raise ValueError(f"The downloaded {url.rsplit('/', 1)[1]} does not match its pinned {algorithm.upper()}")


def unzip(archive, folder):
    """Unpack a ZIP, keeping the Unix modes and symbolic links that the NDK's
    Linux and macOS archives hold and zipfile.extractall drops."""
    with zipfile.ZipFile(archive) as contents:
        for entry in contents.infolist():
            mode = entry.external_attr >> 16
            if stat.S_ISLNK(mode):
                link = folder / entry.filename
                link.parent.mkdir(parents=True, exist_ok=True)
                os.symlink(contents.read(entry).decode("utf-8"), link)
                continue
            path = Path(contents.extract(entry, folder))
            if stat.S_IMODE(mode) and not entry.is_dir():
                os.chmod(path, stat.S_IMODE(mode))


def sdk_package(name):
    """The package's folder, downloaded into private/android on first use."""
    archive, sha1 = SDK_PACKAGES[name].get(HOST) or SDK_PACKAGES[name][None]
    home = HOME / name
    marker = home / ".archive"
    if marker.is_file() and marker.read_text(encoding="utf-8") == archive:
        return home
    print(f"Downloading Android {name} ({archive}, first build only).", flush=True)
    # Unpacked beside its final name and renamed last, so a broken download never looks complete.
    staging = HOME / (name + ".tmp")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    download(GOOGLE + archive, staging / archive, sha1, "sha1")
    unzip(staging / archive, staging / "unpacked")
    (staging / archive).unlink()
    entries = list((staging / "unpacked").iterdir())
    top = entries[0] if len(entries) == 1 and entries[0].is_dir() else staging / "unpacked"
    (top / ".archive").write_text(archive, encoding="utf-8")
    shutil.rmtree(home, ignore_errors=True)
    rename_retrying(top, home)
    shutil.rmtree(staging)
    return home


def java_home():
    """The JDK that runs javac, d8, apksigner and keytool: JAVA_HOME, else javac on PATH."""
    named = os.environ.get("JAVA_HOME")
    javac = executable(Path(named) / "bin", "javac") if named else shutil.which("javac")
    if javac is None or not Path(javac).is_file():
        raise ValueError("The Android build needs a JDK 17 or newer: install one, or set JAVA_HOME")
    found = subprocess.run([str(javac), "-version"], capture_output=True, text=True)
    major = re.search(r"(\d+)", found.stdout + found.stderr)
    if major is None or int(major.group(1)) < 17:
        raise ValueError(f"{javac} is not JDK 17 or newer; install one, or set JAVA_HOME")
    return Path(javac).resolve().parents[1]


def prepare():
    """Checks the JDK and fetches the Android tools before the slow lift."""
    java = java_home()
    for name in SDK_PACKAGES:
        sdk_package(name)
    return java


def shaderc_source():
    """The pinned shaderc tree with its dependencies in third_party, unpacked once."""
    source = HOME / f"shaderc-{SHADERC[0][2][:12]}-src"
    if (source / "CMakeLists.txt").is_file():
        return source
    print("Downloading shaderc's source (first build only).", flush=True)
    staging = source.with_name(source.name + ".tmp")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    tree = staging / "tree"
    for folder, repository, commit, expected in SHADERC:
        archive = staging / f"{commit}.tar.gz"
        download(f"https://github.com/{repository}/archive/{commit}.tar.gz", archive, expected, "sha256")
        with tarfile.open(archive) as contents:
            contents.extractall(staging / commit, filter="data")
        (top,) = (staging / commit).iterdir()  # GitHub archives hold one <repository>-<commit> folder
        target = tree / folder
        target.parent.mkdir(parents=True, exist_ok=True)
        rename_retrying(top, target)
    shutil.rmtree(source, ignore_errors=True)
    rename_retrying(tree, source)
    shutil.rmtree(staging)
    return source


def cmake_android(abi):
    """The CMake arguments that cross-compile for one Android ABI with the NDK."""
    tools = HOME / "cmake" / "bin"
    return [executable(tools, "cmake"), "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={executable(tools, 'ninja')}",
            f"-DCMAKE_TOOLCHAIN_FILE={HOME / 'ndk' / 'build' / 'cmake' / 'android.toolchain.cmake'}",
            f"-DANDROID_ABI={abi}", f"-DANDROID_PLATFORM=android-{MIN_SDK}", "-DCMAKE_BUILD_TYPE=Release"]


def build_shaderc(abi, work):
    """libshaderc_shared.so for the ABI, built once per shaderc version."""
    folder = HOME / f"shaderc-{SHADERC[0][2][:12]}-{abi}"
    library = folder / "libshaderc" / "libshaderc_shared.so"
    if library.is_file():
        return library
    cmake = cmake_android(abi)
    run_logged([*cmake, "-S", shaderc_source(), "-B", folder, "-DANDROID_STL=c++_static",
                f"-DPython3_EXECUTABLE={sys.executable}",
                "-DSHADERC_SKIP_TESTS=ON", "-DSHADERC_SKIP_EXAMPLES=ON", "-DSHADERC_SKIP_COPYRIGHT_CHECK=ON",
                "-DSPIRV_SKIP_EXECUTABLES=ON", "-DSPIRV_SKIP_TESTS=ON",
                "-DENABLE_GLSLANG_BINARIES=OFF", "-DGLSLANG_TESTS=OFF"], work / f"shaderc-{abi}-configure.log")
    run_logged([cmake[0], "--build", folder, "--parallel", str(build_jobs()), "--target", "shaderc_shared"],
               work / f"shaderc-{abi}-build.log")
    return library


def build_runner(abi, generated, program, ebp, version, work):
    """The runner as libmain.so for the ABI; returns its build folder."""
    folder = ROOT / "build" / f"recomp-android{version['suffix']}-{abi}"
    cmake = cmake_android(abi)
    run_logged([*cmake, "-S", ROOT / "recomp-runtime", "-B", folder, "-DRECOMP_FETCH_SDL3=ON",
                f"-DRECOMP_PROGRAM_DIR={generated.as_posix()}",
                f"-DRECOMP_PROGRAM_MANIFEST_SHA256={program}",
                f"-DRECOMP_PROGRAM_EBP_EXPECTED={ebp}",
                f"-DRECOMP_DOA3_JP={'ON' if version['jp'] else 'OFF'}",
                f"-DRECOMP_DOA3_EUR={'ON' if version['eur'] else 'OFF'}"], work / f"android-{abi}-configure.log")
    run_logged([cmake[0], "--build", folder, "--parallel", str(build_jobs()), "--target", "recomp_program_runner"],
               work / f"android-{abi}-build.log")
    return folder


def package(libraries, sdl_java, apk, java):
    """Compiles SDL's Java activity, then packs, aligns and signs the APK.
    libraries maps each ABI to its .so files."""
    tools = HOME / "build-tools"
    android_jar = HOME / "platform" / "android.jar"
    jdk = java / "bin"
    env = dict(os.environ, JAVA_HOME=str(java))
    version_file = ROOT / "VERSION"
    version_name = version_file.read_text(encoding="utf-8").strip() if version_file.is_file() else "dev"

    def run(*args):
        subprocess.run([str(arg) for arg in args], check=True, env=env)

    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        run(executable(jdk, "javac"), "--release", "11", "-nowarn", "-classpath", android_jar,
            "-d", temp / "classes", *sorted(sdl_java.glob("*.java")))
        run(executable(tools, "d8", ".bat"), "--release", "--min-api", MIN_SDK, "--lib", android_jar,
            "--output", temp, *sorted((temp / "classes").rglob("*.class")))
        (temp / "AndroidManifest.xml").write_text(manifest(version_name), encoding="utf-8")
        unsigned = temp / "unsigned.apk"
        run(executable(tools, "aapt2"), "link", "-o", unsigned, "--manifest", temp / "AndroidManifest.xml",
            "-I", android_jar, "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK)
        with zipfile.ZipFile(unsigned, "a", zipfile.ZIP_DEFLATED) as contents:
            contents.write(temp / "classes.dex", "classes.dex")
            for abi, paths in libraries.items():
                for path in paths:
                    contents.write(path, f"lib/{abi}/{path.name}")
        aligned = temp / "aligned.apk"
        run(executable(tools, "zipalign"), "-p", "-f", "4", unsigned, aligned)
        # One key per player, so a rebuilt APK installs over the last one.
        keystore = HOME / "debug.keystore"
        if not keystore.is_file():
            run(executable(jdk, "keytool"), "-genkeypair", "-keystore", keystore, "-storepass", "android",
                "-alias", "androiddebugkey", "-keypass", "android", "-keyalg", "RSA", "-validity", "10000",
                "-dname", "CN=Android Debug,O=Android,C=US")
        apk.unlink(missing_ok=True)
        # No v4 signature: it is a second file, needed only for adb's incremental install.
        run(executable(tools, "apksigner", ".bat"), "sign", "--ks", keystore, "--ks-pass", "pass:android",
            "--v4-signing-enabled", "false", "--out", apk, aligned)


def build(work, generated, program, ebp, version):
    """Builds the APK for every ABI from the lifted program; returns its path."""
    java = prepare()
    strip = executable(HOME / "ndk" / "toolchains" / "llvm" / "prebuilt" / f"{HOST.replace('macosx', 'darwin')}-x86_64"
                       / "bin", "llvm-strip")
    staging = work / "apk-libs"
    libraries = {}
    for abi in ABIS:
        print(f"Building the Android runner for {abi}.", flush=True)
        shaderc = build_shaderc(abi, work)
        folder = build_runner(abi, generated, program, ebp, version, work)
        (staging / abi).mkdir(parents=True)
        libraries[abi] = []
        for built in (folder / "libmain.so", folder / "_deps" / "sdl3-build" / "libSDL3.so", shaderc):
            stripped = staging / abi / built.name
            subprocess.run([str(strip), "--strip-unneeded", "-o", str(stripped), str(built)], check=True)
            libraries[abi].append(stripped)
    apk = ROOT / "private" / f"DOA3{version['suffix']}.apk"
    sdl_java = folder / "_deps" / "sdl3-src" / "android-project" / "app" / "src" / "main" / "java" / "org" / "libsdl" / "app"
    package(libraries, sdl_java, apk, java)
    shutil.rmtree(staging)
    return apk


def install(apk, play):
    """Installs the APK on the adb device (ANDROID_SERIAL picks one of several)
    and copies the play folder, without its cache and saves, beside it."""
    adb = executable(HOME / "platform-tools", "adb")

    def run(*args):
        subprocess.run([str(adb), *map(str, args)], check=True)

    files = f"/sdcard/Android/data/{PACKAGE}/files"
    installed = subprocess.run([str(adb), "install", "-r", str(apk)], capture_output=True, text=True)
    print(installed.stdout + installed.stderr, end="", flush=True)
    if "INSTALL_FAILED_UPDATE_INCOMPATIBLE" in installed.stdout + installed.stderr:
        # Uninstalling deletes the app's files folder, saves included, so that stays the player's choice.
        raise ValueError("The device has DOA3 from another computer's key. Uninstall it there first; "
                         "that deletes its files folder and saves")
    if installed.returncode:
        raise ValueError(f"adb could not install {apk}")
    # The app makes its own files folder, so it owns it; with no disc there yet it stops at once.
    run("shell", "am", "start", "-n", f"{PACKAGE}/org.libsdl.app.SDLActivity")
    for _ in range(30):
        if subprocess.run([str(adb), "shell", "test", "-d", files]).returncode == 0:
            break
        time.sleep(1)
    else:
        raise ValueError(f"The app did not create {files}; start DOA3 on the device once and try again")
    run("shell", "am", "force-stop", PACKAGE)
    run("shell", "mkdir", "-p", f"{files}/play-disc")
    for entry in sorted(play.iterdir()):
        if entry.name.casefold() != ".recomp-storage":
            print(f"Copying {entry.name} to the device.", flush=True)
            run("push", entry, f"{files}/play-disc/")
