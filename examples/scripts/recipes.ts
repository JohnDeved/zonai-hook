// What a script can do in the game, each checked live (docs/game.md, the check's recipes phase): run one with a
// command line (the command file, or tools/zn cmd "recipe ..."), its result in the log ("recipes: ...").
//   recipe where             where the player is and what they hold
//   recipe time <h> <m>      the time of day set (ExecuteWmSetTime), then read back (SeqQueryGetCurrentTime)
//   recipe warp <dx> <dy> <dz>   the player moved by that much (ExecuteActorForceSetPos, as the player)
//   recipe rupees <n>        n rupees more (OneshotIncreaseRupee, the counter as a chest's; fewer: game data)
//   recipe give <item> <n>, recipe take <item> <n>   the pouch (Item_Fruit_A, Item_Enemy_18: docs/reference/items.md)
//   recipe spawn <actor>     an actor made in front of the player (docs/reference/actors.md)
//   recipe flag <name> <n>   a game data int set (DemonStatue_MeetCount: docs/reference/gamedata)
//   recipe life <quarters>   the player's life set (the actor's own: player.set_life), read back
//   recipe stamina <n>       the player's stamina set (player.set_stamina; a wheel is 1400), read back
//   recipe weather <name>|off    the weather held (HoldWmSetWeather) till off; its icon read back
//   recipe gravity <scale>|off   the world's gravity scaled (HoldTriggerSetGravityMasterScale) till off
//   recipe fall              the player lifted 30 m: how far they fall in 0.7 s (gravity's measure)
//   recipe tips <type>       an instant tip on screen (OneShotOpenInstantTips), its screen read back
//   recipe music on|off      the battle music forced (HoldSoundForceBattleBgm), read back (HoldSoundCheckInBattle)
//   recipe event <name>      a named event started (game.event.request; DmF_SY_ScopeEnd ends by itself; one that
//                            waits for the player, a message, waits till they go on: docs/reference/events)
//   recipe save              the game's own autosave (OneShotAutoSaveMgrRequestAutoSave): the slot written (the game
//                            drops a request within about a minute of a load: ask again)
// Each runs on the game's main thread (a command is a handler); a held one stops with the script. Left out, not
// verified: a companion's message (it showed nothing without a companion).

// the weather's numbers, as checked live (the game's list Invalid, Bluesky, Cloudy, ... less one)
const WEATHER = {
  Bluesky: 0,
  Cloudy: 1,
  Rain: 2,
  HeavyRain: 3,
  Snow: 4,
  HeavySnow: 5,
  ThunderStorm: 6,
  ThunderRain: 7,
}
type Weather = keyof typeof WEATHER

const say = (text: string): void => console.log(`recipes: ${text}`)
const round = (v: readonly number[]): string => v.map(x => x.toFixed(1)).join(' ')
const on = (o: object): string =>
  Object.entries(o)
    .filter(([, v]) => v)
    .map(([k]) => k)
    .join(' ')

let weather: Running<'HoldWmSetWeather'> | undefined
let gravity: Running<'TriggerSetGravityMasterScale'> | undefined
let battle: Running<'HoldSoundForceBattleBgm'> | undefined
let saving = false

function where(): void {
  const here = game.query.GetResidentPlayerPos() // as game.player.pos(): [x, y, z]
  const held = (['Weapon', 'Bow', 'Shield'] as const).map(slot => {
    const actor = game.player.equipped(slot)
    return `${slot} ${actor ? game.actor.name(actor) : 'none'}`
  })
  say(`where ${here.IsValid ? round(here.Pos) : 'unknown'}, ${held.join(', ')}`)
}

function time(hour: number, minute: number): void {
  game.execute.WmSetTime({ TimeHour: hour, TimeMin: minute }).then(s => {
    const now = game.seq.query.GetCurrentTime()
    say(`time ${s.state}, now ${now.Hour}:${String(now.Minute).padStart(2, '0')}`)
  })
}

function warp(by: [number, number, number]): void {
  const from = game.player.pos()
  if (!from) {
    say('warp: no player')
    return
  }
  const to = game.vec.add(from, by)
  game.execute.ActorForceSetPos({ Destination: to }, 'player').then(s => {
    game.after(300, () => {
      const now = game.player.pos() // the player is placed as the game's frame runs, then lands
      say(`warp ${s.state}, moved ${now ? game.vec.len(game.vec.sub(now, from)).toFixed(1) : '?'}`)
    })
  })
}

function rupees(more: number): void {
  const was = game.data.PlayerStatus.CurrentRupee
  if (more > 0) {
    game.oneshot.IncreaseRupee({ Value: more }, 'player') // the game's own, the counter as a chest's
  } else {
    game.data.PlayerStatus.CurrentRupee = Math.max(was + more, 0)
  }
  game.after(100, () => say(`rupees ${was} -> ${game.data.PlayerStatus.CurrentRupee}`)) // a frame on
}

function pouch(give: boolean, item: string, n: number): void {
  const was = game.pouch.count(item)
  const ran = give ? game.pouch.add(item, n) : game.pouch.remove(item, n, 'Use')
  game.after(100, () =>
    say(`${give ? 'give' : 'take'} ${item} ${ran}: ${was} -> ${game.pouch.count(item)}`)
  )
}

function spawn(actor: string): void {
  const p = game.player.pos()
  const at = p ? game.vec.add(p, [1.5, 1, 0]) : undefined
  say(`spawn ${actor} ${at ? game.actor.spawn(actor, at) : 'no player'}`)
  game.after(500, () => say(`spawned ${actor} found ${game.actor.find(actor) !== 0}`)) // made within frames
}

function flag(name: string, value: number): void {
  const was = game.gd.get_int(name) // any path; a named one is game.data.<name> too
  game.gd.set_int(name, value)
  game.after(100, () => say(`flag ${name} ${was} -> ${game.gd.get_int(name)}`))
}

function life(quarters: number): void {
  const was = game.player.life()?.now
  game.player.set_life(quarters)
  const now = game.player.life()
  say(`life ${was ?? '?'} -> ${now ? `${now.now} of ${now.max}` : '?'}`)
}

function stamina(n: number): void {
  const was = game.player.stamina()?.now
  game.player.set_stamina(n)
  say(`stamina ${was?.toFixed(0) ?? '?'} -> ${game.player.stamina()?.now.toFixed(0) ?? '?'}`)
}

function setWeather(name: string): void {
  weather?.stop()
  weather = undefined
  if (!(name in WEATHER)) {
    say(
      `weather ${name === 'off' ? 'off' : `: no ${name} (${Object.keys(WEATHER).join(', ')}, off)`}`
    )
    return
  }
  game.after(50, () => {
    // a frame after the last one let go: a stop and a start in one frame, the stop wins
    weather = game.hold.WmSetWeather({ BootUp: true, Weather: WEATHER[name as Weather] })
    const icon = game.hold.WmCheckCurrentIconWeather()
    game.after(2500, () => {
      say(
        `weather ${name}: the game's ${game.query.Weather().Weather}, its icon ${on(icon.outputs)}`
      )
      icon.stop()
    })
  })
}

function setGravity(scale: string): void {
  gravity?.stop()
  gravity =
    scale === 'off'
      ? undefined
      : game.hold.TriggerSetGravityMasterScale({ IsDrive: true, GrabityScale: +scale })
  say(`gravity ${scale}`)
}

function fall(): void {
  const p = game.player.pos()
  if (!p) {
    return
  }
  game.oneshot.WarpToTargetPosAndRot({ Position: [p[0], p[1] + 30, p[2]] }, 'player')
  game.after(300, () => {
    const top = game.player.pos()?.[1] ?? 0
    game.after(700, () =>
      say(`fell ${(top - (game.player.pos()?.[1] ?? 0)).toFixed(1)} m in 0.7 s`)
    )
  })
}

function tips(type: number): void {
  const ran = game.oneshot.OpenInstantTips({ InstantTipsType: type }, 'player')
  game.after(500, () => {
    const shown = !game.seq.query.IsScreenClosed({ ScreenName: 'InstantTips_00' }).Bool
    say(`tips ${ran.ok}, shown ${shown}`)
  })
}

function music(force: boolean): void {
  battle?.stop()
  battle = force ? game.hold.SoundForceBattleBgm({ IsForceBattle: true }) : undefined
  const check = game.hold.SoundCheckInBattle()
  game.after(1500, () => {
    say(`music ${force ? 'on' : 'off'}: in battle ${check.outputs.InBattle}`)
    check.stop()
  })
}

function event(name: string): void {
  const before = game.event.played(name)
  const asked = game.event.request(name)
  let waited = 0
  const over = (): void => {
    if (game.event.playing() && (waited += 250) < 10000) {
      game.after(250, over) // till it is over (10 s at most)
      return
    }
    say(
      `event ${name} ${asked}: played ${before} -> ${game.event.played(name)}, playing ${game.event.playing()}`
    )
  }
  game.after(250, over)
}

function save(): void {
  saving = true
  say(`save ${game.oneshot.AutoSaveMgrRequestAutoSave({}, 'player').ok}`)
}

game.on('save_write', path => {
  if (saving && path.endsWith('progress.sav')) {
    saving = false
    say(`saved ${path}`)
  }
})

const RECIPES: Record<string, (args: string[]) => void> = {
  where: () => where(),
  time: ([h, m]) => time(Number(h ?? 12), Number(m ?? 0)),
  warp: ([x, y, z]) => warp([Number(x ?? 0), Number(y ?? 0), Number(z ?? 0)]),
  rupees: ([n]) => rupees(Number(n ?? 100)),
  give: ([item, n]) => item && pouch(true, item, Number(n ?? 1)),
  take: ([item, n]) => item && pouch(false, item, Number(n ?? 1)),
  spawn: ([actor]) => actor && spawn(actor),
  flag: ([name, v]) => name && flag(name, Number(v ?? 1)),
  life: ([n]) => life(Number(n ?? 40)),
  stamina: ([n]) => stamina(Number(n ?? 1400)),
  weather: ([name]) => setWeather(name ?? 'off'),
  gravity: ([scale]) => setGravity(scale ?? 'off'),
  fall: () => fall(),
  tips: ([type]) => tips(Number(type ?? 1)),
  music: ([state]) => music(state !== 'off'),
  event: ([name]) => name && event(name),
  save: () => save(),
}

game.on('command', line => {
  const [word, name, ...args] = line.split(' ')
  if (word !== 'recipe') {
    return
  }
  const recipe = name ? RECIPES[name] : undefined
  if (recipe) {
    recipe(args)
  } else {
    say(`no recipe "${line}" (${Object.keys(RECIPES).join(', ')})`)
  }
})
