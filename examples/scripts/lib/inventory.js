// Inventory SDK for the Material pouch. No recipe dependency or command registration.
import { pouch } from "./inventory-data.js";

const inPouch = name => typeof name === "string" && Object.prototype.hasOwnProperty.call(pouch, name);
const label = name => inPouch(name) ? pouch[name].label : name;

export function list(snapshot) {
  if (snapshot?.status !== "ok") return { status: "unavailable" };
  const items = [];
  for (const [name, count] of Object.entries(snapshot.stock)) {
    if (!(count > 0)) continue;
    const meta = inPouch(name) ? pouch[name] : null;
    items.push({
      name, label: snapshot.labels?.[name] || label(name), count,
      uses: meta?.uses.slice() || [], fuseTags: meta?.fuseTags.slice() || [],
      fuseDamage: meta?.fuseDamage ?? null,
    });
  }
  return { status: "ok", items };
}

export function search(snapshot, term = "") {
  const result = list(snapshot);
  if (result.status !== "ok") return result;
  const q = term.trim().toLowerCase();
  const matches = result.items.filter(x =>
    [x.name, x.label, label(x.name), ...x.uses, ...x.fuseTags].some(k => k.toLowerCase().includes(q)));
  return { status: "ok", matches };
}

// sdk_pouch_list uses a 4096-byte buffer. Discard a partial final line and
// continue after the last complete slot, including holes in a sorted pouch.
export function inventory(api = game) {
  if (!api.player.pos()) return { status: "unavailable" };
  const n = api.gd.size("Pouch.Material.Content");
  if (!Number.isInteger(n) || n < 1 || n > 255) return { status: "unavailable" };
  const stock = Object.create(null);
  const labels = Object.create(null);
  const add = (name, count) => {
    if (!name || !Number.isSafeInteger(count) || count <= 0) return;
    stock[name] = (stock[name] || 0) + count;
    labels[name] = api.msg?.text("ActorMsg/PouchContent", name + "_Name") || label(name);
  };
  if (typeof api.pouch.material_page === "function") {
    let first = 0;
    while (first !== -1) {
      const page = api.pouch.material_page(first);
      if (!page || !Number.isInteger(page.next) ||
          (page.next !== -1 && (page.next <= first || page.next >= n))) return { status: "unavailable" };
      for (const line of page.rows.split("\n")) {
        const [, name, count] = line.split(" ");
        add(name, Number(count));
      }
      first = page.next;
    }
    return { status: "ok", stock, labels };
  }
  const text = api.pouch.list("Material") || "";
  let next = 0;
  for (const line of text.split("\n").slice(0, -1)) {
    const [index, name, count] = line.split(" ");
    add(name, Number(count));
    next = Number(index) + 1;
  }
  if (!text || text.length >= 4095 || !text.endsWith("\n")) {
    for (let i = next; i < n; i++) {
      const row = api.pouch.item("Material", i);
      if (row) add(row.name, row.count);
    }
  }
  return { status: "ok", stock, labels };
}

export function batch(request, accepts = inPouch) {
  if (!Array.isArray(request) || !request.length || request.length > 5) return { status: "invalid" };
  const counts = new Map();
  let total = 0;
  for (const row of request) {
    if (!row || typeof row.name !== "string" || !Number.isInteger(row.count) ||
        row.count < 1 || total + row.count > 5) return { status: "invalid" };
    total += row.count;
    counts.set(row.name, (counts.get(row.name) || 0) + row.count);
  }
  const items = Array.from(counts, ([name, count]) => ({ name, label: label(name), count }));
  return { status: items.every(x => accepts(x.name)) ? "ok" : "unknown", items };
}

export function check(plan, snapshot) {
  if (plan.status !== "ok") return plan;
  if (snapshot?.status !== "ok") return { status: "unavailable" };
  const items = plan.items.map(x => ({ ...x, label: snapshot.labels?.[x.name] || x.label, owned: snapshot.stock[x.name] || 0 }));
  return { status: items.every(x => x.owned >= x.count) ? "ok" : "shortage", items };
}
