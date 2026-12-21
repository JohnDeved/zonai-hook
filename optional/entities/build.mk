# The optional entity binding (entity.list, actor.spawn_track): its library and its fixture test. The ordinary build
# (make all, the install) does not contain it. Build from the repository root into a separate output directory:
#   make -f Makefile -f optional/entities/build.mk OUT=build/entities entities-test entities-binding
ENTITIES_SAN := -fsanitize=address,undefined -fno-sanitize-recover=all

.PHONY: entities-binding
entities-binding: $(OUT)/mods/sdk.dylib
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"entity_source"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/entity_source.dylib optional/entities/entity_source.c $(LIB) -o $(OUT)/mods/entity_source.dylib
	codesign -s - -f $(OUT)/mods/entity_source.dylib

.PHONY: entities-test
entities-test:
	@mkdir -p $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(ENTITIES_SAN) optional/entities/entity_source_test.c src/sdk/entities.c -o $(OUT)/tests/entity_source_test
	$(OUT)/tests/entity_source_test
	xcrun clang $(CFLAGS) -g -fsanitize=thread optional/entities/entity_source_test.c src/sdk/entities.c -o $(OUT)/tests/entity_source_tsan
	$(OUT)/tests/entity_source_tsan
