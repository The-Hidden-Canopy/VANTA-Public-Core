# VANTA Public Core attribution and source scope

VANTA Public Core's included public source and documentation are licensed under
Apache-2.0. See LICENSE. Existing notices remain applicable. This informational
record does not add restrictions to that license or assert a new copyright
owner/year for every file. Individual packages contain only their own subset.

## Recorded source relationships

- The SDK is a clean-break public callback ABI with local-service registries.
  The previous private compatibility catalog, context, codecs, World/event
  proxies and context-coupled helpers were removed. Generic plugin lifecycle
  declarations remain. The managed package metadata names The Hidden Canopy
  as author; this metadata is an indicator, not an assignment ledger.
- The Broadcast Wave header, implementation and two extracted test fragments
  identify portions derived from The Hidden Canopy LLC's VANTA_Engine. Those
  source attributions are preserved in the files. This public copy does not
  include the private engine runtime or its proprietary kernels.
- Runtime, Renderer, Audio and the audio/render coordinator are public reference
  implementations, not a grant to separately held private engine material.
- The source manifests identify the delivered bytes. They are not an original
  contributor/assignment ledger. A complete pre-extraction commit and author map
  has not been established by the current source review.

## External dependencies and narrow font review

The native source uses standard C/C++ and operating-system interfaces. The
review found no vendored third-party implementation or separate binary/font/
image corpus. Rust and managed wrapper dependencies are VANTA packages; Python
wrapper runtime code uses the standard library. The provided wrapper packaging
script emits its wheel using the standard library, with no downloaded Python
build dependency. The optional setuptools build backend is not a runtime
dependency. Toolchains and operating-system runtimes retain their own terms.

The font metadata reader's name selection was compared with FreeType commit
dbb00e529e69a2be629a9ef98498e4f9b188aab1, src/sfnt/sfobjs.c. Its implementation
and English-selection policy differ. Typographic name IDs 16/17 with fallback
to 1/2 are specified by OpenType. That narrow comparison did not establish
copied FreeType implementation, independent authorship, or a complete historical
provenance. No FreeType attribution is invented as an established dependency.
If actual third-party derivation is established, retain its applicable license
and notices rather than treating that material as exclusively Apache-licensed.

References:
- https://learn.microsoft.com/en-us/typography/opentype/spec/name#name-ids
- https://github.com/freetype/freetype/blob/dbb00e529e69a2be629a9ef98498e4f9b188aab1/src/sfnt/sfobjs.c

## Legal text sources and boundary

LICENSE is the unmodified standard Apache License, Version 2.0, January 2004:
https://www.apache.org/licenses/LICENSE-2.0

OPEN_CANOPY_CONTRACT.md is the existing public boundary variant from:
https://github.com/The-Hidden-Canopy/Cartographer/blob/85138e356ce4e2338a53b67646f8309f291aabfd/OPEN_CANOPY_CONTRACT.md
Git blob: 2ff0226bac8a27995a1b6dc8a78a4725ec91ac22.

Open Canopy states project commitments; it does not replace or restrict Apache.
Its boundary covers intentionally released material, not unreleased private
kernels, model material, credentials, private data or internal automation.

No upstream NOTICE was identified in this candidate, so no unrelated NOTICE is
copied and none is invented. Preserve any applicable notices discovered later.
An unpublished candidate status or incomplete engineering acceptance does not
require downstream users to seek additional permission for rights Apache grants.
