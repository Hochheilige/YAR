"""Fetch a pinned D3D12 Agility SDK into external/agility_sdk.

The Agility SDK ships the D3D12 runtime (D3D12Core.dll) and debug layer next to
the executable, so the feature set does not depend on the installed Windows
build. It is published only as a NuGet package; a .nupkg is a zip, so no NuGet
client is needed.

D3D12SDKVersion exported from the engine must match the runtime that is copied
next to the exe. render_d3d12.cpp takes it from D3D12_SDK_VERSION in these
headers, so bumping AGILITY_SDK_VERSION here keeps both in step.
"""

import io
import os
import sys
import shutil
import zipfile
import urllib.request
import urllib.error

from tqdm import tqdm

import console_colors as color

# Pinned deliberately. Preview packages need Windows developer mode, so stick to
# retail releases.
AGILITY_SDK_VERSION = "1.620.2"

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.dirname(TOOLS_DIR)
INSTALL_DIR = os.path.join(ROOT_DIR, "external", "agility_sdk")
STAMP_PATH = os.path.join(INSTALL_DIR, ".version")

DOWNLOAD_URL = (
    "https://api.nuget.org/v3-flatcontainer/microsoft.direct3d.d3d12/"
    f"{AGILITY_SDK_VERSION}/microsoft.direct3d.d3d12.{AGILITY_SDK_VERSION}.nupkg"
)

# Package path prefix -> destination under INSTALL_DIR.
EXTRACT_MAP = {
    "build/native/include/": "include",
    "build/native/bin/x64/": "bin",
}

# Only the runtime and the debug layer are copied next to the exe.
REQUIRED_FILES = [
    os.path.join("include", "d3d12.h"),
    os.path.join("bin", "D3D12Core.dll"),
    os.path.join("bin", "d3d12SDKLayers.dll"),
]


def installed_version():
    """Return the version currently unpacked, or None if it is absent/broken."""
    if not os.path.isfile(STAMP_PATH):
        return None

    for relative in REQUIRED_FILES:
        if not os.path.isfile(os.path.join(INSTALL_DIR, relative)):
            color.warn("external/agility_sdk is incomplete, re-downloading")
            return None

    with open(STAMP_PATH, "r", encoding="utf-8") as stamp:
        return stamp.read().strip()


def download(url):
    """Download to memory with a progress bar, returning the raw bytes."""
    color.detail(url)

    try:
        response = urllib.request.urlopen(url)
    except urllib.error.HTTPError as exception:
        color.error(f"download failed: HTTP {exception.code} for {url}")
        return None
    except urllib.error.URLError as exception:
        color.error(f"download failed: {exception.reason}")
        return None

    total = int(response.headers.get("Content-Length") or 0)
    chunks = []

    with response, tqdm(total=total or None, desc=f"downloading agility sdk {AGILITY_SDK_VERSION}",
                        unit="B", unit_scale=True, unit_divisor=1024, ncols=100,
                        ascii=True, file=sys.stdout, colour=color.BAR_COLOR) as bar:
        while True:
            chunk = response.read(256 * 1024)
            if not chunk:
                break
            chunks.append(chunk)
            bar.update(len(chunk))

    return b"".join(chunks)


def destination_for(member):
    """Map a package entry to its path under INSTALL_DIR, or None to skip it."""
    if member.endswith("/"):
        return None

    for prefix, target in EXTRACT_MAP.items():
        if member.startswith(prefix):
            relative = member[len(prefix):]
            return os.path.join(INSTALL_DIR, target, *relative.split("/"))

    return None


def extract(payload):
    """Unpack headers and x64 binaries from the package into INSTALL_DIR."""
    try:
        archive = zipfile.ZipFile(io.BytesIO(payload))
    except zipfile.BadZipFile:
        color.error("downloaded file is not a valid nupkg/zip archive")
        return False

    root = os.path.realpath(INSTALL_DIR) + os.sep

    with archive:
        members = [(m, destination_for(m)) for m in archive.namelist()]
        members = [(m, d) for m, d in members if d is not None]

        with tqdm(total=len(members), desc="extracting", unit="file", ncols=100,
                  ascii=True, file=sys.stdout, colour=color.BAR_COLOR) as bar:
            for member, destination in members:
                if not os.path.realpath(destination).startswith(root):
                    color.error(f"refusing to extract outside external/agility_sdk: {member}")
                    return False
                os.makedirs(os.path.dirname(destination), exist_ok=True)
                with archive.open(member) as source, open(destination, "wb") as target:
                    shutil.copyfileobj(source, target)
                bar.update(1)

    return True


def main():
    current = installed_version()
    if current == AGILITY_SDK_VERSION:
        color.detail(f"agility sdk {AGILITY_SDK_VERSION} already present, skipping download")
        return 0

    if current is not None:
        color.detail(f"replacing agility sdk {current} with {AGILITY_SDK_VERSION}")

    color.step(f"fetching d3d12 agility sdk {AGILITY_SDK_VERSION}")

    payload = download(DOWNLOAD_URL)
    if payload is None:
        return 1

    # Start clean so headers removed in a newer version do not linger.
    shutil.rmtree(INSTALL_DIR, ignore_errors=True)
    os.makedirs(INSTALL_DIR, exist_ok=True)
    if not extract(payload):
        return 1

    missing = [f for f in REQUIRED_FILES
               if not os.path.isfile(os.path.join(INSTALL_DIR, f))]
    if missing:
        color.error(f"package did not contain: {', '.join(missing)}")
        return 1

    # Written last so an interrupted extract does not look like a good install.
    with open(STAMP_PATH, "w", encoding="utf-8") as stamp:
        stamp.write(AGILITY_SDK_VERSION + "\n")

    color.success(f"agility sdk {AGILITY_SDK_VERSION} installed to external/agility_sdk")
    return 0


if __name__ == "__main__":
    sys.exit(main())
