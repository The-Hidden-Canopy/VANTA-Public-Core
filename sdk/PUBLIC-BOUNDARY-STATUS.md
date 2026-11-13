# Standalone public SDK boundary

Private compatibility catalog, context, wire adapters, World/event proxies and
transaction encoders have been removed, along with their context-coupled
router/catalog/task/session helpers. Public local-service registries replace
those built-in proxies; callers choose service/method IDs. The callback ABI has
separate public names and caller-owned buffers. Generic native plugin lifecycle
declarations remain. This is an intentional source/API break, not a compatible
update of the previous extracted SDK.

This replacement is integrated into the local public-core tree. Native SDK
build and two tests, Rust's three tests, Python bounds/native checks and packaged
external .NET/Rust/Python consumers passed for the clean replacement. Those
checks cover public functionality, not removed private-engine compatibility.
See root VERIFICATION.md for the subsequent legal-packaging checks and limits.

Runtime/audio/render packages remain independent. No automatic scene-service
bridge is implemented. The source is Apache-2.0 licensed with Open Canopy project
commitments; no complete production acceptance
or comprehensive historical ownership audit is claimed.
