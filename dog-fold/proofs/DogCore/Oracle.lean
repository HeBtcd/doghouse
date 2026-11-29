import DogCore.Log
import DogCore.Reconciler
import DogCore.Synctest

namespace DogCore.Oracle

private def escapeJsonStr (s : String) : String :=
  s.foldl (fun acc c =>
    match c with
    | '"' => acc ++ "\\\""
    | '\\' => acc ++ "\\\\"
    | '\n' => acc ++ "\\n"
    | '\r' => acc ++ "\\r"
    | '\t' => acc ++ "\\t"
    | _ => acc.push c) ""

private def jsonStr (s : String) : String :=
  "\"" ++ escapeJsonStr s ++ "\""

private def jsonBool (b : Bool) : String :=
  if b then "true" else "false"

private def jsonIntList (xs : List Int) : String :=
  "[" ++ String.intercalate "," (xs.map toString) ++ "]"

private def slotStateStr : SlotState → String
  | .loading => "Loading"
  | .ready => "Ready"
  | .releasing => "Releasing"

private def slotPayloadHandle? : SlotPayload Nat Nat → Option Nat
  | .loading h => some h
  | _ => none

private def slotPayloadInst? : SlotPayload Nat Nat → Option Nat
  | .ready i => some i
  | .releasing i => some i
  | _ => none

private def jsonSlot (sl : ReconcileSlot String String Nat Nat) : String :=
  let hStr := match slotPayloadHandle? sl.payload with | some h => toString h | none => "0"
  let iStr := match slotPayloadInst? sl.payload with | some i => toString i | none => "0"
  "{\"key\":" ++ jsonStr sl.key ++
  ",\"asset\":" ++ jsonStr sl.asset ++
  ",\"state\":" ++ jsonStr (slotStateStr sl.payload.state) ++
  ",\"handle\":" ++ hStr ++
  ",\"instance\":" ++ iStr ++ "}"

private def sortSlots (xs : List (String × ReconcileSlot String String Nat Nat)) :
    List (ReconcileSlot String String Nat Nat) :=
  let arr := xs.map Prod.snd |>.toArray
  (arr.qsort (fun a b => a.key < b.key)).toList

private def jsonEffect : ReconcileEffect String Nat Nat → String
  | .cancelLoad h => "{\"kind\":\"cancelLoad\",\"handle\":" ++ toString h ++ "}"
  | .returnToPool a i => "{\"kind\":\"returnToPool\",\"asset\":" ++ jsonStr a ++ ",\"instance\":" ++ toString i ++ "}"

private def jsonReconcilerSnapshot (stepIdx : Nat) (opName : String)
    (r : ReconcilerState String String Nat Nat)
    (effs : List (ReconcileEffect String Nat Nat))
    (opResult : Option Bool := none) : String :=
  let resField := match opResult with
    | some b => ",\"ok\":" ++ jsonBool b
    | none => ""
  let slotsJson := "[" ++ String.intercalate "," ((sortSlots r.slots).map jsonSlot) ++ "]"
  let effsJson := "[" ++ String.intercalate "," (effs.map jsonEffect) ++ "]"
  "{\"step\":" ++ toString stepIdx ++
  ",\"op\":" ++ jsonStr opName ++
  resField ++
  ",\"pendingLoads\":" ++ toString r.pendingLoads ++
  ",\"readyCount\":" ++ toString r.readyCount ++
  ",\"releasingCount\":" ++ toString r.releasingCount ++
  ",\"isCaptureReady\":" ++ jsonBool r.isCaptureReady ++
  ",\"slotCount\":" ++ toString r.slots.length ++
  ",\"slots\":" ++ slotsJson ++
  ",\"effects\":" ++ effsJson ++ "}"

private def buildSampleLog (n : Nat) : ChunkLog (List Int) :=
  (List.range n).foldl (fun l t =>
    let batch : List Int :=
      if t % 3 == 0 then []
      else [Int.ofNat t, Int.ofNat (t % 7) - 3]
    l.append batch) ChunkLog.empty

private def probeLogTicks (l : ChunkLog (List Int)) (ticks : List Nat) : String :=
  let items := ticks.map (fun t =>
    let val := match l.at? t with
      | some xs => jsonIntList xs
      | none => "null"
    "{\"tick\":" ++ toString t ++ ",\"commands\":" ++ val ++ "}")
  "{\"count\":" ++ toString l.count ++
  ",\"chunks\":" ++ toString l.chunks.size ++
  ",\"tailSize\":" ++ toString l.tail.size ++
  ",\"probes\":[" ++ String.intercalate "," items ++ "]}"

private def buildLogTraceJson : String :=
  let l0 := buildSampleLog 135
  let l129 := l0.prefixLog 129
  let l65 := l0.prefixLog 65
  let l64 := l0.prefixLog 64
  let l0p := l0.prefixLog 0
  let ticks := [0, 1, 63, 64, 65, 127, 128, 129, 134, 135]
  "{\"full\":" ++ probeLogTicks l0 ticks ++
  ",\"prefix129\":" ++ probeLogTicks l129 [0, 63, 64, 65, 127, 128, 129] ++
  ",\"prefix65\":" ++ probeLogTicks l65 [0, 63, 64, 65] ++
  ",\"prefix64\":" ++ probeLogTicks l64 [0, 63, 64] ++
  ",\"prefix0\":" ++ probeLogTicks l0p [0] ++ "}"

private def poolPop (pool : List (String × List Nat)) (asset : String) :
    Option Nat × List (String × List Nat) :=
  match assocLookup pool asset with
  | some (x :: rest) => (some x, assocInsert pool asset rest)
  | _ => (none, pool)

private def poolPush (pool : List (String × List Nat)) (asset : String) (inst : Nat) :
    List (String × List Nat) :=
  let cur := (assocLookup pool asset).getD []
  assocInsert pool asset (inst :: cur)

private def poolPushEffects (pool : List (String × List Nat))
    (effs : List (ReconcileEffect String Nat Nat)) : List (String × List Nat) :=
  effs.foldl (fun p e =>
    match e with
    | .returnToPool a i => poolPush p a i
    | .cancelLoad _ => p) pool

private def handleForAsset : String → Nat → Nat
  | "HeroV1", _ => 101
  | "ShieldFx", _ => 102
  | "HeroV2", _ => 103
  | "TurretMesh", _ => 104
  | "HeroV3", _ => 105
  | _, n => 200 + n

private def buildReconcilerTraceJson : String :=
  let r0 : ReconcilerState String String Nat Nat := ReconcilerState.empty true
  let pool0 : List (String × List Nat) := []
  let mkOps (pool : List (String × List Nat)) (baseH : Nat) : ReconcileOps String String Nat Nat :=
    { startLoad := fun _ asset => (handleForAsset asset baseH, .none)
      tryAcquireFromPool := fun asset => (poolPop pool asset).1 }
  let applyPoolConsume (rPrev rNext : ReconcilerState String String Nat Nat)
      (pool : List (String × List Nat)) (desired : List (DesiredAsset String String)) :
      List (String × List Nat) :=
    desired.foldl (fun p d =>
      match rPrev.tryGetSlot d.key, rNext.tryGetSlot d.key with
      | none, some sl =>
        match sl.payload with
        | .ready _ => (poolPop p d.asset).2
        | _ => p
      | _, _ => p) pool
  let d1 := [⟨"hero", "HeroV1"⟩]
  let (r1, e1) := r0.reconcile d1 (mkOps pool0 1)
  let pool1 := poolPushEffects pool0 e1 |> fun p => applyPoolConsume r0 r1 p d1
  let d2 := [⟨"hero", "HeroV1"⟩, ⟨"shield", "ShieldFx"⟩]
  let (r2, e2) := r1.reconcile d2 (mkOps pool1 2)
  let pool2 := poolPushEffects pool1 e2 |> fun p => applyPoolConsume r1 r2 p d2
  let (r3, ok3, ret3) := r2.completeLoad 101 1
  let e3 := match ret3 with | some (a, i) => [ReconcileEffect.returnToPool a i] | none => []
  let (r4, ok4, ret4) := r3.completeLoad 102 2
  let e4 := match ret4 with | some (a, i) => [ReconcileEffect.returnToPool a i] | none => []
  let d5 := [⟨"hero", "HeroV2"⟩, ⟨"shield", "ShieldFx"⟩, ⟨"turret", "TurretMesh"⟩]
  let (r5, e5) := r4.reconcile d5 (mkOps pool2 5)
  let pool5 := poolPushEffects pool2 e5 |> fun p => applyPoolConsume r4 r5 p d5
  let d6 := [⟨"hero", "HeroV1"⟩]
  let (r6, e6) := r5.reconcile d6 (mkOps pool5 6)
  let pool6 := poolPushEffects pool5 e6 |> fun p => applyPoolConsume r5 r6 p d6
  let (r7, ok7, ret7) := r6.completeLoad 103 3
  let e7 := match ret7 with | some (a, i) => [ReconcileEffect.returnToPool a i] | none => []
  let pool7 := poolPushEffects pool6 e7
  let (r8, ok8, ret8) := r7.completeLoad 104 4
  let e8 := match ret8 with | some (a, i) => [ReconcileEffect.returnToPool a i] | none => []
  let pool8 := poolPushEffects pool7 e8
  let d9 := [⟨"hero", "HeroV1"⟩, ⟨"shield", "ShieldFx"⟩]
  let (r9, e9) := r8.reconcile d9 (mkOps pool8 9)
  let pool9 := poolPushEffects pool8 e9 |> fun p => applyPoolConsume r8 r9 p d9
  let d10 := [⟨"hero", "HeroV3"⟩, ⟨"turret", "TurretMesh"⟩]
  let (r10, e10) := r9.reconcile d10 (mkOps pool9 10)
  let pool10 := poolPushEffects pool9 e10 |> fun p => applyPoolConsume r9 r10 p d10
  let (r11, ok11) := r10.failLoad 105
  let (r12, flushedCnt, flushedItems) := r11.flushReleases
  let e12 := flushedItems.map (fun (a, i) => ReconcileEffect.returnToPool a i)
  let (r13, e13) := r12.clear (mkOps pool10 13)
  let syncOps : ReconcileOps String String Nat Nat :=
    { startLoad := fun key _ =>
        if key == "hero" then (501, .complete 501 901)
        else (502, .fail 502)
      tryAcquireFromPool := fun _ => none }
  let sr0 : ReconcilerState String String Nat Nat := ReconcilerState.empty false
  let (sr1, se1) := sr0.reconcile [⟨"hero", "HeroV1"⟩] syncOps
  let (sr2, se2) := sr1.reconcile [⟨"hero", "HeroV1"⟩, ⟨"shield", "ShieldFx"⟩] syncOps
  let steps :=
    [ jsonReconcilerSnapshot 1 "reconcile_hero_v1" r1 e1
    , jsonReconcilerSnapshot 2 "reconcile_add_shield" r2 e2
    , jsonReconcilerSnapshot 3 "complete_load_101" r3 e3 (some ok3)
    , jsonReconcilerSnapshot 4 "complete_load_102" r4 e4 (some ok4)
    , jsonReconcilerSnapshot 5 "reconcile_swap_hero_v2_add_turret" r5 e5
    , jsonReconcilerSnapshot 6 "reconcile_seek_back_hero_v1" r6 e6
    , jsonReconcilerSnapshot 7 "late_complete_cancelled_103" r7 e7 (some ok7)
    , jsonReconcilerSnapshot 8 "late_complete_cancelled_104" r8 e8 (some ok8)
    , jsonReconcilerSnapshot 9 "reconcile_revive_shield" r9 e9
    , jsonReconcilerSnapshot 10 "reconcile_swap_hero_v3_reuse_turret" r10 e10
    , jsonReconcilerSnapshot 11 "fail_load_105" r11 [] (some ok11)
    , jsonReconcilerSnapshot 12 ("flush_releases_" ++ toString flushedCnt) r12 e12
    , jsonReconcilerSnapshot 13 "clear" r13 e13
    , jsonReconcilerSnapshot 14 "sync_complete_in_startLoad" sr1 se1
    , jsonReconcilerSnapshot 15 "sync_fail_in_startLoad" sr2 se2
    ]
  "[" ++ String.intercalate "," steps ++ "]"

structure DemoState where
  tick : Nat
  x : Int
  hp : Int
  deriving BEq, Repr

private def demoSim : LinearSim DemoState (List Int) Int DemoState :=
  { init := fun d => { tick := 0, x := 0, hp := d }
    step := fun s cmds _ =>
      let dx := cmds.foldl (· + ·) 0
      let nextHp := if s.tick % 5 == 0 then s.hp - 1 else s.hp
      { tick := s.tick + 1, x := s.x + dx, hp := nextHp }
    serialize := id
    deserialize := id }

private def jsonDemoState (s : DemoState) : String :=
  "{\"tick\":" ++ toString s.tick ++
  ",\"x\":" ++ toString s.x ++
  ",\"hp\":" ++ toString s.hp ++ "}"

private def buildSynctestTraceJson : String :=
  let log := buildSampleLog 200
  let cp0 := CheckpointLog.init demoSim 100 64
  let (cpFinal, _) := (List.range 200).foldl (fun (acc, st) t =>
    let cmds := (log.at? t).getD []
    let st' := demoSim.step st cmds 100
    (acc.append demoSim 100 cmds st', st')) (cp0, demoSim.init 100)
  let syncMid := synctest demoSim 100 log
  let syncStrided := synctestStride demoSim 100 log 16
  let full137 := seek demoSim 100 log 137
  let cp137 := cpFinal.checkpointSeek demoSim 100 137
  let rewound := cpFinal.rewind 70
  let full70 := seek demoSim 100 log 70
  let cp70 := rewound.checkpointSeek demoSim 100 70
  "{\"syncMidOk\":" ++ jsonBool syncMid.ok ++
  ",\"syncStridedOk\":" ++ jsonBool syncStrided.ok ++
  ",\"direct200\":" ++ jsonDemoState syncMid.direct ++
  ",\"seek137\":" ++ jsonDemoState full137 ++
  ",\"checkpointSeek137Match\":" ++ jsonBool (full137 == cp137) ++
  ",\"seek70\":" ++ jsonDemoState full70 ++
  ",\"rewindCheckpointSeek70Match\":" ++ jsonBool (full70 == cp70) ++ "}"

def emitOracleJson : String :=
  "{\"schema\":\"dog-core-oracle-v1\"" ++
  ",\"chunkSize\":" ++ toString DogCore.chunkSize ++
  ",\"logTrace\":" ++ buildLogTraceJson ++
  ",\"reconcilerTrace\":" ++ buildReconcilerTraceJson ++
  ",\"synctestTrace\":" ++ buildSynctestTraceJson ++ "}"

end DogCore.Oracle

def main : IO Unit :=
  IO.println DogCore.Oracle.emitOracleJson
