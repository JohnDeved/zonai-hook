// The check's input and lifecycle: "ready" with a native answering, game.keep counting the installs, "stop" before the
// next one; the key, tick and command events; the controller taken and read with its analog triggers.
const kept = game.keep('state', { installs: 0 })
kept.installs++

game.on('ready', () => {
  const bow = game.enums.value('PouchCategory', 'Bow') // an SDK native: 0 at a script's top level at the game's start
  console.log(`input: ready, installs ${kept.installs}, enum ${bow}`)
  console.log(`input: shared from ${game.shared('check').from}`) // patch.ts set it at its top level
})

game.on('check_ping', data => console.log(`input: check_ping ${JSON.stringify(data)}`))

game.on('stop', unloading =>
  console.log(`input: stop, installs ${kept.installs}, unloading ${unloading}`)
)

game.on('key', code => console.log(`input: key ${code}${code === game.keys.DIGIT_0 ? ' (0)' : ''}`))

game.on('tick', pads => {
  for (const pad of pads) {
    if (pad.touchpad === 1 || pad.lt > 0 || pad.rt > 0) {
      console.log(
        `input: tick${pad.touchpad === 1 ? ' tap' : ''} lt ${pad.lt.toFixed(2)} rt ${pad.rt.toFixed(2)}`
      )
    }
  }
})

game.on('command', line => {
  if (line === 'input take') {
    game.pad.take(true)
    console.log('input: taken')
  } else if (line === 'input read') {
    const p = game.pad.read()
    const a = p.held & game.buttons.A ? 'A' : '-'
    console.log(
      `input: read taken ${p.taken} held ${a} lt ${p.lt.toFixed(2)} rt ${p.rt.toFixed(2)}`
    )
  } else if (line === 'input timing') {
    const t0 = Date.now()
    let sum = 0
    for (let i = 0; i < 2000; i++) {
      sum += game.enums.value('PouchCategory', 'Bow') ?? 0 // an any-thread native with an out
    }
    console.log(`input: 2000 native calls in ${Date.now() - t0} ms (${sum})`)
  } else if (line === 'input give') {
    game.pad.take(false)
    console.log('input: given back')
  }
})
