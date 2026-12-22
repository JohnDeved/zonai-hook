// The check's script (zn.py check --reload-test): natives, a node, a value, events, game.later and a patch, logged.
const item = 'Item_Enemy_18'
const every = game.value('every', 'Check script: log every n frames', 1, 1000, 200)
let frames = 0
let prefixes = 0
let loadedAt = -1

game.patch.prefix('job_calc_main', () => {
  // the main thread's job point, several times a frame (framework_proc_frame is the svc test libraries')
  prefixes++
})

game.on('store_loaded', () => {
  loadedAt = frames
})

game.on('frame', () => {
  frames++
  if (loadedAt >= 0 && frames === loadedAt + 600) {
    const pos = game.player.pos()
    const node = game.node('QueryGetPouchContentNumByActorName', { ActorName: item })
    const where = pos ? pos.map(v => v.toFixed(0)).join(' ') : 'nowhere'
    console.log(
      `natives: ${item} ${game.pouch.count(item)}, node ${node.Num}, player at ${where}, ` +
        `flag ${game.gd.get_int('DemonStatue_MeetCount')}, unknown ${game.gd.get_int('NoSuchFlag_hb')}`
    )
    game.later(() => console.log('later ran'))
    console.log(
      `round2: enum ${game.enum.PouchCategory.Bow}, bows ${game.pouch.items('Bow').length}, ` +
        `first ${game.gd.get_string('Pouch.Bow.Content[0].Name')}`
    )
    game.node
      .start('ExecuteCctWaitUntilLanding', {}, 'player')
      .then(s => console.log('node.start', s.state))
    const bow = game.pouch.item('Bow', 0)
    console.log(`round3: item ${bow && bow.name} ${bow && bow.count} ${bow && bow.effect}`)
  }
  if (frames % every() === 0) {
    console.log(`frames ${frames}, prefixes ${prefixes}`)
  }
})

game.on('save_write', path => console.log('save_write', path))
game.on('pouch_changed', e =>
  console.log(`pouch_changed ${e.category} ${e.item} ${e.old} -> ${e.new}`)
)
game.on('menu_open', () => console.log('menu_open'))
game.on('menu_close', () => console.log('menu_close'))
