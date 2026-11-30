# Hidden Canopy data-only interoperability, v1

This package ships the shared capabilities, handoff, and receipt JSON schemas also used by Foundry, Elucidary and DASRE. This is a data exchange protocol; it is not a shared execution service or authority bypass. The capabilities manifest describes only interoperable operations (not the separate local Cartographer CLI or VANTA source verification workflows).

Canonical JSON is ASCII-escaped, sorted object keys, comma/colon compact separators, no NaN; SHA-256 digests use the literal sha256: prefix and lowercase 64 hex digits. A receipt_id hashes its canonical receipt body excluding receipt_id. A handoff hashes the canonical full typed producer receipt, records its exact canonical byte length and receipt ID. The consumer validates the destination/operation, strict typed input, summary scope/tier, and optional attached receipt. No file paths, commands, source content, mesh bytes, model parameters, local process output, arbitrary requests, credentials or private implementation appear in handoff or common receipt. Detailed local workflow receipts stay on the user's side.

Canonical plugin identifiers: foundry, elucidary, dasre, cartographer, vanta-public-core. A plugin supports only the routes its own capability manifest explicitly declares. Never assume all combinations, install another plugin automatically, forward private data, or fabricate consumer acceptance.

An observed producer tier means that producer locally observed the specific bounded tool workflow. An experimental tier means metadata or supplied claims only. Neither is independent consumer verification. Consumers report metadata_shape_only without attachment, or canonical_receipt_consistency_only when a separate exact typed common producer receipt matches the canonical digest, byte count and receipt ID. No claim about underlying assets or actual execution follows from metadata admission.

## VANTA Public Core operations

public.evidence.describe converts a successful local public verification or source inspection into a typed common receipt. Evidence fields are exactly artifact_kind=vanta-public-evidence-receipt, scope=public-source-evidence, contract_tier, workflow, evidence_kind; producer is vanta-public-core, code PUBLIC_EVIDENCE_ACCEPTED. Manifest-declared metadata and caller-supplied native output are always experimental. A successful direct MCP source-contract/verification inspection may report observed only within its exact evidence scope. Never call a source inspection native execution.

The skill-only edition's data-only stdin CLI provides capabilities, describe, and handoff; describe treats all externally supplied detailed receipts as experimental. The MCP edition's successful verification and source-inspection calls supply interop_receipt alongside the normal local evidence result. Do not share the normal detailed result, which can include local source details. Use create_evidence_handoff with only interop_receipt and optional correlation_id to create an evidence.validate handoff addressed to DASRE.

The MCP edition also supports admit_asset_metadata_handoff for Cartographer producers with operation asset.metadata.admit. Supply the handoff and optionally its separately attached typed common receipt. The response reports attachment check and verification scope; no mesh bytes are read, no build runs, and no asset is admitted into a native scene. This consumer operation is not supported by the skill-only listing variant.

The MCP server's original source tools require a user-configured public-root.json in host PLUGIN_DATA (or explicit VANTA_PUBLIC_ROOT for direct launches). The pure data-only interop calls do not require a source path.
