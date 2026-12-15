#!/bin/bash
# Lists the render devices PrismRT can use.
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/env_setup.sh"
exec "$PRISM_PKG/bin/PrismRT" --list-devices
