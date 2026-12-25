#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
python -m opcua_app.server --config config.simulation.json
