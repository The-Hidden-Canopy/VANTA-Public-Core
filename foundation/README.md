# Vanta Foundation candidate

A small C++20 foundation library: byte codecs, typed handles, basic math, SHA-256, status values, clocks, dynamic libraries, process execution, input events, and Windows windows/gamepads.

This is an evaluation candidate licensed under Apache-2.0. See LICENSE and ATTRIBUTION.md.

## Build and test

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix install

Consumers use find_package(VantaFoundation CONFIG REQUIRED) and link VantaFoundation::Foundation.

## Limits

Windows application and gamepad support is implemented. Other platforms report unsupported application creation and no connected gamepads. Process and dynamic-library wrappers have POSIX paths, but require separate platform testing. This library is not a security sandbox. SHA-256 is a digest primitive, not an authentication protocol.

## Public-core release identity

`vanta/public_core/version.hpp` identifies this candidate as `0.1.0`. Its three
numeric macros are the source of Foundation's CMake package version; the C++
`vanta::public_core::release_version` and `release_version_string` constants
identify the headers. `library_release_version()` and
`library_release_version_string()` identify the linked Foundation library.
Different header/library values diagnose mixed installations, not compatibility.

Release SemVer is separate from the SDK's language/plugin ABI and service-schema
versions. No ABI/schema value, release approval or license grant changes here.
Existing root, other CMake packages, Python, .NET, Rust and SDK manifest release
copies remain `0.1.0`; the metadata check detects disagreement, including Rust
pins. It does not rewrite packages or register Audio in the aggregate build.

The Foundation tests include version API, independent-header and metadata-drift
checks. A full checkout can require every expected metadata file:

    cmake -DVANTA_PUBLIC_CORE_SOURCE_ROOT=<public-core-root> -DVANTA_PUBLIC_CORE_REQUIRE_COMPLETE=ON -P foundation/tests/version_consistency.cmake

Without strict mode, missing files are explicitly reported and the result is
only a partial-source check. Foundation-only versioning is integrated here. Isolated validation does not
establish native Windows or aggregate root-package integration.

## POSIX subprocess lifetime ownership

POSIX process invocation uses a small lifetime-monitor child as process-group
leader. The actual executable remains a direct child launched with `posix_spawnp`,
so direct argv handling and executable exit status are unchanged. A private
close-on-exec pipe ties the monitor to the caller. If an outer invocation kills
a nested caller, that caller's pipe closes and its surviving monitor kills its
separate group. Normal return, timeout, cancellation and callback failure kill
the owned group and reap both direct children. No global signal handler,
environment marker, shell, cgroup or system setting is introduced.

The monitor discards inherited descriptors before waiting, including lifetime
writers belonging to concurrent calls. Linux uses `close_range` when available;
the fallback uses an inventory of actual open descriptors from `/proc/self/fd`
or `/dev/fd`, not a hard-limit scan. Descriptor inventory must be available.
SIGHUP is blocked only around monitor creation in the caller thread and restored
before launching the executable; the monitor retains that protection against
orphan-group hangup. SIGCHLD automatic-reap configurations are rejected without
changing them. Callers must keep child ownership/disposition stable, not externally
reap wrapper children, and not retain private lifetime descriptors in unrelated
forked children. Independently
detached processes that do not use this wrapper are outside the cooperative
lifetime contract; this is not a security sandbox.

The regression suite covers the original nested-timeout failure plus deeper
nesting, concurrent invocations, cancellation, callback exceptions, normal
caller exit, stopped/HUP-ignoring descendants, automatic-reap rejection, descriptors
above a lowered hard limit, real executable exit status and reaping. Native non-Linux POSIX
behavior and native Windows builds require their own platform verification.
