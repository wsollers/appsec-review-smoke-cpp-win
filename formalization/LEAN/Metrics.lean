namespace Metrics

abbrev Bytes := List UInt8

-- src/store.cpp:156-166. The final unterminated span is emitted only if
-- nonempty. A delimiter completes a span even when the span is empty.
structure Span where
  bytes : Bytes
  terminated : Bool

def scan (acc : Bytes) : Bytes → List Span
  | [] => if acc = [] then [] else [⟨acc, false⟩]
  | x :: xs =>
    if x = 59 then ⟨acc, true⟩ :: scan [] xs else scan (acc ++ [x]) xs

def rejoin : List Span → Bytes
  | [] => []
  | s :: xs => s.bytes ++ (if s.terminated then [59] else []) ++ rejoin xs

theorem lossless (acc input : Bytes) :
    rejoin (scan acc input) = acc ++ input := by
  induction input generalizing acc with
  | nil => by_cases h : acc = [] <;> simp [scan, h, rejoin]
  | cons x xs ih =>
    by_cases h : x = 59 <;> simp [scan, h, rejoin, ih, List.append_assoc]

theorem boundaries (acc input : Bytes) (clean : (59 : UInt8) ∉ acc) :
    ∀ s ∈ scan acc input, (59 : UInt8) ∉ s.bytes ∧
      (s.terminated = false → s.bytes ≠ []) := by
  induction input generalizing acc with
  | nil =>
    by_cases h : acc = [] <;> simp [scan, h, clean]
  | cons x xs ih =>
    by_cases h : x = 59
    · simp only [scan, h, ↓reduceIte]
      intro s hs
      rcases List.mem_cons.mp hs with rfl | rest
      · exact ⟨clean, by simp⟩
      · exact ih [] (by simp) s rest
    · simp only [scan, h, ↓reduceIte]
      exact ih _ (by simp [clean, Ne.symm h])

-- "metric." and LF in the ASCII execution character set.
def line (s : Span) : Bytes :=
  [109, 101, 116, 114, 105, 99, 46] ++ s.bytes ++ [10]

structure Output where
  text : Bytes
  written : Nat

def appendLines (out : Output) : List Span → Output
  | [] => out
  | s :: xs =>
    appendLines ⟨out.text ++ line s, out.written + (line s).length⟩ xs

def serialize (input : Bytes) := appendLines ⟨[], 0⟩ (scan [] input)

theorem ordered (out : Output) (spans : List Span) :
    (appendLines out spans).text = out.text ++ (spans.map line).flatten ∧
    (appendLines out spans).written = out.written +
      (spans.map (fun s => s.bytes.length)).sum + 8 * spans.length := by
  induction spans generalizing out with
  | nil => simp [appendLines]
  | cons s xs ih =>
    rw [appendLines]
    obtain ⟨ht, hw⟩ := ih ⟨out.text ++ line s, out.written + (line s).length⟩
    constructor
    · rw [ht]
      simp [List.append_assoc]
    · rw [hw]
      simp [line]
      omega

theorem byteCount (out : Output) (spans : List Span) (h : out.written = out.text.length) :
    (appendLines out spans).written = (appendLines out spans).text.length := by
  induction spans generalizing out with
  | nil => exact h
  | cons s xs ih =>
    rw [appendLines]
    apply ih
    simp [h]

theorem batch (input : Bytes) :
    (serialize input).text = ((scan [] input).map line).flatten ∧
    (serialize input).written = (serialize input).text.length := by
  constructor
  · exact (ordered ⟨[], 0⟩ (scan [] input)).1
  · exact byteCount ⟨[], 0⟩ (scan [] input) rfl

end Metrics

namespace Sampler

-- src/store.cpp:13-25,171-179. Observe the written prefix and terminator,
-- not unused bytes in a slot. The counter is an unsigned 32-bit value.
abbrev SeqNo := Fin 4294967296
abbrev Index := Fin 16

structure Entry where
  seq : SeqNo
  data : List UInt8

structure State where
  counter : SeqNo
  slots : Index → Entry

def initial : State := ⟨0, fun _ => ⟨0, [0]⟩⟩

def advance (n : SeqNo) (k : Nat) : SeqNo :=
  ⟨(n.val + k) % 4294967296, Nat.mod_lt _ (by decide)⟩

def index (n : SeqNo) : Index := ⟨n.val % 16, Nat.mod_lt _ (by decide)⟩

def payload (xs : List UInt8) := xs.take (xs.length % 64) ++ [0]

def record (s : State) : Option (List UInt8) → State × SeqNo
  | none => (s, 0)
  | some xs =>
    let n := advance s.counter 1
    (⟨n, fun i => if i = index n then ⟨n, payload xs⟩ else s.slots i⟩, n)

theorem absent (s : State) : record s none = (s, 0) := rfl

theorem sampleLength (xs : List UInt8) :
    (payload xs).length = xs.length % 64 + 1 ∧ (payload xs).length ≤ 64 := by
  simp [payload]
  omega

theorem selected (s : State) (xs : List UInt8) :
    let r := record s (some xs)
    r.2 = r.1.counter ∧ r.2 = advance s.counter 1 ∧
    r.1.slots (index r.2) = ⟨r.2, payload xs⟩ ∧
    ∀ i, i ≠ index r.2 → r.1.slots i = s.slots i := by
  refine ⟨rfl, rfl, ?_, ?_⟩
  · simp [record]
  · intro i h
    simp only [record] at h ⊢
    simp [h]

def run (s : State) : List (List UInt8) → State
  | [] => s
  | x :: xs => run (record s (some x)).1 xs

theorem progress (s : State) (xs : List (List UInt8)) :
    (run s xs).counter = advance s.counter xs.length := by
  induction xs generalizing s with
  | nil =>
    apply Fin.ext
    simp [run, advance, Nat.mod_eq_of_lt s.counter.isLt]
  | cons x xs ih =>
    rw [run, ih]
    apply Fin.ext
    simp only [record, advance, List.length_cons]
    rw [Nat.mod_add_mod]
    congr 1
    omega

theorem cycle (s : State) (xs : List (List UInt8)) :
    index (run s xs).counter = index s.counter ↔ xs.length % 16 = 0 := by
  rw [progress, Fin.ext_iff]
  simp only [index, advance]
  rw [Nat.mod_mod_of_dvd _ (by decide : 16 ∣ 4294967296), Nat.add_mod]
  omega

theorem latest (s : State) (xs : List (List UInt8)) (last : List UInt8) :
    let final := run s (xs ++ [last])
    final.slots (index final.counter) = ⟨final.counter, payload last⟩ := by
  induction xs generalizing s with
  | nil => exact (selected s last).2.2.1
  | cons x xs ih => exact ih (record s (some x)).1

theorem fromStartup (xs : List (List UInt8)) :
    (run initial xs).counter.val = xs.length % 4294967296 ∧
    (index (run initial xs).counter).val = xs.length % 16 := by
  rw [progress]
  change (0 + xs.length) % 4294967296 = _ ∧ ((0 + xs.length) % 4294967296) % 16 = _
  rw [Nat.zero_add, Nat.mod_mod_of_dvd _ (by decide : 16 ∣ 4294967296)]
  exact ⟨rfl, rfl⟩

end Sampler
