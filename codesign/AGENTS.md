# AGENTS.md

Rules for AI agents working on osxcross-codesign.

- The rules of OSXCross apply: its `AGENTS.md` (commits, testing, reporting) and `CLAUDE.md`
  (wording of comments, docs and commit messages).
- Code follows [CODING_STYLE.md](CODING_STYLE.md); run `./check_coding_style.sh` before a
  commit.
- Every commit builds and passes `tests/run.sh`, and brings the tests of what it adds. Keep
  commits small and on one topic. Subject: `<area>: <Imperative summary>`, such as
  `macho: Read the load commands of a slice`. A `Testing:` section lists only what was run.
- Expected values in tests come from independent references, never from codesign's own output
  (see [tests/README.md](tests/README.md)).
- Only `common/crypto/` uses a crypto library; nothing outside of it has `#ifdef` for a backend.
- Do not read or copy the source code of ldid (AGPL). Apple's `libsecurity_codesigning` (APSL)
  may be read to learn the behavior, not copied.
- Never push and do not add a remote. No `Co-Authored-By` or other AI attribution in commits.
- `../common/` holds the code that codesign and the other tools share (plist, platform, util, crypto,
  the signature format in `common/codesign/`: blob, signature, requirements). Change it there, never in
  a copy, and run `make -C ../common check` and the tests of the tools. What codesign chooses (option
  spellings, which CodeDirectory is shown, the signing flow) stays in `src/`.
