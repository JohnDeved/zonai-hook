// The DualSense bowstring: mods/bow.c as a script. The game's slope effect as Link starts drawing comes in over the
// build-up time (12 steps, a smoothstep from 2 % to all of it) instead of at full strength with R2 already deep; the
// game turning that trigger off (the draw ended) stops the build-up. Upstream's "DualSense bow trigger" must be on.
// To run it instead of the C mod: switch bow_trigger off in the panel, then copy this into <data>/zonai/scripts/.
const STEPS = 12
const on = game.switch("R2's bowstring builds up as Link draws (no kick)")
const time = game.value('time', 'Build-up time (s)', 0.1, 2, 0.48) // bow_trigger.time, the C mod's too
let ramp = 0 // the running build-up's number: a newer one, or the trigger off, ends it
let bow = 0 // its trigger

function step(effect: TriggerSlope, id: number, i: number): void {
  if (id !== ramp || effect.trigger !== bow) {
    return
  }
  const x = (i + 1) / STEPS
  const f = on() ? x * x * (3 - 2 * x) : 1
  game.dualsense.slope(effect.trigger, effect.start, effect.end, effect.lo * f, effect.hi * f)
  if (f < 1) {
    game.after((time() / STEPS) * 1000, () => step(effect, id, i + 1))
  }
}

game.dualsense.onSlope(effect => {
  if (!on()) {
    return false // the game's own effect (or the C mod's)
  }
  bow = effect.trigger
  step(effect, ++ramp, 0)
  return true
})

game.dualsense.onOff(trigger => {
  if (trigger === bow) {
    ramp++
    bow = 0
  }
})
