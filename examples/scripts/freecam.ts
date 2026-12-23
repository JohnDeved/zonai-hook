// mods/freecam.c as a script: the free camera. Switch the C one ("freecam") off first: both on, key 0 flies both.
// A hook on the look-at camera update (lookat_camera_update_site; x19 the controller, x20 the camera) drives the
// gameplay camera (upstream's g_vr_cam + 8) while it flies: the eye and a point ahead into the hook's registers and
// the camera (game.mem, game.offsets), the field of view into the controller. The controller is the script's while it
// flies (game.pad.take). Key 0, a touchpad tap (each when the game has it free) and the command "freecam script"
// toggle it. A menu keeps the controller: no take-off while the world stands (no gameplay camera update for a few
// frames: the pause menu, the map, a load) or the pause menu's item pages are up (the SDK's menu_open); only the
// camera's hook takes it, in a running world, and a frame gives it back once a menu comes while it flies (the camera
// held, the buttons held as it is taken back left out till let go). The flight lives in game.keep: the scripts
// installed again keep it flying; unloaded, it lands first.
// The minimap follows the camera (a prefix returning the camera's place) and the world streams in around it (a hook
// and an after around the call world_stream_call, on its stack); each with a switch. Its values are the C mod's.
//   Left stick: move; right stick: look; R / X up, L / left stick down; B held: boost; ZR / ZL (or the analog
//   triggers): faster / slower; d-pad up / down: x1.5; left / right: zoom; A: speed and zoom back; + : land.

const VR_CAM_GAMEPLAY = 8 // zonai.h's ZN_VR_CAM_GAMEPLAY: the gameplay camera's pointer, at upstream's g_vr_cam + 8
const DEAD = 0.08 // the sticks' dead zone
const FOV = 0.872665 // a field of view when the game's cannot be read
const STAND_FRAMES = 4 // frames without a gameplay camera update, and STAND_MS: the world stands (a menu, the map)
const STAND_MS = 150
const { CAMERA_EYE_AT, CAMERA_EYE_AT_D, CAMERA_UP, CONTROLLER_FOV, WORLD_STREAM_CENTRE } =
  game.offsets
const B = game.buttons

const on = game.switch("Free camera (the script's)")
const onMap = game.switch('Minimap follows the camera', 'map')
const onWorld = game.switch('World loads around the camera', 'world')
const startSpeed = game.value('speed', 'Start speed (m/s; A resets to it)', 1, 100, 12)
const boost = game.value('boost', 'Boost while B is held (x)', 1, 20, 5)
const lookSpeed = game.value('look', 'Look speed', 0.5, 5, 1.92)

// the flight, kept across the scripts' installs
const fc = game.keep('freecam', {
  want: false,
  active: false,
  restoring: false,
  restoreUntil: 0,
  pos: [0, 0, 0] as Vec3,
  vel: [0, 0, 0] as Vec3,
  yaw: 0,
  pitch: 0,
  yawRate: 0,
  pitchRate: 0,
  speed: 0,
  fineHeld: 0,
  fov: FOV,
  gameFov: FOV,
  writtenFov: 0,
  since: 0,
  calls: 0,
  reported: false,
  followed: 0, // the minimap's asks answered, the world's calls moved: this flight's
  streamed: 0,
})
let last = 0 // the last update's time (ms)
let padAt = 0 // when the game last read the controller, and for how long since (s): a stale one is at rest
let staleFor = 0

// ---- whose the controller is: the camera's only while it flies in a running world, outside the menus ----
let frames = 0 // the frames seen ("frame"); the gameplay camera's last update: its frame, its time
let seenFrame = 0
let seenAt = Date.now()
let menuUp = false // the SDK's menu_open, till its menu_close
let taken = false // the scripts' take (it ends when they install again)
let quietAt: number | null = null // a new take: the controller's read time then, till the game reads it again
let quiet = 0 // the buttons held at that read, left out till let go

// why the controller is not the camera's now ("": it is); world: its standing too (the camera's hook knows it runs)
function notOurs(world: boolean): string {
  if (menuUp) return 'the pause menu is up'
  const stands = frames - seenFrame >= STAND_FRAMES && Date.now() - seenAt >= STAND_MS
  return world && stands ? 'no gameplay camera update (a menu, the map, a load)' : ''
}

// the controller taken (want) or given back: true when that changed the take
function take(want: boolean): boolean {
  if (taken === want) return false
  taken = want
  game.pad.take(want)
  if (want) quietAt = game.pad.read().at // presses from before the take left out
  return true
}

// once a frame: the controller given back once it is not the camera's (landed, the world standing, a menu). This one
// has to be a frame handler: the world standing is that the camera's hook does not come any more, which nothing tells,
// and it is counted in frames (a slow frame alone is no menu); it runs while the hook does not, so that a menu never
// waits for its controller. It asks no switch
game.on('frame', () => {
  frames++
  const why = fc.want ? notOurs(true) : 'landed'
  if (taken && why && take(false) && fc.want) console.log(`the controller back to the game: ${why}`)
})
game.on('menu_open', () => {
  menuUp = true
})
game.on('menu_close', () => {
  menuUp = false
})

// ---- flying or not: landing gives the controller back at once; taking it is the camera's hook's ----
function fly(want: boolean): void {
  fc.want = want
  if (!want) take(false)
}
// switched off while it flies, itself or Scripts above it: back to Link, the controller at once
on.onChange(is => {
  if (!is && fc.want) fly(false)
})

// landing always; no take-off while the controller is not the camera's to have (a menu: it stays the menu's)
function toggle(): void {
  const why = fc.want ? '' : notOurs(true)
  if (why) {
    console.log(`no take-off: ${why}`)
    game.note(`Free camera (script): not now, ${why}`)
    return
  }
  if (fc.want || on()) {
    fly(!fc.want)
  }
}

game.on('key', code => {
  if (code === game.keys.DIGIT_0 && game.input.free('key0')) {
    toggle()
  }
})
game.on('tick', pads => {
  if (pads.some(p => p.touchpad === 1) && game.input.free('touchpad')) {
    toggle()
  }
})
game.on('command', line => {
  if (line === 'freecam script') {
    toggle()
  }
})
// unloaded: back to Link first (asked again while it lands); installed again: it flies on (game.keep)
game.on('stop', unloading => {
  if (unloading) {
    fly(false)
  }
  return !unloading || (!fc.active && !fc.restoring)
})

// ---- the camera ----
interface Input {
  lx: number
  ly: number
  rx: number
  ry: number
  held: number
  pressed: number
  lt: number
  rt: number
}

const REST: Input = { lx: 0, ly: 0, rx: 0, ry: 0, held: 0, pressed: 0, lt: 0, rt: 0 }

// the taken controller; a new take's: nothing till the game reads it again, then the buttons held at that read left
// out till let go (a menu closed with Plus: no landing)
function readInput(dt: number): Input {
  const p = game.pad.read()
  staleFor = p.at === padAt ? staleFor + dt : 0
  padAt = p.at
  let { pressed } = p
  if (quietAt !== null) {
    if (p.at === quietAt) return REST
    quiet = p.held
    quietAt = null
    pressed = 0
  }
  quiet &= p.held
  const fresh = staleFor < 0.25
  const axis = (v: number): number => (fresh ? game.vec.axis(v, DEAD) : 0)
  return {
    lx: axis(p.lx),
    ly: axis(p.ly),
    rx: axis(p.rx),
    ry: axis(p.ry),
    held: fresh ? p.held & ~quiet : 0,
    pressed: pressed & ~quiet,
    lt: fresh ? p.lt : 0,
    rt: fresh ? p.rt : 0,
  }
}

// the camera's hook while it flies (the world runs): the controller taken while it is the camera's, else given back
// (the camera held where it is); true: the camera's
function claim(): boolean {
  const why = notOurs(false)
  if (take(!why)) {
    if (why) console.log(`the controller back to the game: ${why}`)
    else if (fc.active) console.log('the controller taken back')
  }
  return !why
}

const where = (): Vec3 => [fc.pos[0], fc.pos[1], fc.pos[2]]
const fmt = (v: Vec3): string => v.map(x => x.toFixed(1)).join(' ')

// not flying: the moment it lets go, back to the game's camera; the game's field of view back for half a second
function land(fovAt: number, now: number): void {
  if (fc.active) {
    fc.active = false
    fc.restoring = true
    fc.restoreUntil = now + 500
    console.log(
      `off at ${fmt(fc.pos)} (the minimap followed ${fc.followed} times, the world streamed ${fc.streamed})`
    )
  }
  if (fc.restoring && now < fc.restoreUntil) {
    if (game.mem.f32(fovAt) === fc.writtenFov) {
      game.mem.set_f32(fovAt, fc.gameFov)
    }
  } else {
    fc.restoring = false
  }
}

// taking over from the game's camera as it is this frame: false while it has no direction (next frame)
function takeOver(ctx: PatchContext, fovAt: number, now: number): boolean {
  const eye: Vec3 = [ctx.d(1), ctx.d(2), ctx.d(0)] // the hook's d0-d5: the eye and its target, in this order
  const ahead = game.vec.sub([ctx.d(3), ctx.d(4), ctx.d(5)], eye)
  const l = game.vec.len(ahead)
  if (!(l > 1e-6) || !Number.isFinite(l)) {
    return false
  }
  ;[fc.yaw, fc.pitch] = game.vec.yawPitch(ahead)
  fc.pos = eye
  fc.vel = [0, 0, 0]
  fc.yawRate = 0
  fc.pitchRate = 0
  const nowFov = game.mem.f32(fovAt) ?? 0
  if (!(fc.restoring && nowFov === fc.writtenFov)) {
    fc.gameFov = nowFov
  }
  if (!(fc.gameFov > 0.05 && fc.gameFov < 3)) {
    fc.gameFov = FOV
  }
  fc.fov = fc.gameFov
  fc.speed = fc.speed || startSpeed()
  fc.restoring = false
  fc.reported = false
  last = now
  fc.since = now
  fc.calls = 0
  fc.fineHeld = 0 // presses before the flight: left out by the take
  fc.followed = 0
  fc.streamed = 0
  fc.active = true
  console.log(`on at ${fmt(eye)}`)
  return true
}

const pressedIn = (t: number): number => (t > 0.05 ? t : 0)
const clampSpeed = (s: number): number => game.vec.clamp(s, 0.25, 600)

// speed: d-pad up / down x1.5, then fine: an analog trigger (as far as it is pressed in), else ZR / ZL
function adjustSpeed(input: Input, dt: number): void {
  if (input.pressed & B.UP) fc.speed = Math.min(fc.speed * 1.5, 600)
  if (input.pressed & B.DOWN) fc.speed = Math.max(fc.speed / 1.5, 0.25)
  if (input.lt > 0.05 || input.rt > 0.05) {
    const v = pressedIn(input.rt) - pressedIn(input.lt)
    fc.speed = clampSpeed(fc.speed * Math.exp(Math.sign(v) * v * v * 1.3863 * dt))
    fc.fineHeld = 0
    return
  }
  if (input.pressed & (B.ZR | B.ZL))
    fc.speed = clampSpeed(fc.speed * (input.pressed & B.ZR ? 1.1 : 1 / 1.1))
  const fine = (input.held & B.ZR ? 1 : 0) - (input.held & B.ZL ? 1 : 0)
  fc.fineHeld = fine ? fc.fineHeld + dt : 0
  if (fine && fc.fineHeld > 0.25) fc.speed = clampSpeed(fc.speed * Math.exp(fine * 0.47 * dt))
}

// zoom (d-pad left / right) and the view (right stick, eased; slower zoomed in): where it looks
function steer(input: Input, dt: number): Vec3 {
  const zoom = (input.held & B.LEFT ? 1 : 0) - (input.held & B.RIGHT ? 1 : 0)
  if (zoom) fc.fov = game.vec.clamp(fc.fov * Math.exp(zoom * 0.9 * dt), 0.0873, 2.0944)
  const look = lookSpeed() * (fc.fov / fc.gameFov)
  const ease = game.vec.ease(dt, 14)
  fc.yawRate += (-input.rx * look - fc.yawRate) * ease
  fc.pitchRate += (input.ry * look - fc.pitchRate) * ease
  fc.yaw = Math.atan2(Math.sin(fc.yaw + fc.yawRate * dt), Math.cos(fc.yaw + fc.yawRate * dt))
  fc.pitch = game.vec.clamp(fc.pitch + fc.pitchRate * dt, -1.553, 1.553)
  return game.vec.dir(fc.yaw, fc.pitch)
}

// moving (left stick; R / X rise, L / left stick sink; B held: the boost), gliding toward the wanted velocity
function move(input: Input, dt: number, fwd: Vec3): void {
  const right: Vec3 = [-Math.cos(fc.yaw), 0, Math.sin(fc.yaw)]
  const sp = fc.speed * (input.held & B.B ? boost() : 1)
  const glide = game.vec.ease(dt, 8)
  const rise = (input.held & (B.R | B.X) ? 1 : 0) - (input.held & (B.L | B.STICK_L) ? 1 : 0)
  for (let i = 0; i < 3; i++) {
    const wanted = (fwd[i] * input.ly + right[i] * input.lx + (i === 1 ? rise : 0)) * sp
    fc.vel[i] += (wanted - fc.vel[i]) * glide
    fc.pos[i] += fc.vel[i] * dt
  }
}

// the eye and a point 1 m ahead into the hook's registers and the camera; the field of view
function writeCamera(ctx: PatchContext, camera: number, fovAt: number, fwd: Vec3): void {
  const eye = where()
  const at = game.vec.add(eye, fwd)
  ;[eye[2], eye[0], eye[1], at[0], at[1], at[2]].forEach((v, i) => ctx.setD(i, v))
  ctx.setS(7, 0)
  ctx.setS(16, 1)
  ctx.setS(17, 0)
  ;[...eye, ...at].forEach((v, i) => game.mem.set_f64(camera + CAMERA_EYE_AT_D + i * 8, v))
  game.mem.set_vec3(camera + CAMERA_EYE_AT, eye)
  game.mem.set_vec3(camera + CAMERA_EYE_AT + 12, at)
  game.mem.set_vec3(camera + CAMERA_UP, [0, 1, 0])
  game.mem.set_f32(fovAt, fc.fov)
  fc.writtenFov = Math.fround(fc.fov)
}

const gameCam = game.upstream('g_vr_cam') + VR_CAM_GAMEPLAY

game.patch.hook(
  'lookat_camera_update_site',
  ctx => {
    const camera = ctx.x(20)
    if (!camera || camera !== game.mem.u64(gameCam)) {
      return // only the gameplay camera
    }
    const now = Date.now()
    seenFrame = frames // the world runs
    seenAt = now
    if (!fc.want && !fc.active && !fc.restoring) {
      return // only while it flies or lets go
    }
    const fovAt = ctx.x(19) + CONTROLLER_FOV
    if (!fc.want) {
      take(false)
      land(fovAt, now)
      return
    }
    const ours = claim()
    if (!fc.active && !takeOver(ctx, fovAt, now)) {
      return
    }
    fc.calls++
    if (!fc.reported && now - fc.since > 1000) {
      fc.reported = true
      console.log(`driving the gameplay camera, ${fc.calls} updates in the first second`)
    }
    const dt = Math.min(Math.max((now - last) / 1000, 0), 0.1)
    last = now
    const input = ours ? readInput(dt) : REST
    if (input.pressed & B.PLUS) fly(false)
    adjustSpeed(input, dt)
    if (input.pressed & B.A) {
      fc.fov = fc.gameFov
      fc.speed = startSpeed()
    }
    const fwd = steer(input, dt)
    move(input, dt, fwd)
    writeCamera(ctx, camera, fovAt, fwd)
  },
  { rate: 10000 } // every look-at camera's update comes here, the gameplay one's among them
)

// where the minimap asks for the player (x0 its out: x, y, z): while it flies, the camera's place, the function not run
game.patch.prefix('minimap_follow_site', ctx => {
  if (fc.active && onMap() && ctx.x(0)) {
    game.mem.set_vec3(ctx.x(0), where())
    fc.followed++
    ctx.ret(0)
  }
})

// the world streaming's centre (on the stack for the call world_stream_call): the camera's place for the call, the
// game's own back after it (by the stack: each thread's call its own)
const saved = new Map<number, Uint8Array>()
game.patch.hook('world_stream_call', ctx => {
  if (fc.active && onWorld()) {
    const centre = ctx.sp() + WORLD_STREAM_CENTRE
    const own = game.mem.read(centre, 12)
    if (own && game.mem.set_vec3(centre, where())) {
      saved.set(ctx.sp(), own)
      fc.streamed++
    }
  }
})
game.patch.after('world_stream_call', ctx => {
  const own = saved.get(ctx.sp())
  if (own) {
    game.mem.write(ctx.sp() + WORLD_STREAM_CENTRE, own)
    saved.delete(ctx.sp())
  }
})
