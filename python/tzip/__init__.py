"""
tzip — Python bindings for the TZIP (Turbo ZIP) compression library.

Header-only, zero-dependency lossless compression library and archive
format (C++26 core). These bindings wrap the dependency-free plain C
layer (tzip_c.h) through ctypes, so no C extension build is needed at
runtime: the shared library (libtzip_c) ships inside the wheel.

Quick start:

    import tzip

    data = open("input.bin", "rb").read()
    compressed = tzip.compress(data)
    assert tzip.decompress(compressed) == data

    tzip.pack("archive.tzip", ["dir/", "file.txt"],
              preset=tzip.Preset.NORMAL, filter=tzip.Filter.X86,
              checksum=tzip.Checksum.SHA256)
    tzip.unpack("archive.tzip", "output_dir")
"""

from __future__ import annotations

import ctypes
import ctypes.util
import enum
import os
import pathlib
import sys
from ctypes import (
    POINTER,
    Structure,
    c_char_p,
    c_int,
    c_size_t,
    c_uint32,
    c_uint8,
    c_void_p,
    pointer,
)

__version__ = "1.11.2"
__author__ = "Llucs"

__all__ = [
    "compress",
    "decompress",
    "compress_file",
    "decompress_file",
    "pack",
    "unpack",
    "version",
    "error_message",
    "Preset",
    "Filter",
    "Checksum",
    "Settings",
    "TzipError",
    "Output",
]


# ---------------------------------------------------------------------------
# Error translation
# ---------------------------------------------------------------------------

class TzipError(RuntimeError):
    """Raised by every tzip operation that returns a non-OK status."""


_ERROR_NAMES = {
    0: "ok",
    1: "io_error",
    2: "file_not_found",
    3: "invalid_signature",
    4: "unsupported_version",
    5: "corrupt_data",
    6: "checksum_mismatch",
    7: "unexpected_end_of_data",
    8: "invalid_argument",
    9: "out_of_memory",
    10: "buffer_too_small",
    11: "entry_not_found",
    12: "duplicate_entry",
    13: "not_open",
    14: "invalid_state",
    15: "exceeds_max_size",
    16: "compression_failed",
    17: "decompression_failed",
    18: "invalid_block_type",
    19: "invalid_huffman_table",
    20: "incomplete_stream",
    21: "path_traversal",
    22: "invalid_encoding",
    23: "invalid_dictionary",
}


def _raise(res) -> None:
    error_code = res.error
    block_idx = res.block_index if hasattr(res, 'block_index') else -1
    has_block = res.has_block_index if hasattr(res, 'has_block_index') else 0
    msg = f"tzip error {error_code} ({_ERROR_NAMES.get(error_code, 'unknown')}): {error_message(error_code)}"
    if has_block:
        msg += f" (block {block_idx})"
    raise TzipError(msg)


# ---------------------------------------------------------------------------
# Enums
# ---------------------------------------------------------------------------

class Preset(enum.IntEnum):
    """Compression preset controlling the parsing strategy."""
    FASTEST = 0   # LZ4-style direct hash table, no chains
    FAST = 1      # cheap hash-chain parsing, no lazy evaluation
    NORMAL = 2    # cost-driven lazy match evaluation
    MAX = 3       # normal + iterative re-partitioning
    RAW = 4       # raw LZ77 blocks, no Huffman modeling (v1.7)


class Filter(enum.IntEnum):
    """Pre-encoding filter for binary/executable data (v1.8)."""
    NONE = 0
    DELTA = 1
    X86 = 2


class Checksum(enum.IntEnum):
    """Per-entry checksum mode (v1.8)."""
    CRC32 = 0
    SHA256 = 1


# ---------------------------------------------------------------------------
# Native structs / library loader
# ---------------------------------------------------------------------------

class _Output(Structure):
    _fields_ = [
        ("data", c_void_p),
        ("size", c_size_t),
        ("error", c_int),
        ("block_index", c_size_t),
        ("has_block_index", c_int),
    ]


class _Result(Structure):
    _fields_ = [
        ("error", c_int),
        ("block_index", c_size_t),
        ("has_block_index", c_int),
    ]


class _Settings(Structure):
    _fields_ = [
        ("preset", c_int),
        ("block_size", c_size_t),
        ("window_size", c_size_t),
        ("hash_bits", c_uint32),
        ("max_chain", c_uint32),
        ("max_chain_lazy", c_uint32),
        ("nice_length", c_uint32),
        ("lazy_match", c_int),
        ("cost_model", c_int),
        ("max_iterations", c_uint32),
        ("parallelism", c_uint32),
        ("raw_mode", c_int),
        ("filter", c_uint8),
        ("checksum", c_uint8),
    ]


class Output:
    """Buffer-producing result returned by compress() and decompress()."""

    __slots__ = ("data", "block_index")

    def __init__(self, data: bytes, block_index: int | None = None) -> None:
        self.data = data
        self.block_index = block_index

    def __eq__(self, other: object) -> bool:
        if isinstance(other, Output):
            return self.data == other.data
        if isinstance(other, (bytes, bytearray)):
            return self.data == other
        return NotImplemented

    def __len__(self) -> int:
        return len(self.data)


def _library_path() -> str:
    """Locate libtzip_c (bundled inside the wheel under python/tzip/ or
    installed next to the package)."""
    here = pathlib.Path(__file__).resolve().parent

    if sys.platform == "win32":
        candidates = ("tzip_c.dll", "libtzip_c.dll")
    elif sys.platform == "darwin":
        candidates = ("libtzip_c.dylib",)
    else:
        candidates = ("libtzip_c.so",)

    for name in candidates:
        for base in (here, here.parent):
            path = base / name
            if path.exists():
                return str(path)

    found = ctypes.util.find_library("tzip_c")
    if not found:
        found = ctypes.util.find_library("tzip_c")
    if found:
        return found

    for name in candidates:
        if ctypes.util.find_library(name.replace("lib", "", 1)):
            break

    raise ImportError(
        "libtzip_c shared library not found. Install the tzip wheel "
        "(which bundles it) or place libtzip_c.so in the package directory."
    )


_lib = ctypes.CDLL(_library_path())

_lib.tzip_c_version.restype = c_char_p
_lib.tzip_c_version.argtypes = []


def _ptr_of(view: memoryview) -> c_void_p:
    """ctypes pointer to a (possibly read-only) contiguous memoryview."""
    raw = bytes(memoryview(view))
    buf = (ctypes.c_char * len(raw)).from_buffer_copy(raw)
    return ctypes.cast(buf, c_void_p)

_lib.tzip_c_error_message.restype = c_char_p
_lib.tzip_c_error_message.argtypes = [c_int]

_lib.tzip_c_compress.restype = _Output
_lib.tzip_c_compress.argtypes = [c_void_p, c_size_t, c_int]

_lib.tzip_c_compress_settings.restype = _Output
_lib.tzip_c_compress_settings.argtypes = [c_void_p, c_size_t, POINTER(_Settings)]

_lib.tzip_c_decompress.restype = _Output
_lib.tzip_c_decompress.argtypes = [c_void_p, c_size_t]

_lib.tzip_c_decompress_settings.restype = _Output
_lib.tzip_c_decompress_settings.argtypes = [c_void_p, c_size_t, POINTER(_Settings)]

_lib.tzip_c_compress_file.restype = _Result
_lib.tzip_c_compress_file.argtypes = [c_char_p, c_char_p, c_int]

_lib.tzip_c_decompress_file.restype = _Result
_lib.tzip_c_decompress_file.argtypes = [c_char_p, c_char_p]

_lib.tzip_c_pack.restype = _Result
_lib.tzip_c_pack.argtypes = [c_char_p, c_char_p]

_lib.tzip_c_pack_settings.restype = _Result
_lib.tzip_c_pack_settings.argtypes = [c_char_p, c_char_p, POINTER(_Settings)]

_lib.tzip_c_unpack.restype = _Result
_lib.tzip_c_unpack.argtypes = [c_char_p, c_char_p, POINTER(c_size_t)]

_lib.tzip_c_free.restype = None
_lib.tzip_c_free.argtypes = [c_void_p]


def _fs(path) -> bytes:
    if isinstance(path, (bytes, bytearray)):
        return bytes(path)
    return os.fsencode(os.fspath(path))


# ---------------------------------------------------------------------------
# Public API
# ---------------------------------------------------------------------------

def version() -> str:
    """Library version string, e.g. "1.8.0"."""
    return _lib.tzip_c_version().decode("ascii")


def error_message(error: int) -> str:
    """Human-readable message for a tzip_c error code."""
    return _lib.tzip_c_error_message(int(error)).decode("utf-8", "replace")


class Settings:
    """Per-file settings for the advanced API. Leave fields at their
    defaults (None) to use the preset defaults."""

    __slots__ = (
        "preset", "block_size", "window_size", "hash_bits", "max_chain",
        "max_chain_lazy", "nice_length", "lazy_match", "cost_model",
        "max_iterations", "parallelism", "raw_mode", "filter", "checksum",
    )

    def __init__(
        self,
        preset: Preset = Preset.NORMAL,
        block_size: int | None = None,
        window_size: int | None = None,
        hash_bits: int | None = None,
        max_chain: int | None = None,
        max_chain_lazy: int | None = None,
        nice_length: int | None = None,
        lazy_match: bool | None = None,
        cost_model: bool | None = None,
        max_iterations: int | None = None,
        parallelism: int | None = None,
        raw_mode: bool | None = None,
        filter: Filter | None = None,
        checksum: Checksum | None = None,
    ) -> None:
        self.preset = preset
        self.block_size = block_size
        self.window_size = window_size
        self.hash_bits = hash_bits
        self.max_chain = max_chain
        self.max_chain_lazy = max_chain_lazy
        self.nice_length = nice_length
        self.lazy_match = lazy_match
        self.cost_model = cost_model
        self.max_iterations = max_iterations
        self.parallelism = parallelism
        self.raw_mode = raw_mode
        self.filter = filter
        self.checksum = checksum

    def _native(self) -> _Settings:
        s = _Settings()
        s.preset = int(self.preset)
        s.block_size = self.block_size or 0
        s.window_size = self.window_size or 0
        s.hash_bits = self.hash_bits or 0
        s.max_chain = self.max_chain or 0
        s.max_chain_lazy = self.max_chain_lazy or 0
        s.nice_length = self.nice_length or 0
        s.lazy_match = 1 if self.lazy_match is True else (2 if self.lazy_match is False else 0)
        s.cost_model = 1 if self.cost_model is True else (2 if self.cost_model is False else 0)
        s.max_iterations = self.max_iterations or 0
        s.parallelism = self.parallelism or 0
        s.raw_mode = 1 if self.raw_mode is True else (2 if self.raw_mode is False else 0)
        s.filter = int(self.filter) if self.filter is not None else 0
        s.checksum = int(self.checksum) if self.checksum is not None else 0
        return s


def _cast_input(data: bytes | bytearray | memoryview | Output):
    """Pointer and length for a read-only input buffer. A previously
    returned Output is accepted so the result of compress() can be fed
    straight into decompress()."""
    raw = data.data if isinstance(data, Output) else bytes(memoryview(data))
    view = memoryview(raw).cast("B")
    return view, len(raw)


def compress(data: bytes | bytearray | memoryview | Output, preset: Preset = Preset.NORMAL,
             settings: Settings | None = None) -> Output:
    """Compress a memory buffer. Returns an Output whose .data carries the
    compressed bytes (with the tzc magic). Raises TzipError on failure."""
    view, size = _cast_input(data)
    if settings is not None:
        out = _lib.tzip_c_compress_settings(_ptr_of(view), size, settings._native())
    else:
        out = _lib.tzip_c_compress(_ptr_of(view), size, int(preset))
    if out.error != 0:
        _raise(out)
    buf = (ctypes.c_char * out.size).from_address(out.data)
    result = Output(bytes(buf))
    result.block_index = out.block_index if out.has_block_index else None
    _lib.tzip_c_free(out.data)
    return result


def decompress(data: bytes | bytearray | memoryview | Output,
               settings: Settings | None = None) -> Output:
    """Decompress a raw tzc stream (with or without the 4-byte magic).
    Raises TzipError on failure."""
    view, size = _cast_input(data)
    if settings is not None:
        out = _lib.tzip_c_decompress_settings(
            _ptr_of(view), size, settings._native())
    else:
        out = _lib.tzip_c_decompress(_ptr_of(view), size)
    if out.error != 0:
        _raise(out)
    buf = (ctypes.c_char * out.size).from_address(out.data)
    result = Output(bytes(buf))
    result.block_index = out.block_index if out.has_block_index else None
    _lib.tzip_c_free(out.data)
    return result


def compress_file(in_file: str, out_file: str, preset: Preset = Preset.NORMAL) -> None:
    """Compress in_file into out_file as a raw tzc stream. Raises
    TzipError on failure."""
    res = _lib.tzip_c_compress_file(_fs(in_file), _fs(out_file), int(preset))
    if res.error != 0:
        _raise(res)


def decompress_file(in_file: str, out_file: str) -> None:
    """Decompress a raw tzc stream file into out_file. Raises TzipError on
    failure."""
    res = _lib.tzip_c_decompress_file(_fs(in_file), _fs(out_file))
    if res.error != 0:
        _raise(res)


def pack(archive_path: str, paths, preset: Preset = Preset.NORMAL,
         filter: Filter = Filter.NONE, checksum: Checksum = Checksum.CRC32,
         settings: Settings | None = None) -> None:
    """Pack the given paths into a .tzip archive. `paths` is a single
    path (string), a list of paths, or a single path pointing at a
    directory. `preset`, `filter` and `checksum` are honored when no
    Settings object is provided; otherwise the Settings object wins."""
    if settings is None:
        settings = Settings(preset=preset, filter=filter, checksum=checksum)
    
    native_settings = settings._native()
    
    def _do_pack(target_path):
        res = _lib.tzip_c_pack_settings(_fs(archive_path), _fs(target_path), pointer(native_settings))
        if res.error != 0:
            _raise(res)

    if isinstance(paths, (str, bytes, bytearray, os.PathLike)):
        _do_pack(paths)
        return

    items = list(paths)
    if not items:
        class _Res:
            error = 8
            has_block_index = 0
        _raise(_Res())
    if len(items) == 1:
        _do_pack(items[0])
        return

    # For multiple paths, we create a temporary staging directory.
    # We resolve the staging root using the archive path's parent to keep it local.
    staging_root = pathlib.Path(os.fspath(archive_path)).parent / ("__tzip_tmp_%d" % os.getpid())
    staging_root.mkdir(parents=True, exist_ok=True)
    try:
        for item in items:
            src = pathlib.Path(os.fspath(item)).resolve()
            # We preserve the original entry name to avoid the "entry_0000" flattening.
            dst = staging_root / src.name
            if not dst.exists():
                os.symlink(str(src), str(dst))
        _do_pack(str(staging_root))
    finally:
        # Clean up symlinks first, then the directory.
        for entry in staging_root.iterdir():
            entry.unlink(missing_ok=True)
        try:
            staging_root.rmdir()
        except OSError:
            pass


def unpack(archive_path: str, output_dir: str) -> int:
    """Unpack a .tzip archive into output_dir. Returns the number of
    extracted entries. Raises TzipError on failure."""
    entries = c_size_t(0)
    res = _lib.tzip_c_unpack(_fs(archive_path), _fs(output_dir), entries)
    if res.error != 0:
        _raise(res)
    return int(entries.value)
