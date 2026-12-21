#pragma once
#include <zonai/zonai.h>
#import <QuartzCore/QuartzCore.h>

// ABI 1, macOS arm64 ARC. Borrow the set only for this synchronous main-queue
// call. Return a standard autoreleased layer tree. No hooks or queued work.
enum { ZN_MAP_ABI = 1 };
typedef struct {
    uint32_t abi, bytes, set_bytes, mark_bytes, revision;
    CALayer *(*draw)(const ZNMarkSet *, CGSize);
} ZNMapRenderer;

extern const ZNMapRenderer zn_map_builtin;
extern const ZNMapRenderer zn_map_renderer;
