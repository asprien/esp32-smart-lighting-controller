#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash scripts/build_mock_bridge.sh
python3 -m unittest discover -s web/tests -v
