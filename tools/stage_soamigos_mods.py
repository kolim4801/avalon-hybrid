#!/usr/bin/env python3
"""Stage EN/DE game assets from the seven finished SoAmigos archives."""

import argparse
from pathlib import Path, PurePosixPath, PureWindowsPath
import shutil
import stat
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
    ".lvl", ".zit", ".pox", ".ini", ".db", ".lst", ".cnv", ".bmp",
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
        # Validate even ignored entries before clearing the old staging folder.
        entries = [(info, safe_path(info)) for info in archive.infolist()]
        if destination.is_symlink() or destination.is_file():
            destination.unlink()
        elif destination.exists():
            shutil.rmtree(destination)
        destination.mkdir(parents=True)
        kept = skipped = 0
        for info, relative in entries:
            if info.is_dir() or info.orig_filename.endswith("\\"):
                continue
            if not keep_asset(relative, destination.name):
                skipped += 1
                continue
            target = destination.joinpath(*relative.parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(info) as source, target.open("wb") as output:
                shutil.copyfileobj(source, output)
            kept += 1
    print(f"{destination.name}: {kept} files staged, {skipped} skipped")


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
        for filename, directory in ARCHIVES:
            stage_archive(args.downloads_dir / filename, args.stage_dir / directory)
    except (OSError, ValueError, zipfile.BadZipFile, RuntimeError) as error:
        parser.exit(1, f"staging failed: {error}\n")


if __name__ == "__main__":
    main()
