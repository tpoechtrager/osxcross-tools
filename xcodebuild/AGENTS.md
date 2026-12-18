# AGENTS.md

Rules for AI agents working on osxcross-xcodebuild.

- The rules of OSXCross apply: its `AGENTS.md` (commits, testing, reporting) and `CLAUDE.md`
  (wording of comments, docs and commit messages).
- Code follows [CODING_STYLE.md](CODING_STYLE.md); run `./check_coding_style.sh` before a
  commit.
- Every commit builds and passes `tests/run.sh`, and brings the tests of what it adds. Keep
  commits small and on one topic. Subject: `<area>: <Imperative summary>`, such as
  `settings: Expand $(inherited) in conditional settings`. A `Testing:` section lists only what
  was run.
- Expected values in tests come from Apple's `xcodebuild` (measured on a Mac) or from the formats
  as Apple documents them, never from this tool's own output.
- Never copy Apple's files into the repository: no `.xcspec` files, templates, projects that
  Xcode generated, or other content of Xcode. Test projects are written by hand. Measured
  output of Apple's `xcodebuild` stays outside of the repository; `tests/scripts/` compares
  with it.
- Never push and do not add a remote. No `Co-Authored-By` or other AI attribution in commits.
- `../common/` holds the code that xcodebuild shares with the other tools (plist, json, xml, hmap,
  platform (`process.h`), util (bytes, text, file) and `crypto/` with md5).
  Change it there, never in a copy, and run `make -C ../common check` and the tests of the tools.
