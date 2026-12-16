import Mathlib

/-!
# The three-comparator lemma for selection networks

A comparator network on `n` lines is a list of comparators `(i, j)`: the comparator puts the
smaller of the two values on line `i` and the larger on line `j`. Both orientations are allowed.

Main result, `three_comparator`: if a network maps all 0-1 inputs with `t₁` ones to one vector and
all 0-1 inputs with `t₂` ones to one vector, where `4 ≤ t₁ ≤ t₂ ≤ n - 4`, then some input meets at
least three comparators when it is the smallest of all inputs, or at least three comparators when
it is the largest of all inputs.

The proof follows the paper: take the first comparator `c` that touches a line already touched.
The comparators before it are pairwise disjoint. The extreme token on the shared line has met one
comparator, meets `c`, and then sits on an output line of `c` that no later comparator may touch.
The final value of that line depends on at most four inputs, which contradicts the hypothesis.
-/

namespace ThreeComparator

variable {n : ℕ}

/-- A comparator `(i, j)`: smaller value to line `i`, larger value to line `j`. -/
abbrev Comparator (n : ℕ) := Fin n × Fin n

/-- A network is a list of comparators, applied from left to right. -/
abbrev Network (n : ℕ) := List (Comparator n)

/-- The effect of one comparator on a 0-1 vector. -/
def Comparator.apply (c : Comparator n) (x : Fin n → Bool) : Fin n → Bool :=
  fun k => if k = c.1 then (x c.1 && x c.2) else if k = c.2 then (x c.1 || x c.2) else x k

/-- The output of a network on a 0-1 input. -/
def eval (net : Network n) (x : Fin n → Bool) : Fin n → Bool :=
  net.foldl (fun v c => c.apply v) x

/-- The token of an input that is the smallest of all: its line and the number of comparators met.
A comparator that touches the line moves the token to the output for the smaller value. -/
def minStep (s : Fin n × ℕ) (c : Comparator n) : Fin n × ℕ :=
  if s.1 = c.1 ∨ s.1 = c.2 then (c.1, s.2 + 1) else s

/-- The same for an input that is the largest of all. -/
def maxStep (s : Fin n × ℕ) (c : Comparator n) : Fin n × ℕ :=
  if s.1 = c.1 ∨ s.1 = c.2 then (c.2, s.2 + 1) else s

/-- Number of comparators met by the input on line `x` when it is the smallest of all inputs. -/
def minPath (net : Network n) (x : Fin n) : ℕ := (net.foldl minStep (x, 0)).2

/-- Number of comparators met by the input on line `x` when it is the largest of all inputs. -/
def maxPath (net : Network n) (x : Fin n) : ℕ := (net.foldl maxStep (x, 0)).2

/-- The number of ones of a 0-1 vector. -/
def weight (x : Fin n → Bool) : ℕ := (Finset.univ.filter (fun i => x i = true)).card

/-- All inputs with `t` ones have the same output. -/
def Rigid (net : Network n) (t : ℕ) : Prop :=
  ∀ x y : Fin n → Bool, weight x = t → weight y = t → eval net x = eval net y

/-- `(t, n)`-selector, in 0-1 form: there is a set `A` of lines such that every input with `t` ones
ends with its ones exactly on `A`. -/
def IsSelector (net : Network n) (t : ℕ) : Prop :=
  ∃ A : Finset (Fin n), ∀ x : Fin n → Bool, weight x = t → ∀ k, (eval net x k = true ↔ k ∈ A)

theorem IsSelector.rigid {net : Network n} {t : ℕ} (h : IsSelector net t) : Rigid net t := by
  obtain ⟨A, hA⟩ := h
  intro x y hx hy
  funext k
  have h1 := hA x hx k
  have h2 := hA y hy k
  by_cases hk : k ∈ A
  · rw [h1.mpr hk, h2.mpr hk]
  · have e1 : eval net x k = false := by
      cases h : eval net x k
      · rfl
      · exact absurd (h1.mp h) hk
    have e2 : eval net y k = false := by
      cases h : eval net y k
      · rfl
      · exact absurd (h2.mp h) hk
    rw [e1, e2]

/-! ### Basic facts about evaluation and tokens -/

theorem eval_nil (x : Fin n → Bool) : eval ([] : Network n) x = x := rfl

theorem eval_cons (c : Comparator n) (net : Network n) (x : Fin n → Bool) :
    eval (c :: net) x = eval net (c.apply x) := rfl

theorem eval_append (a b : Network n) (x : Fin n → Bool) :
    eval (a ++ b) x = eval b (eval a x) := by
  simp [eval, List.foldl_append]

/-- A comparator touches a line. -/
def Touches (c : Comparator n) (k : Fin n) : Prop := k = c.1 ∨ k = c.2

instance (c : Comparator n) (k : Fin n) : Decidable (Touches c k) := by
  unfold Touches; infer_instance

theorem apply_of_not_touches {c : Comparator n} {k : Fin n} (h : ¬ Touches c k)
    (x : Fin n → Bool) : c.apply x k = x k := by
  unfold Touches at h
  push Not at h
  simp [Comparator.apply, h.1, h.2]

/-- A line touched by no comparator keeps its value. -/
theorem eval_of_not_touches (net : Network n) (k : Fin n) (h : ∀ c ∈ net, ¬ Touches c k)
    (x : Fin n → Bool) : eval net x k = x k := by
  induction net generalizing x with
  | nil => rfl
  | cons c rest ih =>
    rw [eval_cons, ih (fun d hd => h d (List.mem_cons_of_mem _ hd))]
    exact apply_of_not_touches (h c List.mem_cons_self) x

theorem minStep_of_not_touches {c : Comparator n} {s : Fin n × ℕ} (h : ¬ Touches c s.1) :
    minStep s c = s := by
  unfold Touches at h
  simp [minStep, h]

theorem maxStep_of_not_touches {c : Comparator n} {s : Fin n × ℕ} (h : ¬ Touches c s.1) :
    maxStep s c = s := by
  unfold Touches at h
  simp [maxStep, h]

theorem foldl_minStep_of_not_touches (net : Network n) (s : Fin n × ℕ)
    (h : ∀ c ∈ net, ¬ Touches c s.1) : net.foldl minStep s = s := by
  induction net with
  | nil => rfl
  | cons c rest ih =>
    rw [List.foldl_cons, minStep_of_not_touches (h c List.mem_cons_self)]
    exact ih (fun d hd => h d (List.mem_cons_of_mem _ hd))

theorem foldl_maxStep_of_not_touches (net : Network n) (s : Fin n × ℕ)
    (h : ∀ c ∈ net, ¬ Touches c s.1) : net.foldl maxStep s = s := by
  induction net with
  | nil => rfl
  | cons c rest ih =>
    rw [List.foldl_cons, maxStep_of_not_touches (h c List.mem_cons_self)]
    exact ih (fun d hd => h d (List.mem_cons_of_mem _ hd))

theorem minStep_count_le (s : Fin n × ℕ) (c : Comparator n) : s.2 ≤ (minStep s c).2 := by
  unfold minStep; split <;> simp

theorem maxStep_count_le (s : Fin n × ℕ) (c : Comparator n) : s.2 ≤ (maxStep s c).2 := by
  unfold maxStep; split <;> simp

/-- The count of a token never decreases. -/
theorem foldl_minStep_count_le (net : Network n) (s : Fin n × ℕ) :
    s.2 ≤ (net.foldl minStep s).2 := by
  induction net generalizing s with
  | nil => exact le_refl _
  | cons c rest ih => exact le_trans (minStep_count_le s c) (ih (minStep s c))

theorem foldl_maxStep_count_le (net : Network n) (s : Fin n × ℕ) :
    s.2 ≤ (net.foldl maxStep s).2 := by
  induction net generalizing s with
  | nil => exact le_refl _
  | cons c rest ih => exact le_trans (maxStep_count_le s c) (ih (maxStep s c))

/-- If the count of a token does not grow, no comparator touches its line. -/
theorem not_touches_of_minCount (net : Network n) (s : Fin n × ℕ)
    (h : (net.foldl minStep s).2 ≤ s.2) : ∀ c ∈ net, ¬ Touches c s.1 := by
  induction net with
  | nil => intro c hc; simp at hc
  | cons d rest ih =>
    have hd : ¬ Touches d s.1 := by
      intro ht
      have h1 : (minStep s d).2 = s.2 + 1 := by
        unfold Touches at ht
        simp [minStep, ht]
      have h2 := foldl_minStep_count_le rest (minStep s d)
      rw [List.foldl_cons] at h
      omega
    rw [List.foldl_cons, minStep_of_not_touches hd] at h
    intro c hc
    rcases List.mem_cons.mp hc with rfl | hc
    · exact hd
    · exact ih h c hc

theorem not_touches_of_maxCount (net : Network n) (s : Fin n × ℕ)
    (h : (net.foldl maxStep s).2 ≤ s.2) : ∀ c ∈ net, ¬ Touches c s.1 := by
  induction net with
  | nil => intro c hc; simp at hc
  | cons d rest ih =>
    have hd : ¬ Touches d s.1 := by
      intro ht
      have h1 : (maxStep s d).2 = s.2 + 1 := by
        unfold Touches at ht
        simp [maxStep, ht]
      have h2 := foldl_maxStep_count_le rest (maxStep s d)
      rw [List.foldl_cons] at h
      omega
    rw [List.foldl_cons, maxStep_of_not_touches hd] at h
    intro c hc
    rcases List.mem_cons.mp hc with rfl | hc
    · exact hd
    · exact ih h c hc

/-! ### Pairwise disjoint comparators -/

/-- Two comparators share no line. -/
def Disjoint' (c d : Comparator n) : Prop := ¬ Touches d c.1 ∧ ¬ Touches d c.2

instance (c d : Comparator n) : Decidable (Disjoint' c d) := by
  unfold Disjoint'; infer_instance

theorem Disjoint'.symm {c d : Comparator n} (h : Disjoint' c d) : Disjoint' d c := by
  unfold Disjoint' Touches at *
  push Not at *
  obtain ⟨⟨h1, h2⟩, h3, h4⟩ := h
  exact ⟨⟨fun e => h1 e.symm, fun e => h3 e.symm⟩, fun e => h2 e.symm, fun e => h4 e.symm⟩

/-- A list of pairwise disjoint comparators. -/
def Matching (net : Network n) : Prop := net.Pairwise Disjoint'

/-- Every network is a matching, or splits as a matching, then a comparator that shares a line
with one of them, then the rest. -/
theorem matching_or_split (net : Network n) :
    Matching net ∨ ∃ pre c post, net = pre ++ c :: post ∧ Matching pre ∧
      ∃ h ∈ pre, ¬ Disjoint' h c := by
  induction net using List.reverseRecOn with
  | nil => left; exact List.Pairwise.nil
  | append_singleton init c ih =>
    rcases ih with hm | ⟨pre, d, post, rfl, hpre, hh⟩
    · by_cases hall : ∀ h ∈ init, Disjoint' h c
      · left
        unfold Matching
        rw [List.pairwise_append]
        refine ⟨hm, List.pairwise_singleton _ _, ?_⟩
        intro a ha b hb
        rw [List.mem_singleton] at hb
        subst hb
        exact hall a ha
      · right
        push Not at hall
        obtain ⟨h, hh, hnd⟩ := hall
        exact ⟨init, c, [], rfl, hm, h, hh, hnd⟩
    · right
      exact ⟨pre, d, post ++ [c], by simp, hpre, hh⟩

/-- In a matching, the comparators other than `h` do not touch the lines of `h`. -/
theorem matching_split {M : Network n} (hM : Matching M) {h : Comparator n} (hh : h ∈ M) :
    ∃ L1 L2, M = L1 ++ h :: L2 ∧ (∀ c ∈ L1, ¬ Touches c h.1 ∧ ¬ Touches c h.2) ∧
      (∀ c ∈ L2, ¬ Touches c h.1 ∧ ¬ Touches c h.2) := by
  obtain ⟨L1, L2, rfl⟩ := List.append_of_mem hh
  refine ⟨L1, L2, rfl, ?_, ?_⟩
  · intro c hc
    unfold Matching at hM
    rw [List.pairwise_append] at hM
    have := hM.2.2 c hc h List.mem_cons_self
    exact this.symm
  · intro c hc
    unfold Matching at hM
    rw [List.pairwise_append] at hM
    have := (List.pairwise_cons.mp hM.2.1).1 c hc
    exact this

/-- Values on the two lines of a comparator of a matching. -/
theorem eval_matching {M : Network n} (hM : Matching M) {h : Comparator n} (hh : h ∈ M)
    (hne : h.1 ≠ h.2) (x : Fin n → Bool) :
    eval M x h.1 = (x h.1 && x h.2) ∧ eval M x h.2 = (x h.1 || x h.2) := by
  obtain ⟨L1, L2, rfl, h1, h2⟩ := matching_split hM hh
  have e1 : eval L1 x h.1 = x h.1 := eval_of_not_touches L1 h.1 (fun c hc => (h1 c hc).1) x
  have e2 : eval L1 x h.2 = x h.2 := eval_of_not_touches L1 h.2 (fun c hc => (h1 c hc).2) x
  rw [eval_append, eval_cons]
  constructor
  · rw [eval_of_not_touches L2 h.1 (fun c hc => (h2 c hc).1)]
    simp [Comparator.apply, e1, e2]
  · rw [eval_of_not_touches L2 h.2 (fun c hc => (h2 c hc).2)]
    simp [Comparator.apply, e1, e2, hne.symm]

/-- Tokens on the two lines of a comparator of a matching. -/
theorem tokens_matching {M : Network n} (hM : Matching M) {h : Comparator n} (hh : h ∈ M) :
    M.foldl minStep (h.1, 0) = (h.1, 1) ∧ M.foldl minStep (h.2, 0) = (h.1, 1) ∧
    M.foldl maxStep (h.1, 0) = (h.2, 1) ∧ M.foldl maxStep (h.2, 0) = (h.2, 1) := by
  obtain ⟨L1, L2, rfl, h1, h2⟩ := matching_split hM hh
  refine ⟨?_, ?_, ?_, ?_⟩
  · rw [List.foldl_append, foldl_minStep_of_not_touches L1 _ (fun c hc => (h1 c hc).1),
      List.foldl_cons]
    have : minStep (h.1, 0) h = (h.1, 1) := by simp [minStep]
    rw [this]
    exact foldl_minStep_of_not_touches L2 _ (fun c hc => (h2 c hc).1)
  · rw [List.foldl_append, foldl_minStep_of_not_touches L1 _ (fun c hc => (h1 c hc).2),
      List.foldl_cons]
    have : minStep (h.2, 0) h = (h.1, 1) := by simp [minStep]
    rw [this]
    exact foldl_minStep_of_not_touches L2 _ (fun c hc => (h2 c hc).1)
  · rw [List.foldl_append, foldl_maxStep_of_not_touches L1 _ (fun c hc => (h1 c hc).1),
      List.foldl_cons]
    have : maxStep (h.1, 0) h = (h.2, 1) := by simp [maxStep]
    rw [this]
    exact foldl_maxStep_of_not_touches L2 _ (fun c hc => (h2 c hc).2)
  · rw [List.foldl_append, foldl_maxStep_of_not_touches L1 _ (fun c hc => (h1 c hc).2),
      List.foldl_cons]
    have : maxStep (h.2, 0) h = (h.2, 1) := by simp [maxStep]
    rw [this]
    exact foldl_maxStep_of_not_touches L2 _ (fun c hc => (h2 c hc).2)

/-- After a matching, the value of a line is decided by at most two inputs: it is one when they
are all one and zero when they are all zero. -/
theorem matching_support {M : Network n} (hM : Matching M) (hwf : ∀ c ∈ M, c.1 ≠ c.2)
    (q : Fin n) :
    ∃ D : Finset (Fin n), D.card ≤ 2 ∧ ∀ x : Fin n → Bool,
      ((∀ d ∈ D, x d = true) → eval M x q = true) ∧
      ((∀ d ∈ D, x d = false) → eval M x q = false) := by
  classical
  by_cases hq : ∃ h ∈ M, Touches h q
  · obtain ⟨h, hh, ht⟩ := hq
    refine ⟨{h.1, h.2}, Finset.card_le_two, ?_⟩
    intro x
    obtain ⟨e1, e2⟩ := eval_matching hM hh (hwf h hh) x
    constructor
    · intro hD
      have a1 : x h.1 = true := hD _ (by simp)
      have a2 : x h.2 = true := hD _ (by simp)
      rcases ht with rfl | rfl
      · rw [e1, a1, a2]; rfl
      · rw [e2, a1, a2]; rfl
    · intro hD
      have a1 : x h.1 = false := hD _ (by simp)
      have a2 : x h.2 = false := hD _ (by simp)
      rcases ht with rfl | rfl
      · rw [e1, a1, a2]; rfl
      · rw [e2, a1, a2]; rfl
  · push Not at hq
    refine ⟨{q}, by simp, ?_⟩
    intro x
    rw [eval_of_not_touches M q hq]
    constructor
    · intro hD; exact hD q (by simp)
    · intro hD; exact hD q (by simp)

/-- After a matching, a line is of "minimum type" (zero as soon as one particular input is zero)
or of "maximum type" (one as soon as one particular input is one). -/
theorem matching_type {M : Network n} (hM : Matching M) (hwf : ∀ c ∈ M, c.1 ≠ c.2)
    (q : Fin n) :
    (∃ a : Fin n, ∀ x : Fin n → Bool, x a = false → eval M x q = false) ∨
    (∃ a : Fin n, ∀ x : Fin n → Bool, x a = true → eval M x q = true) := by
  by_cases hq : ∃ h ∈ M, Touches h q
  · obtain ⟨h, hh, ht⟩ := hq
    rcases ht with rfl | rfl
    · left
      refine ⟨h.1, fun x hx => ?_⟩
      rw [(eval_matching hM hh (hwf h hh) x).1, hx]; rfl
    · right
      refine ⟨h.1, fun x hx => ?_⟩
      rw [(eval_matching hM hh (hwf h hh) x).2, hx]; rfl
  · push Not at hq
    left
    refine ⟨q, fun x hx => ?_⟩
    rw [eval_of_not_touches M q hq, hx]

/-! ### Inputs with a prescribed number of ones -/

theorem weight_indicator (U : Finset (Fin n)) : weight (fun i => decide (i ∈ U)) = U.card := by
  unfold weight
  congr 1
  ext i
  simp

theorem weight_indicator_compl (U : Finset (Fin n)) :
    weight (fun i => decide (i ∉ U)) = n - U.card := by
  unfold weight
  have : (Finset.univ.filter (fun i => decide (i ∉ U) = true)) = Uᶜ := by
    ext i; simp
  rw [this, Finset.card_compl, Fintype.card_fin]

/-- An input with exactly `t` ones that is one on a given small set. -/
theorem exists_weight_ones (S : Finset (Fin n)) (t : ℕ) (h1 : S.card ≤ t) (h2 : t ≤ n) :
    ∃ x : Fin n → Bool, weight x = t ∧ ∀ d ∈ S, x d = true := by
  obtain ⟨U, hSU, hU⟩ := Finset.exists_superset_card_eq h1 (by simpa using h2)
  refine ⟨fun i => decide (i ∈ U), ?_, ?_⟩
  · rw [weight_indicator, hU]
  · intro d hd
    simpa using hSU hd

/-- An input with exactly `t` ones that is zero on a given small set. -/
theorem exists_weight_zeros (S : Finset (Fin n)) (t : ℕ) (h : S.card + t ≤ n) :
    ∃ x : Fin n → Bool, weight x = t ∧ ∀ d ∈ S, x d = false := by
  obtain ⟨U, hSU, hU⟩ := Finset.exists_superset_card_eq (s := S) (n := n - t) (by omega)
    (by simp)
  refine ⟨fun i => decide (i ∉ U), ?_, ?_⟩
  · rw [weight_indicator_compl, hU]; omega
  · intro d hd
    simpa using hSU hd

/-! ### The lemma -/

/-- **Three-comparator lemma, general form.** The network maps the 0-1 inputs with `t₁` ones to
a single vector and those with `t₂` ones to a single vector, where `1 ≤ t₁ ≤ n - 4` and
`4 ≤ t₂ ≤ n - 1`. No relation between `t₁` and `t₂` is needed. The minimum token is treated
with the layer `t₂` and the maximum token with the layer `t₁`. -/
theorem three_comparator_general (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2)
    (t₁ t₂ : ℕ) (h1 : 1 ≤ t₁) (h1' : t₁ + 4 ≤ n) (h2 : 4 ≤ t₂) (h2' : t₂ < n)
    (r1 : Rigid net t₁) (r2 : Rigid net t₂) :
    ∃ x : Fin n, 3 ≤ minPath net x ∨ 3 ≤ maxPath net x := by
  classical
  by_contra hcon
  push Not at hcon
  rcases matching_or_split net with hM | ⟨pre, c, post, rfl, hpre, h, hh, hnd⟩
  · -- all comparators are pairwise disjoint: every line depends on at most two inputs
    have hn : 0 < n := by omega
    obtain ⟨D, hD, hx⟩ := matching_support hM hwf ⟨0, hn⟩
    rcases matching_type hM hwf ⟨0, hn⟩ with ⟨a, ha⟩ | ⟨a, ha⟩
    · obtain ⟨x1, w1, o1⟩ := exists_weight_ones D t₂ (by omega) (by omega)
      obtain ⟨x0, w0, o0⟩ := exists_weight_zeros {a} t₂ (by simp; omega)
      have e := congrFun (r2 x1 x0 w1 w0) ⟨0, hn⟩
      rw [(hx x1).1 o1, ha x0 (o0 a (by simp))] at e
      exact Bool.noConfusion e
    · obtain ⟨x0, w0, o0⟩ := exists_weight_zeros D t₁ (by omega)
      obtain ⟨x1, w1, o1⟩ := exists_weight_ones {a} t₁ (by simp; omega) (by omega)
      have e := congrFun (r1 x0 x1 w0 w1) ⟨0, hn⟩
      rw [(hx x0).2 o0, ha x1 (o1 a (by simp))] at e
      exact Bool.noConfusion e
  · have hwfpre : ∀ d ∈ pre, d.1 ≠ d.2 := fun d hd => hwf d (by simp [hd])
    obtain ⟨tk1, tk2, tk3, tk4⟩ := tokens_matching hpre hh
    obtain ⟨Di, hDi, hxi⟩ := matching_support hpre hwfpre c.1
    obtain ⟨Dj, hDj, hxj⟩ := matching_support hpre hwfpre c.2
    have hcard : (Di ∪ Dj).card ≤ 4 := le_trans (Finset.card_union_le _ _) (by omega)
    -- the final value of an output line of `c` that is not touched afterwards
    have final1 : (∀ d ∈ post, ¬ Touches d c.1) → ∀ x,
        eval (pre ++ c :: post) x c.1 = (eval pre x c.1 && eval pre x c.2) := by
      intro hnt x
      rw [eval_append, eval_cons, eval_of_not_touches post c.1 hnt]
      simp [Comparator.apply]
    have hc12 : c.1 ≠ c.2 := hwf c (by simp)
    have final2 : (∀ d ∈ post, ¬ Touches d c.2) → ∀ x,
        eval (pre ++ c :: post) x c.2 = (eval pre x c.1 || eval pre x c.2) := by
      intro hnt x
      rw [eval_append, eval_cons, eval_of_not_touches post c.2 hnt]
      simp [Comparator.apply, hc12.symm]
    have hev := fun x => eval_matching hpre hh (hwfpre h hh) x
    -- `c` touches the output of `h` for the smaller value, or the one for the larger value
    have htouch : Touches c h.1 ∨ Touches c h.2 := by
      by_contra hno
      push Not at hno
      exact hnd ⟨hno.1, hno.2⟩
    rcases htouch with ht | ht
    · -- Case 1: the shared line holds the smaller value of `h`; follow the minimum token
      have hmin := (hcon h.1).1
      unfold minPath at hmin
      rw [List.foldl_append, tk1, List.foldl_cons] at hmin
      have hstep : minStep (h.1, 1) c = (c.1, 2) := by
        unfold Touches at ht
        simp [minStep, ht]
      rw [hstep] at hmin
      have hnt := not_touches_of_minCount post (c.1, 2) (by omega)
      have hfin := final1 hnt
      obtain ⟨x1, w1, o1⟩ := exists_weight_ones (Di ∪ Dj) t₂ (by omega) (by omega)
      obtain ⟨x0, w0, o0⟩ := exists_weight_zeros {h.1} t₂ (by simp; omega)
      have e := congrFun (r2 x1 x0 w1 w0) c.1
      rw [hfin x1, hfin x0] at e
      have a1 : eval pre x1 c.1 = true :=
        (hxi x1).1 (fun d hd => o1 d (Finset.mem_union_left _ hd))
      have a2 : eval pre x1 c.2 = true :=
        (hxj x1).1 (fun d hd => o1 d (Finset.mem_union_right _ hd))
      have z : x0 h.1 = false := o0 h.1 (by simp)
      have b : eval pre x0 h.1 = false := by rw [(hev x0).1, z]; rfl
      rw [a1, a2] at e
      rcases ht with ht | ht
      · rw [← ht, b] at e
        simp at e
      · rw [← ht, b] at e
        simp at e
    · -- Case 2: the shared line holds the larger value of `h`; follow the maximum token
      have hmax := (hcon h.2).2
      unfold maxPath at hmax
      rw [List.foldl_append, tk4, List.foldl_cons] at hmax
      have hstep : maxStep (h.2, 1) c = (c.2, 2) := by
        unfold Touches at ht
        simp [maxStep, ht]
      rw [hstep] at hmax
      have hnt := not_touches_of_maxCount post (c.2, 2) (by omega)
      have hfin := final2 hnt
      obtain ⟨x0, w0, o0⟩ := exists_weight_zeros (Di ∪ Dj) t₁ (by omega)
      obtain ⟨x1, w1, o1⟩ := exists_weight_ones {h.2} t₁ (by simp; omega) (by omega)
      have e := congrFun (r1 x0 x1 w0 w1) c.2
      rw [hfin x0, hfin x1] at e
      have a1 : eval pre x0 c.1 = false :=
        (hxi x0).2 (fun d hd => o0 d (Finset.mem_union_left _ hd))
      have a2 : eval pre x0 c.2 = false :=
        (hxj x0).2 (fun d hd => o0 d (Finset.mem_union_right _ hd))
      have z : x1 h.2 = true := o1 h.2 (by simp)
      have b : eval pre x1 h.2 = true := by rw [(hev x1).2, z]; simp
      rw [a1, a2] at e
      rcases ht with ht | ht
      · rw [← ht, b] at e
        simp at e
      · rw [← ht, b] at e
        simp at e

/-- The form used in the paper's Theorem: `4 ≤ t₁ ≤ t₂ ≤ n - 4`. -/
theorem three_comparator_of_rigid (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2)
    (t₁ t₂ : ℕ) (h1 : 4 ≤ t₁) (h12 : t₁ ≤ t₂) (h2 : t₂ + 4 ≤ n)
    (r1 : Rigid net t₁) (r2 : Rigid net t₂) :
    ∃ x : Fin n, 3 ≤ minPath net x ∨ 3 ≤ maxPath net x :=
  three_comparator_general net hwf t₁ t₂ (by omega) (by omega) (by omega) (by omega) r1 r2

/-- General form for selectors: `(t₁, n)`-selector and `(t₂, n)`-selector with `1 ≤ t₁ ≤ n - 4`
and `4 ≤ t₂ ≤ n - 1`. -/
theorem three_comparator_selectors (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2)
    (t₁ t₂ : ℕ) (h1 : 1 ≤ t₁) (h1' : t₁ + 4 ≤ n) (h2 : 4 ≤ t₂) (h2' : t₂ < n)
    (s1 : IsSelector net t₁) (s2 : IsSelector net t₂) :
    ∃ x : Fin n, 3 ≤ minPath net x ∨ 3 ≤ maxPath net x :=
  three_comparator_general net hwf t₁ t₂ h1 h1' h2 h2' s1.rigid s2.rigid

/-- **Three-comparator lemma.** Let `4 ≤ t₁ ≤ t₂ ≤ n - 4`. In a network on `n` lines that is a
`(t₁, n)`-selector and a `(t₂, n)`-selector, some input meets at least three comparators when it
is the smallest of all inputs, or at least three comparators when it is the largest. -/
theorem three_comparator (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2)
    (t₁ t₂ : ℕ) (h1 : 4 ≤ t₁) (h12 : t₁ ≤ t₂) (h2 : t₂ + 4 ≤ n)
    (s1 : IsSelector net t₁) (s2 : IsSelector net t₂) :
    ∃ x : Fin n, 3 ≤ minPath net x ∨ 3 ≤ maxPath net x :=
  three_comparator_of_rigid net hwf t₁ t₂ h1 h12 h2 s1.rigid s2.rigid

/-! ### The tokens describe the path of the smallest and of the largest input

These two theorems justify the definitions `minPath` and `maxPath`: on the input that is zero on
line `x` and one elsewhere (so that `x` holds the smallest value), the zero is, after any network,
on the line where the minimum token of `x` is; `minStep` adds one to the count exactly when a
comparator touches that line. Dually for the input that is one on line `x` only. -/

theorem apply_single_zero (c : Comparator n) (hc : c.1 ≠ c.2) (s : Fin n × ℕ) :
    c.apply (fun i => decide (i ≠ s.1)) = fun i => decide (i ≠ (minStep s c).1) := by
  funext k
  unfold Comparator.apply minStep
  by_cases h1 : s.1 = c.1
  · by_cases hk1 : k = c.1
    · simp [h1, hk1]
    · by_cases hk2 : k = c.2
      · simp [h1, hk2, hc, hc.symm]
      · simp [h1, hk1, hk2]
  · by_cases h2 : s.1 = c.2
    · by_cases hk1 : k = c.1
      · simp [h2, hk1, hc, hc.symm]
      · by_cases hk2 : k = c.2
        · simp [h2, hk2, hc, hc.symm]
        · simp [h2, hk1, hk2, hc.symm]
    · have e1 : ¬ c.1 = s.1 := fun e => h1 e.symm
      have e2 : ¬ c.2 = s.1 := fun e => h2 e.symm
      by_cases hk1 : k = c.1
      · simp [h1, h2, hk1, e1, e2]
      · by_cases hk2 : k = c.2
        · simp [h1, h2, hk2, e1, e2, hc.symm]
        · simp [h1, h2, hk1, hk2]

theorem apply_single_one (c : Comparator n) (hc : c.1 ≠ c.2) (s : Fin n × ℕ) :
    c.apply (fun i => decide (i = s.1)) = fun i => decide (i = (maxStep s c).1) := by
  funext k
  unfold Comparator.apply maxStep
  by_cases h1 : s.1 = c.1
  · by_cases hk1 : k = c.1
    · simp [h1, hk1, hc, hc.symm]
    · by_cases hk2 : k = c.2
      · simp [h1, hk2, hc, hc.symm]
      · simp [h1, hk1, hk2]
  · by_cases h2 : s.1 = c.2
    · by_cases hk1 : k = c.1
      · simp [h2, hk1, hc, hc.symm]
      · by_cases hk2 : k = c.2
        · simp [h2, hk2, hc, hc.symm]
        · simp [h2, hk1, hk2, hc.symm]
    · have e1 : ¬ c.1 = s.1 := fun e => h1 e.symm
      have e2 : ¬ c.2 = s.1 := fun e => h2 e.symm
      by_cases hk1 : k = c.1
      · simp [h1, h2, hk1, e1, e2]
      · by_cases hk2 : k = c.2
        · simp [h1, h2, hk2, e1, e2, hc.symm]
        · simp [h1, h2, hk1, hk2]

/-- The single zero of an input is on the line of the minimum token. -/
theorem eval_single_zero (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2) (s : Fin n × ℕ) :
    eval net (fun i => decide (i ≠ s.1)) = fun i => decide (i ≠ (net.foldl minStep s).1) := by
  induction net generalizing s with
  | nil => rfl
  | cons c rest ih =>
    rw [eval_cons, apply_single_zero c (hwf c List.mem_cons_self) s, List.foldl_cons]
    exact ih (fun d hd => hwf d (List.mem_cons_of_mem _ hd)) (minStep s c)

/-- The single one of an input is on the line of the maximum token. -/
theorem eval_single_one (net : Network n) (hwf : ∀ c ∈ net, c.1 ≠ c.2) (s : Fin n × ℕ) :
    eval net (fun i => decide (i = s.1)) = fun i => decide (i = (net.foldl maxStep s).1) := by
  induction net generalizing s with
  | nil => rfl
  | cons c rest ih =>
    rw [eval_cons, apply_single_one c (hwf c List.mem_cons_self) s, List.foldl_cons]
    exact ih (fun d hd => hwf d (List.mem_cons_of_mem _ hd)) (maxStep s c)

end ThreeComparator
