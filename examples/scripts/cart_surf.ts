// No shield wear surfing on carts, sleds and ice: mods/cart_surf.c as a script. Right after the game loads a shield's
// surf wear ratio into s0 (shield_surf_wear_load: x0 the shield; shield_surf_hit_wear_load: x9 the shield), the ratio
// is 0 when the shield is fused with something slippery. To run it instead of the C mod: switch cart_surf off in the
// panel, then copy this into <data>/zonai/scripts/.
const on = game.switch('No shield wear surfing on carts, sleds, ice')
const { WEAPON_FUSED, WEAPON_FLAGS, WEAPON_SLIPPERY } = game.offsets

function noWear(ctx: PatchContext, shield: number): void {
  if (
    on() &&
    game.mem.u8(shield + WEAPON_FUSED) &&
    (game.mem.u32(shield + WEAPON_FLAGS) ?? 0) & WEAPON_SLIPPERY
  ) {
    ctx.setS(0, 0) // the ratio the game just loaded: none
  }
}

game.patch.after('shield_surf_wear_load', ctx => noWear(ctx, ctx.x(0)))
game.patch.after('shield_surf_hit_wear_load', ctx => noWear(ctx, ctx.x(9)))
