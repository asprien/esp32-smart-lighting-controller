#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p data
cp web/index.html web/style.css web/app.js data/
printf 'Web assets copied to data/ for LittleFS image.\n'
