# The names of OPTLIBS (see build-optlibs.sh), in build order. Sourced by build-optlibs.sh and build-all.sh.
OPT_ALL="iconv ncurses edit bz2 lzma expat ffi sqlite3 xml2 curl foundation"

# optlib_list <value of OPTLIBS>: print the selected names in build order, with what they need.
optlib_list() {
  local want=" " n out=
  for n in $(echo "$1" | tr ',' ' '); do
    case " all $OPT_ALL " in
      *" $n "*) want="$want$n " ;;
      *)
        echo "build.sh: unknown library '$n' in OPTLIBS (all, $OPT_ALL)" >&2
        return 1
        ;;
    esac
  done
  case "$want" in *" all "*) want=" $OPT_ALL " ;; esac
  case "$want" in *" edit "*) want="$want ncurses " ;; esac
  for n in $OPT_ALL; do
    case "$want" in *" $n "*) out="$out $n" ;; esac
  done
  echo "$out"
}

# The stub of the SDK that a library stands in for.
optlib_stub() {
  case $1 in
    iconv) echo libiconv.2 ;;
    ncurses) echo libncurses.5.4 ;;
    edit) echo libedit.3 ;;
    bz2) echo libbz2.1.0 ;;
    lzma) echo liblzma.5 ;;
    expat) echo libexpat.1 ;;
    ffi) echo libffi ;;
    sqlite3) echo libsqlite3 ;;
    xml2) echo libxml2.2 ;;
    curl) echo libcurl.4 ;;
  esac
}
