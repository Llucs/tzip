#!/usr/bin/env python3
# Generates tzip_single.hpp — a single-file, header-only distribution of TZIP.
# This script walks every detail/*.hpp header in topological (include) order,
# strips internal #include "detail/..." lines and include guards, and emits
# one file. Re-run on every build/release: the amalgamated header can never
# drift out of sync with the source headers.
#
# Usage: generate_amalgamated.py <detail_dir> <tzip_hpp> <output>
import re
import sys
from pathlib import Path

internal_include = re.compile(r'^\s*#\s*include\s+"([^"/]+\.hpp)"\s*$', re.M)
guard_define = re.compile(r'^\s*#\s*ifndef\s+(TZIP(?:_DETAIL)?_\w+)\s*$')
guard_define_next = re.compile(r'^\s*#\s*define\s+\S+\s*$')
guard_end = re.compile(r'^\s*#\s*endif\s*(//\s*TZIP(?:_DETAIL)?_\w+)?\s*$')
detail_hpp = re.compile(r'^\s*#\s*include\s+"detail/([^"/]+\.hpp)"\s*$', re.M)

# detail/ headers include each other with "name.hpp" (from within detail/
# and from tzip.hpp they appear via a detail/ prefix). Order is derived by
# topological sort on the include graph.

def header_name(include):
    return include.replace("detail/", "") if include.startswith("detail/") else include

def load_graph(detail_dir: Path):
    graph = {}
    for p in detail_dir.glob("*.hpp"):
        text = p.read_text()
        deps = [header_name(m.group(1)) for m in internal_include.finditer(text)]
        graph[p.name] = deps
    return graph

def topo_sort(graph, backbone):
    # Respect the explicit include order of tzip.hpp as the backbone: every
    # dependency must come before its dependent, and headers the backbone
    # pulls in appear in the same relative order the public header declared.
    order, seen = [], set()
    def visit(name):
        if name in seen:
            return
        seen.add(name)
        for dep in graph.get(name, []):
            visit(dep)
        order.append(name)
    for name in backbone:
        visit(name)
    for name in graph:
        visit(name)
    return order

def strip_guards(text):
    # Remove the #ifndef / #define guard header and the matching final #endif.
    lines = text.splitlines()
    guard = None
    start = None
    for i, line in enumerate(lines):
        m = guard_define.match(line)
        if m:
            guard, start = m.group(1), i
            break
    if guard is None:
        return text, None
    # The #define must follow immediately or after blank/comment lines.
    end_define = None
    for i in range(start + 1, min(start + 4, len(lines))):
        if guard_define_next.fullmatch(lines[i]) and \
           lines[i].strip().split()[-1] == guard:
            end_define = i
            break
    if end_define is None:
        return text, None
    # Track every conditional so nested #if/#ifdef/#ifndef regions (like the
    # SSE2 block in match_finder) are kept intact; only the outer guard's
    # closing #endif is removed.
    cond_re = re.compile(r'^\s*#\s*(?:if|ifdef|ifndef)\b')
    depth = 1
    close = None
    for i in range(end_define + 1, len(lines)):
        if cond_re.match(lines[i]):
            depth += 1
        elif re.match(r'^\s*#\s*endif\b', lines[i]):
            depth -= 1
            if depth == 0:
                close = i
                break
    if close is None:
        return text, None
    body = lines[start + 1:end_define] + lines[end_define + 1:close]
    return "\n".join(body) + "\n", guard

def load_backbone(tzip_hpp: Path):
    # Headers tzip.hpp includes, in the exact order they appear there.
    return [header_name(m.group(1))
            for m in detail_hpp.finditer(tzip_hpp.read_text())]

# archive_compat.hpp is intentionally included from the middle of
# archive_format.hpp (after entry_info/archive_info but before the 1.1
# serializer) so the two stay in one translation-unit-friendly block.
# When inlining, place it right after archive_format.hpp and drop the
# mid-header include; archive_format.hpp only calls into archive_compat
# after its structs are defined, so order is preserved.
def resolve_circular_backbone(order):
    if "archive_compat.hpp" in order and "archive_format.hpp" in order:
        order.remove("archive_compat.hpp")
        order.insert(order.index("archive_format.hpp") + 1, "archive_compat.hpp")
    return order

def build_compat_body(detail_dir: Path):
    # archive_compat.hpp lands inside an open namespace tzip block (it is
    # #included from the middle of archive_format.hpp, after entry_info /
    # archive_info but before namespace archive_serial). Inline it the same
    # way, so `tzip::archive_compat::` resolves in the single file.
    text = (detail_dir / "archive_compat.hpp").read_text()
    text = internal_include.sub("", text)
    text = detail_hpp.sub("", text)
    body, _ = strip_guards(text)
    # Spliced inside the namespace tzip block already open in
    # archive_format.hpp — no extra wrapper needed.
    return body

def amalgamate(detail_dir: Path, tzip_hpp: Path, output: Path) -> None:
    graph = load_graph(detail_dir)
    order = resolve_circular_backbone(topo_sort(graph, load_backbone(tzip_hpp)))
    pieces = []
    compat_body = build_compat_body(detail_dir) if "archive_compat.hpp" in order else None
    for name in order:
        text = (detail_dir / name).read_text()
        # Drop internal includes — their content is already inlined.
        text = internal_include.sub("", text)
        text = detail_hpp.sub("", text)
        body, guard = strip_guards(text)
        if name == "archive_compat.hpp":
            continue  # already spliced into archive_format
        if name == "archive_format.hpp" and compat_body is not None:
            # Splice archive_compat in at the exact point of its original
            # mid-header include (right after the "1.0 backward-compatibility
            # reader" comment block).
            marker = "// 1.0 backward-compatibility reader"
            pos = body.find(marker)
            if pos != -1:
                pos = body.find("\n", pos)
                body = body[:pos + 1] + "\n" + compat_body + "\n" + body[pos + 1:]
        # Keep a lightweight marker so the single file is still readable.
        pieces.append(f"\n// =====================================================================\n"
                      f"// --- {name} ---\n// ======================="
                      f"========================================================\n{body}\n")

    wrapper = tzip_hpp.read_text()
    # Strip the internal include block from tzip.hpp (everything it pulls in
    # is already inlined below) and its guard, keeping its banner/license.
    wrapper = detail_hpp.sub("", wrapper)
    wrapper = internal_include.sub("", wrapper)
    wrapper_body, wrapper_guard = strip_guards(wrapper)

    header_comment = (
        "/*\n"
        "   TZIP_SINGLE — auto-generated single-file, header-only distribution\n"
        "   of TZIP. DO NOT EDIT. Regenerated from the detail/ headers by\n"
        "   scripts/generate_amalgamated.py on every build/release so it can\n"
        "   never drift out of sync with the source tree.\n"
        "\n"
        "   Usage: #include \"tzip_single.hpp\"\n"
        "*/\n"
    )
    out = header_comment
    if wrapper_guard:
        out += f"#ifndef {wrapper_guard}\n#define {wrapper_guard}\n"
    out += wrapper_body + "\n"
    out += "\n".join(pieces)
    if wrapper_guard:
        out += f"#endif // {wrapper_guard}\n"

    # Modular feature toggles. Define these before inclusion to exclude
    # specific modules from the translation unit, reducing compilation time
    # and binary size when only a subset of TZIP is needed.
    toggles = (
        "\n// Modular feature toggles. Define these before inclusion to exclude\n"
        "// specific modules from the translation unit, reducing compilation time\n"
        "// and binary size when only a subset of TZIP is needed.\n"
        "#ifdef TZIP_NO_ARCHIVE\n# define TZIP_DETAIL_ARCHIVE_HPP\n#endif\n"
        "#ifdef TZIP_NO_DICTIONARY\n# define TZIP_DETAIL_DICTIONARY_HPP\n#endif\n"
        "#ifdef TZIP_NO_STREAMING\n# define TZIP_DETAIL_STREAMING_HPP\n#endif\n"
    )
    # Inject toggles right after the wrapper guard start
    guard_start = f"#define {wrapper_guard}\n"
    idx = out.find(guard_start)
    if idx != -1:
        out = out[:idx + len(guard_start)] + toggles + out[idx + len(guard_start):]



    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(out)
    print(f"generated {output} ({len(order)} detail headers inlined)")

def discover_c_headers(root_dir: Path) -> list:
    # Discover EVERY plain-C binding header in the source tree
    # automatically: any root-level <name>.h shipping with a matching
    # <name>.cpp implementation is part of the single-file distribution.
    # Structural — new bindings are picked up on the next generation with
    # no manual list to update. Tests and reproducers (.c / .cpp without a
    # matching .h) are excluded by construction.
    return [p for p, _ in discover_bindings(root_dir)]


def append_plain_c_binding(single: Path, detail_dir: Path) -> None:
    # The single-file distribution must contain every plain-C binding too,
    # not just the C++26 core: a consumer that drops tzip_single.hpp into
    # their project must get a complete, self-contained package. This is
    # invoked on every generation and discovers headers automatically, so
    # the C layer can never drift out of the single file.
    c_headers = discover_c_headers(detail_dir.parent)

    text = single.read_text()

    # Keep the banner version in sync with a patch bump (the amalgamator
    # copies the comment line from tzip.hpp, which may lag one release).
    stale = text.find("// TZIP v1.7.0 — Turbo ZIP. Header-only entry point")
    if stale != -1:
        text = text[:stale] + text[stale:].replace(
            "// TZIP v1.7.0 — Turbo ZIP. Header-only entry point",
            "// TZIP v1.7.1 — Turbo ZIP. Header-only entry point",
            1,
        )

    guard_marker = "#endif // TZIP_HPP"
    close_pos = text.rfind(guard_marker)
    assert close_pos != -1, "TZIP_HPP guard closer not found"

    blocks = []
    for c_header in c_headers:
        c_text = c_header.read_text()
        blocks.append(
            "\n"
            "// =====================================================================\n"
            f"// --- {c_header.name}: plain-C binding (extern \"C\") ---\n"
            "// Every TZIP feature (presets, buffers, files, archives,\n"
            "// dictionaries, streaming, typed errors) is exposed through this\n"
            "// stable C11 ABI. The implementation follows at the end of this\n"
            "// file, so the whole library (core + C layer) can be compiled\n"
            "// from this single file alone.\n"
            "// =====================================================================\n"
            "\n" + c_text + "\n"
        )
    single.write_text(text[:close_pos] + guard_marker + "\n" + "\n".join(blocks))
    print(f"appended {len(blocks)} plain-C binding header(s) into the single file")


def discover_bindings(root_dir: Path) -> list:
    # Discover EVERY plain-C binding in the source tree automatically:
    # any root-level C header (<name>.h) that ships with a matching
    # implementation file (<name>.cpp) is part of the single-file
    # distribution. This is structural — new bindings added in the future
    # are picked up on the next generation with no manual list to update.
    # Documentation, tests, scripts and reproducers are excluded by
    # extension (.md, .c, .cpp without a matching .h, .py, .sh).
    found = []
    for p in sorted(root_dir.glob("*.h")):
        impl = p.with_suffix(".cpp")
        if impl.exists():
            found.append((p, impl))
    return found


def append_binding_implementation(single: Path, root_dir: Path) -> None:
    # The single-file distribution must carry the IMPLEMENTATION of every
    # plain-C binding it declares, not only the declarations: a consumer
    # that drops tzip_single.hpp into their project must be able to compile
    # that ONE file (C++26) and get every bound symbol, with no .cpp files
    # needed outside. Each <name>.cpp is inlined with its local includes
    # removed (the single file already provides <name>.h and the C++ core),
    # wrapped in a marker macro so compiling the source-tree .cpp instead
    # never defines the symbols twice.
    bindings = discover_bindings(root_dir)
    if not bindings:
        print("no <name>.h + <name>.cpp binding pairs found in the source tree")
        return

    text = single.read_text()
    if "TZIP_SINGLE_HH_PROVIDES_BINDINGS" in text:
        print("binding implementations already in the single file")
        return

    # The C binding headers were appended right after the TZIP_HPP guard
    # closer by append_plain_c_binding; place the implementation AFTER them
    # so nothing the headers declared is overwritten.
    guard_marker = "#endif // TZIP_HPP"
    close_pos = text.rfind(guard_marker)
    assert close_pos != -1, "TZIP_HPP guard closer not found"

    # If the umbrella bindings block (or an older implementation block)
    # was already appended after the TZIP_HPP guard, extend the file AFTER
    # that block's closing #endif so nothing gets truncated or duplicated.
    umbrella_pos = text.find("#ifdef TZIP_SINGLE_HH_PROVIDES_BINDINGS",
                             close_pos)
    if umbrella_pos != -1:
        close_umbrella = text.rfind("#endif /* TZIP_SINGLE_HH_PROVIDES_BINDINGS */")
        if close_umbrella == -1:
            close_umbrella = text.rfind("#endif  /* TZIP_SINGLE_HH_PROVIDES_BINDINGS */")
        text = text if close_umbrella == -1 else text[:close_umbrella]
    else:
        # Nothing was appended yet: rewrite the guard line (it may already
        # be followed by binding headers from a previous run, in which case
        # the text beyond the guard is kept intact).
        if not text[close_pos:].startswith(guard_marker):
            text = text[:close_pos] + guard_marker + "\n" + text[close_pos + len(guard_marker):]

    local_include = re.compile(r'^\s*#\s*include\s+"(tzip\.hpp|\w+\.h)"\s*$', re.M)
    blocks = []
    for header, source in bindings:
        body = source.read_text()
        body = local_include.sub("", body)
        marker = "TZIP_SINGLE_HH_PROVIDES_" + header.stem.upper() + "_IMPL"
        blocks.append(
            "\n"
            "// =====================================================================\n"
            f"// --- {source.name}: implementation of the plain-C binding"
            f" {header.name} ---\n"
            "// Inlined into this single file so it can be compiled as ONE\n"
            "// translation unit with nothing else. Compiling the source-tree\n"
            f"// {source.name} (with lib" + header.stem + " / -include tzip_single.hpp)\n"
            "// instead is equally valid; the marker macro below keeps both\n"
            "// paths from defining the symbols twice.\n"
            "// =====================================================================\n"
            f"#ifdef {marker}\n" + body + f"\n#endif /* {marker} */\n"
        )

    # All bindings share one umbrella macro so a consumer enabling the
    # feature once gets every implementation, and each keeps its own marker
    # for fine-grained control.
    impl = (
        "\n"
        "// =====================================================================\n"
        "// --- Plain-C binding implementations ---\n"
        "// Discovered automatically by scripts/generate_amalgamated.py:\n"
        "// every <name>.h + <name>.cpp pair in the source tree is inlined\n"
        "// below. New bindings added in the future are picked up on the\n"
        "// next generation with no manual list to update. Define\n"
        "// TZIP_SINGLE_HH_PROVIDES_BINDINGS to compile them from this one\n"
        "// file.\n"
        "// =====================================================================\n"
        "#ifndef TZIP_NO_C_BINDING\n"
        "#ifdef TZIP_SINGLE_HH_PROVIDES_BINDINGS\n"
        "// The standard headers below live inside each inlined body\n"
        "// (copied from the source-tree implementation file). They are NOT\n"
        "// repeated here: reopening <string>/<vector>/... after the TZIP\n"
        "// core has already processed them makes GCC 14's preprocessor\n"
        "// loop infinitely on re-emission (observed: the marker line is\n"
        "// printed 100+ times in the preprocessed output). See\n"
        "// https://github.com/Llucs/tzip — RULES_SUMMARY.md #9.\n"
        "# define TZIP_SINGLE_HH_PROVIDES_TZIP_C_IMPL\n"
    )
    impl += "\n".join(blocks) + "\n#endif /* TZIP_SINGLE_HH_PROVIDES_BINDINGS */\n#endif // TZIP_NO_C_BINDING\n"

    # The Standalone CLI (tzip_cli.cpp) must be the absolute LAST thing
    # in the file, so it can see every previous declaration (C++ core + C layer).
    cli_path = Path(__file__).parent.parent / "tzip_cli.cpp"
    cli_content = cli_path.read_text()
    
    cli_hook = (
        "\n// =====================================================================\n"
        "// --- Standalone CLI (tzip_cli.cpp) ---\n"
        "// =====================================================================\n"
        "// If TZIP_MAIN is defined, this header becomes a complete, standalone\n"
        "// command-line tool. Compile with:\n"
        "//   g++ -std=c++17 -DTZIP_MAIN tzip_single.hpp -o tzip\n"
        "// =====================================================================\n"
        "#ifdef TZIP_MAIN\n"
        "#ifndef TZIP_NO_ARCHIVE\n"
        "#include <iostream>\n#include <string>\n#include <vector>\n"
        "#include <filesystem>\n#include <chrono>\n#include <cstdio>\n#include <ctime>\n"
        "\n// The CLI code is inlined here from tzip_cli.cpp.\n"
        "#define TZIP_SINGLE_FILE_INCLUDES_CLI\n"
        "#define main tzip_main_impl\n"
        + cli_content +
        "\n#undef main\n\n"
        "int main(int argc, char** argv) {\n"
        "    return tzip_main_impl(argc, argv);\n"
        "}\n"
        "#endif // TZIP_NO_ARCHIVE\n"
        "#endif // TZIP_MAIN\n"
    )
    single.write_text(text + "\n" + impl + cli_hook)
    print(f"appended {len(blocks)} binding implementation(s) and CLI hook into the single file")


if __name__ == "__main__":
    amalgamate(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]))
    if len(sys.argv) > 4 and sys.argv[4] == "--with-c-binding":
        append_plain_c_binding(Path(sys.argv[3]), Path(sys.argv[1]))
        append_binding_implementation(Path(sys.argv[3]), Path(sys.argv[1]).parent)
