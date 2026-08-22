# Changelog

All notable changes to TZIP are documented in this file.

## [1.11.2] — 2026-08-21
### Fixed
- **F1 — UB in hash3 (LZ77 parser)**: `std::uint32_t v` in `hash3()` was uninitialized before `memcpy(..., 3u)`, causing non-deterministic compression between serial and parallel paths. Fixed by initializing `v = 0u`.
- **F2 — Archive offset overflow**: `archive_reader::open()` used `index_offset_ + index_size_ > data_.size()` which wraps on forged UINT64_MAX offsets. Replaced with monotonic bounds checks.
- **F3 — ABI C handle confusion**: `tzip_c_stream_write/flush/read/finish` did not validate the handle `kind` field before casting, causing heap-buffer-overflow when a decompressor handle was passed to a compressor function. Added `kind` check returning `TZIP_C_INVALID_STATE`.
- **F4+F5 — Python pack() contract**: `pack()` now supports single regular files (not just directories), multi-path staging uses `pathlib.Path` (not bytes), and settings are forwarded to all code paths.
- **F6 — Python settings ignored in pack**: Added `tzip_c_pack_settings()` to the C ABI. Python `pack()` now forwards all settings (preset, filter, checksum, boolean fields) via this new function. Boolean settings use tri-state (0=default, 1=true, 2=false).
- **F7 — Version drift**: `python/tzip/__init__.py` `__version__` and `python/pyproject.toml` version synchronized to 1.11.2.
- **F8 — C++17 designated initializers**: All 5 preset constants in `detail/strategy.hpp` replaced with positional constructor-style initialization, removing the C++20 dependency.
- **F9 — Clang unused lambda capture**: Removed `&block_offsets` from lambda capture in `detail/api.hpp`.
- **F10 — libc++ CTAD on alias template**: `tzip::unexpected` is now always a concrete wrapper class, not an alias to `std::unexpected<E>`, fixing CTAD on libc++.
- **F11 — Bounded-memory contract**: `decompress_file` now uses the caller's `reader_parallelism` argument. Parallel threshold reduced from 256 MiB to 64 MiB in both compress and decompress file paths.
- **F12 — Documentation**: README test count updated from 94 to 62.

## [1.11.1] — 2026-08-20
### Fixed
- **Standalone CLI self-sufficiency**: the single-header distribution now correctly inlines the CLI code, removing the dependency on `tzip_cli.cpp` and ensuring it works as a true standalone tool.
- **C++17 namespace visibility**: fixed a bug where `tzip::bit_width` was not correctly exposed to the core in C++17 mode.
- **Hotfix bump**: version incremented to 1.11.1 to address critical v1.11.0 issues.

## [1.11.0] — 2026-08-19
### Added
- **Real C++17 compatibility**: added polyfills for `std::span` and `std::bit_width` in `detail/span_compat.hpp`, enabling the entire library to compile under `-std=c++17` without external dependencies.
- **Standalone CLI**: the single-header distribution (`tzip_single.hpp`) now includes a complete command-line tool. Define `TZIP_MAIN` before inclusion to compile it as a standalone executable.
- **Modular distribution**: new macros `TZIP_NO_ARCHIVE`, `TZIP_NO_DICTIONARY`, and `TZIP_NO_STREAMING` allow consumers to exclude specific features from the single-header distribution, reducing compilation time and binary size.
- **Centralized versioning**: unified version information in `detail/version.hpp`, now automatically shared across CMake, Python setup, and the CLI.

### Optimized
- **Encoder Performance**: implemented bulk hashing and a fast-path LZ77 parser, significantly reducing the gap vs zstd. Compression speed on text datasets improved by ~2-3x.
- **Bitstream Engine**: optimized `bit_writer` and `bit_reader` for better throughput.

## [1.10.1] — 2026-08-20
### Fixed
- **Compression regression (cost model)** (`detail/match_finder.hpp`): the
  v1.10.0 bit-cost evaluation called `length_codes::encode()` and
  `distance_codes::encode()` per candidate inside the chain walk, which
  produced a 5–13× slowdown with a worse ratio. The cost model now uses a
  cheap O(1) heuristic — strictly longer matches always win, with distance
  tie-breaking — and applies the literal-displacement guard once per
  position after the best candidate is found, not per candidate.
  Compression throughput on text returns to v1.9.0 levels (~5 GB/s on
  prose_1m at normal preset) with the same ratio. Wire format unchanged.
- **Heap-buffer-overflow in `decode_into`** (`detail/block_codec.hpp`): a
  corrupted stream with a forged `uncomp_size` smaller than the actual
  symbol count could write past the shared output buffer slot. Three
  bounds guards were added: an entry check rejecting
  `shared_offset + uncomp_size > shared.size()`, a literal-write check,
  and a match-copy check — all returning `corrupt_data`.

## [1.10.0] — 2026-08-20
### Added
- **SIMD CRC-32 acceleration** (`detail/crc32.hpp`): x86-64 now uses the
  PCLMULQDQ carry-less path (Intel carry-less fold, Barrett reduction,
  byte-loop tail) ported from the zlib-ng reference implementation, and
  ARM64 uses the `__crc32b`/`__crc32w`/`__crc32d` intrinsics from the
  ACLE. Both paths are bitwise identical to the existing braid table
  implementation (verified over 100,000 random and chained inputs). The
  CMake build detects `-mpclmul`/`-march=armv8-a+crc` and exposes
  `TZIP_CRC32_INTRINSICS`; the scalar byte loop remains the fallback and
  the only path usable in `constexpr` contexts. CRC-32 throughput on
  x86-64 measured at ~5.9 GB/s, roughly 18x the braid path (~0.34 GB/s).
- **CRC dispatch in hot paths** (`detail/block_codec.hpp`,
  `detail/archive.hpp`): the encoder's block CRC and every decoder
  verification now call `crc32::compute_best`, and a new `update_best`
  dispatches `crc32::update` through the SIMD path for chained stream
  updates.
- **Bit-cost match tie-breaking** (`detail/match_finder.hpp`): `find_best`
  now breaks ties using the real bit cost of a candidate — the exact
  extra-bits count for length and distance plus a `std::bit_width`
  approximation of the dynamic Huffman symbol cost — instead of greedily
  preferring strictly longer matches. Lazy matching applies a cost
  margin, so a candidate is only discarded when a strictly better
  replacement is proven cheaper. The hash table keeps a cheap three-byte
  hash fallback for short chains. The format, decoder and wire protocol
  are unchanged; the intentional bitstream change is pinned by the
  refreshed golden digests for the normal and maximum presets.
### Changed
- **`tzip_single.hpp` regenerated** from the amalgamation script with
  the new CRC-32 and match-finder code included (C++26 core plus the
  full plain-C binding implementation).
### Fixed
- **Golden bitstream constants** (`tests_new.cpp`): `text_normal` and
  `text_maximum` digests recomputed for the bit-cost tie-breaking; all
  other preset digests remain unchanged.
- **Corruption-rejection test** (`tzip_tests.cpp`): with the changed
  bitstream, a single flipped byte in the first block can now hit the
  dynamic Huffman table; `invalid_huffman_table` is accepted alongside
  `checksum_mismatch`/`corrupt_data`, since every variant is an explicit,
  block-named rejection of the damage.

## [1.9.0] — 2026-08-20
### Added
- **Deterministic parallel bitstream** (`detail/api.hpp`): the parallel
  writer pool used to emit blocks in completion order, producing a
  different byte stream on every run. Block offsets are now sorted on
  collection, so two compressions of the same input are byte-identical
  regardless of thread scheduling. This closes the last gap for
  reproducible builds and content-addressable deduplication.
- **Explicit thread control**: the CLI accepts `--threads=N` for both
  `compress` and `decompress`, and the library API (`parallel_compress`,
  `parallel_decompress`, `decompress_file`) takes an optional
  `reader_parallelism` (0 = auto-detect). Containers and CI environments
  that underreport CPU cores can now pin parallelism manually.
- **Filter suitability warning in the CLI**: `compress`/`pack` now detect
  text-like input (simple byte-frequency heuristic) when `--filter=delta`
  or `--filter=x86` is requested and emit a warning, since delta
  pre-processing usually hurts textual content.
- **Golden bitstream and ratio regression tests** (`tests_new.cpp`):
  `test_golden_bitstream` freezes SHA-256 digests of every preset on a
  deterministic 1 MiB corpus, and `test_ratio_regression` pins
  per-preset compression-ratio ceilings measured from a real run. A
  silent format change or a compression-quality regression now trips the
  suite before a release ships.
### Fixed
- **Window versus distance mismatch** (`detail/codes.hpp`,
  `detail/match_finder.hpp`): the advertised 4 MiB search window never
  matched reality on the Huffman path, whose 36-symbol distance alphabet
  caps distances at ~1 MiB (`k_max_distance` is now derived from the
  alphabet, and the effective window is clamped to that cap on the
  Huffman paths). The raw LZ77 path keeps the full 4 MiB window it was
  designed for. The change is wire-compatible: matches that were already
  silently excluded stay excluded, only the documentation and the
  constants are now honest.
## [1.8.0] — 2026-08-20

### Added
- **C++17/20 compatibility**: the library still targets C++26, but a bundled
  fallback (`detail/expected.hpp`) replaces `<expected>` on older dialects,
  so the whole header tree and the amalgamated single-file distribution
  compile cleanly under `-std=gnu++17` and `-std=gnu++20` as well. The
  fallback's `value_storage` and `construct_at` implementations match the
  standard semantics (correctly sized storage for the value type and
  delegation to `std::construct_at` when available).
- **Pipe and stdout support in the CLI** (`tzip_cli.cpp`): `-` selects
  stdin/stdout and `--stdout` / `-o` force stdout, so streams can be
  chained (`tzip compress file - | ssh host tzip decompress - - > out`).
- **Fixed-memory streaming**: `stream_compressor` now works over a bounded
  sliding window instead of materializing the whole input, capping peak
  memory for inputs larger than RAM.
- **Symlink and sparse-file preservation in archives**: `.tzip` archives
  record symbolic links as link entries (target preserved across
  pack/unpack) and sparse files as native sparse blocks, keeping holes
  sparse on extraction.
- **Repair rebuild mode**: `tzip repair --rebuild` attempts to recover the
  maximum number of bytes from a corrupted bitstream (block-level
  recovery decoder) before giving up and zero-filling the remainder.
- **Delta/x86 pre-encoding filters** (`--filter=delta|x86`, `tzip_c`
  settings fields): optional byte-level transforms applied before LZ77
  that improve ratios on binary/executable content; both filters are
  lossless and roundtrip-verified against the decoder with per-block
  invertibility checks.
- **Optional SHA-256 entry checksums** (`detail/sha256.hpp`, `--sha256`):
  a header-only FIPS 180-4 SHA-256 adds a 32-byte digest per archive
  entry (appended after the block index) and is validated at extraction;
  CRC-32 remains the default and the wire format stays backward
  compatible.
- **Python wheel** (`python/`): a pure-data wheel that bundles the
  compiled plain-C binding (`libtzip_c`) and exposes `compress`,
  `decompress`, `pack`, `unpack`, all presets, the v1.8 filters and
  checksum modes, with a 23-test functional suite.

### Fixed
- **Block-index entry size**: the archive reader consumed 12 bytes per
  block-index pair while the writer emitted 8; the constant is now
  `k_block_index_entry = 8`, which also makes SHA-256 digest location
  deterministic. Archives written by v1.7.x remain readable because
  normal extraction never depended on the wrong size.
- **x86 filter operand tracking**: `transform_x86` now skips the operand
  bytes of already-processed opcodes (`operand_end` tracking), restoring
  per-block invertibility.
- **Streaming x86 offsets**: `stream_compressor::write` increments its
  byte counter inside the loop, fixing a window-offset underflow that
  corrupted x86 pre-encoding in multi-block streams.

## [1.7.1] — 2026-08-19

### Added
- **Plain-C binding (`tzip_c.h` / `tzip_c.cpp`)**: a dependency-free, single-header C11 API (`extern "C"`) mirroring the full C++ surface — presets and settings, buffer and file compression/decompression, archive pack/unpack, dictionary training and dictionary-based roundtrips, streaming compression/decompression, and typed error codes. Plain-C consumers link `libtzip_c` and call the stable ABI without pulling any C++ headers; the binding is compiled from a single C++26 translation unit (`tzip_c.cpp`) and integrated into the CMake build (`tzip_c` static library, `tzip_c_tests` C11 harness, and a standalone C11 header compile check).
- **Pure-C11 test harness (`tests_api_c.c`)**: exercises every binding group — version and error messages, roundtrips across all five presets, corner cases (empty and single-byte payloads), advanced settings with NULL-settings fallback, negative paths (truncation, single-bit flips, corrupt streams), file/archive APIs, dictionary training and roundtrips, and chunked streaming — compiling cleanly with `-std=c11 -Wall -Wextra -pedantic -Werror` in both Release and ASan/UBSan builds.

### Changed
- **Test harness robustness in Release builds**: the C harness no longer relies on `assert()` for I/O and allocation results, which were elided by `-DNDEBUG` in Release configurations and could hide failures; every critical path now reports an explicit typed check.
- **CMake dialect handling**: the `tzip_c` binding requests the validated `-std=gnu++26` flag directly (CMake versions below 3.29 do not know the `CXX26` identifier), and the C binding no longer inherits the dialect flag into its C translation unit.

## [1.7.0] — 2026-08-19

### Added
- **`raw` encoding preset** (`strategy::raw`, `k_settings_raw`, CLI `-r/--raw`): a fourth speed tier that emits LZ77 matches as fixed-length codes and skips Huffman modeling and table transmission entirely. Each block header carries a one-byte type discriminator (`stored` = 0, `huffman` = 1, `raw` = 2), so raw blocks decode without any code-table reconstruction; when a dictionary is requested the encoder transparently falls back to the Huffman path because the prefix materialization is only defined for `huffman` blocks.
- **Buffer pool**: parallel compression workers acquire reusable workspaces from a fixed-size pool (one slot per worker, `block_size` each) instead of allocating a fresh vector per block, and parallel decompression writes blocks straight into the shared output buffer through `block_decoder::decode_into()` with a recycled scratch vector, keeping transient per-core memory at roughly one block regardless of input size.
- **ARM64/NEON candidate compare**: `simd_compare` now dispatches to a NEON variant (16-byte `vceqq` loop with `addv` reduction) on AArch64 alongside SSE2/AVX2, with the scalar fallback unchanged — verified by cross-compilation and instruction-level inspection (`cmeq`/`addv` present in the emitted assembly).
- **Fuzzing coverage for raw blocks**: the decoder fuzz harness mutates raw-preset streams and truncated raw prefixes alongside the existing Huffman and stored seeds.

### Changed
- **Archive pack argument parsing**: flags can now appear before the archive path in `tzip pack` (the first non-flag argument is the archive), matching `compress` and `decompress`.

### Fixed
- (all prior 1.6.0 behavior preserved; dictionary-based roundtrips verified end-to-end under every preset)

## [1.6.0] — 2026-08-19

### Added
- **Braid CRC-32**: a new fast path (`crc32::compute_fast`/`compute_best`) processes 8 bytes per iteration through 8 constexpr lookup tables derived from the standard polynomial, validated bit-for-bit against `crcmod` and 500 random `(crc, data)` pairs. Serial CRC-32 moves from ~257 to ~1283 MB/s (5×); every encoder CRC and every decoder CRC check picks this path automatically while the byte loop stays for constexpr contexts and short payloads.
- **SIMD match finder**: `lz77::parser` compares candidates through a multiversioned `simd_compare` — scalar (8 bytes), SSE2 (16 bytes) and AVX2 (32 bytes) via `gnu::target` — selected once at runtime from the CPU's capabilities, with the scalar fallback always present.
- **`fastest` parse preset** (`strategy::fastest`, `k_settings_fastest`, CLI `-F/--fastest`): an LZ4-style direct hash table keeps only the latest position per 4-byte hash slot, so parsing tests at most one candidate per position — no chains, no lazy step, no cost model. The wire format is unchanged (the same LZ77/Huffman tokens are emitted); on 50 MiB of log text this preset reaches ~922 MB/s per core against ~277 MB/s for `normal`, with byte-identical output (SHA-256 verified).

### Changed
- **Parser dispatch**: the AVX2 variant short-circuits candidate comparisons at 32 bytes instead of the previous 16-byte SSE2 default when the CPU supports it, which lifts random-data compression from ~607 to ~665 MB/s at the normal preset.

### Fixed
- (none — all prior 1.5.x behavior preserved)

## [1.5.2] — 2026-08-19

### Changed
- **Inline stored-block decode path**: the parallel decoder no longer routes stored blocks through the full Huffman engine or the thread pool for copy-only work. Stored blocks are decoded with a direct `memcpy` plus a CRC-32 check against the block header, and the pooled jobs write straight into a pre-allocated output buffer at block-indexed offsets — no per-block allocations and no reassembly copies. Decompression of incompressible data recovers from ~742 MB/s (v1.5.1) to ~975 MB/s, and multi-block stream decoding keeps its byte-for-byte wire-format identity with every previous release.

### Added
- **Prolonged decoder fuzzing harness** (`tzip_fuzz`, built with `-DTZIP_BUILD_FUZZ=ON`): generates 1 900 mutants per run — truncated/corrupted streams and archives, random payloads up to 1 MiB, and 1–8 MiB long streams/archives with mid-payload truncation, single-bit flips, block-header surgery and randomized tails — and requires every mutant to terminate with a typed `tzip::error`. Runs cleanly under ASan/UBSan with zero crashes, hangs, or out-of-bounds writes.

### Fixed
- **Parallel decoder use-after-free on early error**: when a pooled job reported a block error, `decompress()` returned immediately while sibling workers were still writing into the output buffer that the caller was about to destroy. Outstanding workers are now joined before the error propagates.
- **Archive stored-block handling**: the stored-copy path now honors the v1.0 16-byte block header instead of the hardcoded v1.1 13-byte layout, and the parallel extraction path no longer double-writes stored blocks.

## [1.5.1] — 2026-08-18

### Added
- **Per-block error context**: every block-level failure (`corrupt_data`, `checksum_mismatch`, `invalid_block_type`, `unexpected_end_of_data`) now carries the failing **block index** in the `tzip::error` object, both in the block-level API and in `archive_reader`/`compress_settings::parallelism` decoding. Corrupt blocks are reported as errors named by position, which pairs naturally with block-level repair.
- **Amalgamated single-file distribution**: `tzip_single.hpp` is generated automatically during every build by `scripts/generate_amalgamated.py`, inlining the `detail/` modules into one self-contained header. A CI-level test compiles it as a standalone translation unit under `-Wall -Wextra -Wpedantic -Werror`, so the single-file drop-in can never drift out of sync with the source tree. `CMakeLists.txt` exports it alongside `tzip.hpp`, and `find_package(TZIP)` exposes the `tzip::tzip` target for consumers.
- **Backward compatibility policy** (`CONTRIBUTING.md`): the wire format is frozen since v1.0; every release must decode every stream and archive produced by any older version, bit-for-bit. An automated golden roundtrip test compresses a fixed payload and asserts that both the produced bytes and the decoded output match the reference, so a silent format change fails the build.
- **SSE2 16-byte candidate compare**: when the CPU reports SSE2, `match_finder::compare()` validates candidate matches 16 bytes at a time via `_mm_movemask_epi8`, short-circuiting on the first mismatch instead of scanning byte-by-byte.
- **Magic constants documented**: the README now lists the stream signature (`TZC\x01`, `0x01435A54` LE), the archive signatures (v1.1 `0x33221100'50495A54`, v1.0 `"TZIPSIGN"`), and the index/footer signatures, for byte-level detection by third-party applications such as file managers.

### Changed
- **Parser early exit below nice length**: a match that already reaches `nice_length` is no longer extended, mirroring the classic lz4/deflate-fast optimization; this cuts comparison work in repetitive regions with no ratio cost at the tested window sizes.
- **Long-distance gap fast path**: the distance chain skips candidate scanning for gaps between 278 528 and 279 552 (and 541 697–542 720), where no representable distance exists.
- **LZ4-style fast preset** (`k_settings_fast`): single candidate per hash position (`max_chain = 1`) with `nice_length = 64`, trading ratio for throughput on text-like data.
- **Build system**: the default build type is now `Release` when the caller does not pick one, `-std=gnu++26` is hard-checked at configure time (a compiler without C++26 support fails configuration instead of compiling a wrong dialect), and the `tzip_single` target regenerates the amalgamated header automatically.

### Fixed
- `tzip.hpp` banner updated to v1.5.1 with the correct "header-only" wording and the correct license reference (BSD 2-Clause).

## [1.5.0] — 2026-08-18

### Added
- **Parallel `compress()` and `decompress()` (v1.5)**: the buffer API now splits the input into independent blocks and compresses or decodes them concurrently through the built-in thread pool (gated by `compress_settings::parallelism`, mirroring `archive_writer`). Blocks are self-contained LZ77/Huffman units with their own header, CRC-32 and end-of-block marker, so the output bitstream is byte-for-byte identical to the sequential one and no wire-format change is required. Throughput scales near-linearly with core count: on a 6-core machine raw tzc streams reach ~590 MB/s compression and ~1 075 MB/s decompression on random 50 MiB data, and ~280 MB/s compression on repetitive text (previously ~127 / ~146 / ~40 MB/s).
- **Fast incompressible-data probe** is now exercised by the stream API as well: blocks whose multi-region entropy sample is provably too low are emitted as stored blocks without a full LZ77/Huffman pass, so JPEG/PNG/MP4/APK-like payloads compress at near-zero CPU.

### Changed
- **`stream_decompressor` uses a read cursor** instead of shifting the whole input buffer on every decoded block, cutting per-block overhead from O(n) to amortized O(1) for long streams fed in small chunks.
- **Match finder vectorization**: the parser's hash probes load 3- and 4-byte signatures with a single unaligned `uint32_t` read, and `compare()` checks the common 8-byte prefix of candidate matches with one `uint64_t` comparison before falling back to byte-by-byte comparison. The input and dictionary prefix are now materialized as one contiguous buffer, removing a per-byte branch from every comparison.
- **Build quality**: the CLI and test targets now compile with `-Wall -Wextra -Wpedantic -Werror`; the release build is warning-free.

### Removed
- **Stale `dist/` snapshot** and leftover benchmark artifacts (`.tz` files) from the source tree; these duplicates lagged behind the current headers and were not referenced by the build.

## [1.4.0] — 2026-08-17

### Added
- **Trained dictionaries (v1.4)**: `tzip train <dict.bin> <corpus...>` extracts literal/length and distance frequency priors plus the corpus tail from representative data, and writes the dictionary in the new `TZCD` format (`detail/dictionary.hpp`); `tzip dictinfo` inspects a dictionary's provenance (version, window, corpus CRC-32, tail size) and statistics. `tzip compress`, `decompress`, `bench` and `pack` accept `--dict <file>` (or `--dict=path`); the decoder requires the same dictionary when reading dictionary-backed streams. The API mirrors this (`compress_settings::dictionary`, `decompress(data, &dict)`/`decompress_file(in, out, &dict)`, `archive_reader::set_dictionary(&dict)`).
- **Block-level frequency prior** (`block_encoder::seed_frequencies`): every compressed block seeds its Huffman tables with the dictionary's learned frequencies before counting the actual symbols, so the shared tables converge faster and compress corpus-like data better. The decoder reconstructs the same tables from the bitstream, so the prior travels with the data and no wire-format change is needed.
- **Match history extension**: the encoder may reach back beyond the 256 KiB block window into the dictionary tail (distances up to 1 067 008 bytes); the decoder materializes the tail as a decode prefix and strips it from the output.
- **`SPEC.md`**: formal specification of the `TZC` stream, the block bitstream (literal/length Huffman 286, distance Huffman 36, code-length tables), the `.tzip` archive container (local headers, central index, footer), and the `TZCD` dictionary file format, with version history and conformance notes.
- **Eleven new suite tests** (`run_dict_tests` in `tests_dict.cpp`): format serialization, corpus-CRC provenance, tail-is-suffix invariant, empty-dictionary rejection, invalid-magic rejection, block-level roundtrip with/without dictionary, multi-block stream roundtrip through the streaming decoder, archive pack/unpack with dictionaries, and rejection of dictionary-free decompression. The suite now holds 71 tests.

### Changed
- **CLI standardized on zip/lz4 conventions**: every invocation prints a plain synopsis (no banner, no branding); unknown commands and flags fail with `error: unrecognized option '<x>'` / `error: unknown command '<x>'`; `-h`/`--help`, `-v`/`--version` and `-L`/`--license` are supported everywhere; `--` ends flag parsing.
- **License**: all source files carry a BSD 2-Clause header (LZ4-style, adapted for TZIP), and `LICENSE` and the CLI's `-L` output match it.

### Fixed
- **Multi-block dictionary streams**: the streaming decoder now materializes the dictionary tail on every block (not just the first) and strips it from each decoded block, so files larger than 256 KiB roundtrip byte-exact.
- **Archive CRC check with dictionaries**: the block CRC covers only the payload, so `archive_reader::read()` and `repair()` now verify against the decoded payload after stripping the materialized tail, and copy only the payload into the entry buffer (previously a prefix-sized overflow was written past the entry start).

## [1.3.1] — 2026-08-17

### Added
- **Directory packing** (`archive_writer::add_directory` and recursive `pack()`): a directory argument is now walked recursively and every regular file becomes an entry whose name is its path relative to the packed root (for example `tzip pack out.tzip src` stores entries as `src/...`). The `pack` command and the `pack()` API accept a mix of regular files (flat, single entries) and directories (hierarchical trees); an empty directory yields a valid empty archive. Hierarchical entry names are preserved through `unpack`/`extract_all`, which recreate the directory structure with the stored permissions and modification times.
- **Optional pack-time prefix**: `add_directory(dir, prefix)` roots every entry under a chosen relative path; the prefix is validated and normalized the same way as a plain entry name.
- **Symlink and special-file rejection**: symlinks inside a packed tree are refused with `path_traversal` (they are neither followed nor dereferenced, so packing cannot escape the requested root), and non-regular members such as fifos, sockets and device nodes are refused with `invalid_argument`. Partial archives are removed when packing fails midway.
- **Hierarchical name policy** (`detail/utf8.hpp`): `is_safe_name` now accepts relative, forward-slash-separated paths while still rejecting absolute names, backslashes, NUL and control characters, empty names, trailing slashes, and `.` / `..` components. The extraction root-prefix guard in the reader remains the second line of defense.
- **Six new suite tests** (`test_directory_roundtrip`, `test_directory_with_prefix`, `test_directory_symlink_rejected`, `test_directory_special_file_rejected`, `test_pack_mixed_files_and_directories`, `test_hierarchical_names_accepted`) covering recursive roundtrip, prefixes, symlink/special-file rejection, mixed arguments, and hierarchical UTF-8 names. The suite now holds 60 tests.

### Changed
- No wire-format changes: directory trees are carried as ordinary hierarchical entries, so archives produced by this release open on any 1.3.x reader, and legacy flat archives remain untouched.

## [1.3.0] — 2026-08-16

### Added
- **Parallel block compression and decompression**: archives are built and read with block-level parallelism through the zero-dependency `detail/thread_pool.hpp` (C++26 `std::thread`/`std::jthread`). The `tzip pack` and `tzip unpack` commands gain a `--threads <n>` flag (default: hardware concurrency), and `compress_settings::parallelism` exposes the same control through the API. The wire format is unchanged: blocks are still written and read in order, so single-threaded readers accept parallel archives byte-for-byte.
- **Fast incompressible-data detection** (`detail/probe.hpp`): before a full LZ77/Huffman pass, the compressor samples hash collisions across the window. Near-random data (JPEG, MP4, PNG, encrypted payloads) is flagged quickly and stored directly as stored blocks, skipping the expensive parse entirely while producing identical output.
- **Three new suite tests** (`test_probe_incompressible`, `test_thread_pool_ordered_results`, `test_parallel_archive_roundtrip`) covering the probe, the pool's order preservation, and multi-block parallel archive roundtrips. The suite now holds 55 tests.
- **`AGENTS.md`**: mandatory rulebook for AI agents that read or write code in this repository — hard rules, testing discipline, C++26 standards, versioning, and the agent workflow.

### Changed
- `detail/version.hpp` exposes `k_version_code` for the archive version guard, and the reader now accepts archives written by the current library version (`(major << 16) | minor`).
- Empty-stream compression emits the stream magic, so every `compress()` output — even for empty input — starts with the 4-byte `TZC\x01` signature.

## [1.2.0] — 2026-08-15

### Added
- **Visible stream magic signature**: every raw tzc stream produced by the public `compress()` / `compress_file()` / `tzip compress` API now starts with the 4-byte signature `TZC\x01` (`54 5A 43 01` little-endian). The stream decompressor detects and strips the magic transparently, so legacy magic-less bitstreams (such as those from `compress_block()` used directly) still decode unchanged.
- **`tzip bench` command**: measures compression and decompression throughput (MB/s) and size ratio over 3 rounds, with byte-for-byte roundtrip verification. Accepts the same `--fast` / `--max` strategy flags.
- **Compression strategies on the CLI**: `tzip pack`, `tzip compress` and `tzip bench` accept `--fast` (smaller dictionary hashing, short match chains, no cost model) and `--max` (deep chain search with up to 6 optimization iterations);
the default remains the balanced strategy.- **Benchmark suite **(`scripts / bench_compare.py`)
    : compares tzc against zstd,
gzip, lz4 and xz across text, JSON, log,
synthetic and random datasets.- `tzip::k_version_code` exposes the packed library version used by
                                the archive format version guard.

                                ## #Changed
                  - `compress()` always routes through the stream compressor,
so even the empty input yields a magicked stream(4 bytes).- The archive version guard
    and the writer defaults now follow the library version(`major << 16 | minor`);
archives written by 1.2.0 are recognized by 1.2.0 readers.

    ## #Added(tests) - `test_tzc_stream_magic`: verifies the magic on empty and multi
                                                -
                                                block streams,
    magicked - stream decoding,
    and legacy(magic - less) stream compatibility.

        ##[1.1.1] — 2026 -
        08 -
        15

        ## #Fixed
        - **`extract_recoverable` crash on non -
        final corrupt blocks *
            * : writing the recovered file used a single index that conflated the
                entry's original layout offset with the position in the recovered (good-blocks-only) buffer, reading past the buffer when the corrupt block was not the last one. The two positions are now tracked independently, and corrupt blocks leave explicit zero-filled gaps at their original offsets. -
                **TZIP 1.0 backward compatibility now matches the real published wire
                 format ** : the reader was aligned with the actual 1.0.0 implementation — 32 -
                byte header(no header CRC, no entry count),
    **no per - entry local headers **(entry blocks follow the archive header contiguously),
    **16 - byte block headers **(`type` at 0, `comp` at 2, `uncomp` at 6, `crc` at 10;
                                 type 0 stored, type 2 compressed),
    and a * * 24 - byte footer **.The block decoder also accepts 1.0 blocks,
    whose payload is the raw bitstream(the embedded 13 - byte tzc header is not carried) and
        whose bit ordering was verified identical.- **Portability ** : the modification -
            time conversion no longer depends on `std::chrono::clock_cast` (
                missing from some C++ 20 / 26 standard libraries,
                notably libc++ and Android toolchains);
a portable epoch - based conversion is used instead,
    compiling and behaving identically on GCC / libstdc++ and Clang / libc++.- `- Wunused - but -
        set -
        variable` and related warnings removed(dead cursor in block repartition,
                                               dead symbol index in Huffman table decoding,
                                               unpropagated reader open error in `tzip list`)
            .

        ## #Changed
        - `extract_recoverable()` semantics documented explicitly
    : output has the
      entry's full size; bytes of good blocks land at their original offsets; corrupt blocks are zero-filled. -
      The TZIP 1.0 reader / writer helpers(`detail / archive_compat.hpp`) now describe the
          true 1.0 geometry;
the central -
    index entry tail constant corrected to 52 bytes.

    ##[1.1.0] — 2026 -
    08 -
    14

    ## #Added -
    **Streaming file API ** : `tzip::compress_file()` and `tzip::decompress_file()` stream files in
    4 MiB chunks with no full
    - file load.- **`tzip repair` command ** : audits every block of every entry through its per
    - block CRC - 32,
    reports intact and corrupt blocks,
    and extracts the
        recoverable bytes of damaged entries via `repair_entry()` and `extract_recoverable()`.-
        **Block -
        level repair semantics *
            * : corrupt blocks are written as zero
                -
                filled regions on extraction so gaps stay explicit.-
                **`tzip list-- verbose`** : entries list their UTC modification time and Unix
                                            permission mode.-
                **Metadata restoration ** : `unpack` and `extract` restore each
    file's modification time and permission mode from the archive. -
                **Central -
                directory mtime ** : entry modification times are now stored in the central index in
                                     addition to local headers.-
                **Negative / error -
                path tests ** : 14 new tests(length / distance overflow clamping,
                                             invalid Huffman tables, length - limit repair,
                                             truncated and corrupted streams, corrupt signatures,
                                             unsupported versions, truncated footers,
                                             path traversal on extraction, pack - failure cleanup,
                                             entry not found,
                                             corrupt - block repair) bring the suite to 46 tests.-
                **Coverage infrastructure ** : `TZIP_COVERAGE` CMake
    option and `lcov`/`gcov` build(see `TESTING.md`).-
                **Benchmark dataset generator ** : `scripts
                    / bench_generate.py` reproduces the measured benchmark datasets.

                      ## #Changed
                -
                Format version bumped to 1.1.0;
readers accept archives up to version 1.1. -
    Central directory entry size grew from 36 to 44 bytes(mtime field added).-
    Version checks extended to allow minor versions up to 1.1 while still rejecting future majors
        / minors.

          ## #Fixed
    - Token emission in the LZ77 parser no longer truncates match distances through a 16 -
    bit cast(distances beyond 65 535 in the 1 MiB window were silently corrupted).- Modification
    - time capture uses the C++ 20 `file_clock` to system -
    clock conversion before storing
    nanoseconds(raw `file_time_type` epochs differ from the system epoch on GCC)
        .-
    **`repair` on corrupt archives ** : `archive_reader::open()` now accepts an
    optional `skip_body_crc` flag,
    so the per -
        block repair audit runs even when the
        container's body CRC is wrong; the central-index CRC, which describes the index itself, is still always verified. -
        **`stream_compressor` without an output sink ** : a compressor built with a null sink now
                                                          buffers its output internally,
    and `output()` returns the full compressed stream instead of an empty
        vector(the finalized bytes were previously silently dropped)
            .-
        **`tzip list-- verbose`** : the `--verbose` flag is accepted in any argument position
                                    instead of only after the archive path.-
        **Central
        - index CRC scope(v1 .0 writer helper) * * : the v1 .0 index CRC covers only the central
        - index bytes,
    matching how `archive_reader` verifies v1 .0 archives by index region.-
        **Header documentation ** : archive header and footer descriptions corrected to their real
                                    sizes(32 - byte header, 32 - byte footer in 1.1;
                                          24 - byte footer in 1.0)
                                        .

                                    ##[1.0.0] — 2026 -
        08 -
        14

        ## #Added
        - Proprietary **tzc **codec : dual - hash - chain LZ77 with cost -
                                      driven lazy matching and exact canonical Huffman
                                      coding(286 - symbol literal / length alphabet,
                                             36 - symbol extended distance alphabet,
                                             15 - bit length limit,
                                             19 - symbol code - length alphabet with run -
                                                 length encoding)
                                          .-
                                      **`.tzip` archive container ** : 56 - byte header,
    local entry headers,
    per - entry block chains with 13 - byte block headers and CRC - 32 checksums, central directory,
    32 - byte footer with index and archive CRCs.- **Single
        - header public API **(`tzip.hpp`)with modular `detail /` implementation;
zero external dependencies;
header - only;
C++26 (`std::expected`, `std::print`, `std::span`).
- **Streaming codec API**: `stream_compressor` and `stream_decompressor` with bounded memory and self-framing blocks.
- **Archive API**: `archive_writer` / `archive_reader` with `read()`, `extract()`, `extract_all()`, integrity verification (`test()`), and typed error reporting.
- **CLI**: `pack`, `unpack`, `list`, `test`, `info`, `compress`, `decompress`.
- **Stored-block fallback**: incompressible blocks are stored verbatim so data never grows.
- **Test suite**: 32 tests covering roundtrips, boundaries, strategies, corruption detection, streaming, and stress scenarios.
- Independent Python reference decoder validating the wire format.
- MIT license;
author and sole copyright holder : Llucs.

                                       [1.1.1] : https
    :                                    // github.com/llucs/tzip/releases/tag/v1.1.1
      [1.1.0] : https :                  // github.com/llucs/tzip/releases/tag/v1.1.0
                        [1.0.0] : https: // github.com/llucs/tzip/releases/tag/v1.0.0
