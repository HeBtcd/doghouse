import DogCore.Log

namespace DogCore

structure LinearSim (State Cmd Data Snapshot : Type) where
  init : Data → State
  step : State → Cmd → Data → State
  serialize : State → Snapshot
  deserialize : Snapshot → State

structure SyncResult (State : Type) where
  ok : Bool
  firstDivergentTick : Option Nat
  direct : State
  deriving Repr, DecidableEq

def seekRange (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (start target : Nat) (acc : S) : S :=
  if h : start < target then
    let acc' := match log.at? start with
      | some cmd => sim.step acc cmd data
      | none => acc
    seekRange sim data log (start + 1) target acc'
  else
    acc
termination_by target - start

def seek (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C) (tick : Nat) : S :=
  seekRange sim data log 0 tick (sim.init data)

private theorem seekRange_add (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (a b c : Nat) (hab : a ≤ b) (hbc : b ≤ c) (acc : S) :
    seekRange sim data log a c acc = seekRange sim data log b c (seekRange sim data log a b acc) := by
  have h : ∀ (d : Nat) (a : Nat) (acc : S), b - a = d → a ≤ b →
      seekRange sim data log a c acc = seekRange sim data log b c (seekRange sim data log a b acc) := by
    intro d
    induction d with
    | zero =>
      intro a acc hba hab'
      have heq : a = b := by omega
      subst heq
      have hself : seekRange sim data log a a acc = acc := by
        rw [seekRange]
        simp only [Nat.lt_irrefl, ↓reduceDIte]
      rw [hself]
    | succ d' ih =>
      intro a acc hba hab'
      have haltb : a < b := by omega
      have haltc : a < c := Nat.lt_of_lt_of_le haltb hbc
      rw [seekRange]
      simp only [haltc, ↓reduceDIte]
      have hstep : seekRange sim data log a b acc =
          seekRange sim data log (a + 1) b
            (match log.at? a with | some cmd => sim.step acc cmd data | none => acc) := by
        rw [seekRange]
        simp only [haltb, ↓reduceDIte]
      rw [hstep]
      exact ih (a + 1) _ (by omega) haltb
  exact h (b - a) a acc rfl hab

private theorem seekRange_eq_foldl_range (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (start target : Nat) (hst : start ≤ target) (acc : S) :
    seekRange sim data log start target acc =
      (List.range (target - start)).foldl
        (fun s k => match log.at? (start + k) with | some c => sim.step s c data | none => s)
        acc := by
  have h : ∀ (d : Nat) (start : Nat) (acc : S), target - start = d → start ≤ target →
      seekRange sim data log start target acc =
        (List.range d).foldl
          (fun s k => match log.at? (start + k) with | some c => sim.step s c data | none => s)
          acc := by
    intro d
    induction d with
    | zero =>
      intro start acc hts hle
      have heq : start = target := by omega
      subst heq
      rw [seekRange]
      simp only [Nat.lt_irrefl, ↓reduceDIte]
      rfl
    | succ d' ih =>
      intro start acc hts hle
      have hlt : start < target := by omega
      rw [seekRange]
      simp only [hlt, ↓reduceDIte]
      rw [List.range_succ_eq_map, List.foldl_cons]
      simp only [Nat.add_zero]
      rw [ih (start + 1) _ (by omega) hlt]
      rw [List.foldl_map]
      congr 1
      funext s k
      simp [Nat.add_assoc, Nat.add_comm 1 k]
  exact h (target - start) start acc rfl hst

theorem seek_eq_foldl_toList {sim : LinearSim S C D Snap} {data : D} {log : ChunkLog C}
    (hwf : log.WellFormed) {tick : Nat} (ht : tick ≤ log.count) :
    seek sim data log tick =
      (log.toList.take tick).foldl (fun s c => sim.step s c data) (sim.init data) := by
  unfold seek
  rw [seekRange_eq_foldl_range sim data log 0 tick (Nat.zero_le _)]
  simp only [Nat.sub_zero, Nat.zero_add]
  have hlen : log.toList.length = log.count := ChunkLog.toList_length hwf
  have hgen : ∀ (xs : List C) (n : Nat) (init : S), n ≤ xs.length →
      (List.range n).foldl
        (fun s k => match xs[k]? with | some c => sim.step s c data | none => s) init =
      (xs.take n).foldl (fun s c => sim.step s c data) init := by
    intro xs n
    induction n with
    | zero =>
      intro init _
      simp
    | succ n' ih =>
      intro init hn
      rw [List.range_succ, List.foldl_append, List.foldl_cons, List.foldl_nil]
      rw [List.take_add_one, List.foldl_append]
      have hn' : n' ≤ xs.length := Nat.le_of_lt hn
      rw [ih init hn']
      have hget : xs[n']? = some xs[n'] := List.getElem?_eq_getElem hn
      simp [hget]
  have hmap : (List.range tick).foldl
      (fun s k => match log.at? k with | some c => sim.step s c data | none => s) (sim.init data) =
      (List.range tick).foldl
      (fun s k => match log.toList[k]? with | some c => sim.step s c data | none => s) (sim.init data) := by
    congr 1
    funext s k
    rw [ChunkLog.at?_eq_toList_getElem? hwf]
  rw [hmap]
  exact hgen log.toList tick (sim.init data) (by omega)

structure CheckpointLog (C Snap : Type) where
  log : ChunkLog C
  stride : Nat
  checkpoints : Array Snap
  deriving Repr

namespace CheckpointLog

def WellFormed (sim : LinearSim S C D Snap) (data : D) (cp : CheckpointLog C Snap) : Prop :=
  cp.log.WellFormed ∧
    0 < cp.stride ∧
    cp.checkpoints.size = cp.log.count / cp.stride + 1 ∧
    ∀ i (hi : i < cp.checkpoints.size),
      i * cp.stride ≤ cp.log.count ∧
      sim.deserialize cp.checkpoints[i] = seek sim data cp.log (i * cp.stride)

def init (sim : LinearSim S C D Snap) (data : D) (stride : Nat) : CheckpointLog C Snap :=
  let s0 := sim.init data
  { log := ChunkLog.empty, stride := if stride == 0 then 64 else stride, checkpoints := #[sim.serialize s0] }

theorem init_wellFormed (sim : LinearSim S C D Snap) (data : D) (stride : Nat)
    (hrt : ∀ s, sim.deserialize (sim.serialize s) = s) :
    (init sim data stride).WellFormed sim data := by
  unfold init WellFormed
  dsimp only
  have hpos : 0 < (if stride == 0 then 64 else stride) := by
    by_cases hz : stride = 0
    · simp [hz]
    · simp [hz]; omega
  refine ⟨ChunkLog.empty_wellFormed, hpos, ?_, ?_⟩
  · simp [ChunkLog.empty]
  · intro i hi
    simp only [Array.size_singleton] at hi
    have hi0 : i = 0 := by omega
    subst hi0
    simp [ChunkLog.empty, seek, seekRange, hrt]

def append (sim : LinearSim S C D Snap) (_data : D) (cp : CheckpointLog C Snap)
    (cmd : C) (currentState : S) : CheckpointLog C Snap :=
  let nextLog := cp.log.append cmd
  let nextCheckpoints :=
    if nextLog.count % cp.stride == 0 then
      cp.checkpoints.push (sim.serialize currentState)
    else
      cp.checkpoints
  { log := nextLog, stride := cp.stride, checkpoints := nextCheckpoints }

theorem append_wellFormed {sim : LinearSim S C D Snap} {data : D} {cp : CheckpointLog C Snap}
    (hwf : cp.WellFormed sim data) (cmd : C)
    (hcur : currentState = seek sim data (cp.log.append cmd) (cp.log.count + 1))
    (hrt : ∀ s, sim.deserialize (sim.serialize s) = s) :
    (cp.append sim data cmd currentState).WellFormed sim data := by
  rcases hwf with ⟨hlog, hstride, hsz, hcp⟩
  unfold append WellFormed
  dsimp only
  have hcnt : (cp.log.append cmd).count = cp.log.count + 1 := ChunkLog.append_count cp.log cmd
  refine ⟨ChunkLog.append_wellFormed hlog cmd, hstride, ?_, ?_⟩
  · split
    · rename_i hmod
      have hmod0 : (cp.log.count + 1) % cp.stride = 0 := by simpa [hcnt] using hmod
      have hdiv_succ : (cp.log.count + 1) / cp.stride = cp.log.count / cp.stride + 1 := by
        have h1 := Nat.div_add_mod cp.log.count cp.stride
        have h2 := Nat.div_add_mod (cp.log.count + 1) cp.stride
        have hlt_r : cp.log.count % cp.stride < cp.stride := Nat.mod_lt _ hstride
        rw [hmod0, Nat.add_zero] at h2
        have hq : cp.stride * (cp.log.count / cp.stride) + cp.log.count % cp.stride + 1 =
            cp.stride * ((cp.log.count + 1) / cp.stride) := by omega
        have hlt_q : cp.log.count / cp.stride < (cp.log.count + 1) / cp.stride := by
          by_cases hle : (cp.log.count + 1) / cp.stride ≤ cp.log.count / cp.stride
          · have : cp.stride * ((cp.log.count + 1) / cp.stride) ≤ cp.stride * (cp.log.count / cp.stride) :=
              Nat.mul_le_mul_left _ hle
            omega
          · exact Nat.lt_of_not_le hle
        have hle_q : (cp.log.count + 1) / cp.stride ≤ cp.log.count / cp.stride + 1 := by
          have : cp.stride * (cp.log.count / cp.stride) + cp.stride * 1 =
              cp.stride * (cp.log.count / cp.stride + 1) := by rw [Nat.mul_add, Nat.mul_one]
          have : cp.stride * ((cp.log.count + 1) / cp.stride) ≤ cp.stride * (cp.log.count / cp.stride + 1) := by omega
          exact Nat.le_of_mul_le_mul_left this hstride
        omega
      simp only [Array.size_push, hsz, hcnt, hdiv_succ]
    · rename_i hmod
      have hmodnz : (cp.log.count + 1) % cp.stride ≠ 0 := by simpa [hcnt] using hmod
      have hdiv_eq : (cp.log.count + 1) / cp.stride = cp.log.count / cp.stride := by
        have h1 := Nat.div_add_mod cp.log.count cp.stride
        have h2 := Nat.div_add_mod (cp.log.count + 1) cp.stride
        have hm1 : cp.log.count % cp.stride < cp.stride := Nat.mod_lt _ hstride
        have hm2 : (cp.log.count + 1) % cp.stride < cp.stride := Nat.mod_lt _ hstride
        have hpos2 : 0 < (cp.log.count + 1) % cp.stride := Nat.pos_of_ne_zero hmodnz
        have hdiv_le : cp.log.count / cp.stride ≤ (cp.log.count + 1) / cp.stride :=
          Nat.div_le_div_right (Nat.le_succ _)
        by_cases hne : cp.log.count / cp.stride = (cp.log.count + 1) / cp.stride
        · exact hne.symm
        · have hdiv_lt : cp.log.count / cp.stride < (cp.log.count + 1) / cp.stride :=
            Nat.lt_of_le_of_ne hdiv_le hne
          have hmul : cp.stride * (cp.log.count / cp.stride + 1) ≤ cp.stride * ((cp.log.count + 1) / cp.stride) :=
            Nat.mul_le_mul_left _ hdiv_lt
          rw [Nat.mul_add, Nat.mul_one] at hmul
          omega
      simp only [hsz, hcnt, hdiv_eq]
  · have hseek_pres : ∀ k, k ≤ cp.log.count →
        seek sim data (cp.log.append cmd) k = seek sim data cp.log k := by
      intro k hk
      rw [seek_eq_foldl_toList (ChunkLog.append_wellFormed hlog cmd) (by rw [ChunkLog.append_count]; omega)]
      rw [seek_eq_foldl_toList hlog hk]
      rw [ChunkLog.toList_append hlog cmd]
      have hlen : k ≤ cp.log.toList.length := by rw [ChunkLog.toList_length hlog]; exact hk
      rw [List.take_append_of_le_length hlen]
    split
    · rename_i hmod
      have hmod0 : (cp.log.count + 1) % cp.stride = 0 := by simpa [hcnt] using hmod
      intro i hi
      simp only [Array.size_push] at hi
      by_cases hlast : i = cp.checkpoints.size
      · subst hlast
        have hmul : cp.checkpoints.size * cp.stride = cp.log.count + 1 := by
          have hdiv := Nat.div_add_mod (cp.log.count + 1) cp.stride
          rw [hmod0, Nat.add_zero] at hdiv
          have hdiv_eq : (cp.log.count + 1) / cp.stride = cp.checkpoints.size := by
            have h1 := Nat.div_add_mod cp.log.count cp.stride
            have hm1 : cp.log.count % cp.stride < cp.stride := Nat.mod_lt _ hstride
            have hdiv_le : cp.log.count / cp.stride ≤ (cp.log.count + 1) / cp.stride :=
              Nat.div_le_div_right (Nat.le_succ _)
            have hdiv_ne : cp.log.count / cp.stride ≠ (cp.log.count + 1) / cp.stride := by
              intro heq
              rw [heq] at h1
              omega
            have hdiv_lt : cp.log.count / cp.stride < (cp.log.count + 1) / cp.stride :=
              Nat.lt_of_le_of_ne hdiv_le hdiv_ne
            have hdiv_le2 : (cp.log.count + 1) / cp.stride ≤ cp.log.count / cp.stride + 1 := by
              have : cp.stride * ((cp.log.count + 1) / cp.stride) ≤ cp.stride * (cp.log.count / cp.stride + 1) := by
                rw [Nat.mul_add, Nat.mul_one]
                omega
              exact Nat.le_of_mul_le_mul_left this hstride
            omega
          rw [← hdiv_eq]
          rw [Nat.mul_comm]
          exact hdiv
        rw [Array.getElem_push_eq, hrt, hcur, hcnt, hmul]
        exact ⟨Nat.le_refl _, rfl⟩
      · have hilt : i < cp.checkpoints.size := Nat.lt_of_le_of_ne (Nat.lt_succ_iff.mp hi) hlast
        obtain ⟨hle, hdes⟩ := hcp i hilt
        rw [Array.getElem_push_lt hilt, hdes, hseek_pres _ hle]
        exact ⟨by omega, rfl⟩
    · intro i hi
      obtain ⟨hle, hdes⟩ := hcp i hi
      rw [hdes, hseek_pres _ hle]
      exact ⟨by omega, rfl⟩

def rewind (cp : CheckpointLog C Snap) (tick : Nat) : CheckpointLog C Snap :=
  let nextLog := cp.log.prefixLog tick
  let keep := tick / cp.stride + 1
  { log := nextLog, stride := cp.stride, checkpoints := cp.checkpoints.extract 0 keep }

theorem rewind_wellFormed {sim : LinearSim S C D Snap} {data : D} {cp : CheckpointLog C Snap}
    (hwf : cp.WellFormed sim data) {tick : Nat} (ht : tick ≤ cp.log.count) :
    (cp.rewind tick).WellFormed sim data := by
  rcases hwf with ⟨hlog, hstride, hsz, hcp⟩
  unfold rewind WellFormed
  dsimp only
  have hlog' := ChunkLog.prefix_wellFormed hlog ht
  have hcnt : (cp.log.prefixLog tick).count = tick := ChunkLog.prefix_count ht
  have hdiv_le : tick / cp.stride + 1 ≤ cp.checkpoints.size := by
    have := Nat.div_le_div_right ht (c := cp.stride)
    omega
  refine ⟨hlog', hstride, ?_, ?_⟩
  · rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero, hcnt]
  · intro i hi
    rw [Array.size_extract, Nat.min_eq_left hdiv_le, Nat.sub_zero] at hi
    have hilt : i < cp.checkpoints.size := Nat.lt_of_lt_of_le hi hdiv_le
    rw [Array.getElem_extract]
    simp only [Nat.zero_add]
    obtain ⟨hle_old, hdes⟩ := hcp i hilt
    have hle_tick : i * cp.stride ≤ tick := by
      have : i ≤ tick / cp.stride := Nat.lt_succ_iff.mp hi
      have hmul := Nat.mul_le_mul_right cp.stride this
      have hdiv := Nat.div_add_mod tick cp.stride
      rw [Nat.mul_comm] at hdiv
      omega
    refine ⟨by omega, ?_⟩
    rw [hdes]
    rw [seek_eq_foldl_toList hlog hle_old]
    rw [seek_eq_foldl_toList hlog' (by omega)]
    rw [ChunkLog.toList_prefix hlog ht, List.take_take, Nat.min_eq_left hle_tick]

def checkpointSeek (sim : LinearSim S C D Snap) (data : D) (cp : CheckpointLog C Snap)
    (tick : Nat) : S :=
  let cpIdx := tick / cp.stride
  let baseTick := cpIdx * cp.stride
  match cp.checkpoints[cpIdx]? with
  | some snap => seekRange sim data cp.log baseTick tick (sim.deserialize snap)
  | none => seek sim data cp.log tick

theorem checkpoint_seek_steps_bounded (stride tick : Nat) (hstride : 0 < stride) :
    tick - (tick / stride) * stride < stride := by
  have hdiv := Nat.div_add_mod tick stride
  have hmod := Nat.mod_lt tick hstride
  rw [Nat.mul_comm] at hdiv
  omega

theorem checkpoint_seek_eq_full_seek {sim : LinearSim S C D Snap} {data : D}
    {cp : CheckpointLog C Snap} (hwf : cp.WellFormed sim data) {tick : Nat}
    (ht : tick ≤ cp.log.count) :
    cp.checkpointSeek sim data tick = seek sim data cp.log tick := by
  rcases hwf with ⟨hlog, hstride, hsz, hcp⟩
  unfold checkpointSeek
  dsimp only
  have hdiv_lt : tick / cp.stride < cp.checkpoints.size := by
    have := Nat.div_le_div_right ht (c := cp.stride)
    omega
  rw [Array.getElem?_eq_getElem hdiv_lt]
  dsimp only
  obtain ⟨_, hdes⟩ := hcp (tick / cp.stride) hdiv_lt
  rw [hdes]
  have hbase_le : (tick / cp.stride) * cp.stride ≤ tick := by
    have hdiv := Nat.div_add_mod tick cp.stride
    rw [Nat.mul_comm] at hdiv
    omega
  unfold seek
  exact (seekRange_add sim data cp.log 0 ((tick / cp.stride) * cp.stride) tick
    (Nat.zero_le _) hbase_le (sim.init data)).symm

end CheckpointLog

private def synctestMidLoop [BEq S] (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (tick count half : Nat) (first second : S) (resumed : Option S) : SyncResult S :=
  if h : tick < count then
    let cmds := log.at? tick
    let first' := match cmds with | some c => sim.step first c data | none => first
    let second' := match cmds with | some c => sim.step second c data | none => second
    let resumed' := resumed.map (fun r => match cmds with | some c => sim.step r c data | none => r)
    let nextTick := tick + 1
    if !(first' == second') then
      { ok := false, firstDivergentTick := some nextTick, direct := first' }
    else if (match resumed' with | some r => !(first' == r) | none => false) then
      { ok := false, firstDivergentTick := some nextTick, direct := first' }
    else
      if nextTick == half then
        let res := sim.deserialize (sim.serialize first')
        if !(first' == res) then
          { ok := false, firstDivergentTick := some nextTick, direct := first' }
        else
          synctestMidLoop sim data log nextTick count half first' second' (some res)
      else
        synctestMidLoop sim data log nextTick count half first' second' resumed'
  else
    { ok := true, firstDivergentTick := none, direct := first }
termination_by count - tick

def synctest [BEq S] (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C) : SyncResult S :=
  let first := sim.init data
  let second := sim.init data
  if !(first == second) then
    { ok := false, firstDivergentTick := some 0, direct := first }
  else
    let count := log.count
    let half := count / 2
    if half == 0 then
      let res := sim.deserialize (sim.serialize first)
      if !(first == res) then
        { ok := false, firstDivergentTick := some 0, direct := first }
      else
        synctestMidLoop sim data log 0 count half first second (some res)
    else
      synctestMidLoop sim data log 0 count half first second none

private theorem synctestMidLoop_sound [BEq S] [LawfulBEq S]
    (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (hrt : ∀ s, sim.deserialize (sim.serialize s) = s)
    (tick count half : Nat) (htc : tick ≤ count) (state : S) (resumed : Option S)
    (hres : ∀ r, resumed = some r → r = state) :
    synctestMidLoop sim data log tick count half state state resumed =
      { ok := true, firstDivergentTick := none, direct := seekRange sim data log tick count state } := by
  have h : ∀ (d : Nat) (tick : Nat) (state : S) (resumed : Option S),
      count - tick = d → tick ≤ count → (∀ r, resumed = some r → r = state) →
      synctestMidLoop sim data log tick count half state state resumed =
        { ok := true, firstDivergentTick := none, direct := seekRange sim data log tick count state } := by
    intro d
    induction d with
    | zero =>
      intro tick state resumed hdt hle hres'
      have heq : tick = count := by omega
      subst heq
      rw [synctestMidLoop]
      simp only [Nat.lt_irrefl, ↓reduceDIte]
      rw [seekRange]
      simp only [Nat.lt_irrefl, ↓reduceDIte]
    | succ d' ih =>
      intro tick state resumed hdt hle hres'
      have hlt : tick < count := by omega
      rw [synctestMidLoop]
      simp only [hlt, ↓reduceDIte]
      rw [seekRange]
      simp only [hlt, ↓reduceDIte]
      let state' := match log.at? tick with | some c => sim.step state c data | none => state
      change (if (!(state' == state')) = true then _
        else if (match resumed.map (fun r => match log.at? tick with | some c => sim.step r c data | none => r) with
          | some r => !(state' == r) | none => false) = true then _
        else if (tick + 1 == half) = true then
          let res := sim.deserialize (sim.serialize state')
          if !(state' == res) then _
          else synctestMidLoop sim data log (tick + 1) count half state' state' (some res)
        else synctestMidLoop sim data log (tick + 1) count half state' state'
          (resumed.map (fun r => match log.at? tick with | some c => sim.step r c data | none => r))) =
        { ok := true, firstDivergentTick := none, direct := seekRange sim data log (tick + 1) count state' }
      have hres_map : ∀ r, resumed.map (fun r0 => match log.at? tick with | some c => sim.step r0 c data | none => r0) = some r → r = state' := by
        intro r hr
        cases resumed with
        | none => simp at hr
        | some r0 =>
          simp only [Option.map_some, Option.some.injEq] at hr
          have hr0 : r0 = state := hres' r0 rfl
          subst hr0
          exact hr.symm
      have hchk1 : (!(state' == state')) = false := by simp
      have hchk2 : (match resumed.map (fun r0 => match log.at? tick with | some c => sim.step r0 c data | none => r0) with | some r => !(state' == r) | none => false) = false := by
        cases hrm : resumed.map (fun r0 => match log.at? tick with | some c => sim.step r0 c data | none => r0) with
        | none => rfl
        | some r =>
          have := hres_map r hrm
          subst this
          simp
      simp only [hchk1, Bool.false_eq_true, ↓reduceIte, hchk2]
      split
      · simp only [hrt state', beq_self_eq_true, Bool.not_true, Bool.false_eq_true, ↓reduceIte]
        exact ih (tick + 1) state' (some state') (by omega) hlt (fun r hr => by simp at hr; exact hr.symm)
      · exact ih (tick + 1) state' _ (by omega) hlt hres_map
  exact h (count - tick) tick state resumed rfl htc hres

theorem synctest_sound [BEq S] [LawfulBEq S]
    (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (hrt : ∀ s, sim.deserialize (sim.serialize s) = s) :
    synctest sim data log =
      { ok := true, firstDivergentTick := none, direct := seek sim data log log.count } := by
  unfold synctest seek
  dsimp only
  simp only [beq_self_eq_true, Bool.not_true, Bool.false_eq_true, ↓reduceIte]
  split
  · simp only [hrt, beq_self_eq_true, Bool.not_true, Bool.false_eq_true, ↓reduceIte]
    exact synctestMidLoop_sound sim data log hrt 0 log.count (log.count / 2) (Nat.zero_le _)
      (sim.init data) (some (sim.init data)) (fun r hr => by simp at hr; exact hr.symm)
  · exact synctestMidLoop_sound sim data log hrt 0 log.count (log.count / 2) (Nat.zero_le _)
      (sim.init data) none (fun r hr => by simp at hr)

private def synctestStrideLoop [BEq S] (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (tick count stride : Nat) (first second resumed : S) : SyncResult S :=
  if h : tick < count then
    let cmds := log.at? tick
    let first' := match cmds with | some c => sim.step first c data | none => first
    let second' := match cmds with | some c => sim.step second c data | none => second
    let resumed' := match cmds with | some c => sim.step resumed c data | none => resumed
    let nextTick := tick + 1
    if !(first' == second') || !(first' == resumed') then
      { ok := false, firstDivergentTick := some nextTick, direct := first' }
    else if nextTick < count && nextTick % stride == 0 then
      let res := sim.deserialize (sim.serialize first')
      if !(first' == res) then
        { ok := false, firstDivergentTick := some nextTick, direct := first' }
      else
        synctestStrideLoop sim data log nextTick count stride first' second' res
    else
      synctestStrideLoop sim data log nextTick count stride first' second' resumed'
  else
    { ok := true, firstDivergentTick := none, direct := first }
termination_by count - tick

def synctestStride [BEq S] (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C)
    (stride : Nat) : SyncResult S :=
  let s0 := sim.init data
  let res0 := sim.deserialize (sim.serialize s0)
  if !(s0 == res0) then
    { ok := false, firstDivergentTick := some 0, direct := s0 }
  else
    synctestStrideLoop sim data log 0 log.count (if stride == 0 then 1 else stride) s0 s0 res0

theorem synctestStride_sound [BEq S] [LawfulBEq S]
    (sim : LinearSim S C D Snap) (data : D) (log : ChunkLog C) (stride : Nat)
    (hrt : ∀ s, sim.deserialize (sim.serialize s) = s) :
    synctestStride sim data log stride =
      { ok := true, firstDivergentTick := none, direct := seek sim data log log.count } := by
  unfold synctestStride seek
  dsimp only
  simp only [hrt, beq_self_eq_true, Bool.not_true, Bool.false_eq_true, ↓reduceIte]
  have hloop : ∀ (d : Nat) (tick : Nat) (state : S),
      log.count - tick = d → tick ≤ log.count →
      synctestStrideLoop sim data log tick log.count (if stride == 0 then 1 else stride) state state state =
        { ok := true, firstDivergentTick := none, direct := seekRange sim data log tick log.count state } := by
    intro d
    induction d with
    | zero =>
      intro tick state hdt _
      have heq : tick = log.count := by omega
      subst heq
      rw [synctestStrideLoop]
      simp only [Nat.lt_irrefl, ↓reduceDIte]
      rw [seekRange]
      simp only [Nat.lt_irrefl, ↓reduceDIte]
    | succ d' ih =>
      intro tick state hdt _
      have hlt : tick < log.count := by omega
      rw [synctestStrideLoop]
      simp only [hlt, ↓reduceDIte]
      rw [seekRange]
      simp only [hlt, ↓reduceDIte]
      let state' := match log.at? tick with | some c => sim.step state c data | none => state
      change (if (!(state' == state') || !(state' == state')) = true then _
        else if (decide (tick + 1 < log.count) && (tick + 1) % (if stride == 0 then 1 else stride) == 0) = true then
          let res := sim.deserialize (sim.serialize state')
          if !(state' == res) then _
          else synctestStrideLoop sim data log (tick + 1) log.count (if stride == 0 then 1 else stride) state' state' res
        else synctestStrideLoop sim data log (tick + 1) log.count (if stride == 0 then 1 else stride) state' state' state') =
        { ok := true, firstDivergentTick := none, direct := seekRange sim data log (tick + 1) log.count state' }
      simp only [beq_self_eq_true, Bool.not_true, Bool.or_self, Bool.false_eq_true, ↓reduceIte]
      by_cases hcp : (decide (tick + 1 < log.count) && (tick + 1) % (if stride == 0 then 1 else stride) == 0) = true
      · simp only [hcp, ↓reduceIte, hrt state', beq_self_eq_true, Bool.not_true, Bool.false_eq_true]
        exact ih (tick + 1) state' (by omega) hlt
      · simp only [hcp, Bool.false_eq_true, ↓reduceIte]
        exact ih (tick + 1) state' (by omega) hlt
  exact hloop log.count 0 (sim.init data) (Nat.sub_zero _) (Nat.zero_le _)

end DogCore
