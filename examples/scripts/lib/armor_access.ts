// How a piece of armor's place is reached, where the game's own map files do not say it (missing_armor.ts, spoiler-free).
// A module: lib/ is not run as a script.
//
// The map files prove only a part: that something is for sale and always there ("open"), or there by a quest's flag
// ("quest") or another ("gated"). For most chests they prove nothing: the chest is always there, but whether a puzzle, a
// fight or only a walk lies before it is in no record. Those stay "unknown", and spoiler-free hides them.
//
// Here such a place can be classed by hand. The list is empty as it comes: nobody has checked the chests one by one, and
// a guess would be worse than "unknown". Whoever adds one says on what it rests. It never overrules what the files prove.

export interface Access {
  /** free: reached by going there; puzzle: something has to be solved first; quest: it belongs to that quest */
  is: 'free' | 'puzzle' | 'quest'
  /** the quest's ID (data/game/challenges.txt), for "quest" */
  quest?: string
  /** what this rests on: seen in the game, by whom and when */
  basis: string
}

/** by the piece as found ("Armor_123_Head": all its places), or one place of it ("Armor_123_Head@100,-200": its x and z
 * in whole metres) */
export const ACCESS: Record<string, Access> = {}
