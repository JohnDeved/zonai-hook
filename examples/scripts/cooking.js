// Optional command adapter. The library itself registers no handlers.
import { inventory } from "./lib/inventory.js";
import { preview } from "./lib/cooking.js";

const log = x => console.log("cooking " + JSON.stringify(x));
game.on("command", line => {
  const [command, op, ...args] = line.trim().split(/\s+/);
  if (command !== "cooking") return;
  if (op === "preview") {
    const request = args.map(token => {
      const match = /^([A-Za-z0-9_]+)(?:\*([1-5]))?$/.exec(token);
      return match && { name: match[1], count: Number(match[2] || 1) };
    });
    log(preview(request, inventory()));
    return;
  }
  log({ commands: ["preview"] });
});
