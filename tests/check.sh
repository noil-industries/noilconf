#!/usr/bin/env bash
set -euo pipefail
tests=$(cd "$(dirname "$0")" && pwd -P)
bash "$tests/parser.sh" "$1"
bash "$tests/integration.sh" "$@"
bash "$tests/system.sh" "$1"
