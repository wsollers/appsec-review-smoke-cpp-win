# Functional component contracts, revision 1

Baseline: `9d03e11690b5fede190f47c0bbf88c0ddeb9a662`. This extends, not
replaces, the [photo contract](requirements.md). Freeze this revision before
building the component proofs. This is an open-book expansion: the author
saw declarations and selected source lines during scoping. Separate the
independent requirement or mathematical law from any assumptions about the
implementation. No supplied tests, sample outputs or reference answers are
part of the specification.

| ID | Observable law | Basis and domain |
| --- | --- | --- |
| A | Each completed member contributes one item, in traversal order. Recover the original and processed representations separately. All items carry the same supplied coordinate pair or absence. A single JPEG agrees with a one-member collection. | `openapi.yaml:118-135`, `design.md:3-8`. Successful preprocessing only. Order is a study requirement, not a promise about later database reads. |
| B | A successful camera capture pairs the selected session label with the saved photo and reports creation. | `openapi.yaml:332-343,923-928`. Assume a successful single-photo storage result. |
| C | A camera patch changes the specified view components and retains unspecified ones. Applying it twice is stable. The final view from two patches should reflect the last supplied value of each component, including all three coordinates of each vector. The reported and synchronized views should agree. | `design.md:125-132`, `openapi.yaml:898-922`. Study laws for successful updates. Use opaque numeric values and nonempty supplied presets. No floating-point arithmetic. |
| D | Preserve a successful response's status and, when content is present, its body and explicit media type. No-content status has no payload. An omitted type uses the appropriate per-service default. | `openapi.yaml:110-170` and public success responses. Study the final presentation step only, not any service's business operation. |
| E | For an ordered sequence of already rendered name/value fields, appending an empty query leaves the base unchanged. Otherwise append one query marker and exactly one separator between fields, preserving order and duplicates. | Ordinary query formatting law. Treat rendered components as opaque; no character conversion or interpretation. |
| F | For a four-byte value, big-endian output recovers the original 32-bit number under big-endian reading. Little-endian reading of the reversed bytes agrees. Both big-endian consumers agree on every four-byte tuple. | Positional base-256 arithmetic, independent of storage or transport. Complete words only, no buffer access, framing or validation. |
| G | A put followed by lookup returns the new value, without changing other keys. Removing a prefix removes just the matching entries and reports their number. Repeating removal changes nothing and reports zero. | Abstract finite key/value map laws for `BlobCache` (`src/store.h:31-37`). Sequential owned values, unique keys, exact prefix predicate. |
| H | The command returns success exactly for a nonnegative service result; all other results indicate failure. | Process status convention for `src/main.cpp`. The result of the one service call is an input, not a claim about servicing requests. |

Prove universally at the stated abstraction, using independent observations
such as projection, composition, decoding or post-state lookup. Record
unsupported operations and gaps per source unit. An unresolved correspondence
is not evidence of native behavior, and a green build is not a functional
verdict. Check only via the pinned Actions workflow. Preserve the original
proofs and negative control.
