// The check's low-level API: an after patch where the game has just computed the camera's up y and z (s16, s17;
// lookat_camera_up_z: fmul s17), the registers read and written back as they were, then the values the game stored
// from them read from memory through game.offsets; a fault-safe read and write; timers; a switch of its own.
const on = game.switch("The check's low-level script")
let up: number[] = [] // s16, s17 as the after patch read them
let frames = 0
let shown = 0 // the camera's checks logged (the first three)
let was: boolean | undefined // the switch as last logged

game.patch.after('lookat_camera_up_z', ctx => {
  up = [ctx.s(16), ctx.s(17)]
  ctx.setS(17, up[1]) // a scalar result: the rest of the register is 0 already
})

game.patch.hook('lookat_camera_update_site', ctx => {
  if (up.length && shown < 3) {
    shown++
    const at = ctx.x(20) + game.offsets.CAMERA_UP + 4 // up y, then z
    const stored = [game.mem.f32(at), game.mem.f32(at + 4)]
    const word = game.mem.u32(at + 4)
    const back = word === undefined ? undefined : game.mem.set_u32(at + 4, word)
    console.log(`lowlevel: s16 s17 ${up.join(' ')} stored ${stored.join(' ')} written back ${back}`)
    up = []
  }
})

game.on('frame', () => {
  frames++
  if (frames === 300) {
    console.log(`lowlevel: unmapped read ${game.mem.u64(8)} write ${game.mem.set_u64(8, 1)}`)
    const t0 = Date.now()
    game.after(250, () => console.log(`lowlevel: timer after ${Date.now() - t0} ms`))
    game.cancel(game.after(100, () => console.log('lowlevel: a cancelled timer ran')))
  }
  if (on() !== was) {
    was = on()
    console.log(`lowlevel: switch ${was}`) // each change, the frame it shows
  }
})
