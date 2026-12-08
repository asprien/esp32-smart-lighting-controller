#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -x .venv/bin/python ]]; then
  PY=.venv/bin/python
else
  PY=python3
fi
"$PY" -c 'import numpy, matplotlib' >/dev/null 2>&1 || {
  echo 'Eksik Python paketleri. Proje kokunde su komutlari calistirin:'
  echo 'python3 -m venv .venv && .venv/bin/pip install -r simulations/requirements.txt'
  exit 1
}
"$PY" -m unittest discover -s simulations/tests -v
"$PY" simulations/python/faz_kontrolu.py --out simulations/ornek_sonuclar
