# Frozen requirements: photo coordinate presentation, revision 1

Source: [OpenAPI at 56b7c83, headers](https://github.com/wsollers/appsec-review-smoke-cpp/blob/56b7c831cb900071245e6b87f8e67739605d6ceb/openapi.yaml#L670-L679)
and [photo GPS field](https://github.com/wsollers/appsec-review-smoke-cpp/blob/56b7c831cb900071245e6b87f8e67739605d6ceb/openapi.yaml#L752-L758).
This is a specification of the **value of the field**, not a request handler.
Freeze this file and `LEAN/Spec.lean` together before examining implementation
results. New requirements need a new revision, not an edit to fit a result.

Use an absent pair or a supplied pair of whole degrees (latitude in
[-90, 90], longitude in [-180, 180], inclusive). These are exactly
representable as doubles. The inputs denote values, not spellings. Assume
successful conversion of supplied components; assume absence is communicated
to the field producer. No partial pairs, fractional values, exceptional paths,
string parsing, native execution, serialization or transport are modeled.

| ID | Required observable behavior |
| --- | --- |
| P1 | No pair gives JSON null; a supplied pair never gives null. |
| P2 | A supplied pair gives exactly two numbers: latitude at index 0, longitude at index 1. |
| P3 | Reading this field back recovers the input, so distinct admitted inputs cannot have the same presentation. |

Use `none` for JSON null and `some list` for a JSON numeric array. A
reader needs an outer option to distinguish an unexpected array shape
from a successful reading of null. Require universal proofs for P1-P3,
including the inclusive endpoints, and a concrete admitted input separating
the requirements from a deliberately axis-swapped presentation. This last
check measures sensitivity of the specification, not a claim about C++.

Report each obligation as established for the model, contradicted by a
checked witness, or inconclusive. Missing proofs, a build failure or an
unresolved correspondence assumption cannot establish native behavior.
Record the source revision, personnel/context separation, proof attempts,
elapsed effort and exclusions separately from these expected outcomes.
