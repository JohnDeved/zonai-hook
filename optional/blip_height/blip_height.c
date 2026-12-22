/* A side-by-side test of the map icons' static height chevron (src/sdk/shapes.c, the code itself): a library of its own
   ("load" and "unload" of the running loader), so the sdk.dylib that is in stays as it is. Its icons are in a table of
   its own (h->keep by its own name) and its marks are its own set beside the SDK's. Around the place the player is at
   when it comes in, on the map's layer there:
     pink   60 m north, the same height: a plain dot;
     yellow 60 m east, 12 m up: a black chevron up;
     blue   60 m west, 12 m down: a white chevron down;
     orange 1500 m south, 60 m up: held at the minimap's rim along its bearing, a chevron up.
   They stay where they are: climbing or falling changes their chevrons. Nothing is hooked or patched, nothing is
   written in the game: the map screen is read (map.c), the player's place asked through the SDK that is in. */
#include "../../src/sdk/map.c"    /* NOLINT(bugprone-suspicious-include): the code under test, whole */
#include "../../src/sdk/shapes.c" /* NOLINT(bugprone-suspicious-include): the same */

static const SDK *sdk;
static const uint32_t *on;
static int placed; /* its icons are in */

/* the two calls map.c and shapes.c make of the SDK: the one that is in answers them */
int sdk_gd_get_bool(const char *path, int *value) {
    return sdk->gd_get_bool(path, value);
}

int sdk_player_pos(float *xyz) {
    return sdk->player_pos(xyz);
}

static void place(const float at[3], int layer) {
    static const struct {
        float d[3];
        uint32_t rgba;
        int edge;
    } icons[] = {
        {{0, 0, -60}, 0xff4fd8ffU, 0},
        {{60, 12, 0}, 0xffd23cffU, 0},
        {{-60, -12, 0}, 0x1f3fbfffU, 0},
        {{0, 60, 1500}, 0xff8a1effU, 1},
    };

    for (size_t i = 0; i < sizeof icons / sizeof icons[0]; i++) {
        float xyz[3];
        for (int c = 0; c < 3; c++) {
            xyz[c] = at[c] + icons[i].d[c];
        }
        xyz[2] = fminf(xyz[2], WORLD_Z);
        const int id = sdk_map_icon_add3(ZN_LIB, xyz, layer, (int)icons[i].rgba, SDK_ICON_ALTITUDE);
        placed += id != 0;
        if (icons[i].edge) {
            (void)sdk_map_icon_edge(id, 1);
        }
    }
    ZN_LOG("%d icons around %.1f %.1f %.1f, layer %d", placed, (double)at[0], (double)at[1], (double)at[2], layer);
}

static void frame(void) {
    if (!*on) {
        if (placed) {
            (void)sdk_map_shape_clear(ZN_LIB);
            placed = 0;
        }
    } else if (!placed) {
        /* the minimap at rest shows the player's own layer: placed once it is drawn and the player is there */
        static int wait;
        MapView v;
        float at[3];
        if (++wait >= SCREEN_AGAIN) {
            wait = 0;
            if (map_view(map_screen_now(), &v) && v.view == MAP_VIEW_MINI && sdk_player_pos(at)) {
                place(at, v.layer);
            }
        }
    }
    shapes_frame();
}

ZN_MOD(blip_height, 90, "blip_height", "Height chevrons on the map (test)", "Map height test", NULL) {
    sdk = sdk_use(h);
    on = h->sw("blip_height");
    if (!ZN_HAS(h, shape_marks) || !sdk || !on || !map_resolve()) {
        ZN_LOG("needs the loader's shape_marks, the SDK and the map's places");
        return 0;
    }
    shapes_init(h);
    if (!t || !heights || !edge_ids) {
        ZN_LOG("no kept memory");
        return 0;
    }
    (void)sdk_map_shape_clear(ZN_LIB); /* a build of it before this one's */
    h->on_frame(frame);
    return 1;
}

ZN_STOP {
    (void)sdk_map_shape_clear(ZN_LIB);
    return 1;
}
