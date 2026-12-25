#!/usr/bin/env python3
"""Compare the shared files with a commit of the Linux version and list every difference.

Everything outside windows/ is shared. Exits with 1 if any shared file differs.
"""
import argparse
import difflib
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent


def git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], check=True, stdout=subprocess.PIPE).stdout


def tree(repo, commit):
    entries = {}
    for record in git(repo, "ls-tree", "-r", "-z", commit).split(b"\0"):
        if record:
            details, path = record.split(b"\t", 1)
            mode, _, blob = details.decode().split()
            entries[path.decode("utf-8", "surrogateescape")] = (mode, blob)
    return entries


def lines(repo, blob):
    return git(repo, "cat-file", "blob", blob).decode("utf-8", "replace").splitlines()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("linux", type=Path, help="clone of the Linux version")
    parser.add_argument("--commit", default=(HERE / "LINUX_COMMIT").read_text().strip(),
                        help="Linux commit to compare with (default: the one in LINUX_COMMIT)")
    args = parser.parse_args()

    if git(ROOT, "status", "--porcelain"):
        sys.exit("Commit or remove local changes first; this compares committed files.")
    linux = tree(args.linux, args.commit)
    shared = {path: entry for path, entry in tree(ROOT, "HEAD").items() if not path.startswith("windows/")}

    differences = 0
    for path in sorted(linux.keys() | shared.keys()):
        old, new = linux.get(path), shared.get(path)
        if old == new:
            continue
        differences += 1
        if new is None:
            print(f"missing here: {path}")
        elif old is None:
            print(f"not in the Linux version: {path}")
        elif old[1] == new[1]:
            print(f"file mode differs: {path} ({old[0]} and {new[0]})")
        else:
            before, after = lines(args.linux, old[1]), lines(ROOT, new[1])
            print(f"content differs: {path} ({len(before)} and {len(after)} lines)")
            print("\n".join(difflib.unified_diff(before, after, "linux/" + path, "windows/" + path, lineterm="")))
    print(f"{len(linux)} Linux files compared with {args.commit}: {differences} different")
    return 1 if differences else 0


if __name__ == "__main__":
    sys.exit(main())
