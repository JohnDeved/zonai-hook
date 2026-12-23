// A script's own switches told as they change (game.switch's onChange). runtime_test.m turns them through the loader's own
// store (src/loader/settings.m), as the panel and tools/zn do, and reads here what came: every call in order, with what
// the switch's function answers inside it and whether the game can be called there.
const said: string[] = []
const add = (what: string) => {
  said.push(what)
  game.emit('test_switches', { said })
}
const messageOf = (run: () => unknown): string => {
  try {
    run()
    return ''
  } catch (error) {
    return (error as Error).message
  }
}

const main = game.switch('Told of its changes')
const read: () => boolean = main // (as every script before onChange has it)
const other = game.switch('Another', 'other')
game.switch('Only read', 'silent')

main.onChange(on => {
  const called = game.player.pos() ? 'called' : 'not called' // (a native of the game's main thread)
  add(`main ${on} ${typeof on} ${read()} ${called}`)
})
main.onChange(() => {
  throw new Error('a function of its own that fails')
})
main.onChange(on => add(`second ${on}`))
other.onChange(on => {
  add(`other ${on}`)
  if (!on) {
    game.emit('test_turn', 'switches.other 1') // turned back from inside: told later, not in this call
    add('other: after')
  }
})
const refused = {
  what: messageOf(() => main.onChange(5 as unknown as () => void)),
  late: '',
}
game.on('ready', () => {
  refused.late = messageOf(() => main.onChange(() => {}))
  game.emit('test_refused', refused)
  add('ready')
})
game.on('stop', unloading => add(`stop ${unloading}`))
