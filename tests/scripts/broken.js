// The check's broken script: its error is a red note with its file and line, the other script runs on.
const fine = 1
game.player.pos() // game code at the top level: an error (not on the game's thread)
console.log(fine)
