"""Build or clean a module under its own guarded build directory."""
import argparse
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MODULES = {"apex-world": "relay-world-build", "apex-car-models": "relay-vehicles-build",
           "game-assets": "relay-game-assets-build", "car-assets": "relay-car-assets-build"}
RECEIPT = ".apex-component-build.json"


def owner(component):
    return {"source": str(ROOT), "component": component}


def reject_links(path):
    for entry in (path, *path.parents):
        if entry == ROOT:
            return
        try:
            info = entry.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_reparse_tag", 0):
            raise ValueError(f"Component output passes through a link or junction: {entry}")


def directory(component, mode):
    path = ROOT / "build" / "components" / component / mode
    reject_links(path)
    return path


def verify_owner(path, component):
    receipt = path / RECEIPT
    reject_links(receipt)
    if not receipt.is_file() or json.loads(receipt.read_text(encoding="utf-8")) != owner(component):
        raise ValueError(f"Component output is unmanaged: {path}")
    if any((path / name).exists() for name in ("CMakeLists.txt", "VERSION", "JSD_PROJECT.json")):
        raise ValueError(f"Component output contains a source tree: {path}")


def build(component, arguments):
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--configuration", choices=("Release", "Debug"),
                        default=os.environ.get("RACE_BUILD_TYPE", "Release").capitalize())
    parser.add_argument("--headless", action="store_true")
    options, _ = parser.parse_known_args(arguments)
    if os.name == "nt" and options.headless:
        raise ValueError("The Windows build uses its desktop Direct3D renderer.")
    mode = "win" if os.name == "nt" else options.configuration.lower()
    if options.headless:
        mode += "-headless"
    output = directory(component, mode)
    if "--help" not in arguments and "-h" not in arguments:
        output.mkdir(parents=True, exist_ok=True)
        receipt = output / RECEIPT
        if not any(output.iterdir()):
            with receipt.open("x", encoding="utf-8") as stream:
                json.dump(owner(component), stream)
        verify_owner(output, component)
    env = dict(os.environ, RACE_BUILD_DIR=str(output))
    if os.name == "nt":
        command = [sys.executable, "-B", str(ROOT / "tools/windows.py"), "build"]
    else:
        command = ["bash", str(ROOT / "build.sh")]
    return subprocess.call([*command, *arguments, "--target", MODULES[component]], env=env)


def clean(component):
    parent = ROOT / "build" / "components" / component
    reject_links(parent)
    if component != 'car-assets' and not parent.exists():
        return
    paths = [directory(component, name) for name in
             ("win", "release", "debug", "release-headless", "debug-headless")]
    paths = [path for path in paths if path.exists()]
    for path in paths:
        verify_owner(path, component)
    if component == "car-assets":
        from vehicle_extract import clean_extracted
        clean_extracted(ROOT)
    for path in paths:
        shutil.rmtree(path)
        print(f"Removed {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, add_help=False)
    parser.add_argument("component", choices=MODULES)
    parser.add_argument("command", choices=("build", "clean"))
    options, remaining = parser.parse_known_args()
    if options.command == "build":
        return build(options.component, remaining)
    if remaining:
        parser.error("clean takes no arguments")
    clean(options.component)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f"Apex Relay: {error}")
