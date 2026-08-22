# Security Policy

## Supported versions

Only the latest released version of TZIP receives security fixes. Releases are
tagged as `vX.Y.Z` on GitHub; check the [releases
page](https://github.com/llucs/tzip/releases) and upgrade promptly when a
security advisory is published.

## What qualifies as a security issue

TZIP is a compression library that consumes untrusted data (compressed
streams and archive files). A report is a security issue if a crafted input
can cause behavior that goes beyond a typed `tzip::error_code` failure. The
most relevant classes are:

| Category | Examples |
| --- | --- |
| Memory safety | Out-of-bounds reads/writes, use-after-free, integer overflow in size calculations |
| Unbounded resource use | Quadratic decompression blow-up, uncontrolled memory allocation, infinite loops |
| Archive semantics abuse | Entries that escape the extraction directory despite the traversal guard, mode/mtime misuse leading to privilege issues |
| Undefined behavior | Any input triggering UB that the library was designed to reject with `corrupt_data` or similar |

A failure that returns a proper typed error (for example `corrupt_data` on a
flipped bit) is the *expected* behavior, not a vulnerability.

## Reporting a vulnerability

Do **not** open a public issue for security problems. Instead:

1. Open a **private security advisory** on GitHub
   ([Security → Advisories](https://github.com/llucs/tzip/security/advisories)), or
2. Contact the maintainer, **Llucs**, directly through the repository's
   issue tracker marked as confidential.

Include a minimal reproducer (a crafted input file plus the command or API
call that triggers the issue) and, if you can, the sanitizer output
(`-fsanitize=address,undefined` builds are welcome). Reports are
acknowledged as quickly as possible and triaged within a few days.

## How reports are handled

1. The report is acknowledged and triaged privately.
2. If the issue is confirmed, a fix is developed on a private branch.
3. A new release with the fix is published, followed by a public advisory
   that credits the reporter (unless the reporter prefers to remain
   anonymous).

## Defensive design notes

TZIP was designed defensively against untrusted input: every entry, block,
index, and archive layer carries its own CRC-32 and is verified before use;
all decompression failures surface as typed `std::expected` errors instead
of exceptions or silent corruption; length and distance codes clamp to their
final symbols instead of wrapping; and archive names are checked against
path traversal on extraction. The test suite includes negative/error-path
coverage for each typed error. These mechanisms reduce but do not eliminate
risk; fuzzing remains a complementary line of defense (see `TESTING.md` for
the fuzzing pointers).
