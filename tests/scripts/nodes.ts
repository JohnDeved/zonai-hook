// The check's nodes as calls (game.query, game.execute, game.seq, game.node, game.trigger, game.hold), driven by
// "nodes check": typed outputs
// (Pos as [x, y, z], where game.player.pos says), an enum input by its member's name, a string in (with spaces) and out,
// game.node by the full name, an Execute node's then, and the refusals thrown: no such node, an input it lacks, a value
// of another type, a class the invoker cannot build (none of them typed: cast here on purpose); a Query spelt
// otherwise, a Trigger adding to a flag (read a frame on, then taken back), a Hold reading the time held till stopped,
// and a Hold run once refused.
const ITEM = 'Item_Enemy_18'
const untyped = game.query as unknown as Record<string, (params?: object) => unknown>

const thrown = (f: () => unknown): string => {
  try {
    f()
    return 'none'
  } catch (e) {
    return e instanceof Error ? e.message : String(e)
  }
}

function check(): void {
  const here = game.query.GetResidentPlayerPos()
  const pos = game.player.pos()
  const near = pos !== undefined && here.Pos.every((v, i) => Math.abs(v - pos[i]) < 1)
  console.log(
    `nodes: pos ${Array.isArray(here.Pos)} near ${near} valid ${here.IsValid} ok ${here.ok}`
  )
  const verb = game.query.BSAGetActionVerbID({ ActionVerb: 'Run' })
  const named = game.query.ActorNameFromActorFileName({ ActorFileName: 'Weapon_Bow_001' })
  const spaced = game.query.ActorNameFromActorFileName({ ActorFileName: 'No Such Actor' }) // one string, spaces in it
  const count = game.node('QueryGetPouchContentNumByActorName', { ActorName: ITEM })
  const seq = game.seq.query.GetCameraFocusActorInfo()
  console.log(
    `nodes: enum ${verb.ID}, string "${named.ActorName}", spaced "${spaced.ActorName}" ${spaced.ok}, ` +
      `node ${count.Num === game.pouch.count(ITEM)} ${count.ok}, seq ${seq.ok}`
  )
  console.log(`nodes: no such: ${thrown(() => untyped.NoSuchThing())}`)
  console.log(`nodes: no input: ${thrown(() => untyped.BSAGetActionVerbID({ Nope: 1 }))}`)
  console.log(
    `nodes: wrong type: ${thrown(() => untyped.BSAGetActionVerbID({ ActionVerb: [1, 2] }))}`
  )
  console.log(
    `nodes: no member: ${thrown(() => untyped.BSAGetActionVerbID({ ActionVerb: 'NoSuchVerb' }))}`
  )
  console.log(`nodes: refused: ${thrown(() => untyped.BancGetCurrentNormalizedBancName())}`)
  game.execute.CctWaitUntilLanding({}, 'player').then(s => console.log(`nodes: then ${s.state}`))
  kinds()
}

function kinds(): void {
  const dir = game.query.MathVector3fGetDirection({ Base: [0, 0, 1], Target: [1, 0, 0] })
  const was = game.data.DemonStatue_MeetCount
  const added = game.trigger.GameDataAddInt({
    GameDataNameInt: 'DemonStatue_MeetCount',
    AddValue: 3,
  })
  const clock = game.hold.WmGetDateTime()
  const once = thrown(() => game.node('HoldWmGetDateTime' as never))
  console.log(
    `nodes: misspelt query ${dir.ok} ${dir.Result.toFixed(2)}, trigger ${added.ok}, hold once: ${once}`
  )
  game.after(200, () => {
    const more = game.data.DemonStatue_MeetCount - was
    game.trigger.GameDataAddInt({ GameDataNameInt: 'DemonStatue_MeetCount', AddValue: -3 })
    const { Hour, Min } = clock.outputs
    console.log(
      `nodes: trigger added ${more}, hold ${clock.state} ${Hour}:${Min}, stopped ${clock.stop()}`
    )
  })
}

game.on('command', line => {
  if (line === 'nodes check') {
    check()
  }
})
