// The check's TypeScript script: an enum, an interface, a generic class from lib/, a native from a handler. Sucrase
// takes the types out and turns the import into require, every line where it was.
import { label, Tally } from './lib/tally'

enum Phase {
  Start,
  Counted,
}

interface Seen {
  phase: Phase
  frames: number
}

const seen: Seen = { phase: Phase.Start, frames: 0 }
const tally = new Tally<string>()

game.on('frame', (): void => {
  seen.frames++
  if (seen.frames === 300 && seen.phase === Phase.Start) {
    seen.phase = Phase.Counted
    tally.add('frames')
    const count: number = game.pouch.count('Item_Enemy_18')
    console.log(
      `${label('typed')}: frames ${seen.frames}, ${Phase[seen.phase]}, Item_Enemy_18 ${count}, ${tally.size}`
    )
  }
})

// Map icons with a height, for the typings alone (never called; tests/map_icons.test.ts runs the calls).
const mapIcons = (at: Vec3): void => {
  const id: number = game.map.icon_add('typed', at, {
    altitude: true,
    world: true,
    edge: true,
    layer: 1,
    color: 0xffd23cff,
  })
  game.map.icon_move(id, [at[0], at[1] + 12, at[2]], 1)
  game.map.icon_options(id, 0)
  game.map.icon_move(id, at[0], at[2], 1)
  const flat: number = game.map.icon_add('typed', at[0], at[2], 1, 0)
  // @ts-expect-error an option that is not one
  game.map.icon_add('typed', at, { height: flat })
}
void mapIcons
