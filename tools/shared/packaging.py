import sys
import zipfile
from collections.abc import Iterable
from pathlib import Path


def create_zip(
    output_path: Path,
    source_files: Iterable[tuple[Path, str]],
    *,
    compresslevel: int | None = None,
) -> None:
    kwargs = {}
    if compresslevel is not None:
        kwargs["compression"] = zipfile.ZIP_DEFLATED
        kwargs["compresslevel"] = compresslevel
    with zipfile.ZipFile(output_path, "w", **kwargs) as handle:
        for source_path, archive_name in source_files:
            if not source_path.exists():
                print(
                    f"WARNING: {source_path} does not exist", file=sys.stderr
                )
                continue
            handle.write(source_path, archive_name)


def list_mod_dirs(ship_dir: Path) -> list[Path]:
    mods_dir = ship_dir / "mods"
    if not mods_dir.is_dir():
        return []
    return sorted(path for path in mods_dir.iterdir() if path.is_dir())


def zip_mod(mod_dir: Path, zip_path: Path) -> None:
    source_files = [
        (path, path.relative_to(mod_dir).as_posix())
        for path in sorted(mod_dir.rglob("*"))
        if path.is_file()
    ]
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    create_zip(zip_path, source_files, compresslevel=9)
