# Wavefront OBJ and MTL records

`vanta/formats/wavefront_records.hpp` provides a bounded C++20 text parser and
canonical writer. It preserves record order, polygon corners, signed authored
indices, object/group/material identifiers and supported MTL values. It does not
create geometry or materials, triangulate polygons, generate normals, resolve
texture/library references, read files or perform coordinate conversions.

Use `wavefront::parse(text, wavefront::Format::obj)` or `Format::mtl`. A successful
result contains a `Document`; failure contains a diagnostic and no partial
document. `write(document)` validates caller-created records and returns canonical
text or a diagnostic with no partial text. Names are opaque strings, not paths
approved for file access. The caller must apply its own path/access policy before
resolving a reference. Exceptions from memory exhaustion are not translated.

## Supported subset

- OBJ: `v` (3 or 4 scalars), `vt` (1 through 3), `vn` (3), `f` (3 or more corners),
  `o`, `g`, `usemtl`, `mtllib`, `s` (off or unsigned integer).
- Face corners: `v`, `v/vt`, `v//vn`, `v/vt/vn`. Zero and out-of-range indices are
  errors. Positive and negative indices must reference preceding records in their
  respective channels. No forward references. Polygon and corner ordering are
  retained, including repeated/degenerate corners; no geometry checks occur.
- `g` permits zero or multiple names; `o` permits zero or one. `usemtl` requires
  one; `mtllib` permits one or more. Names and filenames cannot contain whitespace.
- MTL: `newmtl`, RGB `Ka/Kd/Ks/Ke/Tf`, scalar `Ns/Ni/d/Tr/illum`, single bare filename
  `map_Ka/map_Kd/map_Ks/map_Ke/map_Ns/map_d/bump/map_Bump/disp/decal`.
  Properties require a preceding `newmtl`. Duplicate properties and material names
  remain separate records. No precedence or conversion is applied to `d` and `Tr`.
- MTL scalar bounds: `Ns` 0–1000, `Ni` 0.001–10, `d/Tr` 0–1, integral `illum` 0–10.
  RGB triples are finite but otherwise unclamped. Zero-length normals are retained.
- Numeric values use IEEE binary64 (FP64); a compile-time check requires it.
  Integer indices and counts are structural metadata. Decimal and exponent syntax
  is accepted; NaN, infinity, overflow and unrepresentable underflow are rejected.

Unknown records are errors, not ignored. Lines/points, free-form surfaces, vertex
colors, spectral/XYZ MTL colors, map options, quoted/escaped names, continuations
and non-ASCII input are unsupported. Comments and whitespace are not retained.
ASCII comments beginning with `#`, CRLF and LF line endings are accepted.
The writer emits LF and shortest roundtrippable numeric text; authored spelling
is not retained. `+` may normalize away, while signed relative indices are retained.

## Resource limits

Defaults: 16 MiB input/output, 64 KiB physical line (excluding LF, including CR),
100,000 records, 4,096 tokens per record including the tag, 4,096 bytes per token.
Consequently a default polygon has at most 4,095 corners. Comments still consume
input/line bytes. All limits are configurable with `Limits`; zero is a real limit.
Caller-supplied documents are checked before returning output. The writer performs
a bounded parse of its serialized result to verify schema and index consistency.
The entire input and output are in memory; this is not a streaming interface.

Diagnostics use 1-based physical input lines, or output record numbers for writer
field errors; whole-document errors use zero. Unsupported input is intentionally
rejected rather than claiming full Wavefront compatibility.
