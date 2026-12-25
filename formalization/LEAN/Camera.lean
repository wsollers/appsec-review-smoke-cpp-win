namespace Camera

-- gameserver/src/udp_server.cpp:301-306,529-535. A scalar is copied, never computed.
abbrev Vec3 (α : Type) := α × α × α

structure View (α : Type) where
  fov : α
  position : Vec3 α
  rotation : Vec3 α
  preset : String

structure Patch (α : Type) where
  fov : Option α
  position : Option (Vec3 α)
  rotation : Option (Vec3 α)
  preset : String

variable {α : Type}

def update (v : View α) (p : Patch α) : View α :=
  ⟨p.fov.getD v.fov, p.position.getD v.position, p.rotation.getD v.rotation,
    if p.preset = "" then v.preset else p.preset⟩

def overlay (p q : Patch α) : Patch α :=
  ⟨q.fov.or p.fov, q.position.or p.position, q.rotation.or p.rotation,
    if q.preset = "" then p.preset else q.preset⟩

theorem consecutive (v : View α) (p q : Patch α) :
    update (update v p) q = update v (overlay p q) := by
  by_cases h : q.preset = "" <;> simp [update, overlay, h]

theorem unchanged (v : View α) :
    update v ⟨none, none, none, ""⟩ = v := by
  rfl

theorem stable (v : View α) (p : Patch α) :
    update (update v p) p = update v p := by
  rw [consecutive]
  simp [overlay]

-- Lines 537-544 and 559-564 construct separate JSON objects.
def syncFields (v : View α) := (v.fov, v.position, v.rotation, v.preset)

def reportFields (v : View α) := (v.fov, v.position, v.rotation, v.preset)

theorem synchronized (v : View α) (p q : Patch α) :
    reportFields (update (update v p) q) = syncFields (update v (overlay p q)) := by
  rw [consecutive]
  rfl

theorem moveOnly (v : View α) (x y z : α) :
    syncFields (update v ⟨none, some (x, y, z), none, ""⟩) =
      (v.fov, (x, y, z), v.rotation, v.preset) := by
  rfl

end Camera
