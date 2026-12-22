// {{name}}: what it does, in a sentence or two. zn.py new script wrote this into <data>/zonai/scripts/; the game
// runs it at once and again each time it is saved. game.d.ts beside it types the whole API, so an editor (VS Code)
// completes and checks it. docs/js/getting-started.md walks through it.
const every = game.value('seconds', '{{title}}: a note every (s)', 5, 600, 60)
let last = 0

game.on('frame', () => {
  const now = Date.now() / 1000
  if (now - last < every()) {
    return
  }
  last = now
  const pos = game.player.pos()
  if (pos) {
    game.note(`{{title}}: Link at ${pos.map(v => v.toFixed(0)).join(', ')}`)
  }
})
