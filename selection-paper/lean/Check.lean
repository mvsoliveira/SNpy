import ThreeComparator.Basic
open ThreeComparator

#print axioms three_comparator
#print axioms three_comparator_of_rigid

-- A concrete (4,8)-selector with 14 comparators (file top4_of_8_L14D5.txt), as a sanity check of
-- the definitions: it selects, and some extreme path has three comparators.
def net8 : Network 8 := [(1, 7), (0, 6), (1, 3), (4, 6), (1, 4), (3, 6), (0, 5), (2, 7), (0, 2), (5, 7), (4, 5), (2, 3), (2, 5), (3, 4)]

def allInputs : List (Fin 8 → Bool) :=
  (List.range 256).map (fun m => fun i => Nat.testBit m i.val)

def outs (t : ℕ) : List (List Bool) :=
  ((allInputs.filter (fun x => weight x = t)).map (fun x => (List.finRange 8).map (eval net8 x))).eraseDups

#eval (outs 4).length          -- 1: all inputs with four ones give the same output
#eval outs 4                   -- ones on the last four lines
#eval (outs 3).length          -- more than 1: it is not a selector for t = 3
#eval (List.finRange 8).map (fun x => (minPath net8 x, maxPath net8 x))
#eval net8.length

#print axioms eval_single_zero
#print axioms eval_single_one
#check @three_comparator
-- a false statement must be rejected (kept as a comment after trying it once):
-- example : (2 : ℕ) + 2 = 5 := by decide
