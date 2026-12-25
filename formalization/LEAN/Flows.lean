import Albums
import Camera
import Cache
import Words

namespace Albums

-- The successful archive path joins each member's chunks before appending it.
abbrev Member := List Bytes

variable (encode : Bytes → String) (process : Bytes → Bytes)

def fromReads (gps : Photo.Field) (reads : List Member) :=
  items encode process gps (.archive (reads.map (assemble [])))

-- app/src/collection.cpp:25,58. Only completed members contribute to the total.
def remaining (budget : Nat) : List Member → Nat
  | [] => budget
  | blocks :: rest => remaining (budget - (assemble [] blocks).length) rest

theorem accounting (budget : Nat) (reads : List Member) :
    remaining budget reads = budget - (reads.map (fun blocks => blocks.flatten.length)).sum := by
  induction reads generalizing budget with
  | nil => simp [remaining]
  | cons blocks rest ih => simp [remaining, chunks, ih, Nat.sub_sub]

theorem archiveProjection {c : Photo.Convert} {a b : String} {i : Photo.Input}
    (h : Photo.Represents c a b i) (reads : List Member)
    (decode : String → Bytes) (inverse : ∀ x, decode (encode x) = x) :
    (fromReads encode process (Photo.render c a b) reads).map
        (fun x => (decode x.original, decode x.download, Photo.readField x.gps)) =
      reads.map (fun blocks => (blocks.flatten, process blocks.flatten, some i)) := by
  have location := Photo.recovery (Photo.presentation h)
  simp [fromReads, items, traversal, List.map_map, Function.comp_def, photo, inverse,
    chunks, location]

-- app/src/game_services.cpp:214,220,224,227,229-230,234-235.
-- The two service calls are recorded in execution order, not executed.
inductive Write where
  | photos (batch : List Item)
  | rig (label id : String)

def captureFlow (store : List Item → List Saved) (label : String)
    (gps : Photo.Field) (frame : Bytes) : Option (List Write × Capture) :=
  let batch := items encode process gps (.jpeg frame)
  (capture label (store batch)).map fun result =>
    ([.photos batch, .rig label result.patchId], result)

theorem firstSaved {c : Photo.Convert} {a b : String} {i : Photo.Input}
    (h : Photo.Represents c a b i) (store : List Item → List Saved)
    (label : String) (frame : Bytes) (saved : Saved) (more : List Saved)
    (reply : store [photo encode process (Photo.render c a b) frame] = saved :: more)
    (kept : saved.gps = Photo.render c a b) :
    ∃ result, captureFlow encode process store label (Photo.render c a b) frame =
      some ([.photos [photo encode process (Photo.render c a b) frame],
        .rig label saved.id], result) ∧
      result.session = label ∧ result.saved = saved ∧ result.status = 201 ∧
      Photo.readField result.saved.gps = some i := by
  refine ⟨⟨saved.id, 201, label, saved⟩, ?_, rfl, rfl, rfl, ?_⟩
  · simp only [captureFlow, items, reply]
    rfl
  · change Photo.readField saved.gps = some i
    rw [kept]
    exact Photo.recovery (Photo.presentation h)

end Albums

namespace Camera

variable {α : Type}

def run (v : View α) : List (Patch α) → View α
  | [] => v
  | p :: ps => run (update v p) ps

def combine : List (Patch α) → Patch α
  | [] => ⟨none, none, none, ""⟩
  | p :: ps => overlay p (combine ps)

theorem history (v : View α) (ps : List (Patch α)) :
    run v ps = update v (combine ps) := by
  induction ps generalizing v with
  | nil => exact (unchanged v).symm
  | cons p ps ih => rw [run, ih, consecutive, combine]

-- gameserver/src/udp_server.cpp:547-567. None denotes no configured store.
def sync (v : View α) (p : Patch α) (post : Option (View α → Bool × Int)) :=
  let next := update v p
  let outcome := (post.map fun send => send next).getD (false, 0)
  (reportFields next, outcome)

theorem reported (v : View α) (ps : List (Patch α)) (p : Patch α)
    (post : Option (View α → Bool × Int)) :
    let final := update v (overlay (combine ps) p)
    sync (run v ps) p post =
      (syncFields final, match post with | none => (false, 0) | some send => send final) := by
  cases post <;> simp only [sync, history, consecutive] <;> rfl

end Camera

namespace Words

-- The converse of roundTrip: decoding does not discard any of the four lanes.
theorem recoverBytes (x : Four) : writeBE ⟨readBE x, fits x⟩ = x := by
  cases x with
  | mk a b c d =>
    simp only [writeBE, readBE, low, Four.mk.injEq, Fin.ext_iff]
    omega

theorem uniqueBytes (x y : Four) (h : saveBE x = saveBE y) : x = y := by
  have eq : (⟨readBE x, fits x⟩ : Word) = ⟨readBE y, fits y⟩ := Fin.ext h
  exact (recoverBytes x).symm.trans ((congrArg writeBE eq).trans (recoverBytes y))

end Words

namespace Cache

-- src/store.cpp:32-35,89-97,108-110,119-120. Observe metadata values
-- after successful publication; label bytes stop at the first NUL.
structure Policy where
  label : Bytes
  ttl : UInt32

def initialPolicy : Policy := ⟨"default:".toUTF8.data.toList, 60⟩

def published (label : Bytes) (ttl : UInt32) : Policy :=
  ⟨label.take (if label.length ≥ 48 then 47 else label.length), ttl⟩

def copied (p : Policy) := (p.label ++ [0], p.label.length)

def region (name : Bytes) := name.take (min name.length 63)

theorem readPublished (label : Bytes) (ttl : UInt32) :
    let p := published label ttl
    copied p = (label.take 47 ++ [0], min label.length 47) ∧ p.ttl = ttl := by
  have cut : (published label ttl).label = label.take 47 := by
    unfold published
    split
    · rfl
    · change label.take label.length = label.take 47
      rw [List.take_length, List.take_of_length_le (by omega : label.length ≤ 47)]
  refine ⟨?_, rfl⟩
  change ((published label ttl).label ++ [0], (published label ttl).label.length) = _
  rw [cut, List.length_take, Nat.min_comm]

theorem policyStable (label : Bytes) (ttl replacement : UInt32) :
    copied (published (published label ttl).label replacement) = copied (published label ttl) := by
  rw [(readPublished _ _).1]
  have bound : (published label ttl).label.length ≤ 47 := by
    simp only [published, List.length_take]
    split <;> omega
  rw [List.take_of_length_le bound, Nat.min_eq_left bound]
  rfl

theorem regionStable (name : Bytes) :
    region (region name) = region name ∧ (region name).length = min name.length 63 := by
  have size : (region name).length = min name.length 63 := by
    rw [region, List.length_take]
    omega
  refine ⟨?_, size⟩
  apply List.take_of_length_le
  omega

inductive Change where
  | put (key : String) (value : Bytes)
  | remove (p : String)

def applyAll (xs : Entries) : List Change → Entries
  | [] => xs
  | .put k v :: rest => applyAll (put k v xs) rest
  | .remove p :: rest => applyAll (evict p xs).1 rest

-- A one-key observer has no map or traversal state.
def observe (q : String) (value : Bytes) : List Change → Bytes
  | [] => value
  | .put k v :: rest => observe q (if k = q then v else value) rest
  | .remove p :: rest => observe q (if q.startsWith p then [] else value) rest

theorem traceLookup (q : String) (xs : Entries) (ops : List Change) :
    lookup q (applyAll xs ops) = observe q (lookup q xs) ops := by
  induction ops generalizing xs with
  | nil => rfl
  | cons op rest ih =>
    cases op <;> simp only [applyAll, observe, ih, afterPut, afterEvict]

end Cache

namespace Smoke

-- src/main.cpp:16-17. The optional argument is already converted to an int.
def mainResult (argument : Option Int) (serve : Int → Int) :=
  exitCode (serve (argument.getD 0))

theorem selectedSocket (argument : Option Int) (serve : Int → Int) :
    mainResult argument serve = 0 ↔
      0 ≤ (match argument with | none => serve 0 | some fd => serve fd) := by
  cases argument <;> exact (exitStatus _).1

-- src/worker.cpp:37-40. Only the post-read return value, not OS collection.
def sampleResult (rc : Int) (count : Nat) : Int :=
  if rc = 0 then (count : Int) else -1

theorem returnedCount (rc : Int) (count : Nat) :
    (sampleResult rc count = count ↔ rc = 0) ∧
      (sampleResult rc count < 0 ↔ rc ≠ 0) := by
  unfold sampleResult
  split <;> omega

end Smoke
