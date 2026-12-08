#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash scripts/build_mock_bridge.sh
exec python3 web/mock_server.py "$@"
