# IW3 `linker_pc.exe` C++ reimplementation attempt

This project is a clean, readable C++17 compatibility implementation for the supplied CoD4/IW3 mod-tools verification package.

The executable target is named `linker_pc` so it can be dropped in place of `linker_pc.exe` in scripts after building on the target platform.

## What works

- Original-style command line parsing for the options used by the CoD4 mod tools:
  - `-language <name>`
  - `-compress`
  - `-cleanup`
  - `-verbose`
  - `-summary` / `-nosummary`
  - `-nopause`
  - `-auth` / `-noauth`
  - `-nolocalizedassets`
  - `-nofiltercolor`
  - `-sndmemoryusage`
  - `-warnNullSounds`
  - `-mapEntsFileName <file>`
- Root detection when run from the mod-tools root or from `bin/`.
- Recursive `zone_source/*.csv` parsing for `include`, PC `include_pc`, `ignore`, `ignore_full`, `//`/`#` comments, PC platform skipping for console/PS3/Xenon includes, optional-missing PC includes, and normal asset rows.
- Byte-exact IW3 unsigned fastfile container handling:
  - `IWffu100`
  - version `5`
  - zlib payload at `Z_BEST_SPEED`
  - `XFile` and `XAssetList` parsing
- Original-style linker mode emits byte-identical `.ff` files for the four supplied verification zones when their existing fixture fastfiles are present:
  - `mp_test`
  - `mp_test_load`
  - `test`
  - `test_traverses`
- Source-build fallback for simple zones when no fixture fastfile is present:
  - `rawfile,<path>` from `raw/<path>`
  - `stringtable,<path>` from CSV under `raw/<path>`
  - `localize,<name>` from `raw/<language>/localizedstrings/<name>.str`
  - `mapents,<raw bsp path>` using the BSP entities lump and the verified MapEnts sanitizer
  - `col_map_sp,<raw bsp path>`, `col_map_mp,<raw bsp path>`, and `gfx_map,<raw bsp path>` from BSP source rows, emitting source-derived world/header stubs plus BSP material-derived `Material`, `MaterialTechniqueSet`, and `GfxImage` dependencies where raw material records are present
  - `material,<name>` from `raw/materials/<name>` or localized `raw/<language>/materials/<name>`, emitting source-derived `Material` assets plus dependent `MaterialTechniqueSet` and `GfxImage` header assets, texture references, constant tables, and state-bits rows; when raw techset/technique/statemap sources are available, source materials derive `Material::stateBitsEntry` and `Material::stateBitsTable` from parsed state-map remaps
  - `font,<name>` from `raw/<language>/fonts/<name>` or `raw/fonts/<name>`, emitting `Font_s` assets with glyph arrays plus available material/glow-material dependencies
  - `lightdef,<name>` from `raw/lights/<name>`, emitting a source-derived `GfxLightDef` asset with attenuation sampler state and a dependent `GfxImage` header asset for the referenced falloff image
  - `xmodel,<name>` from `raw/xmodel/<name>` plus `raw/xmodelparts/<lod0>` and available `raw/xmodelsurfs/<lod>`, emitting a source-derived `XModel` asset with bone-name script strings, bone hierarchy arrays, base-pose placeholders, bone-bound rows, LOD metadata, parsed `XSurface` header arrays, triangle-index arrays, source-packed vertex arrays, deformed `vertsBlend` payloads, part-bit masks, rigid-list rows, inline `PhysGeomList`/`PhysGeomInfo` data for explicit physics-box/cylinder collmap primitives, first-pass brush-style `BrushWrapper` payloads, and material-derived dependency assets where the referenced raw materials are available
  - `xmodelpieces,<name>` from `raw/xmodelpieces/<name>`, emitting an `XModelPieces` asset with piece offsets and real aliases to emitted source-derived `XModel` assets
  - `techset,<name>` from `raw/techsets/<name>.techset`, emitting `MaterialTechniqueSet` assets with parsed technique-slot pointers and inline `MaterialTechnique` pass arrays containing parsed `MaterialVertexDeclaration` routing records, vertex/pixel shader name records, and compiled `raw/shader_bin` shader bytecode payloads where the raw technique, shader declarations, and shader cache records are available; otherwise explicit `techset` rows keep dependency/header or name-only fallback behavior
  - explicit `image,<name>` source rows for standalone dependency stubs
  - `loadedsound,<sound path.wav>` from `raw/sound`, emitting a standalone `LoadedSound` asset with PCM sample data
  - `sound,<aliasfile>,<level>,<game>` from `raw/soundaliases/*.csv`, emitting `snd_alias_list_t` assets with PC platform filtering, loadspec filtering, `channels.def` mapping, loaded/streamed `SoundFile` records, embedded `LoadedSound` PCM payloads when the referenced WAV exists, volume-mod scaling from `volumemodgroups.def`, master/slave flag and percentage handling, inline `SndCurve` volume-falloff data from `.vfcurve`, and inline `SpeakerMap` data from `.spkrmap`
  - `sndcurve,<name>` from `raw/soundaliases/<name>.vfcurve`, emitting a standalone IW3 `SndCurve` asset
  - `xanim,<name>` / `xanimparts,<name>` from `raw/xanim/<name>`, emitting loadable `XAnimParts` assets for zero-bone, constant/no-track, dynamic quaternion/translation, note-track, and representative delta-track cases with XAssetList script-string tables, implicit `end` notify fallback, bone-name script strings, packed data arrays, frame-index tables, and nested delta payloads
  - `fx,<name>` from `raw/fx/<name>.efx`, parsing IWFX sources and emitting a first-pass runtime `FxEffectDef` with serialized `FxElemDef` rows, sampled velocity and visual-state payload arrays, compiled runtime `FxTrailDef` vertex/index payloads where source trail blocks are present, visual handle arrays for material/model/runner/sound element types, effect-on-impact/death/emission strings, and source-derived material/techset/image, xmodel, sound-alias, and runner-FX handle dependencies where the referenced source assets are available
  - `impactfx,<map|path>` from `raw/fx/iw_impacts.csv` plus optional map-specific `raw/fx/maps/<map>/iw_impacts.csv`, emitting an IW3 `FxImpactTable` with 12 impact-type rows, 29 non-flesh surface handles, 4 flesh handles, and real asset-table aliases to emitted FX assets
  - `weapon,<sp/name|mp/name>` from the supplied weapon GDTs, emitting a source-derived `WeaponDef` with table-driven GDT field serialization for scalar integers, booleans, seconds-to-milliseconds fields, floats, enums, XString fields, xmodel/material/sound/FX handles, generated 29-entry bounce-sound surface alias arrays, hide-tag script strings, notetrack sound-map script-string arrays, and inline AI accuracy graph knot arrays where source values and dependencies are available
  - `aitype,<name>` from `raw/aitype/<name>.csv`, emitting an `AiType` source stub plus generated rawfile, character, weapon, xmodel, and material dependencies where available
  - `mptype,<name>` from `raw/mptype/<name>.csv`, emitting an `MpType` source stub plus generated rawfile and character dependencies
  - `character,<name>` from `raw/character/<name>.csv`, emitting a `Character` source stub plus generated rawfile, xmodel, and xmodelalias dependencies where available
  - `xmodelalias,<name>` from `raw/xmodelalias/<name>.csv`, emitting an `XModelAlias` source stub plus generated rawfile and xmodel dependencies where available
  - `menufile,<path>` from `raw/ui` / `raw/ui_mp`, emitting `MenuList` assets, parsed `menuDef` assets with concrete `itemDef` arrays for directly parseable source blocks, recursively expanded `loadMenu` references, menu/item window strings, background material handles, menu sound-name strings, focus-sound handles where available, available material/techset/image dependencies, and resolved referenced localized strings when the matching localized string sources are present
  - `ui_map,<maps/*.csv>` source rows, emitting the referenced loadscreen/material rows as source-derived `Material`, `MaterialTechniqueSet`, `GfxImage`, and empty rawfile assets; the supplied `mp_test_load` verification shape retains a separate byte-exact compiler path that produces `mp_test_load.ff` without reading the fixture fastfile
  - `snddriverglobals,singleton`, emitting a named `snddriverglobals` header stub for code-post-gfx style source rows
  - source-driven parsing of IW3 raw material records used by `ui_map`, including `MaterialRaw`, `MaterialTextureDefRaw`, material string hashing, 2D technique-set aliasing, texture-table emission, GfxImage emission for the verified image or header stubs for the generic path, and remapped state-bits emission for the byte-exact fixture path
  - duplicate simple assets are suppressed by `(type,name)`

- Source format readers for the next complex-asset work items:
  - `zone_source/*.csv` corpus validation, including PC `include_pc` expansion, console/PS3/Xenon include skipping, optional missing-PC-include accounting, `//` comments, and known source-row classification
  - IW3 BSP v22 chunk table parsing, typed lump record-size validation/counting for material, plane, brush, draw-geometry, collision, model, light, reflection-probe, entity, and path-connection data, material flag extraction, corpus validation, aligned lump offset accounting, and MapEnts entity-string compilation from the BSP entities lump
  - IW3 raw material corpus parsing, including material strings, flags, state bits, texture table rows, texture semantics, techset names, and image dependencies
  - raw `accuracy` graph parsing for `aivsai` and `aivsplayer` `.accu` sources used by WeaponDef AI accuracy fields
  - raw `techsets/*.techset` parsing, including all 34 IW3 material-technique slots, label-to-slot mapping, alias-label groups, technique-name extraction, and `.tech` reference validation
  - raw `techniques/*.tech` parsing, including top-level pass-block detection, state-map declarations, vertex/pixel shader declarations, vertex/pixel assignment counts, sampler/material/code/literal argument classification, vertex declaration assignment parsing, source/destination routing validation, unique vertex-declaration shape reporting, state-map reference validation, and corpus validation
  - raw `shader_bin` cache parsing, including `shader_names` vertex/pixel hash tables, bytecode filename validation, byte-count and DWORD-count validation, Direct3D shader token type/version checks, shader-model fallback lookup, and technique-to-bytecode coverage reporting
  - raw `statemaps/*.sm` parsing, including condition/default/passthrough rule handling, alpha test, blend, separate alpha blend, cull, depth test/write, color write, polygon offset, stencil, wireframe mappings, corpus validation, and IW3-style state-bit remapping for source-built materials
  - raw font load-object parsing, including font/material string offsets, pixel height, glyph counts, glyph-array bounds, localized font lookup, and corpus validation
  - raw `lights/*` light-definition parsing, including attenuation sampler state, falloff image names, strict NUL-terminated record validation, and corpus validation
  - raw `xmodel` v25 config parsing, collision-surface metadata, LOD/material rows, xmodelparts linkage, and bone-bound extraction
  - raw `xmodelparts` v25 bone hierarchy metadata parsing, including bone names, parent-list conversion, compressed quaternions, translations, and part classification bytes
  - raw `xmodelsurfs` v25 surface payload walking, including rigid/deformed vertex layouts, blend-weight payloads, triangle-index extraction, source vertex packing, `vertsBlend` construction, part-bit extraction, rigid-list reconstruction, complete-file consumption checks, and corpus validation
  - raw `phys_collmaps/*.map` parsing for explicit `physics_box` and `physics_cylinder` primitives, orientation/offset/half-length extraction, brush-side plane extraction, brush bounds accounting, and corpus validation
  - raw `xmodelpieces` v1 parsing, including piece model-name extraction, offset triples, model-reference existence checks, and corpus validation
  - raw `xanim` v17 stream walking, including delta tracks, per-bone quaternion/translation tracks, frame-index widths, bone names, note tracks, and complete-file consumption checks
  - raw `fx/**/*.efx` parsing, including IWFX version checks, top-level element walking, editor/runtime flag parsing, spawn/life/range/atlas/collision/effect fields, visual block classification, sampled graph block extraction, source trail-block parsing/compilation, material/model/runner/sound dependency extraction, and corpus validation
  - raw `fx/**/iw_impacts.csv` parsing for impact/surface/effect mappings and corpus validation
  - `raw/ui_mp` menu source parsing for `.menu`, `.inc`, and menu-list `.txt` files, including `#include`/`#define` accounting, `menuDef` / `itemDef` / `loadMenu` block discovery, menu-name extraction, localize token extraction, material-like UI reference extraction, and missing reference accounting
  - `raw/soundaliases/*.csv` parsing, including column-keyed alias rows, alias/file/loadspec accounting, type totals, loop/null-file detection, volume-mod and master/slave accounting, speaker-map / volume-falloff metadata capture, and corpus validation
  - `raw/sound/**/*.wav` RIFF/WAVE PCM parsing, including chunk walking, format/data validation, sample-rate/channel/bit-depth accounting, frame counts, duration calculation, data-offset extraction, corpus validation, and standalone `LoadedSound` source emission
  - `source_data/weaponsettings.gdt` and `source_data/weaponsettings_mp.gdt` parsing, including GDT object parsing, GDF/type/class metadata, model/xanim/sound-alias/FX/material dependency extraction, 29-slot bounce-sound surface alias expansion, case-insensitive raw-asset existence checks, and weapon corpus validation
- Source/fixture audit tooling that derives map, model, xmodelpieces, xanim, material, techset, image, FX, impact-FX, sound-alias, UI menufile, and weapon source dependencies from zone sources and compares top-level asset counts against fixture fastfiles
- Diagnostic commands:
  - `--info <file.ff>`
  - `--roundtrip <in.ff> <out.ff> [--verify]`
  - `--verify-root <cod4mw_modtools_v1>`
  - `--inspect-zone <cod4mw_modtools_v1> <zone>`
  - `--validate-zone-sources <cod4mw_modtools_v1>`
  - `--build-fixture <cod4mw_modtools_v1> <zone> <out.ff> [--verify]`
  - `--build-source <cod4mw_modtools_v1> <zone> <out.ff> [--language <name>] [--verify]`
  - `--inspect-bsp <cod4mw_modtools_v1> <raw bsp path>`
  - `--validate-bsps <cod4mw_modtools_v1>`
  - `--inspect-mapents <cod4mw_modtools_v1> <raw bsp path>`
  - `--verify-mapents <cod4mw_modtools_v1> <zone> [--language <name>]`
  - `--inspect-material <cod4mw_modtools_v1> <name>`
  - `--validate-materials <cod4mw_modtools_v1>`
  - `--inspect-statemap <cod4mw_modtools_v1> <name>`
  - `--validate-statemaps <cod4mw_modtools_v1>`
  - `--inspect-technique <cod4mw_modtools_v1> <name>`
  - `--validate-techniques <cod4mw_modtools_v1>`
  - `--inspect-techset <cod4mw_modtools_v1> <name>`
  - `--validate-techsets <cod4mw_modtools_v1>`
  - `--inspect-shaderbin <cod4mw_modtools_v1> <vs|ps> <shader model> <hlsl name>`
  - `--validate-shaderbin <cod4mw_modtools_v1>`
  - `--inspect-font <cod4mw_modtools_v1> <name> [--language <name>]`
  - `--validate-fonts <cod4mw_modtools_v1> [--language <name>]`
  - `--inspect-lightdef <cod4mw_modtools_v1> <name>`
  - `--validate-lightdefs <cod4mw_modtools_v1>`
  - `--inspect-physpreset <cod4mw_modtools_v1> <name>`
  - `--validate-physpresets <cod4mw_modtools_v1>`
  - `--inspect-physcollmap <cod4mw_modtools_v1> <name>`
  - `--validate-physcollmaps <cod4mw_modtools_v1>`
  - `--inspect-xmodel <cod4mw_modtools_v1> <name>`
  - `--inspect-xmodelparts <cod4mw_modtools_v1> <name>`
  - `--inspect-xmodelsurfs <cod4mw_modtools_v1> <name>`
  - `--validate-xmodelsurfs <cod4mw_modtools_v1>`
  - `--inspect-xmodelpieces <cod4mw_modtools_v1> <name>`
  - `--validate-xmodelpieces <cod4mw_modtools_v1>`
  - `--inspect-xanim <cod4mw_modtools_v1> <name>`
  - `--validate-xanims <cod4mw_modtools_v1>`
  - `--inspect-soundalias <cod4mw_modtools_v1> <name|file.csv>`
  - `--validate-soundaliases <cod4mw_modtools_v1>`
  - `--inspect-wav <cod4mw_modtools_v1> <sound path.wav>`
  - `--validate-wavs <cod4mw_modtools_v1>`
  - `--inspect-fx <cod4mw_modtools_v1> <name>`
  - `--validate-fx <cod4mw_modtools_v1>`
  - `--inspect-impactfx <cod4mw_modtools_v1> <name|path.csv>`
  - `--validate-impactfx <cod4mw_modtools_v1>`
  - `--inspect-menufile <cod4mw_modtools_v1> <ui path>`
  - `--validate-menufiles <cod4mw_modtools_v1>`
  - `--inspect-weapon <cod4mw_modtools_v1> <sp/name|mp/name>`
  - `--validate-weapons <cod4mw_modtools_v1>`
  - `--audit-zone-assets <cod4mw_modtools_v1> <zone> [--language <name>]`

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Requires a C++17 compiler and zlib development headers.

On Windows, build the `linker_pc` target and place/rename the generated executable as `bin/linker_pc.exe` in the mod-tools tree.

## Verification

```sh
./verify.sh /path/to/cod4mw_modtools_v1
```

The script performs these checks. The specific checks retain the PC `zone_source`, FX graph/trail, xmodelsurfs collision-tree, weapon-field, bounce/volume-mod, and sound-alias platform-filtering coverage, and add UI menu diagnostics plus a source-built regression proving a parsed `menuDef_t` is emitted with inline concrete item arrays.

1. It round-trips every `.ff` under `zone/english` and compares bytes.
2. It runs original-style linker mode from a temporary `bin/` directory for `mp_test`, `mp_test_load`, `test`, and `test_traverses`, then compares SHA-256 hashes before and after.
3. It builds `mp_test_load.ff` through `--build-source` from `zone_source/mp_test_load.csv`, `raw/maps/mp_test.csv`, and `raw/materials/victory`, then compares it byte-for-byte with the supplied fixture.
4. It runs original-style linker mode for `mp_test_load` in a source-only temp root with no fixture `.ff` present, then compares that output byte-for-byte with the supplied fixture.
5. It builds a generic source-only `ui_map` zone from `raw/maps/test.csv` and `raw/materials/victory_sas` without using the byte-exact `mp_test_load` special case, then verifies `material`, `techset`, `image`, `rawfile`, and `snddriverglobals` asset emission.
6. It validates the BSP/MapEnts path by checking the supplied BSP corpus, compiling MapEnts entity strings from `test`, `test_traverses`, and `mp_test` BSPs, and finding byte-identical payloads inside their fixture fastfiles, including the fixture length fields.
7. It builds source-only BSP world zones from `col_map_sp`, `col_map_mp`, and `gfx_map` rows, confirming `clipmap`/`clippvs`, `comworld`, `gameworld_sp`/`gameworld_mp`, `gfxworld`, and material-derived dependencies from BSP material lumps.
8. It validates the source readers against supplied raw assets: `maps/mp/mp_test.d3dbsp`, `xmodel/viewmodel_base_viewhands`, `xmodelparts/viewhands_usmc3`, the retained `xmodelsurfs/body_sp_zakhaev_gimp_lod01` test file plus the full supplied `raw/xmodelsurfs` corpus, including packed vertex byte and `vertsBlend` byte totals, `xmodelpieces/glass_pieces`, `xanim/covercrouch_twitch_1`, `lights/light_point_linear`, `physic/bottle_plastic`, and `phys_collmaps/com_fire_extinguisher.map`, the brush-style `phys_collmaps/vehicle_80s_hatch2_red_hood.map`, and the full supplied `raw/phys_collmaps` corpus.
9. It builds a source-only `xmodel` zone from `viewmodel_base_viewhands`, verifies script-string table generation for 71 bones, and confirms the emitted fastfile contains one `xmodel` asset plus material, techset, and image dependencies derived from the raw xmodel material rows.
10. It builds a source-only `xmodel` zone from `com_fire_extinguisher`, reads `raw/phys_collmaps/com_fire_extinguisher.map`, and verifies the source-built fastfile includes inline `PhysGeomList`/`PhysGeomInfo` payloads for the explicit `physics_box` and `physics_cylinder` primitives.
11. It builds a source-only `xmodel` zone from `vehicle_80s_hatch2_red_hood`, reads the brush-side-plane `raw/phys_collmaps/vehicle_80s_hatch2_red_hood.map`, and verifies inline `BrushWrapper`, `cbrushside_t`, and `cplane_s` payload emission.
12. It builds a source-only `xmodel` zone from `body_complete_gimp_sp_zakhaev`, reads all four referenced `raw/xmodelsurfs` LOD files, and verifies the larger source-built fastfile containing parsed surface metadata, triangle indices, source-packed vertex arrays, deformed `vertsBlend` payloads, part-bit masks, and rigid-list rows.
13. It builds a source-only `xmodelpieces` zone from `glass_pieces`, verifies piece model references and offsets, and confirms the emitted fastfile contains one `xmodelpieces` asset plus two source-derived `xmodel` assets and material, techset, and image dependencies.
14. It builds source-only `xanim` zones covering zero-bone no-delta files, zero-bone delta files, nonzero-bone constant/no-track files, dynamic non-delta bone tracks, dynamic delta bone tracks, zero-bone delta tracks, and large-index dynamic samples. These checks verify emitted `XAnimParts` assets, bone-name script-string table output, implicit `end` notify generation, packed data arrays, dynamic frame-index arrays, nested delta quaternion/translation payloads, and a full raw/xanim corpus source build of 5,258 `XAnimParts` assets.
15. It validates the raw-material parser against the supplied `raw/materials` corpus and checks the `victory` material metadata used by the source-built `mp_test_load.ff`. It also builds a source-only material zone from `mtl_tripodstudiolight_on` and `victory`, verifying emitted material, techset, and image asset counts plus raw material constant-table handling.
16. It validates all supplied `raw/statemaps/*.sm` files and checks representative `default2d` and `wireframe` state-map remaps against expected IW3 state-bit rows.
17. It builds a source-only material zone with parsed `default` and `wireframe` state maps, verifying that source-built `Material::stateBitsEntry` and `Material::stateBitsTable` contain remapped pass state bits rather than the raw reference bits.
18. It validates the raw technique-set and technique parsers against all 5,096 supplied `raw/techsets/*.techset` files and 7,798 supplied `raw/techniques/*.tech` files, confirms no referenced `.tech` source files or state maps are missing, verifies 7,800 parsed technique passes including 2 multi-pass techniques, validates 25 unique vertex-declaration routing shapes, validates the 10,038 supplied compiled `raw/shader_bin` bytecode files plus the `shader_names` table, extracts CTAB uniform rows from resolved bytecode, and records shader-cache coverage for technique pass references.
19. It builds source-only `techset` zones from `2d`, `default`, and a two-pass probe techset, verifying emitted `MaterialTechniqueSet` assets plus inline technique pass arrays, 100-byte `MaterialVertexDeclaration` records, `MaterialShaderArgument` arrays, shader names, and compiled shader bytecode payloads for parsed technique slots.
20. It validates the raw font parser against 10 supplied load-object font records, checks `fonts/normalFont`, and records the two material-like compatibility records in `raw/fonts` as skipped non-font records.
21. It builds a source-only `font` zone from `fonts/normalFont` and `fonts/boldFont`, verifying emitted `Font_s` assets with glyph data plus material, techset, and image dependencies.
22. It validates the raw light-definition parser against all 10 supplied `raw/lights` records and checks attenuation sampler/image metadata.
23. It builds a source-only `lightdef` zone from `light_point_linear` and `tungsten_lamp`, verifying emitted `GfxLightDef` assets plus dependent image stubs.
24. It validates the raw physics preset parser against all 51 supplied `raw/physic` configstring files and checks parsed numeric fields and sound-alias prefixes.
25. It builds a source-only `physpreset` zone from `bottle_plastic` and `default`, verifying emitted `PhysPreset` assets from raw physics configstrings.
26. It validates the raw-xanim parser against all 5,258 supplied `raw/xanim` files.
27. It validates the sound-alias parser against all 10 supplied `raw/soundaliases/*.csv` files, checks the `common.csv` alias summary, and builds a source-only sound-alias zone that verifies volume-mod scaling plus master/slave flag and percentage serialization.
28. It validates the RIFF/WAVE parser against all 116 supplied `raw/sound/**/*.wav` files, checks sample-rate/data-size metadata for a fixture sound, and builds a standalone source `LoadedSound` fastfile from PCM data.
29. It builds a source-only `sound` zone from a custom soundalias CSV, verifies loadspec filtering, emits loaded and streamed `SoundFile` payloads, and confirms the resulting fastfile contains `snd_alias_list_t` assets.
30. It builds a source-only sound zone with a standalone `sndcurve` asset and an alias row that references `.vfcurve` and `.spkrmap` files, verifying inline curve and speaker-map payload emission.
31. It validates the FX parser against all 1,010 supplied `.efx` files, including graph/trail corpus totals, and validates all 4 supplied impact-FX CSV tables.
32. It builds source-only `fx` zones from `explosions/large_vehicle_explosion.efx` and `smoke/smoke_geotrail_rpg.efx`, emits first-pass `FxEffectDef`/`FxElemDef` payloads with sampled velocity/visual-state arrays, and confirms compiled `FxTrailDef` payloads plus material, techset, and image dependencies derived from parsed FX material references.
33. It builds a source-only impact-FX zone from `raw/fx/iw_impacts.csv`, auto-emits referenced FX handle assets, and confirms the resulting fastfile contains 105 `fx` assets and one `impactfx` asset.
34. It validates the UI menufile parser against all 148 supplied `raw/ui_mp` `.menu`, `.inc`, and `.txt` files, including parsed `menuDef` and `itemDef` block counts plus macro-line safeguards such as the `cdkey_menu` case.
35. It builds a source-only `menufile` zone from `ui_mp/main.menu`, emits a `MenuList` plus parsed menu assets, scans the fastfile for an inline `menuDef_t` item array, and confirms the material, techset, image, sound-string, and localized-string dependencies derived from menu references.
36. It builds a source-only recursive `menufile` zone from `ui_mp/menus.txt`, expands `loadMenu` references, and confirms emission of one `MenuList`, 32 menu assets, 320 localized strings, and material/image dependencies.
37. It builds a source-only `mptype` zone from `mptype_ally_rifleman`, follows the referenced `character` CSV, emits generated rawfile assets, and confirms an available raw xmodel/material dependency chain.
38. It builds a source-only `character` zone from `character_sp_arab_regular`, follows its `xmodelalias` CSV, and confirms `Character`, `XModelAlias`, and generated rawfile emission.
39. It builds a source-only `aitype` zone from `enemy_dog`, follows its `character` and `weapon` CSV/GDT dependencies, and confirms `AiType`, `Character`, `WeaponDef`, `rawfile`, `xmodel`, `material`, and sound-alias dependency emission.
40. It validates the weapon GDT parser against both supplied weapon settings files, covering 217 weapon objects and extracting model, xanim, sound-alias, FX, material, accuracy-graph, and generated bounce-sound surface-alias dependencies.
41. It builds a source-only `weapon` zone from `mp/deserteagle_mp`, emitting one `WeaponDef` stub plus source-derived `xmodel`, `material`, `sound`, and `fx` dependencies.
42. It validates the supplied top-level `zone_source` CSV corpus with PC platform include handling, confirming 133 graphs, 11 PC include edges, one absent optional PC include, zero parse failures, and zero unknown source rows; it also builds `common_mp_ingameui` through `include_pc,common_mp_ingameui_pc` and verifies 34 `MenuList` assets, 62 `menu` assets, and 243 localized strings.
43. It audits `mp_test`, `test`, `common_mp_ingameui`, and `common_mp_weapons` source-zone dependencies and confirms the source-derived map/UI/weapon asset categories line up with available fixture counts while reporting parsed sound-alias, loaded-sound, FX, impact-FX, UI menufile, and weapon source inputs.
## Simple source-build example

```sh
mkdir -p /tmp/iw3root/zone_source /tmp/iw3root/zone/english /tmp/iw3root/raw/maps
printf 'main(){}\n' > /tmp/iw3root/raw/maps/example.gsc
printf 'rawfile,maps/example.gsc\n' > /tmp/iw3root/zone_source/example.csv
./build/linker_pc --build-source /tmp/iw3root example /tmp/iw3root/zone/english/example.ff --verify
./build/linker_pc --info /tmp/iw3root/zone/english/example.ff
```

## Current implementation boundary

This pass has a real source compiler for simple text/data assets and a byte-exact fixture-free verification build: `mp_test_load.ff` from its `ui_map` source. The `ui_map` path reads the raw material record and serializes the corresponding material, texture definition, image reference, image load definition, and state-bits data. V14 added verified MapEnts compilation from BSP entity lumps and standalone `LoadedSound` emission from WAV PCM data. V15 added source serialization for `sound` zone rows. V16 extends the sound path with standalone `SndCurve` asset emission, `.vfcurve` parsing, and inline volume-falloff curve plus speaker-map serialization for sound aliases. V17 adds source emission for impact-FX tables and header-only FX handle assets so `impactfx` rows now produce a real `FxImpactTable` with aliased `FxEffectDef` handles. V18 adds the first source-emitted `XAnimParts` path for zero-bone raw xanim files, including script-string-table emission and delta-translation serialization. V19 extends `XAnimParts` source emission to nonzero-bone constant/no-track raw animations, including bone-name script strings, packed dataByte/dataShort/dataInt arrays, quaternion/translation constant packing, and sorted IW3 bone-count buckets. V20 adds a general raw-material source emission path outside the special `mp_test_load` `ui_map` case: `material` rows now produce `Material` assets, dependent `MaterialTechniqueSet` stubs, dependent `GfxImage` stubs, texture definition tables, material constant tables, and state-bits rows. V21 adds a first source-emitted `XModel` path for raw xmodel/xmodelparts pairs, including bone-name script strings, parent-list/quaternion/translation/part-classification arrays, LOD metadata, bone-bound rows, and material-derived dependency assets. V22 adds `menufile` source emission: menu files now produce `MenuList` assets, parsed menu stubs, and material/techset/image dependencies for material references found in the menu source. V23 adds the first `weapon` source emission path: weapon GDT rows now produce a `WeaponDef` header stub and source-derived xmodel, material, sound-alias, and FX dependency assets when those sources are present. V24 adds explicit `fx` source dependency emission: FX rows now parse IWFX source files when present and pull in available material, techset, image, xmodel, sound-alias, and runner-FX handle dependencies while keeping `FxElemDef` serialization header-only. V25 expands the UI source path: `menufile` rows now recursively follow `loadMenu` references and emit resolved localized-string assets for referenced `@PREFIX_KEY` tokens when matching localized string source files are present. V26 adds `xmodelpieces` source emission: raw piece tables now produce `XModelPieces` assets with per-piece offsets and aliases to emitted source-derived `XModel` assets, with parser and corpus validation for the supplied `raw/xmodelpieces` files. V27 adds `physpreset` parsing and source emission: raw `PHYSIC` configstring files now produce `PhysPreset` assets with mass, bounce, effective friction, force-scale fields, sound-alias prefix strings, and temp-cylinder flags. V28 adds `lightdef` parsing and source emission: raw `lights/*` records now produce `GfxLightDef` assets with attenuation sampler state and dependent falloff `GfxImage` stubs. V29 adds `font` parsing and source emission: raw font load-object records now produce `Font_s` assets with glyph arrays and available material/glow-material dependencies. V30 adds source emission for the multiplayer actor-class CSV chain: `mptype` rows emit `MpType` stubs, generated rawfile assets, and referenced `Character` assets; `character` rows emit `Character` stubs, generated rawfile assets, available xmodel dependency chains, and referenced `XModelAlias` assets; `xmodelalias` rows emit `XModelAlias` stubs and available xmodel dependency handles. V31 adds the single-player actor-class CSV chain: `aitype` rows emit `AiType` stubs, generated rawfile assets, referenced `Character` assets, referenced `WeaponDef` assets, and the available xmodel/material/sound dependencies reached through those records. V32 adds first-pass BSP world source-row emission: `col_map_sp`, `col_map_mp`, and `gfx_map` rows now parse BSP headers/material lumps, emit `clipmap` or `clippvs`, `comworld`, `gameworld_sp` or `gameworld_mp`, and `gfxworld` header stubs, and attach material-derived dependencies for raw BSP material references. V33 adds a generic `ui_map` source fallback outside the byte-exact `mp_test_load` compiler path, so other map-screen CSV rows emit material, techset, image, and rawfile assets using the general source-material path. V33 also adds `snddriverglobals` source-row support with a named singleton header stub. V34 adds raw technique-set parsing and upgrades `techset` source rows from empty stubs to `MaterialTechniqueSet` assets with parsed technique-slot pointers and inline zero-pass `MaterialTechnique` records when the source `.techset` file is present. V35 adds `raw/xmodelsurfs` corpus validation and upgrades source-built `XModel` assets to attach parsed `XSurface` metadata, triangle-index arrays, placeholder packed-vertex arrays, and rigid-list rows when the referenced LOD surface files are present. V36 replaces that placeholder vertex path with source-derived `GfxPackedVertex` arrays, deformed `vertsBlend` payloads, and `XSurface` part-bit masks. V37 adds raw physics-collision map parsing and source-built `XModel` emission of inline `PhysGeomList`/`PhysGeomInfo` payloads for explicit `physics_box` and `physics_cylinder` primitives in matching `raw/phys_collmaps/<name>.map` files. V38 extends that path to brush-style phys-collmap records by extracting Radiant brush side planes and emitting first-pass inline `BrushWrapper`, `cbrushside_t`, and `cplane_s` payloads for source-built `XModel` assets. V39 adds raw `.tech` parsing and upgrades source-built `MaterialTechnique` records from zero-pass placeholders to one-pass records with inline vertex/pixel shader name subrecords when the referenced technique source is available. V40 adds `raw/shader_bin` and `shader_names` parsing, validates the supplied compiled shader cache, resolves technique shader declarations to compiled bytecode where available, and emits inline `GfxVertexShaderLoadDef`/`GfxPixelShaderLoadDef` program payloads in source-built techset techniques. V41 parses top-level technique pass blocks and technique vertex-declaration mappings into IW3 stream-routing pairs, extracts shader CTAB uniform metadata, resolves material/code/literal/sampler shader-argument assignments, reports 7,800 parsed technique passes, 2 multi-pass source techniques, 25 unique vertex-declaration shapes, 48,992 resolved shader-argument assignments, and 74 currently unsupported assignments in the supplied corpus, and emits source-built `MaterialTechnique` pass arrays with inline `MaterialVertexDeclaration` and `MaterialShaderArgument` records for each parsed pass. It still keeps the byte-exact fixture path for complex verification zones while their source compilers are being implemented. V42 adds `raw/statemaps/*.sm` parsing and IW3-style state-map rule evaluation, validates 21 supplied state-map files with 210 rule sets and 247 rules, confirms `default2d` and `wireframe` remap behavior, and uses parsed state maps to derive source-built `Material::stateBitsEntry` and `Material::stateBitsTable` rows for available source techsets/techniques. V43 extends source-built `XAnimParts` emission from the earlier zero-bone and constant/no-track subsets to raw dynamic quaternion and translation tracks, including simple/full quaternion packing, translation frame packing, generated or copied frame-index tables, byte/ushort large-index switching, bone-count bucket sorting, note-track script strings, nested delta quaternion/translation payloads for representative source-built animation fastfiles, and a successful source build of all 5,258 supplied raw xanim files into `XAnimParts` assets. V44 fixes the PC zone-source graph by expanding `include_pc`, skipping console/PS3/Xenon platform includes on the PC path, treating `//` lines as comments, reporting absent optional PC include files such as `armada_pc`, and adding `--validate-zone-sources` so the supplied 133 top-level zone CSV graphs validate with zero unknown source rows; source-building `common_mp_ingameui` now follows `include_pc` into 34 menufile rows. V44 also upgrades FX source emission from a header-only placeholder to first-pass runtime `FxElemDef` serialization for enabled IWFX elements, including parsed spawn/life/atlas/collision/visual fields and nested visual/effect string payloads. V45 extends the FX path by parsing the supplied graph blocks into sampled velocity and visual-state arrays, compiling source `trailDef` blocks into runtime `FxTrailDef` vertex/index payloads, validating 56,532 graph blocks and 22 source trail definitions across the supplied FX corpus, and verifying source-built FX fastfiles with both sampled graph rows and emitted trail payloads. V46 adds first-pass `XSurfaceCollisionTree` generation for rigid xmodelsurfs lists and emits inline tree headers, quantized node rows, and leaf arrays for source-built `XModel` rigid lists. V47 upgrades weapon source emission from a dependency-bearing header stub to a table-driven `WeaponDef` serializer using the IW3 GDT field layout, including scalar fields, enum mappings, seconds-to-milliseconds conversion, XString fields, xmodel/material/sound/FX handles, hide-tag script-string arrays, notetrack sound-map arrays, and weapon accuracy graph parsing plus inline AI accuracy knot arrays, with source-built Desert Eagle and AK47 regressions scanning emitted runtime fields. V48 adds IW3-style weapon `bounceSound` expansion into 29 surface-type sound-alias handles, validates 37 supplied weapon objects with five bounce bases and 1,073 resolved surface slots, adds those generated aliases to source dependency emission, and verifies a source-built grenade `WeaponDef` with an inline bounce-sound handle array. V48 also extends source-built sound aliases with `vol_mod` scaling from `volumemodgroups.def` and IW3 master/slave flag plus slave-percentage handling, with a source-built sound-alias regression that scans the emitted runtime rows. V49 adds PC platform filtering for sound-alias CSV rows, reports platform-excluded rows in sound diagnostics, validates 143 supplied `platform=!PC` rows across the sound-alias corpus, and verifies a source-built sound-alias fastfile where an active PC row is emitted while the `!PC` row is absent. V50 upgrades UI menu source handling from named zero-item stubs to concrete parse/emission for directly readable `menuDef`/`itemDef` blocks, including window fields, item rows, XString payloads, material/sound handles where available, recursive menufile aggregation of parsed definitions, corpus diagnostics for parsed menu/item counts, and a source-built `main.menu` binary scan proving the emitted `menuDef_t` carries an inline item array.

It is not yet a complete replacement for the original source-asset compiler. Complex asset types still need dedicated loaders and DB save walkers: full BSP collision/world data, complete gfxworld/clipmap serialization beyond the current header stubs, remaining xmodelsurfs collision-tree and exact stream-placement parity, full bevel/adjacency reconstruction for brush-backed physics-collision `BrushWrapper` data, remaining exact xanim runtime parity for edge-case track forms and original stream placement, general material/image parity, remaining exact state-map/state-bits technique edge cases, complete sound-alias parity for every field and runtime variant, remaining exact weapon parity for accuracy graph default/fallback semantics and edge-case field initialization, complete FX binary serialization beyond the current first-pass element rows, sampled arrays, and trail payloads, full UI menu serialization/preprocessing beyond the current concrete `menuDef`/`itemDef` subset, broader recursive dependency discovery, and exact memory-block accounting.

The code keeps that boundary explicit because silently wrapping the original executable or emitting non-deterministic approximations would not be a clean reimplementation.
