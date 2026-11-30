# VANTA public evidence workflow

Use this with an explicitly selected, trusted Apache-2.0 public VANTA Public Core checkout. Versioned evidence boundaries matter:

- **Manifest metadata** is claimed counts from the manifest, not a verified source snapshot.
- **Source verification** compares actual content/hash/line counts and package accounting, excluding root Git metadata. It does not compile or certify ownership.
- **Legal delivery verification** checks canonical legal copies, install metadata and package expressions. It is not legal due diligence.
- **Source contract inspection** reads actual example source and CMake declarations. It identifies expected assertions, not completed execution.
- **Caller-supplied output validation** checks consistency of reported metrics; only actual independently observed process execution can establish what ran.
- **Native execution** requires a separately authorized trusted build and observed exit status/CTest output.

## Public examples and interfaces

The public Runtime API admits transactional commands with parent/child scene ownership, named input bindings, fixed-step updates, FrameView extraction, and snapshot restore. The CPU ReferenceRenderer accepts public meshes/textures and reports a completed image and resource failures. No production GPU claim.

The public README and examples/runtime-renderer/main.cpp describe the actual public demo: input mapping → 5 fixed ticks → hierarchy → FrameView → CPU rasterizer → RGBA16F. Its checks cover current revision, pixel motion, HDR values above one, exactly one pressed edge across 3 initial ticks, release, pause, step, restore, and rejection of missing resources without replacing completed pixels. This is a small synthetic graphics fixture with no window, private host, filesystem output or GPU. The CTest entry is public_core_end_to_end, target vanta_public_core_demo.

The separately installable Audio/OutputPump example is not part of the aggregate Core target. Follow the documented independent installation sequence and use the actual test receipts before claiming audio success.

## Suggested scenario

1. Verify selected public snapshot via actual upstream python -B tools/verify_manifest.py and python -B tools/verify_licenses.py after establishing trusted source identity. Report mismatches exactly, not rewritten manifests.
2. Inspect the public manifest's renderer and runtime counts (label them manifest metadata).
3. Inspect README and example source/CMake with the installed public documentation.
4. If authorized by the user, build in a fresh external build directory with CMake 3.25+, trusted C++20 toolchain and --parallel 1, following the public README. If an already-built trusted demo exists, run only that executable under authorization; never execute untrusted code or an arbitrary host process.
5. Capture actual native output, exit code and artifact pins. Compare metrics to the assertions in the same source revision. A successful output must report the expected pipeline, real movement, HDR, different diagnostic checksums, release/pause/single-step/restore/missing-resource checks, and no production or private runtime.

For the local MCP edition, tools provide these explicitly typed receipt types with schema vanta.public.evidence.v1, JSON-RPC request ID, operation, evidence_kind, status, error codes, evidence and limitations. MCP does not build or execute a checkout's source. Read the MCP package README for configuration. On the skills-only package, no server is provided; use the documented workflow rather than claiming MCP calls occurred.

## Reproduce boundaries and avoid unsupported claims

Public Core format APIs parse bounded subsets only. For example glTF/GLB handles container bytes, not schema validation, URI resolution, accessor decoding or mesh conversion. Cartographer's standalone public CLI can separately export its bounded glTF profile; there is no implied direct runtime importer. CPU rasterizer accepts caller-owned resources; no GPU compute performance or private renderer.

Explicitly report what was implemented, what was tested, observed failures, and future work. Do not infer source publication, licensing ownership, ABI parity, private runtime features or production performance from passing local checks.
