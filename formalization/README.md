# First-party C++ functional models in Lean

Start with the [per-file coverage report](coverage.md) and the
[component contracts](components.md). The extension covers album and
capture composition, camera patches, response and query presentation,
four-byte numbers, sequential cache state and process exit status.
The [function-level map](coverage.md#function-level-boundaries) distinguishes
whole value models from projections, including metric formatting, ring samples,
gameplay ticks, query encoding and multi-step caller behavior. The
original coordinate study below supplies the GPS contract used by albums.
The [workflow](../.github/workflows/formalization.yml) builds all modules
in a single Lake invocation; [Components](LEAN/Components.lean) imports the
new modules and prints their proof dependencies.

## Original pilot: photo coordinate presentation

This pilot asks one question: assuming successful conversion of a supplied
pair of whole degrees, does the modeled photo field preserve both values in
the specified positions and distinguish a missing pair? It is not a
formalization of the whole application.

The [requirements](requirements.md) and [relational contract](LEAN/Spec.lean)
were frozen in `1c4a4d53982b652914db6df66df1f2bea3478209` before comparison.
The [role prompts](prompts.md) describe how to repeat the study. A separate
translation context received only the C++ projection task, not the expected
outputs. The integrator wrote the contract, inspected the translation and
assessed the proofs: **not a blind end-to-end evaluation**. No supplied
examples were used as evidence.

## Source correspondence

At [56b7c83, media.cpp](https://github.com/wsollers/appsec-review-smoke-cpp/blob/56b7c831cb900071245e6b87f8e67739605d6ceb/app/src/media.cpp#L27-L55):

| Lines | [Model](LEAN/Projection.lean) | Assumption |
| --- | --- | --- |
| 27-28 | `coordinates`, both strings empty | Empty strings stand for omitted components; `nullptr` constructs JSON null. |
| 29-30 | `GPS.pair`, callback arguments in source order with limits 90 and 180 | Successful conversion preserves each intended integer; the initializer constructs an ordered array. |
| 32, 55 | `photoGPS` returns its argument | Observe only the `gps` member of a successfully produced object. |

Composition passes the result of `coordinates` as the `gps` argument by
assumption; no caller is verified. [The bridge](LEAN/Photo.lean) names
conversion assumptions in `Represents` and interprets null and pairs with
`render`. The interface is total for convenience; there is no claim for
partial pairs, conversion errors or other out-of-domain inputs.

## Reading the evidence

| Obligation | Declaration to inspect |
| --- | --- |
| P1, P2 | `presentation` proves the contract's null or length-and-index conditions for every represented input. |
| P3 | `recovery` derives a left inverse from the contract; `noCollision` applies it to two modeled outputs. |
| Non-vacuity | `representable` constructs callback witnesses for every abstract input, not actual parser executions. |
| Negative control | [swapRejected](counterexamples/AxisSwap.lean) checks that the frozen contract rejects an intentionally reversed pair. This is not an observed C++ discrepancy. |

The implications do not require numerical bounds, so they also cover
both inclusive endpoints. This does not extend the interpretation beyond
the [admitted domain](requirements.md).

[GitHub Actions](../.github/workflows/formalization.yml) is the only Lean
oracle. On pushes to `main`, pull requests and manual dispatch it checks
the cited excerpts for drift, builds the library with the pinned toolchain
and two Lean threads, replays it with `leanchecker`, then checks the
negative control and prints proof dependencies. For drift, re-examine the
mapping before updating any excerpt digest. Unchanged excerpts cannot
rule out changes elsewhere. Inspect the exact commit's logs; a green run
alone establishes neither the source mapping nor native C++ correctness.

## First assessment (2026-12-21 UTC)

At `27f30f9ecebc4e648e16453f85ffa2b839324e3b`, **P1-P3 established for
the model; none contradicted or inconclusive within the stated assumptions**.
The universal proofs cover 181 × 361 whole-degree pairs plus absence
(65,342 abstract inputs, not 65,342 executed tests). The synthetic
`(1, 2)` versus `[2, 1]` control was rejected as required. The printed
dependencies used only `propext`, `Classical.choice` and `Quot.sound`
or subsets thereof. No native equivalence verdict follows: the conversion
callback, JSON interpretation and caller composition remain assumptions.

Elapsed time from assignment to the first successful check was about
7 minutes 36 seconds (05:26:54-05:34:30), including one source-only
translation handoff. The [first run](https://github.com/wsollers/appsec-review-smoke-cpp/actions/runs/50736051620)
at `28986bc` stopped before proof checking because the Lake manifest was
missing (27 s). After the dependency-free manifest and checkout action
update, the [second run](https://github.com/wsollers/appsec-review-smoke-cpp/actions/runs/50736220113)
built all three modules, replayed the library and checked the control
with Lean 4.37.1 (21 s). No requirement or proof was changed between runs.
This measures one small projection, not a whole-program cost estimate.
