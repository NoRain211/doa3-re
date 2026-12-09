# SPDX-License-Identifier: GPL-3.0-or-later
"""Find ffmpeg for tools/import_soundtrack.py (DOA4's XMA audio), downloading it on Windows when missing."""
# Adapted from DOA2U tools/build_prerequisites.py (ffmpeg parts only) at 0.7.5.
from pathlib import Path
import os
import shutil
import ssl
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zipfile

from extract_iso import sha256

# ffmpeg decodes DOA4's XMA audio for tools/import_soundtrack.py.
# Gyan Doshi's essentials build (GPL, as this project; static, with the xma1 decoder), mirrored on GitHub.
FFMPEG_URL = ("https://github.com/GyanD/codexffmpeg/releases/download/9.0.2/"
              "ffmpeg-9.0.2-essentials_build.zip")
FFMPEG_SHA256 = "60f467265b1e312373dbcd92200c2618a74850f98d3d078e94296bb3fa2047ba"
FFMPEG = Path("tools/ffmpeg")


def fetch_verified(url, expected_sha256, archive, name, manual=""):
    try:
        import truststore  # the Windows release bundles it; elsewhere Python's own CA store is used
        truststore.inject_into_ssl()
    except ImportError:
        pass
    try:
        with urllib.request.urlopen(url, timeout=60) as response, archive.open("xb") as file:
            shutil.copyfileobj(response, file)
    except (OSError, urllib.error.URLError) as error:
        message = f"Could not download {name}: {error}. Retry when online."
        if isinstance(getattr(error, "reason", error), ssl.SSLCertVerificationError):
            # Antivirus HTTPS scanning, a VPN or a proxy usually re-signs the connection with a root Python lacks.
            message += (f" If antivirus HTTPS scanning, a VPN or a proxy is on, pause it and rerun, or download "
                        f"{url} in your browser. {manual}").rstrip()
        raise ValueError(message) from error
    if sha256(archive) != expected_sha256:
        raise ValueError(f"The {name} download failed its SHA-256 check. Rerun the build.")


def find_ffmpeg(root):
    """The ffmpeg the build fetched (tools/ffmpeg), else the one on PATH, else None."""
    bundled = Path(root) / FFMPEG / "ffmpeg.exe"
    if bundled.is_file():
        return str(bundled)
    # Only absolute PATH entries: a relative one resolves against the working directory, and on
    # Windows shutil.which prepends that directory itself, so a planted ffmpeg.exe there would be
    # found and run. Nothing this starts may come from where the tool happened to be run.
    path = [entry for entry in os.environ.get("PATH", "").split(os.pathsep) if os.path.isabs(entry)]
    found = shutil.which("ffmpeg", path=os.pathsep.join(path))
    if found is None:
        return None
    if os.path.normcase(os.path.dirname(os.path.abspath(found))) == os.path.normcase(os.path.abspath(os.curdir)):
        return None  # shutil.which found it there, not on PATH
    return found


def ffmpeg(root):
    """On Windows, fetch the pinned ffmpeg into tools/ffmpeg once (ffmpeg.exe and its licence); return find_ffmpeg."""
    target = Path(root) / FFMPEG
    if sys.platform == "win32" and not (target / "ffmpeg.exe").is_file():
        if target.exists():
            raise ValueError(f"{target} exists but has no ffmpeg.exe. Delete it and rerun.")
        (Path(root) / "private").mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="ffmpeg-", dir=Path(root) / "private") as folder:
            archive = Path(folder) / "ffmpeg.zip"
            print("Downloading ffmpeg for DOA4's audio (115 MB)...", flush=True)
            fetch_verified(FFMPEG_URL, FFMPEG_SHA256, archive, "ffmpeg")
            staging = Path(folder) / "ffmpeg"
            staging.mkdir()
            with zipfile.ZipFile(archive) as contents:
                for name in contents.namelist():
                    if name.endswith(("/bin/ffmpeg.exe", "/LICENSE", "/README.txt")):
                        (staging / name.rsplit("/", 1)[1]).write_bytes(contents.read(name))
            if not (staging / "ffmpeg.exe").is_file():
                raise ValueError(f"{FFMPEG_URL} holds no bin/ffmpeg.exe")
            target.parent.mkdir(parents=True, exist_ok=True)
            for attempt in range(30):
                try:
                    staging.replace(target)
                    break
                except PermissionError:
                    if attempt == 29:
                        raise
                    time.sleep(1)
    found = find_ffmpeg(root)
    if found is None:
        # Never the bare name "ffmpeg": a subprocess would resolve it against the working
        # directory on Windows and run whatever file sits there.
        raise FileNotFoundError("ffmpeg was not found: none is bundled in tools/ffmpeg and none is on PATH.")
    return found
