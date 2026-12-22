# Sourced by build.sh when OPTLIBS is set: open source libraries as /usr/lib dylibs of the runtime. OPTLIBS is "all"
# or names of OPT_ALL, separated by spaces or commas. Each library has a script <name>.sh here; a library for which
# the SDK has no stub is skipped. The marker file optlib-<name> in the runtime directory tells build-all.sh that the
# library was handled. It uses the variables and functions of build.sh: B, O, SDK, CF, LD, J, TMPDIR, par,
# wait_jobs, run, step.
OPTD=$B/src/macho-runtime/optlibs
. "$OPTD/optlib-names.sh"
OPT_LIST=$(optlib_list "$OPTLIBS") || exit 1
OPTB=$O/optbuild
rm -rf "$OPTB"
mkdir -p "$OPTB"
case $EMU_ARCH in
  x86_64 | i386) OPT_HOST=$EMU_ARCH-apple-darwin ;;
  arm64 | arm64e) OPT_HOST=aarch64-apple-darwin ;;
  *) OPT_HOST=arm-apple-darwin ;; # 32-bit ARM and arm64_32 (32-bit pointers)
esac

# opt_fetch <file name> <sha256> <url>...: download into TMPDIR/optlibs (each URL in turn), check the SHA-256 and
# unpack into a directory of its own. Sets OPT_SRC to the top directory of the archive.
opt_fetch() {
  local f=$1 sum=$2 d=$TMPDIR/optlibs u got
  shift 2
  mkdir -p "$d/archives" "$d/src"
  if [ ! -f "$d/archives/$f" ]; then
    for u in "$@"; do
      echo "Fetching $u" >&2
      curl -fsSL -o "$d/archives/$f.part" "$u" && mv "$d/archives/$f.part" "$d/archives/$f" && break
    done
  fi
  [ -f "$d/archives/$f" ] || {
    echo "build.sh: cannot fetch $f" >&2
    exit 1
  }
  got=$( (sha256sum "$d/archives/$f" 2>/dev/null || shasum -a 256 "$d/archives/$f") | cut -d' ' -f1)
  [ "$got" = "$sum" ] || {
    echo "build.sh: $d/archives/$f has the wrong checksum ($got)" >&2
    exit 1
  }
  if [ ! -d "$d/src/$f" ]; then
    rm -rf "$d/src/$f.tmp"
    mkdir -p "$d/src/$f.tmp"
    tar -xf "$d/archives/$f" -C "$d/src/$f.tmp" --no-same-owner
    mv "$d/src/$f.tmp" "$d/src/$f"
  fi
  OPT_SRC=$(echo "$d/src/$f"/*)
  OPT_CONFIG_GUESS=$(ls "$OPT_SRC/config.guess" "$OPT_SRC"/*/config.guess 2>/dev/null | head -1)
}

# opt_configure <build directory> <source directory> <arguments>...: cross configure for the runtime. Configure tests
# link against the SDK, so a function that the SDK has and the runtime lacks is found by them; opt_dylib reports it.
# pkg-config is off: one in PATH for the target would add the headers and libraries of the host toolchain.
opt_configure() {
  local b=$1 s=$2
  shift 2
  mkdir -p "$b"
  (cd "$b" && env SDKROOT="$SDK" CC="$CLANG_DIR/clang $CF -w -fuse-ld=$LD" CPP="$CLANG_DIR/clang $CF -E" \
    CFLAGS=-O2 AR="$CLANG_DIR/llvm-ar" RANLIB="$CLANG_DIR/llvm-ranlib" NM="$CLANG_DIR/llvm-nm" LD="$LD" \
    STRIP="$CLANG_DIR/llvm-strip" BUILD_CC="$CLANG_DIR/clang" PKG_CONFIG=false \
    "$s/configure" --build="$(sh "$OPT_CONFIG_GUESS")" --host="$OPT_HOST" --prefix=/usr "$@") || {
    echo "build.sh: configure failed in $b" >&2
    tail -30 "$b/config.log" >&2
    exit 1
  }
}

# opt_make <directory> <arguments>...
opt_make() {
  local d=$1
  shift
  SDKROOT=$SDK make -C "$d" -j"$J" "$@" || {
    echo "build.sh: make failed in $d" >&2
    exit 1
  }
}

# opt_dylib <file name> <current version> <compatibility version> <linker inputs>...: link $O/<file name> with the
# install name /usr/lib/<file name>, then check that the runtime has every symbol that the library imports.
opt_dylib() {
  local n=$1 cur=$2 compat=$3
  shift 3
  SDKROOT=$SDK run "$LD" -arch "$EMU_ARCH" -dylib -install_name "/usr/lib/$n" -current_version "$cur" \
    -compatibility_version "$compat" $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" -dead_strip_dylibs "$@" \
    "$O/libhelpers.a" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || {
    echo "build.sh: cannot link $n" >&2
    exit 1
  }
  opt_check_imports "$n"
}

opt_check_imports() {
  local missing
  "$CLANG_DIR/llvm-nm" -g --defined-only "$O/libc.a" "$O/libhelpers.a" "$O"/*.dylib 2>/dev/null |
    awk 'NF == 3 { print $3 }' | sort -u >"$OPTB/defined"
  missing=$("$CLANG_DIR/llvm-nm" -u "$O/$1" | awk '{ print $NF }' | sort -u | comm -23 - "$OPTB/defined" |
    grep -vx -e dyld_stub_binder | tr '\n' ' ')
  [ -z "$missing" ] || {
    echo "build.sh: $1 imports symbols that the runtime does not have: $missing" >&2
    rm -f "$O/$1"
    exit 1
  }
}

# opt_alias <file name> <other names>...: symlinks for programs that load a library by another name (dlopen).
opt_alias() {
  local n=$1 a
  shift
  for a in "$@"; do ln -sf "$n" "$O/$a"; done
}

opt_has_stub() { [ -e "$SDK/usr/lib/$1.tbd" ] || [ -e "$SDK/usr/lib/$1.dylib" ]; }

for opt in $OPT_LIST; do
  # The iOS SDKs have no libcurl; programs there link against the library of the runtime.
  if opt_has_stub "$(optlib_stub "$opt")" || [ "$opt" = curl ]; then
    step "Optional library $opt"
    opt_t0=$SECONDS
    . "$OPTD/$opt.sh"
    echo "  $opt: $((SECONDS - opt_t0)) s"
  else
    echo "  optional library $opt: skipped, the SDK has no $(optlib_stub "$opt")"
  fi
  : >"$O/optlib-$opt"
done
rm -rf "$OPTB"
