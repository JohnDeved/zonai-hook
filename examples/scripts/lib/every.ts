// A module the examples import (lib/ holds no scripts: it runs only when one imports it).

/** A function that answers true at most once each seconds() (read each time, so a live value can change it). */
export function onceEvery(seconds: () => number): () => boolean {
  let last = 0
  return () => {
    const now = Date.now() / 1000
    if (now - last < seconds()) {
      return false
    }
    last = now
    return true
  }
}
