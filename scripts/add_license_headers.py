#!/usr/bin/env python3
# Insert the LZ4-style BSD 2-Clause license header (adapted for TZIP) into
# every C/C++ source and header file that lacks one.
import os
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADER = """/*
   TZIP — Turbo ZIP. Single-header, zero-dependency lossless compression
   library and archive format for C++26.
   Copyright (c) Llucs. All rights reserved.

   BSD 2-Clause License (http://www.opensource.org/licenses/bsd-license.php)

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are
   met:

       * Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
       * Redistributions in binary form must reproduce the above
   copyright notice, this list of conditions and the following disclaimer
   in the documentation and/or other materials provided with the
   distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
   OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
   THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
   (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/
"""

MARKERS = ("Copyright (c) Llucs", "Copyright (c) 2024-2025 Llucs")

def needs_header(path: pathlib.Path) -> bool:
    try:
        text = path.read_text(encoding="utf-8")
    except UnicodeDecodeError:
        return False
    if not text.strip():
        return True
    return not any(m in text[:2000] for m in MARKERS)

def add_header(path: pathlib.Path) -> None:
    text = path.read_text(encoding="utf-8")
    if text.startswith(HEADER):
        return
    if text.startswith("#include"):
        text = HEADER + text
    else:
        text = HEADER + "\n" + text
    path.write_text(text, encoding="utf-8")

def main() -> None:
    changed = []
    for pattern in ("*.hpp", "*.cpp"):
        for path in ROOT.rglob(pattern):
            if "build" in path.parts:
                continue
            if needs_header(path):
                add_header(path)
                changed.append(str(path.relative_to(ROOT)))
    print("header added to", len(changed), "files:")
    for c in changed:
        print(" -", c)

if __name__ == "__main__":
    main()
