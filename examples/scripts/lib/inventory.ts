// Inventory SDK for the Material pouch. No recipe dependency or command registration.
import { pouch } from './inventory-data.js'

/** the pouch's materials at one moment, or why there are none */
export type Snapshot =
  | { status: 'ok'; stock: Record<string, number>; labels?: Record<string, string> }
  | { status: 'unavailable' }

export interface Listed {
  name: string
  label: string
  count: number
  uses: string[]
  fuseTags: string[]
  fuseDamage: number | null
}

export interface Unit {
  name: string
  count: number
}

export interface Ingredient extends Unit {
  label: string
  owned?: number
}

export type Plan =
  | { status: 'ok' | 'unknown' | 'shortage'; items: Ingredient[] }
  | { status: 'invalid' | 'unavailable'; items?: undefined }

/** what inventory() asks of the game: a part of it, so a test can stand in */
export interface InventoryApi {
  player: { pos(): unknown }
  gd: { size(path: string): number }
  msg?: { text(file: string, label: string): string | undefined }
  pouch: {
    list(category: 'Material'): string | undefined
    item(category: 'Material', index: number): Unit | undefined
    material_page?(first: number): { next: number; rows: string } | undefined
  }
}

const inPouch = (name: string): boolean => typeof name === 'string' && Object.hasOwn(pouch, name)
const metaOf = (name: string) => (inPouch(name) ? pouch[name] : undefined)
const label = (name: string): string => metaOf(name)?.label ?? name

export function list(
  snapshot: Snapshot | undefined
): { status: 'ok'; items: Listed[] } | { status: 'unavailable' } {
  if (snapshot?.status !== 'ok') {
    return { status: 'unavailable' }
  }
  const items: Listed[] = []
  for (const [name, count] of Object.entries(snapshot.stock)) {
    if (!(count > 0)) {
      continue
    }
    const meta = metaOf(name)
    items.push({
      name,
      label: snapshot.labels?.[name] || label(name),
      count,
      uses: [...(meta?.uses ?? [])],
      fuseTags: [...(meta?.fuseTags ?? [])],
      fuseDamage: meta?.fuseDamage ?? null,
    })
  }
  return { status: 'ok', items }
}

export function search(
  snapshot: Snapshot | undefined,
  term = ''
): { status: 'ok'; matches: Listed[] } | { status: 'unavailable' } {
  const result = list(snapshot)
  if (result.status !== 'ok') {
    return result
  }
  const q = term.trim().toLowerCase()
  const matches = result.items.filter(x =>
    [x.name, x.label, label(x.name), ...x.uses, ...x.fuseTags].some(k =>
      k.toLowerCase().includes(q)
    )
  )
  return { status: 'ok', matches }
}

type Add = (name: string | undefined, count: number) => void

/** every page of the pouch's materials; false when one is not as it should be (a load, a cursor that stands still) */
function pages(
  page: NonNullable<InventoryApi['pouch']['material_page']>,
  n: number,
  add: Add
): boolean {
  for (let first = 0; first !== -1;) {
    const got = page(first)
    if (!got || !Number.isInteger(got.next)) {
      return false
    }
    if (got.next !== -1 && (got.next <= first || got.next >= n)) {
      return false
    }
    for (const line of got.rows.split('\n')) {
      const [, name, count] = line.split(' ')
      add(name, Number(count))
    }
    first = got.next
  }
  return true
}

// pouch.list uses a 4096-byte buffer. Discard a partial final line and continue after the last complete slot,
// including holes in a sorted pouch.
function lines(api: InventoryApi, n: number, add: Add): void {
  const text = api.pouch.list('Material') || ''
  let next = 0
  for (const line of text.split('\n').slice(0, -1)) {
    const [index, name, count] = line.split(' ')
    add(name, Number(count))
    next = Number(index) + 1
  }
  if (!text || text.length >= 4095 || !text.endsWith('\n')) {
    for (let i = next; i < n; i++) {
      const row = api.pouch.item('Material', i)
      if (row) {
        add(row.name, row.count)
      }
    }
  }
}

export function inventory(api: InventoryApi = game): Snapshot {
  if (!api.player.pos()) {
    return { status: 'unavailable' }
  }
  const n = api.gd.size('Pouch.Material.Content')
  if (!Number.isInteger(n) || n < 1 || n > 255) {
    return { status: 'unavailable' }
  }
  const stock: Record<string, number> = Object.create(null)
  const labels: Record<string, string> = Object.create(null)
  const add: Add = (name, count) => {
    if (!name || !Number.isSafeInteger(count) || count <= 0) {
      return
    }
    stock[name] = (stock[name] || 0) + count
    labels[name] = api.msg?.text('ActorMsg/PouchContent', `${name}_Name`) || label(name)
  }
  if (typeof api.pouch.material_page === 'function') {
    const page = (first: number) => api.pouch.material_page?.(first)
    return pages(page, n, add) ? { status: 'ok', stock, labels } : { status: 'unavailable' }
  }
  lines(api, n, add)
  return { status: 'ok', stock, labels }
}

const isUnit = (row: Unit | null | undefined): row is Unit =>
  typeof row?.name === 'string' && Number.isInteger(row.count) && row.count >= 1

export function batch(
  request: readonly (Unit | null | undefined)[],
  accepts: (name: string) => boolean = inPouch
): Plan {
  if (!Array.isArray(request) || request.length === 0 || request.length > 5) {
    return { status: 'invalid' }
  }
  const counts = new Map<string, number>()
  let total = 0
  for (const row of request as readonly (Unit | null | undefined)[]) {
    if (!isUnit(row) || total + row.count > 5) {
      return { status: 'invalid' }
    }
    total += row.count
    counts.set(row.name, (counts.get(row.name) || 0) + row.count)
  }
  const items = Array.from(counts, ([name, count]) => ({ name, label: label(name), count }))
  return { status: items.every(x => accepts(x.name)) ? 'ok' : 'unknown', items }
}

export function check(plan: Plan, snapshot: Snapshot | undefined): Plan {
  if (plan.status !== 'ok') {
    return plan
  }
  if (snapshot?.status !== 'ok') {
    return { status: 'unavailable' }
  }
  const items = plan.items.map(({ name, label: said, count }) => ({
    name,
    count,
    label: snapshot.labels?.[name] || said,
    owned: snapshot.stock[name] || 0,
  }))
  return { status: items.every(x => x.owned >= x.count) ? 'ok' : 'shortage', items }
}
