"""Run the checks that CI runs. Without arguments, check formatting, then build and run the unit tests."""

import argparse
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRESETS = {
    "Windows": "windows-msvc-x64-development-tests",
    "Linux": "linux-clang-x64-development-tests",
    "Darwin": "macos-clang-arm64-development-tests",
}


def find_clang_format(explicit):
    """Return the clang-format of the pinned version, preferring the active Python environment."""
    requirements = (ROOT / "scripts" / "requirements.txt").read_text(encoding="utf-8")
    pinned = re.search(r"^clang-format==(\S+)$", requirements, re.MULTILINE).group(1)
    scripts = os.path.dirname(sys.executable)
    search = os.pathsep.join([scripts, os.path.join(scripts, "Scripts"), os.environ.get("PATH", "")])
    path = explicit or shutil.which("clang-format", path=search)
    if not path:
        sys.exit(f"clang-format {pinned} not found. Run: python -m pip install -r scripts/requirements.txt")
    output = subprocess.run([path, "--version"], stdout=subprocess.PIPE, check=True).stdout.decode()
    if f"version {pinned}" not in output:
        sys.exit(f"clang-format {pinned} required, found: {output.strip()}")
    return path


def list_sources():
    """Return tracked and new handwritten C++ files."""
    command = ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", "*.cpp", "*.hpp", "*.inl"]
    output = subprocess.run(command, cwd=ROOT, stdout=subprocess.PIPE, check=True).stdout.decode("utf-8")
    return [
        name
        for name in sorted(set(output.split("\0")))
        if name and not name.startswith("deps/") and ".generated." not in name and (ROOT / name).is_file()
    ]


def check_format(clang_format, fix):
    tool = find_clang_format(clang_format)
    sources = list_sources()
    if not sources:
        sys.exit("No sources found")
    mode = ["-i"] if fix else ["--dry-run", "--Werror"]
    failed = False
    for first in range(0, len(sources), 100):  # Stay below the Windows command line limit.
        command = [tool, "--style=file", *mode, *sources[first : first + 100]]
        failed |= subprocess.run(command, cwd=ROOT).returncode != 0
    if failed:
        sys.exit("Formatting check failed. Run: python scripts/check.py format --fix")
    print(f"Formatting: {len(sources)} files {'processed' if fix else 'passed'}", flush=True)


def run_tests(preset):
    for command in (["cmake", "--preset"], ["cmake", "--build", "--preset"], ["ctest", "--preset"]):
        if not shutil.which(command[0]):
            sys.exit(f"{command[0]} not found. On Windows, use an x64 developer shell")
        result = subprocess.run([*command, preset], cwd=ROOT)
        if result.returncode != 0:
            sys.exit(result.returncode)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("check", nargs="?", choices=["all", "format", "tests"], default="all")
    parser.add_argument("--fix", action="store_true", help="format files in place")
    parser.add_argument("--clang-format", help="path to clang-format")
    parser.add_argument("--preset", default=PRESETS.get(platform.system()), help="test preset (default: %(default)s)")
    args = parser.parse_args()
    if args.check != "tests":
        check_format(args.clang_format, args.fix)
    if args.check != "format":
        run_tests(args.preset)


if __name__ == "__main__":
    main()
