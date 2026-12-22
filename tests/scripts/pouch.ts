// The check's save and pouch events: game_loaded (the bows then, and again 30 frames later: the same, so the pouch
// was whole), pouch_item (a bow's life as the bow phase shoots), pouch_tag (the sdk phase's tag moving with its bow).
const bowNames = (): string =>
  game.pouch
    .items(game.enum.PouchCategory.Bow)
    .map((b: PouchItem) => b.name)
    .join(',')

game.on('store_loaded', slot => console.log(`pouch: store_loaded ${slot}`))

let later = -1 // frames to go till the bows are read again
let then = ''

game.on('game_loaded', slot => {
  then = bowNames()
  later = 30
  console.log(`pouch: game_loaded ${slot} bows ${then}`)
})

game.on('frame', () => {
  if (later > 0 && --later === 0) {
    console.log(`pouch: bows later ${bowNames() === then ? 'the same' : `now ${bowNames()}`}`)
  }
})

game.on('pouch_item', e =>
  console.log(`pouch: item ${e.category} ${e.index} ${e.field} ${e.old} -> ${e.new}`)
)

// a struct field faked (gd.fake), read back through the natives, then the game's own again
game.on('command', line => {
  if (line !== 'pouch fake') {
    return
  }
  const life = 'Pouch.Bow.Content[0].Life'
  const name = 'Pouch.Bow.Content[0].Name'
  const before = game.gd.get_int(life)
  const set = game.gd.fake(life, 77) && game.gd.fake(name, 'Weapon_Bow_001')
  const faked = `${game.gd.get_int(life)} ${game.gd.get_string(name)}`
  game.gd.unfake(life)
  game.gd.unfake(name)
  console.log(
    `pouch: fake ${set} ${before} -> ${faked} -> ${game.gd.get_int(life)} ${game.gd.get_string(name)}`
  )
})

game.on('pouch_tag', e =>
  console.log(`pouch: tag ${e.category} ${e.mod} ${e.value} ${e.index} -> ${e.to}`)
)
