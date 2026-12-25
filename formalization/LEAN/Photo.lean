import Spec
import Projection

namespace Photo

abbrev Convert := String → Int → Int

def render (c : Convert) (a b : String) : Field :=
  match Projection.photoGPS (Projection.coordinates c a b) with
  | .null => none
  | .pair x y => some [x, y]

-- The bridge assumes numeric conversion, not the resulting field shape or order.
def Represents (c : Convert) (a b : String) : Input → Prop
  | none => a = "" ∧ b = ""
  | some (lat, lon) =>
    a.isEmpty = false ∧ b.isEmpty = false ∧ c a 90 = lat ∧ c b 180 = lon

variable {c : Convert} {a b : String} {i : Input}

theorem presentation (h : Represents c a b i) : Meets i (render c a b) := by
  cases i with
  | none =>
    obtain ⟨rfl, rfl⟩ := h
    rfl
  | some p =>
    obtain ⟨lat, lon⟩ := p
    obtain ⟨ha, _, hlat, hlon⟩ := h
    refine ⟨[lat, lon], ?_, rfl, rfl, rfl⟩
    simp [render, Projection.photoGPS, Projection.coordinates, ha, hlat, hlon]

theorem recovery {f : Field} (h : Meets i f) : readField f = some i := by
  cases i with
  | none =>
    change f = none at h
    rw [h]
    rfl
  | some p =>
    obtain ⟨lat, lon⟩ := p
    obtain ⟨xs, rfl, len, first, second⟩ := h
    match xs with
    | [] | [_] | _ :: _ :: _ :: _ => simp at len
    | [x, y] =>
      simp at first second
      rw [first, second]
      rfl

theorem noCollision {d : Convert} {u v : String} {j : Input}
    (hi : Represents c a b i) (hj : Represents d u v j)
    (same : render c a b = render d u v) : i = j := by
  have eq := congrArg readField same
  rw [recovery (presentation hi), recovery (presentation hj)] at eq
  exact Option.some.inj eq

-- Witnesses for the abstract callback interface, not a decimal parser.
theorem representable (input : Input) : ∃ c a b, Represents c a b input := by
  cases input with
  | none => exact ⟨fun _ _ => 0, "", "", rfl, rfl⟩
  | some p =>
    obtain ⟨lat, lon⟩ := p
    exact ⟨fun _ limit => if limit = 90 then lat else lon, "a", "b", rfl, rfl, rfl, rfl⟩

end Photo
