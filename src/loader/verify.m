/* Verifying a replaceable image before the loader loads it (the map renderer, the marks' runtime): its copy's code
   signature valid in full (every architecture, strict) and satisfying <data>/zonai/runtime-allow.txt, a requirement a
   line ("cdhash H\"...\"", "anchor apple generic and certificate leaf[subject.OU] = \"TEAM\"", ...; a bare 40 or 64
   digit hex is a cdhash), any one of them. The file must be a regular file of this user's that nobody else can write;
   without it nothing is loaded (the built-in renderer and runtime stay). With ad hoc signatures a cdhash proves which
   bytes, not who made them: whoever can write the list can approve an image. */
#include "loader/internal.h"
#include "loader/ui/marks_rt.h"

#include <Security/Security.h>
#include <sys/stat.h>

enum { ALLOW_BYTES_MOST = 16384 };

static int hex_only(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F'))) {
            return 0;
        }
    }
    return 1;
}

/* the allow list as one requirement ("a or b or ..."), or NULL and why */
static NSString *allowed(char *why, size_t n) {
    char path[1300];
    snprintf(path, sizeof path, "%s/runtime-allow.txt", dir);
    struct stat st;
    if (lstat(path, &st) != 0) {
        snprintf(why, n, "no %s: nothing replaceable is loaded", path);
        return nil;
    }
    if (!S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & (S_IWGRP | S_IWOTH))
        || st.st_size > ALLOW_BYTES_MOST) {
        snprintf(why, n, "%s: not a regular file of this user's, or writable by others", path);
        return nil;
    }
    NSString *text = [NSString stringWithContentsOfFile:zn_string(path) encoding:NSUTF8StringEncoding error:nil];
    NSMutableArray<NSString *> *reqs = [NSMutableArray array];
    for (NSString *raw in [text componentsSeparatedByString:@"\n"]) {
        NSString *line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (!line.length || [line hasPrefix:@"#"]) {
            continue;
        }
        const char *c = line.UTF8String;
        const size_t len = strlen(c);
        if ((len == 40 || len == 64) && hex_only(c, len)) {
            [reqs addObject:[NSString stringWithFormat:@"cdhash H\"%@\"", line]];
        } else {
            [reqs addObject:[NSString stringWithFormat:@"(%@)", line]];
        }
    }
    if (!reqs.count) {
        snprintf(why, n, "%s lists nothing", path);
        return nil;
    }
    return [reqs componentsJoinedByString:@" or "];
}

int image_verify(const char *path, char cdhash[41], char *why, size_t n) {
    snprintf(why, n, "ok");
    NSString *req_text = allowed(why, n);
    if (!req_text) {
        return 0;
    }
    SecStaticCodeRef code = NULL;
    SecRequirementRef req = NULL;
    CFErrorRef err = NULL;
    CFDictionaryRef info = NULL;
    NSURL *url = [NSURL fileURLWithPath:zn_string(path)];
    OSStatus st = SecStaticCodeCreateWithPath((__bridge CFURLRef)url, kSecCSDefaultFlags, &code);
    if (st == errSecSuccess) {
        st = SecRequirementCreateWithString((__bridge CFStringRef)req_text, kSecCSDefaultFlags, &req);
        if (st != errSecSuccess) {
            snprintf(why, n, "runtime-allow.txt: not a code requirement (%d)", (int)st);
        }
    }
    if (st == errSecSuccess) {
        st = SecStaticCodeCheckValidityWithErrors(code, kSecCSCheckAllArchitectures | kSecCSStrictValidate, req,
                                                  &err);
        if (st != errSecSuccess) {
            snprintf(why, n, "%s: signature refused (%d: %s)", path, (int)st,
                     st == errSecCSReqFailed ? "not in runtime-allow.txt" : "invalid or changed");
        }
    }
    if (st == errSecSuccess && cdhash) {
        cdhash[0] = 0;
        if (SecCodeCopySigningInformation(code, kSecCSDefaultFlags, &info) == errSecSuccess && info) {
            NSData *unique = ((__bridge NSDictionary *)info)[(__bridge NSString *)kSecCodeInfoUnique];
            const uint8_t *b = unique.bytes;
            for (NSUInteger i = 0; b && i < unique.length && i < 20; i++) {
                snprintf(cdhash + (2 * i), 3, "%02x", b[i]);
            }
        }
    }
    if (info) {
        CFRelease(info);
    }
    if (err) {
        CFRelease(err);
    }
    if (req) {
        CFRelease(req);
    }
    if (code) {
        CFRelease(code);
    }
    return st == errSecSuccess;
}

/* a verified copy loaded: source copied to gen/<stem>-<uuid>.dylib (read only), the copy verified, loaded, and the
   file dyld mapped the one verified (same inode, size and time, verifying again). The handle, or NULL and why (a copy
   loaded but changed is left loaded and never used: its initialisers may have run) */
void *image_load_verified(const char *source, const char *stem, char cdhash[41], char *why, size_t n) {
    NSString *src = zn_string(source);
    NSString *copy = [zn_string(dir) stringByAppendingFormat:@"/gen/%@-%@.dylib", zn_string(stem),
                                                              NSUUID.UUID.UUIDString];
    NSError *error = nil;
    if (!src || ![NSFileManager.defaultManager copyItemAtPath:src toPath:copy error:&error]) {
        snprintf(why, n, "copy failed: %s", error ? error.localizedDescription.UTF8String : "no source");
        return NULL;
    }
    const char *path = copy.fileSystemRepresentation;
    chmod(path, 0500);
    struct stat before;
    struct stat after;
    if (stat(path, &before) != 0 || !image_verify(path, cdhash, why, n)) {
        unlink(path);
        return NULL;
    }
    void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_FIRST);
    if (!handle) {
        snprintf(why, n, "load failed: %s", dlerror());
        unlink(path);
        return NULL;
    }
    if (stat(path, &after) != 0 || before.st_ino != after.st_ino || before.st_dev != after.st_dev
        || before.st_size != after.st_size || before.st_mtimespec.tv_sec != after.st_mtimespec.tv_sec
        || before.st_mtimespec.tv_nsec != after.st_mtimespec.tv_nsec || !image_verify(path, NULL, why, n)) {
        snprintf(why, n, "%s changed between its check and its load: left loaded, never used", path);
        return NULL;
    }
    return handle;
}
