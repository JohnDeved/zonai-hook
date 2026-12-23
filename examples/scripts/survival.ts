// Survival: hunger, thirst and rest (docs/game.md). Three meters drain with the game's own time (a minute of the
// game's is a second: none while it is paused), faster with what Link does (sprinting, climbing, swimming, gliding,
// fighting) and where he is (heat: thirst, cold: hunger, awake at night: rest). Eating and drinking from the pause menu
// fill them (the event pouch_eaten: a dish's own recovery, lib/food.ts's for the rest), and so do standing still in
// shallow water (a sip a second), the rain outdoors and sleeping (a bed, an inn, a campfire: the clock's jump). Low
// meters slow him (the game's own EventTriggerPlayerSetStickScaleFrame) and his stamina comes back slower; an empty
// one takes a quarter heart every 30 s (never the last one unless "hardcore" is on). The meters show in the HUD (not
// over the pause menu or an event), are kept with the save slot (game.store) and across the scripts' installs.
//   survival                       the meters in the log
//   survival set <meter> <0-100>   a meter set: hunger, thirst or rest
//   survival drain <minutes>       the meters drained as by that many of the game's minutes, standing still
//   survival eat <item>            an item eaten as from the pause menu (lib/food.ts's values)
// The panel: the switch "Survival"; the values drain speed (%) and hardcore (1: starving can kill).
import { FOOD, type Food } from './lib/food'

type Meter = 'hunger' | 'thirst' | 'rest'
const METERS: readonly Meter[] = ['hunger', 'thirst', 'rest']
const LABEL: Record<Meter, string> = { hunger: 'Hunger', thirst: 'Thirst', rest: 'Rest' }
const COLOR: Record<Meter, string> = { hunger: '#d9a441', thirst: '#4aa3df', rest: '#a98bd9' }
// how far each falls in a minute of the game's, standing (100: full): hunger empty in 2 days, thirst in 1.5, rest in 3
const DRAIN: Record<Meter, number> = { hunger: 100 / 2880, thirst: 100 / 2160, rest: 100 / 4320 }
const NOTES: Record<Meter, readonly [string, string, string]> = {
  hunger: ["You're getting hungry.", "You're starving!", "Starving: you're losing hearts."],
  thirst: ["You're getting thirsty.", "You're parched!", "Dehydrated: you're losing hearts."],
  rest: ["You're getting tired.", "You're exhausted!", "Collapsing: you're losing hearts."],
}
const LOW = 25 // the meters' levels: low, very low, empty
const VERY_LOW = 10
const DAY = 1440 // the game's minutes in a day
const SLEEP = 30 // a jump of the clock this long or longer (the game's minutes) is sleep
const NIGHT_FROM = 21 * 60 // awake at night: 21:00 to 5:00
const NIGHT_TO = 5 * 60
const SHALLOW = 1 // m: water Link stands in and drinks
const HURT_EVERY = 30 // s at an empty meter between quarter hearts lost
const VERB = { Wait: 40, Run: 4, Glide: 5, Climb: 70, ParasailGlide: 94, Swim: 97, Dash: 192 } // the ActionVerb enum's
const EXERTION: readonly number[] = [
  VERB.Run,
  VERB.Glide,
  VERB.Climb,
  VERB.ParasailGlide,
  VERB.Swim,
  VERB.Dash,
]
const FOODS: Readonly<Record<string, Food | undefined>> = FOOD

const on = game.switch('Survival: hunger, thirst and rest')
const drainSpeed = game.value('drain', 'Survival: drain speed (%)', 25, 300, 100)
const hardcore = game.value('hardcore', 'Survival: starving can kill (1: on)', 0, 1, 0)

// the meters and their levels (0 fine, 1 low, 2 very low, 3 empty), kept across the scripts' installs
const s = game.keep('survival', {
  hunger: 100,
  thirst: 100,
  rest: 100,
  level: { hunger: 0, thirst: 0, rest: 0 },
  clock: -1, // the game's minute of the day at the last tick (-1: none yet)
  hurtIn: HURT_EVERY,
})
let battle: Running<'HoldSoundCheckInBattle'> | undefined
let menuOpen = false
let sipping = false
let lastStamina = -1
let ticks = 0

const say = (text: string): void => console.log(`survival: ${text}`)
const clamp = (v: number): number => Math.min(100, Math.max(0, v))
const meters = (): string => METERS.map(m => `${m} ${s[m].toFixed(1)}`).join(', ')

function levelOf(v: number): number {
  if (v <= 0) {
    return 3
  }
  if (v < VERY_LOW) {
    return 2
  }
  return v < LOW ? 1 : 0
}

// a meter set: a note when it falls to a lower level
function put(m: Meter, v: number): void {
  s[m] = clamp(v)
  const now = levelOf(s[m])
  const note = NOTES[m][now - 1]
  if (now > s.level[m] && note) {
    game.note(note, now >= 2)
  }
  s.level[m] = now
}

/** the meters in the HUD, while the mod is on */
function draw(): void {
  if (menuOpen || game.event.playing()) {
    game.hud.clear()
    return
  }
  for (const m of METERS) {
    const v = s[m]
    game.hud.set(m, {
      label: LABEL[m],
      value: v / 100,
      text: `${Math.round(v)}%`,
      color: v < LOW ? 'red' : COLOR[m],
    })
  }
}

/** after an event or a command, which come while it is off too */
function show(): void {
  if (on()) {
    draw()
  } else {
    game.hud.clear()
  }
}

// ---- time: the game's clock, a minute of it a second; a jump of it is sleep ----
function clock(): number {
  const t = game.seq.query.GetCurrentTime()
  return t.Hour * 60 + t.Minute
}

function slept(minutes: number): void {
  const k = drainSpeed() / 100 / 2 // asleep: hunger and thirst at half
  put('rest', s.rest + (minutes / 60) * 12.5) // 8 hours: full
  put('hunger', s.hunger - DRAIN.hunger * minutes * k)
  put('thirst', s.thirst - DRAIN.thirst * minutes * k)
  game.note(`Slept ${(minutes / 60).toFixed(1)} hours.`)
  say(`slept ${(minutes / 60).toFixed(1)} h: ${meters()}`)
}

// the water Link is in: a sip a second standing still in shallow water; swimming, the rain outdoors a little
function drink(verb: number, minutes: number): void {
  const water = game.query.PhysicsCctCheckFloatWater({}, 'player').IsInWater
  if (
    water &&
    verb === VERB.Wait &&
    game.query.PhysicsCctGetWaterDepth({}, 'player').WaterDepth < SHALLOW
  ) {
    if (!sipping && s.thirst < 100) {
      game.note('Drinking...')
    }
    sipping = true
    put('thirst', s.thirst + 4 * minutes)
    return
  }
  sipping = false
  if (verb === VERB.Swim) {
    put('thirst', s.thirst + 0.5 * minutes)
  } else if (
    game.query.WorldMgrIsRain({}, 'player').Bool &&
    !game.query.WorldInfoGetIsUnderRoof({}, 'player').IsUnderRoof
  ) {
    put('thirst', s.thirst + 0.2 * minutes)
  }
}

// minutes of the game's awake: the drain by what Link does and where
function live(minutes: number): void {
  const verb = game.query.BSAGetActionVerb({ ActionSlot: 0 }, 'player').ActionVerb
  const k = (drainSpeed() / 100) * minutes * (battle?.outputs.InBattle ? 1.5 : 1)
  const busy = EXERTION.includes(verb)
  const hot = game.seq.query.GetPlayerHeatLevel({}, 'player').Level > 0
  const cold = game.seq.query.GetPlayerColdLevel({}, 'player').Level > 0
  const night = s.clock >= NIGHT_FROM || s.clock < NIGHT_TO
  put('hunger', s.hunger - DRAIN.hunger * k * (busy ? 2 : 1) * (cold ? 1.5 : 1))
  put('thirst', s.thirst - DRAIN.thirst * k * (busy ? 1.5 : 1) * (hot ? 2 : 1))
  put('rest', s.rest - DRAIN.rest * k * (night ? 1.5 : 1))
  drink(verb, minutes)
}

// an empty meter: a quarter heart every HURT_EVERY seconds for each, never the last one unless hardcore
function hurt(): void {
  const empty = METERS.filter(m => s[m] <= 0).length
  if (!empty || --s.hurtIn > 0) {
    s.hurtIn = empty ? s.hurtIn : HURT_EVERY
    return
  }
  s.hurtIn = HURT_EVERY
  const life = game.player.life()
  const to = life ? Math.max(hardcore() >= 0.5 ? 0 : 1, life.now - empty) : 0
  if (life && to < life.now) {
    game.player.set_life(to)
    game.oneshot.ControllerRumble({ RumbleCall: 'Small', Length: 0.3 }, 'player')
    say(`hurt: life ${life.now} -> ${to}`)
  }
}

// once a second while it is on: the clock read, the meters drained or filled, kept with the slot, shown
function tick(): void {
  if (game.player.actor()) {
    const now = clock()
    const passed = s.clock < 0 ? 0 : (now - s.clock + DAY) % DAY
    s.clock = now
    if (passed >= SLEEP) {
      slept(passed)
    } else if (passed > 0) {
      live(passed)
    }
    hurt()
    game.store.set('survival', 'meters', METERS.map(m => s[m].toFixed(1)).join(' '))
  }
  draw()
}

/** what is left of his speed with the emptier of the two meters at worst */
function slowedBy(worst: number): number {
  if (worst <= 0) {
    return 0.6
  }
  if (worst < VERY_LOW) {
    return 0.7
  }
  return worst < LOW ? 0.85 : 1
}

// four times a second while it is on: low meters slow Link (the stick scaled for a while, renewed) and slow his
// stamina's return
function body(): void {
  const worst = Math.min(s.hunger, s.thirst)
  const tired = s.rest < VERY_LOW ? 0.8 : 1
  const hungry = slowedBy(worst)
  const scale = Math.min(hungry, tired)
  if (scale < 1 && ++ticks % 4 === 0) {
    game.oneshot.EventTriggerPlayerSetStickScaleFrame({ Frame: 75, Scale: scale }, 'player')
  }
  const st = game.player.stamina()
  if (!st) {
    return
  }
  let { now } = st
  if (worst < LOW && lastStamina >= 0 && now > lastStamina) {
    now = lastStamina + (now - lastStamina) / 2 // back at half the speed
  }
  if (s.rest < VERY_LOW) {
    now = Math.min(now, game.data.PlayerStatus.MaxStamina / 2) // exhausted: half a wheel at most
  }
  if (now !== st.now) {
    game.player.set_stamina(now)
  }
  lastStamina = now
}

// ---- eating and drinking: from the pause menu (pouch_eaten), or the command ----
function eat(item: string, dish?: number): void {
  const food = FOODS[item]
  const life = dish ?? food?.[0] ?? 0
  const gain = Math.min(70, Math.max(3, life * 2.5)) // an apple (2 quarter hearts) 5, a full meal 70
  if (food?.[1] === 'Drink') {
    put('thirst', s.thirst + 15 + gain / 2)
    put('hunger', s.hunger + 3)
  } else {
    put('hunger', s.hunger + gain)
    put('thirst', s.thirst + (food?.[1] === 'EatCookingDish' ? 5 : 0))
  }
  say(`ate ${item} (${life} quarter hearts): ${meters()}`)
  show()
}

game.on('pouch_eaten', e => {
  if (on()) {
    eat(e.item, e.category === 'Food' ? e.life : undefined)
  }
})

game.on('store_loaded', () => {
  const kept = game.store.get('survival', 'meters')?.split(' ').map(Number)
  for (const [i, m] of METERS.entries()) {
    const v = kept?.[i]
    s[m] = v !== undefined && Number.isFinite(v) ? clamp(v) : 100 // a save without them: full
    s.level[m] = levelOf(s[m])
  }
  s.clock = -1 // the loaded save's time is not a sleep
  say(`loaded: ${meters()}`)
})

game.on('menu_open', () => {
  menuOpen = true
  show()
})
game.on('menu_close', () => {
  menuOpen = false
  show()
})

game.on('command', line => {
  const [word, verb, a, b] = line.split(' ')
  if (word !== 'survival') {
    return
  }
  const meter = METERS.find(m => m === a)
  if (verb === 'set' && meter) {
    put(meter, Number(b))
  } else if (verb === 'drain') {
    for (const m of METERS) {
      put(m, s[m] - DRAIN[m] * Number(a ?? 0) * (drainSpeed() / 100))
    }
  } else if (verb === 'eat' && a) {
    eat(a)
    return
  }
  say(meters())
  show()
})

game.on('ready', () => {
  battle = game.hold.SoundCheckInBattle()
  s.clock = -1
})

// its two timers: there only while it is on
let nextTick = 0
let nextBody = 0
function second(): void {
  tick()
  nextTick = game.after(1000, second)
}
function quarter(): void {
  body()
  nextBody = game.after(250, quarter)
}
on.onChange(is => {
  game.cancel(nextTick)
  game.cancel(nextBody)
  if (is) {
    second()
    quarter()
  } else {
    game.hud.clear()
  }
})
