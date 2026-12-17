#!/usr/bin/env bash
set -e
ROOT=/home/linuxuser/licode
pm2 describe nuve >/dev/null 2>&1 && pm2 restart nuve || pm2 start "$ROOT/ecosystem.config.cjs" --only nuve
