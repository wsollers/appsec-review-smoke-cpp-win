import Photo

namespace Photo

-- Negative control: only the presentation is mutated; the two inputs stay fixed.
theorem swapRejected :
    Admitted (some (1, 2)) ∧ ¬ Meets (some (1, 2)) (some [2, 1]) := by
  constructor
  · simp [Admitted]
  · simp [Meets]

#print axioms presentation
#print axioms recovery
#print axioms noCollision
#print axioms representable
#print axioms swapRejected

end Photo
