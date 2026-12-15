#!/bin/bash
# usdview with the PrismRT renderer. No scene (or only options): the bundled
# Cornell box through its camera (usdview's free camera starts inside the sky
# for this scene).
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/env_setup.sh"
if [ $# -eq 0 ] || [ "${1#-}" != "$1" ]; then
    exec "$PRISM_PKG/python/bin/python3" "$PRISM_PKG/usd/bin/usdview" \
        "$PRISM_PKG/bin/assets/scenes/CornellBox.usda" --camera /World/Camera "$@" --renderer PrismRT
fi
exec "$PRISM_PKG/python/bin/python3" "$PRISM_PKG/usd/bin/usdview" "$@" --renderer PrismRT
