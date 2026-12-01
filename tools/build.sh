#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."

if ! command -v idf.py >/dev/null; then
    printf '%s\n' 'Load the ESP-IDF environment described in docs/build-and-flash.md.' >&2
    exit 1
fi

idf.py -C firmware build
idf.py -C examples/panel-bringup build
idf.py -C examples/uart-smoke build
