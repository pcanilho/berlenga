#!/usr/bin/env python3
"""Release notes for the release workflow.

  release_notes.py <changes.md> <dist dir> <version> <commit> <owner/repo> [<highlights.md>]

<changes.md> is the changelog's Unreleased entries (changelog.py notes). The dist dir
holds the zips and each build's hashes-*.md (its executables' SHA-256). Prints the notes:
the highlights if that file exists, the changes, then one table row per build with its
download and the zip's SHA-256. GitHub refuses notes over 125,000 characters: a list of
changes that does not fit is replaced by its counts and a link to the attached file
berlenga-changes-<version>.md.
"""

import glob
import hashlib
import os
import subprocess
import sys
import tempfile
import zipfile

def template_platforms(path):
    """Which platforms a .tpz holds, from its file names."""
    names = {os.path.basename(n) for n in zipfile.ZipFile(path).namelist()}
    found = []
    if any(n.startswith("windows_") for n in names):
        found.append("Windows x86_64")
    linux = [a for a in ("x86_64", "arm64") if any(n.startswith("linux_") and n.endswith("." + a) for n in names)]
    if linux:
        found.append("Linux " + " and ".join(linux))
    web = [w for w in ("web", "web_nothreads", "web_dlink", "web_dlink_nothreads") if f"{w}_release.zip" in names]
    if web:
        extras = []
        if "web_nothreads" in web:
            extras.append("no-threads")
        if "web_dlink" in web or "web_dlink_nothreads" in web:
            extras.append("GDExtension")
        found.append("Web" + (" (with " + " and ".join(extras) + " variants)" if extras else ""))
    if "android_release.apk" in names:
        found.append("Android")
    if "macos.zip" in names:
        found.append("macOS")
    if "ios.zip" in names:
        found.append("iOS")
    return ", ".join(found)


# zip name part -> (build, what it runs)
BUILDS = [
    ("windows-x86_64", "Windows x86_64", "Vulkan, path tracing, DLSS Ray Reconstruction (NVIDIA DLLs not included, see below)"),
    ("macos-universal", "macOS universal", "Apple Silicon and Intel; raster only, PhysX on the CPU"),
    ("linux-x86_64", "Linux x86_64", "Vulkan, path tracing (no DLSS)"),
    ("linux-arm64", "Linux arm64", "Vulkan, path tracing (no DLSS)"),
    # precision=double (Large World Coordinates): the same builds with 64-bit positions
    ("windows-x86_64-double", "Windows x86_64, double precision", "as Windows x86_64, with 64-bit positions for very large worlds"),
    ("linux-x86_64-double", "Linux x86_64, double precision", "as Linux x86_64, with 64-bit positions for very large worlds"),
    ("linux-arm64-double", "Linux arm64, double precision", "as Linux arm64, with 64-bit positions for very large worlds"),
]


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fix_template_versions(dist, version):
    """Name in each .tpz the version its editor asks for.

    The editor looks for templates in the folder of its own version (4.8.dev, 4.8.dev.double). The
    workflow of v0.1.1 wrote 4.8.dev.berlenga-0.1.1, so an editor never found what it had installed.
    A tag runs the workflow of its own commit, this script comes from main.
    """
    for path in sorted(glob.glob(os.path.join(dist, "*.tpz"))):
        with zipfile.ZipFile(path) as z:
            named = z.read("templates/version.txt").decode().strip()
        wanted = named.replace(f".berlenga-{version}", "")
        if wanted == named:
            continue
        with tempfile.TemporaryDirectory() as tmp:
            os.mkdir(os.path.join(tmp, "templates"))
            with open(os.path.join(tmp, "templates", "version.txt"), "w", encoding="utf-8") as f:
                f.write(wanted + "\n")
            subprocess.run(["zip", "-q", os.path.abspath(path), "templates/version.txt"], cwd=tmp, check=True)
        with zipfile.ZipFile(path) as z:
            if z.read("templates/version.txt").decode().strip() != wanted:
                sys.exit(f"{path}: could not set the template version")
        print(f"{os.path.basename(path)}: templates for {wanted}, was {named}", file=sys.stderr)


REPO = VERSION = ""

# GitHub's limit for a release's text is 125,000 characters.
MAX_NOTES = 120000


def summary(changes):
    """The number of entries of each kind, and where to read them."""
    counts = []
    for line in changes.split("\n"):
        if line.startswith("### "):
            counts.append([line[4:].strip().lower(), 0])
        elif line.startswith("- ") and counts:
            counts[-1][1] += 1
    listed = ", ".join(f"{n} {kind}" for kind, n in counts)
    file = f"berlenga-changes-{VERSION}.md"
    url = f"https://github.com/{REPO}/releases/download/v{VERSION}/{file}"
    return f"## All changes\n\n{sum(n for _, n in counts)} entries ({listed}), too many to list here: [{file}]({url})."


def row(name, runs, path):
    file = os.path.basename(path)
    url = f"https://github.com/{REPO}/releases/download/v{VERSION}/{file}"
    return f"| {name} | {runs} | [{file}]({url}) | `{sha256(path)}` |"


def main():
    global REPO, VERSION
    if len(sys.argv) not in (6, 7):
        sys.exit(__doc__)
    changes_path, dist, version, commit, repo = sys.argv[1:6]
    REPO, VERSION = repo, version
    fix_template_versions(dist, version)
    with open(changes_path, encoding="utf-8") as f:
        changes = f.read().strip()
    highlights = ""
    if len(sys.argv) == 7 and os.path.exists(sys.argv[6]):
        with open(sys.argv[6], encoding="utf-8") as f:
            highlights = f.read().strip()

    rows = []
    for key, name, runs in BUILDS:
        # exact names: "linux-x86_64" must not pick up "linux-x86_64-double"
        path = os.path.join(dist, f"berlenga-{key}-{version}.zip")
        if not os.path.exists(path):
            continue
        rows.append(row(name, runs, path))

    exe_hashes = []
    for path in sorted(glob.glob(os.path.join(dist, "hashes-*.md"))):
        with open(path, encoding="utf-8") as f:
            for line in f.read().splitlines():
                if line.startswith("- ") and ": " in line:
                    file, digest = line[2:].rsplit(": ", 1)
                    exe_hashes.append(f"| `{file}` | `{digest.strip()}` |")

    tpz = bool(glob.glob(os.path.join(dist, "berlenga-export-templates*.tpz")))
    api = os.path.exists(os.path.join(dist, f"berlenga-gdextension-api-{version}.zip"))
    double = False
    for tag, label in (("", ""), ("-double", ", double precision")):
        path = os.path.join(dist, f"berlenga-export-templates{tag}-{version}.tpz")
        if os.path.exists(path):
            rows.append(row(f"Export templates{label}", f"{template_platforms(path)}; debug and release; PhysX libraries included", path))
            double |= bool(tag)
        for group, name, physx in (
            ("web", "Web", "no PhysX"),
            ("android", "Android", "PhysX on the CPU (arm64)"),
            ("macos", "macOS", "PhysX on the CPU"),
            ("ios", "iOS", "PhysX on the CPU (devices, not the simulator)"),
        ):
            path = os.path.join(dist, f"berlenga-export-templates-{group}{tag}-{version}.tpz")
            if os.path.exists(path):
                rows.append(row(f"Export templates, {name}{label}", f"{template_platforms(path)}; debug and release; {physx}", path))
                double |= bool(tag)
        path = os.path.join(dist, f"berlenga-gdextension-api{tag}-{version}.zip")
        if os.path.exists(path):
            rows.append(row(f"GDExtension API{label}", "extension_api.json and the interface files, for godot-cpp and godot-rust", path))
            double |= bool(tag)
    double |= any("double precision" in r for r in rows)

    out = ["## Downloads", "", f"Editor builds and export templates of Berlenga {version}, from commit {commit}.", ""]
    out += ["| Build | Runs | Download | SHA-256 of the file |", "| --- | --- | --- | --- |"] + rows
    out += [
        "",
        "- Windows: the DLSS, Streamline and Reflex DLLs are not included. Take them from NVIDIA's Streamline and DLSS SDKs (or the NVIDIA-RTX/godot releases) and place them next to the exe; they stay under NVIDIA's terms.",
    ]
    if tpz:
        out.append("- Export templates: in the editor, Editor > Manage Export Templates > Install from File, and pick the .tpz. The main one holds Windows and Linux, and exports to them carry the PhysX libraries the game needs. Web, Android, macOS and iOS each have their own .tpz: install the ones you export to, next to the main one. Android (arm64), macOS and iOS (devices) run PhysX on the CPU, built into the template. The Web has no PhysX: use Jolt or Godot Physics there, and the Compatibility renderer.")
    if api:
        out.append("- GDExtension API: build C++ (godot-cpp) or Rust (godot-rust) extensions against it to use Berlenga's classes; see Getting started on berlenga.dev.")
    if double:
        out.append("- Double precision: the `-double` downloads are built with `precision=double` (Large World Coordinates). Use their export templates with their editor (they install as their own version, `.double`), and build GDExtensions for them with `precision=double`. Projects open in either.")
    if any("macOS" in r for r in rows):
        out.append("- macOS: ad-hoc signed, not notarized. If macOS refuses to open it, choose Open Anyway in System Settings > Privacy & Security (before macOS 15: right-click Berlenga.app and choose Open), or run `xattr -cr Berlenga.app`.")
    if exe_hashes:
        out += ["", "<details><summary>SHA-256 of the executables</summary>", "", "| File | SHA-256 |", "| --- | --- |"] + exe_hashes + ["", "</details>"]
    downloads = "\n".join(out)
    notes = "\n\n".join(p for p in (highlights, changes, downloads) if p)
    if len(notes) > MAX_NOTES:
        notes = "\n\n".join(p for p in (highlights, summary(changes), downloads) if p)
    print(notes)


if __name__ == "__main__":
    main()
