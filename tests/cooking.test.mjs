import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { inventory, search as findMaterials, list } from "../examples/scripts/lib/inventory.js";
import { preview } from "../examples/scripts/lib/cooking.js";
import { materials, single, mixed } from "../examples/scripts/lib/cooking-data.js";

const apple = "Item_Fruit_A", banana = "Item_Fruit_H", pumpkin = "Item_Fruit_J", meat = "Item_Meat_11";
const unit = (name, count = 1) => ({ name, count });
const five = Object.freeze([Object.freeze(unit(apple, 5))]);
const stock = Object.freeze({ [apple]: 5, [banana]: 1, [meat]: 2 });
const snapshot = Object.freeze({ status: "ok", stock });
function mock() {
  return {
    player: { pos: () => [0,0,0], life: () => ({ now: 4, max: 24 }) },
    gd: { size: path => { assert.equal(path, "Pouch.Material.Content"); return 255; } },
    pouch: { list: category => {
      assert.equal(category, "Material");
      return Object.entries(stock).map(([k,v],i) => i+" "+k+" "+v+"\n").join("");
    } },
  };
}

test("v143 ordered recipe data, four distinct fruit vs repeated apple", () => {
  assert.equal(single.length, 15);
  assert.equal(mixed.length, 158);
  assert.equal(preview(five).dish, "Simmered Fruit");
  assert.equal(preview(five).base.hearts, 5);
  assert.equal(preview(five).critical, "possible");
  assert.equal(preview(["A","B","C","H"].map(x=>unit("Item_Fruit_"+x))).actor, "Item_Cook_B_12");
  assert.equal(preview([unit(meat, 5)]).base.hearts, 30);
  assert.equal(preview([unit(apple),unit("Item_Mushroom_E")]).base.hearts, 2);
});

test("hearty, timed, cancelled and uncertain outcomes stay separate", () => {
  const b = preview([unit("Item_PlantGet_B")]).base;
  assert.equal(b.fullHeal, true);
  assert.equal(b.bonusHearts, 3);
  assert.equal(b.hearts, null);
  const timed = preview([unit("Item_Fruit_I")]);
  assert.equal(timed.base.effect, "ResistCold");
  assert.equal(timed.base.durationSeconds, 150);
  assert.equal(timed.timingEstimate, true);
  const mixed = preview([unit(banana), unit(pumpkin)]).base;
  assert.equal(mixed.cancelled, true);
  assert.equal(mixed.effect, null);
  assert.equal(mixed.hearts, 2);
  assert.equal(preview([unit(apple),unit("Item_Material_08")]).status, "random");
  assert.equal(preview([unit(apple),unit("Item_Ore_A")]).status, "failure");
  assert.equal(preview([unit("Item_Fruit_P")]).critical, "guaranteed");
  assert.equal(preview([unit("__proto__")]).status, "unknown");
});

test("inventory reads across truncation and holes", () => {
  const api = mock();
  api.pouch.list = () => "0 "+apple+" 1\n1 Item_Fru";
  api.pouch.item = (_,i) => i === 254 ? unit(meat, 2) : undefined;
  assert.deepEqual({ ...inventory(api).stock }, { [apple]:1, [meat]:2 });
  api.player.pos = () => undefined;
  assert.equal(inventory(api).status, "unavailable");
});

test("ZonaiHook Sucrase options, command handler and no mutation calls", () => {
  const sucrase = runInNewContext(readFileSync("third_party/sucrase/sucrase.min.js","utf8")+";Sucrase");
  const logs = [];
  const handlers = [];
  const dispatch = line => handlers.forEach(fn => fn(line));
  const game = { ...mock(), on: (event,fn) => { assert.equal(event,"command"); handlers.push(fn); } };
  const modules = {};
  for (const file of ["lib/inventory-data.js","lib/inventory.js","materials.js","lib/cooking-data.js","lib/cooking.js","cooking.js"]) {
    const source = readFileSync("examples/scripts/"+file,"utf8");
    const { code } = sucrase.transform(source, { transforms:["imports"],disableESTransforms:true,filePath:file });
    const exports = {};
    runInNewContext(code, { exports, require: path => modules[path.split("/").pop()], game,
      console:{ log: s => logs.push(JSON.parse(s.slice(s.indexOf(" ")+1))) } });
    modules[file.split("/").pop()] = exports;
  }
  dispatch("cooking preview Item_Fruit_A*5");
  assert.equal(logs.pop().base.hearts,5);
  dispatch("inventory search apple");
  assert.equal(logs.pop().count,5);
  dispatch("cooking preview Item_Fruit_A*6");
  assert.equal(logs.pop().status,"invalid");
});

test("SDK page cursor, stock merge, abort on load or stalled cursor", () => {
  const api = mock();
  api.pouch.list = () => assert.fail("paged reads cannot fall back mid-snapshot");
  api.pouch.material_page = first => first === 0
    ? { next:51, rows:"0 Item_Fruit_A 2\n" }
    : { next:-1, rows:"254 Item_Fruit_A 3\n" };
  assert.equal(inventory(api).stock[apple],5);
  api.pouch.material_page = first => first === 0 ? {next:51,rows:"0 Item_Fruit_A 2\n"} : undefined;
  assert.equal(inventory(api).status,"unavailable");
  api.pouch.material_page = () => ({ next:0, rows:"" });
  assert.equal(inventory(api).status,"unavailable");
});

test("inventory list and search use localized labels and stable IDs with fallback", () => {
  const api = mock();
  api.msg = { text: (file, key) => {
    assert.equal(file, "ActorMsg/PouchContent");
    return key === "Item_Fruit_A_Name" ? "Apfel" : undefined;
  } };
  const snap = inventory(api);
  assert.equal(list(snap).items.length, 3);
  for (const term of ["Apfel","apple",apple]) {
    const [item] = findMaterials(snap, term).matches;
    assert.equal(item.name, apple);
    assert.equal(item.count, 5);
    assert.equal(item.label,"Apfel");
  }
  assert.equal(findMaterials(snap, meat).matches[0].label,"Raw Gourmet Meat");
  assert.equal(preview(five,snap).ingredients[0].label,"Apfel");
});
