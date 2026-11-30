# VANTA Public Core verification skills 0.3.0


Free, portable skills-only plugin. The Apache-2.0 public source candidate is separate from the private engine and desktop alpha. This package includes no engine or private runtime.

Use explicitly selected public checkout https://github.com/The-Hidden-Canopy/VANTA-Public-Core and the documented read-only manifest/license checks. Codex portable plugin review accepts root `plugin.json`; Claude Code supports the included `.claude-plugin/plugin.json` and `claude --plugin-dir <absolute-path-to-this-folder>`. No installation or marketplace publication performed.

The public verifiers were exercised against an available Nov 28 local public snapshot; both reported existing mismatches (22 source content records and 3 legal document copies), not a passing snapshot. This does not establish the current remote main branch has those discrepancies.

## New in 0.2.0
See skills/vanta-public-core/references/CONTRACTS.md for versioned evidence semantics, actual SDK/runtime contracts, a complete headless verification scenario, and explicit limits. Skill-only edition does not contain the MCP server, engine, or runnable private code.

## New in 0.3.0
Shared Hidden Canopy capability manifest, typed common receipts and data-only handoff schemas; see interop/README.md. Canonical producer IDs and schemas are coordinated across the plugin family. No new execution, network, publishing or asset loading is introduced by interoperability.
Skills edition includes a pure stdin/JSON metadata CLI; supplied detailed evidence is always experimental. No source executor or native runtime is bundled.
