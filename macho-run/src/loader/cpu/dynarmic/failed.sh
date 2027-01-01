#!/bin/sh
# Says after a failed build what to do: failed.sh <commit> [DYNARMIC_COMMIT].
echo "macho-run: the build with dynarmic $(printf '%.8s' "$1") failed." >&2
[ -z "$2" ] || echo "macho-run: without DYNARMIC_COMMIT, the pinned commit of dynarmic is built." >&2
echo "macho-run: make DYNARMIC=0 builds the loader without dynarmic." >&2
