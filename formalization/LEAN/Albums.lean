import Photo

namespace Albums

abbrev Bytes := List UInt8

structure Item where
  gps : Photo.Field
  original : String
  download : String

-- app/src/media.cpp:19-23,55. Both external transformations are opaque.
def capacity (n : Nat) := 4 * ((n + 2) / 3) + 1

theorem encodedSpace (n : Nat) :
    ∃ blocks : Nat, capacity n = 4 * blocks + 1 ∧
      n ≤ 3 * blocks ∧ 3 * blocks < n + 3 := by
  exact ⟨(n + 2) / 3, rfl, by omega, by omega⟩

-- app/src/collection.cpp:50-55. Successful reads append their exact byte spans.
def assemble (acc : Bytes) : List Bytes → Bytes
  | [] => acc
  | block :: rest => assemble (acc ++ block) rest

theorem chunks (acc : Bytes) (blocks : List Bytes) :
    assemble acc blocks = acc ++ blocks.flatten := by
  induction blocks generalizing acc with
  | nil => simp [assemble]
  | cons block rest ih => simp [assemble, ih, List.append_assoc]

variable (encode : Bytes → String) (process : Bytes → Bytes)

def photo (gps : Photo.Field) (bytes : Bytes) : Item :=
  ⟨gps, encode bytes, encode (process bytes)⟩

-- app/src/collection.cpp:24,28,55,59-61. Members here are already assembled.
def collect (gps : Photo.Field) (acc : List Item) : List Bytes → List Item
  | [] => acc
  | x :: xs => collect gps (acc ++ [photo encode process gps x]) xs

theorem traversal (gps : Photo.Field) (acc : List Item) (xs : List Bytes) :
    collect encode process gps acc xs =
      acc ++ xs.map (photo encode process gps) := by
  induction xs generalizing acc with
  | nil => simp [collect]
  | cons x xs ih => simp [collect, ih, List.append_assoc]

-- app/src/api.cpp:60-63. Capture uses the same single-item construction.
inductive Upload where
  | jpeg (bytes : Bytes)
  | archive (members : List Bytes)

def items (gps : Photo.Field) : Upload → List Item
  | .jpeg x => [photo encode process gps x]
  | .archive xs => collect encode process gps [] xs

theorem single (gps : Photo.Field) (x : Bytes) :
    items encode process gps (.jpeg x) = items encode process gps (.archive [x]) := by
  rfl

theorem contents (gps : Photo.Field) (xs : List Bytes)
    (decode : String → Bytes) (inverse : ∀ b, decode (encode b) = b) :
    let batch := items encode process gps (.archive xs)
    batch.length = xs.length ∧
    batch.map (fun x => decode x.original) = xs ∧
    batch.map (fun x => decode x.download) = xs.map process := by
  simp [items, traversal, List.map_map, Function.comp_def, photo, inverse]

theorem sharedLocation {c : Photo.Convert} {a b : String} {i : Photo.Input}
    (h : Photo.Represents c a b i) (xs : List Bytes) (item : Item)
    (mem : item ∈ items encode process (Photo.render c a b) (.archive xs)) :
    Photo.readField item.gps = some i := by
  simp only [items, traversal, List.nil_append] at mem
  obtain ⟨_, _, rfl⟩ := List.mem_map.mp mem
  exact Photo.recovery (Photo.presentation h)

structure Saved where
  id : String
  gps : Photo.Field

structure Capture where
  patchId : String
  status : Nat
  session : String
  saved : Saved

-- app/src/game_services.cpp:224-235. Model only the two successful writes.
def capture (session : String) (reply : List Saved) : Option Capture :=
  reply.head?.map fun x => ⟨x.id, 201, session, x⟩

theorem linked (session : String) (x : Saved) (rest : List Saved) :
    ∃ r, capture session (x :: rest) = some r ∧ r.status = 201 ∧
      r.session = session ∧ r.saved = x ∧ r.patchId = r.saved.id := by
  exact ⟨⟨x.id, 201, session, x⟩, rfl, rfl, rfl, rfl, rfl⟩

theorem capturedLocation {c : Photo.Convert} {a b : String} {i : Photo.Input}
    (h : Photo.Represents c a b i) (session id : String) (image : Bytes)
    (store : Item → Saved) (preserves : ∀ x, store x = ⟨id, x.gps⟩) :
    let batch := items encode process (Photo.render c a b) (.jpeg image)
    ∃ r, capture session (batch.map store) = some r ∧
      r.patchId = id ∧ Photo.readField r.saved.gps = some i := by
  refine ⟨⟨id, 201, session, ⟨id, Photo.render c a b⟩⟩, ?_, rfl, ?_⟩
  · simp only [items, List.map_cons, List.map_nil, preserves]
    rfl
  · exact Photo.recovery (Photo.presentation h)

end Albums
