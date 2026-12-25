namespace Photo

abbrev Input := Option (Int × Int)
abbrev Field := Option (List Int)

def Admitted : Input → Prop
  | none => True
  | some (lat, lon) => -90 ≤ lat ∧ lat ≤ 90 ∧ -180 ≤ lon ∧ lon ≤ 180

def Meets (input : Input) (field : Field) : Prop :=
  match input with
  | none => field = none
  | some (lat, lon) =>
    ∃ xs : List Int, field = some xs ∧ xs.length = 2 ∧
      xs[0]? = some lat ∧ xs[1]? = some lon

def readField : Field → Option Input
  | none => some none
  | some [lat, lon] => some (some (lat, lon))
  | some _ => none

end Photo
