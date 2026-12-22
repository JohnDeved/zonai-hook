// Every native called with an argument of each kind, every event taken, the game object's shape told: runtime_test.m has
// the natives' other end, which notes what reached C and fills the outs with values it knows.
import { events, natives } from './lib/contract'

type Loose = Record<string, unknown>
type Fn = (...a: unknown[]) => unknown

const bad: string[] = []
const isEnum = (l: string) => l.startsWith('{')
const same = (a: unknown, b: unknown) => JSON.stringify(a) === JSON.stringify(b)
const given: Record<string, unknown> = {
  i: 5,
  f: 0.5,
  d: 0.25,
  s: 'text',
  p: 4096,
  u: 8192,
  v: [1, 2.5, -3],
}
const outs: Record<string, (k: number) => unknown> = {
  I: k => 40 + k,
  U: k => 2 ** 40 + k,
  F: k => 1.25 + k,
  D: k => 2.125 + k,
  V: k => [1.5 + k, 2.5, 3.5],
  S: k => `text${k}`,
  L: k => `text${k}`,
  T: k => `text${k}`,
}
const parts = game as unknown as Record<string, Record<string, Fn>>

/** what a native should answer: its outs (one as it is, several by their names), else what it returns */
function wanted(sig: string, letters: string[], index: number): unknown {
  const back = letters.filter(l => outs[l]).map((l, k) => outs[l]?.(k))
  if (back.length > 0) {
    return back.length > 1 ? back : back[0]
  }
  return sig.startsWith('p') ? 0x7700000000 + index : 7
}

function one({ area, name, sig }: (typeof natives)[number], index: number): void {
  if (area === 'node') {
    return // (game.node and its start, state and stop: typed calls, contract.txt)
  }
  const who = `${area}.${name}`
  const fn = parts[area]?.[name]
  if (typeof fn !== 'function') {
    bad.push(`${who}: not in the runtime`)
    return
  }
  const letters: string[] = sig.slice(2).match(/\{\w+\}|./g) ?? []
  const args = letters
    .filter(l => isEnum(l) || given[l] !== undefined)
    .map(l => (isEnum(l) ? 2 : given[l]))
  const got = fn(...args)
  const saw: unknown = JSON.parse(game.store.get('seen', 'args') ?? 'null')
  if (!same(saw, args)) {
    bad.push(`${who}: C saw ${JSON.stringify(saw)}, given ${JSON.stringify(args)}`)
  }
  const want = wanted(sig, letters, index)
  const several = letters.filter(l => outs[l]).length > 1
  const have = several && got ? Object.values(got) : got
  if (!same(have, want)) {
    bad.push(`${who}: ${JSON.stringify(got)}, not ${JSON.stringify(want)}`)
  }
}

const heard: Loose = {}
for (const e of events) {
  game.on(e, (...a) => {
    heard[e] = a
    game.emit('test_events', heard)
  })
}

const OF_FUNCTIONS = new Set(['length', 'name', 'prototype', 'arguments', 'caller'])
function shape(o: object, deep: number): Loose {
  const out: Loose = {}
  for (const k of Object.getOwnPropertyNames(o)) {
    if (typeof o === 'function' && OF_FUNCTIONS.has(k)) {
      continue
    }
    const v = (o as Loose)[k]
    const open = deep > 0 && v !== null && (typeof v === 'object' || typeof v === 'function')
    const inner = open ? shape(v as object, deep - 1) : {}
    out[k] = Object.keys(inner).length > 0 ? inner : typeof v
  }
  return out
}

let done = false
game.on('frame', () => {
  if (done) {
    return
  }
  done = true
  natives.forEach((n, i) => {
    try {
      one(n, i)
    } catch (error) {
      bad.push(`${n.area}.${n.name}: ${(error as Error).message}`)
    }
  })
  game.emit('test_natives', { checked: natives.length, bad })
  game.emit('test_shape', shape(game, 3))
})
