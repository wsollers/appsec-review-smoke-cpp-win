import Services
import Words

namespace Services

-- Value semantics shared by the four storage adapters. atoi is an external
-- conversion, consulted only for a present, nonempty environment value.
def configured {α : Type} (convert : String → α) (defaultValue : α) :
    Option String → α
  | none => defaultValue
  | some s => if s = "" then defaultValue else convert s

structure Client where
  host : String
  port : Int
  connect : Nat
  read : Nat
  write : Nat

def timeouts (client : Client) : Client :=
  { client with connect := 2, read := 10, write := 10 }

def storage (atoi : String → Int) (host port : Option String) :=
  timeouts ⟨configured id "storage" host, configured atoi 8090 port, 0, 0, 0⟩

theorem defaults (atoi : String → Int) (host port : Option String)
    (h : host = none ∨ host = some "") (p : port = none ∨ port = some "") :
    storage atoi host port = ⟨"storage", 8090, 2, 10, 10⟩ := by
  rcases h with rfl | rfl <;> rcases p with rfl | rfl <;> rfl

theorem overrides (atoi : String → Int) (host port : String)
    (h : host ≠ "") (p : port ≠ "") :
    storage atoi (some host) (some port) = ⟨host, atoi port, 2, 10, 10⟩ := by
  simp [storage, timeouts, configured, h, p]

theorem timeoutOnly (c : Client) :
    (timeouts c).host = c.host ∧ (timeouts c).port = c.port ∧
      timeouts (timeouts c) = timeouts c := ⟨rfl, rfl, rfl⟩

-- app/src/game_services.cpp:37-48, matchmaking.cpp:56-67,
-- save_crash.cpp:40-51. Classify bytes in the ordinary C locale.
abbrev Octet := Words.Octet
abbrev RawField := List Octet × List Octet

def plain (n : Nat) : Bool :=
  decide ((48 ≤ n ∧ n ≤ 57) ∨ (65 ≤ n ∧ n ≤ 90) ∨ (97 ≤ n ∧ n ≤ 122) ∨
    n = 45 ∨ n = 95 ∨ n = 46 ∨ n = 126)

def digit (n : Nat) := if n < 10 then n + 48 else n + 55

def encodeByte (x : Octet) : List Char :=
  if plain x.val then [Char.ofNat x.val]
  else ['%', Char.ofNat (digit (x.val / 16)), Char.ofNat (digit (x.val % 16))]

def encode (xs : List Octet) := String.ofList (xs.flatMap encodeByte)

def encodedField (f : RawField) : Field := (encode f.1, encode f.2)

theorem uppercaseDigits (n : Nat) (h : n < 16) :
    (48 ≤ digit n ∧ digit n ≤ 57) ∨ (65 ≤ digit n ∧ digit n ≤ 70) := by
  unfold digit
  split <;> omega

theorem encodedWidth (xs : List Octet) :
    (encode xs).length = xs.length + 2 * (xs.filter (fun x => !plain x.val)).length := by
  unfold encode
  induction xs with
  | nil => rfl
  | cons x xs ih =>
    simp only [String.length_ofList] at ih ⊢
    rw [List.flatMap_cons, List.length_append, ih]
    cases h : plain x.val <;> simp [encodeByte, h] <;> omega

-- The three GET adapters that call with_query, after operation selection.
inductive Listing where
  | telemetry | queues | crashes

def destination : Listing → String
  | .telemetry => "/telemetry"
  | .queues => "/matchmaking/queue-stats"
  | .crashes => "/crashes"

def handler : Listing → Adapter
  | .telemetry => .game
  | .queues => .matchmaking
  | .crashes => .save "application/json"

def request (op : Listing) (fields : List RawField) :=
  withQuery (destination op) (fields.map encodedField)

def listing (op : Listing) (fields : List RawField) (get : String → Nat × String × String) :=
  let (status, body, media) := get (request op fields)
  relay (handler op) status body media

theorem queryText (op : Listing) (x : RawField) (xs : List RawField) :
    request op (x :: xs) =
      destination op ++ (("?" ++ encode x.1 ++ "=" ++ encode x.2) ++
        String.join (xs.map fun p => "&" ++ encode p.1 ++ "=" ++ encode p.2)) := by
  rw [request, List.map_cons, rendered, List.map_map]
  rfl

theorem listingReply (op : Listing) (xs : List RawField)
    (get : String → Nat × String × String) (body : String)
    (success : get (request op xs) = (200, body, "")) :
    listing op xs get = ⟨200, some (body, "application/json")⟩ := by
  rw [listing, success]
  cases op <;> rfl

-- The game service operations that pair a getter with a JSON update.
inductive Resource where
  | achievements | motd | mods
  | title (revision key : String)
  | rig (label : String)

def getPath : Resource → String
  | .achievements => "/achievements"
  | .motd => "/motd"
  | .mods => "/mods"
  | .title revision key => "/title-storage/" ++ revision ++ "/" ++ key
  | .rig label => "/camera/rig/" ++ label

def postPath : Resource → String
  | .achievements => "/achievements"
  | .motd => "/motd"
  | .mods => "/mods"
  | .title revision key => "/title-storage/" ++ revision ++ "/" ++ key
  | .rig label => "/camera/rig/" ++ label

def titleKeys (revision : String) := "/title-storage/" ++ revision
def packagePath (modId : String) := "/mods/" ++ modId ++ "/package"

theorem pairedPaths (r : Resource) : getPath r = postPath r := by
  cases r <;> rfl

theorem nestedPaths (revision key modId : String) :
    postPath (.title revision key) = titleKeys revision ++ "/" ++ key ∧
    packagePath modId = getPath .mods ++ "/" ++ modId ++ "/package" := by
  exact ⟨rfl, rfl⟩

-- app/src/api.cpp:49-52,100-103. The ASCII "/api" prefix has four bytes.
def stripApi (path : List UInt8) := path.drop 4

theorem apiSuffix (suffix : List UInt8) :
    stripApi ([47, 97, 112, 105] ++ suffix) = suffix := rfl

end Services

namespace Studio

-- gameserver/src/udp_server.cpp:165-181. Input addresses are already displayed
-- by the platform and ports are already in host order.
inductive Address where
  | ipv4 (ip : String) (port : Fin 65536)
  | ipv6 (ip : String) (port : Fin 65536)
  | other

def endpoint : Address → String
  | .ipv4 ip p => ip ++ ":" ++ toString p.val
  | .ipv6 ip p => "[" ++ ip ++ "]:" ++ toString p.val
  | .other => "unknown"

theorem bracketWidth (ip : String) (p : Fin 65536) :
    (endpoint (.ipv6 ip p)).length = (endpoint (.ipv4 ip p)).length + 2 := by
  simp only [endpoint, String.length_append, show "[".length = 1 by decide,
    show "]:".length = 2 by decide, show ":".length = 1 by decide]
  omega

-- Lines 98-103. Nonnegative epoch durations represented in nanoseconds.
def milliseconds (ns : Nat) := ns / 1000000

theorem clockInterval (ns : Nat) :
    milliseconds ns * 1000000 ≤ ns ∧ ns < (milliseconds ns + 1) * 1000000 := by
  unfold milliseconds
  omega

end Studio
