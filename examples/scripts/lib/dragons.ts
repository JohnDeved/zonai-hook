// Where the three elemental dragons are now, by the game itself: it keeps each one's place in its game data
// (Dragon_Ice_Pos and the like), moves it whether the dragon is loaded or not, and saves it with the slot. Only read
// here; nothing is worked out from a route, a time or an earlier sighting. A module: lib/ is not run as a script.

export interface Dragon {
  name: 'Dinraal' | 'Naydra' | 'Farosh'
  /** its place in game data (gd.get_vec3) */
  path: string
  /** 0xRRGGBBAA, as its line's in dragon_routes.ts */
  color: number
}

export const DRAGONS: readonly Dragon[] = [
  { name: 'Dinraal', path: 'Dragon_Fire_Pos', color: 0xff5a36ff },
  { name: 'Naydra', path: 'Dragon_Ice_Pos', color: 0x5ac8ffff },
  { name: 'Farosh', path: 'Dragon_Electric_Pos', color: 0xffd23cff },
]

/** the flag by which the game's dragon manager keeps the dragons away (the last battle's) */
const FORBIDDEN = 'DefeatGanondorf_LoadLastBattleSet'
const DAY = 24 * 60
/** in-game minutes (a second each) a place may stand still while the clock runs, before it is not believed */
const STALE = 10
/** farther out than any place in the world (metres) */
const WORLD = 10000

/** a dragon's place as the game data has it; undefined when there is none, or none was ever written (0, 0, 0) */
export function placeOf(dragon: Dragon): Vec3 | undefined {
  const at = game.gd.get_vec3(dragon.path)
  const good = at?.some(v => v !== 0) && at.every(v => Math.abs(v) < WORLD) // (NaN is not less)
  return good ? at : undefined
}

/** the in-game clock in minutes, undefined when it cannot be read */
function clock(): number | undefined {
  try {
    const { ok, Hour, Minute } = game.seq.query.GetCurrentTime()
    const now = Hour * 60 + Minute
    return ok && Number.isFinite(now) ? now : undefined
  } catch {
    return undefined // (a node refused throws)
  }
}

export interface Watch {
  /** the dragons whose place can be believed now. A place that stands still while the clock runs is left out till it
   * moves again: the game stops the dragons in shrines and some scenes, and an old place is not to pass for a new one */
  now(): { dragon: Dragon; at: Vec3 }[]
  /** another save: what was seen before says nothing about it */
  forget(): void
}

export function watchDragons(): Watch {
  /** each one's last place, the clock at the last look and the minutes it has stood still */
  const seen = new Map<Dragon, { at: Vec3; minute: number; still: number }>()
  return {
    now() {
      const minute = clock()
      if (minute === undefined || !game.player.pos() || game.gd.get_bool(FORBIDDEN)) {
        seen.clear()
        return []
      }
      return DRAGONS.flatMap(dragon => {
        const at = placeOf(dragon)
        if (!at) {
          seen.delete(dragon)
          return []
        }
        const was = seen.get(dragon)
        const same = was?.at.every((v, i) => v === at[i]) ?? false
        const still = was && same ? was.still + ((minute - was.minute + DAY) % DAY) : 0
        seen.set(dragon, { at, minute, still })
        return still < STALE ? [{ dragon, at }] : []
      })
    },
    forget: () => seen.clear(),
  }
}
