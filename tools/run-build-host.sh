#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
cd "$repo"
export KRITA_PUBLISH_APK=1
python3 krita_build_reporter.py start
exec python3 krita_build_watcher.py run --repo "$repo" --interval 30 --jobs 6
