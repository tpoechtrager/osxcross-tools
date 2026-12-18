# AGENTS.md

Rules for AI agents working on xc-sdk-gen.

- The rules of OSXCross apply: its `AGENTS.md` (commits, testing, reporting) and `CLAUDE.md`
  (wording of comments, docs and commit messages).
- Code follows [../codesign/CODING_STYLE.md](../codesign/CODING_STYLE.md); run
  `./check_coding_style.sh` before a commit. It also checks the layers below.
- Every commit builds and passes `tests/run.sh`, and brings the tests of what it adds. Keep
  commits small and on one topic. Subject: `[xc-sdk-gen] <area>: <Imperative summary>`, such as
  `[xc-sdk-gen] compress: Add a zlib decoder`. A `Testing:` section lists only what was run.
- Expected values in tests come from independent references (Python's `zlib`, `lzma` and
  `tarfile`, `bsdtar`, `cpio`, `xz`, hand-made vectors), never from the output of the code under
  test.
- No dependencies except liblzma (`third_party/xz/`), libdeflate (`third_party/libdeflate/`) and
  libbz2 (`third_party/bzip2/`). Only `src/compress/xz.cpp` includes `lzma.h`, only
  `src/compress/gzip.cpp` and `src/compress/zlib.cpp` include `libdeflate.h`, and only
  `src/image/udif.cpp` includes `bzlib.h`. No `#ifdef` for an operating system outside of `../common/platform/`.
- Layers: `src/compress/`, `src/archive/` and `src/image/` include only `common/`, the standard
  library and the layers below them (`archive` may use `compress`, `image` both). They know
  nothing of `src/sdk/`, `src/extract/` or `src/program/`, and their tests do not either. This
  keeps `git mv` into `../common/` possible.
- Format code reads its input through `archive::Source` (offset and size, no file handle) and
  writes through `compress::Sink`, so that the tests use memory and the tool uses files.
- Byte order: read and write every format byte by byte (`common/util/bytes.h`), never by casting
  a pointer.
- Memory depends on `-j`, never on the size of an input or an SDK. The index is the exception
  that is meant: a few words for each chunk, and for each hard-linked SDK file a few words.
- The cpio archive of an `.xip` has the data of a hard-linked file only with its first link in
  the stream; see README.md. Nothing may use the data of another link.
- The Apple Archive of an `.aea` has no times and every hard link has its data; its records are
  sorted by path, which the first pass uses and checks (`src/extract/aea-index.cpp`). A segment
  is checked by its SHA-256 whenever it is decoded.
- Never push and do not add a remote. No `Co-Authored-By` or other AI attribution in commits.
- `../common/` is shared with codesign and xcodebuild. Do not change it from this tool's
  branch.
