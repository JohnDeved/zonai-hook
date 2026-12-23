/* menu.c with the loader's real takers.m between the controller and the game: what the game gets while a window is up,
   as it closes with a button held, and when its event, a load, the switch or the library ends it. The pouch, the event
   and the cases' helpers are menu_test.c's. */
int menu_main(int argc, char **argv); /* menu_test's own, not run here */
#define main menu_main
#include "menu_test.c"
#undef main
int h_take_pad(const char *key, int on);
int h_pad_read(const char *key, ZNPadIn *out);
void pad_takers(int style, int n, ZNNpad *o);
static ZNHost real;
static ZNNpad game;
static int leaks, frames_up, frames_free;
static uint64_t down;
static int32_t lx;

static void tick_(void) {
    game = (ZNNpad){.buttons = down, .lx = lx, .attributes = 1};
    pad_takers(3, 1, &game);
    if (taken) {
        frames_up++;
        leaks += game.buttons || game.lx || game.ly || game.rx || game.ry;
    } else {
        frames_free++;
    }
    event_frame();
    menu_frame_tick();
    signal_now = signal_late;
    now_ = late;
}

static void run_(int n) {
    while (n--) {
        tick_();
    }
}

static void tap(uint64_t b) {
    down = b;
    run_(3);
    down = 0;
    run_(3);
}

static void choose_(int what, uint64_t hold) {
    down = hold;
    event_at = AT_WAIT;
    event_wait = 8;
    event_tries = 0;
    event_request = signal_now = signal_late = what;
    run_(6);
    down = 0;
    run_(4);
}

int main(void) {
    assert(repair_limits("data/game/durability.txt") > 200);
    enabled = &on;
    bound = 1;
    selection.at.g_pouch_mgr = 0x39601e8;
    selection.pouch_equip_selected = equip_selected;
    atomic_store(&label, 1);
    reset();
    real = host;
    real.take_pad = h_take_pad;
    real.pad_read = h_pad_read;
    zn_host = &real;
    /* no window: the game gets everything as it is, Rest included */
    down = ZN_BUTTON_A | ZN_BUTTON_ZR;
    lx = 1234;
    run_(5);
    assert(game.buttons == down && game.lx == 1234);
    down = 0;
    lx = 0;
    run_(2);
    event_at = AT_ASK;
    event_wait = 6;
    signal_now = signal_late = ASK;
    static ZNContext c;
    at_label(&c);
    run_(12);
    assert(event_at == AT_MENU && !taken);
    down = ZN_BUTTON_A;
    run_(1);
    assert(game.buttons == ZN_BUTTON_A);
    down = 0;
    run_(1);
    /* picker: A still held from the menu does nothing; moves, plus, sticks never reach the game */
    choose_(PICK, ZN_BUTTON_A);
    assert(taken && phase == PICKER && picker.at[0] == 0);
    tap(ZN_BUTTON_PLUS | ZN_BUTTON_ZL);
    lx = 30000;
    run_(5);
    lx = 0;
    run_(3);
    assert(picker.tab == 1);
    tap(ZN_BUTTON_L);
    assert(picker.tab == 0);
    tap(ZN_BUTTON_DOWN);
    tap(ZN_BUTTON_A);
    run_(80);
    assert(phase == CARD && now_.gear[MELEE].row[1].life == 15 && now_.gear[MELEE].row[0].life == 7);
    tap(ZN_BUTTON_A);
    assert(phase == PICKER);
    /* B leaves and stays held: it is kept from the game until let go, then a new press arrives */
    down = ZN_BUTTON_B;
    int freed = 0;
    for (int i = 0; i < 40; i++) {
        tick_();
        if (!taken) {
            freed++;
            assert(!game.buttons || freed < 2);
            assert(!(freed > 1 && game.buttons));
        }
    }
    assert(freed > 20 && event_at == AT_MENU);
    down = 0;
    run_(2);
    down = ZN_BUTTON_B;
    run_(1);
    assert(game.buttons == ZN_BUTTON_B);
    down = 0;
    run_(2);
    /* the trade, then the event dies with a window up: the controller is the game's again */
    choose_(CRAFT, ZN_BUTTON_A);
    assert(taken && phase == PREVIEW);
    tap(ZN_BUTTON_A);
    run_(12);
    assert(phase == CARD && now_.wood == 7 && now_.arrows == 74);
    event_at = AT_FIELD;
    run_(LOST + 20);
    assert(!taken);
    down = ZN_BUTTON_X;
    lx = -5;
    run_(2);
    assert(game.buttons == ZN_BUTTON_X && game.lx == -5);
    down = 0;
    lx = 0;
    /* a save loads, the mod goes off, the library stops, each with a window up */
    for (int i = 0; i < 3; i++) {
        reset();
        zn_host = &real;
        event_at = AT_ASK;
        event_wait = 6;
        signal_now = signal_late = ASK;
        at_label(&c);
        run_(12);
        choose_(PICK, 0);
        assert(taken);
        loading = i == 0;
        on = i != 1;
        if (i == 2) {
            (void)zn_stop();
        }
        run_(2);
        assert(!taken);
        down = ZN_BUTTON_Y;
        run_(1);
        assert(game.buttons == ZN_BUTTON_Y);
        down = 0;
        run_(1);
        loading = 0;
        on = 1;
    }
    assert(!leaks);
    (void)printf(
        "PASS routing through the loader's takers.m: %d frames with a window, nothing reached the game; %d without, "
        "given back each time\n",
        frames_up,
        frames_free
    );
}
