#!/bin/sh
# SPDX-License-Identifier: MIT
# Wrapper around fm1-base's build.py for CHOIR-1.
# Usage:
#   ./build.sh [--no-ble] [--release X.Y] [--host | --web | --rfm1]
set -e
cd "$(dirname "$0")"
PY="${PYTHON:-python3}"
exec "$PY" base/tools/build.py app "$@"
