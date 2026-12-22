// The check's patch power, driven by commands ("patch ..."): a hook on the camera's up z (lookat_camera_up_z: fmul s17)
// that skips its instruction once (an after patch sees s17 kept), reads sp, the flags and a w register, and calls natives
// from the game's thread (one marked "(the game's threads)" runs, a main-thread one throws); its handle switched off
// (no calls) and on; a word patch with the game's own word; game.call (the game's name hash = gd.hash); game.mem's
// other types; game.shared and game.emit between scripts and to and from a C library (svc_a, svc_b).
const PLACE = 'lookat_camera_up_z'
const NO_ITEM = 'NoSuchItem_hb' as string // a string, not a literal: the typings let any string from a variable pass
const WORD_PLACE = 'fused_name_rule' // nothing else patches it
let want = '' // what the next hook call does: "skip", "threads"
let skipped = Number.NaN // s17 before a skipped call
let offAt = 0

const shared = game.shared('check')
shared.from = 'patch.ts'

const hook = game.patch.hook(
  PLACE,
  ctx => {
    if (want === 'skip') {
      skipped = ctx.s(17)
      ctx.skip()
      const sp = ctx.sp() % 16 === 0 ? 'aligned' : 'odd'
      console.log(
        `patch: skip asked, sp ${sp}, flags ${ctx.flags() >= 0 && ctx.flags() < 16}, w ${ctx.w(20) >= 0}`
      )
    } else if (want === 'threads') {
      const removed = game.pouch.remove(NO_ITEM, 1, 'Sell') // (the game's threads): runs here, takes nothing
      let count = 'ran'
      try {
        game.pouch.count('Item_Enemy_18') // the game's main thread only: throws in a patch
      } catch (e) {
        count = `${e}`.includes("game's thread only") ? 'refused' : `${e}`
      }
      console.log(`patch: in a patch, pouch.remove ${removed}, pouch.count ${count}`)
    }
    want = ''
  },
  { rate: 5000 }
)

game.patch.after(PLACE, ctx => {
  if (!Number.isNaN(skipped)) {
    console.log(`patch: skipped, s17 ${ctx.s(17) === skipped ? 'kept' : 'changed'}`)
    skipped = Number.NaN
  }
})

const word = game.mem.u32(game.sym(WORD_PLACE)) ?? 0
const worded = game.patch.word(WORD_PLACE, word) // its own word: nothing changes

let topLevelCall = 'ran'
try {
  game.call('name_hash', 'i:si', 'Player', 0)
} catch (e) {
  topLevelCall = `${e}`.includes("game's threads only") ? 'refused' : `${e}`
}

game.on('check_ping', data => console.log(`patch: check_ping ${JSON.stringify(data)}`))
game.on('svc_ping', data => console.log(`patch: svc_ping ${data}`))

function memTypes(): string {
  const at = game.sym(WORD_PLACE)
  const u = game.mem.u32(at) ?? -1
  const bytes = game.mem.read(at, 4)
  const fromBytes = bytes
    ? (bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (bytes[3] << 24)) >>> 0
    : -1
  const actor = game.player.actor()
  const name = game.mem.cstr(actor + game.offsets.ACTOR_NAME)
  const nameBytes = game.mem.read(actor + game.offsets.ACTOR_NAME, 8)
  const rewrote = nameBytes ? game.mem.write(actor + game.offsets.ACTOR_NAME, nameBytes) : false // its own bytes
  return `read ${fromBytes === u} i32 ${game.mem.i32(at) === (u | 0)} cstr ${name} write ${rewrote}`
}

game.on('command', line => {
  if (line === 'patch skip' || line === 'patch threads') {
    want = line.slice(6)
  } else if (line === 'patch off') {
    hook.enabled = false
    offAt = hook.calls
    console.log(`patch: off at ${offAt} calls`)
  } else if (line === 'patch calls') {
    console.log(
      `patch: calls while off ${hook.calls - offAt}, enabled ${hook.enabled}, left ${hook.left}`
    )
    hook.enabled = true
  } else if (line === 'patch call') {
    const ours = game.call('name_hash', 'i:si', 'Player', 0)
    const sdk = game.gd.hash('Player')
    console.log(
      `patch: call ${ours === sdk ? 'same' : `${ours} vs ${sdk}`}, at the top level ${topLevelCall}`
    )
  } else if (line === 'patch mem') {
    console.log(
      `patch: mem ${memTypes()}, word patch ${worded}, upstream ${game.upstream('g_vr_cam') > 0}`
    )
  } else if (line === 'patch emit') {
    game.emit('svc_ping', 'from a script')
    game.emit('check_ping', { from: 'patch.ts' })
  }
})
