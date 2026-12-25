namespace Services

-- app/src/{api:69-70,game_services:89-93,economy:188-192,
-- matchmaking:108-112,save_crash:193-197}. Only successful replies.
inductive Adapter where
  | photo | game | economy | matchmaking | save (defaultType : String)

def fallback : Adapter → String
  | .photo => ""
  | .save t => t
  | .game | .economy | .matchmaking => "application/json"

structure Reply where
  status : Nat
  payload : Option (String × String)

def relay (adapter : Adapter) (status : Nat) (body media : String) : Reply :=
  if status = 204 then ⟨status, none⟩
  else ⟨status, some (body, if media = "" then fallback adapter else media)⟩

theorem statusAndContent (a : Adapter) (s : Nat) (body media : String) :
    (relay a s body media).status = s ∧
    ((relay a s body media).payload = none ↔ s = 204) := by
  by_cases h : s = 204 <;> simp [relay, h]

theorem typed (a : Adapter) {s : Nat} (body : String) {media : String}
    (hs : s ≠ 204) (ht : media ≠ "") :
    relay a s body media = ⟨s, some (body, media)⟩ := by
  simp [relay, hs, ht]

theorem untyped (a : Adapter) {s : Nat} (body : String) (hs : s ≠ 204) :
    (relay a s body "").payload = some (body, fallback a) := by
  simp [relay, hs]

theorem jsonAdaptersAgree (s : Nat) (body media : String) :
    relay .game s body media = relay .economy s body media ∧
    relay .economy s body media = relay .matchmaking s body media ∧
    relay .matchmaking s body media = relay (.save "application/json") s body media := by
  exact ⟨rfl, rfl, rfl⟩

-- with_query in game_services:50-60, matchmaking:69-79, save_crash:53-63.
-- A token retains one encoded name/value pair and the separator before it.
abbrev Field := String × String
inductive Separator where
  | question | ampersand
abbrev Token := Separator × Field

def emit (first : Bool) : List Field → List Token
  | [] => []
  | kv :: rest =>
    ((if first then .question else .ampersand), kv) :: emit false rest

def text (t : Token) : String :=
  (match t.1 with | .question => "?" | .ampersand => "&") ++
    t.2.1 ++ "=" ++ t.2.2

def withQuery (base : String) (fields : List Field) :=
  base ++ String.join ((emit true fields).map text)

theorem emptyQuery (base : String) : withQuery base [] = base := by
  simp [withQuery, emit]

theorem ordered (first : Bool) (fields : List Field) :
    (emit first fields).map Prod.snd = fields := by
  induction fields generalizing first with
  | nil => rfl
  | cons kv rest ih => simp [emit, ih]

theorem separators (x : Field) (xs : List Field) :
    (emit true (x :: xs)).map Prod.fst =
      .question :: List.replicate xs.length .ampersand := by
  have tail : (emit false xs).map Prod.fst =
      List.replicate xs.length .ampersand := by
    induction xs with
    | nil => rfl
    | cons kv rest ih => simp [emit, ih, List.replicate_succ]
  exact congrArg (List.cons Separator.question) tail

theorem rendered (base : String) (x : Field) (xs : List Field) :
    withQuery base (x :: xs) =
      base ++ (("?" ++ x.1 ++ "=" ++ x.2) ++
        String.join (xs.map fun p => "&" ++ p.1 ++ "=" ++ p.2)) := by
  have tail : (emit false xs).map text =
      xs.map (fun p => "&" ++ p.1 ++ "=" ++ p.2) := by
    induction xs with
    | nil => rfl
    | cons kv rest ih =>
      rw [emit, List.map_cons, ih, List.map_cons]
      rfl
  rw [withQuery, emit, List.map_cons, tail]
  simp [text]

end Services
