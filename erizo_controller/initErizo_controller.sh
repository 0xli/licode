#!/usr/bin/env bash
set -e
ROOT=/home/linuxuser/licode
pm2 describe erizoController >/dev/null 2>&1 && pm2 restart erizoController || pm2 start "$ROOT/ecosystem.config.cjs" --only erizoController
