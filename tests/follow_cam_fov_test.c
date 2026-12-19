/* mods/follow_cam.c's field of view and right stick (mods/follow_cam_fov.h; the source included): the values (one a
   place, the game's own by default, saved through the loader's "value" command), the right stick in a finished Select
   hold (up and down the distance as before, left and right the active place's field of view, one step a push, rearmed
   only in the middle, a diagonal waiting), nothing for a tap, Plus, the stick outside a hold or the game's camera, a
   menu; the first hold still cycling; the controller's field of view as the camera's thread writes it (nothing while
   a place adds none, eased in and out, the game's own back when done, no drift whether the game writes its own each
   frame or once, a zoom and another mod's value the game's, a value of ours put back known), the bow's hold on top,
   freecam's flight (its surface: ours out at once with the game's own back, its zoom never written over or learnt,
   eased in again after it lands; mid-aim too), and no game query in the part. */
#include "../mods/follow_cam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, tested */

#include <unistd.h>

const ZNHost *zn_host; /* the library's (src/lib/module.c): the fake host here */

static int failures;

static void expect(int ok, const char *what) {
    if (!ok) {
        (void)fprintf(stderr, "FAIL %s\n", what);
        failures++;
    }
}

/* the fake host: the panel's values (fov_values' registrations), the commands posted, the last note */
static double panel[MODES];
static char registered[MODES][2][96];
static double ranges[MODES][3];
static int nvalues;
static char posted[8][96];
static int nposted;
static char noted[256];
static char logged[1024];
static uint32_t switch_on = 1;

static const double *fake_value(const char *key, const char *title, double lo, double hi, double fallback) {
    if (nvalues >= MODES) {
        return NULL;
    }
    (void)snprintf(registered[nvalues][0], sizeof registered[0][0], "%s", key);
    (void)snprintf(registered[nvalues][1], sizeof registered[0][1], "%s", title);
    ranges[nvalues][0] = lo;
    ranges[nvalues][1] = hi;
    ranges[nvalues][2] = fallback;
    panel[nvalues] = fallback;
    return &panel[nvalues++];
}

static void fake_post(const char *line) {
    (void)snprintf(posted[nposted++ % 8], sizeof posted[0], "%s", line);
}

static void fake_note(const char *text, int bad) {
    (void)snprintf(noted, sizeof noted, "%s%s", bad ? "! " : "", text);
}

__attribute__((format(printf, 1, 2))) static void fake_log(const char *fmt, ...) {
    const size_t used = strlen(logged);
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(logged + used, sizeof logged - used, fmt, ap);
    va_end(ap);
}

static int fake_input(void) {
    return 1;
}

/* freecam's surface as the loader hands it out: flying while freecam_up */
static int freecam_up;

static int fake_flying(void) {
    return freecam_up;
}

static const FreecamApi FAKE_FREECAM = {fake_flying};

static const void *fake_use(const char *name, int version) {
    return strcmp(name, "freecam") == 0 && version == 1 ? (const void *)&FAKE_FREECAM : NULL;
}

static ZNHost host;
static Kept game_kept;
static const double DIST[5] = {0.38, 0.55, 0.45, 0.6, 1.5}; /* shoulder, right, ease, close, far (the panel's) */

/* the host and the places as the panel has them; every field of view the game's own */
static void fake_host(void) {
    host = (ZNHost){
        .size = sizeof host,
        .value = fake_value,
        .post = fake_post,
        .note = fake_note,
        .log = fake_log,
        .game_input = fake_input,
        .use = fake_use,
    };
    zn_host = &host;
    freecam_up = 0;
    nvalues = nposted = 0;
    noted[0] = logged[0] = 0;
    memset(fov_sent_at, 0, sizeof fov_sent_at);
    expect(fov_values(&host), "the four values registered");
    v_near = &DIST[0];
    v_shoulder = &DIST[1];
    v_ease = &DIST[2];
    v_close = &DIST[3];
    v_far = &DIST[4];
    game_kept = (Kept){.from = STOCK, .to = STOCK};
    kept = &game_kept;
    on = on_select = &switch_on;
}

/* a value each place, the game's own (0) unless set, in the panel's range; saved by the loader (its "value" command) */
static void test_values(void) {
    fake_host();
    const char *keys[MODES] = {"follow_cam.fov_stock", "follow_cam.fov_far", "follow_cam.fov_shoulder"};
    for (int i = 0; i < MODES; i++) {
        expect(i == MODE_CENTER || strcmp(registered[i][0], keys[i]) == 0, "its key");
        expect(strlen(registered[i][0]) < 40 && strlen(registered[i][1]) < 80, "the loader's key and title sizes");
        expect(ranges[i][0] == FOV_LO && ranges[i][1] == FOV_HI && ranges[i][2] == 0, "a range, the game's own first");
        expect(same_look(preset(i), (Look){preset(i).scale, preset(i).shift, 0}), "unset: the game's field of view");
    }
    expect(strcmp(registered[MODE_CENTER][0], "follow_cam.fov_close") == 0, "the close place's");
    expect(freecam == &FAKE_FREECAM, "freecam's surface taken (\"freecam\" 1)");
    expect(same_look(preset(MODE_STOCK), STOCK), "the game's own place: STOCK");
    panel[MODE_FAR] = 10;
    expect(preset(MODE_FAR).fov == 10 && preset(MODE_FAR).scale == 1.5, "far: its own degrees, its distance");
    expect(preset(MODE_SHOULDER).fov == 0 && preset(MODE_STOCK).fov == 0, "the others' untouched");
    panel[MODE_FAR] = 99;
    expect(fov_deg(MODE_FAR) == FOV_HI && fov_deg(-1) == 0 && fov_deg(MODES) == 0, "clamped; no such place: 0");
    v_fov[MODE_FAR] = NULL;
    expect(fov_deg(MODE_FAR) == 0, "no value: the game's own");
}

/* the right stick in a finished hold: up and down the distance (as before), left and right the field of view; one step
   a push, rearmed only with both axes back in the middle; a diagonal waits for its axis (no flip, no double) */
static void test_stick_axes(void) {
    int armed = 1;
    expect(stick_step(&armed, 25000, 0) == STICK_LR && !armed, "right: wider");
    expect(stick_step(&armed, 32767, 0) == 0, "held: no repeat");
    expect(stick_step(&armed, 12000, 0) == 0 && !armed, "eased off, not free: not armed");
    expect(stick_step(&armed, 2000, 3000) == 0 && armed, "the middle: armed");
    expect(stick_step(&armed, -25000, 0) == -STICK_LR, "left: narrower");
    (void)stick_step(&armed, 0, 0);
    expect(stick_step(&armed, 0, 25000) == -1 && stick_step(&armed, 0, 0) == 0, "up: nearer, as before");
    expect(stick_step(&armed, 0, -25000) == 1, "down: farther, as before");
    (void)stick_step(&armed, 0, 0);
    expect(stick_step(&armed, 25000, 25000) == 0 && armed, "a diagonal: no step, still armed");
    expect(stick_step(&armed, 25000, -23000) == 0 && stick_step(&armed, 23000, 25000) == 0, "around it: nothing");
    expect(stick_step(&armed, 30000, 20000) == STICK_LR, "then clearly sideways: one step");
    expect(stick_step(&armed, 20000, 30000) == 0 && stick_step(&armed, 0, 32767) == 0, "turned up unfreed: nothing");
    expect(stick_step(&armed, 0, 8000) == 0 && armed, "the middle again");
    expect(stick_step(&armed, -15000, 30000) == -1 && !armed, "mostly up: nearer, its axis ahead");
    expect(stick_step(&armed, -30000, 0) == 0, "slid sideways unfreed: no field of view step");
    expect(stick_step(&armed, 20000, 0) == 0 && !armed, "free only when both axes are");
    expect(stick_step(&armed, 9000, -9000) == 0 && armed, "both in the middle: armed");
    expect(stick_step(&armed, 20900, 0) == 0 && armed, "short of a push: nothing");
}

/* one read of the controller in the hold state given (Minus held unless idle), the stick at rx, ry: what the game got
 */
static ZNNpad read_once(int state, int32_t rx, int32_t ry) {
    ZNNpad o[1] = {{.buttons = ZN_BUTTON_A | (state == HOLD_IDLE ? 0 : ZN_BUTTON_MINUS), .rx = rx, .ry = ry}};
    holds[0].state = state;
    holds[0].was = state != HOLD_IDLE;
    atomic_store(&stepped_at, 0); /* each push its own (PRESS_GAP_NS apart in play) */
    pad(0, 1, o);
    return o[0];
}

/* a push in a finished hold, then the stick back in the middle */
static void push(int32_t rx, int32_t ry) {
    (void)read_once(HOLD_DONE, rx, ry);
    (void)read_once(HOLD_DONE, 0, 0);
}

/* a finished hold: sideways the active place's field of view, posted for the loader (saved), noted; the ends stop it;
   two pushes before the loader takes the first go on from it; up and down the place as before */
static void test_pad_steps(void) {
    fake_host();
    atomic_store(&bind_mask, HOLD_BIT);
    atomic_store(&cam_special, 0);
    atomic_store(&game_kept.mode, MODE_SHOULDER);
    holds[0] = (Hold){.armed = 1};
    const ZNNpad got = read_once(HOLD_DONE, 25000, 0);
    expect(got.rx == 0 && got.ry == 0 && (got.buttons & ZN_BUTTON_MINUS) == 0, "the stick and Select kept");
    expect(nposted == 1 && strcmp(posted[0], "value follow_cam.fov_shoulder 5") == 0, "the shoulder's +5 posted");
    expect(strstr(noted, "over the shoulder, field of view +5 degrees (right stick)") != NULL, "noted");
    panel[MODE_SHOULDER] = 5; /* the loader took it (50 ms later) */
    (void)read_once(HOLD_DONE, 0, 0);
    push(-25000, 0);
    push(-25000, 0);
    expect(nposted == 3 && strcmp(posted[2], "value follow_cam.fov_shoulder -5") == 0, "on from the one posted");
    expect(strstr(noted, "field of view -5 degrees") != NULL, "noted narrower");
    panel[MODE_SHOULDER] = FOV_HI;
    memset(fov_sent_at, 0, sizeof fov_sent_at);
    push(25000, 0);
    expect(nposted == 3 && strstr(noted, "+30 degrees, the widest") != NULL, "the widest: none posted, said");
    panel[MODE_SHOULDER] = 0;
    memset(fov_sent_at, 0, sizeof fov_sent_at);
    push(0, -25000);
    expect(atomic_load(&game_kept.mode) == MODE_CENTER && nposted == 3, "down: farther, the field of view as it was");
    push(25000, 0);
    expect(strcmp(posted[3], "value follow_cam.fov_close 5") == 0, "the active place's only");
    expect(panel[MODE_STOCK] == 0 && panel[MODE_FAR] == 0, "no other place's");
    push(25000, 25000);
    expect(nposted == 4 && atomic_load(&game_kept.mode) == MODE_CENTER, "a diagonal: nothing");
}

/* no step outside a finished hold or while the camera is the game's: a tap, a press with Plus, the stick alone, a menu,
   climbing (the game's camera): the stick the game's */
static void test_pad_none(void) {
    fake_host();
    atomic_store(&bind_mask, HOLD_BIT);
    atomic_store(&game_kept.mode, MODE_FAR);
    const int states[3] = {HOLD_WAIT, HOLD_PASS, HOLD_IDLE};
    for (int i = 0; i < 3; i++) {
        holds[0] = (Hold){.armed = 1};
        const ZNNpad got = read_once(states[i], 25000, 0);
        expect(got.rx == 25000 && nposted == 0, "a tap, Plus, the stick alone: the game's stick, nothing posted");
    }
    holds[0] = (Hold){.armed = 1};
    atomic_store(&cam_special, 1);
    expect(read_once(HOLD_DONE, -25000, 0).rx == -25000 && nposted == 0, "the game's camera: the game's stick");
    atomic_store(&cam_special, 0);
    atomic_store(&menu_open, 1);
    holds[0] = (Hold){0};
    ZNNpad o[1] = {{.buttons = ZN_BUTTON_MINUS | ZN_BUTTON_PLUS}};
    pad(0, 1, o);
    expect(holds[0].state == HOLD_PASS, "a menu (or Minus + Plus): passed to the game");
    expect(read_once(HOLD_PASS, 25000, 0).rx == 25000 && nposted == 0, "and its stick the game's");
    atomic_store(&menu_open, 0);
    expect(panel[MODE_FAR] == 0 && atomic_load(&game_kept.mode) == MODE_FAR, "nothing changed");
}

/* holding Select still cycles once (the first switch), then sideways steps the place it went to */
static void test_first_hold(void) {
    fake_host();
    atomic_store(&bind_mask, HOLD_BIT);
    atomic_store(&cam_live, zn_now_ns() - ZN_MS(1)); /* the camera updated just now */
    atomic_store(&pressed_at, 0);
    atomic_store(&game_kept.mode, MODE_STOCK);
    holds[0] = (Hold){0};
    ZNNpad o[1] = {{.buttons = ZN_BUTTON_MINUS}};
    pad(0, 1, o);
    expect(holds[0].state == HOLD_WAIT && atomic_load(&game_kept.mode) == MODE_STOCK, "pressed: waiting");
    (void)usleep(450000);
    atomic_store(&cam_live, zn_now_ns() - ZN_MS(1)); /* the camera updated just now */
    o[0] = (ZNNpad){.buttons = ZN_BUTTON_MINUS};
    pad(0, 1, o);
    expect(atomic_load(&game_kept.mode) == MODE_FAR && strstr(noted, "farther back (Select held)") != NULL, "cycled");
    push(25000, 0);
    expect(nposted == 1 && strcmp(posted[0], "value follow_cam.fov_far 5") == 0, "then the new place's wider");
    expect(atomic_load(&game_kept.mode) == MODE_FAR, "once a hold: no second cycle");
    panel[MODE_FAR] = 5;
    holds[0] = (Hold){0};
    (void)read_once(HOLD_IDLE, 0, 0);
    go_to(MODE_FAR, "command");
    expect(strstr(noted, "farther back, field of view +5 degrees (command)") != NULL, "a place's note says its own");
    atomic_store(&bind_mask, 0);
}

/* the controller (its field of view at CONTROLLER_FOV) and the gameplay camera */
static uint8_t ctl[0x200] __attribute__((aligned(8)));
static uint8_t cam_obj[0x100] __attribute__((aligned(8)));
static _Atomic uint64_t cam_word;

static uint64_t fov_at(void) {
    return (uint64_t)(uintptr_t)ctl + CONTROLLER_FOV;
}

static float field(void) {
    float f = 0;
    memcpy(&f, ctl + CONTROLLER_FOV, sizeof f);
    return f;
}

static void game_writes(float f) {
    memcpy(ctl + CONTROLLER_FOV, &f, sizeof f);
}

static uint32_t bits(float f) {
    uint32_t b = 0;
    memcpy(&b, &f, sizeof b);
    return b;
}

static float rad(double deg) {
    return (float)(deg * DEG);
}

/* 1 when the field shows about deg degrees (ours marked in its last 8 bits: under 0.003 degrees) */
static int shows(double deg) {
    return fabs((double)field() - (deg * DEG)) < 5e-5;
}

/* one camera update's field of view (begin, end) at 20 Hz: what the field holds after */
static float update(FovView *v, double deg) {
    const FovSeen seen = fov_begin(v, fov_at(), deg, 0.05);
    fov_end(v, fov_at(), seen);
    return field();
}

/* a place adding nothing: the field never written, whatever the game puts there */
static void test_field_none(void) {
    FovView v = {0};
    const float own[4] = {rad(50), rad(55), rad(30), rad(10)};
    for (int i = 0; i < 40; i++) {
        game_writes(own[i / 10]);
        expect(bits(update(&v, 0)) == bits(own[i / 10]) && v.wrote == 0, "nothing written, nothing ours");
    }
}

/* The game writing its own once (it stays): the degrees eased in on it, ours marked, the game's own kept under them
   (no drift), the game's own back exactly when they end, nothing after; a new own value of the game's picked up, also
   where it is one ours showed before (50 + 5, its 55). */
static void test_field_once(void) {
    FovView v = {0};
    game_writes(rad(50));
    (void)update(&v, 10);
    expect(shows(50 + (10.0 / 3)) && v.wrote != 0, "eased in (a third at 20 Hz)");
    for (int i = 0; i < 200; i++) {
        (void)update(&v, 10);
    }
    expect(shows(60) && bits(field()) != bits(rad(60)) && bits(v.native) == bits(rad(50)), "+10, marked, no drift");
    (void)update(&v, 4);
    expect(shows(54) && bits(v.native) == bits(rad(50)), "a look easing back: on the game's own");
    expect(bits(update(&v, 0)) == bits(rad(50)) && v.wrote == 0, "done: the game's own back, exactly");
    game_writes(rad(52));
    expect(bits(update(&v, 0)) == bits(rad(52)), "then nothing written");
    game_writes(rad(50));
    for (int i = 0; i < 5; i++) {
        (void)update(&v, 5);
    }
    expect(shows(55), "+5 on 50");
    game_writes(rad(55)); /* the game's own 55 (indoors): one ours showed */
    (void)update(&v, 5);
    expect(shows(60) && bits(v.native) == bits(rad(55)), "its own 55 picked up: 60");
}

/* the game writing its own every frame: the same, no drift */
static void test_field_every(void) {
    FovView v = {0};
    float after10 = 0;
    for (int i = 0; i < 200; i++) {
        game_writes(rad(50));
        const float f = update(&v, -10);
        after10 = i == 10 ? f : after10;
    }
    expect(shows(40) && bits(field()) == bits(after10) && bits(v.native) == bits(rad(50)), "-10 on 50, no drift");
    game_writes(rad(50));
    expect(bits(update(&v, 0)) == bits(rad(50)) && v.wrote == 0, "done: its own left as written");
}

/* the game's own not an ordinary view (a bow's 30, another mod's 70): the degrees eased out to exactly its own, then
   nothing; ordinary again: eased back in */
static void test_field_zoom(void) {
    FovView v = {0};
    game_writes(rad(50));
    for (int i = 0; i < 5; i++) {
        (void)update(&v, 10);
    }
    game_writes(rad(30));
    (void)update(&v, 10);
    expect(shows(30 + (20.0 / 3)), "a zoom: easing out");
    (void)update(&v, 10);
    expect(bits(update(&v, 10)) == bits(rad(30)) && v.wrote == 0, "then exactly the game's own");
    expect(bits(update(&v, 10)) == bits(rad(30)), "and nothing written");
    game_writes(rad(50));
    (void)update(&v, 10);
    expect(shows(50 + (10.0 / 3)), "ordinary again: eased in");
    (void)update(&v, 10);
    expect(shows(60) || shows(50 + (20.0 / 3)), "on its way");
    game_writes(rad(70));
    for (int i = 0; i < 4; i++) {
        (void)update(&v, 10);
    }
    expect(bits(field()) == bits(rad(70)) && v.wrote == 0, "wider than the game's play (another mod's): its own");
}

/* another mod's value (freecam's zoom) then a value of ours put back (its landing): the game's own under ours known,
   no degrees on degrees; a field with no number in it never written */
static void test_field_put_back(void) {
    FovView v = {0};
    game_writes(rad(50));
    for (int i = 0; i < 5; i++) {
        (void)update(&v, 10);
    }
    const float ours = field();
    for (int i = 0; i < 5; i++) {
        game_writes(rad(20));
        (void)update(&v, 10);
    }
    expect(bits(field()) == bits(rad(20)), "another mod's zoom: its own, nothing written");
    game_writes(ours);
    for (int i = 0; i < 5; i++) {
        (void)update(&v, 10);
    }
    expect(shows(60) && bits(v.native) == bits(rad(50)), "ours put back: the game's 50 under it, 60 (not 70)");
    const float bad[3] = {nanf(""), 0, -1};
    for (int i = 0; i < 3; i++) {
        FovView fresh = {0};
        game_writes(bad[i]);
        expect(bits(update(&fresh, 10)) == bits(bad[i]) && fresh.wrote == 0, "no number: nothing written");
    }
    FovView none = {0};
    expect(fov_begin(&none, 0, 10, 0.05).found == 0 && none.native == 0, "no controller: nothing");
}

/* Freecam flying (its surface): the field of view freecam's. The game writing its own once or every frame: ours taken
   out at once, the game's own 50 back exactly; freecam's zoom never written over nor learnt (in the ordinary band
   too); landed (its put-back of the game's own): the degrees eased in again on the game's own 50 (no drift); a second
   flight the same; a value of ours put back known as the game's own under it; nothing of ours: nothing written */
static void test_field_freecam(void) {
    const float zooms[3] = {rad(45), rad(30), rad(62)}; /* freecam's: in the ordinary band, a zoom, wider */
    for (int every = 0; every < 2; every++) {
        fake_host();
        FovView v = {0};
        game_writes(rad(50));
        for (int flight = 0; flight < 2; flight++) {
            for (int i = 0; i < 5; i++) {
                game_writes(every ? rad(50) : field());
                (void)update(&v, 10);
            }
            expect(shows(60) && bits(v.native) == bits(rad(50)), "the place's +10 on the game's 50, no drift");
            freecam_up = 1;
            game_writes(every ? rad(50) : field());
            expect(bits(update(&v, 10)) == bits(rad(50)) && v.wrote == 0 && v.w == 0, "freecam: the game's 50 back");
            int alone = 1;
            for (int i = 0; i < 9; i++) {
                game_writes(every ? rad(50) : zooms[i / 3]); /* once: freecam's last write is there */
                const float before = field();
                alone &= bits(update(&v, 10)) == bits(before);
                game_writes(zooms[i / 3]); /* freecam's hook, after this one */
            }
            expect(alone && v.wrote == 0 && bits(v.native) == bits(rad(50)), "its zoom alone, nothing learnt");
            freecam_up = 0;
            game_writes(rad(50)); /* its landing: the game's own put back */
            (void)update(&v, 10);
            expect(shows(50 + (10.0 / 3)) && bits(v.native) == bits(rad(50)), "landed: eased in again (a third)");
        }
    }
    fake_host();
    FovView kept_view = {0};
    game_writes(rad(50));
    for (int i = 0; i < 5; i++) {
        (void)update(&kept_view, 10);
    }
    const float ours = field();
    game_writes(rad(20)); /* another mod's zoom, then ours put back as freecam takes off */
    (void)update(&kept_view, 10);
    game_writes(ours);
    freecam_up = 1;
    expect(bits(update(&kept_view, 10)) == bits(rad(50)), "a value of ours put back: the game's 50 under it");
    fake_host();
    FovView none = {0};
    game_writes(rad(55));
    freecam_up = 1;
    expect(bits(update(&none, 0)) == bits(rad(55)) && none.wrote == 0, "nothing of ours: nothing written");
}

/* the camera hook with the game's chase and aiming cameras (behind Link, his chest at 0 1.3 0) */
static void camera_at(ZNContext *c, ZNVec3 eye, ZNVec3 at) {
    const double r[6] = {eye.z, eye.x, eye.y, at.x, at.y, at.z}; /* d0 eye z, d1 x, d2 y; d3..d5 the look-at point */
    for (int i = 0; i < 6; i++) {
        zn_set_q_d(c, i, r[i]);
    }
    game_kept.used_at = zn_now_ns() - ZN_MS(50); /* 20 Hz */
    camera(c);
}

static void chase(ZNContext *c, int n) {
    for (int i = 0; i < n; i++) {
        camera_at(c, zn_v3(0, 2.4, -5), zn_v3(0, 1.6, 0));
    }
}

/* Through the camera hook: the shoulder's +10 shown; ordinary bow aiming framed (follow_cam_bow off) holds the view as
   shown before it while the game zooms (its 30), then the place's again (no drift); the game's camera taking over
   (climbing, an event...): its own back exactly; back to the place: its saved degrees again; unloading waits for it */
static void test_camera_hook(void) {
    fake_host();
    panel[MODE_SHOULDER] = 10;
    game_kept.from = game_kept.to = preset(MODE_SHOULDER);
    game_kept.clear_out = game_kept.clear_side = 1;
    atomic_store(&cam_word, (uint64_t)(uintptr_t)cam_obj);
    game_cam = &cam_word;
    ZNContext c = {0};
    c.x[19] = (uint64_t)(uintptr_t)ctl;
    c.x[20] = (uint64_t)(uintptr_t)cam_obj;
    link_chest = zn_v3(0, 1.3, 0);
    game_writes(rad(50));
    chase(&c, 5);
    expect(shows(60), "the shoulder's +10 on the game's 50");
    atomic_store(&bow_want, 1);
    game_writes(rad(30));
    for (int i = 0; i < 6; i++) {
        camera_at(&c, zn_v3(0.4, 1.8, -4), zn_v3(0.4, 1.8, 20));
    }
    expect(shows(60) && game_kept.view.w == 0 && bow_ok, "aiming framed: the view before it held, ours eased out");
    atomic_store(&bow_want, 0);
    game_writes(rad(50));
    chase(&c, 8);
    expect(shows(60) && fov_w == 0 && bits(game_kept.view.native) == bits(rad(50)), "let go: the place's, no drift");
    expect(!at_stock(zn_now_ns()), "unloading waits while ours is there");
    game_kept.from = game_kept.to = STOCK; /* the game's camera (eased there) */
    chase(&c, 1);
    expect(bits(field()) == bits(rad(50)) && game_kept.view.wrote == 0, "the game's camera: its own, exactly");
    expect(at_stock(zn_now_ns()), "then it may unload");
    chase(&c, 3);
    expect(bits(field()) == bits(rad(50)), "nothing written while it is the game's");
    game_kept.from = game_kept.to = preset(MODE_SHOULDER);
    chase(&c, 5);
    expect(shows(60), "back: the shoulder's saved +10 again");
    bow_w = fov_w = bow_dist = 0;
    bow_fov = 0;
    bow_ok = 0;
    game_cam = NULL;
}

/* the game's controller and camera in the hook, the shoulder place, the game's own 50 (written by it) */
static void hook_at_shoulder(ZNContext *c) {
    fake_host();
    game_kept.from = game_kept.to = preset(MODE_SHOULDER);
    game_kept.clear_out = game_kept.clear_side = 1;
    atomic_store(&cam_word, (uint64_t)(uintptr_t)cam_obj);
    game_cam = &cam_word;
    c->x[19] = (uint64_t)(uintptr_t)ctl;
    c->x[20] = (uint64_t)(uintptr_t)cam_obj;
    link_chest = zn_v3(0, 1.3, 0);
    game_writes(rad(50));
}

/* 8 camera updates aiming (or chasing), the game writing its own (deg) every frame or once first (every 0): 1 when the
   field held the view before aiming (aiming: once the bow's 3 updates have eased it in) or the game's own 50 bit for
   bit (letting go), with nothing of ours */
static int bow_updates(ZNContext *c, int aiming, double deg, int every) {
    int good = 1;
    for (int i = 0; i < 8; i++) {
        if (every || i == 0) {
            game_writes(rad(deg));
        }
        if (aiming) {
            camera_at(c, zn_v3(0.4, 1.8, -4), zn_v3(0.4, 1.8, 20));
        } else {
            chase(c, 1);
        }
        const int shown = aiming ? i < 3 || shows(50) : bits(field()) == bits(rad(50)); /* the bow's ease: 3 updates */
        good &= shown && game_kept.view.wrote == 0;
    }
    return good;
}

/* No degrees anywhere (the defaults): bow aiming framed and let go, the game writing its own every frame or only as it
   changes: the field exactly as the bow alone leaves it (the view before aiming held, the game's own 50 after, bit for
   bit), never the aiming 30 put back from the bow's 50 taken for ours (the game's own, bit for bit); nothing of ours */
static void test_camera_hook_bow_own(void) {
    const char *let_go[2] = {
        "let go (written once): the game's own 50 exactly, not its aiming 30",
        "let go (written every frame): the game's own 50 exactly",
    };
    for (int every = 0; every < 2; every++) {
        ZNContext c = {0};
        hook_at_shoulder(&c);
        chase(&c, 5);
        atomic_store(&bow_want, 1);
        expect(bow_updates(&c, 1, 30, every) && bow_ok, "aiming framed: the view before it held, nothing of ours");
        atomic_store(&bow_want, 0);
        expect(bow_updates(&c, 0, 50, every) && fov_w == 0, let_go[every]);
        bow_w = fov_w = bow_dist = 0;
        bow_fov = 0;
        bow_ok = 0;
        game_cam = NULL;
    }
}

/* Through the camera hook, the shoulder's +10, bow aiming framed (its hold of the view before aiming on top): freecam
   wanted, the field is the game's own aiming 30 exactly (neither the bow's hold nor the place's 60) with the eye still
   framed (freecam starts where the view was); the bow's ease out after it leaves freecam's zoom alone; landed, the
   place's +10 on the game's 50 again */
static void test_camera_hook_freecam(void) {
    ZNContext c = {0};
    hook_at_shoulder(&c);
    panel[MODE_SHOULDER] = 10;
    game_kept.from = game_kept.to = preset(MODE_SHOULDER);
    chase(&c, 5);
    atomic_store(&bow_want, 1);
    game_writes(rad(30));
    for (int i = 0; i < 6; i++) {
        camera_at(&c, zn_v3(0.4, 1.8, -4), zn_v3(0.4, 1.8, 20));
    }
    expect(shows(60) && bow_ok, "aiming framed with the shoulder's +10: the view before it held");
    freecam_up = 1;
    camera_at(&c, zn_v3(0.4, 1.8, -4), zn_v3(0.4, 1.8, 20));
    expect(bits(field()) == bits(rad(30)) && game_kept.view.wrote == 0, "freecam wanted: the game's own 30, exactly");
    expect(zn_q_d(&c, 0) > -4 + 0.1, "the eye still framed: freecam starts from the view as it was");
    atomic_store(&bow_want, 0);
    int alone = 1;
    for (int i = 0; i < 6; i++) {
        game_writes(rad(40)); /* freecam's zoom */
        chase(&c, 1);
        alone &= bits(field()) == bits(rad(40));
    }
    expect(alone && fov_w == 0, "the bow eased out under freecam's zoom, never written over");
    freecam_up = 0;
    game_writes(rad(50)); /* its landing: the game's own put back */
    chase(&c, 8);
    expect(shows(60) && bits(game_kept.view.native) == bits(rad(50)), "landed: the shoulder's +10 again");
    bow_w = fov_w = bow_dist = 0;
    bow_fov = 0;
    bow_ok = 0;
    game_cam = NULL;
}

/* the part names no game node (no query: the field of view is the controller's field, as freecam writes it) */
static void test_no_query(void) {
    char path[512];
    char text[32768];
    (void)snprintf(
        path,
        sizeof path,
        "%.*s../mods/follow_cam_fov.h",
        (int)(strrchr(__FILE__, '/') + 1 - __FILE__),
        __FILE__
    );
    FILE *f = fopen(path, "r");
    const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) {
        (void)fclose(f);
    }
    text[n] = 0;
    expect(n > 1000, "follow_cam_fov.h read");
    const char *words[5] = {"Query", "Execute", "OneShot", "nodes->", "GetCameraParam"};
    for (int i = 0; i < 5; i++) {
        expect(strstr(text, words[i]) == NULL, "no game node, no camera query");
    }
}

int main(void) {
    test_values();
    test_stick_axes();
    test_pad_steps();
    test_pad_none();
    test_first_hold();
    test_field_none();
    test_field_once();
    test_field_every();
    test_field_zoom();
    test_field_put_back();
    test_field_freecam();
    test_camera_hook();
    test_camera_hook_bow_own();
    test_camera_hook_freecam();
    test_no_query();
    (void)printf("%s\n", failures ? "failed" : "all passed");
    return failures != 0;
}
