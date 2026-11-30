"""Measure a release executable and its accompanying distribution files."""

import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--limit", type=int, default=1_500_000, help="maximum bytes")
    parser.add_argument("executable", type=Path)
    parser.add_argument("required_files", type=Path, nargs="*")
    args = parser.parse_args()
    if args.limit <= 0:
        parser.error("--limit must be positive")

    paths = [args.executable, *args.required_files]
    files = dict.fromkeys(path.resolve() for path in paths)
    sizes = []
    for path in files:
        if not path.is_file():
            parser.error(f"missing distribution file: {path}")
        sizes.append(path.stat().st_size)

    total = sum(sizes)
    print(f"{args.executable}: {sizes[0]} bytes executable, {total} bytes distribution")
    if total >= args.limit:
        parser.exit(1, f"Distribution must be smaller than {args.limit} bytes.\n")
    if total > 1_000_000:
        print("Distribution exceeds the preferred 1,000,000-byte size.")


if __name__ == "__main__":
    main()
