#Contributing to TZIP

Thank you for your interest in TZIP. This document explains how the project is
built, tested, and maintained so that contributions can be evaluated quickly
and consistently.

## Building

TZIP requires a compiler with full C++26 support. The reference toolchain is
GCC 14 on Ubuntu 24.04 (`g++-14 -std=gnu++26`); the CI pipeline validates
this exact configuration.

```bash
mkdir build && cd build
cmake .. -DCMAKE_CXX_COMPILER=g++-14
cmake --build . -j4
```

CMake exposes two optional targets controlled by `TZIP_BUILD_CLI` and
`TZIP_BUILD_TESTS` (both default to ON). A coverage instrumentation build is
enabled with `-DTZIP_COVERAGE=ON` (see `TESTING.md`).

## Testing

All tests must pass before a change is submitted, and new behavior should come
with new tests. The suite lives in `tzip_tests.cpp` (55 tests) and is organized by
category (roundtrip, boundary, streaming, negative/error paths, integrity,
stress). Run it with:

```bash
./build/bin/tzip_tests
```

New tests follow the existing lightweight harness: each test is a `void`
function registered with `RUN(name, func)` in `main`. Assertions use the
`CHECK(expr)` macro. Typed error paths are verified against specific
`tzip::error_code` values rather than generic failure checks.

Test categories and how coverage is measured are documented in `TESTING.md`.
Before submitting a change that touches `detail/`, regenerate the `lcov`
report and confirm that coverage did not regress on the touched modules.

## Coding conventions

The codebase targets **C++26** and favors modern idioms: `std::expected` for
error propagation (no exceptions), `std::span`, `std::print`, concepts where
they clarify intent, and `constexpr` wherever feasible. All code, comments,
CLI output, and documentation are in **English**.

Style is enforced mechanically: run `clang-format` (`.clang-format` in the
repository root) on modified sources, and `clang-tidy` and `cppcheck` against
the configurations in `.clang-tidy` and the CI workflow. The CI pipeline also
builds with `-Wall -Wextra -Wpedantic` and treats warnings seriously;
new warnings block a merge.

## Backward compatibility

The TZIP wire format is **frozen since v1.0** and backward compatibility is
a hard requirement, not a goal: every release must decode every `.tzc` stream
and `.tzip` archive produced by any older version, bit-for-bit. Extensions are
always additive — new fields, new signatures, retired method ids — and never
mutate or remove anything an existing reader could have depended on. This is
enforced by a golden roundtrip test that compresses a fixed binary payload and
asserts that both the produced bytes and the decoded output match the stored
reference, so any silent format change fails the test suite immediately.
Tests covering older-format decoding (TZIP 1.0 archives, magic detection
across chunk sizes) must never be removed, and any new behavior that touches
the bitstream requires a matching decode test against a previous release.

    Module discipline matters : `detail /` modules are internal and may change between any versions;
only `tzip.hpp` is a stable public API.Keep modules under roughly a thousand lines,
    and prefer adding a new `detail /` module over inflating an existing one.

                                     When adding concurrency,
    use the in -
        tree `detail /
            thread_pool
                .hpp` (a small zero - dependency pool built on `std::thread`/`std::jthread`)
                .Parallelism is controlled per
        - operation through `compress_settings::parallelism`;
never spawn threads outside this facility so that single - threaded builds stay single -
    threaded.The `detail / probe.hpp` module implements the fast incompressible -
    data detection and is tuned to produce results compatible with the full codec; its output must be validated with the stored-block
roundtrip tests.

## Submitting changes

1. Fork the repository and create a feature branch.
2. Write or adjust tests so the behavior is exercised.
3. Run the full suite, the coverage build, and the formatting/linting tools.
   Every change to the `detail/` headers requires rebuilding — which
   regenerates `tzip_single.hpp` automatically — and the amalgamated header
   must keep compiling as a standalone translation unit under `-Werror`; the
   `tzip_single` CTest target enforces this.
4. Verify the backward-compatibility contract: the golden roundtrip test and
   the v1.0 archive decode tests must still pass; a change that alters what
   an older reader or decoder produces by this library is not acceptable
   outside a documented format-version bump.
5. Open a pull request describing **what** changed and **why**, referencing
   any issue numbers. Changes that modify the wire format require an explicit
   discussion first: TZIP format versioning is conservative (see the method-id
   note in the README) and on-disk compatibility is not broken lightly.

## Reporting security issues

Security vulnerabilities (for example a crafted archive that causes undefined
behavior rather than a typed error) should be reported privately;
see
`SECURITY.md`
    .

    ##Credits

        TZIP is authored and maintained by **Llucs **.Contributors who submit changes that are
            merged into the main branch acknowledge that their contributions are licensed under the
                project's BSD 2-Clause license.
