"""
setup.py for the tzip Python wheel.

Builds the plain-C binding layer (tzip_c.cpp + tzip_c.h) into the
platform-appropriate shared library (libtzip_c.so / libtzip_c.dylib /
tzip_c.dll) and bundles it alongside the pure-Python ctypes wrapper,
so the wheel is a universal pure-data wheel (no ABI-tagged C extension).

The shared library is compiled from the amalgamated tzip_single.hpp
when present (zero-include tree), falling back to the header tree. The
dialect detection mirrors the CMake build: it prefers -std=gnu++26,
then -std=gnu++20, then -std=gnu++17, matching the library's own
C++17/20/26 compatibility contract.

Build:  python3 setup.py bdist_wheel
Test:   python3 -m unittest discover tests/
"""

import os
import pathlib
import re
import shutil
import subprocess
import sys

try:
    from setuptools import setup
    from setuptools.command.build_py import build_py
except ImportError:
    from distutils.core import setup
    from distutils.command.build_py import build_py

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent  # the tzip source tree (python/ is a subdirectory)

PROJECT_NAME = "tzip"
def _extract_version():
    version_hpp = (ROOT / "detail" / "version.hpp").read_text()
    major = re.search(r"k_version_major = ([0-9]+);", version_hpp).group(1)
    minor = re.search(r"k_version_minor = ([0-9]+);", version_hpp).group(1)
    patch = re.search(r"k_version_patch = ([0-9]+);", version_hpp).group(1)
    return f"{major}.{minor}.{patch}"

PROJECT_VERSION = _extract_version()
PROJECT_DESCRIPTION = (
    "Python bindings for TZIP (Turbo ZIP), a header-only, zero-dependency "
    "lossless compression library and archive format"
)
PROJECT_AUTHOR = "Llucs"
PROJECT_LICENSE = "BSD-2-Clause"
PROJECT_URL = "https://github.com/llucs/tzip"


# ---------------------------------------------------------------------------
# Shared-library build
# ---------------------------------------------------------------------------

_DIALECT_PREFERENCES = ["gnu++26", "gnu++20", "gnu++17"]


def _detect_dialect(cxx: str) -> str:
    """Return the best supported -std= dialect for the C++ compiler."""
    for dialect in _DIALECT_PREFERENCES:
        rc = subprocess.run(
            [cxx, f"-std={dialect}", "-x", "c++", "-E", "-"],
            input=b"int main(){}", capture_output=True, check=False,
        )
        if rc.returncode == 0:
            return dialect
    raise RuntimeError(
        f"{cxx} supports none of {_DIALECT_PREFERENCES}; upgrade your compiler"
    )


def _detect_compiler() -> str:
    for candidate in ("g++-14", "g++", "c++"):
        if shutil.which(candidate):
            return candidate
    raise RuntimeError("no C++ compiler found on PATH")


def _source_base() -> pathlib.Path:
    """Single-file distribution preferred (zero include-tree exposure),
    falling back to the header tree."""
    for base in (ROOT, ROOT / "build"):
        if (base / "tzip_single.hpp").exists():
            return base
    return ROOT


def build_shared_library(out: pathlib.Path) -> pathlib.Path:
    """Compile tzip_c.cpp into out/tzip_c shared library. Returns the
    artifact path."""
    cxx = _detect_compiler()
    dialect = _detect_dialect(cxx)

    src = ROOT / "tzip_c.cpp"
    if not src.exists():
        raise FileNotFoundError(f"tzip_c.cpp missing at {src}")

    out.mkdir(parents=True, exist_ok=True)

    if sys.platform == "win32":
        target = out / "tzip_c.dll"
        shared_flag = "-shared"
    elif sys.platform == "darwin":
        target = out / "libtzip_c.dylib"
        shared_flag = "-dynamiclib"
    else:
        target = out / "libtzip_c.so"
        shared_flag = "-shared"

    base = _source_base()
    include_flag = f"-I{base}"
    if base.exists() and (base / "tzip_single.hpp").exists():
        include_flag = f"-I{base}"

    cmd = [
        cxx, "-O2", "-fPIC", shared_flag,
        f"-std={dialect}", include_flag, str(src),
        "-pthread", "-lstdc++", "-o", str(target),
    ]
    result = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        raise RuntimeError(f"failed to build libtzip_c with {cxx} "
                           f"(-std={dialect}); see error output above")
    return target


class build_py_tzip(build_py):
    """Build the shared library into the package directory before
    byte-compiling the wrapper module."""

    def run(self) -> None:
        pkg_dir = pathlib.Path(self.get_package_dir(PROJECT_NAME))
        if not pkg_dir.is_absolute():
            pkg_dir = pathlib.Path(self.build_lib) / pkg_dir
        build_shared_library(pkg_dir)
        build_py.run(self)
        _exclude_tests_from_build(self)


import setuptools


def _exclude_tests_from_build(build_instance):
    """Prune the tests/ directory from the wheel build root so the sibling
    test suite never ships inside the package."""
    tests_root = pathlib.Path(build_instance.build_lib) / "tests"
    if tests_root.exists():
        shutil.rmtree(tests_root)


# ---------------------------------------------------------------------------
# Packaging metadata
# ---------------------------------------------------------------------------

README = ROOT / "README.md"
long_description = ""
if README.exists():
    text = README.read_text(encoding="utf-8", errors="replace")
    marker = re.search(r"^## .*", text, flags=re.M)
    long_description = text if not marker else text[marker.start():]

setup(
    name=PROJECT_NAME,
    version=PROJECT_VERSION,
    description=PROJECT_DESCRIPTION,
    long_description=long_description,
    long_description_content_type="text/markdown",
    author=PROJECT_AUTHOR,
    url=PROJECT_URL,
    license=PROJECT_LICENSE,
    license_files=(os.path.relpath(ROOT / "LICENSE", HERE),),
    python_requires=">=3.8",
    packages=[PROJECT_NAME],
    package_dir={PROJECT_NAME: "tzip"},
    package_data={PROJECT_NAME: [
        "libtzip_c.so", "libtzip_c.dylib", "tzip_c.dll",
    ]},
    zip_safe=False,
    cmdclass={"build_py": build_py_tzip},
    classifiers=[
        "Development Status :: 5 - Production/Stable",
        "Intended Audience :: Developers",
        "License :: OSI Approved :: BSD License",
        "Programming Language :: Python :: 3",
        "Programming Language :: Python :: 3.8",
        "Programming Language :: Python :: 3.9",
        "Programming Language :: Python :: 3.10",
        "Programming Language :: Python :: 3.11",
        "Programming Language :: Python :: 3.12",
        "Programming Language :: Python :: 3.13",
        "Topic :: System :: Archiving :: Compression",
    ],
)
