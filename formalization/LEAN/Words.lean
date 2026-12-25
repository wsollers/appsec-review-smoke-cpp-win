namespace Words

abbrev Octet := Fin 256
abbrev Word := Fin 4294967296

structure Four where
  a : Octet
  b : Octet
  c : Octet
  d : Octet

-- gameserver/src/udp_protocol.hpp:47-59. Disjoint byte lanes are added;
-- right shift and low-byte masking are division and remainder.
def readBE (x : Four) : Nat :=
  x.a.val * 16777216 + x.b.val * 65536 + x.c.val * 256 + x.d.val

def low (n : Nat) : Octet := ⟨n % 256, Nat.mod_lt _ (by decide)⟩

def writeBE (w : Word) : Four :=
  ⟨low (w.val / 16777216), low (w.val / 65536), low (w.val / 256), low w.val⟩

-- app/src/save_crash.cpp:140-152. Inputs are already unsigned octets.
def saveBE (x : Four) : Nat :=
  x.a.val * 16777216 + x.b.val * 65536 + x.c.val * 256 + x.d.val

def saveLE (x : Four) : Nat :=
  x.a.val + x.b.val * 256 + x.c.val * 65536 + x.d.val * 16777216

def reverse (x : Four) : Four := ⟨x.d, x.c, x.b, x.a⟩

theorem fits (x : Four) : readBE x < 4294967296 := by
  unfold readBE
  omega

theorem roundTrip (w : Word) : readBE (writeBE w) = w.val := by
  simp only [readBE, writeBE, low]
  omega

theorem readers (x : Four) :
    saveBE x = readBE x ∧ saveLE (reverse x) = readBE x := by
  refine ⟨rfl, ?_⟩
  simp only [saveLE, reverse, readBE]
  omega

theorem crossRead (w : Word) :
    saveLE (reverse (writeBE w)) = w.val := by
  rw [(readers _).2, roundTrip]

end Words
