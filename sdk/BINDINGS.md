# Standalone bindings

Run tools/package_bindings.py --source sdk --output OUT with local .NET SDK, Cargo/Rust and Python available. This creates packages and runs isolated consumers without publishing. .NET uses an empty external feed and local project packages; Rust uses a pinned local directory source and checks relocation. The pure-Python package is emitted as a standard wheel with dist-info and RECORD hashes using the standard library; an isolated environment installs it offline. No external Python build dependencies are required by this packaging route.

The new public registries do not provide private-engine binary/source compatibility or scene integration. Callers explicitly register synchronous handlers and select their own service IDs.

The included wrapper source is licensed under Apache-2.0. Native installs,
NuGet packages, Rust kit sources and the Python wheel include LICENSE,
OPEN_CANOPY_CONTRACT.md and ATTRIBUTION.md. The wheel records its SPDX expression
and legal files in standard metadata and hashes them in RECORD. Source builds
using the optional setuptools backend carry the same legal documents.
Separately distributed toolchains/runtimes retain their own terms; final binary
contents need artifact-specific review. Candidate status is not a restriction
on licensed redistribution rights.
