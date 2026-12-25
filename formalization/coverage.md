# First-party C++ coverage

Inventory at [9d03e11](https://github.com/wsollers/appsec-review-smoke-cpp/tree/9d03e11690b5fede190f47c0bbf88c0ddeb9a662):
18 non-test `.cpp` files, 15 `.h`/`.hpp` files and five C++ test programs.
The inventory counts each tracked first-party file once, not each build
target. `src/util.c` is C, not C++; its shared header is included below.
Vendored code, other languages, build scripts and deployments are not C++ units.

**11 of 18 implementation files and 3 of 15 headers have partial models.**
No whole file or executable is certified. Partial means only the listed
observations are modeled. Unsupported means no model of that operation or
external boundary. Excluded means outside this ordinary functional study.
Tests are not independent implementations and were not used as proof oracles.

The [component laws](components.md) were committed at `ead7bfcc6d56fbe08265ecc7e8ea6a6c38ec4c21`
before translation. This expansion was open-book, not blind. The
[source check](check-sources.sh) pins the precise implementation and
specification excerpts, not entire files. Moved lines require review.
The [Actions workflow](../.github/workflows/formalization.yml) is the
build oracle; use the run for the exact revision under review. The
[declaration list](LEAN/Components.lean) makes missing proofs a build
error. Passing Lean checks establishes statements about these manually
written models, not equivalence to compiled C++.

The follow-up at source baseline `d0d67d230782e3880e00b81bc2f7a32f453e9619`
adds source-derived properties, not independently frozen requirements. The
first-party C++ files are unchanged from the inventory baseline. Every
non-test `.cpp` outside the excluded categories has at least one projection;
this is a measure of reach, **not** a percentage of behavior proved.

## What the proofs say

| Law | Evidence and interpretation |
| --- | --- |
| A | [Albums](LEAN/Albums.lean): `chunks` recovers the concatenated read spans. `traversal` relates the append loop to an ordered map; `single`, `contents` and `sharedLocation` cover singleton agreement, cardinality, both representations and [GPS recovery](LEAN/Photo.lean). `encodedSpace` proves the arithmetic of a four-character block per three bytes plus one extra slot. |
| B | `Albums.linked` ties the first saved photo to the patch ID and 201 result. `capturedLocation` composes a JPEG upload, storage assumption and the original GPS theorem. |
| C | [Camera](LEAN/Camera.lean): `consecutive` gives a last-supplied-value law for two updates. `unchanged`, `stable`, `moveOnly` and `synchronized` check identity, idempotence, vector order, field preservation and agreement of the two output projections. |
| D | [Services](LEAN/Services.lean): `statusAndContent`, `typed`, `untyped` and `jsonAdaptersAgree` describe successful response forwarding. A camera API reply passes its type through, even if empty. The shared adapters default to JSON; save/download replies can select a caller-supplied type. |
| E | `Services.emptyQuery`, `ordered`, `separators` and `rendered` relate a first-field flag loop to ordered fields and the final joined string. Order means the parameter container's iteration order, not the original wire order. |
| F | [Words](LEAN/Words.lean): `fits`, `roundTrip`, `readers` and `crossRead` prove range, big-endian recovery, agreement between consumers and reversed little-endian recovery, universally over finite words and octets. |
| G | [Cache](LEAN/Cache.lean): `afterPut`, `counted`, `afterEvict`, `repeated` and `storeThenEvict` prove lookup, count, preservation, idempotence and composition laws. Empty and absent values both yield zero observed bytes, but an empty entry still counts if removed. |
| H | `Smoke.exitStatus` in [Cache](LEAN/Cache.lean) characterizes both possible process results by the sign of the service return value. |

## Function-level boundaries

**Whole value model** means every branch of the function's ordinary value
transformation is represented at the specified interface. It does not mean
all properties have been proved or that native C++ execution was checked.
A **projection** deliberately omits branches, effects or fields.

| Whole value model | Checked behavior and assumptions |
| --- | --- |
| `record_ring_sample`, `write_ring_entry` | [Sampler](LEAN/Metrics.lean): `absent`, `selected`, `sampleLength` and `latest` cover the null case, pre-increment, selected slot, retained byte prefix, terminator and unchanged other slots. `progress`, `cycle` and `fromStartup` prove the 32-bit counter law and return to the same index exactly at multiples of 16, including wrap. Sequential calls; input list has the declared length. Observe the written region, not spare bytes. |
| `BlobCache::put`, `find_slice`, `evict_prefix` | G plus [traceLookup](LEAN/Flows.lean): arbitrary interleavings of sequential writes and prefix removals agree with an independent one-key observer. Lookup observes a byte list; addresses, locks and view lifetimes are outside the interface. |
| `read_be32` (both implementations), `read_le32`, `write_be32` | F plus [recoverBytes and uniqueBytes](LEAN/Flows.lean): both inverse directions and injectivity on complete four-byte values. |
| `url_encode`, `with_query` in game services, matchmaking and save/crash | E plus [Presentation](LEAN/Presentation.lean): `uppercaseDigits`, `encodedWidth` and `queryText` check digit ranges, length and composition with the separator loop. Assume ASCII C locale, ordered input bytes and successful stream operations. These are formatting statements, not decoding or transport claims. |
| `timeout`, four `apply_timeouts`, `storage_host` and `storage_port` copies | [Presentation](LEAN/Presentation.lean): `defaults`, `overrides`, `timeoutOnly` cover absent, empty and supplied configuration and the three timeout settings. `getenv` and integer conversion are inputs; timeout setters are represented as field replacements. |
| `json_string`, `json_double`, `json_int64`, `json_vec3` | [Gameplay](LEAN/Gameplay.lean): typed fields and supplied numeric conversions, with missing/null/unrelated values grouped by their fallback. `nonnumeric`, `vectorForms` and `vectorStable` cover numeric fallback, complete arrays, partial objects and repeated application. No JSON text parser or floating-point implementation. |
| `format_endpoint` | [Studio.endpoint](LEAN/Presentation.lean): both rendered address families and the unknown-family fallback; `bracketWidth` relates the two wrappers. `inet_ntop` and host-order port conversion are inputs. |

| Projection | What is established and what remains outside the model |
| --- | --- |
| `BlobCache` policy initialization, `update_policy`, `copy_policy_prefix`, `init_endpoint_record` | [Flows](LEAN/Flows.lean): `readPublished`, `policyStable` and `regionStable` give the retained label, length, TTL and repeated-copy laws for successful metadata operations. Input labels are pre-NUL byte sequences. No claim about publication timing, native storage, URI handling, allocation or failure returns. |
| `serialize_metrics_batch` | [Metrics](LEAN/Metrics.lean): `lossless` and `boundaries` show that scanning semicolons preserves input order, excludes delimiters from spans and omits an empty unterminated tail. `ordered`, `byteCount` and `batch` relate the loop to concatenated `metric.` lines, eight bytes of overhead per span and exact reported length. Input is the byte prefix before NUL. Only successful allocation and untruncated formatting are claimed; no pointer, buffer or failure semantics. Empty input denotes zero **written bytes**, not a claim about returned memory. |
| `collection`, `photo`, `coordinates`, API upload and capture | [Flows](LEAN/Flows.lean): `accounting`, `archiveProjection` and `firstSaved` link completed member sizes and chunks to ordered original/download/GPS observations, then separately link a captured JPEG to the first returned photo and ordered photo/rig writes. The latter assumes GPS preservation only for that actual reply, not a common ID for all inputs. Native processing, storage and error paths remain external. |
| Game tick and camera update handlers | [Gameplay](LEAN/Gameplay.lean): `scoreHistory`, `snapshotOrder`, `tickReport` and `adjustmentStable` cover representable score sums, position/velocity snapshots in container iteration order and field-wise camera fallback. [Flows](LEAN/Flows.lean): `history` and `reported` cover arbitrary **resolved** camera patches and the optional storage outcome. They do not combine unresolved partial objects as complete vectors. Player selection, clock acquisition, session management, network delivery and persistence are not modeled. |
| Initial camera and player state | `Gameplay.initialMove` uses decimal tenths for the default literals; `playHistory` and `fromStartup` link repeated updates for one selected player to the 64-bit tick count and accumulated score. No model of scheduling or cross-player selection. |
| `now_epoch_ms`, `main`, `sample_pid_rss` | `Studio.clockInterval` assumes nonnegative nanoseconds, not a particular platform clock. `Smoke.selectedSocket` assumes an already converted optional descriptor and a supplied `serve_once` result. `Smoke.returnedCount` covers the last read-count/status expression only, with representable count. No OS calls, subprocesses, startup or service behavior. |
| `handle`, `register_game_routes`, `forward_get`, reply helpers and listing handlers | `apiSuffix`, `pairedPaths`, `nestedPaths`, `listingReply` relate a known prefix, selected resource paths, query assembly and successful reply formatting. Handler selection, JSON serialization, exceptional replies and external clients are not interpreted. |

Remaining ordinary work would require additional semantics for the external
libraries, OS observations, C++ memory and concurrency, or runtime integration
identified above. In particular this study does not model raw endpoint/policy
storage, background eviction, filesystem or account operations. The excluded
rows below are not fallback evidence for those boundaries.

## Per-file map

Paths are relative to the repository root; numbers refer to the baseline.
Letters refer to the evidence above. Headers marked partial name interfaces
or data reflected in a model, not additional independent proofs.

| File | Status | Observation or reason |
| --- | --- | --- |
| `app/src/api.cpp` | Partial | A, D: 19-23 timeout, 49-52 path, 60-63 upload, 69-70 response; no endpoint execution. |
| `app/src/collection.cpp` | Partial | A: 24-25, 28, 55, 58-61 completed reads, accounting and ordered append; no archive processing. |
| `app/src/economy.cpp` | Partial | D: 22-36 client settings, 188-192 successful relay; payments and receipts excluded. |
| `app/src/economy.hpp` | Excluded | Checkout and receipt interfaces, not the internal relay. |
| `app/src/economy_test.cpp` | Excluded | Test program. |
| `app/src/game_services.cpp` | Partial | A, B, D, E: 16-30 settings, 37-60 query, 89-93 reply, selected paths at 119-180 and 238-251, capture at 196, 214, 220, 224, 227, 229-230, 234-235. No dispatch or persistence. |
| `app/src/game_services.hpp` | Unsupported | Registration declaration, not modeled as route execution. |
| `app/src/matchmaking.cpp` | Partial | D, E: 24-38 settings, 56-79 query, 108-112 success relay, 338 listing; no tickets or webhooks. |
| `app/src/matchmaking.hpp` | Excluded | Ticket, webhook and registration interfaces. |
| `app/src/matchmaking_test.cpp` | Excluded | Test program. |
| `app/src/media.cpp` | Partial | A and original P1-P3: 19-23 capacity, 27-30 coordinates, 32 and 55 field selection. No codec or parser. |
| `app/src/media.hpp` | Partial | A: 18-20 successful value interfaces only. |
| `app/src/media_test.cpp` | Excluded | Test program. |
| `app/src/save_crash.cpp` | Partial | D-F: 19-33 settings, 40-63 query, 140-152 integer expressions, 180-182, 193-197, 350, 449 reply types, 428 listing; no file formats or diagnostics. |
| `app/src/save_crash.hpp` | Excluded | Container and diagnostic interfaces, not numeric helpers. |
| `app/src/save_crash_test.cpp` | Excluded | Test program. |
| `gameserver/src/udp_protocol.hpp` | Partial | F: 47-59 unsigned four-byte arithmetic only; no packet or ticket operations. |
| `gameserver/src/udp_protocol_test.cpp` | Excluded | Test program. |
| `gameserver/src/udp_server.cpp` | Partial | C plus 98-163 scalar/vector and time conversions, 165-181 display, 301-306 and 318-320 defaults, 493-520 and 651 tick, 529-567 camera updates and results. No sockets, sessions or diagnostics. |
| `src/archive.cpp` | Excluded | Archive and filesystem operations. |
| `src/archive.h` | Excluded | Archive interfaces. |
| `src/auth.cpp` | Excluded | Authentication. |
| `src/auth.h` | Excluded | Authentication interfaces. |
| `src/cache.h` | Excluded | Session interface, not `BlobCache`. |
| `src/codec.cpp` | Excluded | Parsers, filtering and low-level decoding. |
| `src/codec.h` | Excluded | Codec interfaces. |
| `src/main.cpp` | Partial | H: 16-17 descriptor selection and exit; no initialization or native calls. |
| `src/protocol.cpp` | Excluded | Buffer framing and wire-header processing. |
| `src/protocol.h` | Excluded | Framing interfaces. |
| `src/request.cpp` | Excluded | Request processing and external operations. |
| `src/request.h` | Unsupported | `serve_once` result supplied to H; no service semantics. |
| `src/session.cpp` | Excluded | Session lifecycle. |
| `src/store.cpp` | Partial | G plus 13-25 slot writes, 32-35 defaults, 38-64 cache, 89-97, 108-110, 119-120 metadata, 147-169 metrics and 171-179 sampling. No raw views or concurrency. |
| `src/store.h` | Partial | G: 15, 20-24 metadata, 26-40, 44 abstract map and policy; 52-53 batch and sampler interfaces. |
| `src/synthetic.cpp` | Excluded | Synthetic analysis fixture. |
| `src/util.h` | Excluded | C helper interface. |
| `src/worker.cpp` | Partial | 37, 40 post-read status/count expression only; no audit or OS data collection. |
| `src/worker.h` | Unsupported | Worker interface. |

## Correspondence limits

* A-B assume complete reads in traversal order, a successful opaque JPEG
  operation, a left inverse for the external encoding when decoding is
  claimed, and storage that supplies an ID and preserves the GPS field.
  `design.md:93-96` also specifies archive order. No assertion about transaction
  atomicity, database ordering, codec internals or resource limits follows.
* C-E use typed fields, an empty string for an absent preset and opaque
  body strings. The byte renderer feeds the previously independent query
  loop; neither HTTP parsing nor route dispatch follows from those proofs.
* F interprets disjoint shifted lanes as base-256 weights and low-byte casts
  as remainders. It assumes four available octets and the usual unsigned
  arithmetic interpretation. No buffer, endian-dependent object layout or
  C++ operational semantics are formalized.
* G-H assume serialized operations, distinct map keys, prefix comparison on
  string keys matching the modeled `startsWith`, and representable sizes.
  Lookup observes bytes, not addresses or lifetimes. H abstracts the service
  as a function. Native correspondence remains unverified throughout.
