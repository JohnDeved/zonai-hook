// The example scripts' materials and cooking (examples/scripts/lib) without the game, over the recipe data made from the
// installed one: python3.14 tools/gen/cooking.py <romfs> <folder>, its scripts/lib/*-data.js put into examples/scripts/lib.
// Skipped without it (it is not kept in git): node --test tests/cooking.test.ts
import assert from 'node:assert/strict'
import { existsSync, readFileSync } from 'node:fs'
import test, { before } from 'node:test'
import { runInNewContext } from 'node:vm'
import type * as Recipes from '../examples/scripts/lib/cooking-data.js'
import type * as Cooking from '../examples/scripts/lib/cooking.ts'
import type * as Inventory from '../examples/scripts/lib/inventory.ts'
import type { InventoryApi, Snapshot, Unit } from '../examples/scripts/lib/inventory.ts'
import { sucrase } from '../tools/build.ts'

const LIB = new URL('../examples/scripts/lib/', import.meta.url)
const there = ['inventory-data.js', 'cooking-data.js'].every(f => existsSync(new URL(f, LIB)))
const options = there ? {} : { skip: 'no recipe data (tools/gen/cooking.py)' }

let stockOf: typeof Inventory
let cooking: typeof Cooking
let recipes: typeof Recipes

before(async () => {
  if (there) {
    stockOf = await import('../examples/scripts/lib/inventory.ts')
    cooking = await import('../examples/scripts/lib/cooking.ts')
    recipes = await import('../examples/scripts/lib/cooking-data.js')
  }
})

const apple = 'Item_Fruit_A'
const banana = 'Item_Fruit_H'
const pumpkin = 'Item_Fruit_J'
const meat = 'Item_Meat_11'
const unit = (name: string, count = 1): Unit => ({ name, count })
const five = Object.freeze([Object.freeze(unit(apple, 5))])
const stock: Record<string, number> = Object.freeze({ [apple]: 5, [banana]: 1, [meat]: 2 })
const snapshot: Snapshot = Object.freeze({ status: 'ok', stock })
const of = (request: readonly Unit[], from?: Snapshot) => cooking.preview(request, from)
const baseOf = (request: readonly Unit[]) => {
  const { base } = of(request)
  assert.ok(base)
  return base
}

function mock(): InventoryApi {
  return {
    player: { pos: () => [0, 0, 0] },
    gd: {
      size: path => {
        assert.equal(path, 'Pouch.Material.Content')
        return 255
      },
    },
    pouch: {
      list: category => {
        assert.equal(category, 'Material')
        const rows = Object.entries(stock).map(([name, count], i) => `${i} ${name} ${count}\n`)
        return rows.join('')
      },
      item: () => undefined,
    },
  }
}

const nameOf = (file: string) => file.slice(file.lastIndexOf('/') + 1)
const read = (api: InventoryApi) => {
  const got = stockOf.inventory(api)
  assert.equal(got.status, 'ok')
  return got as Extract<Snapshot, { status: 'ok' }>
}

test('v143 ordered recipe data, four distinct fruit vs repeated apple', options, () => {
  assert.equal(recipes.single.length, 15)
  assert.equal(recipes.mixed.length, 158)
  assert.equal(of(five).dish, 'Simmered Fruit')
  assert.equal(baseOf(five).hearts, 5)
  assert.equal(of(five).critical, 'possible')
  const fruit = ['A', 'B', 'C', 'H'].map(x => unit(`Item_Fruit_${x}`))
  assert.equal(of(fruit).actor, 'Item_Cook_B_12')
  assert.equal(baseOf([unit(meat, 5)]).hearts, 30)
  assert.equal(baseOf([unit(apple), unit('Item_Mushroom_E')]).hearts, 2)
})

test('hearty, timed, cancelled and uncertain outcomes stay separate', options, () => {
  const hearty = baseOf([unit('Item_PlantGet_B')])
  assert.equal(hearty.fullHeal, true)
  assert.equal(hearty.bonusHearts, 3)
  assert.equal(hearty.hearts, null)
  const timed = [unit('Item_Fruit_I')]
  assert.equal(baseOf(timed).effect, 'ResistCold')
  assert.equal(baseOf(timed).durationSeconds, 150)
  assert.equal(of(timed).timingEstimate, true)
  const cancelled = baseOf([unit(banana), unit(pumpkin)])
  assert.equal(cancelled.cancelled, true)
  assert.equal(cancelled.effect, null)
  assert.equal(cancelled.hearts, 2)
  assert.equal(of([unit(apple), unit('Item_Material_08')]).status, 'random')
  assert.equal(of([unit(apple), unit('Item_Ore_A')]).status, 'failure')
  assert.equal(of([unit('Item_Fruit_P')]).critical, 'guaranteed')
  assert.equal(of([unit('__proto__')]).status, 'unknown')
})

test('what the pouch has too few of, and requests that are none', options, () => {
  assert.equal(of(five, snapshot).status, 'ok')
  assert.equal(of([unit(meat, 3)], snapshot).status, 'shortage')
  assert.equal(of(five, { status: 'unavailable' }).status, 'unavailable')
  assert.equal(of([]).status, 'invalid')
  assert.equal(of([unit(apple, 6)]).status, 'invalid')
})

test('inventory reads across truncation and holes', options, () => {
  const api = mock()
  api.pouch.list = () => `0 ${apple} 1\n1 Item_Fru`
  api.pouch.item = (_, i) => (i === 254 ? unit(meat, 2) : undefined)
  assert.deepEqual({ ...read(api).stock }, { [apple]: 1, [meat]: 2 })
  api.player.pos = () => undefined
  assert.equal(stockOf.inventory(api).status, 'unavailable')
})

test(
  'the scripts through the runtime’s own compiler: commands answered, nothing changed',
  options,
  () => {
    const logs: { status?: string; count?: number; matches?: number; base?: { hearts: number } }[] =
      []
    const handlers: ((line: string) => void)[] = []
    const game = {
      ...mock(),
      on: (event: string, fn: (line: string) => void) => {
        assert.equal(event, 'command')
        handlers.push(fn)
      },
    }
    const log = (s: string) => logs.push(JSON.parse(s.slice(s.indexOf(' ') + 1)))
    const modules: Record<string, object> = {}
    const files = [
      'lib/inventory-data.js',
      'lib/inventory.ts',
      'materials.ts',
      'lib/cooking-data.js',
      'lib/cooking.ts',
      'cooking.ts',
    ]
    for (const file of files) {
      const { code } = sucrase.transform(readFileSync(new URL(`../${file}`, LIB), 'utf8'), {
        transforms: file.endsWith('.ts') ? ['typescript', 'imports'] : ['imports'],
        disableESTransforms: true,
        filePath: file,
      })
      const exports = {}
      runInNewContext(code, {
        exports,
        require: (path: string) => modules[nameOf(path)],
        game,
        console: { log },
      })
      modules[nameOf(file)] = exports
    }
    const say = (line: string) => {
      handlers.forEach(fn => fn(line))
      return logs.pop()
    }
    assert.equal(say('cooking preview Item_Fruit_A*5')?.base?.hearts, 5)
    assert.equal(say('inventory search apple')?.count, 5)
    assert.equal(say('cooking preview Item_Fruit_A*6')?.status, 'invalid')
    logs.length = 0
    say('inventory list')
    assert.equal(logs[0]?.matches, 3)
  }
)

test('page cursor, stock merge, abort on load or stalled cursor', options, () => {
  const api = mock()
  api.pouch.list = () => assert.fail('paged reads cannot fall back mid-snapshot')
  api.pouch.material_page = first =>
    first === 0
      ? { next: 51, rows: '0 Item_Fruit_A 2\n' }
      : { next: -1, rows: '254 Item_Fruit_A 3\n' }
  assert.equal(read(api).stock[apple], 5)
  api.pouch.material_page = first =>
    first === 0 ? { next: 51, rows: '0 Item_Fruit_A 2\n' } : undefined
  assert.equal(stockOf.inventory(api).status, 'unavailable')
  api.pouch.material_page = () => ({ next: 0, rows: '' })
  assert.equal(stockOf.inventory(api).status, 'unavailable')
})

test('list and search use localized labels and stable IDs with fallback', options, () => {
  const api = mock()
  api.msg = {
    text: (file, key) => {
      assert.equal(file, 'ActorMsg/PouchContent')
      return key === 'Item_Fruit_A_Name' ? 'Apfel' : undefined
    },
  }
  const now = read(api)
  const all = stockOf.list(now)
  assert.equal(all.status === 'ok' && all.items.length, 3)
  const find = (term: string) => {
    const found = stockOf.search(now, term)
    assert.equal(found.status, 'ok')
    return found.status === 'ok' ? found.matches[0] : undefined
  }
  for (const term of ['Apfel', 'apple', apple]) {
    assert.deepEqual([find(term)?.name, find(term)?.count, find(term)?.label], [apple, 5, 'Apfel'])
  }
  assert.equal(find(meat)?.label, 'Raw Gourmet Meat')
  assert.equal(of(five, now).ingredients?.[0]?.label, 'Apfel')
})
