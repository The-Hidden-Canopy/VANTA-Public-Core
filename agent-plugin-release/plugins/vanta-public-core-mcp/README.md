# VANTA Public Core MCP 0.3.1


Free read-only local stdio plugin using the actual upstream public manifest/license verification modules, bundled under Apache-2.0 with their license, attribution and boundary contract. Python 3.11+; no pip install, network, credentials, shell execution, or write operations. No private runtime or engine binary included.

## Configure and test

For portable installed Agent Plugins clients, explicitly create `public-root.json` in the host-provided, dedicated `PLUGIN_DATA` directory. Use exactly `{ "schema": "vanta.public.scope.v1", "root": "<absolute trusted public checkout>" }` (escape Windows backslashes as JSON). The configuration must be an ordinary bounded local JSON file; the plugin never discovers or chooses a source root. Codex CLI creates a plugin data directory under its configured CODEX_HOME/plugins/data/agent-plugins/. Use the directory created for this plugin by the host, not the cached package. If host PLUGIN_DATA is absent for direct/manual stdio launches, explicitly set VANTA_PUBLIC_ROOT instead. Never put a private repo, drive root, network path, symlink or junction in the configuration. Only choose user-authorized public source and do not modify it during verification. The server refuses calls without a scope and does not accept a path argument. It rejects reparse points and bounds total entries and bytes before verification.

- Codex portable `mcp.json` uses its documented `${PLUGIN_ROOT}` placeholder; public directory submission of local MCP requires approval/allowlisting.
- Claude Code `.mcp.json` uses `${CLAUDE_PLUGIN_ROOT}`. Use `claude --plugin-dir <absolute-plugin-folder>` in the configured environment for local testing. Alternatively, configure the client using the absolute path to `server/main.py` and the environment variable.
- Direct local stdio test: `python -B server/main.py`; send newline-delimited JSON-RPC MCP initialize, tools/list and tools/call messages. Example: `{"jsonrpc":"2.0","id":2,"method":"tools/list"}`.

Tools: `verify_source_snapshot`, `verify_license_delivery`, `inventory_public_packages`, `inspect_headless_example_contract`, `inspect_public_sdk_contract`, and `inspect_headless_example_output`. Verification and source-contract calls accept empty arguments only; inventory accepts an optional fixed package enum, and output inspection accepts bounded caller-supplied text and integer exit code only. No arbitrary paths or command arguments. Outputs are bounded text evidence. Neither verifier establishes ownership, rights clearance, compilation, visual or production acceptance. User-configured root content is untrusted data.

Official public source: https://github.com/The-Hidden-Canopy/VANTA-Public-Core (tools/verify_manifest.py and tools/verify_licenses.py). The bundled copies are unmodified source logic fetched from public main on November 30, 2026. Original upstream legal documents accompany the source.

## Observed tests

Initialize, list, both actual verifier calls and rejection of caller-controlled path argument were tested with an existing local public candidate. The original upstream verifiers and bundled calls agreed: 22 source mismatches and 3 Windows legal-copy mismatches in that snapshot. This is a detected evidence failure, not a statement about remote main. Client install/marketplace review not performed. No heavy build was run.

Public listing workflow reference: https://developers.openai.com/plugins/deploy/desktop-only

## New in 0.2.0
All calls return a vanta.public.evidence.v1 envelope (request ID, operation, evidence kind, status ok/failed, error object, evidence and limitations). The expanded tools hash relevant fixed public source/document artifacts and distinguish manifest metadata, lexical source checks, documented target declarations, and untrusted caller-supplied output. Source and CMake checks verify expected marker presence, not execution. The new output parser specifically refuses an inconsistent centroid/checksum/tick/exit report; successful validation does not authenticate execution. See skills/vanta-public-core/references/CONTRACTS.md.

Observed: 7 automated tests passed, including synthetic source true/tamper false, typed argument/scope rejection, manifest inventory and output-contract consistency. Actual local public snapshot returned 10 source markers + 2 CMake markers and 7 documented SDK target declarations, all present. Source/license integrity discrepancies remain exactly as observed in v0.1. No native build, compiled public demo, UI, or marketplace installation was verified.

## New in 0.3.0
Shared Hidden Canopy capability manifest, typed common receipts and data-only handoff schemas; see interop/README.md. Canonical producer IDs and schemas are coordinated across the plugin family. No new execution, network, publishing or asset loading is introduced by interoperability.
Nine MCP tools total. Public evidence calls produce interoperable receipts; DASRE handoff export and Cartographer metadata admission are explicitly scoped. Nine automated tests pass; actual VANTADASRE both attachment and metadata-only variants, CartographerVANTA both variants, and tampered receipt rejection verified. Source inspection does not execute the engine.

## New in 0.3.1
Portable host scope configuration uses the standard PLUGIN_DATA directory rather than depending on ambient environment variables, which clients may filter. Missing or invalid scope fails closed; scope-independent capability/handoff tools remain available. Ten local automated tests passed, including host scope absence, correct file and invalid schema. No MCP command changes or automatic scope writing.
