#!/usr/bin/env bash
set -e
ROOT=/home/linuxuser/licode
pm2 describe erizoAgent >/dev/null 2>&1 && pm2 restart erizoAgent || pm2 start "$ROOT/ecosystem.config.cjs" --only erizoAgent
