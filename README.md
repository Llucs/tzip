# TZIP

**TZIP** (Turbo ZIP) is a header-only, zero-dependency, lossless compression
library and archive format for C++26. It ships a proprietary deflate-style codec
named **tzc** (TurboZip Codec), which combines dual-hash-chain LZ77 parsing,
cost-driven lazy matching, and exact canonical Huffman coding.

- **Version:** 1.11.2
- **Author and sole copyright holder:** Llucs
- **License:** BSD 2-Clause (see `LICENSE`)
- **Language:** C++26, header-only, no external dependencies

## What TZIP is

TZIP is two things delivered in one header: a **streaming codec** (`tzc`) that
compresses and decompresses byte streams losslessly, and an **archive format**
(`.tzip`) that packages multiple files into one container with random access,
per-file and per-block CRC-32 checksums, a central directory, stream-level
integrity verification, and archive repair.

The codec and the container are conceptually independent. An application that
only needs compression can use `tzip::compress` / `tzip::decompress` (or the
streaming classes) without touching the archive code, while an archiver such as
a graphical file manager can use `archive_writer` / `archive_reader` directly.

### Stream and archive signatures (magic bytes)

Both formats are identified by fixed signatures, so applications (for example
file managers) can detect them by reading bytes instead of trusting extensions.
Every raw `.tzc` stream begins with the 4-byte signature **`TZC\x01`**
(`54 5A 43 01` in ASCII; stored little-endian as `0x01435A54`), followed by the
block headers. Every `.tzip` archive begins with the 8-byte signature
`50 49 5A 54 00 11 22 33` (`"TZIP\0\x11\x22\x33"`; loaded little-endian as
`0x33221100'50495A54`), followed by the 56-byte archive header with its own
CRC-32. Version 1.0 archives carry the earlier signature `"TZIPSIGN"`
(`0x4E474953'51495A54` with the 1.0 flag byte in the second half); the reader
dispatches on the signature, so 1.0 archives open transparently. The index and
footer of the container carry their own signatures too (`"TZIPIDX\0"` and
`"TZIPEND\0"`). The 13-byte block header carries the per-block CRC-32 of the
uncompressed payload, so corruption is detected and reported at block
granularity (the failure context names the failing block index).

## Requirements

| Requirement | Detail |
| --- | --- |
| Compiler | C++17 or later (GCC 9+, Clang 10+, MSVC 19.20+) |
| Standard library | Standard headers; C++17 fallback for `<span>`, `<expected>`, `<print>` |
| Dependencies | None |
| Portability | Header-only; runtime SIMD dispatch with a scalar fallback (SSE2/AVX2 on x86-64, NEON on ARM64) |

The library builds and tests cleanly with `g++-14 -std=gnu++26` on Linux
x86-64 (GCC 14.2, Ubuntu 24.04).

## Building and testing

```bash
mkdir build && cd build
cmake .. -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_CXX_STANDARD=26
cmake --build . -j4
ctest --output-on-failure
```

The test binary (`tzip_tests`) runs **62 tests** (23 core, 23 robustness
regressions, 6 UTF-8/preview, 11 trained-dictionary) covering the CRC-32 vector,
Huffman canonicality and Kraft inequality, length-limit repair for degenerate
symbol distributions, bitstream roundtrips, empty and single-byte inputs,
zeros, repetitive patterns, random incompressible data, exact block
boundaries, the stored-block fallback, all three compression strategies,
streaming chunking and incomplete-finalization errors, corruption detection,
truncated and oversized archive rejection, block-level repair and recoverable
extraction with corrupt first, middle and final blocks, TZIP 1.0 backward
compatibility against the real published wire format, multi-file archive roundtrips,
header integrity, duplicate-entry rejection, per-entry CRC verification,
path-traversal rejection at pack time and on extraction, strict UTF-8
validation of entry names (RFC 3629) with unsafe-name rejection, the
`compress_settings::parallelism` block-level parallelism (with the
single-thread deadlock regression covered), stream magic detection across
small chunks, and a large-archive stress test. All tests pass.

Coverage is tracked with gcov/lcov (`cmake -DTZIP_COVERAGE=ON`);
the core modules report between 89 % and98 % line coverage,
    as documented in
`TESTING.md`.

The `tzip` command-line tool supports:

```text
Usage:
  tzip pack       <archive.tzip> <file> [file ...]   create an archive
  tzip unpack     <archive.tzip> <directory>         extract an archive
  tzip list       <archive.tzip> [--verbose]         list entries
  tzip test       <archive.tzip>                     verify integrity
  tzip repair     <archive.tzip> <entry> <output>    recover readable blocks
  tzip info       <archive.tzip>                     show archive metadata
  tzip compress   <input> <output.tzc> [--fast|--fastest|--max]  raw tzc stream
  tzip decompress <input.tzc> <output>               raw tzc stream
  tzip bench      <file> [file ...] [--fast|--fastest|--max]   speed & ratio test
  tzip preview    <archive.tzip> <entry> <output>    single-entry verbatim extract
  tzip -v, --version                                 show version

Options:
  -f, --fast        fast compression
  -F, --fastest     fastest compression (LZ4-style direct hash table)
  -m, --max         best compression
  -b, --balanced    balanced compression (default)
  -l, --verbose     verbose listing
```

Compression parallelism is configured through
`tzip::compress_settings::parallelism` (block-level parallel compress/decompress),
not through a CLI flag.

### Parallelism (v1.5)

`tzip::compress()` and `tzip::decompress()` split the input into independent
blocks and process them concurrently through the built-in thread pool
(respecting `compress_settings::parallelism`; `0` = hardware concurrency,
`1` = off). Blocks carry their own header, CRC-32 and end-of-block marker,
so the output bitstream is byte-for-byte identical to the sequential one
and the wire format is unchanged. On multi-core hardware this yields a
near-linear speedup: on a 6-core machine, raw tzc throughput reaches
~590 MB/s compression and ~1 075 MB/s decompression on random 50 MiB data,
and ~280 MB/s compression on repetitive text.

        ##API usage

        Every function returns `tzip::result<T>` (`std::expected<T, tzip::error>`),
    so failures are explicit and never exceptions.

    ## #Compress and decompress a buffer

```cpp
#include "tzip.hpp"

    int main() {
    std::vector<std::byte> data = read_input();

    auto compressed = tzip::compress(data); // uses k_settings_normal
    if (!compressed) {
        std::println("compression failed: {}", compressed.error().code());
        return 1;
    }

    auto decompressed = tzip::decompress(*compressed);
    if (!decompressed) {
        std::println("decompression failed: {}", decompressed.error().code());
        return 1;
    }
    assert(std::ranges::equal(data, *decompressed));
}
```

    ## #Streaming compression and decompression

`stream_compressor` and `stream_decompressor` process data in arbitrarily sized chunks with bounded
        memory.Compressed blocks carry a 13 -
    byte header,
    so the decoder finds block boundaries on its own;
there is no length - prefix framing required from the transport.

```cpp tzip::stream_compressor comp; // default settings, internal sink
comp.write(chunk1);                   // returns bytes accepted
comp.write(chunk2);
comp.finalize(); // flushes the last (partial) block

std::vector<std::byte> blob = comp.output(); // all compressed bytes, in order

tzip::stream_decompressor dec;
std::vector<std::byte> part1 = *dec.write(blob.first_half());
std::vector<std::byte> part2 = *dec.write(blob.second_half());
dec.finalize(); // errors on leftover bytes
```

    ## #Streaming file compression(v1 .1)

`tzip::compress_file` and `tzip::decompress_file` compress and decompress files directly,
    reading and writing in 4 MiB chunks through the streaming classes.No full - file load occurs,
    so archives and streams larger than available memory are handled with bounded memory.

    ## #Creating and reading archives

```cpp
    // Create an archive from two files.
    tzip::archive_writer writer;
writer.open("backup.tzip");
writer.add_file("report.txt");
writer.add_file("logo.png", 0o644); // optional mode and mtime overloads
writer.finalize();                  // writes central index + footer

// Read it back.
tzip::archive_reader reader;
reader.open("backup.tzip");
for (const auto &entry : reader.entries()) {
    std::println("{}  {} bytes  crc32 {:08x}", entry.name, entry.size, entry.crc32);
}
auto found = reader.find("report.txt");
auto content = reader.read(*found); // decoded, CRC-verified
reader.extract(*found, "/tmp/out"); // or extract_all(dir)
```

    Extraction restores each file's modification time and permission mode from the central
    index(mtime is captured with `std::chrono::file_clock` and stored as nanoseconds since the Unix
              epoch)
        .

    ## #Repairing a corrupted archive(v1 .1)

`tzip::repair_entry` verifies every block of an entry against its per
    - block CRC - 32,
    identifies the corrupted blocks,
    and recovers the original bytes from all intact blocks
            .Corrupted regions are reported with their expected and decoded byte counts; `extract_recoverable` writes the recovered bytes to an
output file (with the corrupt regions zeroed out) and returns
`result<void>` — suitable for partial data recovery.

```cpp
auto report = *reader.repair_entry(entry);
if (!report.recoverable)
    std::println("no usable data");
auto r = reader.extract_recoverable(entry, "recovered.bin");
```

    ## #Compression strategies

        Three presets are provided; settings (`block_size`, `window_size`,
`max_iterations`, `lazy_match`) can also be tuned manually.

| Preset | Style |
| --- | --- |
| `k_settings_fast` | Single hash-chain pass, no lazy evaluation — fastest |
| `k_settings_normal` | Dual hash-chain, cost-driven lazy matching (default) |
| `k_settings_maximum` | Stronger search heuristics, best ratio for the codec |

### Error handling

Errors are typed (`tzip::error_code`): `io_error`, `corrupt_data`,
`checksum_mismatch`, `unexpected_end_of_data`, `invalid_argument`,
`invalid_block_type`, `invalid_huffman_table`, `incomplete_stream`,
`duplicate_entry`, `path_traversal`, `invalid_encoding`,
`unsupported_version`, `entry_not_found`, and others. Every failure path in
the CLI and the library propagates these codes instead of throwing.

Entry names are validated strictly: the writer rejects empty names, names
containing NUL, backslashes (`\`), control characters, or components equal
to `.` or `..`, and non-UTF-8 byte sequences (RFC 3629), so archives cannot
be packed with path-traversal or unsafe names. Relative, forward-slash-
separated names (`docs/guide/intro.md`) are accepted, which lets `pack`
store whole directory trees recursively under their relative paths while
the per-component rules still block any escape attempt. The reader applies
the same checks when parsing local headers and the central index, so
hand-crafted archives are rejected as well. On extraction, a
canonical-prefix guard with an explicit separator check blocks prefix
escape attacks (for example, extraction root `/tmp/a` plus entry `a.b/evil`).

Packing follows the same philosophy everywhere: `archive_writer::add_file`,
`archive_writer::add_directory` and `pack()` refuse symlinks with
`path_traversal` (never following or dereferencing them) and non-regular
members such as fifos or sockets with `invalid_argument`, and store every
regular file under a name relative to the packed root. An optional prefix
argument roots all entries under a chosen path, and a failure midway
removes the partial archive. The wire format is untouched — a directory
tree is simply a set of hierarchical entries — so archives produced this
way open unchanged on any TZIP reader, and legacy flat archives are
preserved byte-for-byte.

## The tzc codec

tzc is a **deflate-style** codec with a proprietary design. It is not a
wrapper around zlib or any other library; the encoder and decoder are written
from scratch.

The pipeline works as follows. Input is split into independent blocks of
256 KiB (configurable, up to 16 MiB per block). Each block is parsed by an
LZ77 parser over a sliding window of 1 MiB (up to 4 MiB): two hash chains
(4- and 3-byte signatures) feed candidate matches, the parser evaluates them
with a **cost-driven lazy strategy** (it compares the bit cost of taking the
best match now against delaying by one byte for a possibly better match at
the next position), and emits a stream of literal, match, and end-of-block
symbols.

Symbols are then encoded with an **exact canonical Huffman code**, whose
length-limited construction is validated by a Kraft-equality invariant and
includes a repair step for degenerate symbol distributions so that every
input always yields a decodable tree. Literal codes (0–255), the end-of-block
marker (256), and 29 length codes (257–285) share one alphabet of 286
symbols;
distances use a dedicated alphabet of * * 36 symbols **covering distances from 1 up to 1 067 008,
    well beyond the maximum 1 MiB window.Both alphabets are limited to code lengths of 15 bits.Tree
        descriptions travel in the bitstream compressed by a third,
    19 - symbol code - length alphabet using run -
        length codes(exactly as in deflate - style formats)
            .If compressing a block would not shrink it,
    the block is emitted in stored(uncompressed)
form instead, so incompressible data never grows.

### Stream magic and the `.tzc` extension

Every tzc stream written by the public API (`compress()`, `compress_file()`,
`tzip compress`) begins with a 4-byte signature **`TZC\x01`**
(`54 5A 43 01` little-endian) placed before the first block header. The
decoder detects and strips it transparently, so bitstreams produced
without the magic (for example from `compress_block()` used directly)
remain valid input.

The extension `.tzc` marks a **raw tzc stream**: a bare sequence of blocks,
nothing but the magic and the compressed payloads. A `.tzip` file is the
**archive container**: it adds the archive header, per-entry block chains
with their 16-byte outer headers and CRC-32 checksums, the central
directory, and the footer — the container uses method `0x0001` to mark
that its payloads are tzc streams.

### Wire format of a compressed block

```text
 13-byte block header          payload (byte-aligned bitstream)
 ┌─────────────────────┐  ┌──────────────────────────────────────────┐
 │ type      1 byte    │  │ last      1 bit                          │
 │ comp_size 4 bytes LE│  │ btype     2 bits  (always 1 = dynamic)   │
 │ uncomp_size 4 bytes │  │ hlit      5 bits  (literal alphabet − 257)
 │ crc32     4 bytes LE│  │ hdist     6 bits  (distance alphabet − 1)
 └─────────────────────┘  │ hclen     4 bits  (CL alphabet − 4)      │
                          │ CL lens   4 bits each × (hclen + 4)      │
                          │ CL symbol stream                         │
                          │ literal/length symbol stream             │
                          │ distance symbol stream                   │
                          │ zero padding to next byte boundary       │
                          └──────────────────────────────────────────┘
```

Bits are packed least-significant-bit first within each byte. Huffman codes
are written most-significant-bit first;
extra length and distance bits are written least - significant - bit first.The CRC -
    32 in the header is the IEEE CRC -
    32 of the block's original (uncompressed) bytes.

    ## #Distance alphabet(36 symbols)

        Each symbol `i` decodes a distance as `base[i] +
    read_extra_bits(k_extra[i])`,
    so two consecutive symbols sharing the same extra - bit width `e` jointly cover a span of `2
        << e`.Symbols 0–29 follow the classical deflate distance table;
symbols 30–35 extend it, one symbol per extra - bit width from 14 up to 19,
    reaching a maximum representable distance of * * 1 067 008 *
            * — beyond the 1 MiB default search window and up to the 4 MiB maximum.

        | Symbols | Extra bits | Distance range covered | | -- - |
        -- - : | -- - | | 0–3 | 0 | 1 – 4 | | 4–5 | 1 | 5 – 8 | | 6–7 | 2 | 9 – 16 | | 8–9 | 3 |
               17 – 32 | | 10–11 | 4 | 33 – 64 | | 12–13 | 5 | 65 – 128 | | 14–15 | 6 | 129 – 256 |
               | 16–17 | 7 | 257 – 512 | | 18–19 | 8 | 513 – 1 024 | | 20–21 | 9 | 1 025 – 2 048 | |
               22–23 | 10 | 2 049 – 4 096 | | 24–25 | 11 | 4 097 – 8 192 | | 26–27 | 12 |
               8 193 – 16 384 | | 28–29 | 13 | 16 385 – 32 768 | | 30 | 14 | 32 769 – 49 152 | |
               31 | 15 | 49 153 – 81 920 | | 32 | 16 | 81 921 – 147 456 | | 33 | 17 |
               147 457 – 278 528 | | 34 | 18 | 279 553 – 541 696 | | 35 | 19 | 542 721 – 1 067 008 |

               Distances outside the representable range clamp to the last symbol instead of
                   wrapping to symbol 0,
    which would corrupt data.The exact base / extra tables are defined in `detail /
                codes.hpp`
                    .

                ##The
                    .tzip archive format

                        A `.tzip` archive is a single file with this layout :

```text 56 -
            byte archive header(version 1.1; version 1.0 : 32 bytes, no CRCs) local entry header +
            entry blocks(repeated per file; version 1.0
                         : no local headers) central directory index 32 -
            byte archive footer(version 1.0 : 24 bytes, no CRCs)
```

            Version 1.1 archives use a 56 -
            byte header
        and 32 - byte footer;
TZIP 1.0.0 archives used a 32 - byte header(no header CRC, no entry count),
    no per - entry local headers, 16 - byte block headers,
    and a 24 - byte footer.The reader is fully backward compatible : it dispatches header, footer,
    block and index parsing on the wire - format version, so both generations open,
    verify and extract correctly.

        ## #Archive header(56 bytes)

        | Field | Size | | -- - |
        -- -
    : |
      | signature `TZIP\0\0\0\0` | 8 | | version(major / minor as 4 bytes) | 4 | | flags | 4 |
      | preferred block size | 8 | | index offset | 8 | | index size | 8 | | archive size | 8 |
      | entry count | 4 | | header CRC - 32 | 4 |

      ## #Local entry header

      Each entry's blocks follow a local header of `2 + name + 32` bytes: name length(2 bytes LE),
    name(UTF - 8, up to 65 535 bytes),
    mode(4), mtime in nanoseconds since epoch(8), uncompressed size(8), entry CRC - 32(4),
    and the offset of the entry's block index (8). Every entry stores its files as a sequence of tzc
    blocks whose headers carry the compressed and uncompressed sizes,
    the per - block CRC - 32 and the stored / compressed flag(13 bytes in 1.1; 16 bytes in 1.0),
    which makes block - level reading and verification straightforward.

                        ## #Central directory and footer

                        The central directory is a list of entries,
    each 44 bytes plus its name
    : a name hash,
      the local header offset,
      the entry's uncompressed size, CRC-32, mode,
      modification time in nanoseconds(v1 .1),
      and the name length and name.(v1 .0 entries carry block aggregates instead
                                    : compressed and uncompressed totals, block count, mtime, mode,
                                      name hash, entry CRC - 32 and entry size.) The 32 -
          byte footer closes the file with a signature,
      the index offset and size,
      the index CRC - 32,
      and an archive - wide CRC -
          32 computed over the body between the archive header and the footer
          (entries, blocks, block indices and central directory, including
          their trailing CRCs); the footer itself is not covered by it
              .The reader verifies the footer,
      the index CRC,
      every block CRC,
      and the per - entry CRC,
      so corruption at any level is detected and reported as a typed error.

          ## #Method identifier

          The tzc method is registered under method id * *
          0x0001 *
          *in the TZIP format.Method ids are never reused after publication
    : even if a codec were removed in a future version,
      its id stays retired to avoid historical incompatibilities.

          ## #Note on ZIP interoperability

          TZIP deliberately does not read
          or write PKZIP archives.Supporting the ZIP format would require bundling a second,
      third - party -
          adjacent format definition on top of the
          proprietary codec and would quietly erode the zero
          -
          dependency guarantee.A future `tzip` version may expose a
          conversion tool between the formats,
      but the archive container itself remains TZIP.

          ##Positioning

          > ZIP → universal compatibility · LZ4 → maximum speed · Zstd → best all
                - round balance · >
          **TZIP → modern header - only format with native corruption recovery **

              No compressor wins everywhere : speed,
      ratio and memory form a triangle where improving one side costs another.TZIP is
      not trying to beat LZ4 at raw speed,
      Zstd at average ratio,
      or LZMA at maximum compression.Its niche is the combination of qualities that no single
          mainstream format offers integrated in one container,
      anchored on a single declared identity :

    > **TZIP is the format that treats data integrity and recovery as a first - class feature,
      not an afterthought.**

                           Mainstream containers verify integrity at archive level,
      if at all;
TZIP verifies it at block, entry, index and archive level,
    and turns corruption into *partial recovery *instead of total loss — damaged archives are
                audited block by block and the recoverable bytes are extracted with explicit zero -
            filled gaps.

        | Quality | How TZIP delivers it | | -- - | -- - | | Fast compression and decompression |
        Deflate - style LZ77 + canonical Huffman with cost - driven lazy matching;
single - header,
    zero - configuration build | | Native corruption recovery |
            Every block carries its own CRC - 32 and
        the reader audits all blocks,
    extracts the recoverable bytes of damaged entries,
    and writes explicit zero - filled gaps | | Streaming |
        Chunked 4 MiB file streaming API with bounded memory;
self - framing blocks | | Ease of integration | Header - only library; `detail/` is internal and may change, the public API is `#include "tzip.hpp"` alone |
| Integrity at every level | Per-block CRC, per-entry CRC, central-index CRC and archive-wide CRC |

These benchmarks are specific measurements for the listed datasets, not
general promises: incompressible data behaves very differently from the
structured data shown here. Benchmark datasets are generated reproducibly by
`scripts/bench_generate.py`.

## Benchmarks (specific measured results)

| Dataset | Original | Compressed | Ratio | Compress | Decompress |
| --- | ---: | ---: | ---: | ---: | ---: |
| `readme_438k.txt` — 10 000 generated lines | 438 890 B | 28 573 B | 6.5% | 0.17 s | 0.02 s |
| `zeros_1m.bin` — 1 MiB of zeros | 1 048 576 B | 3 688 B | 0.4% | 0.15 s | 0.04 s |
| `pattern_512k.bin` — 64-byte pattern, 512 KiB | 524 288 B | 3 008 B | 0.6% | — | — |
| `prose_1m.txt` — English-like generated text, 1 MiB | 1 048 578 B | 13 539 B | 1.3% | 0.15 s | 0.05 s |
| `random_1m.bin` — 1 MiB of random bytes | 1 048 576 B | 1 048 628 B | 100.0% | — | — |

All decompression results were verified byte-for-byte against the originals
(SHA-256 / `cmp`). The random dataset demonstrates the stored-block fallback:
the output is essentially the same size as the input plus block headers,
never larger than strictly necessary.

### Comparison against mainstream codecs (v1.3)

`scripts/bench_compare.py` measures tzc against zstd, gzip, lz4 and xz on
representative datasets (results on Ubuntu 24.04, `g++-14 -O3`, x86-64):

| Dataset | tzip | zstd -19 | xz -6 | gzip -6 | lz4 -1 |
| --- | --- | --- | --- | --- | --- |
| `sources.tar` — project source tree, 266 KiB | 49 075 B (18.4%) | 44 679 B (16.8%) | 43 960 B (16.5%) | 51 955 B (19.5%) | 84 485 B (31.7%) |
| `log_50m.txt` — 45 MiB log-like text | 3 197 150 B (7.1%) | 1 915 839 B (4.2%) | 2 365 620 B (5.2%) | 3 176 025 B (7.0%) | 5 100 878 B (11.3%) |
| `json_10m.json` — generated JSON, 21 MiB | 2 488 534 B (11.8%) | 1 347 843 B (6.4%) | 945 316 B (4.5%) | 2 325 945 B (11.1%) | 4 011 077 B (19.1%) |
| `zeros_10m` — 10 MiB of zeros | 36 884 B (0.4%) | 342 B (0.0%) | 1 660 B (0.0%) | 10 218 B (0.1%) | 41 180 B (0.4%) |
| `pattern_10m` — 10 MiB repeating pattern | 68 724 B (0.7%) | 1 025 B (0.0%) | 1 780 B (0.0%) | 35 764 B (0.3%) | 41 561 B (0.4%) |
| `random_5m` — 5 MiB random bytes | stored (100.0%) | stored (100.0%) | stored (100.0%) | stored (100.0%) | stored (100.0%) |

On text-like structured data the ratio is competitive with gzip and sits
between gzip and zstd-19; on synthetic repetition zstd/xz compress
stronger thanks to their much larger dictionaries, while tzip stays in the
same ballpark as gzip. On truly random data every compressor stores the
input verbatim, as expected. Speed-wise, single-threaded tzip is slower than the production codecs,
but v1.5 brings block-level parallel compression and decompression to both
the archive API and the `compress()`/`decompress()` buffer API via
`tzip::compress_settings::parallelism`, scaling nearly linearly with core
count: on a 6-core machine raw tzc streams reach ≈ 590 MB/s compression
and ≈ 1 075 MB/s decompression on random data, and ≈ 280 MB/s compression
on repetitive text. Version 1.5.1 tightens the parser further — SSE2
16-byte candidate compare, early exit below the nice length, a fast path
for the long-distance gap, and an LZ4-style `k_settings_fast` preset —
raising the 6-core aggregate to ≈ 612 MB/s compression and ≈ 1 194 MB/s
decompression on random data, with ≈ 296 MB/s compression on repetitive
text under the fast preset (see `BENCHMARKS.md`). Version 1.5.2 adds an
inline stored-block decode path — stored blocks are copied with a direct
`memcpy` plus a CRC-32 check instead of going through the Huffman engine —
recovering incompressible-data decompression to ≈ 975 MB/s and raising
text decompression to ≈ 690 MB/s on the same machine (see `BENCHMARKS.md`).
Version 1.6.0 accelerates both ends of the pipeline without changing the wire
format: a braid CRC-32 processes 8 bytes per lookup (~257 to ~1283 MB/s on the
serial path), the parser dispatches its candidate compare through scalar/SSE2/AVX2
code chosen at runtime, and a new `-F/--fastest` preset parses with an LZ4-style
direct hash table — on log-like text it compresses at ≈ 922 MB/s per core
(≈ 3.3× the normal preset) while emitting byte-identical output (see
`BENCHMARKS.md`). Version 1.7.0 adds a fourth speed tier — the **raw preset**
(`strategy::raw`, `-r/--raw`) — which emits LZ77 matches as fixed-length codes
and skips Huffman modeling entirely: each block carries a small header declaring
its type (`stored`, `huffman`, or `raw`), so the format stays single-pass and
decodes without tables. On log-like text the raw preset reaches ≈ 248 MB/s across six cores
(≈ 41 MB/s per core), putting it within striking distance of LZ4 -1 in the
same test harness while still shrinking the input to ≈ 34%
(LZ4 -1 produces ≈ 29% on the same data). Version 1.7.0 also recycles its
worker buffers through a fixed-size object pool — each parallel worker grabs
a reusable workspace instead of allocating a fresh vector per block — and lets
block decoding write straight into the shared output buffer, so transient
memory per core stays at roughly one block instead of scaling with the input.
SIMD dispatch gains an ARM64/NEON path alongside SSE2/AVX2, keeping the same
runtime fallback semantics on non-x86 targets.

The full test suite (94/94 tests) includes a 1 MiB multi-block archive
roundtrip, a multi-file archive, recursive directory packing and unpacking,
and the large-archive stress test, with every block CRC and the archive CRC
verified.

## Trained dictionaries (v1.4)

Dictionaries work like zstd's `--train` / `--dict`: a representative corpus is
analyzed once, and the learned symbol frequencies plus the corpus tail are
baked into every block the codec compresses afterward. The gain shows up on
data that shares structure with the corpus — source code, JSON logs, database
dumps, or any small repetitive files the 256 KiB block window alone cannot
"see" back into.

CLI workflow:

```text
tzip train corpus.dict src/*.cpp          # build corpus.dict from the source tree
tzip dictinfo corpus.dict                 # provenance: version, window, corpus CRC-32, tail size
tzip compress --dict corpus.dict in out.tzc      # encode against the dictionary
tzip decompress --dict corpus.dict out.tzc out   # decoding requires the same dictionary
```

A dictionary-backed stream cannot be decoded without the dictionary — its
matches reach back into the corpus tail that a plain decoder does not hold —
so ship the `.dict` file alongside any `.tzc` or `.tzip` produced with one.

API usage:

```cpp
tzip::compress_settings settings = tzip::k_settings_normal;
if (auto d = tzip::dictionary::load_dictionary("corpus.dict")) {
    settings.dictionary = std::move(*d);
}
auto compressed = tzip::compress(data, settings);
auto decoded    = tzip::decompress(*compressed, &settings.dictionary);
```

Inside each block the dictionary does two things: it **seeds the Huffman
tables** with the corpus's literal/length and distance frequency priors
(`block_encoder::seed_frequencies`), so the shared tables converge faster,
and it extends the **match history** beyond the block window (distances up
to 1 067 008 bytes) into the corpus tail. The decoder materializes the tail
as a decode prefix on every block and strips it from the output, so
multi-block files roundtrip byte-exact. The formal definition lives in
`SPEC.md` §4 (the `TZCD` file format).

## Packaging

TZIP is distributed as a **header-only library** in two interchangeable
formats. Everything under `detail/` is internal and may change between
versions; the public API is `tzip.hpp` alone.

The **multi-file format** is the natural development layout: copy
`tzip.hpp` plus the `detail/` folder into your project and include
`tzip.hpp`. For build systems that can find CMake packages, TZIP installs
a `tzip::tzip` target, so consumers write:

```cmake
find_package(TZIP REQUIRED)
target_link_libraries(my_app PRIVATE tzip::tzip)
```

The **single-file format** (`tzip_single.hpp`) is generated automatically
during every build by `scripts/generate_amalgamated.py` — a custom command
in `CMakeLists.txt` inlines the `detail/` modules into one header, and a
CI-level test compiles it as a standalone translation unit with `-Werror`,
so the single-file drop-in can never drift out of sync with the source
tree. Copy `tzip_single.hpp` anywhere, `#include "tzip_single.hpp"`, and
link with `-lpthread` (and `-lstdc++` when using the C binding); no CMake,
no other files.

```text
multi-file:  tzip.hpp + detail/ (23 headers) + tzip_c.h / tzip_c.cpp
single-file: tzip_single.hpp (auto-generated: C++26 core AND the plain-C
             binding — compile tzip_c.cpp once and link it)
```

The plain-C binding is appended into the single-file build automatically
(`--with-c-binding`), so `tzip_single.hpp` always carries the complete C
layer — a regression test (`tzip_single_c_binding`) fails the build if it
ever goes missing. A consumer that wants the C API from the single file
compiles `tzip_c.cpp` against it (the test `tzip_single_c_roundtrip`
proves the end-to-end path works exactly this way) or uses the
multi-file `tzip_c.h` directly.

### Plain-C binding (v1.9.0)

TZIP also ships a **plain-C binding** (`tzip_c.h` / `tzip_c.cpp`): a
dependency-free, C11 `extern "C"` layer that mirrors the full C++ surface
through a stable, typed ABI — presets and settings, buffer and file
compression/decompression, archive pack/unpack, dictionary training and
dictionary-based roundtrips, streaming compression/decompression, and typed
error codes. The binding is compiled from a single C++26 translation unit
(`tzip_c.cpp`); plain-C consumers link `libtzip_c` (against `-lstdc++`)
without pulling any C++ headers.

```c
#include "tzip_c.h"

tzip_c_output out = tzip_c_compress(data, data_len, TZIP_C_PRESET_FAST);
if (out.error == TZIP_C_OK) {
    use_compressed_bytes(out.data, out.size);
    tzip_c_free(out.data);      /* owns the buffer — free via the binding */
}
```

The `tzip_c` static library and the pure-C11 `tzip_c_tests` harness are
enabled by default in the CMake build; the harness compiles with
`-std=c11 -Wall -Wextra -pedantic -Werror` and runs under ASan/UBSan.


## Backward compatibility

The TZIP wire format is **frozen since v1.0**: every block header, the
`.tzc` stream layout, the `.tzip` container header/index/footer, and the
method identifier are committed in `SPEC.md` and covered by dedicated
regression tests. Every future TZIP version must decode every stream and
archive produced by any older version, bit-for-bit. A golden roundtrip
test compresses a fixed binary payload and asserts that the produced bytes
and the decoded result match the reference, so a silent format change
fails the build immediately. New functionality extends the format
additively (new fields, new signatures, retired method ids) and never
mutates or removes anything a reader could have depended on.

```text
lib/tzip/
├── tzip.hpp
└── detail/
    ├── api.hpp, archive.hpp, archive_format.hpp, bits.hpp, block_codec.hpp
    ├── codes.hpp, crc32.hpp, error.hpp, hash.hpp, huffman.hpp, le.hpp
    ├── match_finder.hpp, strategy.hpp, stream.hpp, token.hpp, version.hpp
```

## Design notes

The project evolved from a single 2 600-line monolithic header into a set of
modules, none exceeding roughly a thousand lines, while keeping the
single-header ergonomics of libraries such as LZ4: users still include just
one file. Block-level bit accounting invariants (each block ends exactly at
the byte the encoder padded to) and independent CRC-32 verification at block,
entry, index, and archive level were used throughout development to separate
codec bugs from container bugs.

The codec was validated with an independent reference decoder reading the
wire format directly from the bitstream, confirming that the encoder and
decoder are not merely "testing against the same mistake". Quality tooling
is part of the repository: `clang-format` formatting (`.clang-format`),
`clang-tidy` static analysis (`.clang-tidy`), `cppcheck`, a CI workflow
(`.github/workflows/ci.yml`) that builds, tests, and captures gcov/lcov
coverage, plus GitHub-standard `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`,
`SECURITY.md`, `CHANGELOG.md`, and `TESTING.md`.

## Credits

**Author: Llucs.** TZIP and the tzc codec were designed and implemented by
Llucs. All code, comments, and documentation in this project are in English.
