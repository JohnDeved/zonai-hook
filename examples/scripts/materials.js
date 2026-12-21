import { inventory, list, search } from "./lib/inventory.js";

const log = x => console.log("inventory " + JSON.stringify(x));
game.on("command", line => {
  const [command, op, ...args] = line.trim().split(/\s+/);
  if (command !== "inventory") return;
  if (op !== "list" && op !== "search") return log({ commands: ["list", "search"] });
  const snapshot = inventory();
  if (snapshot.status !== "ok") return log(snapshot);
  const items = op === "list" ? list(snapshot).items : search(snapshot, args.join(" ")).matches;
  log({ matches: items.length });
  items.forEach(log);
});
