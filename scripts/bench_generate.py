#!/usr/bin/env python3
"""Generate the reproducible benchmark datasets used in the TZIP README.

Run from the repository root:

    python3 scripts/bench_generate.py <output_dir>

Datasets:

    readme_438k.txt   10 000 generated "commit-log-like" lines   (438 890 B)
    zeros_1m.bin      1 MiB of zeros                             (1 048 576 B)
    pattern_512k.bin  64-byte repeating pattern, 512 KiB         (524 288 B)
    prose_1m.txt      English-like generated prose, 1 MiB        (1 048 578 B)
    random_1m.bin     1 MiB of random bytes (PRNG, fixed seed)   (1 048 576 B)

The random dataset is produced with a deterministic PRNG (a simple xorshift64
seeded with a fixed value) so that the output is bit-for-bit identical on any
platform.
"""

import os
import random
import sys

SEED = 0xDEADBEEF


class XorShift64:
    """Deterministic 64-bit xorshift PRNG, independent of Python internals."""

    def __init__(self, seed: int) -> None:
        self.state = seed & 0xFFFFFFFFFFFFFFFF

    def next_u64(self) -> int:
        x = self.state
        x ^= (x << 13) & 0xFFFFFFFFFFFFFFFF
        x ^= (x >> 7) & 0xFFFFFFFFFFFFFFFF
        x ^= (x << 17) & 0xFFFFFFFFFFFFFFFF
        self.state = x
        return x


def readme_lines(out: str) -> None:
    """10 000 generated log-like lines of variable length."""
    rng = random.Random(SEED)
    prefixes = [
        "add support for", "fix edge case in", "refactor", "optimize",
        "update documentation for", "implement", "remove legacy handling of",
        "correct bounds check in", "tune parameters of",
    ]
    targets = [
        "the codec pipeline", "archive footers", "block headers",
        "distance tables", "huffman tree construction", "the match finder",
        "central index parsing", "error propagation", "stream chunking",
    ]
    with open(out, "w") as fh:
        written = 0
        limit = 438890
        for i in range(10000):
            prefix = rng.choice(prefixes)
            target = rng.choice(targets)
            suffix = rng.choice(["", " across platforms", " for large inputs",
                                 " when the stream is incomplete"])
            line = f"[commit {i:05d}] {prefix} {target}{suffix}\n"
            if written + len(line) > limit:
                break
            fh.write(line)
            written += len(line)
        # Pad to exactly the advertised size.
        pad = limit - written
        while pad > 0:
            chunk = min(pad, 65536)
            fh.write(" " * chunk)
            pad -= chunk


def zeros(out: str) -> None:
    with open(out, "wb") as fh:
        fh.write(b"\x00" * 1024 * 1024)


def pattern(out: str) -> None:
    pat = bytes(range(256)) * (64 // 256) or b""
    pat = bytes(range(64))
    with open(out, "wb") as fh:
        body = pat * ((512 * 1024) // len(pat))
        fh.write(body)


def prose(out: str) -> None:
    """English-like generated text, 1 MiB, deterministic."""
    rng = random.Random(SEED + 1)
    words = [
        "the", "quick", "brown", "fox", "jumps", "over", "lazy", "dogs",
        "while", "ancient", "libraries", "compress", "bytes", "into",
        "smaller", "blocks", "using", "matches", "and", "literal", "runs",
        "because", "structure", "repeats", "more", "often", "than",
        "people", "expect", "within", "real", "workloads", "every",
        "character", "counts", "when", "measured", "across", "millions",
        "of", "symbols", "produced", "by", "streaming", "algorithms",
    ]
    punct = ["", "", "", "", ".", ",", ";"]
    with open(out, "w") as fh:
        total = 0
        limit = 1048578
        sentence = []
        while total < limit:
            sentence.append(rng.choice(words))
            if rng.randint(1, 8) == 1:
                line = " ".join(sentence) + rng.choice(punct) + "\n"
                if total + len(line) >= limit:
                    break
                fh.write(line)
                total += len(line)
                sentence = []
        if sentence:
            tail = " ".join(sentence) + "\n"
            if total + len(tail) <= limit:
                fh.write(tail)
                total += len(tail)
        # Pad deterministically to exactly the advertised size.
        pad = limit - total
        while pad > 0:
            chunk = min(pad, 65536)
            fh.write("x" * chunk)
            pad -= chunk


def randbin(out: str) -> None:
    rng = XorShift64(SEED)
    with open(out, "wb") as fh:
        left = 1024 * 1024
        while left > 0:
            chunk = min(left, 65536)
            buf = bytearray(chunk)
            for i in range(0, chunk, 8):
                v = rng.next_u64()
                buf[i:i + 8] = v.to_bytes(8, "little")
            fh.write(buf)
            left -= chunk


def main() -> int:
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <output_dir>", file=sys.stderr)
        return 1
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    readme_lines(os.path.join(out, "readme_438k.txt"))
    zeros(os.path.join(out, "zeros_1m.bin"))
    pattern(os.path.join(out, "pattern_512k.bin"))
    prose(os.path.join(out, "prose_1m.txt"))
    randbin(os.path.join(out, "random_1m.bin"))
    for name in sorted(os.listdir(out)):
        path = os.path.join(out, name)
        print(f"{name:<18} {os.path.getsize(path):>10} B")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
