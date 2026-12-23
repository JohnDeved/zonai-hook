/* The scripts' files: found, compiled (TypeScript, modules: typescript.m), evaluated each in its context,
   watched (a change installs the library again), and the library's registration. */

#include "scripts/scripts_int.h"

/* ---- the scripts' files ---- */
static NSString *folder_path(void) {
    char dir[1200];
    zn_host->data_path("scripts", dir, sizeof dir);
    return @(dir).stringByStandardizingPath;
}

/* a script or module: .js or .ts, not a declaration file (game.d.ts) */
static BOOL is_code(NSString *file) {
    return ([file hasSuffix:@".js"] || [file hasSuffix:@".ts"]) && ![file hasSuffix:@".d.ts"];
}

NSString *scripts_relative(NSString *url) {
    NSString *path = [url hasPrefix:@"file://"] ? [NSURL URLWithString:url].path.stringByStandardizingPath : url;
    NSString *root = [folder_path() stringByAppendingString:@"/"];
    return [path hasPrefix:root] ? [path substringFromIndex:root.length] : nil;
}

static NSString *read_text(NSString *path) {
    NSString *code = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    return code ? code : @"";
}

/* the scripts' and their modules' names and times as one text (a change: install again) */
static void scripts_signature(char *out, size_t n) {
    out[0] = 0;
    NSString *folder = folder_path();
    NSMutableArray<NSString *> *files = [NSMutableArray array];
    for (NSString *file in [NSFileManager.defaultManager enumeratorAtPath:folder]) {
        if (is_code(file)) {
            [files addObject:file];
        }
    }
    for (NSString *file in [files sortedArrayUsingSelector:@selector(compare:)]) {
        struct stat st;
        NSString *path = [folder stringByAppendingPathComponent:file];
        if (stat(path.fileSystemRepresentation, &st) == 0) {
            const size_t at = strlen(out);
            snprintf(out + at, n - at, "%s:%ld:%lld;", file.UTF8String, (long)st.st_mtime, (long long)st.st_size);
        }
    }
}

static int ready_said; /* "ready" given, at the first frame after the install */

static void frame(void) {
    scripts_game_thread();
    scripts_errors_again(); /* the install's errors, once it is in */
    if (!ready_said && scripts_live()) {
        ready_said = 1;
        started_stop_all();           /* the last generation's nodes: they end with its scripts */
        call_handlers(@"ready", @[]); /* the SDK's natives answer from here */
    }
    switches_frame();
    timers_frame();
    call_handlers(@"frame", @[]);
    static int was_live = 1;
    const int live = scripts_live();
    if (live != was_live) {
        was_live = live;
        scripts_run(
            ^{
                marks_live(live);
            },
            0
        );
    }
    if (++frame_count % WATCH_FRAMES || asked_again) {
        return;
    }
    char now[SIGNATURE];
    scripts_signature(now, sizeof now);
    if (strcmp(now, signature) != 0) {
        asked_again = 1;
        ZN_LOG("changed, installed again");
        zn_host->post("again scripts");
    }
}

/* ---- modules: import from a relative path inside the scripts' folder (lib/ holds the ones no script runs) ---- */
/* the module spec names from the folder dir: ./ or ../, with or without .ts / .js, or a folder's index */
static NSString *module_path(NSString *dir, NSString *spec) {
    if (![spec hasPrefix:@"./"] && ![spec hasPrefix:@"../"]) {
        return nil;
    }
    NSString *root = [folder_path() stringByAppendingString:@"/"];
    NSString *base = [dir stringByAppendingPathComponent:spec].stringByStandardizingPath;
    for (NSString *ext in @[ @"", @".ts", @".js", @"/index.ts", @"/index.js" ]) {
        NSString *path = [base stringByAppendingString:ext];
        BOOL folder = NO;
        if ([path hasPrefix:root] && is_code(path.lastPathComponent) &&
            [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&folder] && !folder) {
            return path;
        }
    }
    return nil;
}

static JSValue *require_in(JSContext *cx, NSString *dir);

/* a module's exports: evaluated once per script (a cycle sees the exports made so far) */
static JSValue *load_module(JSContext *cx, NSString *path) {
    JSValue *module = cx[@"__modules"][path];
    if (module.isObject) {
        return module[@"exports"];
    }
    NSString *why = nil;
    NSString *js = scripts_compile(read_text(path), scripts_relative(path), &why);
    if (!js) {
        return fail(cx, why);
    }
    module = [JSValue valueWithNewObjectInContext:cx];
    module[@"exports"] = [JSValue valueWithNewObjectInContext:cx];
    cx[@"__modules"][path] = module;
    /* on the module's first line, so every line stays its own */
    NSString *wrapped = [NSString stringWithFormat:@"(function (exports, require, module) {%@\n})", js];
    JSValue *fn = [cx evaluateScript:wrapped withSourceURL:[NSURL fileURLWithPath:path]];
    [fn callWithArguments:@[ module[@"exports"], require_in(cx, path.stringByDeletingLastPathComponent), module ]];
    return module[@"exports"];
}

static JSValue *require_in(JSContext *cx, NSString *dir) {
    return [JSValue
        valueWithObject:^JSValue *(NSString *spec) {
            JSContext *c = [JSContext currentContext];
            NSString *path = module_path(dir, spec);
            if (!path) {
                return fail(
                    c,
                    [NSString stringWithFormat:@"import %@: no such file (./ or ../ in the scripts' folder)", spec]
                );
            }
            return load_module(c, path);
        }
              inContext:cx];
}

/* ---- loading ---- */
/* a script evaluated in a context of its own, compiled first when it is TypeScript or a module: 0 when it does not
   compile */
static int run_script(NSString *folder, NSString *file) {
    NSString *path = [folder stringByAppendingPathComponent:file];
    NSString *code = read_text(path);
    NSString *why = nil;
    NSString *js = scripts_compile(code, file, &why);
    if (!js) {
        scripts_error(why.UTF8String);
        return 0;
    }
    JSContext *cx = new_context(file);
    [contexts addObject:cx];
    if (js != code) { /* require, exports and module for what import and export became */
        cx[@"__modules"] = [JSValue valueWithNewObjectInContext:cx];
        JSValue *module = [JSValue valueWithNewObjectInContext:cx];
        module[@"exports"] = [JSValue valueWithNewObjectInContext:cx];
        cx[@"module"] = module;
        cx[@"exports"] = module[@"exports"];
        cx[@"require"] = require_in(cx, folder);
    }
    [cx evaluateScript:js withSourceURL:[NSURL fileURLWithPath:path]];
    return 1;
}

/* every script evaluated (their top levels stage what they register): how many ran; of two with one name (a.js,
   a.ts) the first only, since their values would be one */
static int load_scripts(void) {
    NSString *folder = folder_path();
    NSArray *files = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:folder error:nil]
        sortedArrayUsingSelector:@selector(compare:)];
    NSMutableSet<NSString *> *names = [NSMutableSet set];
    int n = 0;
    installing_scripts = 1;
    for (NSString *file in files) {
        if (!is_code(file)) {
            continue;
        }
        NSString *name = file.stringByDeletingPathExtension;
        if ([names containsObject:name]) {
            NSString *why = [NSString stringWithFormat:@"%@: left out, another script is named %@ too", file, name];
            scripts_error(why.UTF8String);
            continue;
        }
        [names addObject:name];
        n += run_script(folder, file);
    }
    installing_scripts = 0;
    scripts_signature(signature, sizeof signature);
    return n;
}

/* the "stop" handlers (unloading: an unload's, else an install's), and game.keep's objects into kept memory: 1 when
   none answered false */
static int stopping(BOOL unloading) {
    __block int done = 1;
    scripts_run(
        ^{
            for (JSValue *fn in [handlers[@"stop"] copy]) {
                JSValue *answer = [fn callWithArguments:@[ @(unloading) ]];
                done &= !(answer.isBoolean && !answer.toBool);
            }
            keep_save();
        },
        0
    );
    return done;
}

/* before the scripts are installed again (a change in their folder, a reload): "stop" once, game.keep's objects kept,
   the controller given back */
ZN_SAVE {
    switches_stop(0);
    (void)stopping(NO);
    scripts_hud_clear();
    scripts_marks_clear();
    (void)zn_host->take_pad("scripts", 0);
}

/* before an unload: "stop" (asked again, up to a second, while one answers false), the controller given back */
ZN_STOP {
    switches_stop(1);
    const int done = stopping(YES) && started_stopped();
    if (done) {
        scripts_hud_clear();
        scripts_marks_clear();
        (void)zn_host->take_pad("scripts", 0);
    }
    return done;
}

ZN_MOD(scripts, 2, "scripts", "JavaScript and TypeScript mods (<data>/zonai/scripts)", "Scripts", NULL) {
    sdk = sdk_use(h);
    nodes_api = sdk_nodes(h);
    started_install();
    contexts = [NSMutableArray array];
    handlers = [NSMutableDictionary dictionary];
    patches_install();
    reach_install();
    switches_install();
    timers_install();
    marks_install();
    asked_again = 0;
    if (!sdk) {
        return 0;
    }
    scripts_on = h->sw("scripts");
    sdk_on = h->sw("sdk");
    h->on_frame(frame);
    input_install(h);
    h->on_slope(scripts_slope);
    h->on_trigger_off(scripts_off);
    h->on_prompt(scripts_prompt);
#define EVENT(name, c_data, ts_handler, thread, what) h->on_event(#name, event_in);
#include <zonai/events.def>
#undef EVENT
    __block int n = 0;
    scripts_run(
        ^{
            vm = [[JSVirtualMachine alloc] init];
            n = vm ? load_scripts() : 0;
        },
        0
    );
    ZN_LOG("%d script%s, %d patch%s", n, n == 1 ? "" : "s", (int)patch_fns.count, patch_fns.count == 1 ? "" : "es");
    return 1;
}
