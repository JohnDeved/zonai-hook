/* The start: the paths, the switches and values read, main found, the libraries loaded, the threads; the loader's
   globals (its folder, the lock, main's addresses, the staging generation). */

#include "loader/internal.h"

char dir[1100], logpath[1200], mods_dir[1200];

static char marker[1200]; /* the crash guard's (start) */

FILE *logfile;

pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* the libraries, the table, the switches, the values, the events */

uint8_t *main_base;

mach_vm_address_t view, arena, arena_view;

size_t room, vroom, perm_lo;

Gen *staging;

int staging_mod, staging_k, conflict, no_reuse;

char staging_line[160];

/* ---- the start ---- */

/* The crash guard's marker: made before the start versions load, gone 20 s later or at a normal end. Upstream ends the
   process with _exit (0 on a close, 128 + the signal after a crash report), so _exit is interposed: 0 takes the marker
   away, a crash leaves it, and the next start runs without the mods once. */
static void unmark(void) {
    unlink(marker);
}

__attribute__((noreturn)) static void zn_exit(int code) {
    if (code == 0 && *marker) {
        unlink(marker);
    }
    _exit(code);
}

__attribute__((used, section("__DATA,__interpose"))) static const struct {
    const void *with, *instead_of;
} INTERPOSE_EXIT = {(const void *)zn_exit, (const void *)_exit};

static void path_or_env(char *out, size_t n, const char *env, const char *home, const char *file) {
    const char *e = zn_env(env);
    if (e && *e) {
        snprintf(out, n, "%s", e);
    } else {
        snprintf(out, n, "%s/%s", home, file);
    }
}

/* The data folder (beside controls.txt), <data>/zonai and the files in it; the generations' copies cleared. */

/* <data>: controls.txt's folder (the user's data folder without one) */
static void data_folder(char *out, size_t n) {
    const char *c = zn_env("TOTK_CONTROLS");
    const char *home = zn_env("HOME");
    if (c && *c) {
        snprintf(out, n, "%s", c);
    } else {
        snprintf(out, n, "%s/Library/Application Support/MacNativeGames/TOTK/x", home ? home : "");
    }
    char *slash = strrchr(out, '/');
    if (slash) {
        *slash = 0;
    }
}

static void set_paths(char home[1200]) {
    data_folder(dir, sizeof dir);
    snprintf(settings, sizeof settings, "%s/zonai-mods.txt", dir);
    snprintf(home, 1200, "%s/zonai", dir);
    char gen[1300];
    snprintf(gen, sizeof gen, "%s/gen", home);
    mkdir(home, 0755);
    [NSFileManager.defaultManager removeItemAtPath:zn_string(gen) error:nil];
    mkdir(gen, 0755);
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    snprintf(dir, sizeof dir, "%s", home); /* from here: <data>/zonai */
    path_or_env(logpath, sizeof logpath, "ZONAI_LOG", home, "zonai.log");
    path_or_env(mods_dir, sizeof mods_dir, "ZONAI_MODS", home, "mods");
    snprintf(marker, sizeof marker, "%s/starting", home);
}

/* zonai-mods.txt: the mods switched off, joined by "+", or "none" */
static void read_switches(void) {
    FILE *f = fopen(settings, "r");
    char line[1024] = "";
    char *save = NULL;
    if (f) {
        if (fgets(line, sizeof line, f)) {
            chomp(line);
        }
        (void)fclose(f); /* read only: nothing to lose */
    }
    for (char *w = strtok_r(line, "+ ", &save); w; w = strtok_r(NULL, "+ ", &save)) {
        const int i = strcmp(w, "none") != 0 ? sw_index(w) : -1;
        if (i >= 0) {
            switches[i].want = 0;
        }
    }
}

/* under the crash guard */
static void start_versions(void) {
    struct stat st;
    /* the last start ended before its mods settled: this one without them, once */
    if (stat(marker, &st) == 0) {
        unlink(marker);
        say("the last start ended within 20 s of loading its mods: this start runs without them");
        ui_note(
            @"Zonai: the last start ended right after loading the mods, so this one runs without them (Zonai Hook "
            @"› Back to start versions loads them)",
            YES,
            60
        );
        pthread_mutex_lock(&lock);
        event(1, "started without mods (the last start ended within 20 s)");
        pthread_mutex_unlock(&lock);
        return;
    }
    save_file(marker, "loading\n");
    (void)atexit(unmark); /* a normal end within the 20 s is no reason (without it: the interposed _exit) */
    renderer_command("startup");
    runtime_command("startup");
    load_start(0, NULL);
    dispatch_after(
        dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC),
        dispatch_get_global_queue(QOS_CLASS_UTILITY, 0),
        ^{
            unlink(marker);
        }
    );
}

/* the table every library gets: only ever appended to (zonai.h) */
static ZNHost host_table(void) {
    return (ZNHost){
        sizeof(ZNHost),
        ZN_ABI,
        main_base,
        h_word,
        h_expect,
        h_space,
        h_put,
        h_patch,
        h_jump,
        h_hook,
        h_replace,
        h_keep,
        h_sw,
        h_value,
        h_read,
        h_upstream,
        zn_say,
        zn_game_input,
        h_on_pad,
        h_on_key,
        h_on_tick,
        h_on_prompt,
        h_on_slope,
        h_on_off,
        h_on_cmd,
        h_note,
        h_prefix,
        h_postfix,
        h_after,
        h_on_game_thread,
        h_on_frame,
        h_provide,
        h_use,
        h_on_event,
        h_emit,
        h_on_request,
        h_sym,
        h_find,
        h_data_path,
        zn_post,
        h_take_pad,
        h_pad_read,
        h_hold_back,
        h_input_free,
        h_path,
        h_keep_fresh,
        h_add_switch,
        h_write,
        layout_glyph_default,
        h_pad_now,
        h_on_toggle,
        h_delay,
        h_cancel_delay,
        h_hud,
        h_blips,
        h_marks,
    };
}

static void *start_thread(void *arg) {
    (void)arg;
    /* the loader makes main executable within seconds */
    for (int i = 0; i < 6000; i++) {
        main_base = find_main();
        if (main_base) {
            break;
        }
        usleep(20000);
    }
    char home[1200];
    char cmds[1300];
    char sock[1300];
    set_paths(home);
    logfile = fopen(logpath, "a");
    read_switches();
    values_read();
    if (!main_base || !make_space()) {
        say("no 1.4.3 main, or no room near it: no mods");
        return NULL;
    }
    host = host_table();
    range_free(0, vroom);
    say("loader: main at %p, veneer space at %#llx (%zu bytes)", (void *)main_base, (unsigned long long)arena, room);
    install_dispatchers();
    install_core();
    start_versions();
    starting = 0;
    dispatch_async(dispatch_get_main_queue(), ^{
        ui_start();
    });
    path_or_env(cmds, sizeof cmds, "ZONAI_INPUT", home, "commands.txt");
    pthread_t t = NULL;
    pthread_create(&t, NULL, commands, strdup(cmds));
    pthread_detach(t);
    path_or_env(sock, sizeof sock, "ZONAI_SOCK", home, "dev.sock");
    dev_start(sock);
    return NULL;
}

__attribute__((constructor)) static void start(void) {
    const char *offenv = zn_env("ZONAI");
    /* not the game, or left out */
    if (!dlsym(RTLD_DEFAULT, "runtime_prompt_draw") || (offenv && strcmp(offenv, "0") == 0)) {
        return;
    }
    Class tc = NSClassFromString(@"GCDualSenseAdaptiveTrigger"); /* before upstream attaches a DualSense */
    Method sm = class_getInstanceMethod(
        tc,
        @selector(setModeSlopeFeedbackWithStartPosition:endPosition:startStrength:endStrength:)
    );
    Method om = class_getInstanceMethod(tc, @selector(setModeOff));
    if (sm && om) {
        slope_imp = (void *)method_setImplementation(sm, (IMP)slope);
        off_imp = (void *)method_setImplementation(om, (IMP)off);
    }
    pthread_t t = NULL;
    pthread_create(&t, NULL, start_thread, NULL);
    pthread_detach(t);
}
