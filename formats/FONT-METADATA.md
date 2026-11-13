# Font metadata reader

Source-only local review candidate for standard sfnt/TTC font tables. Caller-owned
byte arrays supply names, face count, glyph count, horizontal/vertical metrics,
character-map lookup (formats 0, 4, 6, 12), and classic format-0 kerning pairs.
It neither installs/discovers fonts nor fetches files. No fonts are included.

This is not a font engine: no outline extraction, geometric transforms, shaping,
GSUB/GPOS, bidi, hinting or rasterization. Unsupported table features are unavailable.
The size cap is 64 MiB; callers own higher-level resource budgets. Malformed name
surrogates become U+FFFD and Mac names only preserve ASCII. No full font validation
or sanitizer/security guarantee is implied.

Tests use synthetic fixtures only: cmap 0/4/6/12, sfnt names/metrics/kern, one-face TTC,
truncations, declared-table boundaries, invalid indices/Unicode, and deterministic
byte corruption. Real-world font compatibility still needs broader acceptance.
The included source is Apache-2.0 licensed; see LICENSE and ATTRIBUTION.md.
This is not a production release or a complete historical provenance audit.
