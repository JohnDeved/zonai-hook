// Where Link is: a note every so many seconds (a value in the Zonai Hook panel), and one when he goes below the
// surface (y under 0: the Depths). The game has no event for where he is, so a timer looks a few times a second, not each
// frame. Copy it and lib/ into <data>/zonai/scripts/ while the game runs.
import { onceEvery } from './lib/every'

const seconds = game.value('seconds', 'Where: a note every (s)', 5, 600, 60)
const due = onceEvery(seconds)
const LOOK = 250 // ms between two looks
let below = false

function look(): void {
  game.after(LOOK, look)
  const pos: Vec3 | undefined = game.player.pos()
  if (!pos) {
    return
  }
  if (due()) {
    game.note(`Link at ${pos.map(v => v.toFixed(0)).join(', ')}`)
  }
  if (pos[1] < 0 !== below) {
    below = pos[1] < 0
    game.note(below ? 'Below the surface' : 'Back on the surface')
  }
}
game.on('ready', look)
