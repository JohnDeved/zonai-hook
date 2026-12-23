// The example scripts (examples/scripts), as they are and as the plain JavaScript made of them, and new script's template:
// - none has a "frame" handler but the ones listed, and none asks a switch in a frame handler or a timer, through whatever
//   functions and modules: a script is told of a change (onChange). What is left is listed with where it is (its README
//   says why), so one more fails here;
// - what they do with their switches, over a stand-in for the library with a clock of its own and the real prelude: the
//   timers there only while they are needed, the controller given back, a build-up ended.
// node --test tests/examples.test.ts
import assert from 'node:assert/strict'
import { globSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import path from 'node:path'
import test from 'node:test'
import { runInNewContext } from 'node:vm'
import ts from 'typescript'
import { examples, prelude, sucrase } from '../tools/build.ts'

const root = path.resolve(import.meta.dirname, '..')
const SCRIPTS = path.join(root, 'examples/scripts')
const TEMPLATE = path.join(root, 'tools/zonai/templates/script.ts')

/** the frame handlers there are (examples/scripts/README.md says why) */
const FRAMES = ['freecam']
/** where a switch, or a value that is one (0 or 1), is asked in what runs often */
const ASKED = [
  'cart_surf patch: on', // the answer for the call the game makes
  'freecam patch: onMap',
  'freecam patch: onWorld',
  'freecam tick: on', // on a touchpad tap only
  'survival timer: hardcore', // as an empty meter hurts
]

// ---- what runs often, and the switches it asks ----
/** what the function given to it runs on, for what runs often */
const OFTEN: Record<string, string> = {
  'game.after': 'timer',
  'game.later': 'timer',
  'game.patch.hook': 'patch',
  'game.patch.after': 'patch',
  'game.patch.prefix': 'patch',
  'game.patch.postfix': 'patch',
}
const calledOf = (call: ts.CallExpression): string =>
  call.expression.getText().replaceAll(/\s/g, '')
const text = (e: ts.Expression | undefined): string =>
  e && ts.isStringLiteralLike(e) ? e.text : ''
function runsOn(call: ts.CallExpression): string | undefined {
  const called = calledOf(call)
  if (called !== 'game.on') {
    return OFTEN[called]
  }
  const event = text(call.arguments[0])
  return event === 'frame' || event === 'tick' ? event : undefined
}
const isSwitch = (e: ts.Expression): boolean => {
  if (!ts.isCallExpression(e)) {
    return false
  }
  const called = calledOf(e)
  const [, , lo, hi] = e.arguments
  const zeroOrOne = lo?.getText() === '0' && hi?.getText() === '1'
  return (
    called === 'game.switch' ||
    called === 'game.modSwitch' ||
    (called === 'game.value' && zeroOrOne)
  )
}

function each(node: ts.Node, fn: (n: ts.Node) => void): void {
  fn(node)
  node.forEachChild(n => each(n, fn))
}

interface Audit {
  frames: string[]
  asked: string[]
}

/** one script with the modules it imports (each its own program: a script's names are its own, as its context is) */
function auditOne(file: string): Audit {
  const program = ts.createProgram([file], {
    noLib: true,
    allowJs: true,
    noEmit: true,
    types: [],
    target: ts.ScriptTarget.ES2022,
    module: ts.ModuleKind.ESNext,
    moduleResolution: ts.ModuleResolutionKind.Bundler,
    allowImportingTsExtensions: true,
  })
  const checker = program.getTypeChecker()
  const sources = program.getSourceFiles().filter(s => !s.isDeclarationFile)
  /** what is given to a variable after it is made */
  const given = new Map<ts.Symbol, ts.Expression[]>()
  const symbolOf = (id: ts.Identifier): ts.Symbol | undefined => {
    const its = ts.isShorthandPropertyAssignment(id.parent)
      ? checker.getShorthandAssignmentValueSymbol(id.parent)
      : checker.getSymbolAtLocation(id)
    return its && its.flags & ts.SymbolFlags.Alias ? checker.getAliasedSymbol(its) : its
  }
  for (const s of sources) {
    each(s, n => {
      if (
        ts.isBinaryExpression(n) &&
        n.operatorToken.kind === ts.SyntaxKind.EqualsToken &&
        ts.isIdentifier(n.left)
      ) {
        const its = symbolOf(n.left)
        if (its) {
          given.set(its, [...(given.get(its) ?? []), n.right])
        }
      }
    })
  }
  /** the switches named in what node runs, by whatever functions */
  const switchesIn = (node: ts.Node): Set<string> => {
    const found = new Set<string>()
    const seen = new Set<ts.Symbol>()
    const follow = (from: ts.Node): void =>
      each(from, n => {
        const its = ts.isIdentifier(n) ? symbolOf(n) : undefined
        if (!its || seen.has(its)) {
          return
        }
        seen.add(its)
        const made = its.valueDeclaration
        const values = [...(given.get(its) ?? [])]
        if (made && (ts.isVariableDeclaration(made) || ts.isPropertyAssignment(made))) {
          values.push(...(made.initializer ? [made.initializer] : []))
        } else if (made && (ts.isFunctionDeclaration(made) || ts.isMethodDeclaration(made))) {
          follow(made)
        }
        for (const v of values) {
          if (isSwitch(v)) {
            found.add(its.name)
          } else {
            follow(v)
          }
        }
      })
    follow(node)
    return found
  }
  const frames: string[] = []
  const asked = new Set<string>()
  for (const s of sources) {
    const name = path.basename(s.fileName).replace(/\.[jt]s$/, '')
    each(s, n => {
      const on = ts.isCallExpression(n) ? runsOn(n) : undefined
      if (!on || !ts.isCallExpression(n)) {
        return
      }
      if (on === 'frame') {
        frames.push(name)
      }
      for (const argument of n.arguments) {
        switchesIn(argument).forEach(its => asked.add(`${name} ${on}: ${its}`))
      }
    })
  }
  return { frames, asked: [...asked].toSorted() }
}

function audit(files: string[]): Audit {
  const all = files.map(auditOne)
  const merged = (of: (a: Audit) => string[]) => [...new Set(all.flatMap(of))].toSorted()
  return { frames: merged(a => a.frames), asked: merged(a => a.asked) }
}

const inFolder = <T>(run: (folder: string) => T): T => {
  const folder = mkdtempSync(path.join(tmpdir(), 'zonai-examples-'))
  try {
    return run(folder)
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
}
const codeIn = (folder: string): string[] =>
  globSync('{*,lib/*}.{ts,js}', { cwd: folder })
    .filter(f => !f.endsWith('.d.ts') && !f.endsWith('-data.js'))
    .map(f => path.join(folder, f))

test('no example polls: no frame handler, no switch asked in one or in a timer, but those listed', () => {
  const files = codeIn(SCRIPTS)
  assert.ok(files.length > 15)
  assert.deepEqual(audit([...files, TEMPLATE]), { frames: FRAMES, asked: ASKED })
})

test('nor the plain JavaScript made of them', () => {
  inFolder(folder => {
    examples(folder)
    const files = codeIn(folder)
    assert.equal(files.length, codeIn(SCRIPTS).filter(f => f.endsWith('.ts')).length)
    assert.deepEqual(audit(files), { frames: FRAMES, asked: ASKED })
  })
})

test('polling is found, however it is wrapped', () => {
  const head = "const on = game.switch('A')\nconst mode = game.value('m', 'M', 0, 1, 0)\n"
  const seconds = "const s = game.value('s', 'S', 5, 600, 60)\n"
  const POLLS: Record<string, string> = {
    'frame: on': "game.on('frame', () => { if (on()) work() })",
    'frame: mode':
      "function wish() { return mode() }\nconst frame = () => wish()\ngame.on('frame', frame)",
    'timer: on': 'function again() { game.after(16, again); step() }\nconst step = () => on()',
    'timer: mode': 'let f\nf = () => mode()\nconst loop = () => { game.later(loop); f() }',
    'tick: read': "const o = { read: on }\nconst read = o.read\ngame.on('tick', () => read())",
    'patch: on': "game.patch.hook('a_place', () => on())",
    'timer: far': "import { far } from './lib/far'\nfunction turn() { far(); game.after(9, turn) }",
  }
  inFolder(folder => {
    mkdirSync(path.join(folder, 'lib'))
    const put = (name: string, code: string) => {
      const file = path.join(folder, name)
      writeFileSync(file, code)
      return file
    }
    put('lib/far.ts', "const far_ = game.switch('B')\nexport const far = () => far_()\n")
    for (const [what, code] of Object.entries(POLLS)) {
      const { asked } = audit([put('bad.ts', head + code)])
      assert.equal(asked.length, 1, `${what}: ${asked.join(', ')}`)
      assert.ok(asked[0]?.startsWith(`bad ${what.split(' ')[0]}`), asked[0])
    }
    const told = 'on.onChange(is => { if (is) game.after(s() * 1000, () => work()) })'
    assert.deepEqual(audit([put('good.ts', head + seconds + told)]), { frames: [], asked: [] })
  })
})

// ---- what they do ----
type Fn = (...a: unknown[]) => unknown
interface Live {
  (): unknown
  onChange(fn: Fn): boolean
}

/** an example in a stand-in for the library: frame(ms) plays one after so long, as files.m's */
function play(name: string, more: Record<string, unknown> = {}) {
  let now = 1_000_000
  let soonest = Infinity
  let first = true
  let live = true
  const calls: unknown[][] = []
  const on = new Map<string, Fn[]>()
  const due: Fn[] = []
  const slots: { key: string; now: () => unknown; told: unknown; fns: Fn[]; own: boolean }[] = []
  const set = new Map<string, unknown>()
  const note =
    (what: string, answer?: unknown): Fn =>
    (...a) => {
      calls.push([what, ...a])
      return answer
    }
  const reader = (key: string, start: unknown, own: boolean): Live => {
    set.set(key, start)
    const read = () => (own ? live && set.get(key) : set.get(key))
    const slot = { key, now: read, told: undefined as unknown, fns: [] as Fn[], own }
    slots.push(slot)
    return Object.assign(read, { onChange: (fn: Fn) => slot.fns.push(fn) > 0 })
  }
  const answers = (what: string) => new Proxy({}, { get: (_, n) => note(`${what}.${String(n)}`) })
  const game: Record<string, unknown> = {
    enums: { name: note('name'), members: note('members') },
    node: { state: note('state'), stop: note('stop') },
    __node: (n: string) => (n.includes('GetCurrentTime') ? { Hour: 12, Minute: 0 } : {}),
    __due: (fn: Fn) => due.push(fn),
    __wake: (at: number) => {
      soonest = at < soonest ? at : soonest
    },
    on: (event: string, fn: Fn) => on.set(event, [...(on.get(event) ?? []), fn]),
    switch: (_: string, key = 'on') => reader(key, true, true),
    value: (key: string, _: string, lo: number, hi: number, start: number) => {
      assert.ok(lo < hi)
      return reader(key, start, false)
    },
    gd: { fake: note('fake'), unfake: note('unfake') },
    mem: { __read: note('read') },
    pouch: { list: note('list') },
    map: { icon_add: note('icon_add'), icon_move: note('icon_move') },
    note: note('note'),
    hud: { set: note('hud.set'), clear: note('hud.clear') },
    keep: (_: string, init: unknown) => init,
    store: answers('store'),
    patch: answers('patch'),
    ...more,
  }
  const Clock = { now: () => now }
  const world = { Date: Clock, console: { log: () => {} }, game }
  runInNewContext(prelude(), world)(game)
  const load = (file: string): unknown => {
    const js = sucrase.transform(readFileSync(file, 'utf8'), {
      transforms: ['typescript', 'imports'],
      disableESTransforms: true,
      filePath: file,
    }).code
    const exports = {}
    const require = (spec: string) =>
      load(path.resolve(path.dirname(file), `${spec.replace(/\.ts$/, '')}.ts`))
    runInNewContext(`(function (exports, require) {${js}\n})`, world)(exports, require)
    return exports
  }
  load(path.join(SCRIPTS, `${name}.ts`))
  const say = (event: string, ...a: unknown[]) => {
    if (live) {
      on.get(event)?.forEach(fn => fn(...a))
    }
  }
  const tell = (own: boolean) => {
    for (const s of slots) {
      const v = s.now()
      if (s.own === own && v !== s.told && (live || (own && s.told !== undefined))) {
        s.told = v
        s.fns.forEach(fn => fn(v))
      }
    }
  }
  let woken = 0
  const frame = (ms = 16): void => {
    now += ms
    if (first && live) {
      first = false
      say('ready')
    }
    tell(true)
    tell(false)
    if (live && now >= soonest) {
      woken++
      soonest = Infinity
      due.forEach(fn => fn())
    }
    say('frame')
  }
  return {
    game,
    calls,
    say,
    frame,
    /** so many seconds of 60 frames */
    seconds: (n: number) => {
      for (let i = 0; i < n * 60; i++) {
        frame(1000 / 60)
      }
    },
    set: (key: string, v: unknown) => set.set(key, v),
    scripts: (is: boolean) => {
      live = is
    },
    /** how often a timer had JavaScript run since the last time */
    woken: () => {
      const n = woken
      woken = 0
      return n
    },
    count: (what: string) => calls.filter(([w]) => w === what).length,
    waiting: () => soonest < Infinity,
  }
}

test('where.ts: a timer looks, the notes as often as the value says, a crossing within a look', () => {
  let pos: number[] | undefined
  const p = play('where', { player: { pos: () => pos } })
  p.seconds(5)
  assert.equal(p.count('note'), 0)
  assert.ok(p.woken() <= 20)
  pos = [1, 2, 3]
  p.seconds(1)
  assert.deepEqual(p.calls, [['note', 'Link at 1, 2, 3']])
  p.seconds(58)
  assert.equal(p.count('note'), 1)
  p.seconds(2)
  assert.equal(p.count('note'), 2)
  pos = [1, -500, 3]
  p.seconds(0.3)
  assert.deepEqual(p.calls.at(-1), ['note', 'Below the surface'])
  p.set('seconds', 5)
  const notes = () => p.calls.filter(([, t]) => String(t).startsWith('Link at')).length
  p.seconds(5.3)
  assert.equal(notes(), 3)
  p.seconds(5.3)
  assert.equal(notes(), 4)
})

function bow() {
  const own: { slope?: Fn; off?: Fn } = {}
  const p = play('bow_trigger', {
    dualsense: {
      onSlope: (fn: Fn) => {
        own.slope = fn
      },
      onOff: (fn: Fn) => {
        own.off = fn
      },
      slope: (...a: unknown[]) => p.calls.push(['slope', ...a]),
    },
  })
  p.frame()
  const draw = () => own.slope?.({ trigger: 7, start: 1, end: 2, lo: 10, hi: 100 })
  const strengths = () => p.calls.filter(([w]) => w === 'slope').map(a => Number(a[5]))
  return { ...p, draw, strengths, letGo: () => own.off?.(7) }
}

test('bow_trigger.ts: twelve steps, all of it at the end; the game ending it, none after', () => {
  const b = bow()
  assert.equal(b.waiting(), false)
  assert.equal(b.draw(), true)
  b.seconds(1)
  const all = b.strengths()
  assert.equal(all.length, 12)
  assert.deepEqual(
    all,
    all.toSorted((x, y) => x - y)
  )
  assert.equal(all.at(-1), 100)
  assert.equal(b.waiting(), false)
  b.set('on', false)
  b.frame()
  assert.equal(b.strengths().length, 12)
  b.set('on', true)
  b.frame()
  b.draw()
  b.frame(45)
  b.letGo()
  const then = b.strengths().length
  b.seconds(1)
  assert.equal(b.strengths().length, then)
})

test('bow_trigger.ts: switched off within a build-up, itself or Scripts: all of it at once', () => {
  for (const scripts of [false, true]) {
    const b = bow()
    b.draw()
    b.frame(45)
    const before = b.strengths().length
    if (scripts) {
      b.scripts(false)
    } else {
      b.set('on', false)
    }
    b.frame()
    assert.deepEqual(b.strengths().slice(before), [100])
    assert.equal(b.draw(), false)
    b.scripts(true)
    b.seconds(1)
    assert.equal(b.strengths().length, before + 1)
  }
})

function survival() {
  return play('survival', {
    player: { actor: () => 1, stamina: () => undefined, life: () => ({ now: 12, max: 12 }) },
  })
}

test('survival.ts: its timers there only while it is on, one of each', () => {
  const p = survival()
  const kept = () => p.count('store.set')
  p.frame()
  assert.equal(kept(), 1) // at once, as it starts
  assert.equal(p.count('hud.set'), 3)
  p.seconds(5)
  assert.ok(kept() >= 5 && kept() <= 6)
  p.woken()
  p.set('on', false)
  p.frame()
  assert.equal(p.calls.at(-1)?.[0], 'hud.clear')
  const [off, cleared] = [kept(), p.count('hud.clear')]
  p.seconds(5)
  assert.equal(kept(), off)
  assert.equal(p.count('hud.clear'), cleared)
  assert.ok(p.woken() <= 1) // the time asked for before; nothing is left to run
  assert.equal(p.waiting(), false)
  p.say('menu_open')
  p.say('command', 'survival')
  assert.equal(p.count('hud.set'), 3 * off) // off: no event shows it
  p.say('menu_close')
  for (let i = 0; i < 6; i++) {
    p.set('on', i % 2 === 1)
    p.frame()
  }
  const back = kept()
  p.seconds(5)
  assert.ok(kept() - back >= 4 && kept() - back <= 5)
})

test('survival.ts: Scripts off takes it out of the picture, on again it goes on', () => {
  const p = survival()
  p.frame()
  p.scripts(false)
  p.frame()
  assert.equal(p.calls.at(-1)?.[0], 'hud.clear')
  const off = p.count('store.set')
  p.seconds(3)
  assert.equal(p.count('store.set'), off)
  p.scripts(true)
  p.frame()
  assert.equal(p.count('store.set'), off + 1)
  assert.equal(p.calls.at(-1)?.[0], 'hud.set')
})

const CAMERA = 0x1000
function freecam() {
  let hook: Fn | undefined
  let at = 0
  const own = { places: [] as unknown[] }
  const mem = {
    __read: () => [],
    u64: () => CAMERA,
    f32: () => 0.8,
    set_f32: () => 1,
    set_f64: () => 1,
    set_vec3: () => 1,
  }
  const p = play('freecam', {
    mem,
    offsets: new Proxy({}, { get: () => 0 }),
    buttons: { PLUS: 1, A: 2 },
    keys: { DIGIT_0: 29 },
    upstream: () => 0x2000,
    input: { free: () => true },
    pad: {
      take: (is: boolean) => p.calls.push(['take', is]),
      read: () => ({ at: ++at, held: 0, pressed: 0, lx: 0, ly: 0, rx: 0, ry: 0, lt: 0, rt: 0 }),
    },
    patch: {
      hook: (place: string, fn: Fn) => {
        own.places.push(place)
        hook = place === 'lookat_camera_update_site' ? fn : hook
      },
      prefix: () => {},
      after: () => {},
    },
  })
  const ctx = { x: () => CAMERA, d: (i: number) => i, setD: () => {}, setS: () => {} }
  /** frames of a running world: the camera's hook, then the frame; Scripts off, no hook */
  const world = (n = 1, hooked = true) => {
    for (let i = 0; i < n; i++) {
      if (hooked) {
        hook?.(ctx)
      }
      p.frame()
    }
  }
  const takes = () => p.calls.filter(([w]) => w === 'take').map(([, is]) => is)
  return { ...p, world, takes, key: () => p.say('key', 29) }
}

test('freecam.ts: switched off in flight, itself or Scripts: the controller back at once', () => {
  for (const scripts of [false, true]) {
    const f = freecam()
    f.world(3)
    assert.deepEqual(f.takes(), [])
    f.key()
    f.world(5)
    assert.deepEqual(f.takes(), [true])
    if (scripts) {
      f.scripts(false)
    } else {
      f.set('on', false)
    }
    f.world(1, false)
    assert.deepEqual(f.takes(), [true, false])
    f.world(20, !scripts)
    if (!scripts) {
      f.key() // off: no take-off
      f.world(5)
    }
    f.scripts(true)
    f.set('on', true)
    f.world(20)
    assert.deepEqual(f.takes(), [true, false]) // landed, and it stays so
    f.key()
    f.world(5)
    assert.deepEqual(f.takes(), [true, false, true])
  }
})

test('freecam.ts: the world standing gives the controller back, one slow frame does not', () => {
  const f = freecam()
  f.world(3)
  f.key()
  f.world(5)
  f.frame(400)
  assert.deepEqual(f.takes(), [true])
  f.world(3)
  for (let i = 0; i < 20; i++) {
    f.frame() // no camera update: the map, a load
  }
  assert.deepEqual(f.takes(), [true, false])
  f.world(3)
  assert.deepEqual(f.takes(), [true, false, true])
  f.say('menu_open')
  f.frame()
  assert.deepEqual(f.takes(), [true, false, true, false])
})

test("the prelude: a node's then is looked at until it is done, then nothing is", () => {
  let busy = true
  const p = play('recipes', {
    node: { state: () => (busy ? '1: busy after' : '1: success, done'), stop: () => 1 },
    __node: () => 1,
  })
  p.frame()
  p.woken()
  p.seconds(1)
  assert.equal(p.woken(), 0)
  let done = 0
  const { execute } = p.game as { execute: { WmSetTime(a: object): { then(fn: Fn): void } } }
  // oxlint-disable-next-line promise/catch-or-return -- the script API's then, no promise
  execute.WmSetTime({}).then(() => done++)
  p.seconds(0.5)
  assert.equal(p.woken(), 30)
  busy = false
  p.seconds(0.5)
  assert.equal(done, 1)
  assert.equal(p.woken(), 1)
  assert.equal(p.waiting(), false)
})
