#!/usr/bin/env python3
"""Index XNB files from an existing Terraria Content directory for the Vita."""
import argparse
from pathlib import Path
from tempfile import NamedTemporaryFile


def write_index(content: Path, output: Path) -> int:
    if not content.is_dir():
        raise ValueError(f"Content directory not found: {content}")
    paths = sorted(
        file.relative_to(content).as_posix()
        for file in content.rglob("*")
        if file.suffix.lower() == ".xnb" and file.is_file()
    )
    if not paths or any(any(c in path for c in "\r\n\\:") for path in paths):
        raise ValueError("Content has no XNB files or contains unsupported XNB paths")

    with NamedTemporaryFile(mode="w", encoding="utf-8", newline="\n",
                            dir=output.parent, delete=False) as temp:
        temp_path = Path(temp.name)
        try:
            temp.writelines(path + "\n" for path in paths)
            temp.close()
            temp_path.replace(output)
        finally:
            temp_path.unlink(missing_ok=True)
    return len(paths)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("content", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print(f"Indexed {write_index(args.content, args.output)} XNB files in {args.output}")
