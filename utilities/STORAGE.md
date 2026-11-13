# Storage and buffer limits

The file-I/O wrapper provides ordinary OS file handles, not a filesystem sandbox.
BlobStore uses digest-named files beneath a caller-owned trusted root. Its contains()
method checks existence only; read() verifies the digest. Resumable transfer validates
both digest and size before treating a pre-existing blob as complete. Its journal is
native-endian local state, not a portable wire protocol. Callers must bound manifest,
staging and whole-blob allocation sizes. No hostile-root or crash-durability guarantee
is made. Private directory-pinning, encryption and publication protocols are absent.

BufferLeaseRegistry owns copied bytes but returns borrowed spans. A view must not
outlive release or race a releasing thread. Alignment is descriptive metadata, not
a specially aligned allocation guarantee. Limits are per buffer, not a global budget.
