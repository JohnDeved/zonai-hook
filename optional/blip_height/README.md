# The map icons' height chevron beside a running SDK

`blip_height.dylib` runs `src/sdk/shapes.c` as a library of its own, with four test icons around the player, so the
chevrons can be looked at without another `sdk.dylib`. For one session: `tools/zn load <path>`, `tools/zn unload
blip_height`. Never `keep` it.

    make -f optional/blip_height/build.mk blip-height
    make -f optional/blip_height/build.mk LIVE_MAP=<copy of map.dylib> LIVE_SDK=<copy of sdk.dylib> blip-height-test
