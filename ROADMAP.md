#TZIP Roadmap

This document sketches the planned evolution of
    TZIP.Items are listed in the approximate order they are expected to arrive.Version numbers are
        targets,
    not promises.Features marked * *done *
            *have already shipped in the corresponding release.

             ##Done

            * *v1 .2.0 — Visible stream magic and
        ergonomics.**Every raw tzc stream starts with the 4 -
            byte signature `TZC\x01` (`54 5A 43 01`); the stream decompressor detects and strips it transparently. The release also added the `tzip bench` command (throughput and ratio over three rounds with roundtrip verification) and the `--fast`/`--max` compression levels on `pack`, `compress`, and `bench`.

**v1.2.0 — Benchmark suite.** `scripts/bench_compare.py` compares tzc against zstd, gzip, lz4, and xz across text, JSON, log, synthetic, and random datasets.

**v1.3.0 — Fast incompressible-data detection.** Before committing to a full LZ77/Huffman pass, blocks are probed with a cheap hash-collision sample (`detail/probe.hpp`). Already-compressed-by-construction files — JPEG, PNG, MP4, APK, PDF, encrypted payloads — fail the probe immediately and are emitted as stored blocks with essentially no wasted CPU. The codec already guarantees that incompressible blocks never grow (stored fallback), so the probe only removes the time spent proving it.

**v1.3.0 — Parallel block compression and decompression.** The block codec is self-framing: every block carries its own header, CRC-32, and end-of-block marker, which makes block-level parallelism a natural fit with no changes to the wire format. A thread pool over the block list (`detail/thread_pool.hpp`, C++26 `std::thread`/`std::jthread`, zero dependencies) compresses and decompresses blocks independently during `pack`/`unpack` and `tzip compress`/`decompress`, controlled by `--threads <n>` (default: hardware concurrency) or `compress_settings::parallelism`. The archive writer preserves block order, so single-threaded readers open parallel archives byte-for-byte identical.

**v1.3.1 — Directory packing.** `pack()` and `tzip pack` walk directories recursively, storing each regular file under its path relative to the packed root (`archive_writer::add_directory` exposes the same recursively, with an optional prefix). Symlinks are refused (never followed or dereferenced) and non-regular members such as fifos and sockets are rejected with typed errors; a midway failure removes the partial archive. Hierarchical names are validated per component, so the extraction root-prefix guard stays the second line of defense, and the wire format is untouched.

**v1.4.0 — Trained dictionaries.** Dictionaries (`tzip train <dict.bin> <corpus...>`, `tzip dictinfo`, `--dict` on `compress`/`decompress`/`bench`/`pack`/`unpack`/`repair`, `compress_settings::dictionary` in the API) train from a representative corpus and emit the learned literal/length and distance frequency priors plus the corpus tail in the new `TZCD` file format (`SPEC.md` §4). Every block seeds its Huffman tables with the priors and may reach back beyond the 256 KiB window into the tail (distances up to 1 067 008 bytes); the decoder materializes the tail as a decode prefix on each block and strips it from the output, so multi-block streams roundtrip byte-exact.

## v2.0 — Language bindings

Expose the codec and archive API to the wider ecosystem through thin, low-maintenance bindings. The header-only C++ core is the single source of truth; every binding forwards to it.

| Language | Mechanism | Notes |
| --- | --- | --- |
| Python | `ctypes` over a tiny C shim, or `pybind11` module | First-class goal; `pip`-installable wheel. |
| Rust | `cxx` bridge or a raw FFI shim crate | `no_std`-friendly decompression path worth exploring. |
| Go | `cgo` shim package | Thin `io.Reader`/`io.Writer` adapters. |
| Java / Kotlin | JNI native library | Single `libtzip` artifact; Android AAR considered. |

A stable, versioned C ABI shim (`tzip_*.h`) will be introduced first, since every binding builds on it.

## v2.1 — AES-256-GCM encryption

Per-entry encryption for the archive container:

- Key derivation from a passphrase via **Argon2id** (memory-hard, timing-safe) or PBKDF2-SHA256 as a portable fallback; key stretching parameters stored in the encrypted entry header.
- **AES-256-GCM** per block of each entry (block-level granularity keeps `repair` and partial extraction usable on encrypted archives: intact blocks still decrypt).
- Entry names optionally encrypted (name-hash indexing preserved for lookups).
- `tzip pack --encrypt`, `tzip unpack --password <...>`; interactive passphrase prompts with secure erasure of the key material.

## v1.3.x — Deeper partial recovery

`repair` today audits every block through its CRC-32 and extracts intact blocks with zero-filled gaps. A deeper recovery mode would try to rebuild *damaged* blocks too, by: rescanning the bitstream of a corrupt block for self-synchronizing Huffman boundaries, attempting Huffman table repair on partially corrupted trees (mirroring the existing code-length repair step), and reconstructing the maximum prefix of literals before the corruption point. Block-level CRC locality already makes this safe: every recovered byte is still certified good.

## v1.4.x — Visible container magic (`TZIP\x01`)

The raw tzc stream carries the `TZC\x01` magic (implemented in 1.2.0). A future format bump would add the symmetric 4-byte signature **`TZIP\x01`** (`54 5A 49 50 01`) at the start of the `.tzip` container, in the same spirit as ZIP (`PK`), PNG and 7z, so archives are identifiable at a glance even by tools that know nothing about the format. A legacy-read path keeps 1.2.x archives fully openable.

## Later horizons

- **Delta/secondary transforms** (e.g. x86 instruction filter, sorted-integer transforms) for tighter ratios on binaries and structured data.
- **Multi-threaded dictionary builders** and incremental dictionary updates for long-running streams.
- **WebAssembly builds** for in-browser pack/unpack.
- **Fuzzing infrastructure** (libFuzzer/AFL++ drivers over `compress`/`decompress`/`pack`/`unpack`) as continuous correctness insurance.

## Project identity

TZIP's declared focus is **integrity and data recovery**, the axis on which ZIP, LZ4, Zstd and 7z are weakest: every block carries its own CRC-32, the reader audits the whole archive, the `repair` command extracts the recoverable bytes of damaged archives, and the container verifies integrity at block, entry, index and archive level. Speed, ratio, streaming and integration ease are supporting qualities; the positioning statement in `README.md` follows directly from this choice.

---

Author: Llucs. License: BSD 2-Clause.
