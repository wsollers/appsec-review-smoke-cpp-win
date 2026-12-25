namespace Cache

-- src/store.cpp:38-50. An unordered map is observed as a sequence of
-- distinct entries. A missing key and an empty vector both yield no bytes.
abbrev Bytes := List UInt8
abbrev Entry := String × Bytes
abbrev Entries := List Entry

def put (key : String) (value : Bytes) : Entries → Entries
  | [] => [(key, value)]
  | e :: rest =>
    if e.1 = key then (key, value) :: rest else e :: put key value rest

def lookup (key : String) : Entries → Bytes
  | [] => []
  | e :: rest => if e.1 = key then e.2 else lookup key rest

theorem afterPut (k q : String) (v : Bytes) (xs : Entries) :
    lookup q (put k v xs) = if k = q then v else lookup q xs := by
  induction xs with
  | nil => simp [put, lookup]
  | cons e xs ih =>
    by_cases hk : e.1 = k
    · subst k
      by_cases hq : e.1 = q <;> simp [put, lookup, hq]
    · by_cases hq : e.1 = q
      · subst q
        simp [put, lookup, hk, Ne.symm hk]
      · simp [put, lookup, hk, hq, ih]

-- src/store.cpp:52-64. Erase a match, otherwise retain it, counting removals.
def evict (p : String) : Entries → Entries × Nat
  | [] => ([], 0)
  | e :: xs =>
    let r := evict p xs
    if e.1.startsWith p then (r.1, r.2 + 1) else (e :: r.1, r.2)

theorem counted (p : String) (xs : Entries) :
    (evict p xs).2 = (xs.filter (fun e => e.1.startsWith p)).length ∧
    (evict p xs).1.length + (evict p xs).2 = xs.length := by
  induction xs with
  | nil => exact ⟨rfl, rfl⟩
  | cons e xs ih =>
    cases h : e.1.startsWith p <;>
      simp [evict, h, ih.1] <;> omega

theorem afterEvict (p q : String) (xs : Entries) :
    lookup q (evict p xs).1 = if q.startsWith p then [] else lookup q xs := by
  induction xs with
  | nil => simp [evict, lookup]
  | cons e xs ih =>
    by_cases eq : e.1 = q
    · subst q
      cases h : e.1.startsWith p <;> simp [evict, lookup, h, ih]
    · cases h : e.1.startsWith p <;> simp [evict, lookup, h, eq, ih]

theorem repeated (p : String) (xs : Entries) :
    evict p (evict p xs).1 = ((evict p xs).1, 0) := by
  induction xs with
  | nil => rfl
  | cons e xs ih =>
    cases h : e.1.startsWith p <;> simp [evict, h, ih]

theorem storeThenEvict (p k : String) (v : Bytes) (xs : Entries) :
    lookup k (evict p (put k v xs)).1 = if k.startsWith p then [] else v := by
  simp [afterEvict, afterPut]

end Cache

namespace Smoke

-- src/main.cpp:17. The service result is supplied, not computed here.
def exitCode (result : Int) : Nat := if result ≥ 0 then 0 else 1

theorem exitStatus (result : Int) :
    (exitCode result = 0 ↔ 0 ≤ result) ∧ (exitCode result = 1 ↔ result < 0) := by
  unfold exitCode
  split <;> omega

end Smoke
