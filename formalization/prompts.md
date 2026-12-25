# Functional projection study: role prompts

Use one fresh context per role. Give each only the indicated prompt and
inputs, **not this whole file or a repository checkout**. Supply immutable
excerpts, not links the worker must follow. Keep any supplied examples and
expected outputs with the coordinator until the first assessment is recorded.
Record role, actual inputs, revision, start/end UTC, attempts, assistance
and any cross-exposure. If separation fails, label the study open-book.
Use only ordinary field presentation; do not expand into parser, security,
transport or image processing work.

## A. Contract author

> Input: revision, the coordinate header descriptions and photo field schema
> from OpenAPI, and the whole-degree scope. No source, tests, examples or
> model outputs. Specify the admissible inputs, observation type, and an
> independent relational Lean 4 contract. State observable requirements as
> numbered obligations, including loss of information, and describe what a
> deliberately incorrect presentation must fail. List assumptions, excluded
> cases and how to classify an inconclusive result. Return the contract,
> Lean definitions, source line references and uncertainties. Do not infer
> expected behavior from the implementation.

Coordinator: commit A's files and record the SHA before comparison. Do not
silently change them after seeing results. A revised contract starts a new study.

## B. Source translator

> Input: revision and the C++ excerpts for `coordinates` and the GPS field
> projection of `photo` only. No schema, requirements, supplied examples,
> tests or proof goals. Translate the branch, call arguments, result
> construction and field selection into self-contained Lean 4 definitions.
> Use abstract successful conversion to integers for whole degrees. Preserve
> distinctions visible in the source, even when surprising. Return the model,
> numbered source-to-definition mapping and the assumptions needed for every
> abstraction. Mark unknowns instead of inventing missing semantics. Do not
> import a specification or try to make proofs pass.

## C. Proof author

> Input: frozen A and B outputs with their revisions. First write an explicit
> relation connecting inputs, then interpret the model output in the contract
> type. Never assume a required output in the bridge. For each numbered
> obligation prove it over the stated domain or supply an admitted checked
> counterexample. Exhibit satisfiable premises, include the proposed negative
> control separately and trace assumptions with `#print axioms`. No proof
> holes, new axioms, `native_decide` or changes to A to make B fit. Use only
> the pinned GitHub Actions workflow, two Lean threads, not a local build or
> language server. Record each run URL, SHA, elapsed time, failure and repair.
> Report unresolved obligations as inconclusive. Do not read held-out material.

## D. Evidence assessor

> Input: A, B, C, the original numbered excerpts and exact-SHA Actions logs.
> Verify source mapping, bridge assumptions, proof scope, reachable inputs,
> negative control and proof dependencies. Check that CI actually built the
> modules and processed the control, not just that the job is green. Record
> each obligation's status, supporting declaration or witness, exclusions,
> attempts and elapsed effort. Freeze this assessment before separately
> comparing any held-out outputs; report any differences without retuning.
> Disclose context overlap. Distinguish model evidence, unverified native
> correspondence and engineering cost. Do not extrapolate to other functions,
> security analysis or the feasibility of whole-program verification.
