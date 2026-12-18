#!/usr/bin/env bash
# Apply the nICEr nr_socket_local vtable patch once. Safe to re-run.
set -euo pipefail

PATCH="${1:?patch path required}"

if patch -p1 --dry-run --forward --batch --input "$PATCH" >/dev/null; then
  patch -p1 --forward --batch --input "$PATCH"
  exit 0
fi

if patch -p1 --dry-run --reverse --batch --input "$PATCH" >/dev/null; then
  echo "nICEr nr_socket_local vtable patch already applied"
  exit 0
fi

echo "Unable to apply nICEr nr_socket_local vtable patch" >&2
exit 1
