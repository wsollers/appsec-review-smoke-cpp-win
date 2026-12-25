# Changelog

All notable changes to this project are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [2.0.0] - 2026-10-14

### Added

- Binary stream assembler, padding trimmer, and wire header formatter (`src/protocol.cpp`).
- Route envelope, correlation ID, metadata, tile, filter, and zlib frame codecs (`src/codec.cpp`).
- Concurrent blob cache, policy snapshotter, endpoint table, and metrics batcher (`src/store.cpp`).
- Bundle archive reader, index loader, signature checker, and stage snapshot writer (`src/archive.cpp`).
- Admin digest check, session ticket issuer, and channel MAC verifier (`src/auth.cpp`).
- Session rekeying, audit formatter, and RSS telemetry helper (`src/worker.cpp`).

### Changed

- Linked POSIX threads (`Threads::Threads`) into `smoke_server`.
- Removed legacy bootstrap history scripts from the source tree.

## [1.0.0] - 2026-09-03

### Added

- Request server with PING, TOOL and ASSET verbs.
- Vendored zlib, bzip2, lz4 and cJSON as static libraries.

### Changed

- Builds with `-Wall -Wextra`.

### Security

- 2026-02-05: Upgraded the vendored cJSON from 1.7.16 to 1.7.17 (CVE-2023-50472, out-of-bounds read in cJSON_SetValuestring).
- 2026-02-20: Fixed command injection in `run_tool` (CWE-78); tool names are now matched against a fixed list.
- 2026-03-02: Fixed path traversal in `read_asset` (CWE-22); paths are canonicalised and confined to the asset root.
