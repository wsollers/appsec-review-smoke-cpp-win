namespace Projection

inductive GPS where
  | null
  | pair (latitude longitude : Int)
  deriving DecidableEq

-- app/src/media.cpp:27-30. The callback abstracts successful conversion only.
def coordinates (coordinate : String → Int → Int)
    (latitude longitude : String) : GPS :=
  if latitude.isEmpty && longitude.isEmpty then
    .null
  else
    .pair (coordinate latitude 90) (coordinate longitude 180)

-- app/src/media.cpp:32,55. Observe only the returned object's gps member.
def photoGPS (gps : GPS) : GPS :=
  gps

end Projection
