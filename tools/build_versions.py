"""Read the source versions shared by the build and packaging entry points."""

import re


def read_version(path):
    version = path.read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError(f"{path} must contain a numeric three-component version.")
    return version
