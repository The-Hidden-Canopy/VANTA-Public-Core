# Standard formats and page geometry

Local source-only candidate licensed under Apache-2.0; not a production release.
The C++20 VantaFormats::Formats library has no engine or external dependencies.

- USDA text subset: authored prim/property/value records and text output only.
  No scene composition, resolution, evaluation, runtime admission or USDC crate.
- glTF/GLB container: JSON bytes and optional BIN chunk only. No JSON/schema
  validation, URI resolution, accessor decoding, mesh conversion or scene import.
- Photo metadata: bounded EXIF/IPTC/XMP inspection of caller-provided bytes.
  No pixel decoding, media decompression, image pipeline or metadata upload.
- Font metadata: sfnt/TTC names, metrics, character maps and kern pairs only.
  No outline extraction, shaping, font discovery, installation or rasterization.
- Broadcast Wave metadata: fixed bext fields, bounded RIFF chunk scanning and
  in-memory rewriting with opaque audio payload preservation. No audio decoding,
  DSP, file access, RF64/RIFX/Wave64 or full fmt validation. Dates/times are shape
  checked only; UMID, loudness and coding history are not interpreted.
- Physical print page boxes: exact unit conversions, media/bleed/trim/safety
  rectangles, mark coordinates and effective-DPI checks. No rendering pipeline.

The diagnostic types are minimal data values, not an engine evidence or revision
contract. All tests use synthetic inline data. No images, fonts or binary corpus
are shipped. Callers select resource limits and own their input/output locations.
Parsing success does not imply comprehensive format validation or compatibility.
Unsupported format features need application handling; no security certification,
cross-platform acceptance or full interchange implementation is claimed.

Extraction fixes cover USDA variant nesting/dictionary brackets, integer page-unit
overflow, declared font table bounds and GLB little-endian/alignment/chunk ordering.
See source APIs and regression tests for exact limits and supported subsets.

Build with CMake 3.25+ and a C++20 compiler. Configure outside this source folder,
build with --parallel 2, run CTest, and install normally. Package configuration
does not fetch dependencies or contact external services.

## Stored archives and structural XML

### Stored ZIP reader

A C++20, standard-library-only reader for classic ZIP archives whose members use
method 0 (stored, uncompressed). Lists entries and copies caller-selected member
bytes after checking local metadata and CRC-32. No compression/decompression,
file extraction, filesystem writes, native loading or network operations.

The archive borrows its input span. Keep those bytes alive and immutable until
all archive copies are destroyed. Entry pointers are tied to their archive object.
Open validates the central directory; read validates the selected local header,
payload bounds and checksum. Open alone does not validate all payloads.

Limits bound central-directory entry count and declared member/total byte sizes.
Directory entries are included and consume the same limits. Member names reject
absolute paths, drive prefixes, backslashes, empty components and dot traversal.
This is a lexical filter, not a filesystem security boundary. Symlink mode bits
are metadata only. No extraction API is provided.

Supported flags: UTF-8 name marker only. Names are returned as bytes without
Unicode normalization or encoding validation. Encryption, split disks, ZIP64
sentinels, compressed members and data descriptors are rejected. Archive comments
are skipped. Unknown extra fields are skipped, not interpreted. Central directory
must end immediately before EOCD; EOCD comment must end at EOF. This deliberately
narrow subset is not a general ZIP implementation. Archives with overlapping
member ranges are not rejected globally. CRC-32 is not cryptographic validation.

Allocation exceptions may propagate. Concurrent reads on an immutable instance
are permitted when callers use separate error strings and immutable input bytes.

Build and test these modules with the Formats package above.

### Structural XML subset

`parse_xml_structure` returns owned opening, closing and self-closing tokens with
ordered attribute name/value pairs. It validates a single root, matching closing
tags, unique attributes and byte/token/depth/attribute limits. It uses an iterative
stack rather than recursive descent. No partial tokens escape on failure.

This intentionally small ASCII XML subset supports ordinary ASCII element and
attribute names, quoted values and whitespace between elements. Entities (even
predefined references), namespaces/colons, non-ASCII input, character content,
CDATA and DTD declarations are rejected. Comments and processing instructions
are skipped; processing-instruction/declaration semantics and XML version rules
are not validated. Do not use this as a full XML standards validator. No entity
expansion, external resource resolution, URI loading, domain conversion or schema
execution occurs. Allocation exceptions may propagate. Output owns all strings.

## Plain-text caption interchange

Dependency-free C++20 SubRip and WebVTT plain-text reader/writer using unsigned
64-bit millisecond boundaries. It does not convert frame rates or model a timeline.
Input and output document size, cue count and cue text size are bounded.

SubRip emits numbered cues with CRLF. WebVTT emits a signature and LF, escaping
ampersands and angle brackets. Readers accept UTF-8 BOM and CR/LF/CRLF. UTF-8 bytes
are preserved, not validated or transcoded. SRT indices and optional VTT identifiers
are discarded. Overlaps are allowed; VTT starts must be nondecreasing. Errors return
nullopt and optionally a diagnostic, with no partial cue result.

This is intentionally not a full WebVTT renderer: cue settings, STYLE/REGION blocks,
markup and entities other than amp/lt/gt are rejected rather than silently dropped.
NOTE blocks and signature comments are ignored. Text must be nonempty, have no
blank lines and use LF internally. SubRip text is opaque, including any markup.


## PDF object syntax

A C++20 in-memory lexer for conventional PDF lexical values: null, booleans,
numbers, byte strings, names, arrays, dictionaries, indirect references and
uninterpreted keyword tokens. It parses one value and returns its end offset,
allowing callers to walk a byte sequence without executing content.

This is not a PDF document reader or validator. It does not parse xref tables,
load indirect objects, find pages, decode streams, interpret content operators,
render pixels, load fonts, or perform document conversion. Arbitrary bare tokens
are keywords, including in containers; application-level legality is not checked.
Numbers are IEEE binary64 (FP64) doubles, checked at compile time, and can lose
integer precision. Conversion goes directly to double with no extended-precision
API or fallback. Nonfinite conversion results and out-of-range values (including
underflow that would round a nonzero number to zero) are rejected; representable
subnormal values are accepted. Bare `inf` and `nan` remain uninterpreted keyword
tokens, never numerical values. No FP16/FP32 conversion API is supplied. References are separately
checked unsigned 32-bit object numbers (nonzero) and 16-bit generations. Signed
reference tokens are not combined into references. Duplicate dictionary keys,
malformed escapes, unterminated values and non-PDF numeric syntax are rejected.

Include `vanta/formats/pdf_syntax.hpp` and call `parse_pdf_object(bytes, offset)`.
On success, `object` contains the value and `next_offset` points just after it.
Trailing whitespace and data remain unread. On failure, `error` describes the
problem and `next_offset` is the detection position, always within the input.
String and name values contain bytes, not automatically decoded text. Literal
string line endings are normalized and octal escapes are limited to three digits.

Limits bound total input size, parsed nodes (including dictionary keys), aggregate
stored string/name/keyword bytes, and recursive nesting. The input limit applies
to the entire supplied span, not only the suffix being parsed. Nesting has an
absolute ceiling of 128; allocation failures propagate as standard exceptions.
Per-call limits reset for each parse. Callers walking many values must enforce
their own cumulative limits.


## Wavefront raw records

Bounded OBJ/MTL raw-record parsing and writing is provided without geometry or
material realization. It uses IEEE FP64 numerical scalars and integer index
metadata. See WAVEFRONT-RECORDS.md for supported grammar and strict limits.
