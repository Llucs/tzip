#Testing Guide

This document describes how TZIP is tested, how to reproduce the results,
    and how coverage is measured
            .

        ##Test suite

            The suite lives in `tzip_tests.cpp` (55 tests) and
        uses a small in - tree harness
    : each test is a `void` function registered with `RUN(name, func)`,
    and `CHECK(expr)` reports failures with file and line.

```bash cmake - S.- B build -
        DCMAKE_CXX_COMPILER = g++ - 14 cmake-- build build -
                                  j4./ build / bin /
                                      tzip_tests
```

                                      ## #Test categories

                              | Category | What it exercises | | -- - | -- - |
                              | CRC - 32 correctness | Known IEEE CRC - 32 vector | | Huffman codec
                              | Canonicality,
        Kraft inequality, invalid table rejection,
        15 - bit length - limit repair loop | | Bitstream
            | Roundtrips of the LSB - first bit writer / reader and MSB - first Huffman codes |
            | Codec roundtrips | Empty input,
        single byte, all zeros, repetitive patterns, English - like text,
        random incompressible data | | Block boundaries
            | Exact block - size inputs(0, 1, 256 KiB, multi - block),
        stored - block fallback,
        header CRCs | | Strategies | `k_settings_fast`, `k_settings_normal`, `k_settings_maximum` |
                                                                                     |
                                                                                     Overflow
                                                                                     clamping
                                                                                     |
                                                                                     Length codes
                                                                                     above 258 and
                                                                                 distance codes
                                                                                     above
                                                                                     1 067 008 clamp
                                                                                     to the last
                                                                                     symbol
                                                                                     |
                                                                                     | Streaming API
                                                                                     |
                                                                                     Chunked
                                                                                         compression
                                                                                         /
                                                                                         decompression
    ,
        incomplete - finalization errors, `output()` behavior | | Archives | Multi - file roundtrips
    ,
        header integrity, central index CRC, duplicate entries, entry not found,
        modification - time capture and restore | | Negative / error paths
            | Truncated and corrupted streams,
        corrupt archive signature,
        unsupported version, truncated footer, path traversal on extraction,
        pack failure cleanup | | Repair
            | Per - block CRC audit of a deliberately corrupted archive : good blocks recovered,
        bad block reported | | Incompressible probe
            | Hash - collision sampling across large near - random inputs;
repetitive and zero inputs must never be flagged | | Thread pool |
    Ordered result preservation under concurrent scheduling;
inline fallback with one worker | | Parallel archives |
    Multi - block archive roundtrip written and read with `parallelism =
    4` | | Stress |
    Large multi - block archive(438 KiB text) roundtrip with all CRC layers verified |

    ##Coverage

        The CMake option `TZIP_COVERAGE` instruments the library and the tests with
`gcov`.A full coverage report is produced with `lcov` and rendered by
`genhtml`:

```bash CXX = g++ - 14 cmake - S.- B build_cov - DTZIP_COVERAGE = ON
                   CXX = g++ - 14 cmake-- build build_cov -
                         j4./ build_cov / bin /
                             tzip_tests lcov-- capture-- directory build_cov-- gcov -
                         tool gcov - 14 --output -
                         file coverage.info lcov-- remove
                             coverage.info '/usr/*' '*/tzip_tests.cpp' --output -
                         file coverage_final.info genhtml coverage_final.info-- output -
                         directory coverage_html
```

                         A note on the report : because the public API is header -
                                                only,
                                                          the coverage data is collected from the
                                                              translation unit that includes `tzip
                                                                  .hpp` (`tzip_tests.cpp`)
                                                                  .The `lcov
                                                          -- remove` filter excludes the test file
                                                          itself and system headers,
                                                          leaving only the library modules
                                                                  .The remaining gaps are almost
                                                              entirely inside `<format>`/`<
                                                              print>` template instantiations pulled
                                                              in by `std::println`; every project module (`detail/*.hpp`) is exercised well
above 85 % line coverage, with `crc32`, `error`, `hash`, `le`, and `bits` at
100 %.

## Benchmark datasets

The benchmark numbers quoted in the README were measured against generated
datasets, so they are reproducible:

```bash
python3 scripts/bench_generate.py --output data
./build/bin/tzip pack data/bench.tzip data/*.txt data/*.bin
```

The generator creates `readme_438k.txt` (10 000 generated documentation
lines), `pattern_512k.bin` (repeating 64-byte pattern), `prose_1m.txt`
(English-like generated text), `zeros_1m.bin` (all zeros), and
`random_1m.bin` (uniform random bytes with fixed seed). The random dataset
exercises the stored-block fallback and should *not* compress — an output
smaller than the input there would indicate a bug.

## Beyond the deterministic suite

Fuzzing is the natural complement to the hand-written tests because the
decoder is the attack surface for untrusted input. The suite deliberately
exercises structured negative inputs, but targeted fuzzing is recommended
before trusting TZIP with hostile archives. Two entry points are well suited
as fuzzing targets:

```cpp
// Target 1: raw codec
[[maybe_unused]] void fuzz_tzc(const uint8_t* data, size_t size) {
    auto bytes = std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(data), size);
    (void)tzip::decompress(bytes);   // must return an error, never crash
}

// Target 2: archive reader
[[maybe_unused]] void fuzz_archive(const uint8_t* data, size_t size) {
    auto path = std::filesystem::temp_directory_path() / "fuzz.tzip";
    { std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(data),
                static_cast<std::streamsize>(size)); }
    tzip::archive_reader reader;
    if (reader.open(path)) {
        for (const auto& entry : reader.entries()) {
            (void)reader.read(entry);
            (void)reader.repair_entry(entry);
        }
    }
}
```

These harnesses are compatible with libFuzzer or AFL++ (`-fsanitize=fuzzer`
for libFuzzer; `-fsanitize=address,undefined` is recommended for either).
The existing 55 tests already cover the deterministic invariants (bitstream
invariants, Kraft inequality, CRC layers) that fuzzers cannot replace.

## Continuous integration

Every push and pull request runs the CI workflow defined in
`.github/workflows/ci.yml`, which builds with GCC 14 and C++26, runs the full
suite, and publishes an `lcov` coverage report. Rules that AI agents must
follow when reading or writing code in this repository are enforced through
`AGENTS.md`, including the no-warnings, full-suite-green, and wire-format
stability rules.
