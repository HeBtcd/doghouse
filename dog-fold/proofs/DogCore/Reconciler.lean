namespace DogCore

inductive SlotState where
  | loading
  | ready
  | releasing
  deriving DecidableEq, Repr, BEq

inductive SlotPayload (H I : Type) where
  | loading (handle : H)
  | ready (inst : I)
  | releasing (inst : I)
  deriving DecidableEq, Repr

def SlotPayload.state : SlotPayload H I → SlotState
  | .loading _ => .loading
  | .ready _ => .ready
  | .releasing _ => .releasing

structure DesiredAsset (K A : Type) where
  key : K
  asset : A
  deriving DecidableEq, Repr

structure ReconcileSlot (K A H I : Type) where
  key : K
  asset : A
  payload : SlotPayload H I
  deriving DecidableEq, Repr

def ReconcileSlot.state (s : ReconcileSlot K A H I) : SlotState :=
  s.payload.state

inductive SyncAction (H I : Type) where
  | none
  | complete (handle : H) (inst : I)
  | fail (handle : H)
  deriving DecidableEq, Repr

structure ReconcileOps (K A H I : Type) where
  startLoad : K → A → H × SyncAction H I
  tryAcquireFromPool : A → Option I

inductive ReconcileEffect (A H I : Type) where
  | cancelLoad (handle : H)
  | returnToPool (asset : A) (inst : I)
  deriving DecidableEq, Repr

structure ReconcilerState (K A H I : Type) where
  deferRelease : Bool
  slots : List (K × ReconcileSlot K A H I)
  loadingHandleToKey : List (H × K)
  cancelledHandles : List (H × A)
  pendingLoads : Nat
  readyCount : Nat
  releasingCount : Nat
  inStartLoad : Bool
  syncCompleted : Bool
  syncFailed : Bool
  syncHandle : Option H
  syncInstance : Option I
  deriving Repr

def assocLookup [BEq α] (xs : List (α × β)) (k : α) : Option β :=
  match xs with
  | [] => none
  | (x, v) :: rest => if x == k then some v else assocLookup rest k

def assocErase [BEq α] (xs : List (α × β)) (k : α) : List (α × β) :=
  match xs with
  | [] => []
  | (x, v) :: rest => if x == k then assocErase rest k else (x, v) :: assocErase rest k

def assocInsert [BEq α] (xs : List (α × β)) (k : α) (v : β) : List (α × β) :=
  (k, v) :: assocErase xs k

theorem assocLookup_erase [BEq α] [LawfulBEq α] (xs : List (α × β)) (k k' : α) :
    assocLookup (assocErase xs k) k' = if k == k' then none else assocLookup xs k' := by
  induction xs with
  | nil => simp [assocLookup, assocErase]
  | cons p rest ih =>
    rcases p with ⟨x, v⟩
    simp only [assocErase]
    by_cases hkx : x == k
    · have hxk : x = k := beq_iff_eq.mp hkx
      subst hxk
      simp only [hkx, ↓reduceIte, ih, assocLookup]
      by_cases hkk' : x == k'
      · simp [hkk']
      · simp [hkk']
    · simp only [hkx, Bool.false_eq_true, ↓reduceIte, assocLookup]
      by_cases hxk' : x == k'
      · have heq : x = k' := beq_iff_eq.mp hxk'
        subst heq
        have hne : k ≠ x := fun h => hkx (beq_iff_eq.mpr h.symm)
        have hkn : (k == x) = false := beq_false_of_ne hne
        simp [hkn]
      · simp only [hxk', Bool.false_eq_true, ↓reduceIte, ih]

theorem assocLookup_insert [BEq α] [LawfulBEq α] (xs : List (α × β)) (k k' : α) (v : β) :
    assocLookup (assocInsert xs k v) k' = if k == k' then some v else assocLookup xs k' := by
  unfold assocInsert assocLookup
  rw [assocLookup_erase]
  by_cases hkk' : k == k'
  · simp [hkk']
  · simp only [hkk', Bool.false_eq_true, ↓reduceIte]
    cases xs <;> simp [assocLookup]

theorem mem_assocErase_iff [BEq α] [LawfulBEq α] (xs : List (α × β)) (k : α) (p : α × β) :
    p ∈ assocErase xs k ↔ p ∈ xs ∧ p.1 ≠ k := by
  induction xs with
  | nil => simp [assocErase]
  | cons q rest ih =>
    rcases q with ⟨x, v⟩
    simp only [assocErase]
    by_cases hxk : x == k
    · have heq : x = k := beq_iff_eq.mp hxk
      subst heq
      simp only [hxk, ↓reduceIte, ih, List.mem_cons]
      constructor
      · intro ⟨hm, hne⟩
        exact ⟨Or.inr hm, hne⟩
      · rintro ⟨rfl | hm, hne⟩
        · exact False.elim (hne rfl)
        · exact ⟨hm, hne⟩
    · have hne_xk : x ≠ k := fun h => hxk (beq_iff_eq.mpr h)
      simp only [hxk, Bool.false_eq_true, ↓reduceIte, List.mem_cons, ih]
      constructor
      · rintro (rfl | ⟨hm, hne⟩)
        · exact ⟨Or.inl rfl, hne_xk⟩
        · exact ⟨Or.inr hm, hne⟩
      · rintro ⟨rfl | hm, hne⟩
        · exact Or.inl rfl
        · exact Or.inr ⟨hm, hne⟩

theorem mem_keys_assocErase_iff [BEq α] [LawfulBEq α] (xs : List (α × β)) (k a : α) :
    a ∈ (assocErase xs k).map Prod.fst ↔ a ∈ xs.map Prod.fst ∧ a ≠ k := by
  simp only [List.mem_map, Prod.exists]
  constructor
  · rintro ⟨x, v, hm, rfl⟩
    rw [mem_assocErase_iff] at hm
    exact ⟨⟨x, v, hm.1, rfl⟩, hm.2⟩
  · rintro ⟨⟨x, v, hm, rfl⟩, hne⟩
    exact ⟨x, v, (mem_assocErase_iff xs k (x, v)).mpr ⟨hm, hne⟩, rfl⟩

theorem nodup_keys_assocErase [BEq α] [LawfulBEq α] (xs : List (α × β)) (k : α)
    (hnd : (xs.map Prod.fst).Nodup) : ((assocErase xs k).map Prod.fst).Nodup := by
  induction xs with
  | nil => simp [assocErase]
  | cons q rest ih =>
    rcases q with ⟨x, v⟩
    simp only [List.map_cons, List.nodup_cons] at hnd
    simp only [assocErase]
    by_cases hxk : x == k
    · simp only [hxk, ↓reduceIte]
      exact ih hnd.2
    · simp only [hxk, Bool.false_eq_true, ↓reduceIte, List.map_cons, List.nodup_cons]
      refine ⟨?_, ih hnd.2⟩
      intro hm
      rw [mem_keys_assocErase_iff] at hm
      exact hnd.1 hm.1

theorem nodup_keys_assocInsert [BEq α] [LawfulBEq α] (xs : List (α × β)) (k : α) (v : β)
    (hnd : (xs.map Prod.fst).Nodup) : ((assocInsert xs k v).map Prod.fst).Nodup := by
  unfold assocInsert
  simp only [List.map_cons, List.nodup_cons]
  refine ⟨?_, nodup_keys_assocErase xs k hnd⟩
  intro hm
  rw [mem_keys_assocErase_iff] at hm
  exact hm.2 rfl

theorem mem_of_assocLookup [BEq α] [LawfulBEq α] {xs : List (α × β)} {k : α} {v : β}
    (h : assocLookup xs k = some v) : (k, v) ∈ xs := by
  induction xs with
  | nil => simp [assocLookup] at h
  | cons p rest ih =>
    rcases p with ⟨x, w⟩
    simp only [assocLookup] at h
    by_cases hxk : x == k
    · have heq : x = k := beq_iff_eq.mp hxk
      subst heq
      simp only [hxk, ↓reduceIte, Option.some.injEq] at h
      subst h
      simp
    · simp only [hxk, Bool.false_eq_true, ↓reduceIte] at h
      exact List.mem_cons_of_mem _ (ih h)

theorem assocLookup_of_mem [BEq α] [LawfulBEq α] {xs : List (α × β)}
    (hnd : (xs.map Prod.fst).Nodup) {k : α} {v : β} (hm : (k, v) ∈ xs) :
    assocLookup xs k = some v := by
  induction xs with
  | nil => simp at hm
  | cons p rest ih =>
    rcases p with ⟨x, w⟩
    simp only [List.map_cons, List.nodup_cons] at hnd
    simp only [List.mem_cons] at hm
    simp only [assocLookup]
    rcases hm with heq | hm
    · injection heq with hk hw
      subst hk hw
      simp
    · by_cases hxk : x == k
      · have heq : x = k := beq_iff_eq.mp hxk
        subst heq
        have hmem : x ∈ rest.map Prod.fst := List.mem_map.mpr ⟨(x, v), hm, rfl⟩
        exact False.elim (hnd.1 hmem)
      · simp only [hxk, Bool.false_eq_true, ↓reduceIte]
        exact ih hnd.2 hm

private theorem assocErase_of_not_mem [BEq α] [LawfulBEq α] (xs : List (α × β)) (k : α)
    (hnot : k ∉ xs.map Prod.fst) : assocErase xs k = xs := by
  induction xs with
  | nil => rfl
  | cons p rest ih =>
    rcases p with ⟨x, v⟩
    simp only [List.map_cons, List.mem_cons, not_or] at hnot
    have hne : (x == k) = false := beq_false_of_ne (Ne.symm hnot.1)
    simp only [assocErase, hne, Bool.false_eq_true, ↓reduceIte]
    rw [ih hnot.2]

theorem filter_len_assocErase [BEq α] [LawfulBEq α] (xs : List (α × β))
    (hnd : (xs.map Prod.fst).Nodup) (k : α) (P : β → Bool) :
    ((assocErase xs k).filter (fun p => P p.2)).length =
      (xs.filter (fun p => P p.2)).length -
        (match assocLookup xs k with | some v => if P v then 1 else 0 | none => 0) := by
  induction xs with
  | nil => simp [assocErase, assocLookup]
  | cons p rest ih =>
    rcases p with ⟨x, v⟩
    simp only [List.map_cons, List.nodup_cons] at hnd
    have ih' := ih hnd.2
    simp only [assocErase, assocLookup]
    by_cases hxk : x == k
    · have heq : x = k := beq_iff_eq.mp hxk
      subst heq
      rw [assocErase_of_not_mem rest x hnd.1]
      simp only [hxk, ↓reduceIte, List.filter_cons]
      cases hPv : P v <;> simp
    · simp only [hxk, Bool.false_eq_true, ↓reduceIte, List.filter_cons]
      cases hPv : P v
      · simp only [Bool.false_eq_true, ↓reduceIte, ih']
      · simp only [↓reduceIte, List.length_cons, ih']
        have hle : (match assocLookup rest k with | some w => if P w then 1 else 0 | none => 0) ≤
            (rest.filter (fun p => P p.2)).length := by
          cases hl : assocLookup rest k with
          | none => simp
          | some w =>
            dsimp only
            cases hPw : P w
            · simp
            · have hm := mem_of_assocLookup hl
              have hmem : (k, w) ∈ rest.filter (fun p => P p.2) := List.mem_filter.mpr ⟨hm, hPw⟩
              exact Nat.succ_le_of_lt (List.length_pos_of_mem hmem)
        omega

theorem filter_len_assocInsert [BEq α] [LawfulBEq α] (xs : List (α × β))
    (hnd : (xs.map Prod.fst).Nodup) (k : α) (v : β) (P : β → Bool) :
    ((assocInsert xs k v).filter (fun p => P p.2)).length =
      (xs.filter (fun p => P p.2)).length -
        (match assocLookup xs k with | some w => if P w then 1 else 0 | none => 0) +
        (if P v then 1 else 0) := by
  unfold assocInsert
  simp only [List.filter_cons]
  cases hPv : P v
  · simp [filter_len_assocErase xs hnd k P]
  · simp [filter_len_assocErase xs hnd k P]

namespace ReconcilerState

def empty (deferRelease : Bool := false) : ReconcilerState K A H I :=
  { deferRelease := deferRelease
    slots := []
    loadingHandleToKey := []
    cancelledHandles := []
    pendingLoads := 0
    readyCount := 0
    releasingCount := 0
    inStartLoad := false
    syncCompleted := false
    syncFailed := false
    syncHandle := none
    syncInstance := none }

def isCaptureReady (r : ReconcilerState K A H I) : Bool :=
  r.pendingLoads == 0

def tryGetSlot [BEq K] (r : ReconcilerState K A H I) (k : K) : Option (ReconcileSlot K A H I) :=
  assocLookup r.slots k

def CoreInv [BEq K] [BEq H] (r : ReconcilerState K A H I) : Prop :=
  (r.slots.map Prod.fst).Nodup ∧
  (r.loadingHandleToKey.map Prod.fst).Nodup ∧
  (r.cancelledHandles.map Prod.fst).Nodup ∧
  (∀ k slot, (k, slot) ∈ r.slots → slot.key = k) ∧
  (∀ h k, (h, k) ∈ r.loadingHandleToKey ↔
    ∃ slot, (k, slot) ∈ r.slots ∧ slot.payload = .loading h) ∧
  (∀ h, h ∈ r.cancelledHandles.map Prod.fst → h ∉ r.loadingHandleToKey.map Prod.fst) ∧
  r.pendingLoads = (r.slots.filter (fun p => decide (p.2.state = .loading))).length ∧
  r.readyCount = (r.slots.filter (fun p => decide (p.2.state = .ready))).length ∧
  r.releasingCount = (r.slots.filter (fun p => decide (p.2.state = .releasing))).length

def IdleInv (r : ReconcilerState K A H I) : Prop :=
  r.inStartLoad = false ∧ r.syncCompleted = false ∧ r.syncFailed = false

def WellFormed [BEq K] [BEq H] (r : ReconcilerState K A H I) : Prop :=
  r.CoreInv ∧ r.IdleInv

theorem empty_wellFormed [BEq K] [BEq H] (deferRelease : Bool) :
    (empty deferRelease : ReconcilerState K A H I).WellFormed := by
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩, rfl, rfl, rfl⟩ <;> simp [empty]

theorem isCaptureReady_iff_no_loading [BEq K] [BEq H] {r : ReconcilerState K A H I}
    (hwf : r.WellFormed) :
    r.isCaptureReady = true ↔ ∀ p ∈ r.slots, p.2.state ≠ .loading := by
  rcases hwf with ⟨⟨_, _, _, _, _, _, hpend, _, _⟩, _⟩
  unfold isCaptureReady
  rw [beq_iff_eq, hpend, List.length_eq_zero_iff, List.filter_eq_nil_iff]
  simp

def completeLoad [BEq K] [BEq H] (r : ReconcilerState K A H I) (h : H) (inst : I) :
    ReconcilerState K A H I × Bool × Option (A × I) :=
  match assocLookup r.loadingHandleToKey h with
  | some key =>
    let nextH2K := assocErase r.loadingHandleToKey h
    match assocLookup r.slots key with
    | some existing =>
      let updated := { key := key, asset := existing.asset, payload := .ready inst }
      let nextSlots := assocInsert r.slots key updated
      ({ r with
          slots := nextSlots
          loadingHandleToKey := nextH2K
          pendingLoads := r.pendingLoads - 1
          readyCount := r.readyCount + 1 }, true, none)
    | none =>
      ({ r with loadingHandleToKey := nextH2K }, true, none)
  | none =>
    if r.inStartLoad && !r.syncCompleted && !r.syncFailed then
      ({ r with
          syncCompleted := true
          syncHandle := some h
          syncInstance := some inst }, true, none)
    else
      match assocLookup r.cancelledHandles h with
      | some asset =>
        ({ r with cancelledHandles := assocErase r.cancelledHandles h }, false, some (asset, inst))
      | none =>
        (r, false, none)

theorem completeLoad_coreInv [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hc : r.CoreInv) (h : H) (inst : I) :
    (r.completeLoad h inst).1.CoreInv := by
  rcases hc with ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
  unfold completeLoad
  cases hl : assocLookup r.loadingHandleToKey h with
  | some key =>
    dsimp only
    have hmL : (h, key) ∈ r.loadingHandleToKey := mem_of_assocLookup hl
    obtain ⟨existing, hmS, hpay⟩ := (hbij h key).mp hmL
    have hsLookup : assocLookup r.slots key = some existing := assocLookup_of_mem hndS hmS
    simp only [hsLookup]
    have hstate_loading : existing.state = .loading := by
      simp [ReconcileSlot.state, hpay, SlotPayload.state]
    refine ⟨nodup_keys_assocInsert _ _ _ hndS, nodup_keys_assocErase _ _ hndL, hndC, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · intro k' slot' hm'
      simp only [assocInsert, List.mem_cons] at hm'
      rcases hm' with heq | hm'
      · injection heq with hk' hsl'
        subst hsl'
        exact hk'.symm
      · rw [mem_assocErase_iff] at hm'
        exact hkey k' slot' hm'.1
    · intro h' k'
      rw [mem_assocErase_iff]
      constructor
      · intro ⟨hm', hne⟩
        obtain ⟨sl, hmSl, hpaySl⟩ := (hbij h' k').mp hm'
        have hk_ne : k' ≠ key := by
          intro heq
          subst heq
          have h1 := assocLookup_of_mem hndS hmSl
          rw [hsLookup] at h1
          have := Option.some.inj h1
          subst this
          rw [hpay] at hpaySl
          injection hpaySl with hh
          exact hne hh.symm
        refine ⟨sl, List.mem_cons_of_mem _ ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
      · rintro ⟨sl, hmSl, hpaySl⟩
        simp only [assocInsert, List.mem_cons] at hmSl
        rcases hmSl with heq | hmSl
        · injection heq with hk' hsl'
          subst hsl'
          simp at hpaySl
        · rw [mem_assocErase_iff] at hmSl
          have hm' := (hbij h' k').mpr ⟨sl, hmSl.1, hpaySl⟩
          refine ⟨hm', ?_⟩
          intro hh
          subst hh
          have h1 := assocLookup_of_mem hndL hm'
          rw [hl] at h1
          exact hmSl.2 (Option.some.inj h1).symm
    · intro h' hmC hmL'
      rw [mem_keys_assocErase_iff] at hmL'
      exact hdisj h' hmC hmL'.1
    · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .loading)), hsLookup]
      simp [ReconcileSlot.state, SlotPayload.state, hpay, hpend]
    · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .ready)), hsLookup]
      simp [ReconcileSlot.state, SlotPayload.state, hpay, hready]
    · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .releasing)), hsLookup]
      simp [ReconcileSlot.state, SlotPayload.state, hpay, hrel]
  | none =>
    dsimp only
    split
    · exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
    · cases hcLookup : assocLookup r.cancelledHandles h with
      | none =>
        dsimp only
        exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
      | some asset =>
        dsimp only
        refine ⟨hndS, hndL, nodup_keys_assocErase _ _ hndC, hkey, hbij, ?_, hpend, hready, hrel⟩
        intro h' hmC
        rw [mem_keys_assocErase_iff] at hmC
        exact hdisj h' hmC.1

theorem completeLoad_idleInv [BEq K] [BEq H] {r : ReconcilerState K A H I}
    (hidle : r.IdleInv) (h : H) (inst : I) :
    (r.completeLoad h inst).1.IdleInv := by
  rcases hidle with ⟨hin, hsc, hsf⟩
  unfold completeLoad
  cases assocLookup r.loadingHandleToKey h with
  | some key =>
    dsimp only
    cases hsLookup : assocLookup r.slots key with
    | none => exact ⟨hin, hsc, hsf⟩
    | some _ => exact ⟨hin, hsc, hsf⟩
  | none =>
    dsimp only
    simp only [hin, Bool.false_and, Bool.false_eq_true, ↓reduceIte]
    cases assocLookup r.cancelledHandles h with
    | none => exact ⟨hin, hsc, hsf⟩
    | some _ => dsimp only; exact ⟨rfl, hsc, hsf⟩

theorem completeLoad_wellFormed [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed) (h : H) (inst : I) :
    (r.completeLoad h inst).1.WellFormed :=
  ⟨completeLoad_coreInv hwf.1 h inst, completeLoad_idleInv hwf.2 h inst⟩

theorem late_complete_cancelled_safe [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed) {h : H} {asset : A} (inst : I)
    (hcanc : assocLookup r.cancelledHandles h = some asset) :
    let res := r.completeLoad h inst
    res.2.1 = false ∧
    res.2.2 = some (asset, inst) ∧
    res.1.slots = r.slots ∧
    res.1.pendingLoads = r.pendingLoads ∧
    res.1.readyCount = r.readyCount ∧
    res.1.releasingCount = r.releasingCount ∧
    assocLookup res.1.cancelledHandles h = none := by
  rcases hwf with ⟨⟨_, _, _, _, _, hdisj, _, _, _⟩, ⟨hin, _, _⟩⟩
  have hmC : h ∈ r.cancelledHandles.map Prod.fst :=
    List.mem_map.mpr ⟨(h, asset), mem_of_assocLookup hcanc, rfl⟩
  have hnotL : h ∉ r.loadingHandleToKey.map Prod.fst := hdisj h hmC
  have hlNone : assocLookup r.loadingHandleToKey h = none := by
    cases hl : assocLookup r.loadingHandleToKey h with
    | none => rfl
    | some k =>
      exact False.elim (hnotL (List.mem_map.mpr ⟨(h, k), mem_of_assocLookup hl, rfl⟩))
  unfold completeLoad
  simp [hlNone, hin, hcanc, assocLookup_erase]

def failLoad [BEq K] [BEq H] (r : ReconcilerState K A H I) (h : H) :
    ReconcilerState K A H I × Bool :=
  match assocLookup r.loadingHandleToKey h with
  | some key =>
    ({ r with
        slots := assocErase r.slots key
        loadingHandleToKey := assocErase r.loadingHandleToKey h
        pendingLoads := r.pendingLoads - 1 }, true)
  | none =>
    if r.inStartLoad && !r.syncCompleted && !r.syncFailed then
      ({ r with
          syncFailed := true
          syncHandle := some h }, true)
    else
      match assocLookup r.cancelledHandles h with
      | some _ =>
        ({ r with cancelledHandles := assocErase r.cancelledHandles h }, true)
      | none =>
        (r, false)

theorem failLoad_coreInv [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hc : r.CoreInv) (h : H) :
    (r.failLoad h).1.CoreInv := by
  rcases hc with ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
  unfold failLoad
  cases hl : assocLookup r.loadingHandleToKey h with
  | some key =>
    dsimp only
    have hmL : (h, key) ∈ r.loadingHandleToKey := mem_of_assocLookup hl
    obtain ⟨existing, hmS, hpay⟩ := (hbij h key).mp hmL
    have hsLookup : assocLookup r.slots key = some existing := assocLookup_of_mem hndS hmS
    have hstate_loading : existing.state = .loading := by
      simp [ReconcileSlot.state, hpay, SlotPayload.state]
    refine ⟨nodup_keys_assocErase _ _ hndS, nodup_keys_assocErase _ _ hndL, hndC, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · intro k' slot' hm'
      rw [mem_assocErase_iff] at hm'
      exact hkey k' slot' hm'.1
    · intro h' k'
      rw [mem_assocErase_iff]
      constructor
      · intro ⟨hm', hne⟩
        obtain ⟨sl, hmSl, hpaySl⟩ := (hbij h' k').mp hm'
        have hk_ne : k' ≠ key := by
          intro heq
          subst heq
          have h1 := assocLookup_of_mem hndS hmSl
          rw [hsLookup] at h1
          have := Option.some.inj h1
          subst this
          rw [hpay] at hpaySl
          injection hpaySl with hh
          exact hne hh.symm
        exact ⟨sl, (mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩, hpaySl⟩
      · rintro ⟨sl, hmSl, hpaySl⟩
        rw [mem_assocErase_iff] at hmSl
        have hm' := (hbij h' k').mpr ⟨sl, hmSl.1, hpaySl⟩
        refine ⟨hm', ?_⟩
        intro hh
        subst hh
        have h1 := assocLookup_of_mem hndL hm'
        rw [hl] at h1
        exact hmSl.2 (Option.some.inj h1).symm
    · intro h' hmC hmL'
      rw [mem_keys_assocErase_iff] at hmL'
      exact hdisj h' hmC hmL'.1
    · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .loading)), hsLookup]
      simp [hstate_loading, hpend]
    · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .ready)), hsLookup]
      simp [hstate_loading, hready]
    · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .releasing)), hsLookup]
      simp [hstate_loading, hrel]
  | none =>
    dsimp only
    split
    · exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
    · cases assocLookup r.cancelledHandles h with
      | none =>
        dsimp only
        exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
      | some _ =>
        dsimp only
        refine ⟨hndS, hndL, nodup_keys_assocErase _ _ hndC, hkey, hbij, ?_, hpend, hready, hrel⟩
        intro h' hmC
        rw [mem_keys_assocErase_iff] at hmC
        exact hdisj h' hmC.1

theorem failLoad_idleInv [BEq K] [BEq H] {r : ReconcilerState K A H I}
    (hidle : r.IdleInv) (h : H) :
    (r.failLoad h).1.IdleInv := by
  rcases hidle with ⟨hin, hsc, hsf⟩
  unfold failLoad
  cases assocLookup r.loadingHandleToKey h with
  | some _ =>
    dsimp only
    exact ⟨hin, hsc, hsf⟩
  | none =>
    dsimp only
    simp only [hin, Bool.false_and, Bool.false_eq_true, ↓reduceIte]
    cases assocLookup r.cancelledHandles h with
    | none => exact ⟨hin, hsc, hsf⟩
    | some _ => dsimp only; exact ⟨rfl, hsc, hsf⟩

theorem failLoad_wellFormed [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed) (h : H) :
    (r.failLoad h).1.WellFormed :=
  ⟨failLoad_coreInv hwf.1 h, failLoad_idleInv hwf.2 h⟩

def completeRelease [BEq K] (r : ReconcilerState K A H I) (key : K) :
    ReconcilerState K A H I × Bool × Option (A × I) :=
  match assocLookup r.slots key with
  | some slot =>
    match slot.payload with
    | .releasing inst =>
      ({ r with
          slots := assocErase r.slots key
          releasingCount := r.releasingCount - 1 }, true, some (slot.asset, inst))
    | _ => (r, false, none)
  | none => (r, false, none)

theorem completeRelease_coreInv [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hc : r.CoreInv) (key : K) :
    (r.completeRelease key).1.CoreInv := by
  rcases hc with ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
  unfold completeRelease
  cases hs : assocLookup r.slots key with
  | none =>
    dsimp only
    exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
  | some slot =>
    dsimp only
    cases hpay : slot.payload with
    | loading _ =>
      dsimp only
      exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
    | ready _ =>
      dsimp only
      exact ⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩
    | releasing inst =>
      dsimp only
      have hstate_rel : slot.state = .releasing := by
        simp [ReconcileSlot.state, hpay, SlotPayload.state]
      refine ⟨nodup_keys_assocErase _ _ hndS, hndL, hndC, ?_, ?_, hdisj, ?_, ?_, ?_⟩
      · intro k' slot' hm'
        rw [mem_assocErase_iff] at hm'
        exact hkey k' slot' hm'.1
      · intro h' k'
        rw [hbij h' k']
        constructor
        · rintro ⟨sl, hmSl, hpaySl⟩
          have hk_ne : k' ≠ key := by
            intro heq
            subst heq
            have h1 := assocLookup_of_mem hndS hmSl
            rw [hs] at h1
            have := Option.some.inj h1
            subst this
            rw [hpay] at hpaySl
            cases hpaySl
          exact ⟨sl, (mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩, hpaySl⟩
        · rintro ⟨sl, hmSl, hpaySl⟩
          rw [mem_assocErase_iff] at hmSl
          exact ⟨sl, hmSl.1, hpaySl⟩
      · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .loading)), hs]
        simp [hstate_rel, hpend]
      · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .ready)), hs]
        simp [hstate_rel, hready]
      · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .releasing)), hs]
        simp [hstate_rel, hrel]

theorem completeRelease_idleInv [BEq K] {r : ReconcilerState K A H I}
    (hidle : r.IdleInv) (key : K) :
    (r.completeRelease key).1.IdleInv := by
  unfold completeRelease
  cases assocLookup r.slots key with
  | none =>
    dsimp only
    exact hidle
  | some slot =>
    dsimp only
    cases slot.payload <;> (dsimp only; exact hidle)

theorem completeRelease_wellFormed [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed) (key : K) :
    (r.completeRelease key).1.WellFormed :=
  ⟨completeRelease_coreInv hwf.1 key, completeRelease_idleInv hwf.2 key⟩

def flushReleases [BEq K] (r : ReconcilerState K A H I) :
    ReconcilerState K A H I × Nat × List (A × I) :=
  let keys := (r.slots.filter (fun p => decide (p.2.state = .releasing))).map Prod.fst
  keys.foldl (fun (acc, cnt, ret) k =>
    let (acc', ok, item) := acc.completeRelease k
    if ok then
      match item with
      | some x => (acc', cnt + 1, ret ++ [x])
      | none => (acc', cnt + 1, ret)
    else
      (acc', cnt, ret)) (r, 0, [])

theorem flushReleases_wellFormed [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed) :
    (r.flushReleases).1.WellFormed := by
  unfold flushReleases
  dsimp only
  let keys := (r.slots.filter (fun p => decide (p.2.state = .releasing))).map Prod.fst
  have hfold : ∀ (ks : List K) (acc : ReconcilerState K A H I) (cnt : Nat) (ret : List (A × I)),
      acc.WellFormed →
      (ks.foldl (fun (s, c, l) k =>
        let (s', ok, item) := s.completeRelease k
        if ok then
          match item with
          | some x => (s', c + 1, l ++ [x])
          | none => (s', c + 1, l)
        else (s', c, l)) (acc, cnt, ret)).1.WellFormed := by
    intro ks
    induction ks with
    | nil => intro acc cnt ret ha; exact ha
    | cons k rest ih =>
      intro acc cnt ret ha
      simp only [List.foldl_cons]
      have ha' : (acc.completeRelease k).1.WellFormed := completeRelease_wellFormed ha k
      by_cases hok : (acc.completeRelease k).2.1 = true
      · simp only [hok, ↓reduceIte]
        cases (acc.completeRelease k).2.2 <;> exact ih _ _ _ ha'
      · simp only [hok, Bool.false_eq_true, ↓reduceIte]
        exact ih _ _ _ ha'
  exact hfold keys r 0 [] hwf

private def buildDesiredMap [BEq K] (desired : List (DesiredAsset K A)) : List (K × A) :=
  desired.foldl (fun m d => assocInsert m d.key d.asset) []

private def reconcileExistingStep [BEq K] [BEq A] [BEq H]
    (desiredMap : List (K × A)) (r : ReconcilerState K A H I) (key : K) :
    ReconcilerState K A H I × List (ReconcileEffect A H I) :=
  match assocLookup r.slots key with
  | none => (r, [])
  | some slot =>
    let desiredOpt := assocLookup desiredMap key
    let sameAsset := match desiredOpt with
      | some da => slot.asset == da
      | none => false
    if sameAsset then
      match slot.payload with
      | .releasing inst =>
        let updated := { key := key, asset := slot.asset, payload := .ready inst }
        ({ r with
            slots := assocInsert r.slots key updated
            releasingCount := r.releasingCount - 1
            readyCount := r.readyCount + 1 }, [])
      | _ => (r, [])
    else
      match slot.payload with
      | .loading h =>
        ({ r with
            loadingHandleToKey := assocErase r.loadingHandleToKey h
            cancelledHandles := assocInsert r.cancelledHandles h slot.asset
            slots := assocErase r.slots key
            pendingLoads := r.pendingLoads - 1 }, [.cancelLoad h])
      | .ready inst =>
        let updated := { key := key, asset := slot.asset, payload := .releasing inst }
        let r1 := { r with
            slots := assocInsert r.slots key updated
            readyCount := r.readyCount - 1
            releasingCount := r.releasingCount + 1 }
        if !r.deferRelease || desiredOpt.isSome then
          let (r2, _, ret) := r1.completeRelease key
          match ret with
          | some (a, i) => (r2, [.returnToPool a i])
          | none => (r2, [])
        else
          (r1, [])
      | .releasing _ =>
        if !r.deferRelease || desiredOpt.isSome then
          let (r2, _, ret) := r1_complete r key
          match ret with
          | some (a, i) => (r2, [.returnToPool a i])
          | none => (r2, [])
        else
          (r, [])
where
  r1_complete (s : ReconcilerState K A H I) (k : K) := s.completeRelease k

private theorem reconcileExistingStep_wellFormed [BEq K] [LawfulBEq K] [BEq A] [BEq H] [LawfulBEq H]
    (desiredMap : List (K × A)) {r : ReconcilerState K A H I} (hwf : r.WellFormed) (key : K) :
    (reconcileExistingStep desiredMap r key).1.WellFormed := by
  rcases hwf with ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
  unfold reconcileExistingStep
  cases hs : assocLookup r.slots key with
  | none =>
    dsimp only
    exact ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
  | some slot =>
    dsimp only
    have hmS : (key, slot) ∈ r.slots := mem_of_assocLookup hs
    by_cases hsame : (match assocLookup desiredMap key with | some da => slot.asset == da | none => false) = true
    · simp only [hsame, ↓reduceIte]
      cases hpay : slot.payload with
      | loading _ =>
        dsimp only
        exact ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
      | ready _ =>
        dsimp only
        exact ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
      | releasing inst =>
        dsimp only
        have hstate_rel : slot.state = .releasing := by
          simp [ReconcileSlot.state, hpay, SlotPayload.state]
        refine ⟨⟨nodup_keys_assocInsert _ _ _ hndS, hndL, hndC, ?_, ?_, hdisj, ?_, ?_, ?_⟩, hidle⟩
        · intro k' sl' hm'
          simp only [assocInsert, List.mem_cons] at hm'
          rcases hm' with heq | hm'
          · injection heq with hk' hsl'
            subst hsl'
            exact hk'.symm
          · rw [mem_assocErase_iff] at hm'
            exact hkey k' sl' hm'.1
        · intro h' k'
          rw [hbij h' k']
          constructor
          · rintro ⟨sl, hmSl, hpaySl⟩
            have hk_ne : k' ≠ key := by
              intro heq
              subst heq
              have h1 := assocLookup_of_mem hndS hmSl
              rw [hs] at h1
              have := Option.some.inj h1
              subst this
              rw [hpay] at hpaySl
              cases hpaySl
            exact ⟨sl, List.mem_cons_of_mem _ ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
          · rintro ⟨sl, hmSl, hpaySl⟩
            simp only [assocInsert, List.mem_cons] at hmSl
            rcases hmSl with heq | hmSl
            · injection heq with hk' hsl'
              subst hsl'
              simp at hpaySl
            · rw [mem_assocErase_iff] at hmSl
              exact ⟨sl, hmSl.1, hpaySl⟩
        · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .loading)), hs]
          simp [ReconcileSlot.state, SlotPayload.state, hpay, hpend]
        · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .ready)), hs]
          simp [ReconcileSlot.state, SlotPayload.state, hpay, hready]
        · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .releasing)), hs]
          simp [ReconcileSlot.state, SlotPayload.state, hpay, hrel]
    · simp only [hsame, Bool.false_eq_true, ↓reduceIte]
      cases hpay : slot.payload with
      | loading h =>
        dsimp only
        have hstate_loading : slot.state = .loading := by
          simp [ReconcileSlot.state, hpay, SlotPayload.state]
        have hmL : (h, key) ∈ r.loadingHandleToKey := (hbij h key).mpr ⟨slot, hmS, hpay⟩
        have hlLookup : assocLookup r.loadingHandleToKey h = some key := assocLookup_of_mem hndL hmL
        refine ⟨⟨nodup_keys_assocErase _ _ hndS, nodup_keys_assocErase _ _ hndL,
            nodup_keys_assocInsert _ _ _ hndC, ?_, ?_, ?_, ?_, ?_, ?_⟩, hidle⟩
        · intro k' sl' hm'
          rw [mem_assocErase_iff] at hm'
          exact hkey k' sl' hm'.1
        · intro h' k'
          rw [mem_assocErase_iff]
          constructor
          · intro ⟨hm', hne⟩
            obtain ⟨sl, hmSl, hpaySl⟩ := (hbij h' k').mp hm'
            have hk_ne : k' ≠ key := by
              intro heq
              subst heq
              have h1 := assocLookup_of_mem hndS hmSl
              rw [hs] at h1
              have := Option.some.inj h1
              subst this
              rw [hpay] at hpaySl
              injection hpaySl with hh
              exact hne hh.symm
            exact ⟨sl, (mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩, hpaySl⟩
          · rintro ⟨sl, hmSl, hpaySl⟩
            rw [mem_assocErase_iff] at hmSl
            have hm' := (hbij h' k').mpr ⟨sl, hmSl.1, hpaySl⟩
            refine ⟨hm', ?_⟩
            intro hh
            subst hh
            have h1 := assocLookup_of_mem hndL hm'
            rw [hlLookup] at h1
            exact hmSl.2 (Option.some.inj h1).symm
        · intro h' hmC hmL'
          rw [mem_keys_assocErase_iff] at hmL'
          simp only [assocInsert, List.map_cons, List.mem_cons] at hmC
          rcases hmC with rfl | hmC
          · exact hmL'.2 rfl
          · rw [mem_keys_assocErase_iff] at hmC
            exact hdisj h' hmC.1 hmL'.1
        · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .loading)), hs]
          simp [hstate_loading, hpend]
        · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .ready)), hs]
          simp [hstate_loading, hready]
        · rw [filter_len_assocErase r.slots hndS key (fun sl => decide (sl.state = .releasing)), hs]
          simp [hstate_loading, hrel]
      | ready inst =>
        dsimp only
        have hstate_ready : slot.state = .ready := by
          simp [ReconcileSlot.state, hpay, SlotPayload.state]
        let r1 : ReconcilerState K A H I :=
          { r with
            slots := assocInsert r.slots key { key := key, asset := slot.asset, payload := .releasing inst }
            readyCount := r.readyCount - 1
            releasingCount := r.releasingCount + 1 }
        have hr1_wf : r1.WellFormed := by
          dsimp only [r1]
          refine ⟨⟨nodup_keys_assocInsert _ _ _ hndS, hndL, hndC, ?_, ?_, hdisj, ?_, ?_, ?_⟩, hidle⟩
          · intro k' sl' hm'
            simp only [assocInsert, List.mem_cons] at hm'
            rcases hm' with heq | hm'
            · injection heq with hk' hsl'
              subst hsl'
              exact hk'.symm
            · rw [mem_assocErase_iff] at hm'
              exact hkey k' sl' hm'.1
          · intro h' k'
            rw [hbij h' k']
            constructor
            · rintro ⟨sl, hmSl, hpaySl⟩
              have hk_ne : k' ≠ key := by
                intro heq
                subst heq
                have h1 := assocLookup_of_mem hndS hmSl
                rw [hs] at h1
                have := Option.some.inj h1
                subst this
                rw [hpay] at hpaySl
                cases hpaySl
              exact ⟨sl, List.mem_cons_of_mem _ ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
            · rintro ⟨sl, hmSl, hpaySl⟩
              simp only [assocInsert, List.mem_cons] at hmSl
              rcases hmSl with heq | hmSl
              · injection heq with hk' hsl'
                subst hsl'
                simp at hpaySl
              · rw [mem_assocErase_iff] at hmSl
                exact ⟨sl, hmSl.1, hpaySl⟩
          · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .loading)), hs]
            simp [ReconcileSlot.state, SlotPayload.state, hpay, hpend]
          · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .ready)), hs]
            simp [ReconcileSlot.state, SlotPayload.state, hpay, hready]
          · rw [filter_len_assocInsert r.slots hndS key _ (fun sl => decide (sl.state = .releasing)), hs]
            simp [ReconcileSlot.state, SlotPayload.state, hpay, hrel]
        by_cases hrelImm : (!r.deferRelease || (assocLookup desiredMap key).isSome) = true
        · simp only [hrelImm, ↓reduceIte]
          have hr2_wf := completeRelease_wellFormed hr1_wf key
          cases (r1.completeRelease key).2.2 <;> exact hr2_wf
        · simp only [hrelImm, Bool.false_eq_true, ↓reduceIte]
          exact hr1_wf
      | releasing inst =>
        dsimp only
        have hwf0 : r.WellFormed := ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
        by_cases hrelImm : (!r.deferRelease || (assocLookup desiredMap key).isSome) = true
        · simp only [hrelImm, ↓reduceIte, reconcileExistingStep.r1_complete]
          have hr2_wf := completeRelease_wellFormed hwf0 key
          cases (r.completeRelease key).2.2 <;> exact hr2_wf
        · simp only [hrelImm, Bool.false_eq_true, ↓reduceIte]
          exact hwf0

def FreshOps [BEq H] (r : ReconcilerState K A H I) (ops : ReconcileOps K A H I) : Prop :=
  ∀ k a,
    let (h, _) := ops.startLoad k a
    h ∉ r.loadingHandleToKey.map Prod.fst ∧ h ∉ r.cancelledHandles.map Prod.fst

private def reconcileDesiredStep [BEq K] [BEq H] (ops : ReconcileOps K A H I)
    (r : ReconcilerState K A H I) (k : K) (a : A) : ReconcilerState K A H I :=
  match assocLookup r.slots k with
  | some _ => r
  | none =>
    match ops.tryAcquireFromPool a with
    | some pooled =>
      let newSlot := { key := k, asset := a, payload := .ready pooled }
      { r with
          slots := assocInsert r.slots k newSlot
          readyCount := r.readyCount + 1 }
    | none =>
      let r1 := { r with
          syncCompleted := false
          syncFailed := false
          inStartLoad := true
          syncHandle := none
          syncInstance := none }
      let (handle, action) := ops.startLoad k a
      let r2 := match action with
        | .none => r1
        | .complete h inst => (r1.completeLoad h inst).1
        | .fail h => (r1.failLoad h).1
      let r3 := { r2 with inStartLoad := false }
      if r3.syncCompleted && r3.syncHandle == some handle then
        match r3.syncInstance with
        | some inst =>
          let newSlot := { key := k, asset := a, payload := .ready inst }
          { r3 with
              slots := assocInsert r3.slots k newSlot
              readyCount := r3.readyCount + 1
              syncCompleted := false
              syncFailed := false
              syncHandle := none
              syncInstance := none }
        | none =>
          { r3 with syncCompleted := false, syncFailed := false, syncHandle := none, syncInstance := none }
      else if r3.syncFailed && r3.syncHandle == some handle then
        { r3 with syncCompleted := false, syncFailed := false, syncHandle := none, syncInstance := none }
      else
        let newSlot := { key := k, asset := a, payload := .loading handle }
        { r3 with
            slots := assocInsert r3.slots k newSlot
            loadingHandleToKey := assocInsert r3.loadingHandleToKey handle k
            pendingLoads := r3.pendingLoads + 1
            syncCompleted := false
            syncFailed := false
            syncHandle := none
            syncInstance := none }

private theorem reconcileDesiredStep_wellFormed [BEq K] [LawfulBEq K] [BEq H] [LawfulBEq H]
    (ops : ReconcileOps K A H I) {r : ReconcilerState K A H I} (hwf : r.WellFormed)
    (hfresh : FreshOps r ops) (k : K) (a : A) :
    (reconcileDesiredStep ops r k a).WellFormed := by
  unfold reconcileDesiredStep
  cases hs : assocLookup r.slots k with
  | some _ =>
    dsimp only
    exact hwf
  | none =>
    dsimp only
    cases hpool : ops.tryAcquireFromPool a with
    | some pooled =>
      dsimp only
      rcases hwf with ⟨⟨hndS, hndL, hndC, hkey, hbij, hdisj, hpend, hready, hrel⟩, hidle⟩
      refine ⟨⟨nodup_keys_assocInsert _ _ _ hndS, hndL, hndC, ?_, ?_, hdisj, ?_, ?_, ?_⟩, hidle⟩
      · intro k' sl' hm'
        simp only [assocInsert, List.mem_cons] at hm'
        rcases hm' with heq | hm'
        · injection heq with hk' hsl'
          subst hsl'
          exact hk'.symm
        · rw [mem_assocErase_iff] at hm'
          exact hkey k' sl' hm'.1
      · intro h' k'
        rw [hbij h' k']
        constructor
        · rintro ⟨sl, hmSl, hpaySl⟩
          have hk_ne : k' ≠ k := by
            intro heq
            subst heq
            have h1 := assocLookup_of_mem hndS hmSl
            rw [hs] at h1
            cases h1
          exact ⟨sl, List.mem_cons_of_mem _ ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
        · rintro ⟨sl, hmSl, hpaySl⟩
          simp only [assocInsert, List.mem_cons] at hmSl
          rcases hmSl with heq | hmSl
          · injection heq with hk' hsl'
            subst hsl'
            simp at hpaySl
          · rw [mem_assocErase_iff] at hmSl
            exact ⟨sl, hmSl.1, hpaySl⟩
      · rw [filter_len_assocInsert r.slots hndS k _ (fun sl => decide (sl.state = .loading)), hs]
        simp [ReconcileSlot.state, SlotPayload.state, hpend]
      · rw [filter_len_assocInsert r.slots hndS k _ (fun sl => decide (sl.state = .ready)), hs]
        simp [ReconcileSlot.state, SlotPayload.state, hready]
      · rw [filter_len_assocInsert r.slots hndS k _ (fun sl => decide (sl.state = .releasing)), hs]
        simp [ReconcileSlot.state, SlotPayload.state, hrel]
    | none =>
      dsimp only
      have hf := hfresh k a
      let p := ops.startLoad k a
      let handle := p.1
      let action := p.2
      simp only at hf
      let r1 : ReconcilerState K A H I :=
        { r with
            syncCompleted := false
            syncFailed := false
            inStartLoad := true
            syncHandle := none
            syncInstance := none }
      have hc1 : r1.CoreInv := hwf.1
      let r2 : ReconcilerState K A H I := match action with
        | .none => r1
        | .complete h inst => (r1.completeLoad h inst).1
        | .fail h => (r1.failLoad h).1
      have h_r2_core : r2.CoreInv := by
        cases hact : action with
        | none => simpa [r2, hact] using hc1
        | complete h inst => simpa [r2, hact] using completeLoad_coreInv hc1 h inst
        | fail h => simpa [r2, hact] using failLoad_coreInv hc1 h
      have hk_none_r2 : assocLookup r2.slots k = none := by
        cases hact : action with
        | none => simpa [r2, hact, r1] using hs
        | complete h inst =>
          simp only [r2, hact]
          unfold completeLoad
          cases hlh : assocLookup r1.loadingHandleToKey h with
          | some key =>
            dsimp only
            cases hskey : assocLookup r1.slots key with
            | none => exact hs
            | some _ =>
              dsimp only
              have hk_ne : key ≠ k := by
                intro heq
                subst heq
                have hskey' : assocLookup r.slots key = some _ := hskey
                rw [hs] at hskey'
                cases hskey'
              simp only [assocLookup_insert, beq_false_of_ne hk_ne, Bool.false_eq_true, ↓reduceIte]
              exact hs
          | none =>
            dsimp only
            split
            · exact hs
            · cases assocLookup r1.cancelledHandles h <;> (dsimp only; exact hs)
        | fail h =>
          simp only [r2, hact]
          unfold failLoad
          cases hlh : assocLookup r1.loadingHandleToKey h with
          | some key =>
            dsimp only
            have hmL := mem_of_assocLookup hlh
            obtain ⟨sl, hmSl, _⟩ := (hc1.2.2.2.2.1 h key).mp hmL
            have hk_ne : key ≠ k := by
              intro heq
              subst heq
              have h1 := assocLookup_of_mem hc1.1 hmSl
              have h1' : assocLookup r.slots key = some sl := h1
              rw [hs] at h1'
              cases h1'
            simp only [assocLookup_erase, beq_false_of_ne hk_ne, Bool.false_eq_true, ↓reduceIte]
            exact hs
          | none =>
            dsimp only
            split
            · exact hs
            · cases assocLookup r1.cancelledHandles h <;> (dsimp only; exact hs)
      have hnotL_r2 : handle ∉ r2.loadingHandleToKey.map Prod.fst := by
        cases hact : action with
        | none => simpa [r2, hact, r1] using hf.1
        | complete h inst =>
          simp only [r2, hact]
          unfold completeLoad
          cases assocLookup r1.loadingHandleToKey h with
          | some key =>
            dsimp only
            cases assocLookup r1.slots key <;>
              (dsimp only; intro hm; rw [mem_keys_assocErase_iff] at hm; exact hf.1 hm.1)
          | none =>
            dsimp only
            split
            · exact hf.1
            · cases assocLookup r1.cancelledHandles h <;> (dsimp only; exact hf.1)
        | fail h =>
          simp only [r2, hact]
          unfold failLoad
          cases assocLookup r1.loadingHandleToKey h with
          | some key =>
            dsimp only
            intro hm
            rw [mem_keys_assocErase_iff] at hm
            exact hf.1 hm.1
          | none =>
            dsimp only
            split
            · exact hf.1
            · cases assocLookup r1.cancelledHandles h <;> (dsimp only; exact hf.1)
      have hnotC_r2 : handle ∉ r2.cancelledHandles.map Prod.fst := by
        cases hact : action with
        | none => simpa [r2, hact, r1] using hf.2
        | complete h inst =>
          simp only [r2, hact]
          unfold completeLoad
          cases assocLookup r1.loadingHandleToKey h with
          | some key =>
            dsimp only
            cases assocLookup r1.slots key <;> (dsimp only; exact hf.2)
          | none =>
            dsimp only
            split
            · exact hf.2
            · cases assocLookup r1.cancelledHandles h with
              | none => dsimp only; exact hf.2
              | some _ =>
                dsimp only
                intro hm
                rw [mem_keys_assocErase_iff] at hm
                exact hf.2 hm.1
        | fail h =>
          simp only [r2, hact]
          unfold failLoad
          cases assocLookup r1.loadingHandleToKey h with
          | some _ => dsimp only; exact hf.2
          | none =>
            dsimp only
            split
            · exact hf.2
            · cases assocLookup r1.cancelledHandles h with
              | none => dsimp only; exact hf.2
              | some _ =>
                dsimp only
                intro hm
                rw [mem_keys_assocErase_iff] at hm
                exact hf.2 hm.1
      rcases h_r2_core with ⟨hndS2, hndL2, hndC2, hkey2, hbij2, hdisj2, hpend2, hready2, hrel2⟩
      let r3 : ReconcilerState K A H I := { r2 with inStartLoad := false }
      change (if (r3.syncCompleted && r3.syncHandle == some handle) = true then
          match r3.syncInstance with
          | some inst =>
            { r3 with
                slots := assocInsert r3.slots k { key := k, asset := a, payload := .ready inst }
                readyCount := r3.readyCount + 1
                syncCompleted := false
                syncFailed := false
                syncHandle := none
                syncInstance := none }
          | none =>
            { r3 with syncCompleted := false, syncFailed := false, syncHandle := none, syncInstance := none }
        else if (r3.syncFailed && r3.syncHandle == some handle) = true then
          { r3 with syncCompleted := false, syncFailed := false, syncHandle := none, syncInstance := none }
        else
          { r3 with
              slots := assocInsert r3.slots k { key := k, asset := a, payload := .loading handle }
              loadingHandleToKey := assocInsert r3.loadingHandleToKey handle k
              pendingLoads := r3.pendingLoads + 1
              syncCompleted := false
              syncFailed := false
              syncHandle := none
              syncInstance := none }).WellFormed
      by_cases hsc : (r3.syncCompleted && r3.syncHandle == some handle) = true
      · simp only [hsc, ↓reduceIte]
        cases hsi : r3.syncInstance with
        | none =>
          dsimp only
          exact ⟨⟨hndS2, hndL2, hndC2, hkey2, hbij2, hdisj2, hpend2, hready2, hrel2⟩, rfl, rfl, rfl⟩
        | some inst =>
          dsimp only
          refine ⟨⟨nodup_keys_assocInsert _ _ _ hndS2, hndL2, hndC2, ?_, ?_, hdisj2, ?_, ?_, ?_⟩, rfl, rfl, rfl⟩
          · intro k' sl' hm'
            simp only [r3, assocInsert, List.mem_cons] at hm'
            rcases hm' with heq | hm'
            · injection heq with hk' hsl'
              subst hsl'
              exact hk'.symm
            · rw [mem_assocErase_iff] at hm'
              exact hkey2 k' sl' hm'.1
          · intro h' k'
            change (h', k') ∈ r2.loadingHandleToKey ↔
              ∃ slot, (k', slot) ∈ assocInsert r2.slots k { key := k, asset := a, payload := .ready inst } ∧ slot.payload = .loading h'
            rw [hbij2 h' k']
            constructor
            · rintro ⟨sl, hmSl, hpaySl⟩
              have hk_ne : k' ≠ k := by
                intro heq
                subst heq
                have h1 := assocLookup_of_mem hndS2 hmSl
                rw [hk_none_r2] at h1
                cases h1
              exact ⟨sl, List.mem_cons_of_mem _ ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
            · rintro ⟨sl, hmSl, hpaySl⟩
              simp only [assocInsert, List.mem_cons] at hmSl
              rcases hmSl with heq | hmSl
              · injection heq with hk' hsl'
                subst hsl'
                simp at hpaySl
              · rw [mem_assocErase_iff] at hmSl
                exact ⟨sl, hmSl.1, hpaySl⟩
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .loading)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hpend2]
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .ready)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hready2]
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .releasing)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hrel2]
      · simp only [hsc, Bool.false_eq_true, ↓reduceIte]
        by_cases hsf : (r3.syncFailed && r3.syncHandle == some handle) = true
        · simp only [hsf, ↓reduceIte]
          exact ⟨⟨hndS2, hndL2, hndC2, hkey2, hbij2, hdisj2, hpend2, hready2, hrel2⟩, rfl, rfl, rfl⟩
        · simp only [hsf, Bool.false_eq_true, ↓reduceIte]
          refine ⟨⟨nodup_keys_assocInsert _ _ _ hndS2, nodup_keys_assocInsert _ _ _ hndL2, hndC2,
              ?_, ?_, ?_, ?_, ?_, ?_⟩, rfl, rfl, rfl⟩
          · intro k' sl' hm'
            simp only [r3, assocInsert, List.mem_cons] at hm'
            rcases hm' with heq | hm'
            · injection heq with hk' hsl'
              subst hsl'
              exact hk'.symm
            · rw [mem_assocErase_iff] at hm'
              exact hkey2 k' sl' hm'.1
          · intro h' k'
            simp only [r3, assocInsert, List.mem_cons]
            constructor
            · rintro (heq | hmL')
              · injection heq with hh hk'
                subst hh
                rw [hk']
                exact ⟨{ key := k, asset := a, payload := .loading handle }, Or.inl rfl, rfl⟩
              · rw [mem_assocErase_iff] at hmL'
                obtain ⟨sl, hmSl, hpaySl⟩ := (hbij2 h' k').mp hmL'.1
                have hk_ne : k' ≠ k := by
                  intro heq
                  subst heq
                  have h1 := assocLookup_of_mem hndS2 hmSl
                  rw [hk_none_r2] at h1
                  cases h1
                exact ⟨sl, Or.inr ((mem_assocErase_iff _ _ _).mpr ⟨hmSl, hk_ne⟩), hpaySl⟩
            · rintro ⟨sl, heq | hmSl, hpaySl⟩
              · injection heq with hk' hsl'
                subst hk' hsl'
                simp only at hpaySl
                injection hpaySl with hh
                subst hh
                exact Or.inl rfl
              · rw [mem_assocErase_iff] at hmSl
                have hmL' := (hbij2 h' k').mpr ⟨sl, hmSl.1, hpaySl⟩
                have hh_ne : h' ≠ handle := by
                  intro heq
                  subst heq
                  exact hnotL_r2 (List.mem_map.mpr ⟨(handle, k'), hmL', rfl⟩)
                exact Or.inr ((mem_assocErase_iff _ _ _).mpr ⟨hmL', hh_ne⟩)
          · intro h' hmC hmL'
            simp only [r3, assocInsert, List.map_cons, List.mem_cons] at hmL'
            rcases hmL' with rfl | hmL'
            · exact hnotC_r2 hmC
            · rw [mem_keys_assocErase_iff] at hmL'
              exact hdisj2 h' hmC hmL'.1
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .loading)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hpend2]
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .ready)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hready2]
          · dsimp only [r3]
            rw [filter_len_assocInsert r2.slots hndS2 k _ (fun sl => decide (sl.state = .releasing)), hk_none_r2]
            simp [ReconcileSlot.state, SlotPayload.state, hrel2]

def reconcile [BEq K] [BEq A] [BEq H] (r : ReconcilerState K A H I)
    (desired : List (DesiredAsset K A)) (ops : ReconcileOps K A H I) :
    ReconcilerState K A H I × List (ReconcileEffect A H I) :=
  let desiredMap := buildDesiredMap desired
  let activeKeys := r.slots.map Prod.fst
  let (r1, effs) := activeKeys.foldl (fun (acc, es) key =>
    let (acc', es') := reconcileExistingStep desiredMap acc key
    (acc', es ++ es')) (r, [])
  let r2 := desiredMap.foldr (fun (k, a) acc => reconcileDesiredStep ops acc k a) r1
  (r2, effs)

theorem reconcile_wellFormed [BEq K] [LawfulBEq K] [BEq A] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed)
    (desired : List (DesiredAsset K A)) (ops : ReconcileOps K A H I)
    (hfresh : ∀ s, s.WellFormed → FreshOps s ops) :
    (r.reconcile desired ops).1.WellFormed := by
  unfold reconcile
  dsimp only
  let desiredMap := buildDesiredMap desired
  let activeKeys := r.slots.map Prod.fst
  have h1 : ∀ (ks : List K) (acc : ReconcilerState K A H I) (es : List (ReconcileEffect A H I)),
      acc.WellFormed →
      (ks.foldl (fun (a, l) k =>
        let (a', l') := reconcileExistingStep desiredMap a k
        (a', l ++ l')) (acc, es)).1.WellFormed := by
    intro ks
    induction ks with
    | nil => intro acc es ha; exact ha
    | cons k rest ih =>
      intro acc es ha
      simp only [List.foldl_cons]
      exact ih _ _ (reconcileExistingStep_wellFormed desiredMap ha k)
  have hr1_wf : (activeKeys.foldl (fun (acc, es) key =>
      let (acc', es') := reconcileExistingStep desiredMap acc key
      (acc', es ++ es')) (r, [])).1.WellFormed := h1 activeKeys r [] hwf
  have h2 : ∀ (dm : List (K × A)) (acc : ReconcilerState K A H I),
      acc.WellFormed →
      (dm.foldr (fun (k, a) s => reconcileDesiredStep ops s k a) acc).WellFormed := by
    intro dm
    induction dm with
    | nil => intro acc ha; exact ha
    | cons p rest ih =>
      intro acc ha
      simp only [List.foldr_cons]
      have hrest := ih acc ha
      exact reconcileDesiredStep_wellFormed ops hrest (hfresh _ hrest) p.1 p.2
  exact h2 desiredMap _ hr1_wf

def clear [BEq K] [BEq A] [BEq H] (r : ReconcilerState K A H I)
    (ops : ReconcileOps K A H I) : ReconcilerState K A H I × List (ReconcileEffect A H I) :=
  let (r1, effs) := r.reconcile [] ops
  let (r2, _, flushed) := r1.flushReleases
  let r3 := { r2 with cancelledHandles := [] }
  (r3, effs ++ flushed.map (fun (a, i) => .returnToPool a i))

theorem clear_wellFormed [BEq K] [LawfulBEq K] [BEq A] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed)
    (ops : ReconcileOps K A H I)
    (hfresh : ∀ s, s.WellFormed → FreshOps s ops) :
    (r.clear ops).1.WellFormed := by
  unfold clear
  dsimp only
  have hr1 := reconcile_wellFormed hwf [] ops hfresh
  have hr2 := flushReleases_wellFormed hr1
  rcases hr2 with ⟨⟨hndS, hndL, _, hkey, hbij, _, hpend, hready, hrel⟩, hidle⟩
  refine ⟨⟨hndS, hndL, List.nodup_nil, hkey, hbij, ?_, hpend, hready, hrel⟩, hidle⟩
  intro h hm
  simp at hm

theorem clear_leaves_empty [BEq K] [LawfulBEq K] [BEq A] [BEq H] [LawfulBEq H]
    {r : ReconcilerState K A H I} (hwf : r.WellFormed)
    (ops : ReconcileOps K A H I) :
    let res := (r.clear ops).1
    res.slots = [] ∧
    res.loadingHandleToKey = [] ∧
    res.cancelledHandles = [] ∧
    res.pendingLoads = 0 ∧
    res.readyCount = 0 ∧
    res.releasingCount = 0 ∧
    res.isCaptureReady = true := by
  let activeKeys := r.slots.map Prod.fst
  have hexist : ∀ (ks : List K) (acc : ReconcilerState K A H I) (es : List (ReconcileEffect A H I)),
      acc.WellFormed →
      let r1 := (ks.foldl (fun (a, l) k =>
        let (a', l') := reconcileExistingStep [] a k
        (a', l ++ l')) (acc, es)).1
      r1.WellFormed ∧
      ∀ k ∈ ks, (∀ sl, assocLookup r1.slots k = some sl → sl.state = .releasing) := by
    intro ks
    induction ks with
    | nil =>
      intro acc es ha
      exact ⟨ha, fun k hk => by simp at hk⟩
    | cons k rest ih =>
      intro acc es ha
      simp only [List.foldl_cons]
      have ha' := reconcileExistingStep_wellFormed [] ha k
      have hk_after : ∀ sl, assocLookup (reconcileExistingStep [] acc k).1.slots k = some sl → sl.state = .releasing := by
        unfold reconcileExistingStep
        cases hs : assocLookup acc.slots k with
        | none =>
          dsimp only
          intro sl h
          rw [hs] at h
          cases h
        | some slot =>
          dsimp only
          simp only [assocLookup, Bool.false_eq_true, ↓reduceIte, Option.isSome_none, Bool.or_false]
          cases hpay : slot.payload with
          | loading h =>
            dsimp only
            simp only [assocLookup_erase, beq_self_eq_true, ↓reduceIte]
            intro sl h1; cases h1
          | ready inst =>
            dsimp only
            cases hdef : acc.deferRelease
            · simp [completeRelease, assocLookup_insert, assocLookup_erase]
            · simp [assocLookup_insert]
              rfl
          | releasing inst =>
            dsimp only
            cases hdef : acc.deferRelease
            · simp [reconcileExistingStep.r1_complete, completeRelease, hs, hpay, assocLookup_erase]
            · simp
              intro sl h1
              rw [hs] at h1
              injection h1 with hsl
              subst hsl
              simp [ReconcileSlot.state, hpay, SlotPayload.state]
      have hpres : ∀ (ks2 : List K) (acc2 : ReconcilerState K A H I) (es2 : List (ReconcileEffect A H I)),
          acc2.WellFormed →
          (∀ sl, assocLookup acc2.slots k = some sl → sl.state = .releasing) →
          ∀ sl, assocLookup (ks2.foldl (fun (a, l) k' =>
            let (a', l') := reconcileExistingStep [] a k'
            (a', l ++ l')) (acc2, es2)).1.slots k = some sl → sl.state = .releasing := by
        intro ks2
        induction ks2 with
        | nil => intro acc2 es2 _ h; exact h
        | cons k2 rest2 ih2 =>
          intro acc2 es2 ha2 hk2
          simp only [List.foldl_cons]
          apply ih2 _ _ (reconcileExistingStep_wellFormed [] ha2 k2)
          by_cases hkeq : k2 = k
          · subst hkeq
            unfold reconcileExistingStep
            cases hs2 : assocLookup acc2.slots k2 with
            | none =>
              dsimp only
              exact hk2
            | some sl2 =>
              dsimp only
              simp only [assocLookup, Bool.false_eq_true, ↓reduceIte, Option.isSome_none, Bool.or_false]
              cases hpay2 : sl2.payload with
              | loading h =>
                dsimp only
                simp only [assocLookup_erase, beq_self_eq_true, ↓reduceIte]
                intro sl h1; cases h1
              | ready inst =>
                have hst : sl2.state = .ready := by simp [ReconcileSlot.state, hpay2, SlotPayload.state]
                have := hk2 sl2 hs2
                rw [hst] at this
                cases this
              | releasing inst =>
                dsimp only
                cases hdef : acc2.deferRelease
                · simp [reconcileExistingStep.r1_complete, completeRelease, hs2, hpay2, assocLookup_erase]
                · simp
                  exact hk2
          · unfold reconcileExistingStep
            cases hs2 : assocLookup acc2.slots k2 with
            | none =>
              dsimp only
              exact hk2
            | some sl2 =>
              dsimp only
              simp only [assocLookup, Bool.false_eq_true, ↓reduceIte, Option.isSome_none, Bool.or_false]
              cases hpay2 : sl2.payload with
              | loading h =>
                dsimp only
                simp only [assocLookup_erase, beq_false_of_ne hkeq, Bool.false_eq_true, ↓reduceIte]
                exact hk2
              | ready inst =>
                dsimp only
                cases hdef : acc2.deferRelease
                · simp [completeRelease, assocLookup_insert, assocLookup_erase, beq_false_of_ne hkeq]
                  exact hk2
                · simp [assocLookup_insert, beq_false_of_ne hkeq]
                  exact hk2
              | releasing inst =>
                dsimp only
                cases hdef : acc2.deferRelease
                · simp [reconcileExistingStep.r1_complete, completeRelease, hs2, hpay2, assocLookup_erase, beq_false_of_ne hkeq]
                  exact hk2
                · simp
                  exact hk2
      obtain ⟨hfin, hrest⟩ := ih _ _ ha'
      refine ⟨hfin, ?_⟩
      intro k' hk'
      simp only [List.mem_cons] at hk'
      rcases hk' with rfl | hk'
      · exact hpres rest _ _ ha' hk_after
      · exact hrest k' hk'
  have hsub : ∀ (ks : List K) (acc : ReconcilerState K A H I) (es : List (ReconcileEffect A H I)),
      acc.WellFormed →
      ∀ k' sl, (k', sl) ∈ (ks.foldl (fun (a, l) k =>
        let (a', l') := reconcileExistingStep [] a k
        (a', l ++ l')) (acc, es)).1.slots → k' ∈ acc.slots.map Prod.fst := by
    intro ks
    induction ks with
    | nil =>
      intro acc es _ k' sl hm
      exact List.mem_map.mpr ⟨(k', sl), hm, rfl⟩
    | cons k rest ih =>
      intro acc es ha k' sl hm
      simp only [List.foldl_cons] at hm
      have hsub1 : ∀ k0 sl0, (k0, sl0) ∈ (reconcileExistingStep [] acc k).1.slots →
          k0 ∈ acc.slots.map Prod.fst := by
        unfold reconcileExistingStep
        cases hs : assocLookup acc.slots k with
        | none =>
          dsimp only
          intro k0 sl0 h
          exact List.mem_map.mpr ⟨(k0, sl0), h, rfl⟩
        | some slot =>
          dsimp only
          simp only [assocLookup, Bool.false_eq_true, ↓reduceIte, Option.isSome_none, Bool.or_false]
          cases hpay : slot.payload with
          | loading h =>
            dsimp only
            intro k0 sl0 h1
            rw [mem_assocErase_iff] at h1
            exact List.mem_map.mpr ⟨(k0, sl0), h1.1, rfl⟩
          | ready inst =>
            dsimp only
            cases hdef : acc.deferRelease
            · simp only [Bool.not_false, ↓reduceIte, completeRelease, assocLookup_insert, beq_self_eq_true]
              intro k0 sl0 h1
              rw [mem_assocErase_iff] at h1
              rcases h1 with ⟨hm1, hne1⟩
              simp only [assocInsert, List.mem_cons] at hm1
              rcases hm1 with heq | hm1
              · injection heq with hk0 _
                exact False.elim (hne1 hk0)
              · rw [mem_assocErase_iff] at hm1
                exact List.mem_map.mpr ⟨(k0, sl0), hm1.1, rfl⟩
            · simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte]
              intro k0 sl0 h1
              simp only [assocInsert, List.mem_cons] at h1
              rcases h1 with heq | h1
              · injection heq with hk0 _
                subst hk0
                exact List.mem_map.mpr ⟨(k0, slot), mem_of_assocLookup hs, rfl⟩
              · rw [mem_assocErase_iff] at h1
                exact List.mem_map.mpr ⟨(k0, sl0), h1.1, rfl⟩
          | releasing inst =>
            dsimp only
            cases hdef : acc.deferRelease
            · simp only [hdef, Bool.not_false, ↓reduceIte, reconcileExistingStep.r1_complete, completeRelease, hs, hpay]
              intro k0 sl0 h1
              rw [mem_assocErase_iff] at h1
              exact List.mem_map.mpr ⟨(k0, sl0), h1.1, rfl⟩
            · simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte]
              intro k0 sl0 h1
              exact List.mem_map.mpr ⟨(k0, sl0), h1, rfl⟩
      have ha' := reconcileExistingStep_wellFormed [] ha k
      have hm1 := ih _ _ ha' k' sl hm
      obtain ⟨p, hp1, hp2⟩ := List.mem_map.mp hm1
      have := hsub1 p.1 p.2 hp1
      simpa [← hp2] using this
  obtain ⟨hr1_wf, hr1_rel⟩ := hexist activeKeys r [] hwf
  let r1 := (activeKeys.foldl (fun (a, l) k =>
    let (a', l') := reconcileExistingStep [] a k
    (a', l ++ l')) (r, [])).1
  have hr1_eq : (r.reconcile [] ops).1 = r1 := by
    unfold reconcile buildDesiredMap
    rfl
  have hr1_all_rel : ∀ p ∈ r1.slots, p.2.state = .releasing := by
    intro ⟨k', sl⟩ hm
    have hkq := hsub activeKeys r [] hwf k' sl hm
    exact hr1_rel k' hkq sl (assocLookup_of_mem hr1_wf.1.1 hm)
  have hflush_empty : (r1.flushReleases).1.slots = [] := by
    unfold flushReleases
    dsimp only
    have hfilt : r1.slots.filter (fun p => decide (p.2.state = .releasing)) = r1.slots := by
      rw [List.filter_eq_self]
      intro p hp
      simp [hr1_all_rel p hp]
    rw [hfilt]
    have hgen : ∀ (xs : List (K × ReconcileSlot K A H I)) (acc : ReconcilerState K A H I) (cnt : Nat) (ret : List (A × I)),
        acc.WellFormed →
        (∀ p ∈ acc.slots, p.2.state = .releasing) →
        (∀ p ∈ acc.slots, p.1 ∈ xs.map Prod.fst) →
        ((xs.map Prod.fst).foldl (fun (s, c, l) k =>
          let (s', ok, item) := s.completeRelease k
          if ok then
            match item with
            | some x => (s', c + 1, l ++ [x])
            | none => (s', c + 1, l)
          else (s', c, l)) (acc, cnt, ret)).1.slots = [] := by
      intro xs
      induction xs with
      | nil =>
        intro acc cnt ret _ _ hmem
        cases hs : acc.slots with
        | nil =>
          rw [List.map_nil, List.foldl_nil]
          exact hs
        | cons p _ =>
          have := hmem p (by rw [hs]; simp)
          simp at this
      | cons p rest ih =>
        intro acc cnt ret ha hrel hmem
        simp only [List.map_cons, List.foldl_cons]
        have ha' := completeRelease_wellFormed ha p.1
        have hrel' : ∀ q ∈ (acc.completeRelease p.1).1.slots, q.2.state = .releasing := by
          unfold completeRelease
          cases hs : assocLookup acc.slots p.1 with
          | none =>
            dsimp only
            exact hrel
          | some slot =>
            dsimp only
            cases hpay : slot.payload with
            | loading _ => dsimp only; exact hrel
            | ready _ => dsimp only; exact hrel
            | releasing inst =>
              dsimp only
              intro q hq
              rw [mem_assocErase_iff] at hq
              exact hrel q hq.1
        have hmem' : ∀ q ∈ (acc.completeRelease p.1).1.slots, q.1 ∈ rest.map Prod.fst := by
          unfold completeRelease
          cases hs : assocLookup acc.slots p.1 with
          | none =>
            dsimp only
            intro q hq
            have hq1 := hmem q hq
            simp only [List.map_cons, List.mem_cons] at hq1
            rcases hq1 with heq | hq1
            · rw [← heq] at hs
              have h1 := assocLookup_of_mem ha.1.1 hq
              rw [hs] at h1
              cases h1
            · exact hq1
          | some slot =>
            dsimp only
            have hst := hrel (p.1, slot) (mem_of_assocLookup hs)
            cases hpay : slot.payload with
            | loading _ => simp [ReconcileSlot.state, hpay, SlotPayload.state] at hst
            | ready _ => simp [ReconcileSlot.state, hpay, SlotPayload.state] at hst
            | releasing inst =>
              dsimp only
              intro q hq
              rw [mem_assocErase_iff] at hq
              have hq1 := hmem q hq.1
              simp only [List.map_cons, List.mem_cons] at hq1
              rcases hq1 with heq | hq1
              · exact False.elim (hq.2 heq)
              · exact hq1
        by_cases hok : (acc.completeRelease p.1).2.1 = true
        · simp only [hok, ↓reduceIte]
          cases (acc.completeRelease p.1).2.2 <;> exact ih _ _ _ ha' hrel' hmem'
        · simp only [hok, Bool.false_eq_true, ↓reduceIte]
          exact ih _ _ _ ha' hrel' hmem'
    exact hgen r1.slots r1 0 [] hr1_wf hr1_all_rel (fun p hp => List.mem_map.mpr ⟨p, hp, rfl⟩)
  have hr2_wf := flushReleases_wellFormed hr1_wf
  rcases hr2_wf with ⟨⟨_, _, _, _, hbij2, _, hpend2, hready2, hrel2⟩, _⟩
  have hl2 : (r1.flushReleases).1.loadingHandleToKey = [] := by
    cases hl : (r1.flushReleases).1.loadingHandleToKey with
    | nil => rfl
    | cons p _ =>
      obtain ⟨sl, hmSl, _⟩ := (hbij2 p.1 p.2).mp (by rw [hl]; simp)
      rw [hflush_empty] at hmSl
      cases hmSl
  have hp2 : (r1.flushReleases).1.pendingLoads = 0 := by
    rw [hpend2, hflush_empty]; rfl
  have hrc2 : (r1.flushReleases).1.readyCount = 0 := by
    rw [hready2, hflush_empty]; rfl
  have hrl2 : (r1.flushReleases).1.releasingCount = 0 := by
    rw [hrel2, hflush_empty]; rfl
  have hslots_fin : (r.clear ops).1.slots = [] := by
    unfold clear; dsimp only; rw [hr1_eq]; exact hflush_empty
  have hl_fin : (r.clear ops).1.loadingHandleToKey = [] := by
    unfold clear; dsimp only; rw [hr1_eq]; exact hl2
  have hcanc_fin : (r.clear ops).1.cancelledHandles = [] := rfl
  have hp_fin : (r.clear ops).1.pendingLoads = 0 := by
    unfold clear; dsimp only; rw [hr1_eq]; exact hp2
  have hrc_fin : (r.clear ops).1.readyCount = 0 := by
    unfold clear; dsimp only; rw [hr1_eq]; exact hrc2
  have hrl_fin : (r.clear ops).1.releasingCount = 0 := by
    unfold clear; dsimp only; rw [hr1_eq]; exact hrl2
  have hcap_fin : (r.clear ops).1.isCaptureReady = true := by
    simp [isCaptureReady, hp_fin]
  exact ⟨hslots_fin, hl_fin, hcanc_fin, hp_fin, hrc_fin, hrl_fin, hcap_fin⟩

end ReconcilerState

end DogCore
