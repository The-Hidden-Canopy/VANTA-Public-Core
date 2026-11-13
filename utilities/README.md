# VANTA conventional utilities

Input mapping; packet-only memory/UDP transport; bounded wire formats; strict JSON;
asset-reference validation and in-memory import merging; text editing and file-browser
models; rational film time/timecode; audio automation, mix-state, time mapping and
source metadata; generic entity identities and insertion-ordered component storage;
standard MP4 container metadata/sample tables without media decoding. No audio synthesis, signal-processing kernels, codec backends, engine
runtime, authority service, private subsystem or provider is included.

Build with the root project, or install VantaFoundation first and build this package
against that prefix. Consumers link VantaUtilities::Utilities. UDP endpoint keys do
not authenticate peers. No network traffic occurs merely by loading the library.
Tests use synthetic data and local-only socket checks. File browser models do not
provide a sandbox or authorize filesystem access.

This is local release preparation. Public licensing and publication remain pending.


## Timeline precision

Public numerical APIs retain FP32/FP64. Uniform tempo mapping and clock drift
checks use exact bounded integer arithmetic; timeline and MIDI ticks are integer
metadata. MIDI quantization preserves its binary32 weights without extended
floating-point arithmetic. Nonuniform tempo ramps use checked IEEE binary64 with
log1p/expm1 and safe integer conversions. Beyond 2^53 they are approximate, with
no exact large nonlinear round-trip or cross-platform libm identity guarantee.
Invalid/out-of-range conversions fail or retain documented inverse saturation.
No extended floating-point format or new public wide-integer API is introduced.
