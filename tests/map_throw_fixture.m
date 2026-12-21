// A map renderer whose draw throws (marks_runtime_test): the shell must fall back to its built-in renderer.
#include "renderer/map.h"
#import <Foundation/Foundation.h>

static CALayer *draw(const ZNMarkSet *set, CGSize size) {
    (void)set;
    (void)size;
    @throw [NSException exceptionWithName:@"ZNFixtureThrow" reason:@"a renderer that fails" userInfo:nil];
}

__attribute__((visibility("default"))) const ZNMapRenderer zn_map_renderer = {
    ZN_MAP_ABI, sizeof(ZNMapRenderer), sizeof(ZNMarkSet), sizeof(ZNShapeMark), 9, draw};
