// The scripts' side of the public contract against its sources, from what runtime_test wrote (tests/parity/README.md):
//   node tests/parity/check.ts <runtime folder> [<folder with the prepared dragon and armor data>]
// - contract.txt names every function of the public headers (the host's, the nodes', the surfaces') once: the scripts'
//   way to it, which must be in the runtime, or why it stays C's; a new one in a header fails till it is there, and so
//   does one marked as a gap.
// - the typings: every name of the runtime's game object is in game.d.ts and the other way round, natives and all;
//   generated typings current (tools/gen/reference.py makes them from the same natives.def, events.def and headers).
// - the examples' overlays: the dragons' six lines and six chasms, the armor's places and IDs, by the prepared data.
import { readFileSync } from 'node:fs'
import path from 'node:path'
import ts from 'typescript'

interface Shape {
  [name: string]: string | Shape
}

const [run = '', prepared] = process.argv.slice(2)
const root = path.resolve(import.meta.dirname, '../..')
const read = (f: string) => readFileSync(path.join(root, f), 'utf8')
const wrote = (f: string) => readFileSync(path.join(run, f), 'utf8')
let bad = 0
const fail = (what: string): void => {
  bad++
  console.log(`FAIL ${what}`)
}
const shape: Shape = JSON.parse(wrote('shape.json'))
/** what the runtime has at "game.map.icon_add" */
const at = (name: string) => {
  let o: string | Shape | undefined = shape
  for (const k of name.split('.').slice(1)) {
    o = typeof o === 'object' ? o[k] : undefined
  }
  return o
}

// ---- the headers' functions ----
const bare = (text: string) =>
  text.replaceAll(/\/\*[\s\S]*?\*\//g, ' ').replaceAll(/\/\/.*$/gm, ' ')
/** a typedef struct's body, "" when the header has none of that name */
const structOf = (file: string, type: string): string => {
  const text = bare(read(file))
  const end = text.search(new RegExp(String.raw`\}\s*${type}\s*;`))
  return end < 0 ? '' : text.slice(text.lastIndexOf('typedef struct', end), end)
}
/** its function pointers */
const members = (file: string, type: string): string[] => {
  const body = structOf(file, type)
  if (!body) {
    fail(`${file}: no ${type}`)
  }
  return [...body.matchAll(/\(\*(\w+)\)\s*\(/g)].map(m => String(m[1])).filter(n => n !== 'fn')
}
const HEADERS: Record<string, string> = {
  ZNHost: 'include/zonai/zonai.h',
  ZNNodes: 'include/zonai/sdk.h',
  GDFields: 'include/zonai/sdk.h',
  ZNBulkMarkers: 'include/zonai/bulk_markers.h',
  ZNMapIcons: 'include/zonai/map_icons.h',
  EntityFeed: 'include/zonai/entity_feed.h',
  EntitySource: 'include/zonai/entity_feed.h',
}
const LIBRARY_ONLY = new Set(['ZNMod', 'ZNSite']) // how a C library registers itself and its patches

const publicNames = new Set(
  Object.entries(HEADERS).flatMap(([type, file]) => members(file, type).map(m => `${type}.${m}`))
)
for (const m of bare(read('include/zonai/sdk.h')).matchAll(
  /^static inline [\w *]*?\b(sdk_\w+)\(/gm
)) {
  publicNames.add(String(m[1]))
}
for (const file of new Set(Object.values(HEADERS))) {
  for (const [, type = ''] of bare(read(file)).matchAll(/\}\s*(\w+)\s*;/g)) {
    if (
      /\(\*\w+\)\s*\(/.test(structOf(file, type)) &&
      !(type in HEADERS) &&
      !LIBRARY_ONLY.has(type)
    ) {
      fail(`${file}: ${type} has functions, check.ts does not know it`)
    }
  }
}

type How = 'js' | 'native' | 'gap'
const contract = new Map<string, { how: How; what: string }>()
for (const line of read('tests/parity/contract.txt').split('\n')) {
  if (!line.trim() || line.startsWith('#')) {
    continue
  }
  const [, name, how, what] = /^(\S+)\s+(js|native|gap)\s+(.+)$/.exec(line) ?? []
  if (!name || !how || !what) {
    fail(`contract.txt: ${line}`)
  } else if (contract.has(name)) {
    fail(`contract.txt: ${name} twice`)
  } else {
    contract.set(name, { how: how as How, what })
  }
}
const count: Record<How, number> = { js: 0, native: 0, gap: 0 }
for (const name of publicNames) {
  if (!contract.has(name)) {
    fail(`${name}: public, but contract.txt does not say how scripts have it`)
  }
}
for (const [name, { how, what }] of contract) {
  if (!publicNames.has(name)) {
    fail(`contract.txt: ${name}: not in the headers`)
  }
  count[how]++
  const [ways = ''] = what.split(' (')
  for (const way of how === 'js' ? ways.split(', ') : []) {
    if (at(way) === undefined) {
      fail(`${name}: ${way} is not in the runtime`)
    }
  }
}

// ---- the typings and the runtime ----
const defined = (file: string, what: string) =>
  [...read(file).matchAll(new RegExp(String.raw`^${what}\((\w+), (\w*)`, 'gm'))].map(m => ({
    first: String(m[1]),
    second: String(m[2]),
  }))
const natives = defined('include/zonai/natives.def', 'NATIVE')
const events = defined('include/zonai/events.def', 'EVENT')

const typings = path.join(root, 'types/game.d.ts')
const program = ts.createProgram([typings], {
  target: ts.ScriptTarget.ES2022,
  lib: ['lib.es2022.d.ts'],
  types: [],
  strict: true,
})
const checker = program.getTypeChecker()
const source = program.getSourceFile(typings) as ts.SourceFile
const typeNamed = (name: string): ts.Type => {
  const found = checker
    .getSymbolsInScope(source, ts.SymbolFlags.Interface)
    .find(s => s.name === name)
  if (!found) {
    throw new Error(`game.d.ts: no ${name}`)
  }
  return checker.getDeclaredTypeOfSymbol(found)
}
const typed = (type: ts.Type) =>
  new Map(
    checker
      .getPropertiesOfType(type)
      .map(s => [s.name, checker.getTypeOfSymbolAtLocation(s, source)])
  )
// the proxies make their names as they are asked for; their typings come from the same lists (nodes.txt, enums.txt)
const OPEN = new Set([
  'query',
  'oneshot',
  'execute',
  'trigger',
  'hold',
  'seq',
  'data',
  'enum',
  'dualsense.slope',
])
const INNER = new Set(['mem.__read']) // the runtime's own, not for scripts

function compare(type: ts.Type, have: Shape, where: string): void {
  const want = typed(type)
  for (const k of want.keys()) {
    if (have[k] === undefined) {
      fail(`game.${where}${k}: typed, not in the runtime`)
    }
  }
  for (const [k, v] of Object.entries(have)) {
    const name = `${where}${k}`
    const its = want.get(k)
    if (INNER.has(name)) {
      continue
    }
    if (!its) {
      fail(`game.${name}: in the runtime, not typed`)
    } else if (typeof v === 'object' && !OPEN.has(name)) {
      compare(its, v, `${name}.`)
    }
  }
}
compare(typeNamed('Game'), shape, '')
const heard = typed(typeNamed('Events'))
for (const { first } of events) {
  if (!heard.has(first)) {
    fail(`event ${first}: not typed`)
  }
}
for (const { first: area, second: name } of natives) {
  // (node.run is game.node itself)
  const way = area === 'node' && name === 'run' ? 'game.node' : `game.${area}.${name}`
  if (at(way) === undefined) {
    fail(`native ${area}.${name}: not in the runtime`)
  }
}
console.log(
  `typings: ${natives.length} natives, ${events.length} events, ${Object.keys(shape).length} parts of game`
)

// ---- the examples ----
interface Marker {
  at: number[]
  layer: number
  label: string
  armor: string[][]
}
interface Route {
  layer: number
  xz: number[]
}

const routeOf = (r: string[]): Route => ({ layer: Number(r[1]), xz: r.slice(5).map(Number) })
const overlay = (name: string) => {
  const rows = wrote(name)
    .split('\n')
    .map(l => l.split('\t'))
  const markers: Marker[] = []
  for (const r of rows) {
    if (r[0] === 'item') {
      markers.at(-1)?.armor.push(r.slice(2))
    } else if (/^-?\d/.test(r[0] ?? '')) {
      const place = r.slice(0, 3).map(Number)
      markers.push({ at: place, layer: Number(r[3]), label: r[5] ?? '', armor: [] })
    }
  }
  return { markers, routes: rows.filter(r => r[0] === 'route').map(routeOf) }
}
const apart = (a: number[], b: number[]) => Math.hypot(...a.map((v, i) => v - Number(b[i])))
const pairs = (xz: number[]): [number, number][] =>
  Array.from({ length: xz.length / 2 }, (_, i) => [Number(xz[2 * i]), Number(xz[2 * i + 1])])

const dragons = overlay('dragon_routes.tsv')
const chasms = dragons.markers.filter(m => m.layer === 1)
const under = dragons.markers.filter(m => m.layer === 2)
if (dragons.routes.length !== 6 || chasms.length !== 6 || under.length !== 6) {
  fail('dragon_routes: six lines, six chasms on the surface, six places in the Depths')
}
if (dragons.routes.filter(r => r.layer === 1).length !== 3) {
  fail('dragon_routes: one line of each on the surface, one in the Depths')
}
for (const name of ['Dinraal', 'Naydra', 'Farosh']) {
  for (const way of ['Enter Depths', 'Exit Depths']) {
    const [chasm, ...more] = chasms.filter(m => m.label.startsWith(`${name} - ${way}: `))
    const below = under.filter(m => m.label === chasm?.label)
    if (!chasm || more.length > 0 || below.length !== 1) {
      fail(`dragon_routes: ${name} - ${way}`)
    }
  }
}
// in the Depths each marker is an end of a line on either map: where the way is cut, not the chasm's own place
const ends = (layer: number) =>
  dragons.routes.filter(r => r.layer === layer).flatMap(r => [r.xz.slice(0, 2), r.xz.slice(-2)])
for (const { at: place, label } of under) {
  const xz = [Number(place[0]), Number(place[2])]
  const cuts = [1, 2].map(layer => ends(layer).filter(end => apart(end, xz) < 0.002).length)
  if (cuts.some(n => n !== 1) || !Number.isNaN(place[1])) {
    fail(`dragon_routes: ${label}: not where the way is cut`)
  }
}
if (/Light|Zelda|Tears|0005|Naruto/i.test(wrote('dragon_routes.tsv'))) {
  fail('dragon_routes: a spoiler')
}
for (const f of [
  'dragon_positions.ts',
  'dragon_routes.ts',
  'missing_armor.ts',
  'lib/armor_access.ts',
  'lib/dragons.ts',
  'lib/rails.ts',
]) {
  const code = read(`examples/scripts/${f}`)
    .split('\n')
    .filter(l => !l.trimStart().startsWith('//') && !l.trimStart().startsWith('*'))
    .filter(l => !l.trimStart().startsWith('/**'))
  if (/\d{3,}\.\d+|\d{15,}|Armor_\d/.test(code.join('\n'))) {
    fail(`${f}: a place or an ID written into the example`)
  }
}

/** how far a line's places are from another line at most */
function off(xz: number[], other: number[]): number {
  const line = pairs(other)
  const to = ([x, z]: [number, number]) => {
    let best = Infinity
    line.slice(1).forEach(([bx, bz], k) => {
      const [ax, az] = line[k] as [number, number]
      const l = (bx - ax) ** 2 + (bz - az) ** 2
      const along = l ? ((x - ax) * (bx - ax) + (z - az) * (bz - az)) / l : 0
      const u = Math.min(Math.max(along, 0), 1)
      best = Math.min(best, Math.hypot(x - ax - u * (bx - ax), z - az - u * (bz - az)))
    })
    return best
  }
  return Math.max(...pairs(xz).map(to))
}

interface Transition {
  label: string
  x: number
  y: number
  z: number
}
interface Piece extends Transition {
  layer: number
  armor_ids: Record<string, string[]>
}

function dragonsAsPrepared(folder: string): void {
  const file = (f: string) => readFileSync(path.join(folder, f), 'utf8')
  for (const t of JSON.parse(file('dragon-chasm-transitions.json')) as Transition[]) {
    const m = chasms.find(q => q.label === t.label)
    if (!m || apart(m.at, [t.x, t.y, t.z]) > 0.002) {
      fail(`dragon_routes: ${t.label}`)
    }
  }
  const lines = file('armor-plus-dragon-routes.tsv')
    .split('\n')
    .map(l => l.split('\t'))
    .filter(r => r[0] === 'route')
    .map(routeOf)
  const most = Math.max(
    ...lines.map(r =>
      Math.min(...dragons.routes.filter(q => q.layer === r.layer).map(q => off(r.xz, q.xz)))
    )
  )
  if (lines.length !== 6 || most > 5) {
    fail(`dragon_routes: ${lines.length} prepared lines, ${most.toFixed(1)} m apart`)
  }
  console.log(
    `dragons: the six chasms as prepared, the lines within ${most.toFixed(2)} m of the six seen live`
  )
}

const idsOf = (ids: string[]) => ids.toSorted().join(' ')
function armorAsPrepared(folder: string): void {
  const armor = overlay('missing_armor.tsv')
  const pieces: Piece[] = JSON.parse(
    readFileSync(path.join(folder, 'missing-armor-manifest.json'), 'utf8')
  )
  const all = pieces.flatMap(e =>
    Object.entries(e.armor_ids).map(([name, ids]) => ({ e, name, ids }))
  )
  const none: string[] = []
  for (const { e, name, ids } of all) {
    const m = armor.markers.find(
      q =>
        apart(q.at, [e.x, e.y, e.z]) <= 0.01 &&
        q.armor.length === 1 &&
        idsOf(q.armor[0] ?? []) === idsOf(ids)
    )
    if (!m) {
      none.push(name)
    } else if (m.layer !== e.layer || !m.label.startsWith(name)) {
      fail(`missing_armor: ${name}: ${m.label} on layer ${m.layer}`)
    }
  }
  const same = all.length - none.length
  if (same < 77) {
    fail(`missing_armor: ${same} of the prepared pieces at their places`)
  }
  console.log(
    `armor: ${armor.markers.length} places; ${same} of the ${all.length} prepared pieces there with the same IDs, ` +
      `not in the map files: ${none.join(', ')}`
  )
}

if (prepared) {
  dragonsAsPrepared(prepared)
  armorAsPrepared(prepared)
}
for (const [name, { how, what }] of contract) {
  if (how === 'gap') {
    fail(`${name}: a gap in the scripts' gameplay SDK: ${what}`)
  }
}
const host = [...contract.values()].filter(
  c => c.how === 'native' && c.what.startsWith('host: ')
).length
console.log(
  `contract: ${publicNames.size} functions of the headers: ${count.js} as scripts have them, ` +
    `${count.native} C's by intent (${host} the host's own workings), ${count.gap} gaps`
)
process.exit(bad ? 1 : 0)
