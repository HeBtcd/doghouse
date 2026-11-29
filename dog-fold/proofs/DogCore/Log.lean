namespace DogCore

abbrev chunkSize : Nat := 64

structure ChunkLog (α : Type u) where
  chunks : Array (Array α)
  tail : Array α
  count : Nat
  deriving Repr, DecidableEq

namespace ChunkLog

def empty : ChunkLog α :=
  { chunks := #[], tail := #[], count := 0 }

def append (l : ChunkLog α) (x : α) : ChunkLog α :=
  let nextTail := l.tail.push x
  if nextTail.size < chunkSize then
    { chunks := l.chunks, tail := nextTail, count := l.count + 1 }
  else
    { chunks := l.chunks.push nextTail, tail := #[], count := l.count + 1 }

def prefixLog (l : ChunkLog α) (n : Nat) : ChunkLog α :=
  if n == 0 then
    empty
  else if n >= l.count then
    l
  else
    let fullChunks := n / chunkSize
    let rem := n % chunkSize
    let nextChunks := l.chunks.extract 0 fullChunks
    if rem == 0 then
      { chunks := nextChunks, tail := #[], count := n }
    else
      let src := if h : fullChunks < l.chunks.size then l.chunks[fullChunks] else l.tail
      let nextTail := src.extract 0 rem
      { chunks := nextChunks, tail := nextTail, count := n }

def at? (l : ChunkLog α) (i : Nat) : Option α :=
  if i >= l.count then
    none
  else
    let fullCount := l.chunks.size * chunkSize
    if i < fullCount then
      match l.chunks[i / chunkSize]? with
      | some c => c[i % chunkSize]?
      | none => none
    else
      l.tail[i - fullCount]?

def atDefault [Inhabited α] (l : ChunkLog α) (i : Nat) : α :=
  (l.at? i).getD default

def toList (l : ChunkLog α) : List α :=
  (l.chunks.toList.flatMap Array.toList) ++ l.tail.toList

def WellFormed (l : ChunkLog α) : Prop :=
  (∀ i (h : i < l.chunks.size), l.chunks[i].size = chunkSize) ∧
    l.tail.size < chunkSize ∧
    l.count = l.chunks.size * chunkSize + l.tail.size

theorem empty_wellFormed : (empty : ChunkLog α).WellFormed := by
  refine ⟨?_, ?_, ?_⟩
  · intro i h
    simp [empty] at h
  · simp [empty]
  · simp [empty]

theorem append_count (l : ChunkLog α) (x : α) : (l.append x).count = l.count + 1 := by
  unfold append
  dsimp only
  split <;> rfl

theorem append_wellFormed {l : ChunkLog α} (hwf : l.WellFormed) (x : α) :
    (l.append x).WellFormed := by
  rcases hwf with ⟨hchunks, htail, hcount⟩
  unfold append
  dsimp only
  split
  · rename_i hlt
    refine ⟨hchunks, ?_, ?_⟩
    · simp only [Array.size_push] at hlt ⊢
      exact hlt
    · simp only [Array.size_push]
      omega
  · rename_i hge
    have hge' : l.tail.size + 1 ≥ chunkSize := by
      simpa [Array.size_push] using Nat.le_of_not_lt hge
    have heq : l.tail.size + 1 = chunkSize := Nat.le_antisymm htail hge'
    refine ⟨?_, ?_, ?_⟩
    · intro i hi
      simp only [Array.size_push] at hi
      by_cases hlast : i = l.chunks.size
      · subst hlast
        simp [Array.getElem_push_eq, Array.size_push, heq]
      · have hilt : i < l.chunks.size := Nat.lt_of_le_of_ne (Nat.lt_succ_iff.mp hi) hlast
        rw [Array.getElem_push_lt hilt]
        exact hchunks i hilt
    · simp
    · simp only [Array.size_push, Array.size_empty, Nat.add_zero]
      rw [hcount, Nat.add_mul, Nat.one_mul]
      omega

theorem prefix_zero (l : ChunkLog α) : l.prefixLog 0 = empty := by
  simp [prefixLog]

theorem prefix_count {l : ChunkLog α} {n : Nat} (hn : n ≤ l.count) :
    (l.prefixLog n).count = n := by
  unfold prefixLog
  dsimp only
  by_cases hz : n = 0
  · subst hz
    simp [empty]
  · simp only [hz, beq_iff_eq, ↓reduceIte]
    by_cases hge : n ≥ l.count
    · have heq : n = l.count := Nat.le_antisymm hn hge
      simp [heq]
    · simp only [hge, ↓reduceIte]
      split <;> rfl

theorem prefix_self {l : ChunkLog α} (hwf : l.WellFormed) :
    l.prefixLog l.count = l := by
  rcases hwf with ⟨hchunks, htail, hcount⟩
  unfold prefixLog
  dsimp only
  by_cases hz : l.count = 0
  · have hcs : l.chunks.size = 0 := by
      by_cases hpos : 0 < l.chunks.size
      · have hmul : chunkSize ≤ l.chunks.size * chunkSize := Nat.le_mul_of_pos_left chunkSize hpos
        omega
      · omega
    have hts : l.tail.size = 0 := by omega
    have hc : l.chunks = #[] := Array.eq_empty_of_size_eq_zero hcs
    have ht : l.tail = #[] := Array.eq_empty_of_size_eq_zero hts
    cases l
    simp only at hc ht hz
    subst hc ht hz
    simp [empty]
  · simp [hz]

private theorem array_toList_extract_zero (a : Array α) (n : Nat) :
    (a.extract 0 n).toList = a.toList.take n := by
  apply List.ext_getElem
  · simp [List.length_take]
  · intro i h1 h2
    simp only [Array.getElem_toList, List.getElem_take]
    rw [Array.getElem_extract]
    simp

private theorem array_getElem?_eq_toList (a : Array α) (i : Nat) :
    a[i]? = a.toList[i]? := by
  by_cases h : i < a.size
  · have hl : i < a.toList.length := by simpa using h
    rw [Array.getElem?_eq_getElem h, List.getElem?_eq_getElem hl]
    rfl
  · have hl : a.toList.length ≤ i := by simp; omega
    rw [Array.getElem?_eq_none (Nat.le_of_not_lt h), List.getElem?_eq_none hl]

private theorem chunks_mem_size {l : ChunkLog α}
    (hchunks : ∀ i (h : i < l.chunks.size), l.chunks[i].size = chunkSize) :
    ∀ c ∈ l.chunks.toList, c.size = chunkSize := by
  intro c hc
  rw [Array.mem_toList_iff] at hc
  obtain ⟨i, hi, rfl⟩ := Array.mem_iff_getElem.mp hc
  exact hchunks i hi

private theorem flatMap_eq_size_mul {cs : List (Array α)}
    (hsz : ∀ c ∈ cs, c.size = chunkSize) :
    (cs.flatMap Array.toList).length = cs.length * chunkSize := by
  induction cs with
  | nil => simp
  | cons c rest ih =>
    simp only [List.flatMap_cons, List.length_append, Array.length_toList, List.length_cons]
    have hc : c.size = chunkSize := hsz c (by simp)
    have hrest : ∀ x ∈ rest, x.size = chunkSize := fun x hx => hsz x (by simp [hx])
    rw [hc, ih hrest, Nat.succ_mul, Nat.add_comm]

theorem toList_empty : (empty : ChunkLog α).toList = [] := by
  simp [toList, empty]

theorem toList_append {l : ChunkLog α} (_hwf : l.WellFormed) (x : α) :
    (l.append x).toList = l.toList ++ [x] := by
  unfold append toList
  dsimp only
  split
  · simp [Array.toList_push, List.append_assoc]
  · simp [Array.toList_push, List.flatMap_append, List.append_assoc]

theorem toList_length {l : ChunkLog α} (hwf : l.WellFormed) :
    l.toList.length = l.count := by
  rcases hwf with ⟨hchunks, _, hcount⟩
  unfold toList
  rw [List.length_append, flatMap_eq_size_mul (chunks_mem_size hchunks)]
  simp only [Array.length_toList]
  omega

private theorem flatMap_take_chunks {cs : List (Array α)} {k : Nat}
    (hsz : ∀ c ∈ cs, c.size = chunkSize) (hk : k ≤ cs.length) :
    (cs.take k).flatMap Array.toList = (cs.flatMap Array.toList).take (k * chunkSize) := by
  induction cs generalizing k with
  | nil =>
    simp at hk
    subst hk
    simp
  | cons c rest ih =>
    cases k with
    | zero => simp
    | succ k' =>
      simp only [List.take_succ_cons, List.flatMap_cons, List.length_cons] at hk ⊢
      have hk' : k' ≤ rest.length := Nat.le_of_succ_le_succ hk
      have hc : c.size = chunkSize := hsz c (by simp)
      have hrest : ∀ x ∈ rest, x.size = chunkSize := fun x hx => hsz x (by simp [hx])
      have hcl : c.toList.length = chunkSize := by simpa using hc
      have hle_take : c.toList.length ≤ chunkSize + k' * chunkSize := by
        rw [hcl]
        exact Nat.le_add_right _ _
      rw [Nat.succ_mul, Nat.add_comm, List.take_append, List.take_of_length_le hle_take, hcl]
      have hsub : chunkSize + k' * chunkSize - chunkSize = k' * chunkSize := by omega
      rw [hsub, ih hrest hk']

private theorem flatMap_take_chunks_rem {cs : List (Array α)} {k r : Nat}
    (hsz : ∀ c ∈ cs, c.size = chunkSize) (hk : k < cs.length) (hr : r ≤ chunkSize) :
    (cs.take k).flatMap Array.toList ++ (cs[k]).toList.take r =
      (cs.flatMap Array.toList).take (k * chunkSize + r) := by
  induction cs generalizing k with
  | nil => simp at hk
  | cons c rest ih =>
    cases k with
    | zero =>
      simp only [List.take_zero, List.flatMap_nil, List.nil_append, List.getElem_cons_zero,
        Nat.zero_mul, Nat.zero_add, List.flatMap_cons]
      have hc : c.toList.length = chunkSize := by simpa using hsz c (by simp)
      rw [List.take_append_of_le_length (by omega)]
    | succ k' =>
      simp only [List.take_succ_cons, List.flatMap_cons, List.getElem_cons_succ, List.length_cons] at hk ⊢
      have hk' : k' < rest.length := Nat.lt_of_succ_lt_succ hk
      have hc : c.size = chunkSize := hsz c (by simp)
      have hcl : c.toList.length = chunkSize := by simpa using hc
      have hrest : ∀ x ∈ rest, x.size = chunkSize := fun x hx => hsz x (by simp [hx])
      have hle_take : c.toList.length ≤ chunkSize + (k' * chunkSize + r) := by
        rw [hcl]
        exact Nat.le_add_right _ _
      rw [Nat.succ_mul, Nat.add_comm (k' * chunkSize) chunkSize, Nat.add_assoc,
        List.take_append, List.take_of_length_le hle_take, hcl]
      have hdrop : chunkSize + (k' * chunkSize + r) - chunkSize = k' * chunkSize + r := by omega
      rw [hdrop, List.append_assoc, ih hrest hk']

theorem prefix_wellFormed {l : ChunkLog α} (hwf : l.WellFormed) {n : Nat} (_hn : n ≤ l.count) :
    (l.prefixLog n).WellFormed := by
  rcases hwf with ⟨hchunks, htail, hcount⟩
  unfold prefixLog
  dsimp only
  by_cases hz : n = 0
  · simp [hz]
    exact empty_wellFormed
  · simp only [hz, beq_iff_eq, ↓reduceIte]
    by_cases hge : n ≥ l.count
    · simp [hge]
      exact ⟨hchunks, htail, hcount⟩
    · simp only [hge, ↓reduceIte]
      have hlt : n < l.count := Nat.lt_of_not_le hge
      have hlt_mul : n < (l.chunks.size + 1) * chunkSize := by
        rw [Nat.add_mul, Nat.one_mul]
        omega
      have hdiv_le : n / chunkSize ≤ l.chunks.size :=
        Nat.le_of_lt_succ ((Nat.div_lt_iff_lt_mul (by decide : 0 < chunkSize)).mpr hlt_mul)
      split
      · rename_i hrem
        have hrem0 : n % chunkSize = 0 := by simpa using hrem
        refine ⟨?_, ?_, ?_⟩
        · intro i hi
          rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero] at hi
          have hilt : i < l.chunks.size := Nat.lt_of_lt_of_le hi hdiv_le
          rw [Array.getElem_extract]
          simpa using hchunks i (by simpa using hilt)
        · simp
        · rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero]
          simp only [Array.size_empty, Nat.add_zero]
          have hdiv := Nat.div_add_mod n chunkSize
          rw [hrem0, Nat.add_zero, Nat.mul_comm] at hdiv
          exact hdiv.symm
      · rename_i hrem
        have hrem_lt : n % chunkSize < chunkSize := Nat.mod_lt n (by decide)
        refine ⟨?_, ?_, ?_⟩
        · intro i hi
          rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero] at hi
          have hilt : i < l.chunks.size := Nat.lt_of_lt_of_le hi hdiv_le
          rw [Array.getElem_extract]
          simpa using hchunks i (by simpa using hilt)
        · rw [Array.size_extract, Nat.sub_zero]
          exact Nat.lt_of_le_of_lt (Nat.min_le_left _ _) hrem_lt
        · rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero, Array.size_extract, Nat.sub_zero]
          have hrem_le_src : n % chunkSize ≤ (if h : n / chunkSize < l.chunks.size then l.chunks[n / chunkSize] else l.tail).size := by
            split
            · rename_i hfc
              rw [hchunks (n / chunkSize) hfc]
              exact Nat.le_of_lt hrem_lt
            · rename_i hfc
              have heq : n / chunkSize = l.chunks.size := Nat.le_antisymm hdiv_le (Nat.le_of_not_lt hfc)
              have hdiv := Nat.div_add_mod n chunkSize
              rw [heq, Nat.mul_comm] at hdiv
              omega
          rw [Nat.min_eq_left hrem_le_src]
          have hdiv := Nat.div_add_mod n chunkSize
          rw [Nat.mul_comm] at hdiv
          exact hdiv.symm

theorem toList_prefix {l : ChunkLog α} (hwf : l.WellFormed) {n : Nat} (hn : n ≤ l.count) :
    (l.prefixLog n).toList = l.toList.take n := by
  rcases hwf with ⟨hchunks, htail, hcount⟩
  have hchunks_mem := chunks_mem_size hchunks
  unfold prefixLog
  dsimp only
  by_cases hz : n = 0
  · subst hz
    simp [toList_empty]
  · simp only [hz, beq_iff_eq, ↓reduceIte]
    by_cases hge : n ≥ l.count
    · have heq : n = l.count := Nat.le_antisymm hn hge
      simp only [hge, ↓reduceIte]
      rw [heq, ← toList_length ⟨hchunks, htail, hcount⟩, List.take_length]
    · simp only [hge, ↓reduceIte]
      have hlt : n < l.count := Nat.lt_of_not_le hge
      have hlt_mul : n < (l.chunks.size + 1) * chunkSize := by
        rw [Nat.add_mul, Nat.one_mul]
        omega
      have hdiv_le : n / chunkSize ≤ l.chunks.size :=
        Nat.le_of_lt_succ ((Nat.div_lt_iff_lt_mul (by decide : 0 < chunkSize)).mpr hlt_mul)
      have hfc_len : (l.chunks.extract 0 (n / chunkSize)).toList = l.chunks.toList.take (n / chunkSize) :=
        array_toList_extract_zero l.chunks (n / chunkSize)
      have hlen_chunks : (l.chunks.toList.flatMap Array.toList).length = l.chunks.size * chunkSize := by
        simpa using flatMap_eq_size_mul hchunks_mem
      split
      · rename_i hrem
        have hrem0 : n % chunkSize = 0 := by simpa using hrem
        have hn_eq : n = (n / chunkSize) * chunkSize := by
          have hdiv := Nat.div_add_mod n chunkSize
          rw [hrem0, Nat.add_zero, Nat.mul_comm] at hdiv
          exact hdiv.symm
        have hle_chunks : n ≤ (l.chunks.toList.flatMap Array.toList).length := by
          rw [hlen_chunks, hn_eq]
          exact Nat.mul_le_mul_right chunkSize hdiv_le
        unfold toList
        simp only [List.append_nil]
        rw [hfc_len, flatMap_take_chunks hchunks_mem (by simpa using hdiv_le)]
        rw [← hn_eq, List.take_append_of_le_length hle_chunks]
      · rename_i hrem
        have hrem_lt : n % chunkSize < chunkSize := Nat.mod_lt n (by decide)
        unfold toList
        rw [hfc_len, array_toList_extract_zero]
        by_cases hfc : n / chunkSize < l.chunks.size
        · simp only [hfc, ↓reduceDIte]
          have hget : l.chunks.toList[n / chunkSize] = l.chunks[n / chunkSize] := rfl
          rw [← hget]
          rw [flatMap_take_chunks_rem hchunks_mem (by simpa using hfc) (Nat.le_of_lt hrem_lt)]
          have hn_eq : n = (n / chunkSize) * chunkSize + n % chunkSize := by
            have hdiv := Nat.div_add_mod n chunkSize
            rw [Nat.mul_comm] at hdiv
            exact hdiv.symm
          have hmul_le : (n / chunkSize + 1) * chunkSize ≤ l.chunks.size * chunkSize :=
            Nat.mul_le_mul_right chunkSize hfc
          rw [Nat.add_mul, Nat.one_mul] at hmul_le
          have hle_len : n ≤ (l.chunks.toList.flatMap Array.toList).length := by
            rw [hlen_chunks, hn_eq]
            omega
          rw [List.take_append_of_le_length hle_len, ← hn_eq]
        · simp only [hfc, ↓reduceDIte]
          have heq : n / chunkSize = l.chunks.size := Nat.le_antisymm hdiv_le (Nat.le_of_not_lt hfc)
          rw [heq, List.take_of_length_le (by simp)]
          have hn_eq : n = l.chunks.size * chunkSize + n % chunkSize := by
            have hdiv := Nat.div_add_mod n chunkSize
            rw [heq, Nat.mul_comm] at hdiv
            exact hdiv.symm
          have hle_chunks2 : (l.chunks.toList.flatMap Array.toList).length ≤ n := by
            rw [hlen_chunks, hn_eq]
            exact Nat.le_add_right _ _
          conv =>
            rhs
            rw [hn_eq, List.take_append, List.take_of_length_le (by rw [hlen_chunks]; exact Nat.le_add_right _ _), hlen_chunks]
          have hsub : l.chunks.size * chunkSize + n % chunkSize - l.chunks.size * chunkSize = n % chunkSize := by omega
          rw [hsub]

theorem at?_eq_toList_getElem? {l : ChunkLog α} (hwf : l.WellFormed) (i : Nat) :
    l.at? i = l.toList[i]? := by
  rcases hwf with ⟨hchunks, htail, hcount⟩
  have hchunks_mem := chunks_mem_size hchunks
  have hlen_chunks : (l.chunks.toList.flatMap Array.toList).length = l.chunks.size * chunkSize := by
    simpa using flatMap_eq_size_mul hchunks_mem
  unfold at?
  dsimp only
  by_cases hi : i ≥ l.count
  · simp only [hi, ↓reduceIte]
    have hlen : l.toList.length ≤ i := by
      rw [toList_length ⟨hchunks, htail, hcount⟩]
      exact hi
    exact (List.getElem?_eq_none hlen).symm
  · simp only [hi, ↓reduceIte]
    have hilt : i < l.count := Nat.lt_of_not_le hi
    unfold toList
    by_cases hfc : i < l.chunks.size * chunkSize
    · simp only [hfc, ↓reduceIte]
      rw [List.getElem?_append_left (by omega)]
      have hdiv_lt : i / chunkSize < l.chunks.size :=
        (Nat.div_lt_iff_lt_mul (by decide : 0 < chunkSize)).mpr hfc
      have hmod_lt : i % chunkSize < chunkSize := Nat.mod_lt i (by decide)
      simp only [Array.getElem?_eq_getElem hdiv_lt]
      have hcsz : l.chunks[i / chunkSize].size = chunkSize := hchunks (i / chunkSize) hdiv_lt
      rw [Array.getElem?_eq_getElem (by omega)]
      have hidx_lt : i < (l.chunks.toList.flatMap Array.toList).length := by omega
      rw [List.getElem?_eq_getElem hidx_lt]
      congr 1
      have hflat : ∀ (cs : List (Array α)) (j : Nat)
          (hsz : ∀ c ∈ cs, c.size = chunkSize)
          (hj : j < (cs.flatMap Array.toList).length),
          (cs.flatMap Array.toList)[j] =
            let k := j / chunkSize
            let r := j % chunkSize
            have hk : k < cs.length := by
              have hlen := flatMap_eq_size_mul hsz
              exact (Nat.div_lt_iff_lt_mul (by decide : 0 < chunkSize)).mpr (by omega)
            have hr : r < (cs[k]).size := by
              have hc := hsz (cs[k]) (List.getElem_mem hk)
              have hr0 := Nat.mod_lt j (by decide : 0 < chunkSize)
              omega
            (cs[k])[r] := by
        intro cs
        induction cs with
        | nil =>
          intro j _ hj
          simp at hj
        | cons c rest ih =>
          intro j hsz hj
          have hc : c.size = chunkSize := hsz c (by simp)
          have hrest : ∀ x ∈ rest, x.size = chunkSize := fun x hx => hsz x (by simp [hx])
          have hcl : c.toList.length = chunkSize := by simpa using hc
          simp only [List.flatMap_cons] at hj ⊢
          by_cases hjc : j < chunkSize
          · have hdiv0 : j / chunkSize = 0 := Nat.div_eq_of_lt hjc
            have hmodj : j % chunkSize = j := Nat.mod_eq_of_lt hjc
            rw [List.getElem_append_left (by omega)]
            simp [hdiv0, hmodj]
          · have hjge : chunkSize ≤ j := Nat.le_of_not_lt hjc
            rw [List.getElem_append_right (by omega)]
            have hj_len : j < c.toList.length + (rest.flatMap Array.toList).length := by
              simpa [List.length_append] using hj
            have hj' : j - c.toList.length < (rest.flatMap Array.toList).length := by omega
            have ih_res := ih (j - c.toList.length) hrest hj'
            have hj_eq : j = (j - chunkSize) + chunkSize := by omega
            have hdiv_s : j / chunkSize = (j - chunkSize) / chunkSize + 1 := by
              have h1 : (j - chunkSize + chunkSize) / chunkSize = (j - chunkSize) / chunkSize + 1 :=
                Nat.add_div_right (j - chunkSize) (by decide)
              rw [← hj_eq] at h1
              exact h1
            have hmod_s : j % chunkSize = (j - chunkSize) % chunkSize := by
              have h1 : (j - chunkSize + chunkSize) % chunkSize = (j - chunkSize) % chunkSize :=
                Nat.add_mod_right (j - chunkSize) chunkSize
              rw [← hj_eq] at h1
              exact h1
            simp only [hcl] at ih_res ⊢
            rw [ih_res]
            simp [hdiv_s, hmod_s]
      exact (hflat l.chunks.toList i hchunks_mem hidx_lt).symm
    · simp only [hfc, ↓reduceIte]
      rw [List.getElem?_append_right (by omega), hlen_chunks]
      exact array_getElem?_eq_toList l.tail (i - l.chunks.size * chunkSize)

theorem at_append_last {l : ChunkLog α} (hwf : l.WellFormed) (x : α) :
    (l.append x).at? l.count = some x := by
  have hwf' := append_wellFormed hwf x
  rw [at?_eq_toList_getElem? hwf', toList_append hwf, ← toList_length hwf]
  simp

theorem at_append_old {l : ChunkLog α} (hwf : l.WellFormed) (x : α) {i : Nat} (hi : i < l.count) :
    (l.append x).at? i = l.at? i := by
  have hwf' := append_wellFormed hwf x
  rw [at?_eq_toList_getElem? hwf', at?_eq_toList_getElem? hwf, toList_append hwf]
  have hlen : i < l.toList.length := by rw [toList_length hwf]; exact hi
  exact List.getElem?_append_left hlen

theorem at_prefix_preserved {l : ChunkLog α} (hwf : l.WellFormed) {n i : Nat}
    (hi : i < n) (hn : n ≤ l.count) :
    (l.prefixLog n).at? i = l.at? i := by
  have hwf' := prefix_wellFormed hwf hn
  rw [at?_eq_toList_getElem? hwf', at?_eq_toList_getElem? hwf, toList_prefix hwf hn]
  exact List.getElem?_take_of_lt hi

end ChunkLog

end DogCore
