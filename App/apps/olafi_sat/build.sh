#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
exec bash ../build_olafi_overlay.sh olafi_sat.c OlafiTLE "Sat TLE" sattle
