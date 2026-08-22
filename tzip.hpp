// TZIP v1.7.0 — Turbo ZIP. Header-only entry point for the TZIP lossless
// compression library and archive format.
//
// Include this header to use the full public API:
//
//     #include "tzip.hpp"
//
// The detail/ headers implement the tzc codec and the archive format. They
// are internal and unstable; only tzip.hpp is a stable public API.
//
// Copyright (c) Llucs. Licensed under the BSD 2-Clause License — see LICENSE.
#ifndef TZIP_HPP
#define TZIP_HPP

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <cstdio>
#include "detail/print_compat.hpp"
#include "detail/span_compat.hpp"
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "detail/error.hpp"
#include "detail/version.hpp"
#include "detail/le.hpp"
#include "detail/crc32.hpp"
#include "detail/hash.hpp"
#include "detail/bits.hpp"
#include "detail/codes.hpp"
#include "detail/huffman.hpp"
#include "detail/token.hpp"
#include "detail/strategy.hpp"
#include "detail/match_finder.hpp"
#include "detail/block_codec.hpp"
#include "detail/archive_format.hpp"
#include "detail/archive.hpp"
#include "detail/stream.hpp"
#include "detail/api.hpp"
#include "detail/dictionary.hpp"
#include "detail/dictionary_builder.hpp"

#endif // TZIP_HPP
