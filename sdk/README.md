# Public standalone SDK candidate 0.1.0

This is a clean-break public SDK, not binary/source compatible with the private engine SDK. The public callback ABI has its own names/version and uses caller-owned buffers. Local service registries are available in C++, Rust, Python and .NET. Caller-selected service/method IDs have no built-in private catalog. Handlers are trusted synchronous local code; callers serialize access. There is no transport, authentication authority, private context, proposal codec, World proxy or automatic engine connection.

Basic native plugin load/create/destroy conformance remains. Runtime/audio/render packages are independent. Existing applications using the previous private compatibility API must migrate explicitly. No release is approved. Test counts apply only to the public replacement functionality, not removed engine integration.

The included source is licensed under Apache-2.0. LICENSE and ATTRIBUTION.md
travel with the native install and independent source packages. Open Canopy is
a project commitment, not an additional restriction on Apache rights. Official
publication and engineering acceptance remain separate from licensed reuse.
