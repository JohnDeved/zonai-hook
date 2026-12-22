# Bulk map markers (1.4.3)

`bulk_markers.dylib` puts the places of one search on the game's maps: up to 2048 dots of their own at once on the full
map, 32 marks on the minimap. Where a view holds more, the fullest spots become a group with its count; every place is
always either a dot or in exactly one count. A marker may have a label: on the full map one tooltip says the label of the
mark the map's cursor is on. No marker in the world. Not in `make all`: a candidate.
Drawn into the game's own picture ([below](#in-step-with-the-map)) it was in a game on 2026-12-22: no trailing against 103
of the game's own icons, panned and zoomed, and the 6671 ores with their groups. The heights, the routes and the armor
markers were seen there the same day, and in a disposable copy of the game a chest opened (its marker gone 0.2 s after the
piece was in the inventory) and several owners' overlays put in and taken out.

A library of its own beside the loader and the SDK that are in: no code patched, nothing written in the game, no hook
space used, the loader's marks and the SDK's icons (`map.icon_add`: 64 for all mods) neither used nor changed. While a
batch is in, two entries of the port's NVN table and one Metal method lead through it.

```sh
make -f optional/bulk_markers/build.mk bulk-markers           # build/optional/bulk_markers.dylib
make -f optional/bulk_markers/build.mk bulk-markers-test      # BATCHES="/whole/path.tsv ...": real batches too
make -f optional/bulk_markers/build.mk bulk-picture-test      # in step with the map: a stand-in game and port, measured
make -f optional/bulk_markers/build.mk bulk-picture-checked   # that under the thread sanitizer and Metal's checks too
make -f optional/bulk_markers/build.mk bulk-render-test       # reads the drawing back, pictures in PICTURES
make -f optional/bulk_markers/build.mk bulk-markers-bench     # BENCH_SECONDS, BENCH_HIGH, BATCHES
```

## Whose markers

The batch below is the search's. Beside it any library or script has markers and routes of its own: `map.overlay_set
<owner> <text>` takes the text of a form 2 file, `overlay_clear` takes them out, `overlay_state` says how many there are and
why the last text was refused. Scripts have it as `game.map.overlay()`. 16 owners at most. All are drawn as one, so they
share the budgets, the groups and the one label, but nobody's leave with another's: a new batch, `load` and `clear` touch
only the search's, an owner's only its own, and what stays is in every picture meanwhile. A reload of the library starts
with none; it then says so (the event `map_overlays`) and the owners give theirs again.

## Use

One request a batch, however many places, the batch in a file:

```sh
tools/zn placements find Erz --json --limit 1000000 \
  | python3 -I optional/bulk_markers/placements_batch.py /whole/path/erz.tsv   # (placements: its own branch)
tools/zn bulk_markers load /whole/path/erz.tsv      # in place of the batch before, all or nothing
tools/zn bulk_markers status                        # how many on each layer, what is drawn now
tools/zn bulk_markers clear
tools/zn bulk_markers pins                          # a ring round each of the game's own icons, instead of a batch
tools/zn bulk_markers path overlay                  # the way before, to compare; path picture: in the game's picture
tools/zn bulk_markers trace /whole/path.tsv         # the last 4000 pictures, a line each
tools/zn bulk_markers shots 60 /whole/folder        # the next 60 pictures of a moving map, without the marks and with
build/bulk/check_shots /whole/folder                # whether the map in them moved as the marks did
```

There is one batch, the search's: `load` replaces it whole, `clear` takes it out, both leave every other pin, stamp and
icon alone. It is temporary: never saved, gone when the library is unloaded, loaded again or switched off for good.
Another library uses the surface in `include/zonai/bulk_markers.h` (`replace`, `clear`, `count`).

The file, tab-separated; a line that is not as it should be refuses the whole file with its number, and the batch before
stays:

```text
zonai-markers	1
category	ffd23cff	Erzbrocken
category	4fc3ffff	Leuchtsteinbrocken
1600	-2400	1	0	Erzbrocken
-4800	3900	2	1
end	2
```

A category is a colour (rrggbbaa) and a name, 32 at most. A marker is world x, z, the layer (0 sky, 1 surface, 2 depths)
and its category's number, and a label or none (UTF-8, 255 bytes, no control characters). `end` counts the markers, so a file cut short is never taken. At most 1,048,576 markers: more
is refused, not cut.

Form 2 has heights and routes; form 1 stays as it is:

```text
zonai-markers	2
category	ffd23cff	Schatztruhe
category	4fc3ffff	Weg
-4500	600.5	1000	1	0	Schatztruhe
120	-	340	1	0
route	1	1	4	dashed	-4500	1000	-4400	900	-4100	1020
end	2	1
```

A marker is x, y, z, layer, category and a label or none, y its height in the world or `-` where it is not known. A route
is its layer, category, width (1 to 24 pixels of a 1080p picture), `solid` or `dashed`, then x and z of each of its places.
`end` counts the markers, then the routes (which may be left out when there are none). `placements_batch.py` writes form 2 (`--flat`: form 1).

### Heights

A marker with a height has a chevron inside its dot while it is above or below the player: by its height less the player's,
never by its height in the world alone. Up from 4 metres above, down from 4 metres below; it goes again under 2.5, so it
does not flicker about a storey. About level, a height not known, or no player: a plain dot. On the full map and on the
minimap, for each layer shown. These are the icons' own rules, shape and colours
(`map.icon_add3`): both take them from `src/sdk/chevron.h`.

A group's disc has its count in it: its chevron is on its rim, over or under it, and only when every place in it is above
the player, or every one below, by the nearest of them. Some above and some below, or one not known: none.

### Routes

An open line through its places, under the marks, on its layer, on the full map and the minimap: 256 a batch at most,
16384 places together, beside the marks' budgets. Never closed, never filled, always opaque. Its width is the picture's; a
dash with its gap is a power of two metres, 18 to 36 pixels, so the dashes lie on the map as its places do, and are halved or
doubled at a zoom's doubling. Routes have no labels.

### Markers that go once the player has it

Form 2 may say what is to be had at a marker, in lines right after it: a label (or none) and the item's IDs, tab-separated.

```text
2500	240	-1400	1	0	Ember Trousers
item	Ember Trousers	Armor_1061_Lower	Armor_1062_Lower	Armor_1063_Lower
-3200	220	-1700	1	1	Froggy Leggings / Froggy Hood
item	Froggy Leggings	Armor_1046_Lower	Armor_1047_Lower
item	Froggy Hood	Armor_1046_Head	Armor_1047_Head
```

The IDs of one line are one thing, as found and as upgraded: any of them in the inventory is that thing. IDs are compared
whole. A marker goes when all its things are had; one with some of them had stays, its label the names of the others. Only
armor (`Armor_...`): any other ID refuses the file. Markers without such lines, routes and form 1 never change.

The inventory is read (never written) through the SDK's getter for any thread, on a thread of its own, five times a second,
and only while such a batch is in; the game's main thread, its draw and the present thread never wait for it. What is
shown is a second snapshot made of the batch, in its place at once, so groups and counts are right and no picture goes
without marks. One reading is enough to hide; two without the thing bring it back (sold), since a piece being sorted or
upgraded is away for a moment. From the SDK's `store_loaded` to its `game_loaded`, and after a second without an
inventory to be read, every marker is shown. `count` and `clear` say the batch's number, `status` how many are hidden.

`armor_batch.py` writes such a file from a list of places with their armor's IDs.

### The tooltip

On the full map while its cursor is the player's to move, and only there: gone with a panel or dialog over the map, as it
closes, on the minimap. One at most: of the marks drawn now the nearest to the cursor that has a label, its middle in
the picture, the cursor within its radius and `Map label: reach` (6). Of two on one place the one earlier in the batch.
It holds `Map label: how much further it stays` (4) beyond that, and another mark takes it only once it is 2 nearer, so
it does not flicker. All in pixels of a 1080p picture, so they grow with the window; the first two are live numbers in
the loader's panel. A group says its count (`× 31`), if one of its dots has a label. The box stands over the mark, under
it at the map's top, always whole on the part of the map in the picture. The cursor is only read; no input is changed.

`placements_batch.py` labels each marker with its thing's name in the search's language, or with the word searched for
where the search has only an English one (`Kochtopf`); `--label TEXT` sets one for all, `--no-labels` none.

## In step with the map

As an overlay the marks trailed a moving map: a layer of their own is presented by itself, at whichever turn of the
display its drawing is done, while the game's picture waits in the port's queue for its own turn. No frame rate mends
that, and looking ahead would only hide it until the map turns round. So the marks are drawn into the game's picture.

What the game does (main 1.4.3, read statically; the offsets are main's):

- `0x1fb4c0`, the map screen's calc, runs in this order: the screen's update (centre, zoom and heading get their
  values), its parts' updates, the layout's calculation (every pane's global matrix). The ground's part (screen
  `+0x208`, update `0xaa03c0`) and the part with the pins, stamps and quest icons (`+0x210`, `0x731220`; `0x91ae10` on
  the minimap) hold pointers to the same five values, set at `0x96c448`, and put them into two panes each: zoom and
  turn, and under it the centre times -3. A pin is a pane under the second one at `3 x, -3 z`. That is why the pins
  are fixed to the map: ground and pins get one transform in one calculation, and one draw draws both.
- The frame (`0x2daa20`) draws (`0x2db40c`) from those global matrices, the UI in that draw itself
  (`GameUIModule::draw2DOverlay_`, `0x9a360`), ends its command buffer (`0x2db598`), and lets a thread of its own submit
  and present it (`0x2dc1e4`, `0x2dc2e0`). Then come the loader's frame handlers, then the calc, which moves the map on
  while that thread may still be at it; the frame's end waits for it (`0x2db8ac`). All jobs of the calc are done when it
  returns (`job_calc_main` waits for each worker).
- What the UI draws into textures first is of the same draw. The screens' loop (`0x9a360`) runs the map screen's own draw
  (`0xedfce0`: the footprints into textures, then the layout), and a pane with a mask or an effect sets the render target,
  draws its panes, sets the target back and draws the result inside its own `Draw` (`0x1485f0`, `0x10da4c0`, `0x10da6d4`),
  all into the one command buffer and from the same matrices. The textures borrowed for it are given back as the screen's
  draw ends. (The port sees the ground as one quad of a 2250 x 1080 picture. Which pane makes that picture was not
  found, only that no other place draws a layout's textures.)
- The port numbers each picture given to it (`mtl_present`), and at the display's next turn copies the newest into the
  window's drawable, leaving out older ones, on its one Metal 4 queue; then `signalDrawable:`, then `present`.

What the library does with it:

| When | What |
| --- | --- |
| the game's draw ends (`nvnCommandBufferEndRecording` of the framework's own buffer) | the pins' global matrix is read, and the view with it: what that very draw used |
| the picture is given (`nvnQueuePresentTexture`) | the view is kept under the number the picture gets |
| the port's `signalDrawable:` | one render pass on the same drawable, on the same queue, before that goes on: the marks, by the view of that picture's number |

Which marks a view shows, the counts and the tooltip's text are made on the library's thread as the draw ends. Is that not
done when the picture goes up, the last ones made are drawn, by this picture's matrix all the same: a mark at the edge
may come a frame late, none is out of place. With MetalFX's pictures in between, which show the UI of the game's picture
after them, that picture's view is used.

It goes in with a batch and out with it: the two entries of `nvn_slot` (the table the port's own profiling swaps so) and
the queue class's method are put back by `clear`, the switch and the unload. No restart, no change to the loader. Where
the port lacks an export or a word of main is not the known one, the log says which, `status` says so, and the overlay
draws as before.

### Seeing it, and measuring it

`pins` reads where in the world each of the game's own icons on the map is, and puts a ring there as a batch: by its world
place alone, by the same way as any search. The icons are only read. While the map is panned and zoomed each ring must
stay round its icon; with `path overlay` it does not. Meanwhile each draw compares the icons' own matrices with where the
library would put them (`status`, `trace`: `pins_off`), and the ground's matrix with the icons' (`ground_off`).

`status` further says how many pictures' numbers were checked against the time the port says that number was on the
screen, and how often the map had moved between a draw's end and the calc (it never should). `shots` keeps what is
in the drawable before our pass and after it. `check_shots` looks only at the pictures before it: it follows the map's own
pixels from picture to picture and says how far they are from what the matrices say, and whether a neighbouring picture's
matrix would fit better. The map has to be panned fast and turned round while it takes them; it says so if it was not.

## How it draws

| File | What it does |
| --- | --- |
| `store.c` | the batch as one immutable block sorted by layer; swapped in one go, freed once nobody draws it |
| `select.c` | what a view shows: the dots, or above the budget dots and groups, on a grid fixed to the world |
| `labels.c` | the batch's labels: checked, each text kept once |
| `heights.c` | the marks' chevrons for the player's height |
| `routes.c` | the routes' pieces for a view |
| `hover.c` | the mark under the cursor, and where its box goes |
| `owned.c` | what is left of the owners' batches once the armor that is had is taken out, as one |
| `layers.c` | each owner's batch as given, put in and out alone; the inventory read on a thread of its own |
| `view.c` | the map drawn now, by the SDK's own `src/sdk/map.c`; the pins' matrix; the game's icons, read |
| `frames.c` | which picture shows which view |
| `picture.m` | the way into the game's picture; `status`, `trace`, `shots` |
| `draw.m`, `shaders.h` | two instanced draws (dots and groups; digits) and the tooltip's box; the GPU places each by its world place |
| `overlay.m` | the way before: a Metal layer the size of the picture, one the size of the minimap, under the loader's own overlays |
| `bulk_markers.m` | the frame, the drawing thread, the request, the surface |
| `placements_batch.py` | a placement search's JSON to a batch file |
| `bulk_test.c`, `library_test.m`, `picture_test.m`, `render_test.m`, `bench.m` | the tests and the benchmark |
| `check_shots.m` | the check of `shots` |

(As an overlay:) the game's thread only reads the map's view (nothing at all without a batch) and leaves it, when it
changed, for a thread of its own that picks and draws; neither the game nor the Mac's main thread waits for the screen. This library
allocates nothing for an unchanged frame, nor for picking or pointing; Metal has its own objects for each frame drawn.
The tooltip's text is laid out only when it is another than the last, into one of four textures made once; there is no
text object a marker. While only the cursor moves and says nothing new, nothing is picked or drawn.

A group's place is its square's dots' middle, so it stands still while the map is panned; its colour is its dots', or
white for more than one. On the minimap the same rules hold for its circle and 32 marks.

## What a frame costs

In the game's picture (`bulk-picture-test`, Apple M5, 1280 x 720, 6700 markers, the map moving; p50 / p99): the game's
main thread 23 / 77 us as the draw ends and 1 / 28 us in the frame's handler, the port's present thread 42 / 174 us, the GPU
0.06 to 0.17 ms a pass. Without a batch nothing of it runs. Not measured: 4K, and beside the game's own load. `status`
tells the GPU's time a pass.

The rest of this chapter is the overlay's.

`bulk-markers-bench`, Apple M5, 3840 x 2160, 600 frames a run at 60 a second, each with a new view; milliseconds. The
first four rows are today's way: a layer a dot by the loader's own renderer, drawn by Core Animation into a texture (the
SDK takes 64 today, the loader 256; the others are what raising those limits would cost). `cpu`: this process till the
GPU has the frame; `all`: till the picture is finished, with the layer laid over it. Zoom: whole map to closest and
back. Pan: zoomed out, every dot in the picture.

| Dots | Way | zoom cpu p50 / p99 | zoom all p99 | pan cpu p50 / p99 | pan all p50 / p99 | pan frames over 16.7 ms |
| --- | --- | --- | --- | --- | --- | --- |
| 64 | today | 0.41 / 2.58 | 3.8 | 1.44 / 2.72 | 1.9 / 3.6 | 0 % |
| 256 | today | 0.61 / 6.11 | 6.7 | 4.71 / 9.24 | 5.1 / 10.2 | 0 % |
| 1024 | today, limits raised | 1.07 / 18.85 | 19.4 | 16.87 / 28.86 | 17.4 / 30.0 | 57 % |
| 2048 | today, limits raised | 2.21 / 44.45 | 44.6 | 30.34 / 44.42 | 30.6 / 44.5 | 100 % |
| 256 | bulk | 0.09 / 0.27 | 2.4 | 0.09 / 0.32 | 1.5 / 4.5 | 0 % |
| 1024 | bulk | 0.09 / 0.29 | 2.6 | 0.10 / 0.28 | 1.6 / 3.3 | 0 % |
| 2048 | bulk | 0.10 / 0.27 | 2.3 | 0.08 / 0.26 | 1.3 / 2.9 | 0 % |
| 100000, grouped | bulk | 1.07 / 3.86 | 5.0 | 1.01 / 1.60 | 2.2 / 4.0 | 0 % |

Bulk's `all` is mostly waiting for the GPU twice; the GPU itself works 0.7 to 0.9 ms (0.3 to 0.5 at 2560 x 1440), hardly
more for 2048 dots than for 64: it is the picture's size. The game's main thread gives 20 to 26 us a frame (p99 0.16 ms)
to read the map's view, less what the game's own game data getters take. The game itself was running on the same Mac meanwhile
(not touched, nothing loaded into it), so both ways shared the CPU and GPU with it; single
frames of up to 28 ms (64 at 1440p) in bulk's runs are not explained by its own work, but they were measured.

The real searches on every layer, both ways, and once round the map with its edge through the picture's middle
(`ONLY_REAL=1`, 3840 x 2160, 300 frames a run); cpu p50 / p99, and the frames over 16.7 ms. Today's way draws 2048 at
most and would leave the rest out:

| Search, layer | Places | today zoom | today pan | today edge | bulk zoom | bulk pan | bulk edge |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Kochtopf, sky | 13 | 0.13 / 0.69 | 0.45 / 0.82 | 0.10 / 0.73 | 0.07 / 0.24 | 0.08 / 0.24 | 0.07 / 0.23 |
| Kochtopf, surface | 156 | 0.61 / 3.11 | 2.59 / 3.43 | 0.22 / 2.95 | 0.08 / 0.27 | 0.08 / 0.26 | 0.07 / 0.21 |
| Kochtopf, depths | 1 | 0.10 / 0.49 | 0.24 / 0.57 | 0.09 / 0.42 | 0.07 / 0.23 | 0.08 / 0.28 | 0.07 / 0.22 |
| Erz, sky | 56 | 0.14 / 1.59 | 1.09 / 1.72 | 0.11 / 1.58 | 0.07 / 0.24 | 0.08 / 0.25 | 0.07 / 0.23 |
| Erz, surface | 1192 | 1.27 / 21.2, 14 % | 18.6 / 22.8, 87 % | 0.40 / 20.2, 7 % | 0.08 / 0.27 | 0.08 / 0.23 | 0.08 / 0.24 |
| Erz, depths | 5423 | 6.36 / 38.2, 40 % | 32.5 / 38.2, 100 % | 1.02 / 35.4, 27 % | 0.11 / 0.31 | 0.18 / 0.40 | 0.09 / 0.36, 1 % |

The last 1 % are 3 frames of up to 50 ms, waiting for the GPU; nine more runs of that search had none (3.9 ms at most).
With few dots today's way finishes its picture sooner (0.2 to 0.8 ms against 1.2): bulk lays over a whole picture.

Beside other mods' 64 pins (the SDK's most), drawn today's way in the same frame, with 2048 markers:

| | zoom cpu p50 / p99 | zoom all p99 | pan cpu p50 / p99 | pan all p99 | edge cpu p50 / p99 | edge all p99 |
| --- | --- | --- | --- | --- | --- | --- |
| pins alone, before | 0.34 / 1.97 | 2.3 | 1.26 / 2.16 | 2.5 | 0.28 / 1.61 | 2.0 |
| pins and the batch | 0.43 / 1.99 | 3.5 | 1.33 / 1.97 | 3.8 | 0.33 / 1.62 | 3.5 |
| pins alone, cleared | 0.38 / 1.81 | 2.1 | 1.25 / 1.99 | 2.5 | 0.27 / 1.54 | 2.0 |

On the game's thread (`bulk-library-test`, the library itself): under 1 us a frame before a batch, 20 us with 6700
markers in (p99 0.1 ms), under 1 us again once cleared. The first drawing builds the shaders, 80 ms on the drawing
thread; the game does not wait for it.

With labels, 2048 dots, the cursor led across them while the map pans (`ONLY_LABELS=1`):

| Labels | cpu p50 / p95 / p99 | all p50 / p99 | the search under the cursor p50 / p99 | texts laid out in 600 frames |
| --- | --- | --- | --- | --- |
| none | 0.10 / 0.21 / 0.26 | 1.3 / 2.2 | 0.010 / 0.036 | 0 |
| 2 texts | 0.20 / 0.66 / 0.81 | 1.4 / 2.3 | 0.010 / 0.034 | 278 |
| 2048 texts | 0.19 / 0.67 / 0.84 | 1.5 / 2.4 | 0.010 / 0.032 | 278 |

Laying out a text is what costs (about half a millisecond, on the drawing thread), and only as the tooltip changes.

## Checked, and not checked

- `bulk-markers-test`: batch files and 19 ways to be refused; each view's dots counted a second way by the SDK's own
  projection, drawn or in one count, at seven zooms, every heading, the map's edges on each layer; under the address,
  undefined-behaviour and thread sanitizers. Labels taken and refused; the tooltip's nearest, ties, reach, hold and
  a trembling cursor; its box whole on the map and off its mark at some 10,000 places. Then the library as built beside the loader's real marks and the SDK's real
  shapes in an off-screen window: other pins the same bytes before, during and after, 150 batches swapped while the map
  moves, clicks let through, dialogs, resizing, unload, a second generation, nothing written in the game.
- `bulk-picture-test`: the library as built between a stand-in for the game (its frame's order and threads, its panes and
  icons, the words of the real main) and one for the port (its numbers, pictures left out and never queued, MetalFX's in
  between, HDR, a display slower than the game), with a real Metal 4 queue and a real layer's drawables. In every one of
  some 300 pictures, panned at 1800 UI units a second, turned round, zoomed, on the minimap: each ring within half a pixel
  of the icon the game drew in the same picture (0.16 px in the middle); by the marks of the picture before it would be
  10 to 25 px. `check_shots` finds the map within 0.05 px of its matrix, and finds out pictures marked with a neighbour's
  matrix. In and out, both ways, another generation, a main that is not known. Clean under the thread sanitizer and Metal's
  API and shader validation.
- Heights: a chest below, one above, about level, not known; the player climbing past all of them, up and down a storey, or
  not there; heaps all above, all below, both, with one not known; groups with theirs whole inside the minimap's edge; the
  chevron's pixels against its corners', from 1080p to three times that. Routes: 4000 places at 60 zooms, within 1.5
  pixels of the way given; no joint laid twice; each dash where it should be; in presented pictures within 0.17 pixels
  of their place under the game's icons while panned.
- `bulk-render-test`: 2048 dots counted apart in the picture from 720p to 4K, colours, corners, the minimap's circle.
- **Not checked, for it needs the game** (the stand-ins only do what the code read says the real ones do): that the marks
  are in step in the game (`pins`, `shots`, `check_shots` are there to show it), the ground too, which the
  game draws into a picture of its own first (in the same draw, as far as the code was read); that the picture's numbers agree with the
  port's times (off the screen there are none); the frame rate at 4K with the game's own load on the GPU; whether the
  tooltip lies over the game's own cursor or its map screen's bars.
