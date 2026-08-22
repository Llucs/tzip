# TZIP — Complete Rules Summary

This document consolidates every rule that governs the TZIP project. It merges the
repository's rule files (`AGENTS.md`, `CONTRIBUTING.md`, `TESTING.md`, `ROADMAP.md`)
with the project rules established by Llucs during development. `AGENTS.md` is the
single source of truth when rules conflict; this file is a readable digest.

## 1. Hard rules (AGENTS.md — non-negotiable)

1. **No simulators, no mocks, no placeholders.** The project ships fully functional
   and pre-tested. Stubs, `TODO`s, fake data, and half-finished features are forbidden;
   incomplete work must be marked experimental in `ROADMAP.md` with a clear note.
2. **Zero external dependencies.** Only the C++ standard library (C++26 or newer) and
   platform system headers are allowed. No third-party crates, packages, or vendored
   libraries. Capabilities that need an external library are either implemented from
   scratch or deferred to `ROADMAP.md`.
3. **English only.** All code, identifiers, comments, CLI output, tests, and
   documentation are in English. Communication with the human user may be in
   Portuguese; the repository itself stays English.
4. **Credits stay with Llucs.** Authorship and copyright are never added, altered, or
   diluted. New code is written on behalf of the project and remains copyrighted by
   Llucs under the BSD 2-Clause License.
5. **The wire format is sacred.** The on-disk layout of `.tzip` archives and `.tzc`
   streams must never change in a way that breaks existing readers. Format extensions
   require a version bump and must ship a reader path for the old layout. A published
   method code or block type is never reused after removal.
6. **Every module keeps its job.** `detail/` is internal and unstable; `tzip.hpp` is
   the only stable public API. Modules stay under roughly one thousand lines; prefer
   a new `detail/` module over inflating an existing one.
7. **No warnings.** Build with `-Wall -Wextra -Wpedantic` (treated as `-Werror`);
   new warnings block the change. Formatting follows the repository's `.clang-format`.

## 2. Project-level rules (established by Llucs during development)

1. **C++26 throughout.** The entire project must be written in C++26 — a deliberate
   policy. No fallbacks to older standards were introduced.
2. **No invented bugs.** Changes are improvements, never regressions. Every bug found
   and fixed must be real and evidenced (reproducer, test case, or validated report);
   nothing may be "fixed" without a reproducible case.
3. **Production quality only.** Code must be final and production-ready: no
   placeholders, no partial implementations delivered as finished, no untested paths.
4. **Zero warnings, zero errors.** Builds must be completely clean in both Release
   and sanitizer configurations.
5. **Full validation before any delivery.** Every release requires: the complete test
   suite, ASan + UBSan builds, fuzzing with rejection of all mutants (zero crashes,
   zero hangs), and compatibility checks in both directions.
6. **Honest benchmarks.** Comparisons against competitors (LZ4, zstd, ZIP) must be
   run under identical conditions (same hardware, same file, same thread count, same
   metrics: throughput, ratio, CPU%, memory) and reported honestly, including where
   TZIP loses.
7. **Backward compatibility as a permanent rule.** New readers must read all old
   archives and streams; old readers must reject new format elements with an explicit,
   typed error (never silently misdecode). This rule was added to "all places" as a
   standing project policy.
8. **Dead code must be eliminated.** Unused functions, unused tests, and obsolete
   helpers are removed, not preserved.
9. **The amalgamated header must never drift.** `tzip_single.hpp` is regenerated
   automatically whenever the project changes; it is included in every release
   package (rule: "always regenerate when you touch tzip"). The single-file
   build MUST carry the complete C binding — both `tzip_c.h` (declarations)
   and `tzip_c.cpp` (implementation), inlined by the generator's automatic
   discovery of every `<name>.h` + `<name>.cpp` pair (`--with-c-binding`); a
   regression test fails the build if `extern "C"` or the implementation
   marker ever goes missing from it. Defining
   `TZIP_SINGLE_HH_PROVIDES_BINDINGS` when compiling the single file yields
   the whole library (core + C layer) from one translation unit — the
   "everything in one file" promise is structural, verified by CI, never manual.
10. **Release packaging discipline.** Every version ships as a clean zip package
    (`tzip-X.Y.Z.zip`) without build artifacts or binários, validated by extracting
    it in an external directory and running the full suite as an outside user would.
11. **Versioning consistency.** `detail/version.hpp`, `CMakeLists.txt`, the CLI
    `--version` output, `README.md`, and `CHANGELOG.md` always show the same, current
    version.
12. **Compatibility between versions is always maintained** (explicit user rule,
    mirrored in hard rule 5).
13. **The project is completely C++26** — confirmed as a deliberate identity
    decision; the C++20 portability suggestion was declined in favor of the C++26
    rule.
14. **Version history archiving.** Whenever a new version is released, the previous
    version's package and release report are moved into a `history/` directory in the
    repository, following the standard layout (`history/tzip-X.Y.Z.zip`,
    `history/RELEASE_X.Y.Z_REPORT.md`). The current release lives at the root; the
    history directory keeps every past release findable and the root clean.

## 3. Coding standards (AGENTS.md / CONTRIBUTING.md)

- Errors propagate with `std::expected`/`std::unexpected`, the project's
  `result<T>` alias, and the `error_code` enum. **No exceptions.**
- `std::span` for views, `std::byte` for raw bytes, `std::print` for output,
  concepts where they clarify contracts, `consteval`/`constexpr` for compile-time work.
- Little-endian wire fields are read and written exclusively through `detail/le.hpp`
  (`load_u32`/`store_u32`). Never use casts or pointer tricks on binary fields.
- Wire integer sizes are explicit: 32-bit for block sizes and CRCs, 64-bit for
  archive offsets. Never silently truncate a `uint64_t` offset to `uint32_t`.
- Bit accounting is exact: the decoder terminates on the precise bit where the
  encoder finished. Losing a single bit in a roundtrip is a blocking defect.
- No global mutable state. Headers are header-clean (multiple-inclusion safe), and
  everything lives in `namespace tzip`.
- `tzip.hpp` stays free of implementation details: it re-exports the API and nothing
  more.
- Concurrency uses the in-tree `detail/thread_pool.hpp` (zero-dependency
  `std::thread`/`std::jthread` pool). Parallelism is per-operation via
  `compress_settings::parallelism` and never changes the wire format.

## 4. Testing discipline (AGENTS.md / TESTING.md)

1. A change is only done when the **whole suite is green** (currently 61/61). Never
   report "tests pass" without having run the suite.
2. New behavior gets new tests in the test files (`tzip_tests.cpp`, `tests_new.cpp`,
   `tests_utf8.cpp`, `tests_dict.cpp`) using the `RUN(name)`/`CHECK(expr)` harness.
   Typed error paths assert specific `tzip::error_code` values, never generic
   failure.
3. Verify on both toolchains: **GCC 14 with `-std=gnu++26`** (CMake) and
   **Clang 18 with `-stdlib=libc++`** (hand compile).
4. Roundtrip checks compare original bytes against decompressed bytes with
   `memcmp` — not length comparisons, not CRC-only checks.
5. Coverage must not regress (see `TESTING.md`, `lcov`). Keep `detail/*` modules
   above 85% line coverage, with `crc32`, `error`, `hash`, `le`, and `bits` at 100%.
6. Codec changes get fuzzer-thinking negative tests: truncated streams, bit-level
   corruption, swapped headers, oversized length/distance codes. At least one
   negative-path test per codec change.
7. Sanitizer validation: the suite must pass under both AddressSanitizer and
   UndefinedBehaviorSanitizer builds.
8. Fuzzing: a dedicated harness (`tzip_fuzz.cpp`) mutates streams, archives, and
   blobs; a release requires that all mutants are rejected with typed errors and
   that there are zero crashes or hangs.
9. External-package test: before delivery, the zip is extracted elsewhere and the
   full suite plus a clean build are run as an external user would.

## 5. Versioning and release rules

- Versions follow `major.minor.patch`. Bump `detail/version.hpp`
  (`k_version_string` etc.) and mirror it in `CMakeLists.txt` at every release.
- The archive `version` field is `(major << 16) | minor`; the reader caps supported
  versions at the current release, so a version bump updates the reader guard
  together with the writer.
- Wire-format changes bump the **minor** version and keep the old reader path;
  pure code improvements or bug fixes are a **patch** bump.
- Update `CHANGELOG.md` with the new section and keep `ROADMAP.md` in sync.
- Each release ships a report (`RELEASE_X.Y.Z_REPORT.md`), a benchmark comparison
  against the reference competitors (`BENCHMARK_LZ4_COMPARISON.md`), the
  amalgamated `tzip_single.hpp`, and the clean zip package.

## 6. Agent workflow (how any change must be made)

1. Read `AGENTS.md`, `CONTRIBUTING.md`, `TESTING.md`, and `ROADMAP.md` before
   touching code.
2. Announce a plan: what will change and which tests will verify it.
3. Implement, keeping the hard rules above.
4. Build and run the full suite on both toolchains, including ASan/UBSan.
5. Update tests, `CHANGELOG.md`, and (when relevant) `README.md` and `ROADMAP.md` in
   the same commit as the code.
6. Format with `clang-format`, confirm zero warnings, regenerate
   `tzip_single.hpp`.
7. Never mark a task finished while any test is red, any warning exists, or any rule
   of this file is violated.

## 7. What not to do (AGENTS.md)

- Do not optimize for size at the cost of readability unless a benchmark proves the
  bottleneck.
- Do not add features that exist only to make the README look bigger.
- Do not rewrite the codec because it "feels old" — the codec is the product.
- Do not touch `version.hpp` constants, block type codes, or CRC computations
  without running the full suite immediately afterward.
- Do not assume the reader accepts what the writer produces; always verify both
  directions.
- Do not deliver a partial version as a finished one.

## 8. Project identity (from AGENTS.md)

TZIP is a modern archive format and lossless compression library written by **Llucs**,
released under the BSD 2-Clause License. The codec (`tzc`) and the archive format are
both proprietary to this project; the only external contract is the public header
`tzip.hpp`. Every change must preserve the README identity: *integrity and data
recovery as first-class features*. Any change that trades correctness or
recoverability for speed or size must be rejected or made strictly optional behind a
flag.
