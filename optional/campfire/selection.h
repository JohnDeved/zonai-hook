#pragma once
#include "sdk/repair.h"

/* 1.4.3: pause_item_action_do and OneShotEquipActiveEquipmentFromPouch
   both pass (manager, category, index, -1) to the same selection function.
   Bind only that call. Leave the player's inventory cursor alone. */
#define SELECTION_PLACES(X, F) X(g_pouch_mgr) F(pouch_equip_selected, void, (void *, int, int, int))
ZN_PLACES(selection, SELECTION_PLACES)
#undef SELECTION_PLACES

static int selection_init(void) {
    return selection_resolve() && selection.at.g_pouch_mgr == 0x39601e8
        && selection.at.pouch_equip_selected == 0x20a1128 && game_u32(AT(zn_host, 0x20a1128)) == 0xa9be7bfd
        && game_u32(AT(zn_host, 0x2175174)) == 0x97fcafed && game_u32(AT(zn_host, 0x252347c)) == 0x97edf72b
        && game_u32(AT(zn_host, 0x20a1178)) == 0x94001c81;
}

static uint64_t selection_manager(void) {
    return game_u64(game_global(selection.at.g_pouch_mgr));
}

static int select_detached(uint64_t manager, int slot) {
    int index = 0;
    if (!manager || !selection.pouch_equip_selected || sdk_loading() || !sdk_player_actor() || slot < 0
        || slot >= sdk_gd_size("Pouch.Weapon.Content") || !sdk_gd_get_int("Pouch.Weapon.EquipIndex", &index)
        || index != -1 || sdk_player_equipped(DYNAMIC_EQUIPMENT_SLOT_WEAPON) || selection_manager() != manager) {
        return 0;
    }
    selection.pouch_equip_selected((void *)(uintptr_t)manager, POUCH_CATEGORY_WEAPON, slot, -1);
    return 1; /* dispatched only; the actor and inventory must still be verified */
}
