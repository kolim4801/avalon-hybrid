#!/usr/bin/env python3
"""Stage EN/DE game assets from the seven finished SoAmigos archives."""

import argparse
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import shutil
import stat
import sys
import tempfile
import zipfile


ARCHIVES = (
    ("Basis.zip", "01_basis_patch120_ch7"),
    ("Story_Ashes_of_Avalon.zip", "02_ashes_of_avalon"),
    ("Story_Pillars_of_Avalon.zip", "03_pillars_of_avalon"),
    ("Story_Days_of_Ahoul.zip", "04_days_of_ahoul"),
    ("Story_The_seven_Kingdoms.zip", "05_seven_kingdoms"),
    ("Story_Caves.zip", "06_caves"),
    ("Story_Rise_of_Dwarf.zip", "07_rise_of_dwarf"),
)
ASSET_EXTENSIONS = {
    ".lvl", ".lvl_patch", ".zit", ".pox", ".ini", ".db", ".lst", ".cnv", ".bmp",
    ".dat", ".wav", ".mp3",
}
SKIP_LANGUAGES = {"czech", "polish", "russian", "spanish"}
SKIP_INI_SUFFIXES = tuple(f".{lang}.ini" for lang in sorted(SKIP_LANGUAGES))
CLASSIC_UI_BMPS = {
    "bottombar.bmp", "sidebar.bmp", "inventory.bmp", "statistics.bmp",
    "charcreate.bmp", "gmainmenublank.bmp", "gmainmenutext.bmp",
    "gmainmenutextbttns.bmp",
}


def safe_path(info):
    # ZIP names are Unicode; never round-trip them through a locale codec.
    name = info.orig_filename.replace("\\", "/")
    name.encode("utf-8", errors="strict")
    if (not name or "\x00" in name or name.startswith("/")
            or ".." in name.split("/") or PureWindowsPath(name).drive):
        raise ValueError(f"unsafe archive path: {name!r}")
    if stat.S_ISLNK(info.external_attr >> 16):
        raise ValueError(f"archive symlink is not allowed: {name!r}")
    return PurePosixPath(name)


def keep_asset(path, destination_name=""):
    parts = tuple(part.casefold() for part in path.parts)
    if (destination_name == "01_basis_patch120_ch7"
            and len(parts) == 3 and parts[0] == "interface"
            and parts[1] in ("english", "german")
            and parts[2] in CLASSIC_UI_BMPS):
        return False
    return (
        not SKIP_LANGUAGES.intersection(parts[:-1])
        and path.name.casefold() != "desktop.ini"
        and not path.name.casefold().endswith(SKIP_INI_SUFFIXES)
        and path.suffix.casefold() in ASSET_EXTENSIONS
    )


def stage_archive(archive_path, destination):
    with zipfile.ZipFile(archive_path) as archive:
        entries = [(info, safe_path(info)) for info in archive.infolist()]
        paths = {}
        casefold_paths = {}
        for info, relative in entries:
            is_dir = info.is_dir() or info.orig_filename.endswith("\\")
            if not relative.parts:
                raise ValueError(f"empty archive path: {info.orig_filename!r}")
            if relative in paths:
                raise ValueError(f"duplicate archive path: {relative}")
            casefold_path = tuple(part.casefold() for part in relative.parts)
            if casefold_path in casefold_paths:
                raise ValueError(f"case-colliding archive path: {relative}")
            paths[relative] = is_dir
            casefold_paths[casefold_path] = is_dir
        for relative in paths:
            for parent in relative.parents:
                casefold_parent = tuple(part.casefold() for part in parent.parts)
                if ((parent in paths and not paths[parent])
                        or (casefold_parent in casefold_paths
                            and not casefold_paths[casefold_parent])):
                    raise ValueError(f"archive file/directory conflict: {parent}")

        destination.parent.mkdir(parents=True, exist_ok=True)
        staging = Path(tempfile.mkdtemp(prefix=f".{destination.name}.", dir=destination.parent))
        kept = skipped = 0
        try:
            for info, relative in entries:
                if info.is_dir() or info.orig_filename.endswith("\\"):
                    continue
                if not keep_asset(relative, destination.name):
                    skipped += 1
                    continue
                target = staging.joinpath(*relative.parts)
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(info) as source, target.open("wb") as output:
                    shutil.copyfileobj(source, output)
                kept += 1
            bad_member = archive.testzip()
            if bad_member is not None:
                raise zipfile.BadZipFile(f"bad CRC for archive member: {bad_member!r}")
        except BaseException:
            shutil.rmtree(staging)
            raise
    return staging, kept, skipped


def remove_path(path):
    if path.is_symlink() or not path.is_dir():
        path.unlink()
    else:
        shutil.rmtree(path)


def install_archives(prepared):
    installed = []
    try:
        for staging, destination, _, _ in prepared:
            backup = None
            if os.path.lexists(destination):
                backup = Path(tempfile.mkdtemp(prefix=f".{destination.name}.backup.",
                                               dir=destination.parent))
                backup.rmdir()
                os.replace(destination, backup)
            try:
                os.replace(staging, destination)
            except BaseException:
                if backup is not None:
                    os.replace(backup, destination)
                raise
            installed.append((destination, backup))
    except BaseException:
        for destination, backup in reversed(installed):
            # Move the new tree aside before restoring the old one.
            staging = next(item[0] for item in prepared if item[1] == destination)
            os.replace(destination, staging)
            if backup is not None:
                os.replace(backup, destination)
        raise
    for _, backup in installed:
        if backup is not None:
            try:
                remove_path(backup)
            except OSError as error:
                print(f"warning: could not remove backup {backup}: {error}", file=sys.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--downloads-dir", type=Path,
                        default=Path("/srv/storage/tmp/soamigos_downloads"))
    parser.add_argument("--stage-dir", type=Path,
                        default=Path("/srv/storage/tmp/soamigos_mods"))
    args = parser.parse_args()
    try:
        for filename, _ in ARCHIVES:
            if not (args.downloads_dir / filename).is_file():
                raise FileNotFoundError(args.downloads_dir / filename)
        prepared = []
        try:
            for filename, directory in ARCHIVES:
                destination = args.stage_dir / directory
                staging, kept, skipped = stage_archive(args.downloads_dir / filename, destination)
                prepared.append((staging, destination, kept, skipped))
            install_archives(prepared)
            for _, destination, kept, skipped in prepared:
                print(f"{destination.name}: {kept} files staged, {skipped} skipped")
        finally:
            for staging, _, _, _ in prepared:
                if os.path.lexists(staging):
                    remove_path(staging)
    except (OSError, ValueError, zipfile.BadZipFile, RuntimeError) as error:
        parser.exit(1, f"staging failed: {error}\n")


if __name__ == "__main__":
    main()
