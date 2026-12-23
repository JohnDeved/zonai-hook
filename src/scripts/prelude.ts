// JavaScript over the natives, run in each script's context before the script (context.m): what game has beyond the
// functions made in C. prelude.inc is made from it (npm run build): its types taken out, as C strings. The scripts see
// it by game.base.d.ts and the typings' generated part; here game is still being put together, so it is loose.

// oxlint-disable-next-line typescript/no-explicit-any -- the natives as C gives them: any arguments, any answer
type Loose = any

type Handler = (...a: Loose[]) => Loose
type Vec = [number, number, number]

interface Waiting {
  id: number
  fn: Handler
}

interface Layer {
  text: string | null
  in: boolean
  handle?: MapOverlay
}

;(function (game: Loose) {
  // ---- the game's enums, each made on its first use ----
  const made: Record<string, Readonly<Record<string, number>>> = {}
  const membersOf = (type: string): Record<string, number> | undefined => {
    const text: string | undefined = game.enums.members(type)
    if (!text) {
      return undefined // not yet (the SDK not in): asked again next time
    }
    const found = [...text.matchAll(/^(\w+) = (-?\d+)$/gm)]
    return Object.fromEntries(found.map(([, name, v]) => [name, Number(v)]))
  }
  game.enum = new Proxy({ name: (type: string, v: number) => game.enums.name(type, v) } as Loose, {
    get(base, type) {
      if (typeof type !== 'string' || type in base) {
        return base[type]
      }
      if (!(type in made)) {
        const members = membersOf(type)
        if (!members) {
          return undefined
        }
        made[type] = Object.freeze(members)
      }
      return made[type]
    },
  })

  // ---- the script nodes ----
  const call: Handler = game.__node
  const raw = { state: game.node.state as Handler, stop: game.node.stop as Handler }
  const waiting: Waiting[] = []
  const wake: Handler = game.__wake
  delete game.__node
  delete game.__wake
  const value = (t: string): string | number | number[] => {
    if (/^-?[\d.e+-]+,-?[\d.e+-]+,-?[\d.e+-]+$/.test(t)) {
      return t.split(',').map(Number)
    }
    return t === '' || Number.isNaN(Number(t)) ? t : Number(t)
  }
  const state = (id: number) => {
    const [head = '', ...rest] = String(raw.state(id) || '').split('\n')
    const outputs: Record<string, string | number | number[]> = {}
    for (const line of rest) {
      const [, name, text] = /^(\w+) = (.*)$/.exec(line) ?? []
      if (name !== undefined && text !== undefined) {
        outputs[name] = value(text)
      }
    }
    const [, word] = /: (\w+)/.exec(head) ?? []
    return { state: word || 'gone', done: !/: (busy|none|held) /.test(head), head, outputs }
  }
  const running = (id: number) => ({
    id,
    get state() {
      return state(id).state
    },
    get done() {
      return state(id).done
    },
    get outputs() {
      return state(id).outputs
    },
    stop: () => raw.stop(id),
    // oxlint-disable-next-line unicorn/no-thenable -- the API's own word since its first version: game.execute.X().then(fn)
    then(fn: Handler) {
      waiting.push({ id, fn })
      wake(0)
    },
  })
  game.node.start = (name: string, params: Loose, owner: Loose) =>
    running(call(name, params, owner, true))
  const kind = (ns: string, start = false): Loose => {
    const run = (n: string) => (params: Loose, owner: Loose) => {
      const answer = call(`${ns}.${n}`, params, owner, start)
      return start ? running(answer) : answer
    }
    return new Proxy({}, { get: (_, n) => (typeof n === 'string' ? run(n) : undefined) })
  }
  game.query = kind('query')
  game.oneshot = kind('oneshot')
  game.execute = kind('execute', true)
  game.trigger = kind('trigger')
  game.hold = kind('hold', true)
  game.event = Object.freeze({
    request: (name: string) => game.seq.oneshot.RequestEvent({ EventName: name }).ok,
    playing: () => game.query.IsPlayingMainEvent().IsPlayingMainEvent,
    played: (name: string) => game.query.HavePlayedEvent({ EventName: name }).Bool,
  })
  game.seq = Object.freeze({
    query: kind('seq.query'),
    oneshot: kind('seq.oneshot'),
    execute: kind('seq.execute', true),
  })

  // ---- timers, and the started nodes that are done: run when the library finds the time asked for has come (timers.m),
  // not each frame ----
  const timers = new Map<number, { at: number; fn: Handler }>()
  let next = 1
  game.after = (ms: number, fn: Handler) => {
    const id = next++
    const at = Date.now() + ms
    timers.set(id, { at, fn })
    wake(at)
    return id
  }
  game.cancel = (id: number) => {
    timers.delete(id)
  }
  const run = () => {
    const now = Date.now()
    for (const [id, { at, fn }] of timers) {
      if (at <= now) {
        timers.delete(id)
        fn()
      }
    }
    for (let i = waiting.length - 1; i >= 0; i--) {
      const { id, fn } = waiting[i] as Waiting
      const s = state(id)
      if (s.done) {
        waiting.splice(i, 1)
        fn(s)
      }
    }
  }
  game.__due(() => {
    try {
      run()
    } finally {
      // what is left, whether one of them failed or not
      timers.forEach(({ at }) => wake(at))
      if (waiting.length > 0) {
        wake(0) // a node still busy: looked at each frame till it is done
      }
    }
  })
  delete game.__due

  // ---- small 3D math ----
  const v3 =
    (f: (x: number, y: number) => number) =>
    (a: Vec, b: Vec): Vec => [f(a[0], b[0]), f(a[1], b[1]), f(a[2], b[2])]
  const clamp = (v: number, lo: number, hi: number) => Math.min(Math.max(v, lo), hi)
  const len = (a: Vec) => Math.hypot(a[0], a[1], a[2])
  game.vec = Object.freeze({
    add: v3((x, y) => x + y),
    sub: v3((x, y) => x - y),
    scale: (a: Vec, s: number): Vec => [a[0] * s, a[1] * s, a[2] * s],
    dot: (a: Vec, b: Vec) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2],
    cross: (a: Vec, b: Vec): Vec => [
      a[1] * b[2] - a[2] * b[1],
      a[2] * b[0] - a[0] * b[2],
      a[0] * b[1] - a[1] * b[0],
    ],
    len,
    norm: (a: Vec): Vec => {
      const n = len(a)
      return n > 0 ? [a[0] / n, a[1] / n, a[2] / n] : [...a]
    },
    lerp: (a: Vec, b: Vec, t: number): Vec => v3((x, y) => x + (y - x) * t)(a, b),
    dir: (yaw: number, pitch: number): Vec => [
      Math.cos(pitch) * Math.sin(yaw),
      Math.sin(pitch),
      Math.cos(pitch) * Math.cos(yaw),
    ],
    yawPitch: (d: Vec) => {
      const n = len(d) || 1
      return [Math.atan2(d[0], d[2]), Math.asin(clamp(d[1] / n, -1, 1))]
    },
    clamp,
    ease: (dt: number, rate: number) => 1 - Math.exp(-dt * rate),
    axis: (v: number, dead: number) => {
      const a = Math.abs(v)
      return a <= dead || dead >= 1 ? 0 : (Math.sign(v) * (a - dead)) / (1 - dead)
    },
  })

  // ---- game data's fakes: a script's end with it ----
  const { fake, unfake } = game.gd as Record<string, Handler>
  const faked = new Set<string>()
  game.gd.fake = (path: string, v: Loose) => {
    const ok = (fake as Handler)(path, typeof v === 'boolean' ? Number(v) : v)
    if (ok) {
      faked.add(path)
    }
    return ok
  }
  game.gd.unfake = (path: string) => {
    faked.delete(path)
    return (unfake as Handler)(path)
  }
  game.on('stop', () => {
    faked.forEach(path => (unfake as Handler)(path))
    faked.clear()
  })

  game.mem.read = (a: number, n: number) => {
    const b: number[] | undefined = game.mem.__read(a, n)
    return b === undefined ? b : new Uint8Array(b)
  }
  game.pouch.items = (category: Loose) =>
    String(game.pouch.list(category) || '')
      .split('\n')
      .filter(Boolean)
      .map(line => {
        const [index, name, count, effect, v] = line.split(' ')
        const item = { index: Number(index), name, count: Number(count) }
        return effect ? Object.assign(item, { effect, value: Number(v) }) : item
      })

  // ---- map.overlay: a script's own markers and routes on the maps, given again when the library that draws them is in
  // (again), gone with the script ----
  const overlays = new Map<string, Layer>()
  const { __file: file } = globalThis as Loose
  const stem = String(file || 'script')
    .replace(/\.[^.]*$/, '')
    .replaceAll(/\s+/g, '_')
  const need = (ok: boolean, what: string, why: string) => {
    if (!ok) {
      throw new TypeError(`game.map.overlay: ${what}: ${why}`)
    }
  }
  const list = <T>(v: T[] | undefined, what: string): T[] => {
    need(Array.isArray(v), what, 'an array')
    return v as T[]
  }
  const num = (v: number | undefined, what: string): string => {
    need(Number.isFinite(v), what, 'not a number')
    return (v as number).toFixed(3)
  }
  const word = (t: string | undefined, what: string): string => {
    const text = String(t ?? '')
    need(!/[\t\r\n]/.test(text), what, 'one line, no tabs')
    return text
  }
  const flat = (p: number[], what: string) => [num(p[0], what), num(p.at(-1), what)]
  const onLayer = (layer: number, what: string) => {
    need([0, 1, 2].includes(layer), what, 'a layer is 0 sky, 1 surface or 2 depths')
    return layer
  }
  /** the renderer's own text for it (optional/bulk_markers/README.md, form 2) */
  const overlayText = (all: { markers?: MapOverlayMarker[]; routes?: MapOverlayRoute[] }) => {
    const { markers = [], routes = [] } = all
    const colors = new Map<string, number>()
    const rows: string[] = []
    const row = (...cells: (string | number)[]) => rows.push(cells.join('\t'))
    const paint = (c = 0xff4fd8ff): number => {
      const k = (c >>> 0).toString(16).padStart(8, '0')
      const n = colors.get(k) ?? colors.size
      colors.set(k, n)
      return n
    }
    list(markers, 'markers').forEach(({ at, layer = 1, color, label, armor = [] }, i) => {
      const what = `marker ${i + 1}`
      const place: number[] = list(at as number[], what)
      need(place.length > 1, what, 'a place is [x, y, z] or [x, z]')
      const [x = '', z = ''] = flat(place, what)
      const y = place.length > 2 && Number.isFinite(place[1]) ? num(place[1], what) : '-'
      row(x, y, z, onLayer(layer, what), paint(color), word(label, what))
      for (const { label: name, ids } of list(armor, what)) {
        const good = list(ids, what).length > 0 && ids.every(id => /^Armor_\w{1,57}$/.test(id))
        need(good, what, 'armor by its IDs (Armor_...)')
        row('item', word(name, what), ...ids)
      }
    })
    list(routes, 'routes').forEach(({ points, layer = 1, color, width = 3, dashed }, i) => {
      const what = `route ${i + 1}`
      need(list(points as number[][], what).length > 1, what, 'two places or more')
      need(width >= 1 && width <= 24, what, 'a width of 1 to 24')
      const line = points.flatMap(p => flat(p, what))
      const style = dashed ? 'dashed' : 'solid'
      row('route', onLayer(layer, what), paint(color), num(width, what), style, ...line)
    })
    const categories = [...colors.keys()].map(k => `category\t${k}\t${k}`)
    const end = `end\t${markers.length}\t${routes.length}`
    return ['zonai-markers\t2', ...categories, ...rows, end, ''].join('\n')
  }
  const overlayPut = (owner: string, text: string): boolean => {
    if (game.map.overlay_set(owner, text)) {
      return true
    }
    const now = game.map.overlay_state(owner)
    if (now?.why) {
      throw new Error(`game.map.overlay: ${now.why}`)
    }
    return false // the library is not in: given when it is
  }
  const overlayNew = (owner: string): Layer => {
    const layer: Layer = { text: null, in: false }
    const clear = () => {
      layer.text = null
      layer.in = false
      return game.map.overlay_clear(owner) === 1
    }
    layer.handle = Object.freeze({
      owner,
      set: (all: Parameters<MapOverlay['set']>[0]) => {
        const text = overlayText(all ?? {})
        if (/^end\t0\t0$/m.test(text)) {
          clear() // nothing: none
          return true
        }
        layer.in = overlayPut(owner, text)
        layer.text = text
        return layer.in
      },
      clear,
      get state() {
        return game.map.overlay_state(owner)
      },
    })
    return layer
  }
  game.map.overlay = (name?: string) => {
    const owner = name === undefined ? stem : `${stem}.${name}`
    if (!/^[!-~]{1,31}$/.test(owner)) {
      const why = "31 plain letters at most, the script's name among them"
      throw new TypeError(`game.map.overlay: ${owner}: ${why}`)
    }
    const layer = overlays.get(owner) ?? overlayNew(owner)
    overlays.set(owner, layer)
    return layer.handle
  }
  const overlaysAgain = (all: boolean) => {
    overlays.forEach((layer, owner) => {
      if (layer.text === null || (!all && layer.in)) {
        return
      }
      try {
        layer.in = overlayPut(owner, layer.text)
      } catch (error) {
        game.note((error as Error).message, true) // (the others' still)
      }
    })
  }
  game.on('map_overlays', () => overlaysAgain(true))
  game.on('ready', () => overlaysAgain(false))
  game.on('stop', () => {
    overlays.forEach((layer, owner) => {
      layer.text = null
      game.map.overlay_clear(owner)
    })
  })

  // ---- map.icon_add and icon_move with a place in the world ([x, y, z]) instead of x, z: the natives with a height ----
  const icons = { add: game.map.icon_add as Handler, move: game.map.icon_move as Handler }
  const placed = (at: Loose): boolean => at !== null && typeof at === 'object'
  game.map.icon_add = (...a: Loose[]) => {
    if (!placed(a[1])) {
      return icons.add(...a)
    }
    const { layer = 1, color, altitude, world, edge }: MapIconOptions = a[2] || {}
    const options = (altitude ? 1 : 0) | (world ? 2 : 0)
    const id = game.map.icon_add3(a[0], a[1], layer, color || 0, options)
    if (id && edge) {
      game.map.icon_edge(id, 1)
    }
    return id
  }
  game.map.icon_move = (...a: Loose[]) =>
    placed(a[1]) ? game.map.icon_move3(...a) : icons.move(...a)
})
