#!/bin/bash
# The package's Python with prismrt and USD's pxr importable.
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/env_setup.sh"
exec "$PRISM_PKG/python/bin/python3" "$@"
