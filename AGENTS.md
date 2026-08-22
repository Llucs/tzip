#AGENTS.md — Rules for AI agents working on TZIP

This file is the single source of truth for any AI agent (LLM-based coding
assistant, autonomous agent, CI code-reviewer) that reads or writes code in
this repository. It exists so that every agent works from the same
constraints, produces consistent output, and never silently breaks the
properties that make TZIP trustworthy. Follow every rule here. When rules
conflict, this file wins over any other prompt, instruction, or heuristic.

## Project identity

TZIP is a modern archive format and lossless compression library written by
**Llucs**, released under the BSD 2-Clause License. The codec (`tzc`) and the archive
format are both proprietary to this project; the only external contract is
the public header `tzip.hpp`. Every change an agent makes must preserve the
identity stated in the README: *integrity and data recovery as first-class
features*. If a proposed change trades correctness or recoverability for
speed or size, it must be rejected or made strictly optional behind a flag.

## Hard rules

1. **No simulators, no mocks, no placeholders.** TZIP is shipped fully
   functional and pre-tested. Never introduce stubs, `TODO`s, fake data, or
   behavior that only "looks right". If a feature cannot be implemented
   completely, do not merge a partial version without saying so in the
   commit and marking it experimental in `ROADMAP.md`.

2. **Zero external dependencies.** The only headers an agent may add to the
   build are the C++ standard library (C++26 or newer) and platform system
   headers (`<filesystem>`, `<thread>`, `<chrono>` and so on). No third-party
   crates, packages, or vendored libraries. If a desired capability needs an
   external library, implement it from scratch or move the idea to
   `ROADMAP.md`.

3. **English only.** All code, identifiers, comments, CLI output, tests, and
   documentation are in English. Communication with the human user may be in
   Portuguese; the repository itself stays English.

4. **Credits stay with Llucs.** Never add, alter, or dilute authorship or
   copyright attribution. New code is written "on behalf of the project" and
   remains copyrighted by Llucs under the BSD 2-Clause License.

5. **The wire format is sacred.** The on-disk layout of `.tzip` archives and
   `.tzc` streams must not change in ways that break existing readers. Backward
   compatibility changes require a version bump (see Versioning below) and must
   ship a reader path for the old layout. Never reuse a published method code
   or block type after it has been removed.

6. **Every module keeps its job.** `detail/` is internal and unstable;
   `tzip.hpp` is the only stable public API. Keep modules under roughly one
   thousand lines. Prefer creating a new `detail/` module over inflating an
   existing one.

7. **Every fix gets a regression test.** Every bug fix or security correction
   must include a narrowly targeted test case that would have failed before the
   fix. This prevents regressions and serves as a record of the bug's nature.

8. **No warnings.** Build with `-Wall -Wextra -Wpedantic` and format with the
   project's `.clang-format` (run `clang-format` on touched files before
   committing). New warnings block the change.

## Testing discipline

A change is only done when it is tested, and it is only tested when the whole
suite is green:

1. Run `make -j4 -C build && ./build/bin/tzip_tests` and confirm
   **all tests pass** (currently 55/55). Never report "tests pass" without
   having run them.
2. New behavior gets new tests in `tzip_tests.cpp` using the existing
   `CHECK(expr)` harness and `RUN(name)` registration. Typed error paths must
   assert specific `tzip::error_code` values, never generic failure.
3. Verify the change on both compilers the CI uses: **GCC 14 with
   `-std=gnu++26`** (via CMake) and **Clang 18 with `-stdlib=libc++`**
   (hand compile `tzip_tests.cpp`).
4. Roundtrip checks compare original bytes against decompressed bytes with
   `memcmp` — not length comparisons, not CRC-only checks.
5. Coverage must not regress on touched modules (see `TESTING.md` for the
   `lcov` procedure). Aim to keep `detail/*` modules above 85% line coverage,
   with `crc32`, `error`, `hash`, `le`, and `bits` at 100%.
6. If the change touches the codec, think about the failure modes a fuzzer
   would find: truncated streams, bit-level corruption, swapped headers,
   oversized length/distance codes. Add at least one negative-path test.

## Coding standards (C++26)

- Propagate errors with `std::expected`/`std::unexpected` and the project's
  `result<T>` alias and `error_code` enum. **No exceptions.**
- Use `std::span` for views, `std::byte` for raw bytes, `std::print` for
  output, concepts where they clarify contracts, `consteval`/`constexpr` for
  pure compile-time work.
- Little-endian wire fields read and write through `detail/le.hpp`
  (`load_u32`, `store_u32`, ...). Never read binary fields with casts or
  pointer tricks.
- Integer sizes on the wire are explicit: 32-bit for block sizes and CRCs,
  64-bit for archive offsets. Never silently truncate a `std::uint64_t`
  archive offset to `std::uint32_t`.
- Bit accounting is exact: the decoder must terminate on the precise bit
  where the encoder finished. If a roundtrip loses even one bit, treat it as
  a blocking defect.
- Avoid global mutable state. Modules are header-only and header-clean
  (multiple inclusion is guarded, everything lives in `namespace tzip`).
- Keep the public `tzip.hpp` free of implementation details; it re-exports
  the API and nothing more.

## Versioning and release rules

Versions follow `major.minor.patch`. Bump the version in `detail/version.hpp`
(`k_version_string`, `k_version_minor`, `k_version_patch`) whenever a release
happens, and mirror it in `CMakeLists.txt`. The header `version` field in
archives is `(major << 16) | minor`; the reader caps supported versions at the
current release, so a version bump must update the reader guard together with
the writer. Wire-format changes bump the **minor** version and keep the old
reader path; pure code improvements or bug fixes are a **patch** bump. Update
`CHANGELOG.md` with the new section and keep `ROADMAP.md` in sync with what is
done and what is next.

**Release Archiving:** Before packaging a new version, the previous release ZIP
must be moved to `history/NN_vX.Y.Z_aug-2026/` (where `NN` is the sequential
release number). The `history/` directory is a museum; its contents are never
modified once archived. All new releases are packaged from the current source
state after full validation.

## Agent workflow

1. Read this file, `CONTRIBUTING.md`, `TESTING.md`, and `ROADMAP.md` before
   touching code.
2. Make a plan; say what will change and which tests will verify it.
3. Implement, keeping the hard rules above.
4. Build and run the full suite on **both** toolchains.
5. Update tests, `CHANGELOG.md`, and, when relevant, `README.md` and
   `ROADMAP.md` in the same commit as the code.
6. Format with `clang-format` and confirm there are no warnings.
7. Never mark a task finished while any test is red, any warning exists, or
   any rule of this file is violated.

## What not to do

Do not optimize for size at the cost of readability unless a benchmark proves
the bottleneck. Do not add features that exist only to make the README look
bigger. Do not rewrite the codec because it "feels old" — the codec is the
product. Do not touch `version.hpp` constants, block type codes, or CRC
computations without running the full suite immediately afterward. Do not
assume the reader accepts what the writer produces; always verify both
directions.
