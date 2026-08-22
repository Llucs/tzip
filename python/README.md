# tzip — Python bindings for TZIP (Turbo ZIP)

Python bindings for [TZIP](https://github.com/llucs/tzip), a header-only,
zero-dependency lossless compression library and archive format (C++26 core
with C++17/20 compatibility). The wheel ships a compiled plain-C binding
layer (`tzip_c`) behind a dependency-free `ctypes` wrapper, so there is no
Python C extension build at runtime.

## Features

- `compress()` / `decompress()` roundtrip with all five presets
- `pack()` / `unpack()` for `.tzip` archives (v1.8 wire format)
- v1.8 pre-encoding filters (`delta`, `x86`) and optional SHA-256 entry
  checksums exposed through the `Settings` / `pack()` options
- Typed `TzipError` exceptions with human-readable messages
- Zero Python runtime dependencies; the shared library is bundled in the
  wheel

## Quick start

```python
import tzip

data = b"hello world " * 100_000
compressed = tzip.compress(data, tzip.Preset.NORMAL)
assert tzip.decompress(compressed.data) == data

tzip.pack("archive.tzip", "directory/",
          preset=tzip.Preset.MAX,
          filter=tzip.Filter.X86,
          checksum=tzip.Checksum.SHA256)
entries = tzip.unpack("archive.tzip", "output_dir")
```

## Building from source

```bash
python3 setup.py bdist_wheel
# or
python3 -m build --wheel
```

The build compiles `tzip_c.cpp` from the TZIP source tree into the
platform shared library (requires a C++ compiler; g++ 14+ or any
C++17-or-newer compiler).

## Testing

```bash
python3 -m unittest discover tests/
```

## License

BSD 2-Clause — see the TZIP `LICENSE` file in the project root.
