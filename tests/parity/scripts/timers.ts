// A script's timers and values without JavaScript in between: runtime_test.m sets the values as tools/zn does and reads
// here what came. The clock asked is counted: the prelude asks it for each look at the timers.
const said: string[] = []
const { now } = Date
let asked = 0
Date.now = () => {
  asked++
  return now()
}
const add = (what: string) => {
  said.push(what)
  game.emit('test_timers', { said })
}
const messageOf = (run: () => unknown): string => {
  try {
    run()
    return ''
  } catch (error) {
    return (error as Error).message
  }
}

const on = game.switch('Beside the values', 'on')
const size = game.value('size', 'Told of its changes', 0, 100, 20)
const other = game.value('other', 'Another', 0, 1, 0)
game.value('silent', 'Only read', 0, 1, 0)
size.onChange(v => {
  const called = game.player.pos() ? 'called' : 'not called' // (a native of the game's main thread)
  add(`size ${v} ${typeof v} ${size()} ${called}`)
})
size.onChange(() => {
  throw new Error('a function of its own that fails')
})
size.onChange(v => add(`second ${v}`))
other.onChange(v => add(`other ${v}`))
on.onChange(is => add(`switch ${is}`))
const refused = {
  what: messageOf(() => size.onChange(5 as unknown as () => void)),
  late: '',
}

game.on('ready', () => {
  refused.late = messageOf(() => size.onChange(() => {}))
  game.emit('test_refused', refused)
  add('ready')
  game.after(3_600_000, () => add('an hour')) // one that waits all the time
})
game.on('command', line => {
  if (line === 'timers asked') {
    game.emit('test_asked', { asked })
  } else if (line === 'timers set') {
    game.after(2000, () => add('2000'))
    game.after(100, () => {
      add('100, fails')
      throw new Error('a timer that fails')
    })
    game.after(100, () => add('100'))
    game.cancel(game.after(100, () => add('taken back')))
  } else if (line === 'timers one') {
    game.after(50, () => add('one'))
  }
})
game.on('stop', unloading => add(`stop ${unloading}`))
