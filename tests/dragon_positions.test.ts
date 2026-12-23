// examples/scripts/dragon_positions.ts and lib/dragons.ts over a made-up game: off till asked for, the markers where the game data
// has the dragons, and none for a place that is missing, never written, broken or old. node --test tests/dragon_positions.test.ts
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import path from 'node:path'
import test from 'node:test'
import { runInNewContext } from 'node:vm'
import { sucrase } from '../tools/build.ts'

type V = [number, number, number]
interface Marker {
  at: V
  layer: number
  label: string
}
const from = path.resolve(import.meta.dirname, '../examples/scripts')
const ICE = 'Dragon_Ice_Pos'
const FIRE = 'Dragon_Fire_Pos'
const VOLT = 'Dragon_Electric_Pos'

function run() {
  const world = {
    data: { [ICE]: [100, 200, 300], [FIRE]: [1, 2, 3], [VOLT]: [-5, -400, 6] } as Record<
      string,
      V | undefined
    >,
    minute: 100 as number | undefined,
    refused: false,
    player: true,
    forbidden: false,
    on: true,
    show: 0,
    reads: 0,
    markers: [] as Marker[],
    sets: 0,
    clears: 0,
  }
  const told: Record<string, ((v: unknown) => void)[]> = {}
  const timers = new Map<number, () => void>()
  let ids = 0
  const teller = (key: string, read: () => unknown) =>
    Object.assign(read, { onChange: (fn: (v: unknown) => void) => (told[key] ??= []).push(fn) })
  const game = {
    gd: {
      get_vec3: (name: string) => {
        world.reads++
        return world.data[name]
      },
      get_bool: () => (world.forbidden ? 1 : 0),
    },
    seq: {
      query: {
        GetCurrentTime: () => {
          if (world.refused) {
            throw new Error('refused')
          }
          return world.minute === undefined
            ? { ok: false }
            : { ok: true, Hour: Math.floor(world.minute / 60), Minute: world.minute % 60 }
        },
      },
    },
    player: { pos: () => (world.player ? [0, 0, 0] : undefined) },
    switch: () => teller('switch', () => world.on),
    value: (...a: unknown[]) => {
      world.show = a[4] as number
      return teller('value', () => world.show)
    },
    map: {
      overlay: () => ({
        set: (all: { markers: Marker[] }) => {
          world.sets++
          world.markers = all.markers
        },
        clear: () => {
          world.clears++
          world.markers = []
        },
      }),
    },
    after: (_ms: number, fn: () => void) => {
      timers.set(++ids, fn)
      return ids
    },
    cancel: (id: number) => timers.delete(id),
    on: (event: string, fn: (v: unknown) => void) => (told[event] ??= []).push(fn),
  }
  const load = (file: string): object => {
    const { code } = sucrase.transform(readFileSync(path.join(from, `${file}.ts`), 'utf8'), {
      transforms: ['typescript', 'imports'],
      disableESTransforms: true,
      filePath: file,
    })
    const exports = {}
    const need = (name: string) => load(path.join(path.dirname(file), name))
    runInNewContext(`(function (exports, require, game) {${code}\n})`, { console })(
      exports,
      need,
      game
    )
    return exports
  }
  load('dragon_positions')
  const tell = (key: string, v?: unknown) => told[key]?.forEach(fn => fn(v))
  const turn = (key: 'on' | 'show', v: boolean | number) => {
    Object.assign(world, { [key]: v })
    tell(key === 'on' ? 'switch' : 'value', v)
  }
  tell('switch', true) // the start: how both stand
  tell('value', world.show)
  /** a second and an in-game minute on; moved: the dragons fly 5 metres */
  const second = (moved = true) => {
    if (world.minute !== undefined) {
      world.minute = (world.minute + 1) % 1440
    }
    for (const [name, at] of Object.entries(world.data)) {
      if (moved && at?.some(v => v !== 0)) {
        world.data[name] = [at[0] + 5, at[1], at[2]]
      }
    }
    const due = [...timers.values()]
    timers.clear()
    due.forEach(fn => fn())
  }
  const names = () => world.markers.map(m => m.label).join(' ')
  return { world, turn, tell, second, names, timers }
}
const ALL = 'Dinraal Naydra Farosh'

test('off by default: nothing on the map, nothing read, nothing running', () => {
  const { world, second, timers } = run()
  assert.equal(world.show, 0)
  second()
  assert.deepEqual([world.sets, world.clears, world.reads, timers.size], [0, 0, 0, 0])
})

test('asked for: each at the place the game has, on its own layer, and moving with it', () => {
  const { world, turn, second, names } = run()
  turn('show', 1)
  assert.equal(names(), ALL)
  assert.equal(world.markers.map(m => m.layer).join(' '), '1 1 2')
  assert.deepEqual([...(world.markers[1]?.at ?? [])], [100, 200, 300])
  second()
  assert.deepEqual([...(world.markers[1]?.at ?? [])], [105, 200, 300])
})

test('off again, by the value or by the switch: gone, and nothing runs', () => {
  const { world, turn, second, names, timers } = run()
  for (const [key, off, on] of [
    ['show', 0, 1],
    ['on', false, true],
  ] as const) {
    turn('show', 1)
    assert.equal(names(), ALL)
    turn(key, off)
    const { reads } = world
    second()
    assert.deepEqual([names(), timers.size, world.reads - reads], ['', 0, 0])
    turn(key, on)
    assert.equal(names(), ALL)
    assert.equal(timers.size, 1, 'one timer, however often it was turned')
  }
})

test('the switch on alone does not ask for them', () => {
  const { turn, names, timers } = run()
  turn('on', false)
  turn('on', true)
  assert.deepEqual([names(), timers.size], ['', 0])
})

test('a place missing, never written or broken: that dragon alone has no marker, and is back once it has one', () => {
  const bad: (V | undefined)[] = [undefined, [0, 0, 0], [NaN, 1, 2], [1, Infinity, 2], [1, 2, 1e9]]
  for (const at of bad) {
    const { world, turn, second, names } = run()
    turn('show', 1)
    world.data[ICE] = at
    second(false)
    assert.equal(names(), 'Dinraal Farosh', String(at))
    world.data[ICE] = [7, 8, 9]
    second()
    assert.equal(names(), ALL)
  }
})

test('none can be read: the last marker goes too', () => {
  const { world, turn, second, names } = run()
  turn('show', 1)
  world.data = {}
  second()
  assert.equal(names(), '')
})

test('standing still while the clock runs: left out after 10 in-game minutes, back when it moves', () => {
  const { world, turn, second, names } = run()
  world.minute = 1435 // (over midnight)
  turn('show', 1)
  for (let i = 0; i < 9; i++) {
    second(false)
  }
  assert.equal(names(), ALL)
  second(false)
  assert.equal(names(), '')
  second()
  assert.equal(names(), ALL)
})

test('one of them stands still: only its own goes', () => {
  const { world, turn, second, names } = run()
  turn('show', 1)
  for (let i = 0; i < 12; i++) {
    second()
    world.data[VOLT] = [-5, -400, 6]
  }
  assert.equal(names(), 'Dinraal Naydra')
})

test('the game paused: the clock stands too, the markers stay', () => {
  const { world, turn, second, names } = run()
  turn('show', 1)
  for (let i = 0; i < 100; i++) {
    const { minute } = world
    second(false)
    world.minute = minute
  }
  assert.equal(names(), ALL)
})

test('no clock, no player in the world, or the dragons kept away by the game: none', () => {
  for (const change of [
    { minute: undefined },
    { refused: true },
    { player: false },
    { forbidden: true },
  ]) {
    const { world, turn, second, names } = run()
    turn('show', 1)
    Object.assign(world, change)
    second()
    assert.equal(names(), '', JSON.stringify(change))
  }
})

test('another save: its place at once, and the old one does not count against it', () => {
  const { world, turn, tell, second, names } = run()
  turn('show', 1)
  for (let i = 0; i < 9; i++) {
    second(false)
  }
  tell('game_loaded', 2)
  world.minute = 50 // earlier in its day
  second(false)
  assert.equal(names(), ALL)
})
