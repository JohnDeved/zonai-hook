// The HUD from a script, driven by commands (the check's vitals phase): two rows set on "hudtest set" (a bar and a
// plain text), all of the script's taken out on "hudtest clear"; the loader's "hud" command lists them in the log.
game.on('command', line => {
  if (line === 'hudtest set') {
    game.hud.set('test', { label: 'Test', value: 0.5, text: '50%', color: 'yellow' })
    game.hud.set('plain', { label: 'Plain', text: 'no bar' })
    console.log('hudtest: set')
  } else if (line === 'hudtest clear') {
    game.hud.clear()
    console.log('hudtest: cleared')
  }
})
