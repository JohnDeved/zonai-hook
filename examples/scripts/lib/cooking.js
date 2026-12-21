// Recipe layer over a supplied inventory snapshot. No game calls.
import { batch, check } from "./inventory.js";
import { materials, single, mixed, effects, recovery, extract, failure, fairy } from "./cooking-data.js";

const known = name => typeof name === "string" && Object.prototype.hasOwnProperty.call(materials, name);

// Slots require distinct material types. Backtrack for overlapping alternatives
// (e.g. fruitcake). A repeated unit contributes stats, never a new type.
function fits(slots, names, i = 0, used = 0) {
  if (i === slots.length) return true;
  if (slots.length > names.length) return false;
  return names.some((name, j) => !(used & (1 << j)) &&
    slots[i].some(k => k === name || materials[name].tags.includes(k)) &&
    fits(slots, names, i + 1, used | (1 << j)));
}

export function preview(request, snapshot) {
  const raw = batch(request, known);
  const { items, status } = snapshot === undefined ? raw : check(raw, snapshot);
  const plan = { ingredients: items, status };
  if (plan.status !== "ok") return plan;
  const names = plan.ingredients.map(x => x.name);
  const rule = (names.length === 1 ? single : mixed).find(r => fits(r[3], names));
  if (!rule) return { ...plan, status: "unknown" };
  const [actor, dish, bonus] = rule;
  const result = { ...plan, actor, dish };
  if (actor === failure || actor === "Item_Cook_O_02") return { ...result, status: "failure" };
  if (names.includes(extract)) return { ...result, status: "random" };
  if (actor === fairy || actor === "Item_Cook_C_17" || names.some(n => materials[n].extra))
    return { ...result, status: "unknown" };

  let hp = 0, power = 0, seconds = 0;
  const active = new Set();
  for (const { name, count } of plan.ingredients) {
    const m = materials[name];
    hp += m.hp * count;
    seconds += m.time + 30 * count;
    if (m.effect !== "None") {
      active.add(m.effect);
      power += m.power * count;
    }
  }
  const effect = active.size === 1 ? [...active][0] : null;
  if (effect && !effects[effect]) return { ...result, status: "unknown" };
  const fullHeal = effect === "LifeMaxUp";
  const timed = effect && effects[effect][3] > 0;
  const base = {
    hearts: fullHeal ? null : Math.max(0, Math.min(effects.LifeRecover[2], hp * recovery + bonus)) / 4,
    fullHeal, bonusHearts: fullHeal ? Math.min(effects.LifeMaxUp[2], power) / 4 : 0,
    repairedHearts: effect === "LifeRepair" ? Math.min(effects.LifeRepair[2], power) / 4 : 0,
    effect, cancelled: active.size > 1, level: null, durationSeconds: null,
  };
  if (timed) {
    const [rate, min, max, start] = effects[effect];
    base.level = Math.max(min, Math.min(max, Math.floor(power * rate)));
    base.durationSeconds = Math.min(1800, start + seconds);
  }
  const critical = names.some(n => materials[n].critical >= 100) ? "guaranteed" : "possible";
  return { ...result, base, critical, timingEstimate: Boolean(timed), levelEstimate: Boolean(timed) };
}
