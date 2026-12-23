// The scripts' prelude (src/scripts/prelude.ts, as the runtime compiles it) over natives that only note their calls: the
// two-dimensional map.icon_add and icon_move reach the same natives with the same arguments as before, a place [x, y, z]
// with options the ones with a height. node --test tests/map_icons.test.ts
import assert from 'node:assert/strict'
import test from 'node:test'
import { runInNewContext } from 'node:vm'
import { prelude } from '../tools/build.ts'

type Call = unknown[]
type Fn = (...a: unknown[]) => unknown

const ICONS = ['icon_add', 'icon_move', 'icon_add3', 'icon_move3', 'icon_edge', 'icon_options']

function game() {
  const calls: Call[] = []
  const note =
    (name: string): Fn =>
    (...a) => {
      calls.push([name, ...a])
      return 65
    }
  const map: Record<string, Fn> = Object.fromEntries(ICONS.map(n => [n, note(n)]))
  const g = {
    enums: { name: note('name'), members: note('members') },
    node: { state: note('state'), stop: note('stop') },
    __node: note('node'),
    __due: note('due'),
    __wake: note('wake'),
    on: () => {},
    gd: { fake: note('fake'), unfake: note('unfake') },
    mem: { __read: note('read') },
    pouch: { list: note('list') },
    map,
  }
  runInNewContext(prelude(), { Date, console })(g)
  calls.length = 0
  const add = (...a: unknown[]) => g.map.icon_add?.(...a)
  const move = (...a: unknown[]) => g.map.icon_move?.(...a)
  return { map: g.map, add, move, calls }
}
/** as plain data: the arrays came from another context, whose Array is not ours */
const plain = (v: Call[]): Call[] => {
  const text = JSON.stringify(v)
  return JSON.parse(text)
}

test('the calls from before: the same natives, the same arguments', () => {
  const { add, move, calls } = game()
  assert.equal(add('mod', 100, -200, 1, 0xff4fd8ff), 65)
  add('mod', 100, -200, 1)
  move(65, 1, 2, 0)
  assert.deepEqual(plain(calls), [
    ['icon_add', 'mod', 100, -200, 1, 0xff4fd8ff],
    ['icon_add', 'mod', 100, -200, 1],
    ['icon_move', 65, 1, 2, 0],
  ])
})

test('a place in the world: nothing on unless asked for', () => {
  const { add, move, calls } = game()
  add('mod', [1, 2, 3])
  add('mod', [1, 2, 3], { layer: 0, color: 0x11223344, altitude: true })
  add('mod', [1, 2, 3], { world: true })
  add('mod', [1, 2, 3], { altitude: true, world: true, edge: true, layer: 2 })
  move(65, [4, 5, 6], 1)
  assert.deepEqual(plain(calls), [
    ['icon_add3', 'mod', [1, 2, 3], 1, 0, 0],
    ['icon_add3', 'mod', [1, 2, 3], 0, 0x11223344, 1],
    ['icon_add3', 'mod', [1, 2, 3], 1, 0, 2],
    ['icon_add3', 'mod', [1, 2, 3], 2, 0, 3],
    ['icon_edge', 65, 1],
    ['icon_move3', 65, [4, 5, 6], 1],
  ])
})

test('refused: its rim not set', () => {
  const { map, add, calls } = game()
  map.icon_add3 = () => 0
  assert.equal(add('mod', [9e9, 0, 0], { edge: true }), 0)
  assert.equal(calls.length, 0)
})
