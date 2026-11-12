#!/usr/bin/env sh
# ============================================================================
# CI stage: server API suite against embedded PostgreSQL (PGlite).
#
# The repository deliberately ignores package-lock.json, so CI installs from
# package.json exactly as a fresh deployment would.
# ============================================================================
set -eu
cd "$(dirname "$0")/../../server"

command -v node >/dev/null 2>&1 || { echo "::error::node is required for the server suite"; exit 1; }

echo "== install server dependencies =="
npm install --no-audit --no-fund --loglevel=error

echo "== API suite =="
npm test
