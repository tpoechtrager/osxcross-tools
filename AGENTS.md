# Rules for AI agents working on osxcross-tools

Follow [CODING_STYLE.md](CODING_STYLE.md) throughout this repository, including the  
[independence rule for the test framework](CODING_STYLE.md#tests-and-fuzzing).

`macho-run/` is separate. It uses nothing from `common/` or `test-framework/`, except to build a  
checksum tool on a system that has none, and nothing there uses it. The checks below do not apply  
to it. Its loader and helper follow CODING_STYLE.md with the differences in its  
[macho-run section](CODING_STYLE.md#macho-run), checked by `macho-run/check_coding_style.sh`; in  
the runtime and `src/lto-bridge/`, follow the style of the surrounding code. Start commit subjects  
with `[macho-run]`, and run `make check` in `macho-run/`. The rules for commits and writing apply  
there too.

## Working rules

- Ask for confirmation before destructive actions or actions that affect others. Inspect the  
  target before deleting it.
- Leave other people's checkouts and worktrees alone. Keep temporary files, plans and drafts  
  outside the repository.
- Never push or add a remote.

## Checks and reporting

- Run `tests/run.sh` inside each affected tool's directory. See  
  [Checks and commits](CODING_STYLE.md#checks-and-commits) for the full suite, including the test  
  framework, and the style checks before committing.
- Inspect the output or generated files to confirm the change took effect. A zero exit status  
  alone cannot tell you whether the test exercised the change.
- Report what you built and ran, the results, any failures and what you left untested. Distinguish  
  measurements from inferences. Correct mistakes as soon as you discover them.
- Test with current Clang and GCC. If a change could affect older compilers, also check the  
  [older versions](CODING_STYLE.md#language-and-platforms). For GCC 4.9.4, set `GCC_BIN` to the  
  directory containing its compilers. Run this from the root of a copy of the repository outside  
  the working checkout.

```sh
make CXX="$GCC_BIN/g++" CC="$GCC_BIN/gcc" SANITIZE= check
```

## Commits and pull requests

- Never commit on your own initiative. Even when asked to commit, first show the complete message  
  and the list of files in chat. Ask for approval and commit only after the user agrees. If the  
  patch, file list or message changes, show the revised proposal and get approval again.
- Stage only your own changes. Leave unrelated files and staged changes alone.
- Keep each commit small and on one topic. It must build, include tests for what it adds and pass  
  the affected suites. Put changes to `common/` in separate `[common]` commits.
- Write a short, specific subject in the [repository format](CODING_STYLE.md#checks-and-commits).  
  Wrap the body at about 72 columns. Explain the cause, the fix and any side effects or limits.
- In `Testing:`, list only builds and checks you actually ran, with results and relevant versions  
  and platforms. State explicitly what you did not test.
- Use `Fixes #N` to close an issue or `Refs #N` to refer to it. Omit `Co-Authored-By` and all  
  other AI attribution from commits.
- Preserve both the original author date and the original committer date when amending, fixing up  
  or rebasing a commit.
- Keep pull requests proportional to the change. Explain what changed, why it matters and how you  
  verified it. Skip boilerplate and avoid retelling the diff.

## Writing style

Use plain English in comments, documentation, logs, commits, pull requests and chat. Follow the  
[comment and API documentation rules](CODING_STYLE.md#comments) in source files.

- Lead with the information the reader needs. Use familiar words, concrete verbs and consistent  
  technical terms. Split dense sentences. Keep relevant details, limits and uncertainty.
- Describe behavior directly. Avoid promotional adjectives, invented jargon, formulaic contrasts  
  and forced emphasis. Use ordinary punctuation. Never use em dashes.
- Use sentence case for headings. Add headings, lists and emphasis only where they help readers  
  find information. Cut preambles, praise, rhetorical questions and repetition.
- Keep documentation current when user-visible behavior changes. Explain unfamiliar terms before  
  using them. Give prerequisites, working commands, expected results and limitations. Support  
  claims about compatibility, speed, security and coverage with evidence.
- Answer questions directly. Keep progress updates short and specific about findings, errors and  
  blockers. Skip routine steps, canned replies and unnecessary recaps.
- Before finishing, check the facts and punctuation. Simplify dense wording and remove text that  
  adds no information.

## Documentation

### Main README layout

1. Start with the project name and a short introduction. Say what the tool does and which hosts,  
   inputs or targets matter to a first-time user. Give major compatibility facts their own  
   paragraph or list.
2. Add `## Contents` after the introduction. Use a flat bulleted list of links to the main  
   `##` sections, in page order. Leave a blank line before the first section. Skip the horizontal  
   rule.
3. Use headings for the jobs readers come to do, such as `Inspecting an archive` and  
   `Extracting files`. Put prerequisites and warnings beside the command they affect. Show a  
   working example early, and describe output only when it helps the reader check the result.
4. Near the end, add `## Documentation` with a two-column table headed `Guide` and `Covers`.  
   Link each relevant guide and describe what the reader will find there in one short sentence.  
   Group a large set of guides under headings such as `Building`, `Running programs` and  
   `Development`. Finish with `## License`.

The root README introduces the suite, lists its tools in a table with one short sentence per  
tool, and gives the shared build and install commands. Include a copyable Debian and Ubuntu  
package command. Individual tool READMEs focus on usage. A short link to the shared build  
instructions can sit beside the first example. `macho-run` has its own build instructions.  
For `common`, lead with the libraries, their dependencies and how to use them. Follow with where  
to add shared code and how to run tests.

### Guide layout

Give each guide a descriptive title and start with the action or behavior it covers. Use short  
sections in the order the reader needs them. Add a linked contents list when a guide has several  
substantial sections.

Keep complete option tables, format details and platform limits in guides. Put implementation  
details in developer guides and test procedures in the test documentation. Keep guidance in one  
place and link to it where it is needed. Use lowercase filenames with hyphens.

### Markdown and examples

- Use plain English and sentence-case headings. Write directly about the tool. Prefer a short  
  link such as `See [Building](../README.md#building) for build and install commands.` when it  
  answers a practical question. Skip remarks about the README itself and obvious instructions.
- Aim for sentences of medium length, about 10 to 20 words. Split longer ones and put each part on  
  its own line. Join very short sentences that belong together, so that the text does not read  
  like a list of fragments.
- Keep one thought per paragraph. Use a blank line when the topic changes. Use two trailing  
  spaces at a sentence boundary when related statements should appear on consecutive lines.  
  Break a sentence that is longer than about 100 columns the same way. Choose a natural point, such  
  as a comma or a conjunction, that gives lines of similar length. Never leave one or two words  
  alone on a line. Check the rendered page. Leave tables and code blocks unwrapped.
- Use bullets for lists of peers such as supported platforms, modes or architectures. Place  
  the lead-in next to the list it introduces. Use tables when readers compare commands, options  
  or formats. Keep cells short.
- Use inline code for commands, options, environment variables, package names, paths and  
  architecture names such as `arm64` and `x86_64`. Put copyable shell commands in fenced  
  `sh` blocks. In a tool's directory, use `./tool` consistently for the binary built there.
- Check examples, supported platforms and limits against the code. Say which cases were tested  
  when that matters. Use relative links within the repository and check their targets and  
  heading anchors after edits.

## common

Change [shared code](common/README.md) in place. Never maintain a copy in a tool. Run  
`make -C common check` from the root for the shared libraries. After changing them, run the full  
suite to cover all the tools.

Keep format readers, compression, their tests and fuzz targets in `common/`. Read input by offset  
and size through `archive::Source` without passing file handles. Stream output through  
`compress::Sink` so tests can use memory and tools can use files. Follow the  
[layer boundaries](CODING_STYLE.md#layers-and-includes) and  
[byte order rules](CODING_STYLE.md#data-and-errors) for every format.

## codesign

- Do not read or copy ldid source code (AGPL). You may read Apple's `libsecurity_codesigning`  
  (APSL) to learn its behavior. Never copy its code.
- See the [codesign test references](codesign/tests/README.md) for expected values.
- Follow the [crypto backend and signature rules](CODING_STYLE.md#layers-and-includes) when  
  changing option spellings, CodeDirectory selection or the signing flow in `codesign/src/`.

## xc-project-build

- Use measurements from Apple's `xcodebuild` on a Mac or Apple's format documentation for expected  
  values. Keep measured output outside the repository and compare it with the scripts in  
  `xc-project-build/tests/scripts/`.
- Write test projects by hand. Never copy Apple's files into the repository, including `.xcspec`  
  files, templates, projects generated by Xcode or any other Xcode content.

## xc-sdk-gen

- Allow only liblzma, libdeflate and libbz2 as required external libraries, and the
  LZFSE library of Apple as an optional one (`LZFSE=1`, default off), through  
  [common/formats](common/formats/third_party/README.md). Use  
  [common/crypto](common/docs/building.md#variables-of-the-crypto-library) for optional crypto backends.  
  Follow the [platform rules](CODING_STYLE.md#language-and-platforms) for all operating system  
  conditionals.
- Test against Python's `zlib`, `lzma` and `tarfile`, or use `bsdtar`, `cpio`, `xz` or  
  hand-written vectors.
- Bound working memory by `-j` regardless of input or SDK size. Allow a few words per chunk and  
  per hard-linked SDK file in the index. See [memory limits](xc-sdk-gen/docs/implementation.md#memory-and-threads) for  
  temporary file buffers.
- In the [cpio stream of an XIP](xc-sdk-gen/docs/implementation.md#xip), only the first link in  
  archive order carries the file data. Use it for every link in that group. Never read a later  
  link's placeholder as file data.
- In the [Apple Archive inside an AEA](xc-sdk-gen/docs/implementation.md#aea), records  
  have no timestamps and each hard link carries its own data. The  
  [first pass](xc-sdk-gen/src/extract/aea-index.cpp) checks bytewise path order when using it to  
  skip segments. Fall back to a sequential scan if the order fails. Check each segment's SHA-256  
  every time you decode it unless the user specified `--no-verify`.

## xc-unpack

- Keep it thin: it shows, lists, streams and extracts. It never writes archives or images. `x`
  writes into a directory that does not exist or exists, only through `platform::Directory` (one
  name at a time, no path, no link followed). Existing files and links are replaced only with `-f`,
  through a temporary name and a rename; existing directories are entered and never changed,
  links in a path are never followed, and the input is never replaced. Format readers stay in
  `common/formats/`. Open gzip, xz or bzip2 to cpio, pbz streams to cpio or Apple Archive,  
  AEA to Apple Archive, MacBinary to UDIF and UDIF to HFS+. In XAR, open Xcode's pbzx `Content`  
  as cpio and installer members `Payload` and `Scripts` that contain cpio. Other XAR members stay opaque.
- Treat the archive as hostile in `x`: every name is checked, nothing outside the target may
  change, and a test with files outside the target comes with every new check. Do not fold case
  or Unicode in the code; a collision is found by the file system refusing to create the name.
- Keep the columns of `ls` for HFS+ volumes (`xc-sdk-gen/tests/scripts/compare-hfs.py` and
  `fix-extracted.py` parse them). Report what was checked and what was not (see the
  [checks](xc-unpack/docs/checks.md#checks)). Never write "verified" in general.
- Take the expected values of the tests from the model in `xc-unpack/tests/scripts/fixtures/`,
  Python or other tools, not from the output of `xc-unpack`.
