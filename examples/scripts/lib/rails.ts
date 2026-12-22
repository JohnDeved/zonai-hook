// A rail of the game's map files (game.rail) as a line in the world: its curves followed, cut where it goes from the
// surface to the Depths or back. A module: lib/ is not run as a script.

/** the Depths' map shows what is lower than this (metres; the chasms' mouths are above it, their floors far below) */
export const DEPTHS_BELOW = -150

export interface RailPoint {
  at: Vec3
  /** the two handles of the curve at this point, where the rail is curved: before it, after it */
  before?: Vec3
  after?: Vec3
}

export interface Crossing {
  at: Vec3
  /** down into the Depths, or up out of them */
  down: boolean
}

export interface Piece {
  layer: 1 | 2
  points: Vec3[]
}

const vec = (n: number[], i: number): Vec3 => [n[i] ?? NaN, n[i + 1] ?? NaN, n[i + 2] ?? NaN]

/** the way an actor flies or walks by the map files (its index'th rail): the points in order, the first again at the end
 * of a closed one; undefined where there is none, or no rails.txt */
export function railOf(actor: string, index = 0): RailPoint[] | undefined {
  const rail = game.rail.find(actor, index)
  if (!rail) {
    return undefined
  }
  const points: RailPoint[] = []
  for (let first = 0; first >= 0;) {
    const page = game.rail.points(rail.id, first)
    if (!page) {
      return undefined
    }
    for (const row of page.rows.split('\n').filter(Boolean)) {
      const n = row.split(' ').map(Number)
      points.push(
        n.length === 9 ? { at: vec(n, 0), before: vec(n, 3), after: vec(n, 6) } : { at: vec(n, 0) }
      )
    }
    first = page.next
  }
  if (rail.closed && points[0]) {
    points.push(points[0])
  }
  return points
}

/** the rail as places about step metres apart */
export function follow(rail: RailPoint[], step: number): Vec3[] {
  const { add, sub, scale, len } = game.vec
  const line: Vec3[] = rail[0] ? [rail[0].at] : []
  rail.slice(1).forEach((b, i) => {
    const a = rail[i] as RailPoint
    const p1 = a.after ?? a.at
    const p2 = b.before ?? b.at
    const way = len(sub(p1, a.at)) + len(sub(p2, p1)) + len(sub(b.at, p2))
    const parts = Math.max(1, Math.ceil(way / step))
    for (let k = 1; k <= parts; k++) {
      const t = k / parts
      const u = 1 - t
      const near = add(scale(a.at, u * u * u), scale(p1, 3 * u * u * t))
      line.push(add(near, add(scale(p2, 3 * u * t * t), scale(b.at, t * t * t))))
    }
  })
  return line
}

/** a closed line cut where it crosses into the Depths and out: its pieces, each on its own map, and the crossings */
export function cut(loop: Vec3[]): { pieces: Piece[]; crossings: Crossing[] } {
  const low = (p: Vec3): boolean => p[1] < DEPTHS_BELOW
  const crossings: Crossing[] = []
  const pieces: Piece[] = []
  let piece: Piece | undefined
  loop.forEach((p, i) => {
    const was = loop[i - 1]
    if (was && low(was) !== low(p)) {
      const at = game.vec.lerp(was, p, (DEPTHS_BELOW - was[1]) / (p[1] - was[1]))
      crossings.push({ at, down: low(p) })
      piece?.points.push(at)
      piece = undefined
      pieces.push((piece = { layer: low(p) ? 2 : 1, points: [at] }))
    }
    if (!piece) {
      pieces.push((piece = { layer: low(p) ? 2 : 1, points: [] }))
    }
    piece.points.push(p)
  })
  const [first] = pieces
  if (first && piece && first !== piece && first.layer === piece.layer) {
    // the loop's start lies within a piece
    first.points = [...piece.points, ...first.points.slice(1)]
    pieces.pop()
  }
  return { pieces: pieces.filter(q => q.points.length > 1), crossings }
}
