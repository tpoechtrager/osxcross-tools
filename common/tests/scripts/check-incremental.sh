#!/bin/sh
#
# Checks that make builds again what a change needs, and nothing else. It
# copies the sources to a temporary directory and builds them there with a
# compiler wrapper that records what it compiles and links.
#
# Usage: check-incremental.sh [<C++ compiler>]
#        (default: CXX, else clang++, else g++)
#
#   CC=<compiler>   the C compiler for third-party sources (default: from the
#                   name of the C++ compiler)
#   JOBS=<num>      parallel jobs (default: one for each processor)
#   KEEP=1          keep the temporary directory

repo=$(cd "$(dirname "$0")/../../.." && pwd) || exit 1
cxx=${1:-${CXX:-$(command -v clang++ || echo g++)}}
cc=${CC:-$(printf '%s\n' "$cxx" |
           sed -e 's/clang++\([^/]*\)$/clang\1/' -e 's/g++\([^/]*\)$/gcc\1/')}
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
if command -v gmake >/dev/null 2>&1; then gnuMake=gmake; else gnuMake=make; fi

tools="codesign xc-project-build xc-sdk-gen xc-unpack productsign pkgutil"
tools="$tools pkgbuild productbuild csreq notarytool stapler hdiutil diskutil actool"
tools="$tools ibtool plutil PlistBuddy ditto"
toolCount=$(set -- $tools && echo $#)

command -v "${cxx%% *}" >/dev/null 2>&1 || {
  echo "check-incremental.sh: no compiler $cxx" >&2
  exit 1
}

work=$(mktemp -d "${TMPDIR:-/tmp}/incremental.XXXXXX") || exit 1
# macOS has a symlink in TMPDIR; make prints and compares the real path.
work=$(cd "$work" && pwd -P) || exit 1
if [ "${KEEP:-0}" = 1 ]; then
  echo "temporary directory: $work"
else
  trap 'rm -rf "$work"' EXIT
  trap 'exit 1' HUP INT TERM
fi
src=$work/src
log=$work/log
out=$work/out
failures=0

mkdir -p "$src" "$work/isys" "$work/ldflags" || exit 1
(
  cd "$repo" || exit 1
  list=".gitattributes Makefile common test-framework"
  for tool in $tools; do
    for part in Makefile sources.mk src tests fuzz; do
      [ ! -e "$tool/$part" ] || list="$list $tool/$part"
    done
  done
  tar -cf - --exclude=obj --exclude=obj-coverage --exclude=__pycache__ $list
) | (cd "$src" && tar -xf -) || exit 1
# In a copy made by git archive, build-commit already names a commit.
printf '$Format:%%H$\n' > "$src/common/build-commit" || exit 1

# The compiler of the builds. As "cxx" it runs the real compiler. The file
# <work>/version adds a line to the output of --version, and the file
# <work>/machine replaces the output of -dumpmachine.
cat > "$work/cxx" <<EOF
#!/bin/sh
work='$work'
real='$cxx'
EOF
cat >> "$work/cxx" <<'EOF'
case $1 in
--version)
  echo "$1" >> "$work/asked-compiler"
  [ ! -f "$work/version" ] || cat "$work/version"
  exec $real "$@" ;;
-dumpmachine)
  echo "$1" >> "$work/asked-compiler"
  [ ! -f "$work/machine" ] || exec cat "$work/machine" ;;
esac
compile= output= source= previous=
for arg; do
  [ "$previous" != -o ] || output=$arg
  case $arg in
  -c) compile=1 ;;
  *.cpp) source=$arg ;;
  esac
  previous=$arg
done
# The probes of OpenSSL, of the precompiled header and of system libraries are
# not part of a build.
case $source$output in
*probe*) ;;
*)
  if [ -n "$compile" ]; then
    [ -z "$source" ] || echo "C ${source#$work/src/}" >> "$work/log"
  elif [ -n "$output" ]; then
    echo "L ${output#$work/src/}" >> "$work/log"
  fi ;;
esac
exec $real "$@"
EOF
chmod +x "$work/cxx" || exit 1

# "fake" is the same, but does not compile: it writes a script that does
# nothing as its output, so that the tests of the system libraries pass. It
# serves for the checks of Makefiles that would take long to build. The
# preprocessor runs, because the test of OpenSSL reads the version with it.
{
  sed 's/^exec $real "$@"$//' "$work/cxx"
  echo 'case " $* " in *" -E "*) exec $real "$@" ;; esac'
  echo '[ -n "$output" ] || exit 1'
  echo "printf '#!/bin/sh\n' > \"\$output\" && chmod +x \"\$output\""
} > "$work/fake" && chmod +x "$work/fake" || exit 1

# A system header that the build finds before the one of the compiler.
# Changing it changes what <cerrno> and <deque> mean.
printf '#include_next <cerrno>\n' > "$work/isys/cerrno"
printf '#include_next <deque>\n' > "$work/isys/deque"

# The variables of the builds; a case changes them.
cxxflags="-O0 -isystem $work/isys"
ldflags=
pch=1

# runMake <make arguments>: a build in a clean environment. MAKEFLAGS of a
# make that runs this script must not reach it.
runMake() {
  : > "$log"
  env -i PATH="$PATH" HOME="$HOME" TMPDIR="${TMPDIR:-/tmp}" LC_ALL=C \
    "$gnuMake" -j"$jobs" V=0 CXX="$work/cxx" CC="$cc" CXXFLAGS="$cxxflags" \
    LDFLAGS="$ldflags" PCH="$pch" "$@" > "$out" 2>&1 || {
    tail -n 40 "$out"
    echo "check-incremental.sh: make $* failed" >&2
    exit 1
  }
}

build() { runMake -C "$src" "$@"; }

# The sources that were compiled and the tools that were linked.
compiled() { sed -n 's/^C //p' "$log" | sort; }
linked() {
  for tool in $tools; do
    grep -qx "L $tool/$tool" "$log" && printf '%s ' "$tool"
  done
}
count() { grep -c '^C ' "$log"; }

fail() {
  echo "FAIL $1"
  failures=$((failures + 1))
}

# expect <title> <number of compiled files> <linked tools>
expect() {
  number=$(count)
  names=$(linked)
  if [ "$number" = "$2" ] && [ "${names% }" = "$3" ]; then
    echo "ok   $1"
  else
    fail "$1: compiled $number (expected $2), linked '${names% }' (expected '$3')"
    compiled | head -n 10
  fi
}

# expectNothing <title>: no compiler, archiver or linker ran.
expectNothing() {
  if [ -s "$log" ] || grep -q '^  [A-Z][A-Z]* ' "$out"; then
    fail "$1"
    grep '^  [A-Z][A-Z]* ' "$out" | head -n 10
  else
    echo "ok   $1"
  fi
}

# The tests of OpenSSL and of the system libraries that the build ran, one
# line for each run (sorted). Each one says that it is checking.
probes() { grep '^[a-z0-9]*: checking .*\.\.\.$' "$out" | sort; }

# expectProbes <title>: each test of the first build ran once again.
expectProbes() {
  if [ "$(probes)" = "$firstProbes" ]; then
    echo "ok   $1: each test ran once"
  else
    fail "$1: the tests ran: $(probes | tr '\n' ' ')"
  fi
}

# Make 3.81 (macOS) compares times in whole seconds, so a change waits for the
# next one.
change() { sleep 1; }

all="${tools}"

build
total=$(count)
firstProbes=$(probes)
if [ -z "$firstProbes" ] ||
   [ "$firstProbes" != "$(printf '%s\n' "$firstProbes" | uniq)" ]; then
  fail "full build: the tests ran: $(probes | tr '\n' ' ')"
else
  echo "ok   full build: each test ran once"
fi
withPch=0
if grep -q '^precompiled header: used' "$out"; then
  withPch=1
else
  echo "note: the precompiled header is not used"
fi
if [ "$total" -lt 100 ]; then
  fail "full build: only $total files compiled"
else
  expect "full build ($total files)" "$total" "$all"
fi

build
expectNothing "no change"
if [ -z "$(probes)" ]; then
  echo "ok   no change: no test ran"
else
  fail "no change: tests ran"
fi

# A make in the directory of a tool has to use the same settings as the one in
# the root.
for tool in $tools; do
  runMake -C "$src/$tool"
  expectNothing "no change, make in $tool/"
done
build
expectNothing "no change after make in the tools"

# The make in the root asks the compiler and hands the answers to those of the
# tools.
rm -f "$work/asked-compiler"
build
for option in --version -dumpmachine; do
  number=$(grep -cx -e "$option" "$work/asked-compiler")
  if [ "$number" = 1 ]; then
    echo "ok   the compiler is asked once for $option"
  else
    fail "the compiler was asked $number times for $option"
  fi
done

# Handed on values count only for their input: another one is ignored.
runMake -C "$src/csreq" OSXCROSS_TOOLS_IN_target=other \
  OSXCROSS_TOOLS_OUT_target=other-unknown-linux-gnu \
  OSXCROSS_TOOLS_IN_cxx_id=other OSXCROSS_TOOLS_OUT_cxx_id=1-2 \
  OSXCROSS_TOOLS_IN_sum_key_base=other OSXCROSS_TOOLS_OUT_sum_key_base=1-2
expectNothing "handed on values of another input are ignored"

# The libraries that the root has built are not checked again, but only in the
# directory that it names.
libraries=$(find "$src/common/obj" -name '*.a' | tr '\n' ' ')
change
touch "$src/common/base/util/text.cpp"
runMake -C "$src/csreq" OSXCROSS_TOOLS_BUILT="$libraries" \
  OSXCROSS_TOOLS_BUILT_IN="$src/csreq"
expect "libraries that the root has built" 0 ""
runMake -C "$src/csreq" OSXCROSS_TOOLS_BUILT="$libraries" \
  OSXCROSS_TOOLS_BUILT_IN="$src/codesign"
expect "libraries built for another directory" 1 "csreq"
build

# The copy has no .git, so the tools have no commit. A commit, here the first
# one, builds only build-info.cpp of each tool again (see check-build-info.sh
# for the file itself).
# actool, ibtool and ditto print the version as Apple's do, without the commit.
versioned=$(for tool in $tools; do
  case $tool in actool|ibtool|ditto) ;; *) echo "$tool" ;; esac
done)
for tool in $versioned; do
  case $("$src/$tool/$tool" --version) in
  "OSXCross $tool unknown commit (built "????-??-??")") echo "ok   $tool --version" ;;
  *) fail "$tool --version without a commit" ;;
  esac
done
if command -v git >/dev/null 2>&1; then
  change
  (cd "$src" && git init -q . && git add .gitattributes Makefile common &&
    git -c user.name=test -c user.email=test@example.com \
      commit -q -m test) || exit 1
  build
  expect "a new commit: one file of each tool" "$toolCount" "$all"
  for tool in $versioned; do
    case $("$src/$tool/$tool" --version) in
    "OSXCross $tool "????????" (built "*"/commit/"*) ;;
    *) fail "$tool --version with a commit" ;;
    esac
  done
  build
  expectNothing "no change after a commit"
  # The later cases change sources, which would mark them as modified.
  rm -rf "$src/.git"
  change
  build
  expect "without the commit again" "$toolCount" "$all"
fi

change
touch "$src/codesign/src/policy/names.cpp"
build
expect "one .cpp of a tool" 1 "codesign"

change
touch "$src/common/base/util/text.cpp"
build
expect "one .cpp of common/" 1 "$all"

header=program/options.h
users=$(cd "$src" && grep -l "\"$header\"" xc-unpack/src/program/*.cpp | sort)
change
touch "$src/xc-unpack/src/$header"
build
if [ -n "$users" ] && [ "$(compiled)" = "$users" ]; then
  echo "ok   a header of ours: only its users"
else
  fail "a header of ours: compiled $(compiled), expected $users"
fi

change
echo '// changed' >> "$work/isys/deque"
build
number=$(count)
if [ "$number" -gt 0 ] && [ "$number" -lt "$total" ]; then
  echo "ok   a system header: its users ($number files)"
else
  fail "a system header: compiled $number of $total"
fi

if [ "$withPch" = 1 ]; then
  change
  echo '// changed' >> "$work/isys/cerrno"
  build
  expect "a system header in the precompiled header" "$total" "$all"
fi

# The tables of the certificates and of the known archives are made again if
# one of their files changes, also if it has an old time, as from an archive.
# <file> <command that changes it> <source that includes the table>
tableChange() {
  cp "$src/common/$1" "$work/saved" || exit 1
  change
  (cd "$src/common" && eval "$2") || exit 1
  touch -t 200001010000 "$src/common/$1"
  build
  if compiled | grep -qx "common/$3"; then
    echo "ok   a changed $1 makes the table again"
  else
    fail "a changed $1: compiled $(compiled), not $3"
  fi
  change
  cp "$work/saved" "$src/common/$1" || exit 1
  touch -t 200001010000 "$src/common/$1"
  build
  if compiled | grep -qx "common/$3"; then
    echo "ok   $1 as before makes the table as before"
  else
    fail "$1 as before: compiled $(compiled), not $3"
  fi
  build
  expectNothing "no change of $1"
}
roots=formats/third_party/apple-roots
tableChange "$roots/DeveloperIDCA.cer" \
  "printf x >> $roots/DeveloperIDCA.cer" crypto/identity/apple-certificates.cpp
tableChange "$roots/intermediates.txt" \
  "sed '/^DeveloperIDCA/d' $roots/intermediates.txt > list &&
   cp list $roots/intermediates.txt" crypto/identity/apple-certificates.cpp
archives=formats/known-archives/manifest.tsv
tableChange "$archives" "sed '\$ s/\$/x/' $archives > list &&
  cp list $archives" formats/archive/known-archives.cpp

change
cxxflags="$cxxflags -DOSXCROSS_TOOLS_TEST_INCREMENTAL"
build
expect "other CXXFLAGS" "$total" "$all"
build
expectNothing "no change after other CXXFLAGS"

change
ldflags=-L$work/ldflags
build
expect "other LDFLAGS" 0 "$all"
build
expectNothing "no change after other LDFLAGS"

# The builtin crypto backend as the default is another crypto library. Going
# back uses the first one again, which is older than the programs.
if grep -q '^crypto: openssl' "$out"; then
  change
  build CRYPTO=builtin
  change
  build
  names=$(linked)
  case " $names" in
  *" codesign "*) echo "ok   back to a crypto library that was kept" ;;
  *) fail "back to a crypto library that was kept: linked '$names'" ;;
  esac
fi

# A default backend that is not compiled in is an error. xc-project-build
# uses only MD5 and builds without OpenSSL, whatever the others use.
for args in "CRYPTO=bultin" "CRYPTO=openssl ENABLE_OPENSSL=0" \
    "CRYPTO=builtin BUILTIN=0"; do
  # $args is split into the arguments.
  if env -i PATH="$PATH" HOME="$HOME" LC_ALL=C "$gnuMake" -C "$src" -n \
      CXX="$work/cxx" CC="$cc" $args > "$out" 2>&1 ||
      ! grep -q "not a backend that is compiled in" "$out"; then
    fail "make $args is not refused"
  else
    echo "ok   make $args is refused"
  fi
done
change
build
if grep -q '^crypto: openssl' "$out"; then
  build CRYPTO=openssl
  echo "ok   make CRYPTO=openssl builds xc-project-build, too"
fi

change
pch=0
build
expect "PCH=1 to 0" "$total" "$all"

change
echo "another version" > "$work/version"
build
expect "another compiler under the same path" "$total" "$all"
expectProbes "another compiler"
build
expectNothing "no change after another compiler"

# The same with an OpenSSL that cannot be used: the builtin crypto library
# does not depend on LDFLAGS either.
noOpenSSL() {
  runMake -C "$src/xc-unpack" OPENSSL_CFLAGS='-include no-such-header.h'
}
mkdir -p "$work/ldflags2" || exit 1
noOpenSSL
if grep -q '^crypto: builtin (no headers of OpenSSL' "$out"; then
  change
  ldflags=-L$work/ldflags2
  noOpenSSL
  if [ "$(count)" = 0 ] && grep -qx 'L xc-unpack/xc-unpack' "$log"; then
    echo "ok   other LDFLAGS without a usable OpenSSL"
  else
    fail "other LDFLAGS without a usable OpenSSL: compiled $(count)"
    compiled | head -n 10
  fi
else
  fail "a test of OpenSSL that fails: no fallback to the builtin backend"
fi

# The other checks use the fake compiler, so they build no precompiled header
# and test no library of the system.
rm -f "$work/version"
runFake() {
  runMake CXX="$work/fake" CC="$work/fake" PCH=0 ENABLE_OPENSSL=0 "$@"
}

# The tools that keep objects for each target of the compiler share one
# program: after another target it has to be linked again.
for program in xc-sdk-gen/xc-sdk-gen xc-unpack/xc-unpack \
  productsign/productsign pkgutil/pkgutil csreq/csreq \
  notarytool/notarytool hdiutil/hdiutil diskutil/diskutil pkgbuild/pkgbuild \
  productbuild/productbuild actool/actool ibtool/ibtool \
  xc-sdk-gen/tests/obj/unit-tests xc-unpack/tests/obj/unit-tests \
  productsign/tests/obj/unit-tests pkgutil/tests/obj/unit-tests \
  csreq/tests/obj/unit-tests hdiutil/tests/obj/unit-tests \
  diskutil/tests/obj/unit-tests \
  actool/tests/obj/unit-tests ibtool/tests/obj/unit-tests \
  pkgbuild/tests/obj/unit-tests productbuild/tests/obj/unit-tests \
  common/obj/unit-tests; do
  case $program in
  */obj/unit-tests) dir=${program%/obj/unit-tests} ;;
  *) dir=${program%/*} ;;
  esac
  runFake -C "$src/$dir" "$src/$program"
  echo other-unknown-linux-gnu > "$work/machine"
  runFake -C "$src/$dir" "$src/$program"
  rm "$work/machine"
  change
  runFake -C "$src/$dir" "$src/$program"
  if grep -qx "L $program" "$log"; then
    echo "ok   $program: linked again after another target"
  else
    fail "$program: not linked again after another target"
  fi
  runFake -C "$src/$dir" "$src/$program"
  expectNothing "$program: no change"
done

# Quotes in the flags must reach the tests of OpenSSL and of the system
# libraries as they are. The new flags run them again.
runFake -C "$src/xc-unpack" ENABLE_OPENSSL=auto CXXFLAGS="-O0 -DX='a b'"
if grep -q 'not found' "$out" ||
   ! grep -q '^crypto: openssl' "$out" ||
   ! grep -q '^xz: using the system library' "$out"; then
  fail "quotes in CXXFLAGS"
  grep -E 'not found|^[a-z0-9]*:' "$out" | head -n 10
else
  echo "ok   quotes in CXXFLAGS"
fi

# The test data is written again if a Python module of its generator changes,
# also one of common/. A script that only records the call replaces Python.
printf '#!/bin/sh\nmkdir -p "$4" && echo generate >> "%s/log"\n' "$work" \
  > "$work/python" && chmod +x "$work/python" || exit 1
for part in codesign common xc-sdk-gen xc-unpack; do
  case $part in
  common) dir=$src/common ;;
  *) dir=$src/$part/tests ;;
  esac
  generate() {
    runFake -C "$dir" PYTHON="$work/python" "$dir/obj/data/.generated"
  }
  generate
  change
  generate
  expectNothing "$part: no change of the test data"
  change
  touch "$src/common/tests/scripts/fixtures/common.py"
  generate
  if grep -qx generate "$log"; then
    echo "ok   $part: test data after a change of common/'s fixtures"
  else
    fail "$part: test data not written after a change of common/'s fixtures"
  fi
done

# make -n in a tree without the libraries and the precompiled header. runMake
# stops the script if make fails.
runFake -C "$src" -n PCH=1 COMMON_LIB_OBJ="$work/dry-obj"
echo "ok   make -n without built libraries"

# The test programs of codesign and xc-project-build and the programs that they test.
# Each one has to be linked again after its library was switched back to one
# that was kept, and after a source was removed from the list.
linkedAgain() {
  for program in $2; do
    if grep -qx "L $program" "$log"; then
      echo "ok   $program: linked again $1"
    else
      fail "$program: not linked again $1"
    fi
  done
}
# buildTests <make arguments>: builds both programs of the tests of $tool.
buildTests() {
  runFake -C "$src/$tool/tests" ENABLE_OPENSSL=1 "$@" \
    "$src/$tool/tests/obj/unit-tests" "$src/$tool/tests/obj/$tool"
}
for tool in codesign xc-project-build; do
  programs="$tool/tests/obj/unit-tests $tool/tests/obj/$tool"
  buildTests
  change
  buildTests
  expectNothing "$tool/tests: no change"
  # codesign compiles everything again with another default backend.
  if [ "$tool" = xc-project-build ]; then
    change
    buildTests CRYPTO=builtin
    change
    buildTests
    linkedAgain "after going back to a kept library" "$programs"
  fi
  change
  # Remove the first source of the list.
  awk '!done && /^  [^ ]*\.cpp \\$/ { done = 1; next } { print }' \
    "$src/$tool/sources.mk" > "$work/sources.mk" &&
    cp "$work/sources.mk" "$src/$tool/sources.mk"
  buildTests
  linkedAgain "after a source was removed" "$programs"
done

# The fuzz targets: compiled again if the compiler or its flags change, and
# linked again after their crypto library was switched back.
mkdir -p "$src/common/fuzz/obj/pki" &&
  : > "$src/common/fuzz/obj/pki/developer-id-installer-identity.pem" || exit 1
for part in codesign common pkgutil xc-sdk-gen xc-unpack xc-project-build; do
  runFuzz() { runFake -C "$src/$part/fuzz" "$@"; }
  # Libraries of another part with the same flags would not be counted.
  echo "first version for $part" > "$work/version"
  runFuzz
  objects=$(count)
  change
  runFuzz
  expectNothing "$part/fuzz: no change"
  change
  echo "version for $part" > "$work/version"
  runFuzz
  number=$(count)
  if [ "$number" = "$objects" ]; then
    echo "ok   $part/fuzz: another compiler ($number files)"
  else
    fail "$part/fuzz: another compiler: compiled $number of $objects"
  fi
  change
  runFuzz SANITIZE=address
  number=$(count)
  if [ "$number" = "$objects" ]; then
    echo "ok   $part/fuzz: other flags"
  else
    fail "$part/fuzz: other flags: compiled $number of $objects"
  fi
  case $part in
  codesign|common)
    change
    runFuzz ENABLE_OPENSSL=1
    change
    runFuzz ENABLE_OPENSSL=1 CRYPTO=builtin
    change
    runFuzz ENABLE_OPENSSL=1
    if grep -q "^L .*fuzz-" "$log"; then
      echo "ok   $part/fuzz: linked again after going back to a kept library"
    else
      fail "$part/fuzz: not linked again after going back to a kept library"
    fi ;;
  esac
done

# make clean asks neither the compiler nor the system and leaves no output of
# the builds above. The stubs record their calls.
mkdir -p "$work/asked" || exit 1
for name in cxx pkg-config cksum; do
  printf '#!/bin/sh\necho %s >> "%s/asked.log"\n' "$name" "$work" \
    > "$work/asked/$name" && chmod +x "$work/asked/$name" || exit 1
done
for dir in "" /codesign /csreq /common /xc-unpack/tests /pkgutil/fuzz; do
  rm -f "$work/asked.log"
  env -i PATH="$work/asked:$PATH" HOME="$HOME" LC_ALL=C \
    "$gnuMake" -C "$src$dir" CXX="$work/asked/cxx" clean > "$out" 2>&1 ||
    fail "make clean in ${dir:-/}"
  if [ -e "$work/asked.log" ]; then
    fail "make clean in ${dir:-/} ran: $(sort -u "$work/asked.log" | tr '\n' ' ')"
  else
    echo "ok   make clean in ${dir:-/} asks nothing"
  fi
done
left=
for tool in $tools; do
  for file in "$tool/obj" "$tool/$tool"; do
    [ ! -e "$src/$file" ] || left="$left $file"
  done
done
[ ! -e "$src/common/obj" ] || left="$left common/obj"
if [ -z "$left" ]; then
  echo "ok   make clean leaves nothing"
else
  fail "make clean left$left"
fi

# make -j install in the clean tree builds everything and installs all tools.
# The bin directory does not exist yet. ditto and ibtool are left out on macOS.
dest=$work/dest
installed="$tools xcodebuild"
case $(uname -s) in
  Darwin)
    installed=${installed% ditto xcodebuild}\ xcodebuild
    installed=$(printf '%s\n' "$installed" | sed 's/ ibtool / /')
    ;;
esac
runFake -C "$src" install DESTDIR="$dest" PREFIX=/pre
missing=
for tool in $installed; do
  [ -f "$dest/pre/bin/$tool" ] || missing="$missing $tool"
done
if [ -z "$missing" ]; then
  echo "ok   make -j install in a clean tree"
else
  fail "make -j install in a clean tree: not installed:$missing"
fi
runFake -C "$src" install DESTDIR="$dest" PREFIX=/pre
expectNothing "make install again"
runFake -C "$src" all install DESTDIR="$dest" PREFIX=/pre
expectNothing "make all install"
runFake -C "$src/csreq" install DESTDIR="$work/dest-csreq"
if [ -f "$work/dest-csreq/usr/local/bin/csreq" ]; then
  echo "ok   make install in csreq/"
else
  fail "make install in csreq/"
fi

if [ "$failures" != 0 ]; then
  echo "check-incremental.sh: $failures failed"
  exit 1
fi
echo "check-incremental.sh: all passed"
