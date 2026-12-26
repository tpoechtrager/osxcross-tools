# Environment for the ABI runs of the emulator: source it. GCC is the compiler under test,
# Clang the alternate compiler of gcc.dg/compat.
B=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# These scripts test the 32-bit ARM code of GCC unless told otherwise.
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-armv7}
. "$B/../env.sh"
# GB is the gcc directory of a GCC build tree, GBT the directory of its target libraries.
GB=${GB:?set GB to the gcc directory of a GCC build tree}
GBT=${GBT:-$(cd "$GB/.." && pwd)/$("$GB/xgcc" -dumpmachine)}
export PATH=${W:+$W/target/bin:}$CLANG_DIR:$PATH
export GCC_UNDER_TEST="$GB/xgcc -B$GB/"
export GXX_UNDER_TEST="$GB/xgcc -B$GB/"
# The mode and the environment of the test programs do not depend on the host: Unicorn unless ABI_RUN_OPTS has --native.
case " $ABI_RUN_OPTS " in *" --native "*) ABI_MODE_OPTS=--clean-env;; *) ABI_MODE_OPTS="--unicorn --clean-env";; esac
