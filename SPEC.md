# TZIP Wire Format Specification

**Version of this document:** 1.4.0 (2026-08-17)
**Author:** Llucs — [https://github.com/Llucs/tzip](https://github.com/Llucs/tzip)

This document is the normative reference for the three binary formats TZIP
produces and consumes:

| Format | File | Scope |
| --- | --- | --- |
| `TZC` | `.tzc` | A single raw compressed stream (the tzc codec) |
| Archive | `.tzip` | A seekable multi-file container built from TZC blocks |
| `TZCD` | `.dict` | A trained dictionary (v1.4) |

All multi-byte integers are little-endian unless noted otherwise. CRCs are
CRC-32 computed over the indicated byte ranges, using the same polynomial as
zlib (`0xEDB88320` reflected).

---

## 1. Byte stream and stream magic

A raw TZC stream optionally begins with the 4-byte magic:

```
54 5A 43 01    "TZC\x01"
```

The stream decompressor detects and strips the magic transparently, so
magic-less bitstreams (such as those produced by `compress_block()` used
directly) still decode unchanged. The magic itself carries no information;
block framing is self-contained.

The remainder of the stream is a concatenation of blocks. Every block is
self-framing and carries its own CRC-32, which makes block-level parallelism
and random access over the archive index possible without format changes.

## 2. Block header

```
+-----+----------+----------+-----------+
|type | comp_size| uncomp   | block_crc |
|  1B |    4B    |    4B    |    4B     |
+-----+----------+----------+-----------+
```

| Field | Meaning |
| --- | --- |
| `type` (1 byte) | `0x00` stored, `0x01` compressed, `0x02` empty |
| `comp_size` (u32 LE) | byte length of the compressed payload that follows |
| `uncomp` (u32 LE) | byte length of the decoded payload the block represents |
| `block_crc` (u32 LE) | CRC-32 over the **decoded payload** (post-decompression) |

### 2.1 Stored blocks (`type == 0x00`)

The compressed payload is the payload verbatim: `comp_size == uncomp`, and
the block CRC is computed over those same bytes. Incompressible data
(rejected early by the hash-collision probe in `detail/probe.hpp`) is always
stored this way, so compression can never expand the input beyond headers.

### 2.2 Compressed blocks (`type == 0x01`)

The payload after the header is the bitstream described in §3.

### 2.3 Empty blocks (`type == 0x02`)

`comp_size == uncomp == 0`; no payload and CRC is over zero bytes. A stream
may end with empty blocks as padding but they contribute nothing to the
decoded output.

### 2.4 Stream termination

A stream ends at the first byte-pair of the type field that is not a
recognized block type, or at EOF. Consumers read blocks until a read of the
type byte fails or yields `0x03..0xFF`.

## 3. Compressed block bitstream

The bitstream is Huffman-coded. Symbol alphabets:

| Alphabet | Size | Codes |
| --- | --- | --- |
| literal/length | 286 | `0..255` literals, `256` end-of-block, `257..285` lengths |
| distance | 36 | distance codes |

### 3.1 Huffman table representation

Every compressed block ships its tables explicitly (there is no external
codebook). The encoder transmits the table as **code-length codes (CL)**:

1. The block starts with the code-length alphabet table: counts of code
   lengths and the length values themselves, enough to rebuild a minimal
   Huffman tree for the 19 CL symbols (the same trick as zlib's deflate).
2. Using the rebuilt CL tree, the block decodes the compressed lengths of
   the 286 literal/length symbols and the 36 distance symbols.
3. The literal/length and distance trees are then rebuilt from those
   lengths.

This representation is compact for tables dominated by a few frequent
symbols — which is exactly the case after the LZ77 parser merges literal
runs and match references.

### 3.2 Frequency priors (dictionary-backed blocks)

When the encoder is configured with a trained dictionary, each block
**seeds** its symbol frequency counters with the dictionary's learned
`lit_freq[286]` and `dist_freq[36]` priors (`block_encoder::seed_frequencies`)
before counting the symbols of the current block. The seeded tables are
then still transmitted verbatim via the CL mechanism of §3.1, so the prior
never reaches the decoder as a separate structure: decoders always rebuild
tables from the bitstream alone. The prior only biases which symbols the
encoder prefers when frequencies tie, which improves convergence on small
blocks and corpus-like content.

### 3.3 Block contents

The decoder reads symbol codes until the literal/length symbol `256`
(end-of-block). Length codes `257..285` each carry an optional extra-bits
distance code (one of the 36 distance symbols) that follows immediately.
Lengths and extra bits follow the same base-value layout as the deflate
family; distances reference bytes **before the current output position** in
the decoding window, with the extension below.

### 3.4 Dictionary prefix (v1.4)

Dictionary-backed decoders materialize the corpus tail (the last bytes of
the training data, see §4) as a **decode prefix** prepended to the block
window before the first symbol is decoded. Distances may therefore reach
back beyond the 256 KiB block window, up to the representable maximum of
**1 067 008 bytes** (`distance_codes::k_max_distance`). The prefix is part of
the decode window only; it is **stripped from the decoded output**, so the
block's declared `uncomp` bytes and its CRC cover exactly the original
payload. Every block of a dictionary-backed stream is decoded with the
prefix — including blocks after the first — and the stream decompressor
strips the prefix out of each decoded block before handing bytes to the
caller.

### 3.5 Bit accounting

Padding bits fill the final byte of the bitstream; the encoder always ends
at a byte boundary and the block's framing is exact: the next block header
starts at `header + 13 + comp_size` bytes from the previous header's start.
An independent reference decoder that reads the wire format directly from
the bitstream validates this invariant.

## 4. Dictionary file format (TZCD) — v1.4

```
+------------+--------+--------+------------+-----------+
| magic      | version| window | corpus_crc | tail_size |
|  5B        |  4B    |  4B    |    4B      |    4B     |
+------------+--------+--------+------------+-----------+
| lit_freq (286 × u64 LE = 2 288 B)                    |
| dist_freq ( 36 × u64 LE =   288 B)                   |
+-------------------------------------------------------+
| corpus_tail (tail_size bytes)                        |
+-------------------------------------------------------+
| header_crc (CRC-32 over everything above) = 4B       |
+-------------------------------------------------------+
```

| Field | Meaning |
| --- | --- |
| magic | `54 5A 43 44 01` — `"TZCD\x01"` |
| version | format version; `1` in v1.4 |
| window | the sliding-window size the dictionary was trained against (bytes) |
| corpus_crc | CRC-32 of the training corpus — provenance check |
| tail_size | length in bytes of the corpus tail (may exceed the window; the tail is the raw corpus suffix used as the decode prefix) |
| `lit_freq` | learned literal/length frequency prior, 286 counters |
| `dist_freq` | learned distance frequency prior, 36 counters |
| `corpus_tail` | the last `tail_size` bytes of the training corpus |
| `header_crc` | CRC-32 over all preceding bytes |

Total fixed size before the tail: **2 597 bytes** (5 + 4 + 4 + 4 + 4 + 2 288
+ 288); total file size is `2 597 + tail_size + 4`.

`tail_size` is bounded by the encoder's match-distance range: tails longer
than `k_max_distance` are truncated at training time. An empty dictionary
(no tail, zero priors) is rejected by `save()` — a dictionary without a
corpus tail has nothing for matches to reach into, so the format refuses to
serialize a no-op profile.

The decoder validates `magic`, `header_crc`, and — when a corpus CRC was
recorded — that the dictionary still matches its training data, and exposes
the tail to the decoder as the decode prefix of §3.4.

## 5. Archive format (.tzip) — v1.1

### 5.1 Layout

```
file = local_header(+name) + blocks...            # per entry
       ...
       central_index                              # directory
       archive_footer
```

### 5.2 Local entry header (v1.1, 34 + N bytes)

```
+------+------+--------+--------+--------+------+----------------+
| mode |mtime | size   | crc32  | name   |      | blocks_offset  |
|  4B  | 8B   |  8B    |  4B    |  2B    | N B  |      8B        |
+------+------+--------+--------+--------+------+----------------+
| name (UTF-8, N = length from 2B field) |
+------+----------------------------------------------------------+
```

`mtime` is nanoseconds since the Unix epoch; `blocks_offset` is the absolute
file offset of the entry's first block, so extraction can seek directly.

### 5.3 Entry blocks

Each entry is stored as one or more blocks of the TZC format (§2) laid end
to end. `size` and `crc32` in the header cover the entry's full decoded
payload (all blocks, dictionary prefix excluded — see §3.4).

### 5.4 Central index and footer (v1.1, 24 bytes)

```
+----------------+----------+----------+-----------+
| index_offset   | size     | entries  | footer_crc|
|     8B         |   8B     |    4B    |    4B     |
+----------------+----------+----------+-----------+
```

The index lists every entry with its `blocks_offset`, decoded `size`, stored
CRC-32, UTF-8 name, stored modification time, and Unix permission mode.
`footer_crc` is computed over the index bytes; the footer closes the file.

### 5.5 Legacy compatibility (v1.0)

Readers accept archives written in the v1.0 layout (26 + N-byte local
headers, version 1 in the footer). The writer always emits v1.1. The archive
version guard in the reader (`k_version_code`, `(major << 16) | minor`)
controls the accepted range per release.

### 5.6 Dictionary-backed entries (v1.4)

When an entry is packed with `--dict`, its blocks are encoded as
dictionary-backed blocks (§3.4). Nothing in the header flags this: a reader
that opens such an archive **without** the matching dictionary fails with
`corrupt_data` on the first block that references the corpus tail.
`archive_reader::set_dictionary(&dict)` loads the prefix into every block
decoder and strips it from each decoded block, exactly mirroring the
encoder's behavior. The same prefix handling applies to `repair()`.

## 6. Version history of the formats

| Release | Stream (tzc) | Archive | Dictionary |
| --- | --- | --- | --- |
| v1.0 | magic-less bitstream (still decodable) | local 26+N, footer 24 | — |
| v1.2 | `TZC\x01` magic, strip-transparent | v1.1 local 34+N + index | — |
| v1.3 | stored-block probe, parallel blocks | `--threads`, directory trees | — |
| v1.4 | dictionary prefix (§3.4), freq priors (§3.2) | dictionary-backed entries (§5.6) | `TZCD\x01` (§4) |

## 7. Conformance notes

1. **No expansion guarantee.** A block is always emitted stored when the
   compressed form would not be smaller; streams never grow beyond the
   input plus headers.
2. **CRC hierarchy.** CRC-32 is checked at block level, entry level, index
   level, and archive level; a single corrupted byte fails at the tightest
   scope that contains it, and `tzip repair` recovers every intact block.
3. **Self-contained decoding.** Every table needed to decode a block travels
   in the block itself; dictionary priors influence encoding choices only.
4. **UTF-8 names.** Entry names are UTF-8, forward-slash separated, with
   `.` / `..`, absolute paths, NUL, and control characters rejected at pack
   time; extraction additionally enforces the root-prefix guard.
5. **Determinism.** Block ordering is preserved under parallel
   compression, so single-threaded readers accept parallel archives
   byte-for-byte.
