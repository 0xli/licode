#!/usr/bin/env bash
set -e
ROOT=/home/linuxuser/licode
export PATH=$PATH:/usr/local/sbin
if ! pgrep -f rabbitmq >/dev/null; then
  echo "[licode] rabbitmq is not running"
  exit 1
fi
pm2 startOrReload "$ROOT/ecosystem.config.cjs"
sleep 3
pm2 restart erizoController
echo "[licode] nuve erizoController erizoAgent via PM2. Meet (or basicExample) is separate."
