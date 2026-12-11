#!/usr/bin/env bash
set -euo pipefail
base=$(cd -- "$(dirname -- "$0")" && pwd -P)
exec python3 -B "$base/tools/git_publish.py" all "$@"
