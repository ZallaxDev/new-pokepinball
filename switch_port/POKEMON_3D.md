# 3D Pokémon tracker

Track each species once. A model can be ready on the board while its hatchling, capture or Pokédex view still uses sprites. Update the row and the totals in the same commit as the integration.

| Milestone | Done | Remaining | Scope |
| --- | ---: | ---: | --- |
| Source GLB in Git | 205 | 0 | All 205 species |
| [Egg hatchlings](#egg-hatchlings) | 32 | 0 | 26 on Ruby, 26 on Sapphire, 20 in both |
| [Wild encounters](#wild-encounters) | 77 | 0 | 51 on Ruby, 51 on Sapphire, 25 in both |
| [Special encounters](#special-encounters) | 7 | 0 | Latias, Latios, Jirachi and four guests |
| [Bonus bosses](#bonus-bosses) | 3 | 0 | Kyogre, Groudon and Rayquaza |
| [Bonus board Pokémon](#bonus-board-pokémon) | 7 | 0 | Those not caught there, with the three bosses above |
| Pokédex | 205 | 0 | All groups, including the 86 [evolution-only species](#evolution-only) |
| Cards | 205 | 0 | The boards' framed pictures, posed as the portraits |

The capture total is **87 species** (all done) across wild, special and boss encounters. Egg catches are counted under Egg. Count a species once per milestone, after all applicable boxes are complete.

## How to update a row

- **Game ID** is the zero-based value in [species.h](../include/constants/species.h). **National** identifies the source GLB. Drop leading zeros for filenames, e.g. Pikachu is game ID 155 and file `25.glb`. Never use `speciesIdRS` as a general filename lookup.
- **GLB** links to the tracked source. See [the integration guide](RUBY_3D.md#finding-the-source-assets).
- **R** means Ruby and **S** means Sapphire. Change ☐ to ◐ during integration and ☑ after visual verification. A dash means the species does not use this route. Keep each board's check independent. Record a commit or preview reference in Notes.
- **Notes** identifies existing Ruby roles and import checks. The initial local audit found all 205 GLB files. In 22 files, at least one primitive needs review against [the packer](scripts/ruby_models.py). **attrs** means missing position, normal or first UV data, **paint** means no embedded WebP base-colour path, and **Draco** means a primitive lacks Draco compression. These are inspection flags, not render results.

## Verification

| View | Check before marking ☑ |
| --- | --- |
| Egg | Compare emergence, four walking directions, hits, capture and escape against the sprite. Check [UpdateEggMode](../src/main_board_to_be_split.c) and [HatchWalker](bridge/nx_board_bridge.c). Pichu’s saver entrance shares the hatch slot and has its own animation. |
| Capture | Check reveal, hit reactions, absorption, disappearance and the result banner. Preserve the ball, beam and timing in [RunMonCaptureSequence](../src/main_board_center_capture_hole.c). Check each boss on its own bonus board. |
| Pokédex | One model standing as it comes and turning on itself, whole from every side. Unseen species stay hidden, seen ones are a dark shape, those by link are darkened and caught ones in colour, as in [LoadMonPortrait](../src/pokedex.c). `pokemon_3d 0` shows the portrait. See [the guide](RUBY_3D.md#the-pokédex). |
| Cards | The pose of the species' portrait, inside the frame, on white: face, gesture and framing; no part of the body through another and nothing across the face. See [the guide](RUBY_3D.md#the-cards). |

Build on Linux with `make -C switch_port PLATFORM=host -j10`. Compare the same sequence with `pokemon_3d 0` and `pokemon_3d 1`. Check the actual frames, including shadows and contact at 42° and 25° for board actors. The [hatch and capture previews](scripts/ruby_actor_preview.sh) cover specific sequences. Verify the selected species before marking a row.

Run `sh switch_port/scripts/ruby_actor_preview.sh` with `catchwailmer`, `catchpoochyena`, `catchsilcoon`, `catchcascoon`, `catchtreecko`, `catchtorchic`, `catchpikachu`, `catchnuzleaf` or `catchzigzagoon` to replay the Ruby reveal, three hits, absorption and result banner. `catchid<game ID>` sets any encounter, and `BOARD=sapphire` plays it on Sapphire. The script checks the hit count and compares the underlying game frames with models off and on.

`PINBALL_DEBUG=100:dexdemo` fills the saved Pokédex with every state, `dexall` with every species caught.

## Encounter sources

[Egg locations](../src/data/egg_locations.h) and [wild locations](../data/mon_locations.inc) establish board eligibility. The [picker](../src/main_board_catch_hatch_picker.c) uses 25 regular egg entries per board and selects Pichu separately. It also handles Latias, Latios and guest encounters. [Jirachi](../src/main_board_catch_normal_and_jirachi_modes.c) has a dedicated mode. The [species records](../src/data/species.h) and the picker cover evolution branches. Species obtainable both wild and by evolution appear under wild encounters.

## Egg hatchlings

| Game ID | National | Pokémon | GLB | Egg | Capture | Pokédex | Notes |
| ---: | ---: | --- | --- | --- | --- | --- | --- |
| 13 | 265 | Wurmple | [Git](assets/egg/wurmple.glb) | ☑ R · ☑ S | — | ☑ |  |
| 18 | 270 | Lotad | [Git](assets/lotad.glb) | ☑ S | — | ☑ | Ruby pond bumper |
| 21 | 273 | Seedot | [Git](assets/egg/seedot.glb) | ☑ R | — | ☑ | Sapphire basket |
| 28 | 280 | Ralts | [Git](assets/egg/ralts.glb) | ☑ R · ☑ S | — | ☑ |  |
| 31 | 283 | Surskit | [Git](assets/egg/surskit.glb) | ☑ S | — | ☑ |  |
| 33 | 285 | Shroomish | [Git](assets/egg/shroomish.glb) | ☑ R | — | ☑ | Sapphire bumpers |
| 44 | 293 | Whismur | [Git](assets/egg/whismur.glb) | ☑ R · ☑ S | — | ☑ |  |
| 53 | 298 | Azurill | [Git](assets/egg/azurill.glb) | ☑ S | — | ☑ |  |
| 60 | 300 | Skitty | [Git](assets/egg/skitty.glb) | ☑ R | — | ☑ |  |
| 62 | 041 | Zubat | [Git](assets/egg/zubat.glb) | ☑ R · ☑ S | — | ☑ |  |
| 69 | 304 | Aron | [Git](assets/egg/aron.glb) | ☑ R · ☑ S | — | ☑ |  |
| 79 | 311 | Plusle | [Git](assets/egg/plusle.glb) | ☑ R | — | ☑ | Sapphire charger ([standing poses](assets/charger.json)) |
| 80 | 312 | Minun | [Git](assets/egg/minun.glb) | ☑ R | — | ☑ | Sapphire charger ([standing poses](assets/charger.json)) |
| 87 | 043 | Oddish | [Git](assets/egg/oddish.glb) | ☑ R · ☑ S | — | ☑ |  |
| 94 | 316 | Gulpin | [Git](assets/gulpin.glb) | ☑ S | — | ☑ | Ruby stack |
| 109 | 325 | Spoink | [Git](assets/spoink.glb) | ☑ R · ☑ S | — | ☑ | Ruby and Sapphire launcher |
| 111 | 027 | Sandshrew | [Git](assets/egg/sandshrew.glb) | ☑ R · ☑ S | — | ☑ |  |
| 113 | 327 | Spinda | [Git](assets/egg/spinda.glb) | ☑ R · ☑ S | — | ☑ |  |
| 115 | 328 | Trapinch | [Git](assets/egg/trapinch.glb) | ☑ R · ☑ S | — | ☑ |  |
| 136 | 174 | Igglybuff | [Git](assets/egg/igglybuff.glb) | ☑ S | — | ☑ |  |
| 145 | 353 | Shuppet | [Git](assets/egg/shuppet.glb) | ☑ R · ☑ S | — | ☑ |  |
| 150 | 358 | Chimecho | [Git](assets/egg/chimecho.glb) | ☑ R · ☑ S | — | ☑ |  |
| 154 | 172 | Pichu | [Git](assets/pichu.glb) | ☑ R · ☑ S | — | ☑ | Ruby and Sapphire saver and ramp walk · Rare egg |
| 159 | 360 | Wynaut | [Git](assets/egg/wynaut.glb) | ☑ R | — | ☑ |  |
| 161 | 177 | Natu | [Git](assets/egg/natu.glb) | ☑ R · ☑ S | — | ☑ |  |
| 164 | 231 | Phanpy | [Git](assets/egg/phanpy.glb) | ☑ R · ☑ S | — | ☑ |  |
| 170 | 361 | Snorunt | [Git](assets/egg/snorunt.glb) | ☑ R · ☑ S | — | ☑ |  |
| 172 | 363 | Spheal | [Git](assets/boss/spheal.glb) | ☑ R · ☑ S | — | ☑ |  |
| 179 | 222 | Corsola | [Git](assets/egg/corsola.glb) | ☑ R · ☑ S | — | ☑ |  |
| 180 | 170 | Chinchou | [Git](assets/chinchou.glb) | ☑ S | — | ☑ | Ruby pond bumper |
| 183 | 116 | Horsea | [Git](assets/egg/horsea.glb) | ☑ R · ☑ S | — | ☑ |  |
| 186 | 371 | Bagon | [Git](assets/egg/bagon.glb) | ☑ R · ☑ S | — | ☑ |  |

## Wild encounters

Those on the generic catch path have every pose and expression set by hand against the sprite (`posed` in the JSON), with [pose_catch.py](scripts/pose_catch.py).

| Game ID | National | Pokémon | GLB | Egg | Capture | Pokédex | Notes |
| ---: | ---: | --- | --- | --- | --- | --- | --- |
| 0 | 252 | Treecko | [Git](assets/treecko.glb) | — | ☑ R | ☑ | Ruby Forest and `catchtreecko` preview |
| 3 | 255 | Torchic | [Git](assets/torchic.glb) | — | ☑ R | ☑ | Ruby Volcano and `catchtorchic` preview |
| 6 | 258 | Mudkip | [Git](assets/catch/mudkip.glb) | — | ☑ S | ☑ | Generic catch path, `catchid6` preview · turned left as its sprite |
| 9 | 261 | Poochyena | [Git](assets/poochyena.glb) | — | ☑ R · ☑ S | ☑ | `catchpoochyena` preview on both boards · poses baked from the rig |
| 11 | 263 | Zigzagoon | [Git](assets/zigzagoon.glb) | — | ☑ R | ☑ | Ruby side bumpers, Sapphire roulette and `catchzigzagoon` preview |
| 14 | 266 | Silcoon | [Git](assets/silcoon.glb) | — | ☑ R · ☑ S | ☑ | `catchsilcoon` preview on both boards · shut-eye cell from its sheet |
| 16 | 268 | Cascoon | [Git](assets/cascoon.glb) | — | ☑ R · ☑ S | ☑ | `catchcascoon` preview on both boards · shares Silcoon's rigid poses |
| 19 | 271 | Lombre | [Git](assets/catch/lombre.glb) | — | ☑ S | ☑ | Generic catch path, `catchid19` preview · face lifted towards the camera from under its pad |
| 22 | 274 | Nuzleaf | [Git](assets/nuzleaf.glb) | — | ☑ R | ☑ | Ruby ramp and `catchnuzleaf` preview |
| 24 | 276 | Taillow | [Git](assets/catch/taillow.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid24` preview · wings folded until the hit spreads them, as its sprites |
| 26 | 278 | Wingull | [Git](assets/catch/wingull.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid26` preview · gliding diagonally, wings folding on the hit |
| 35 | 287 | Slakoth | [Git](assets/catch/slakoth.glb) | — | ☑ S | ☑ | Generic catch path, `catchid35` preview · posed by hand against its sprite |
| 38 | 063 | Abra | [Git](assets/catch/abra.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid38` preview |
| 41 | 290 | Nincada | [Git](assets/catch/nincada.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid41` preview · untextured forelegs painted brown |
| 45 | 294 | Loudred | [Git](assets/catch/loudred.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid45` preview · posed by hand against its sprite |
| 47 | 296 | Makuhita | [Git](assets/makuhita.glb) | — | ☑ S | ☑ | Generic catch path, `catchid47` preview |
| 49 | 118 | Goldeen | [Git](assets/catch/goldeen.glb) | — | ☑ S | ☑ | Generic catch path, `catchid49` preview |
| 51 | 129 | Magikarp | [Git](assets/catch/magikarp.glb) | — | ☑ S | ☑ | Generic catch path, `catchid51` preview · in profile, facing left as its sprite |
| 54 | 183 | Marill | [Git](assets/catch/marill.glb) | — | ☑ S | ☑ | Generic catch path, `catchid54` preview · normals rebuilt (the source has none) |
| 56 | 074 | Geodude | [Git](assets/catch/geodude.glb) | — | ☑ S | ☑ | Generic catch path, `catchid56` preview · posed by hand against its sprite |
| 59 | 299 | Nosepass | [Git](assets/catch/nosepass.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid59` preview |
| 65 | 072 | Tentacool | [Git](assets/catch/tentacool.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid65` preview |
| 67 | 302 | Sableye | [Git](assets/catch/sableye.glb) | — | ☑ S | ☑ | Generic catch path, `catchid67` preview · normals rebuilt (the source has none) |
| 68 | 303 | Mawile | [Git](assets/catch/mawile.glb) | — | ☑ R | ☑ | Generic catch path, `catchid68` preview · in profile with its jaw behind, as its sprite |
| 72 | 066 | Machop | [Git](assets/catch/machop.glb) | — | ☑ R | ☑ | Generic catch path, `catchid72` preview · posed by hand against its sprite |
| 75 | 307 | Meditite | [Git](assets/catch/meditite.glb) | — | ☑ S | ☑ | Generic catch path, `catchid75` preview |
| 77 | 309 | Electrike | [Git](assets/catch/electrike.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid77` preview · turned slightly left |
| 81 | 081 | Magnemite | [Git](assets/catch/magnemite.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid81` preview |
| 83 | 100 | Voltorb | [Git](assets/catch/voltorb.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid83` preview · posed by hand against its sprite |
| 85 | 313 | Volbeat | [Git](assets/catch/volbeat.glb) | — | ☑ S | ☑ | Ruby travel painter, `catchid85` preview |
| 86 | 314 | Illumise | [Git](assets/catch/illumise.glb) | — | ☑ R | ☑ | Sapphire travel painter, `catchid86` preview |
| 91 | 084 | Doduo | [Git](assets/catch/doduo.glb) | — | ☑ R | ☑ | Generic catch path, `catchid91` preview · turned slightly left |
| 93 | 315 | Roselia | [Git](assets/catch/roselia.glb) | — | ☑ S | ☑ | Generic catch path, `catchid93` preview · posed by hand against its sprite |
| 96 | 318 | Carvanha | [Git](assets/catch/carvanha.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid96` preview |
| 98 | 320 | Wailmer | [Git](assets/wailmer.glb) | — | ☑ R | ☑ | Ruby Ocean, Sapphire catch hole and `catchwailmer` preview |
| 100 | 322 | Numel | [Git](assets/catch/numel.glb) | — | ☑ R | ☑ | Generic catch path, `catchid100` preview · posed by hand against its sprite |
| 102 | 218 | Slugma | [Git](assets/catch/slugma.glb) | — | ☑ R | ☑ | Generic catch path, `catchid102` preview |
| 104 | 324 | Torkoal | [Git](assets/catch/torkoal.glb) | — | ☑ R | ☑ | Generic catch path, `catchid104` preview · turned left as its sprite |
| 105 | 088 | Grimer | [Git](assets/catch/grimer.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid105` preview · posed by hand against its sprite |
| 107 | 109 | Koffing | [Git](assets/catch/koffing.glb) | — | ☑ R | ☑ | Generic catch path, `catchid107` preview |
| 114 | 227 | Skarmory | [Git](assets/catch/skarmory.glb) | — | ☑ R | ☑ | Generic catch path, `catchid114` preview · wings half folded until the hit |
| 116 | 329 | Vibrava | [Git](assets/catch/vibrava.glb) | — | ☑ S | ☑ | Generic catch path, `catchid116` preview |
| 118 | 331 | Cacnea | [Git](assets/catch/cacnea.glb) | — | ☑ S | ☑ | Generic catch path, `catchid118` preview |
| 120 | 333 | Swablu | [Git](assets/catch/swablu.glb) | — | ☑ S | ☑ | Generic catch path, `catchid120` preview · the source's inverted outline hull skipped |
| 122 | 335 | Zangoose | [Git](assets/catch/zangoose.glb) | — | ☑ R | ☑ | Generic catch path, `catchid122` preview · turned slightly left |
| 123 | 336 | Seviper | [Git](assets/catch/seviper.glb) | — | ☑ S | ☑ | Generic catch path, `catchid123` preview · posed by hand against its sprite |
| 124 | 337 | Lunatone | [Git](assets/catch/lunatone.glb) | — | ☑ S | ☑ | Generic catch path, `catchid124` preview · turned to show its face, as its sprite |
| 125 | 338 | Solrock | [Git](assets/catch/solrock.glb) | — | ☑ R | ☑ | Generic catch path, `catchid125` preview |
| 126 | 339 | Barboach | [Git](assets/catch/barboach.glb) | — | ☑ S | ☑ | Generic catch path, `catchid126` preview · in profile, facing left |
| 128 | 341 | Corphish | [Git](assets/catch/corphish.glb) | — | ☑ S | ☑ | Generic catch path, `catchid128` preview |
| 130 | 343 | Baltoy | [Git](assets/catch/baltoy.glb) | — | ☑ S | ☑ | Generic catch path, `catchid130` preview · posed by hand against its sprite |
| 132 | 345 | Lileep | [Git](assets/catch/lileep.glb) | — | ☑ R | ☑ | Generic catch path, `catchid132` preview |
| 134 | 347 | Anorith | [Git](assets/catch/anorith.glb) | — | ☑ S | ☑ | Generic catch path, `catchid134` preview |
| 137 | 039 | Jigglypuff | [Git](assets/catch/jigglypuff.glb) | — | ☑ S | ☑ | Generic catch path, `catchid137` preview · posed by hand against its sprite |
| 139 | 349 | Feebas | [Git](assets/catch/feebas.glb) | — | ☑ S | ☑ | Generic catch path, `catchid139` preview · posed by hand against its sprite |
| 141 | 351 | Castform | [Git](assets/catch/castform.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid141` preview · posed by hand against its sprite |
| 142 | 120 | Staryu | [Git](assets/catch/staryu.glb) | — | ☑ R | ☑ | Generic catch path, `catchid142` preview |
| 144 | 352 | Kecleon | [Git](assets/catch/kecleon.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid144` preview · posed by hand against its sprite |
| 147 | 355 | Duskull | [Git](assets/catch/duskull.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid147` preview · rigid hit |
| 149 | 357 | Tropius | [Git](assets/catch/tropius.glb) | — | ☑ S | ☑ | Generic catch path, `catchid149` preview · turned left as its sprite |
| 151 | 359 | Absol | [Git](assets/catch/absol.glb) | — | ☑ S | ☑ | Generic catch path, `catchid151` preview · turned slightly left |
| 152 | 037 | Vulpix | [Git](assets/catch/vulpix.glb) | — | ☑ R | ☑ | Generic catch path, `catchid152` preview · turned left as its sprite |
| 155 | 025 | Pikachu | [Git](assets/pikachu.glb) | — | ☑ R | ☑ | Ruby and Sapphire saver and `catchpikachu` preview |
| 157 | 054 | Psyduck | [Git](assets/catch/psyduck.glb) | — | ☑ R | ☑ | Generic catch path, `catchid157` preview · turned slightly left |
| 160 | 202 | Wobbuffet | [Git](assets/catch/wobbuffet.glb) | — | ☑ R | ☑ | Generic catch path, `catchid160` preview · posed by hand against its sprite |
| 163 | 203 | Girafarig | [Git](assets/catch/girafarig.glb) | — | ☑ R | ☑ | Generic catch path, `catchid163` preview · turned left as its sprite |
| 166 | 127 | Pinsir | [Git](assets/catch/pinsir.glb) | — | ☑ R | ☑ | Generic catch path, `catchid166` preview |
| 167 | 214 | Heracross | [Git](assets/catch/heracross.glb) | — | ☑ R | ☑ | Generic catch path, `catchid167` preview · posed by hand against its sprite |
| 168 | 111 | Rhyhorn | [Git](assets/catch/rhyhorn.glb) | — | ☑ R | ☑ | Generic catch path, `catchid168` preview |
| 175 | 366 | Clamperl | [Git](assets/catch/clamperl.glb) | — | ☑ S | ☑ | Generic catch path, `catchid175` preview · posed by hand against its sprite |
| 178 | 369 | Relicanth | [Git](assets/catch/relicanth.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid178` preview · turned to face left |
| 182 | 370 | Luvdisc | [Git](assets/catch/luvdisc.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid182` preview · in profile, facing left as its sprite |
| 187 | 372 | Shelgon | [Git](assets/catch/shelgon.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid187` preview · posed by hand against its sprite |
| 189 | 374 | Beldum | [Git](assets/catch/beldum.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid189` preview · stood upright to show its eye |
| 192 | 377 | Regirock | [Git](assets/catch/regirock.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid192` preview |
| 193 | 378 | Regice | [Git](assets/catch/regice.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid193` preview · posed by hand against its sprite |
| 194 | 379 | Registeel | [Git](assets/catch/registeel.glb) | — | ☑ R · ☑ S | ☑ | Generic catch path, `catchid194` preview |

## Special encounters

| Game ID | National | Pokémon | GLB | Egg | Capture | Pokédex | Notes |
| ---: | ---: | --- | --- | --- | --- | --- | --- |
| 195 | 380 | Latias | [Git](assets/catch/latias.glb) | — | ☑ S | ☑ | Rare encounter · `catchid195` preview · the Sapphire ball saver, carrying the ball and rendered on the SAVER lamp ([boss model](assets/boss/latias.json)) |
| 196 | 381 | Latios | [Git](assets/catch/latios.glb) | — | ☑ R | ☑ | Rare encounter · `catchid196` preview · the Ruby ball saver, carrying the ball and rendered on the SAVER lamp ([boss model](assets/boss/latios.json)) |
| 200 | 385 | Jirachi | [Git](assets/catch/jirachi.glb) | — | ☑ R · ☑ S | ☑ | `catchid200` preview · also wandering in its own mode (`jirachi`) |
| 201 | 152 | Chikorita | [Git](assets/chikorita.glb) | — | ☑ R · ☑ S | ☑ | Special guest · `catchid201` preview · Ruby leaf attack |
| 202 | 155 | Cyndaquil | [Git](assets/cyndaquil.glb) | — | ☑ R · ☑ S | ☑ | Special guest · `catchid202` preview · Ruby cave guard |
| 203 | 158 | Totodile | [Git](assets/catch/totodile.glb) | — | ☑ R · ☑ S | ☑ | Ruby rope delivery (`totodile`) and special guest · `catchid203` preview |
| 204 | 142 | Aerodactyl | [Git](assets/catch/aerodactyl.glb) | — | ☑ R · ☑ S | ☑ | Ruby egg flight (`aerodactyl`) and special guest · `catchid204` preview |

## Bonus bosses

| Game ID | National | Pokémon | GLB | Egg | Capture | Pokédex | Notes |
| ---: | ---: | --- | --- | --- | --- | --- | --- |
| 197 | 382 | Kyogre | [Git](assets/boss/kyogre.glb) | — | ☑ Boss | ☑ | Surfacing, attacking, hurt and beaten · `kyogre` and `bosstaken` debug actions |
| 198 | 383 | Groudon | [Git](assets/boss/groudon.glb) | — | ☑ Boss | ☑ | Landing, steps, fireball, hurt and beaten · `groudon` and `bosstaken` debug actions |
| 199 | 384 | Rayquaza | [Git](assets/boss/rayquaza.glb) | — | ☑ Boss | ☑ | Arrival, roar, lightning, fly-by, hurt and beaten · `rayquaza` and `bosstaken` debug actions |

## Bonus board Pokémon

Those that live on a bonus board without being caught there. Every frame of their sprites has its pose; see [the guide](RUBY_3D.md#the-bonus-boards-pokémon). Their egg, wild and Pokédex rows are in the other tables.

| Game ID | National | Pokémon | Board | Model | Status | Notes |
| ---: | ---: | --- | --- | --- | --- | --- |
| 144 | 352 | Kecleon | Kecleon | [Git](assets/boss/kecleon.glb) | ☑ | Walking, camouflage, hit, continuous spiral tail that unrolls on a grounded hit, tired and beaten, its white flag held in the curl of its tail |
| 147 | 355 | Duskull | Dusclops | [Git](assets/boss/duskull.glb) | ☑ | Drifting, turning and hit |
| 148 | 356 | Dusclops | Dusclops | [Git](assets/boss/dusclops.glb) | ☑ | Walking, roaring, joining its palms and beaten |
| 172 | 363 | Spheal | Spheal | [Git](assets/boss/spheal.glb) | ☑ | Swimming, climbing, pushing, rolling and stunned · frames 20 and 38 only seen in the preview |
| 173 | 364 | Sealeo | Spheal | [Git](assets/boss/sealeo.glb) | ☑ | Resting, calling, rearing up and stunned |
| 127 | 340 | Whiscash | Ruby, Spheal | [Git](assets/boss/whiscash.glb) | ☑ | Ruby pond and Spheal delivery share all eleven poses · Ruby previews `whiscash` and `whiscashhit` |
| 27 | 279 | Pelipper | Sapphire, Spheal | [Git](assets/boss/pelipper.glb) | ☑ | Pond, closed bill on both idle frames, open bill with painted mouth and tongue, grab and takeoff on Sapphire, shared flight frames 13–16 · preview `pelipper` |

## Evolution only

Track the Pokédex view here. These species do not use the egg or direct capture encounter slots.

| Game ID | National | Pokémon | GLB | Egg | Capture | Pokédex | Notes |
| ---: | ---: | --- | --- | --- | --- | --- | --- |
| 1 | 253 | Grovyle | [Git](assets/dex/grovyle.glb) | — | — | ☑ |  |
| 2 | 254 | Sceptile | [Git](assets/dex/sceptile.glb) | — | — | ☑ |  |
| 4 | 256 | Combusken | [Git](assets/dex/combusken.glb) | — | — | ☑ |  |
| 5 | 257 | Blaziken | [Git](assets/dex/blaziken.glb) | — | — | ☑ |  |
| 7 | 259 | Marshtomp | [Git](assets/dex/marshtomp.glb) | — | — | ☑ |  |
| 8 | 260 | Swampert | [Git](assets/dex/swampert.glb) | — | — | ☑ |  |
| 10 | 262 | Mightyena | [Git](assets/dex/mightyena.glb) | — | — | ☑ |  |
| 12 | 264 | Linoone | [Git](assets/dex/linoone.glb) | — | — | ☑ |  |
| 15 | 267 | Beautifly | [Git](assets/dex/beautifly.glb) | — | — | ☑ |  |
| 17 | 269 | Dustox | [Git](assets/dex/dustox.glb) | — | — | ☑ |  |
| 20 | 272 | Ludicolo | [Git](assets/dex/ludicolo.glb) | — | — | ☑ |  |
| 23 | 275 | Shiftry | [Git](assets/dex/shiftry.glb) | — | — | ☑ |  |
| 25 | 277 | Swellow | [Git](assets/dex/swellow.glb) | — | — | ☑ |  |
| 27 | 279 | Pelipper | [Git](assets/boss/pelipper.glb) | — | — | ☑ |  |
| 29 | 281 | Kirlia | [Git](assets/dex/kirlia.glb) | — | — | ☑ |  |
| 30 | 282 | Gardevoir | [Git](assets/dex/gardevoir.glb) | — | — | ☑ |  |
| 32 | 284 | Masquerain | [Git](assets/dex/masquerain.glb) | — | — | ☑ | Review paint |
| 34 | 286 | Breloom | [Git](assets/dex/breloom.glb) | — | — | ☑ |  |
| 36 | 288 | Vigoroth | [Git](assets/dex/vigoroth.glb) | — | — | ☑ | Review attrs, paint |
| 37 | 289 | Slaking | [Git](assets/dex/slaking.glb) | — | — | ☑ |  |
| 39 | 064 | Kadabra | [Git](assets/dex/kadabra.glb) | — | — | ☑ |  |
| 40 | 065 | Alakazam | [Git](assets/dex/alakazam.glb) | — | — | ☑ |  |
| 42 | 291 | Ninjask | [Git](assets/dex/ninjask.glb) | — | — | ☑ |  |
| 43 | 292 | Shedinja | [Git](assets/dex/shedinja.glb) | — | — | ☑ |  |
| 46 | 295 | Exploud | [Git](assets/dex/exploud.glb) | — | — | ☑ |  |
| 48 | 297 | Hariyama | [Git](assets/dex/hariyama.glb) | — | — | ☑ |  |
| 50 | 119 | Seaking | [Git](assets/dex/seaking.glb) | — | — | ☑ |  |
| 52 | 130 | Gyarados | [Git](assets/dex/gyarados.glb) | — | — | ☑ |  |
| 55 | 184 | Azumarill | [Git](assets/dex/azumarill.glb) | — | — | ☑ |  |
| 57 | 075 | Graveler | [Git](assets/dex/graveler.glb) | — | — | ☑ |  |
| 58 | 076 | Golem | [Git](assets/dex/golem.glb) | — | — | ☑ |  |
| 61 | 301 | Delcatty | [Git](assets/dex/delcatty.glb) | — | — | ☑ |  |
| 63 | 042 | Golbat | [Git](assets/dex/golbat.glb) | — | — | ☑ |  |
| 64 | 169 | Crobat | [Git](assets/dex/crobat.glb) | — | — | ☑ |  |
| 66 | 073 | Tentacruel | [Git](assets/dex/tentacruel.glb) | — | — | ☑ |  |
| 70 | 305 | Lairon | [Git](assets/dex/lairon.glb) | — | — | ☑ |  |
| 71 | 306 | Aggron | [Git](assets/dex/aggron.glb) | — | — | ☑ |  |
| 73 | 067 | Machoke | [Git](assets/dex/machoke.glb) | — | — | ☑ |  |
| 74 | 068 | Machamp | [Git](assets/dex/machamp.glb) | — | — | ☑ |  |
| 76 | 308 | Medicham | [Git](assets/dex/medicham.glb) | — | — | ☑ |  |
| 78 | 310 | Manectric | [Git](assets/dex/manectric.glb) | — | — | ☑ |  |
| 82 | 082 | Magneton | [Git](assets/dex/magneton.glb) | — | — | ☑ |  |
| 84 | 101 | Electrode | [Git](assets/dex/electrode.glb) | — | — | ☑ |  |
| 88 | 044 | Gloom | [Git](assets/dex/gloom.glb) | — | — | ☑ |  |
| 89 | 045 | Vileplume | [Git](assets/dex/vileplume.glb) | — | — | ☑ |  |
| 90 | 182 | Bellossom | [Git](assets/dex/bellossom.glb) | — | — | ☑ |  |
| 92 | 085 | Dodrio | [Git](assets/dex/dodrio.glb) | — | — | ☑ |  |
| 95 | 317 | Swalot | [Git](assets/dex/swalot.glb) | — | — | ☑ |  |
| 97 | 319 | Sharpedo | [Git](assets/sharpedo.glb) | — | — | ☑ | Ruby ramp jaw |
| 99 | 321 | Wailord | [Git](assets/dex/wailord.glb) | — | — | ☑ |  |
| 101 | 323 | Camerupt | [Git](assets/dex/camerupt.glb) | — | — | ☑ |  |
| 103 | 219 | Magcargo | [Git](assets/dex/magcargo.glb) | — | — | ☑ |  |
| 106 | 089 | Muk | [Git](assets/dex/muk.glb) | — | — | ☑ |  |
| 108 | 110 | Weezing | [Git](assets/dex/weezing.glb) | — | — | ☑ |  |
| 110 | 326 | Grumpig | [Git](assets/dex/grumpig.glb) | — | — | ☑ |  |
| 112 | 028 | Sandslash | [Git](assets/dex/sandslash.glb) | — | — | ☑ |  |
| 117 | 330 | Flygon | [Git](assets/dex/flygon.glb) | — | — | ☑ | Review attrs |
| 119 | 332 | Cacturne | [Git](assets/dex/cacturne.glb) | — | — | ☑ |  |
| 121 | 334 | Altaria | [Git](assets/dex/altaria.glb) | — | — | ☑ |  |
| 127 | 340 | Whiscash | [Git](assets/boss/whiscash.glb) | — | — | ☑ |  |
| 129 | 342 | Crawdaunt | [Git](assets/dex/crawdaunt.glb) | — | — | ☑ |  |
| 131 | 344 | Claydol | [Git](assets/dex/claydol.glb) | — | — | ☑ |  |
| 133 | 346 | Cradily | [Git](assets/dex/cradily.glb) | — | — | ☑ |  |
| 135 | 348 | Armaldo | [Git](assets/dex/armaldo.glb) | — | — | ☑ |  |
| 138 | 040 | Wigglytuff | [Git](assets/dex/wigglytuff.glb) | — | — | ☑ |  |
| 140 | 350 | Milotic | [Git](assets/dex/milotic.glb) | — | — | ☑ |  |
| 143 | 121 | Starmie | [Git](assets/dex/starmie.glb) | — | — | ☑ |  |
| 146 | 354 | Banette | [Git](assets/dex/banette.glb) | — | — | ☑ |  |
| 148 | 356 | Dusclops | [Git](assets/boss/dusclops.glb) | — | — | ☑ |  |
| 153 | 038 | Ninetales | [Git](assets/dex/ninetales.glb) | — | — | ☑ |  |
| 156 | 026 | Raichu | [Git](assets/dex/raichu.glb) | — | — | ☑ |  |
| 158 | 055 | Golduck | [Git](assets/dex/golduck.glb) | — | — | ☑ |  |
| 162 | 178 | Xatu | [Git](assets/dex/xatu.glb) | — | — | ☑ |  |
| 165 | 232 | Donphan | [Git](assets/dex/donphan.glb) | — | — | ☑ |  |
| 169 | 112 | Rhydon | [Git](assets/dex/rhydon.glb) | — | — | ☑ |  |
| 171 | 362 | Glalie | [Git](assets/dex/glalie.glb) | — | — | ☑ |  |
| 173 | 364 | Sealeo | [Git](assets/boss/sealeo.glb) | — | — | ☑ |  |
| 174 | 365 | Walrein | [Git](assets/dex/walrein.glb) | — | — | ☑ |  |
| 176 | 367 | Huntail | [Git](assets/dex/huntail.glb) | — | — | ☑ |  |
| 177 | 368 | Gorebyss | [Git](assets/dex/gorebyss.glb) | — | — | ☑ |  |
| 181 | 171 | Lanturn | [Git](assets/dex/lanturn.glb) | — | — | ☑ | Review attrs, paint |
| 184 | 117 | Seadra | [Git](assets/dex/seadra.glb) | — | — | ☑ |  |
| 185 | 230 | Kingdra | [Git](assets/dex/kingdra.glb) | — | — | ☑ |  |
| 188 | 373 | Salamence | [Git](assets/dex/salamence.glb) | — | — | ☑ |  |
| 190 | 375 | Metang | [Git](assets/dex/metang.glb) | — | — | ☑ |  |
| 191 | 376 | Metagross | [Git](assets/dex/metagross.glb) | — | — | ☑ |  |
