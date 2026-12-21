/* The campfire's windows drawn offline as the game would show them, into <dir>/campfire_*.png (to be looked at), with
   the sizes, an empty model, long names and missing icons checked. draw_test <dir> [icon folder] */
#include "ui.h"

#include <ImageIO/ImageIO.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *icons = "/nonexistent";

static void save(const UiModel *m, const char *dir, const char *name) {
    char path[1200];
    CGImageRef image = ui_draw(m, 2, icons);
    assert(image);
    const CGSize size = ui_size(m);
    assert(CGImageGetWidth(image) == (size_t)(size.width * 2) && CGImageGetHeight(image) == (size_t)(size.height * 2));
    assert(size.width <= 640 && size.height <= 480);
    const int n = snprintf(path, sizeof path, "%s/campfire_%s.png", dir, name);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, n, 0);
    CGImageDestinationRef out = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    assert(out);
    CGImageDestinationAddImage(out, image, NULL);
    assert(CGImageDestinationFinalize(out));
    CFRelease(out);
    CFRelease(url);
    CGImageRelease(image);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    icons = argc > 2 ? argv[2] : icons;
    const UiModel picker = {
        .kind = UI_PICKER,
        .title = "Repair Gear",
        .hint = "Cost: none",
        .foot = "A  Repair      B  Back      L/R  Category",
        .tabs = 3,
        .on = 0,
        .tab = {"Melee weapon (4)", "Bow (2)", "Shield (1)"},
        .rows = 6,
        .first = 0,
        .total = 11,
        .row = {
            {.icon = "Weapon_Sword_101",
             .badge = "Item_Ore_D",
             .name = "Zonaite Sword + Topaz",
             .note = "#1  Equipped",
             .value = "7 / 15",
             .equipped = 1},
            {.icon = "Weapon_Sword_101",
             .badge = "Item_Ore_D",
             .name = "Zonaite Sword + Topaz",
             .note = "#2",
             .value = "7 / 15",
             .chosen = 1},
            {.icon = "Weapon_Lsword_174", .name = "Giant Boomerang", .note = "#3", .value = "3 / 25"},
            {.icon = "Weapon_Spear_127",
             .name = "Drillshaft of the Extraordinarily Long Name",
             .note = "#4",
             .value = "10 / 50"},
            {.icon = "Weapon_Sword_070",
             .name = "Master Sword",
             .note = "#5  Recovers by itself",
             .value = "9 / 40",
             .dim = 1},
            {.icon = "Weapon_Sword_105",
             .badge = "Item_Enemy_148",
             .name = "Soldier's Broadsword + Moblin Horn",
             .note = "#6  Fused item still protects it",
             .value = "9 / 41",
             .dim = 1},
        },
    };
    const UiModel preview = {
        .kind = UI_PREVIEW,
        .title = "Craft 5 Arrows",
        .foot = "A  Craft      B  Back",
        .rows = 2,
        .row = {
            {.icon = "Obj_FireWoodBundle", .name = "Wood", .note = "Cost: 1", .value = "8 \u2192 7", .delta = "-1"},
            {.icon = "NormalArrow", .name = "Arrow", .note = "You get: 5", .value = "69 \u2192 74", .delta = "+5"}
        },
    };
    const UiModel none = {
        .kind = UI_PREVIEW,
        .title = "Craft 5 Arrows",
        .hint = "You need 1 wood bundle.",
        .tone = TONE_BAD,
        .foot = "B  Back",
        .rows = 2,
        .row = {
            {.icon = "Obj_FireWoodBundle", .name = "Wood", .note = "Cost: 1", .value = "0", .tone = TONE_BAD},
            {.icon = "NormalArrow", .name = "Arrow", .note = "You get: 5", .value = "74"}
        },
    };
    const UiModel receipt = {
        .kind = UI_RESULT,
        .title = "Crafted",
        .tone = TONE_GOOD,
        .foot = "A  OK",
        .rows = 2,
        .row = {
            {.icon = "Obj_FireWoodBundle", .name = "Wood", .value = "8 \u2192 7", .delta = "-1"},
            {.icon = "NormalArrow", .name = "Arrow", .value = "69 \u2192 74", .delta = "+5", .tone = TONE_GOOD}
        },
    };
    const UiModel repaired = {
        .kind = UI_RESULT,
        .title = "Repariert",
        .hint = "Kosten: keine",
        .tone = TONE_GOOD,
        .foot = "A  OK",
        .rows = 1,
        .row = {
            {.icon = "Weapon_Sword_101",
             .badge = "Item_Ore_D",
             .name = "Sonanium-Schwert + Topas",
             .note = "#2",
             .value = "7 \u2192 15",
             .delta = "Haltbarkeit",
             .tone = TONE_GOOD}
        },
    };
    const UiModel nothing = {0};
    save(&picker, dir, "picker");
    save(&preview, dir, "preview");
    save(&none, dir, "preview_none");
    save(&receipt, dir, "receipt");
    save(&repaired, dir, "repaired");
    assert(!ui_draw(&nothing, 2, icons) && !ui_draw(&picker, 0, icons));
    assert(ui_size(&picker).height > ui_size(&preview).height);
    puts("PASS windows drawn");
    return 0;
}
