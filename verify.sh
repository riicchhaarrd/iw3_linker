#!/usr/bin/env bash
set -euo pipefail

ROOT="${1:-}"
BUILD_DIR="${IW3_LINKER_BUILD_DIR:-build}"
if [[ -z "$ROOT" || ! -d "$ROOT/zone/english" ]]; then
  echo "usage: $0 <cod4mw_modtools_v1>" >&2
  exit 2
fi

BUILD_DIR="${BUILD_DIR:-build}"
if [[ "${IW3_LINKER_SKIP_BUILD:-0}" != "1" ]]; then
  cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build "$BUILD_DIR" -j1 >/dev/null
fi
if [[ ! -x "./$BUILD_DIR/linker_pc" ]]; then
  echo "missing $BUILD_DIR/linker_pc; run verify without IW3_LINKER_SKIP_BUILD first" >&2
  exit 2
fi

"./$BUILD_DIR/linker_pc" --verify-root "$ROOT"
"./$BUILD_DIR/linker_pc" --validate-zone-sources "$ROOT" > "VERIFY_ZONE_SOURCES_V48.txt"
grep -q 'zone_source checked: 133, failed: 0' "VERIFY_ZONE_SOURCES_V48.txt"
grep -q 'unknown source rows: 0' "VERIFY_ZONE_SOURCES_V48.txt"
"./$BUILD_DIR/linker_pc" --inspect-zone "$ROOT" common_mp_ingameui > "VERIFY_ZONE_COMMON_MP_INGAMEUI_V48.txt"
grep -q 'pc=1' "VERIFY_ZONE_COMMON_MP_INGAMEUI_V48.txt"
grep -q 'menufile.*34' "VERIFY_ZONE_COMMON_MP_INGAMEUI_V48.txt"
"./$BUILD_DIR/linker_pc" --inspect-zone "$ROOT" armada > "VERIFY_ZONE_ARMADA_V48.txt"
grep -q 'missing optional pc includes: armada_pc' "VERIFY_ZONE_ARMADA_V48.txt"
echo "PC zone_source graph validation accepted include_pc, platform-skip includes, optional missing PC includes, and all supplied source row types"

TMPROOT="$(mktemp -d)"
trap 'rm -rf "$TMPROOT"' EXIT
mkdir -p "$TMPROOT/zone" "$TMPROOT/bin"
cp -a "$ROOT/zone_source" "$TMPROOT/zone_source"
cp -a "$ROOT/zone/english" "$TMPROOT/zone/english"

"./$BUILD_DIR/linker_pc" --build-source "$ROOT" common_mp_ingameui "$TMPROOT/common_mp_ingameui.source.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$TMPROOT/common_mp_ingameui.source.ff" > "VERIFY_PC_INCLUDE_MENUS_INFO_V48.txt"
grep -q '20 menulist.*34' "VERIFY_PC_INCLUDE_MENUS_INFO_V48.txt"
grep -q '21 menu.*62' "VERIFY_PC_INCLUDE_MENUS_INFO_V48.txt"
grep -q '22 localize.*243' "VERIFY_PC_INCLUDE_MENUS_INFO_V48.txt"
echo "source-built common_mp_ingameui followed include_pc and emitted the expected menu/localize graph"

find "$TMPROOT/zone/english" -type f -name '*.ff' -print0 | sort -z | xargs -0 sha256sum > "$TMPROOT/before.sha256"
(
  cd "$TMPROOT/bin"
  "$OLDPWD/$BUILD_DIR/linker_pc" -language english -compress -cleanup -nosummary mp_test mp_test_load test test_traverses
)
find "$TMPROOT/zone/english" -type f -name '*.ff' -print0 | sort -z | xargs -0 sha256sum > "$TMPROOT/after.sha256"
diff -u "$TMPROOT/before.sha256" "$TMPROOT/after.sha256"
echo "original-style linker mode produced byte-identical verification fastfiles"

SOURCE_OUT="$TMPROOT/mp_test_load.source.ff"
"./$BUILD_DIR/linker_pc" --build-source "$ROOT" mp_test_load "$SOURCE_OUT" --verify
cmp "$ROOT/zone/english/mp_test_load.ff" "$SOURCE_OUT"
echo "source ui_map compiler produced byte-identical mp_test_load.ff"

SOURCEROOT="$(mktemp -d)"
trap 'rm -rf "$TMPROOT" "$SOURCEROOT"' EXIT
mkdir -p "$SOURCEROOT/bin" "$SOURCEROOT/zone/english" "$SOURCEROOT/raw/maps" "$SOURCEROOT/raw/materials"
cp -a "$ROOT/zone_source" "$SOURCEROOT/zone_source"
cp "$ROOT/raw/maps/mp_test.csv" "$SOURCEROOT/raw/maps/mp_test.csv"
cp "$ROOT/raw/materials/victory" "$SOURCEROOT/raw/materials/victory"
(
  cd "$SOURCEROOT/bin"
  "$OLDPWD/$BUILD_DIR/linker_pc" -language english -compress -cleanup -nosummary mp_test_load
)
cmp "$ROOT/zone/english/mp_test_load.ff" "$SOURCEROOT/zone/english/mp_test_load.ff"
echo "original-style source fallback produced byte-identical mp_test_load.ff"

GENUIMAPROOT="$TMPROOT/generic_uimap_source"
mkdir -p "$GENUIMAPROOT/zone_source" "$GENUIMAPROOT/raw/maps" "$GENUIMAPROOT/raw/materials" "$GENUIMAPROOT/zone/english"
printf 'ui_map,maps/test.csv\nsnddriverglobals,singleton\n' > "$GENUIMAPROOT/zone_source/generic_uimap.csv"
cp "$ROOT/raw/maps/test.csv" "$GENUIMAPROOT/raw/maps/test.csv"
cp "$ROOT/raw/materials/victory_sas" "$GENUIMAPROOT/raw/materials/victory_sas"
"./$BUILD_DIR/linker_pc" --build-source "$GENUIMAPROOT" generic_uimap "$GENUIMAPROOT/zone/english/generic_uimap.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$GENUIMAPROOT/zone/english/generic_uimap.ff" > "$TMPROOT/generic_uimap.info.txt"
grep -q '4 material.*3' "$TMPROOT/generic_uimap.info.txt"
grep -q '5 techset.*1' "$TMPROOT/generic_uimap.info.txt"
grep -q '6 image.*1' "$TMPROOT/generic_uimap.info.txt"
grep -q '24 snddriverglobals.*1' "$TMPROOT/generic_uimap.info.txt"
grep -q '31 rawfile.*1' "$TMPROOT/generic_uimap.info.txt"
echo "generic ui_map source fallback emitted material/image/rawfile assets and snddriverglobals singleton"

"./$BUILD_DIR/linker_pc" --inspect-bsp "$ROOT" maps/mp/mp_test.d3dbsp > "$TMPROOT/bsp.txt"
grep -q 'version: 22' "$TMPROOT/bsp.txt"
grep -q 'material samples:' "$TMPROOT/bsp.txt"
grep -q 'typed counts:' "$TMPROOT/bsp.txt"
grep -q 'collision: verts=130 tris=58' "$TMPROOT/bsp.txt"
"./$BUILD_DIR/linker_pc" --validate-bsps "$ROOT" > "$TMPROOT/bsps.txt"
grep -q 'raw BSP files checked: 3, failed: 0' "$TMPROOT/bsps.txt"
grep -q 'unique material refs: 13' "$TMPROOT/bsps.txt"
grep -q 'total collision tris: 58' "$TMPROOT/bsps.txt"
grep -q 'total path connection bytes: 7970' "$TMPROOT/bsps.txt"
"./$BUILD_DIR/linker_pc" --inspect-mapents "$ROOT" maps/test_traverses.d3dbsp > "$TMPROOT/mapents.txt"
grep -q 'compiled MapEnts bytes: 12975' "$TMPROOT/mapents.txt"
grep -q 'stripped misc_model blocks: 2' "$TMPROOT/mapents.txt"
"./$BUILD_DIR/linker_pc" --verify-mapents "$ROOT" test > "$TMPROOT/mapents_test.txt"
grep -q 'fixture match: yes' "$TMPROOT/mapents_test.txt"
"./$BUILD_DIR/linker_pc" --verify-mapents "$ROOT" test_traverses > "$TMPROOT/mapents_test_traverses.txt"
grep -q 'preceding length field: 12975' "$TMPROOT/mapents_test_traverses.txt"
"./$BUILD_DIR/linker_pc" --verify-mapents "$ROOT" mp_test > "$TMPROOT/mapents_mp_test.txt"
grep -q 'preceding length field: 2017' "$TMPROOT/mapents_mp_test.txt"
MAPENTSROOT="$TMPROOT/mapents_source"
mkdir -p "$MAPENTSROOT/zone_source" "$MAPENTSROOT/raw/maps" "$MAPENTSROOT/zone/english"
printf 'mapents,maps/test.d3dbsp\n' > "$MAPENTSROOT/zone_source/mapents_only.csv"
cp "$ROOT/raw/maps/test.d3dbsp" "$MAPENTSROOT/raw/maps/test.d3dbsp"
"./$BUILD_DIR/linker_pc" --build-source "$MAPENTSROOT" mapents_only "$MAPENTSROOT/zone/english/mapents_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$MAPENTSROOT/zone/english/mapents_only.ff" > "$TMPROOT/mapents_only.info.txt"
grep -q '15 mapents' "$TMPROOT/mapents_only.info.txt"

BSPWORLDROOT="$TMPROOT/bsp_world_source"
mkdir -p "$BSPWORLDROOT/zone_source" "$BSPWORLDROOT/raw/maps" "$BSPWORLDROOT/raw/materials" "$BSPWORLDROOT/zone/english"
printf 'col_map_sp,maps/test.d3dbsp\ngfx_map,maps/test.d3dbsp\n' > "$BSPWORLDROOT/zone_source/bsp_world.csv"
cp "$ROOT/raw/maps/test.d3dbsp" "$BSPWORLDROOT/raw/maps/test.d3dbsp"
cp "$ROOT/raw/materials/ch_tile_floor03" "$BSPWORLDROOT/raw/materials/ch_tile_floor03"
cp "$ROOT/raw/materials/ch_tile_floor05" "$BSPWORLDROOT/raw/materials/ch_tile_floor05"
cp "$ROOT/raw/materials/sky_chechnya" "$BSPWORLDROOT/raw/materials/sky_chechnya"
"./$BUILD_DIR/linker_pc" --build-source "$BSPWORLDROOT" bsp_world "$BSPWORLDROOT/zone/english/bsp_world.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$BSPWORLDROOT/zone/english/bsp_world.ff" > "$TMPROOT/bsp_world.info.txt"
grep -q '10 clipmap.*1' "$TMPROOT/bsp_world.info.txt"
grep -q '12 comworld.*1' "$TMPROOT/bsp_world.info.txt"
grep -q '13 gameworld_sp.*1' "$TMPROOT/bsp_world.info.txt"
grep -q '16 gfxworld.*1' "$TMPROOT/bsp_world.info.txt"
grep -q '4 material.*3' "$TMPROOT/bsp_world.info.txt"

BSPMPROOT="$TMPROOT/bsp_mp_source"
mkdir -p "$BSPMPROOT/zone_source" "$BSPMPROOT/raw/maps/mp" "$BSPMPROOT/raw/materials" "$BSPMPROOT/zone/english"
printf 'col_map_mp,maps/mp/mp_test.d3dbsp\n' > "$BSPMPROOT/zone_source/bsp_mp.csv"
cp "$ROOT/raw/maps/mp/mp_test.d3dbsp" "$BSPMPROOT/raw/maps/mp/mp_test.d3dbsp"
for material in ch_tile_floor03 ch_tile_floor05 sky_chechnya clip clip_nosight_metal clip_player; do
  cp "$ROOT/raw/materials/$material" "$BSPMPROOT/raw/materials/$material"
done
"./$BUILD_DIR/linker_pc" --build-source "$BSPMPROOT" bsp_mp "$BSPMPROOT/zone/english/bsp_mp.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$BSPMPROOT/zone/english/bsp_mp.ff" > "$TMPROOT/bsp_mp.info.txt"
grep -q '11 clippvs.*1' "$TMPROOT/bsp_mp.info.txt"
grep -q '12 comworld.*1' "$TMPROOT/bsp_mp.info.txt"
grep -q '14 gameworld_mp.*1' "$TMPROOT/bsp_mp.info.txt"
grep -q '4 material.*6' "$TMPROOT/bsp_mp.info.txt"
echo "BSP world source emission produced clip/com/game/gfx world stubs with material-derived dependencies"

"./$BUILD_DIR/linker_pc" --inspect-xmodel "$ROOT" viewmodel_base_viewhands > "$TMPROOT/xmodel.txt"
grep -q 'lod 0: file=viewhands_usmc3' "$TMPROOT/xmodel.txt"
grep -q 'parts: bones=71' "$TMPROOT/xmodel.txt"
"./$BUILD_DIR/linker_pc" --inspect-xmodel "$ROOT" vehicle_80s_hatch2_green_mirror_r > "$TMPROOT/xmodel_collision.txt"
grep -q 'physics preset: bucket_metal' "$TMPROOT/xmodel_collision.txt"
grep -q 'collision surfaces: 1' "$TMPROOT/xmodel_collision.txt"
grep -q 'collision tris: 50' "$TMPROOT/xmodel_collision.txt"
"./$BUILD_DIR/linker_pc" --validate-xmodels "$ROOT" > "$TMPROOT/xmodels_all.txt"
grep -q 'raw/xmodel checked: 4372, failed: 0' "$TMPROOT/xmodels_all.txt"
grep -q 'unique physics presets: 50' "$TMPROOT/xmodels_all.txt"
grep -q 'collision surfaces: 8419' "$TMPROOT/xmodels_all.txt"
grep -q 'collision tris: 1594246' "$TMPROOT/xmodels_all.txt"
"./$BUILD_DIR/linker_pc" --inspect-xmodelsurfs "$ROOT" body_sp_zakhaev_gimp_lod01 > "$TMPROOT/xmodelsurfs.txt"
grep -q 'surfaces: 4' "$TMPROOT/xmodelsurfs.txt"
grep -q 'consumed bytes: 285571/285571' "$TMPROOT/xmodelsurfs.txt"
"./$BUILD_DIR/linker_pc" --validate-xmodelsurfs "$ROOT" > "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'raw/xmodelsurfs checked: 8, failed: 0' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'total surfaces: 22' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'total tris: 18186' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'packed vertex bytes: 439616' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'vertsBlend bytes: 87776' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'collision trees: 8' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'collision tree leafs: 264' "$TMPROOT/xmodelsurfs_all.txt"
grep -q 'surface 1:.*packedVerts=81888.*vertsBlend=18410' "$TMPROOT/xmodelsurfs.txt"
grep -q 'surface 3:.*collisionTrees=2.*treeLeafs=90' "$TMPROOT/xmodelsurfs.txt"
"./$BUILD_DIR/linker_pc" --inspect-xmodel "$ROOT" body_complete_gimp_sp_zakhaev > "$TMPROOT/xmodel_zakhaev.txt"
grep -q 'xsurface collision trees=2 nodes=2 leafs=90' "$TMPROOT/xmodel_zakhaev.txt"
grep -q 'xsurface collision trees=2 nodes=2 leafs=42' "$TMPROOT/xmodel_zakhaev.txt"
"./$BUILD_DIR/linker_pc" --inspect-xmodelpieces "$ROOT" glass_pieces > "$TMPROOT/xmodelpieces.txt"
grep -q 'pieces: 2' "$TMPROOT/xmodelpieces.txt"
grep -q 'missing model refs: 0' "$TMPROOT/xmodelpieces.txt"
"./$BUILD_DIR/linker_pc" --validate-xmodelpieces "$ROOT" > "$TMPROOT/xmodelpieces_all.txt"
grep -q 'raw/xmodelpieces checked: 7, failed: 0' "$TMPROOT/xmodelpieces_all.txt"
grep -q 'total pieces: 105' "$TMPROOT/xmodelpieces_all.txt"
"./$BUILD_DIR/linker_pc" --inspect-xanim "$ROOT" covercrouch_twitch_1 > "$TMPROOT/xanim.txt"
grep -q 'version: 17' "$TMPROOT/xanim.txt"
grep -q 'bones: 120' "$TMPROOT/xanim.txt"
grep -q 'consumed bytes: 28616/28616' "$TMPROOT/xanim.txt"
"./$BUILD_DIR/linker_pc" --inspect-lightdef "$ROOT" light_point_linear > "$TMPROOT/lightdef.txt"
grep -q 'raw/lights/light_point_linear' "$TMPROOT/lightdef.txt"
grep -q 'samplerState: 98' "$TMPROOT/lightdef.txt"
grep -q 'attenuation image: falloff_linear' "$TMPROOT/lightdef.txt"
"./$BUILD_DIR/linker_pc" --validate-lightdefs "$ROOT" > "$TMPROOT/lightdefs.txt"
grep -q 'raw/lights checked: 10, failed: 0' "$TMPROOT/lightdefs.txt"
grep -q 'unique attenuation images: 9' "$TMPROOT/lightdefs.txt"

LIGHTDEFROOT="$TMPROOT/lightdef_source"
mkdir -p "$LIGHTDEFROOT/zone_source" "$LIGHTDEFROOT/raw/lights" "$LIGHTDEFROOT/zone/english"
printf 'lightdef,light_point_linear\nlightdef,tungsten_lamp\n' > "$LIGHTDEFROOT/zone_source/lightdef_only.csv"
cp "$ROOT/raw/lights/light_point_linear" "$LIGHTDEFROOT/raw/lights/light_point_linear"
cp "$ROOT/raw/lights/tungsten_lamp" "$LIGHTDEFROOT/raw/lights/tungsten_lamp"
"./$BUILD_DIR/linker_pc" --build-source "$LIGHTDEFROOT" lightdef_only "$LIGHTDEFROOT/zone/english/lightdef_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$LIGHTDEFROOT/zone/english/lightdef_only.ff" > "$TMPROOT/lightdef_only.info.txt"
grep -q '17 lightdef.*2' "$TMPROOT/lightdef_only.info.txt"
grep -q '6 image.*2' "$TMPROOT/lightdef_only.info.txt"

"./$BUILD_DIR/linker_pc" --inspect-physpreset "$ROOT" bottle_plastic > "$TMPROOT/physpreset.txt"
grep -q 'raw/physic/bottle_plastic' "$TMPROOT/physpreset.txt"
grep -q 'sndAliasPrefix: physics_bottle' "$TMPROOT/physpreset.txt"
grep -q 'mass: 0.1' "$TMPROOT/physpreset.txt"
"./$BUILD_DIR/linker_pc" --validate-physpresets "$ROOT" > "$TMPROOT/physpresets.txt"
grep -q 'raw/physic checked: 51, failed: 0' "$TMPROOT/physpresets.txt"
grep -q 'unique sound alias prefixes: 15' "$TMPROOT/physpresets.txt"
"./$BUILD_DIR/linker_pc" --inspect-physcollmap "$ROOT" com_fire_extinguisher > "$TMPROOT/physcollmap.txt"
grep -q 'explicit geoms: 3' "$TMPROOT/physcollmap.txt"
grep -q 'boxes: 2' "$TMPROOT/physcollmap.txt"
grep -q 'cylinders: 1' "$TMPROOT/physcollmap.txt"
"./$BUILD_DIR/linker_pc" --inspect-physcollmap "$ROOT" vehicle_80s_hatch2_red_hood > "$TMPROOT/physcollmap_brush.txt"
grep -q 'brush-like geoms: 1' "$TMPROOT/physcollmap_brush.txt"
grep -q 'brush 0: planes=6' "$TMPROOT/physcollmap_brush.txt"
"./$BUILD_DIR/linker_pc" --validate-physcollmaps "$ROOT" > "$TMPROOT/physcollmaps.txt"
grep -q 'raw/phys_collmaps checked: 281, failed: 0' "$TMPROOT/physcollmaps.txt"
grep -q 'explicit geoms: 190' "$TMPROOT/physcollmaps.txt"
grep -q 'boxes: 91' "$TMPROOT/physcollmaps.txt"
grep -q 'cylinders: 99' "$TMPROOT/physcollmaps.txt"
grep -q 'brush-like geoms: 158' "$TMPROOT/physcollmaps.txt"
echo "source BSP/MapEnts/xmodel/xmodelsurfs/xmodelpieces/xanim/lightdef, physpreset, and phys-collmap parsers validated against supplied raw assets"

XMODELROOT="$TMPROOT/xmodel_source"
mkdir -p "$XMODELROOT/zone_source" "$XMODELROOT/raw/xmodel" "$XMODELROOT/raw/xmodelparts" "$XMODELROOT/raw/materials" "$XMODELROOT/zone/english"
printf 'xmodel,viewmodel_base_viewhands
' > "$XMODELROOT/zone_source/xmodel_only.csv"
cp "$ROOT/raw/xmodel/viewmodel_base_viewhands" "$XMODELROOT/raw/xmodel/viewmodel_base_viewhands"
cp "$ROOT/raw/xmodelparts/viewhands_usmc3" "$XMODELROOT/raw/xmodelparts/viewhands_usmc3"
cp "$ROOT/raw/materials/mtl_marine_glove" "$XMODELROOT/raw/materials/mtl_marine_glove"
cp "$ROOT/raw/materials/mtl_marine_glovesleeve" "$XMODELROOT/raw/materials/mtl_marine_glovesleeve"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELROOT" xmodel_only "$XMODELROOT/zone/english/xmodel_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELROOT/zone/english/xmodel_only.ff" > "$TMPROOT/xmodel_only.info.txt"
grep -q 'script strings: 71' "$TMPROOT/xmodel_only.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/xmodel_only.info.txt"
grep -q '4 material.*2' "$TMPROOT/xmodel_only.info.txt"
grep -q '5 techset.*2' "$TMPROOT/xmodel_only.info.txt"
grep -q '6 image.*4' "$TMPROOT/xmodel_only.info.txt"
echo "XModel source emission produced XModel assets with bone script strings and material-derived dependencies"

XMODELCOLLROOT="$TMPROOT/xmodel_collision_source"
mkdir -p "$XMODELCOLLROOT/zone_source" "$XMODELCOLLROOT/raw/xmodel" "$XMODELCOLLROOT/raw/materials" "$XMODELCOLLROOT/raw/physic" "$XMODELCOLLROOT/zone/english"
printf 'xmodel,vehicle_80s_hatch2_green_mirror_r
' > "$XMODELCOLLROOT/zone_source/xmodel_collision.csv"
cp "$ROOT/raw/xmodel/vehicle_80s_hatch2_green_mirror_r" "$XMODELCOLLROOT/raw/xmodel/vehicle_80s_hatch2_green_mirror_r"
cp "$ROOT/raw/materials/mtl_80s_econ_green" "$XMODELCOLLROOT/raw/materials/mtl_80s_econ_green"
cp "$ROOT/raw/physic/bucket_metal" "$XMODELCOLLROOT/raw/physic/bucket_metal"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELCOLLROOT" xmodel_collision "$XMODELCOLLROOT/zone/english/xmodel_collision.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELCOLLROOT/zone/english/xmodel_collision.ff" > "$TMPROOT/xmodel_collision.info.txt"
grep -q 'script strings: 0' "$TMPROOT/xmodel_collision.info.txt"
grep -q 'decompressed size: 3445' "$TMPROOT/xmodel_collision.info.txt"
grep -q '1 physpreset.*1' "$TMPROOT/xmodel_collision.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/xmodel_collision.info.txt"
grep -q '4 material.*1' "$TMPROOT/xmodel_collision.info.txt"
echo "XModel source emission serialized PhysPreset handles, collision-surface rows, and collision triangle payloads"

XMODELPHYSROOT="$TMPROOT/xmodel_physgeom_source"
mkdir -p "$XMODELPHYSROOT/zone_source" "$XMODELPHYSROOT/raw/xmodel" "$XMODELPHYSROOT/raw/xmodelparts" "$XMODELPHYSROOT/raw/materials" "$XMODELPHYSROOT/raw/physic" "$XMODELPHYSROOT/raw/phys_collmaps" "$XMODELPHYSROOT/zone/english"
printf 'xmodel,com_fire_extinguisher
' > "$XMODELPHYSROOT/zone_source/xmodel_physgeom.csv"
cp "$ROOT/raw/xmodel/com_fire_extinguisher" "$XMODELPHYSROOT/raw/xmodel/com_fire_extinguisher"
cp "$ROOT/raw/xmodelparts/la_fire_extinguisher_lod11" "$XMODELPHYSROOT/raw/xmodelparts/la_fire_extinguisher_lod11"
cp "$ROOT/raw/materials/mtl_fire_extinguisher" "$XMODELPHYSROOT/raw/materials/mtl_fire_extinguisher"
cp "$ROOT/raw/physic/fire_extinguisher" "$XMODELPHYSROOT/raw/physic/fire_extinguisher"
cp "$ROOT/raw/phys_collmaps/com_fire_extinguisher.map" "$XMODELPHYSROOT/raw/phys_collmaps/com_fire_extinguisher.map"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELPHYSROOT" xmodel_physgeom "$XMODELPHYSROOT/zone/english/xmodel_physgeom.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELPHYSROOT/zone/english/xmodel_physgeom.ff" > "$TMPROOT/xmodel_physgeom.info.txt"
grep -q 'script strings: 1' "$TMPROOT/xmodel_physgeom.info.txt"
grep -q 'decompressed size: 27698' "$TMPROOT/xmodel_physgeom.info.txt"
grep -q '1 physpreset.*1' "$TMPROOT/xmodel_physgeom.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/xmodel_physgeom.info.txt"
grep -q '4 material.*1' "$TMPROOT/xmodel_physgeom.info.txt"
echo "XModel source emission serialized inline PhysGeomList data from explicit physics-box/cylinder collmap primitives"

XMODELBRUSHROOT="$TMPROOT/xmodel_brushgeom_source"
mkdir -p "$XMODELBRUSHROOT/zone_source" "$XMODELBRUSHROOT/raw/xmodel" "$XMODELBRUSHROOT/raw/materials" "$XMODELBRUSHROOT/raw/physic" "$XMODELBRUSHROOT/raw/phys_collmaps" "$XMODELBRUSHROOT/zone/english"
printf 'xmodel,vehicle_80s_hatch2_red_hood
' > "$XMODELBRUSHROOT/zone_source/xmodel_brushgeom.csv"
cp "$ROOT/raw/xmodel/vehicle_80s_hatch2_red_hood" "$XMODELBRUSHROOT/raw/xmodel/vehicle_80s_hatch2_red_hood"
cp "$ROOT/raw/materials/mtl_80s_econ_red" "$XMODELBRUSHROOT/raw/materials/mtl_80s_econ_red"
cp "$ROOT/raw/physic/car_hood" "$XMODELBRUSHROOT/raw/physic/car_hood"
cp "$ROOT/raw/phys_collmaps/vehicle_80s_hatch2_red_hood.map" "$XMODELBRUSHROOT/raw/phys_collmaps/vehicle_80s_hatch2_red_hood.map"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELBRUSHROOT" xmodel_brushgeom "$XMODELBRUSHROOT/zone/english/xmodel_brushgeom.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELBRUSHROOT/zone/english/xmodel_brushgeom.ff" > "$TMPROOT/xmodel_brushgeom.info.txt"
grep -q 'script strings: 0' "$TMPROOT/xmodel_brushgeom.info.txt"
grep -q 'decompressed size: 6506' "$TMPROOT/xmodel_brushgeom.info.txt"
grep -q '1 physpreset.*1' "$TMPROOT/xmodel_brushgeom.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/xmodel_brushgeom.info.txt"
grep -q '4 material.*1' "$TMPROOT/xmodel_brushgeom.info.txt"
echo "XModel source emission serialized inline BrushWrapper data from brush-style phys-collmap side planes"

XMODELSURFSROOT="$TMPROOT/xmodel_surfs_source"
mkdir -p "$XMODELSURFSROOT/zone_source" "$XMODELSURFSROOT/raw/xmodel" "$XMODELSURFSROOT/raw/xmodelparts" "$XMODELSURFSROOT/raw/xmodelsurfs" "$XMODELSURFSROOT/raw/materials" "$XMODELSURFSROOT/zone/english"
printf 'xmodel,body_complete_gimp_sp_zakhaev
' > "$XMODELSURFSROOT/zone_source/xmodel_surfs.csv"
cp "$ROOT/raw/xmodel/body_complete_gimp_sp_zakhaev" "$XMODELSURFSROOT/raw/xmodel/body_complete_gimp_sp_zakhaev"
cp "$ROOT/raw/xmodelparts/body_sp_zakhaev_gimp_lod01" "$XMODELSURFSROOT/raw/xmodelparts/body_sp_zakhaev_gimp_lod01"
for surface_file in body_sp_zakhaev_gimp_lod01 body_sp_zakhaev_gimp_lod11 body_sp_zakhaev_gimp_lod21 body_sp_zakhaev_gimp_lod31; do
  cp "$ROOT/raw/xmodelsurfs/$surface_file" "$XMODELSURFSROOT/raw/xmodelsurfs/$surface_file"
done
for material in mtl_head_sp_zakhaev_beard mtl_body_sp_zakhaev mtl_head_sp_zakhaev mtl_head_sp_zakhaev_eyes; do
  cp "$ROOT/raw/materials/$material" "$XMODELSURFSROOT/raw/materials/$material"
done
"./$BUILD_DIR/linker_pc" --build-source "$XMODELSURFSROOT" xmodel_surfs "$XMODELSURFSROOT/zone/english/xmodel_surfs.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELSURFSROOT/zone/english/xmodel_surfs.ff" > "$TMPROOT/xmodel_surfs.info.txt"
grep -q 'script strings: 82' "$TMPROOT/xmodel_surfs.info.txt"
grep -q 'decompressed size: 341632' "$TMPROOT/xmodel_surfs.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/xmodel_surfs.info.txt"
grep -q '4 material.*4' "$TMPROOT/xmodel_surfs.info.txt"
grep -q '6 image.*9' "$TMPROOT/xmodel_surfs.info.txt"
python3 - "$XMODELSURFSROOT/zone/english/xmodel_surfs.ff" <<'PY'
import math, pathlib, struct, sys, zlib
raw = zlib.decompress(pathlib.Path(sys.argv[1]).read_bytes()[12:])
leaf_counts = []
for off in range(0, len(raw) - 40):
    if struct.unpack_from('<I', raw, off + 24)[0] != 1:
        continue
    if struct.unpack_from('<I', raw, off + 28)[0] != 0xffffffff:
        continue
    leaf_count = struct.unpack_from('<I', raw, off + 32)[0]
    if not (0 < leaf_count < 200):
        continue
    if struct.unpack_from('<I', raw, off + 36)[0] != 0xffffffff:
        continue
    vals = struct.unpack_from('<6f', raw, off)
    if all(math.isfinite(v) and abs(v) < 1e9 for v in vals) and all(vals[i] > 0 for i in (3, 4, 5)):
        leaf_counts.append(leaf_count)
assert sorted(leaf_counts) == [20, 22, 41, 49], leaf_counts
print('source-built xmodel emitted inline XSurfaceCollisionTree leaf counts:', ' '.join(map(str, sorted(leaf_counts))))
PY
echo "XModel source emission attached parsed xmodelsurfs metadata, triangle indices, source-packed vertices, vertsBlend payloads, rigid-list arrays, and collision-tree payloads"

XMODELPIECESROOT="$TMPROOT/xmodelpieces_source"
mkdir -p "$XMODELPIECESROOT/zone_source" "$XMODELPIECESROOT/raw/xmodelpieces" "$XMODELPIECESROOT/raw/xmodel" "$XMODELPIECESROOT/raw/xmodelparts" "$XMODELPIECESROOT/raw/materials" "$XMODELPIECESROOT/raw/physic" "$XMODELPIECESROOT/zone/english"
printf 'xmodelpieces,glass_pieces\n' > "$XMODELPIECESROOT/zone_source/xmodelpieces_only.csv"
cp "$ROOT/raw/xmodelpieces/glass_pieces" "$XMODELPIECESROOT/raw/xmodelpieces/glass_pieces"
cp "$ROOT/raw/xmodel/glass_pieces~piece2" "$XMODELPIECESROOT/raw/xmodel/glass_pieces~piece2"
cp "$ROOT/raw/xmodel/glass_pieces~piece3" "$XMODELPIECESROOT/raw/xmodel/glass_pieces~piece3"
cp "$ROOT/raw/xmodelparts/glass_pieces_b4~piece2" "$XMODELPIECESROOT/raw/xmodelparts/glass_pieces_b4~piece2"
cp "$ROOT/raw/xmodelparts/glass_pieces_b4~piece3" "$XMODELPIECESROOT/raw/xmodelparts/glass_pieces_b4~piece3"
cp "$ROOT/raw/materials/com_glass_frosted_panel" "$XMODELPIECESROOT/raw/materials/com_glass_frosted_panel"
cp "$ROOT/raw/physic/picture_frame" "$XMODELPIECESROOT/raw/physic/picture_frame"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELPIECESROOT" xmodelpieces_only "$XMODELPIECESROOT/zone/english/xmodelpieces_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELPIECESROOT/zone/english/xmodelpieces_only.ff" > "$TMPROOT/xmodelpieces_only.info.txt"
grep -q 'script strings: 2' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '0 xmodelpieces.*1' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '1 physpreset.*1' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '3 xmodel.*2' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '4 material.*1' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '5 techset.*1' "$TMPROOT/xmodelpieces_only.info.txt"
grep -q '6 image.*3' "$TMPROOT/xmodelpieces_only.info.txt"
echo "XModelPieces source emission produced XModelPieces assets with XModel, PhysPreset, and material-derived dependencies"

XANIMROOT="$TMPROOT/xanim_source"
mkdir -p "$XANIMROOT/zone_source" "$XANIMROOT/raw/xanim" "$XANIMROOT/zone/english"
printf 'xanim,prone_shootfeet_straight45down\n' > "$XANIMROOT/zone_source/xanim_zero.csv"
printf 'xanim,player_mantle_over_low\n' > "$XANIMROOT/zone_source/xanim_delta.csv"
cp "$ROOT/raw/xanim/prone_shootfeet_straight45down" "$XANIMROOT/raw/xanim/prone_shootfeet_straight45down"
cp "$ROOT/raw/xanim/player_mantle_over_low" "$XANIMROOT/raw/xanim/player_mantle_over_low"
"./$BUILD_DIR/linker_pc" --build-source "$XANIMROOT" xanim_zero "$XANIMROOT/zone/english/xanim_zero.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMROOT/zone/english/xanim_zero.ff" > "$TMPROOT/xanim_zero.info.txt"
grep -q 'script strings: 1' "$TMPROOT/xanim_zero.info.txt"
grep -q '2 xanimparts.*1' "$TMPROOT/xanim_zero.info.txt"
"./$BUILD_DIR/linker_pc" --build-source "$XANIMROOT" xanim_delta "$XANIMROOT/zone/english/xanim_delta.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMROOT/zone/english/xanim_delta.ff" > "$TMPROOT/xanim_delta.info.txt"
grep -q 'script strings: 1' "$TMPROOT/xanim_delta.info.txt"
grep -q '2 xanimparts.*1' "$TMPROOT/xanim_delta.info.txt"
echo "zero-bone XAnimParts source emission validated with implicit end notify script string and delta translation support"

XANIMCONSTROOT="$TMPROOT/xanim_constant_source"
mkdir -p "$XANIMCONSTROOT/zone_source" "$XANIMCONSTROOT/raw/xanim" "$XANIMCONSTROOT/zone/english"
printf 'xanim,viewmodel_g3m203_grenade_ads_down\n' > "$XANIMCONSTROOT/zone_source/xanim_bonename.csv"
printf 'xanim,viewmodel_p90_idle\n' > "$XANIMCONSTROOT/zone_source/xanim_constant.csv"
cp "$ROOT/raw/xanim/viewmodel_g3m203_grenade_ads_down" "$XANIMCONSTROOT/raw/xanim/viewmodel_g3m203_grenade_ads_down"
cp "$ROOT/raw/xanim/viewmodel_p90_idle" "$XANIMCONSTROOT/raw/xanim/viewmodel_p90_idle"
"./$BUILD_DIR/linker_pc" --build-source "$XANIMCONSTROOT" xanim_bonename "$XANIMCONSTROOT/zone/english/xanim_bonename.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMCONSTROOT/zone/english/xanim_bonename.ff" > "$TMPROOT/xanim_bonename.info.txt"
grep -q 'script strings: 2' "$TMPROOT/xanim_bonename.info.txt"
grep -q '2 xanimparts.*1' "$TMPROOT/xanim_bonename.info.txt"
"./$BUILD_DIR/linker_pc" --build-source "$XANIMCONSTROOT" xanim_constant "$XANIMCONSTROOT/zone/english/xanim_constant.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMCONSTROOT/zone/english/xanim_constant.ff" > "$TMPROOT/xanim_constant.info.txt"
grep -q 'script strings: 78' "$TMPROOT/xanim_constant.info.txt"
grep -q '2 xanimparts.*1' "$TMPROOT/xanim_constant.info.txt"
echo "constant/no-track bone XAnimParts source emission validated with bone-name script strings and packed data arrays"

XANIMTRACKROOT="$TMPROOT/xanim_track_source"
mkdir -p "$XANIMTRACKROOT/zone_source" "$XANIMTRACKROOT/raw/xanim" "$XANIMTRACKROOT/zone/english"
cat > "$XANIMTRACKROOT/zone_source/xanim_tracks.csv" <<'EOF'
xanim,covercrouch_twitch_1
xanim,viewmodel_rpd_grip_pullout
xanim,player_mantle_up_57
xanim,saw_gunner_lowwall_reload
xanim,viewmodel_m60_grip_reload
EOF
for xanim in covercrouch_twitch_1 viewmodel_rpd_grip_pullout player_mantle_up_57 saw_gunner_lowwall_reload viewmodel_m60_grip_reload; do
  cp "$ROOT/raw/xanim/$xanim" "$XANIMTRACKROOT/raw/xanim/$xanim"
done
"./$BUILD_DIR/linker_pc" --build-source "$XANIMTRACKROOT" xanim_tracks "$XANIMTRACKROOT/zone/english/xanim_tracks.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMTRACKROOT/zone/english/xanim_tracks.ff" > "$TMPROOT/xanim_tracks.info.txt"
grep -q 'script strings: 223' "$TMPROOT/xanim_tracks.info.txt"
grep -q '2 xanimparts.*5' "$TMPROOT/xanim_tracks.info.txt"
echo "dynamic XAnimParts source emission validated with non-delta, delta, zero-bone delta, and large-index track samples"

XANIMALLROOT="$TMPROOT/xanim_all_source"
mkdir -p "$XANIMALLROOT/zone_source" "$XANIMALLROOT/raw" "$XANIMALLROOT/zone/english"
ln -s "$ROOT/raw/xanim" "$XANIMALLROOT/raw/xanim"
find "$ROOT/raw/xanim" -maxdepth 1 -type f -printf 'xanim,%f\n' | sort > "$XANIMALLROOT/zone_source/xanim_all.csv"
"./$BUILD_DIR/linker_pc" --build-source "$XANIMALLROOT" xanim_all "$XANIMALLROOT/zone/english/xanim_all.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XANIMALLROOT/zone/english/xanim_all.ff" > "$TMPROOT/xanim_all.info.txt"
grep -q 'assets: 5258' "$TMPROOT/xanim_all.info.txt"
grep -q '2 xanimparts.*5258' "$TMPROOT/xanim_all.info.txt"
echo "full raw/xanim corpus source build emitted 5,258 XAnimParts assets"

"./$BUILD_DIR/linker_pc" --inspect-material "$ROOT" victory > "$TMPROOT/material.txt"
grep -q 'material name: victory' "$TMPROOT/material.txt"
grep -q 'image=mile_high_victory_screen' "$TMPROOT/material.txt"
"./$BUILD_DIR/linker_pc" --validate-materials "$ROOT" > "$TMPROOT/materials.txt"
grep -q 'raw/materials checked: 4353, failed: 0' "$TMPROOT/materials.txt"
echo "raw material parser validated against supplied material corpus"

"./$BUILD_DIR/linker_pc" --inspect-statemap "$ROOT" default2d > "$TMPROOT/statemap_default2d.txt"
grep -q 'statemaps/default2d.sm' "$TMPROOT/statemap_default2d.txt"
grep -q 'sample remap 0x8128965 0xc -> 0x19289165 0xe00e0002' "$TMPROOT/statemap_default2d.txt"
grep -q 'alphaTest: rules=3' "$TMPROOT/statemap_default2d.txt"
grep -q 'stencil: rules=1' "$TMPROOT/statemap_default2d.txt"
"./$BUILD_DIR/linker_pc" --inspect-statemap "$ROOT" wireframe > "$TMPROOT/statemap_wireframe.txt"
grep -q 'wireframe: rules=1 firstCondition="default" firstValue="Enable"' "$TMPROOT/statemap_wireframe.txt"
"./$BUILD_DIR/linker_pc" --validate-statemaps "$ROOT" > "$TMPROOT/statemaps.txt"
grep -q 'raw/statemaps checked: 21, failed: 0' "$TMPROOT/statemaps.txt"
grep -q 'rule sets parsed: 210' "$TMPROOT/statemaps.txt"
grep -q 'rules parsed: 247' "$TMPROOT/statemaps.txt"
grep -q 'conditional rules: 38' "$TMPROOT/statemaps.txt"
grep -q 'passthrough rules: 86' "$TMPROOT/statemaps.txt"
echo "raw statemap parser validated and default2d/wireframe remaps matched expected IW3 state bits"

MATROOT="$TMPROOT/material_source"
mkdir -p "$MATROOT/zone_source" "$MATROOT/raw/materials" "$MATROOT/zone/english"
printf 'material,mtl_tripodstudiolight_on\nmaterial,victory\n' > "$MATROOT/zone_source/materials_only.csv"
cp "$ROOT/raw/materials/mtl_tripodstudiolight_on" "$MATROOT/raw/materials/mtl_tripodstudiolight_on"
cp "$ROOT/raw/materials/victory" "$MATROOT/raw/materials/victory"
"./$BUILD_DIR/linker_pc" --build-source "$MATROOT" materials_only "$MATROOT/zone/english/materials_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$MATROOT/zone/english/materials_only.ff" > "$TMPROOT/materials_only.info.txt"
grep -q '4 material.*2' "$TMPROOT/materials_only.info.txt"
grep -q '5 techset.*2' "$TMPROOT/materials_only.info.txt"
grep -q '6 image.*2' "$TMPROOT/materials_only.info.txt"
echo "general material source emission produced material, techset, image assets with constants and texture refs"

MATSTROOT="$TMPROOT/material_statebits_source"
mkdir -p "$MATSTROOT/zone_source" "$MATSTROOT/raw/materials" "$MATSTROOT/raw/techsets" "$MATSTROOT/raw/techniques" "$MATSTROOT/raw/statemaps" "$MATSTROOT/zone/english"
printf 'material,mtl_tripodstudiolight_on\n' > "$MATSTROOT/zone_source/material_statebits.csv"
cp "$ROOT/raw/materials/mtl_tripodstudiolight_on" "$MATSTROOT/raw/materials/mtl_tripodstudiolight_on"
cp "$ROOT/raw/techsets/unlit.techset" "$MATSTROOT/raw/techsets/unlit.techset"
cp "$ROOT/raw/techniques/vertcol_simple_fog_dtex.tech" "$MATSTROOT/raw/techniques/vertcol_simple_fog_dtex.tech"
cp "$ROOT/raw/techniques/wireframe_solid_dtex.tech" "$MATSTROOT/raw/techniques/wireframe_solid_dtex.tech"
cp "$ROOT/raw/statemaps/default.sm" "$MATSTROOT/raw/statemaps/default.sm"
cp "$ROOT/raw/statemaps/wireframe.sm" "$MATSTROOT/raw/statemaps/wireframe.sm"
"./$BUILD_DIR/linker_pc" --build-source "$MATSTROOT" material_statebits "$MATSTROOT/zone/english/material_statebits.ff" --verify
python3 - "$MATSTROOT/zone/english/material_statebits.ff" <<'PYMATSTATE'
import pathlib, struct, sys, zlib
payload = zlib.decompress(pathlib.Path(sys.argv[1]).read_bytes()[12:])
loc = payload.find(b'\xff\xff\xff\xff' + bytes([0, 4, 1, 1]))
if loc < 0:
    raise SystemExit('could not locate source-built mtl_tripodstudiolight_on Material record')
expected_entry = bytes.fromhex('ffffffff00ffff0000000000000000000000000000ffffff0000ffff01ffffffffff')
actual_entry = payload[loc + 24:loc + 58]
if actual_entry != expected_entry:
    raise SystemExit(f'unexpected source-derived stateBitsEntry: {actual_entry.hex()}')
if payload[loc + 60] != 2:
    raise SystemExit(f'expected two source-derived state-bit rows, found {payload[loc + 60]}')
raw_ref = struct.pack('<II', 0x08128812, 0x0000000d)
if raw_ref in payload:
    raise SystemExit('raw reference material state bits were serialized instead of parsed statemap remaps')
name_end = payload.index(0, loc + 80)
state_table_off = name_end + 1 + payload[loc + 58] * 12 + payload[loc + 59] * 32
rows = [struct.unpack_from('<II', payload, state_table_off + i * 8) for i in range(payload[loc + 60])]
expected_rows = [(0x18128812, 0x0000000d), (0x88128812, 0xe49e492c)]
if rows != expected_rows:
    raise SystemExit(f'unexpected source-derived stateBitsTable rows: {rows!r}')
PYMATSTATE
echo "source-built material stateBitsEntry and stateBitsTable use parsed statemap remaps for a multi-slot techset"

"./$BUILD_DIR/linker_pc" --inspect-techset "$ROOT" 2d > "$TMPROOT/techset_2d.txt"
grep -q 'raw techset 2d' "$TMPROOT/techset_2d.txt"
grep -q 'populated slots: 1' "$TMPROOT/techset_2d.txt"
grep -q 'slot 4 unlit: vertcol_simple2d' "$TMPROOT/techset_2d.txt"
"./$BUILD_DIR/linker_pc" --inspect-techset "$ROOT" default > "$TMPROOT/techset_default.txt"
grep -q 'populated slots: 20' "$TMPROOT/techset_default.txt"
grep -q 'slot 28 solid wireframe: wireframe_solid' "$TMPROOT/techset_default.txt"
"./$BUILD_DIR/linker_pc" --inspect-technique "$ROOT" textured_simple > "$TMPROOT/technique_textured_simple.txt"
grep -q 'raw technique textured_simple' "$TMPROOT/technique_textured_simple.txt"
grep -q 'passes: 1' "$TMPROOT/technique_textured_simple.txt"
grep -q 'stateMap: default' "$TMPROOT/technique_textured_simple.txt"
grep -q 'vertexShader: 1.1 textured_simple.hlsl' "$TMPROOT/technique_textured_simple.txt"
grep -q 'vertex args: 0' "$TMPROOT/technique_textured_simple.txt"
grep -q 'pixel args: 1' "$TMPROOT/technique_textured_simple.txt"
grep -q 'resolved shader arg assignments: 1' "$TMPROOT/technique_textured_simple.txt"
grep -q 'pass arg buckets: perPrim 0, perObj 0, stable 1, customSamplerFlags 0x0' "$TMPROOT/technique_textured_simple.txt"
grep -q 'vertex shader cache: vs 1.1 textured_simple.hlsl hash .* -> vs_1_1_' "$TMPROOT/technique_textured_simple.txt"
grep -q 'vertex routing streams: 2' "$TMPROOT/technique_textured_simple.txt"
grep -q 'source 2 -> resource 4 (code.texcoord\[0\] -> vertex.texcoord\[0\])' "$TMPROOT/technique_textured_simple.txt"
grep -q 'pixel shader cache: ps 1.1 textured_simple.hlsl hash .* -> ps_1_1_' "$TMPROOT/technique_textured_simple.txt"
"./$BUILD_DIR/linker_pc" --inspect-technique "$ROOT" vertcol_mul_fog_dtex > "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
grep -q 'raw technique vertcol_mul_fog_dtex' "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
grep -q 'passes: 2' "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
grep -q 'pass 0: stateMap default' "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
grep -q 'pass 1: stateMap multiply_fog' "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
grep -q 'vertex routing streams: 3' "$TMPROOT/technique_vertcol_mul_fog_dtex.txt"
"./$BUILD_DIR/linker_pc" --inspect-shaderbin "$ROOT" vs 1.1 textured_simple.hlsl > "$TMPROOT/shaderbin_textured_simple_vs.txt"
grep -q 'target: vs_1_1' "$TMPROOT/shaderbin_textured_simple_vs.txt"
grep -q 'program bytes: 296' "$TMPROOT/shaderbin_textured_simple_vs.txt"
grep -q 'uniform rows: 4' "$TMPROOT/shaderbin_textured_simple_vs.txt"
grep -q 'worldViewProjectionMatrix' "$TMPROOT/shaderbin_textured_simple_vs.txt"
"./$BUILD_DIR/linker_pc" --inspect-shaderbin "$ROOT" ps 1.1 textured_simple.hlsl > "$TMPROOT/shaderbin_textured_simple_ps.txt"
grep -q 'target: ps_1_1' "$TMPROOT/shaderbin_textured_simple_ps.txt"
grep -q 'program bytes: 176' "$TMPROOT/shaderbin_textured_simple_ps.txt"
grep -q 'uniform rows: 1' "$TMPROOT/shaderbin_textured_simple_ps.txt"
grep -q 'colorMapSampler' "$TMPROOT/shaderbin_textured_simple_ps.txt"
"./$BUILD_DIR/linker_pc" --validate-techniques "$ROOT" > "$TMPROOT/techniques.txt"
grep -q 'raw/techniques checked: 7798, failed: 0' "$TMPROOT/techniques.txt"
grep -q 'missing statemaps: 0' "$TMPROOT/techniques.txt"
grep -q 'missing shader declarations: 0' "$TMPROOT/techniques.txt"
grep -q 'technique passes: 7800' "$TMPROOT/techniques.txt"
grep -q 'multi-pass techniques: 2' "$TMPROOT/techniques.txt"
grep -q 'resolved vertex shader programs: 7782' "$TMPROOT/techniques.txt"
grep -q 'resolved pixel shader programs: 7782' "$TMPROOT/techniques.txt"
grep -q 'unique vertex shader programs: 1259' "$TMPROOT/techniques.txt"
grep -q 'vertex arg assignments: 479' "$TMPROOT/techniques.txt"
grep -q 'unique pixel shader programs: 6384' "$TMPROOT/techniques.txt"
grep -q 'resolved shader arg assignments: 48992' "$TMPROOT/techniques.txt"
grep -q 'ignored shader arg assignments: 0' "$TMPROOT/techniques.txt"
grep -q 'unsupported shader arg assignments: 74' "$TMPROOT/techniques.txt"
grep -q 'material pass arg buckets: perPrim 0, perObj 26, stable 48966, custom-sampler passes 0' "$TMPROOT/techniques.txt"
grep -q 'vertex decl assignments: 40525' "$TMPROOT/techniques.txt"
grep -q 'unique vertex declarations: 25' "$TMPROOT/techniques.txt"
grep -q 'vertex declarations with optional sources: 4332' "$TMPROOT/techniques.txt"
"./$BUILD_DIR/linker_pc" --validate-shaderbin "$ROOT" > "$TMPROOT/shaderbin.txt"
grep -q 'raw/shader_bin bytecode files: 10038, failed: 0' "$TMPROOT/shaderbin.txt"
grep -q 'shader_names vertex entries: 1275' "$TMPROOT/shaderbin.txt"
grep -q 'shader_names pixel entries: 6384' "$TMPROOT/shaderbin.txt"
grep -q 'unmatched bytecode files: 2' "$TMPROOT/shaderbin.txt"
grep -q 'technique vertex refs: 7800' "$TMPROOT/shaderbin.txt"
grep -q 'technique pixel refs: 7800' "$TMPROOT/shaderbin.txt"
grep -q 'resolved technique vertex bytecode refs: 7782' "$TMPROOT/shaderbin.txt"
grep -q 'resolved technique pixel bytecode refs: 7782' "$TMPROOT/shaderbin.txt"
grep -q 'missing technique pixel name refs: 18' "$TMPROOT/shaderbin.txt"
grep -q 'missing technique vertex bytecode refs: 18' "$TMPROOT/shaderbin.txt"
"./$BUILD_DIR/linker_pc" --validate-techsets "$ROOT" > "$TMPROOT/techsets.txt"
grep -q 'raw/techsets checked: 5096, failed: 0' "$TMPROOT/techsets.txt"
grep -q 'missing technique refs: 0' "$TMPROOT/techsets.txt"
echo "raw techset and technique parsers validated against supplied technique corpus"

TECHSETROOT="$TMPROOT/techset_source"
mkdir -p "$TECHSETROOT/zone_source" "$TECHSETROOT/raw/techsets" "$TECHSETROOT/raw/techniques" "$TECHSETROOT/raw/statemaps" "$TECHSETROOT/raw" "$TECHSETROOT/zone/english"
printf 'techset,2d
techset,default
' > "$TECHSETROOT/zone_source/techset_only.csv"
cp "$ROOT/raw/techsets/2d.techset" "$TECHSETROOT/raw/techsets/2d.techset"
cp "$ROOT/raw/techsets/default.techset" "$TECHSETROOT/raw/techsets/default.techset"
cp -a "$ROOT/raw/techniques/." "$TECHSETROOT/raw/techniques/"
cp -a "$ROOT/raw/statemaps/." "$TECHSETROOT/raw/statemaps/"
ln -s "$ROOT/raw/shader_bin" "$TECHSETROOT/raw/shader_bin"
"./$BUILD_DIR/linker_pc" --build-source "$TECHSETROOT" techset_only "$TECHSETROOT/zone/english/techset_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$TECHSETROOT/zone/english/techset_only.ff" > "$TMPROOT/techset_only.info.txt"
grep -q '5 techset.*2' "$TMPROOT/techset_only.info.txt"
python3 - "$TECHSETROOT/zone/english/techset_only.ff" <<'PYFF'
import pathlib, sys, zlib
ff = pathlib.Path(sys.argv[1]).read_bytes()
payload = zlib.decompress(ff[12:])
for token in (b'vertcol_simple2d', b'textured_simple', b'wireframe_solid', b'wireframe_shaded',
              b'vertcol_simple.hlsl', b'textured_simple.hlsl', b'vertcol_untextured.hlsl', b'vertcol_shaded.hlsl'):
    if token not in payload:
        raise SystemExit(f'missing emitted technique/shader name {token.decode()}')
if payload.count(b'.hlsl') < 8:
    raise SystemExit('expected inline shader names in source-built techniques')
if payload.count(b'D3DX9 Shader Compiler') < 8:
    raise SystemExit('expected inline compiled shader bytecode in source-built techniques')
arg_pass_marker = bytes([255] * 12 + [0, 0, 1, 0] + [255] * 4)
if payload.count(arg_pass_marker) < 20:
    raise SystemExit('expected inline MaterialPass records with one stable shader-argument array')
color_map_arg = (2).to_bytes(2, 'little') + (0).to_bytes(2, 'little') + bytes.fromhex('4110aba0')
if payload.count(color_map_arg) < 20:
    raise SystemExit('expected inline material-sampler shader arguments for colorMap')
# MaterialVertexDeclaration: streamCount, flags, padding, then source/dest routing pairs.
textured_simple_decl = bytes([2, 0, 0, 0, 0, 0, 2, 4]) + bytes(92)
vertcol_simple_decl = bytes([3, 0, 0, 0, 0, 0, 1, 2, 2, 4]) + bytes(90)
if textured_simple_decl not in payload:
    raise SystemExit('expected inline textured_simple vertex declaration routing')
if vertcol_simple_decl not in payload:
    raise SystemExit('expected inline vertcol_simple vertex declaration routing')
PYFF
# Also verify a two-pass source technique serializes both pass records and both shader pairs.
TECHSETMULTIROOT="$TMPROOT/techset_multipass_source"
mkdir -p "$TECHSETMULTIROOT/zone_source" "$TECHSETMULTIROOT/raw/techsets" "$TECHSETMULTIROOT/raw/techniques" "$TECHSETMULTIROOT/raw/statemaps" "$TECHSETMULTIROOT/raw" "$TECHSETMULTIROOT/zone/english"
printf 'techset,multipass_probe
' > "$TECHSETMULTIROOT/zone_source/techset_multipass.csv"
printf '"unlit":
	vertcol_mul_fog_dtex;
' > "$TECHSETMULTIROOT/raw/techsets/multipass_probe.techset"
cp "$ROOT/raw/techniques/vertcol_mul_fog_dtex.tech" "$TECHSETMULTIROOT/raw/techniques/vertcol_mul_fog_dtex.tech"
cp -a "$ROOT/raw/statemaps/." "$TECHSETMULTIROOT/raw/statemaps/"
ln -s "$ROOT/raw/shader_bin" "$TECHSETMULTIROOT/raw/shader_bin"
"./$BUILD_DIR/linker_pc" --build-source "$TECHSETMULTIROOT" techset_multipass "$TECHSETMULTIROOT/zone/english/techset_multipass.ff" --verify
python3 - "$TECHSETMULTIROOT/zone/english/techset_multipass.ff" <<'PYMULTIFF'
import pathlib, sys, zlib
payload = zlib.decompress(pathlib.Path(sys.argv[1]).read_bytes()[12:])
for token in (b'vertcol_mul_fog_dtex', b'mul_dtex.hlsl', b'mul.hlsl', b'mul_fog_dtex.hlsl', b'mul_fog.hlsl'):
    if token not in payload:
        raise SystemExit(f'missing multipass emitted token {token!r}')
# MaterialTechnique header: name pointer -1, flags 0, passCount 2.
if bytes([255, 255, 255, 255, 0, 0, 2, 0]) not in payload:
    raise SystemExit('expected two-pass MaterialTechnique header')
arg_pass_marker = bytes([255] * 12 + [0, 0, 1, 0] + [255] * 4)
if payload.count(arg_pass_marker) < 2:
    raise SystemExit('expected at least two inline two-pass MaterialPass records with argument arrays')
PYMULTIFF
echo "techset source emission produced MaterialTechniqueSet assets with pass arrays, vertex-declaration, shader-argument, shader-name, and shader-bytecode records"


"./$BUILD_DIR/linker_pc" --inspect-font "$ROOT" fonts/normalfont > "$TMPROOT/font_normal.txt"
grep -q 'raw font fonts/normalFont' "$TMPROOT/font_normal.txt"
grep -q 'glyphCount: 191' "$TMPROOT/font_normal.txt"
grep -q 'material: fonts/gamefonts_pc' "$TMPROOT/font_normal.txt"
"./$BUILD_DIR/linker_pc" --validate-fonts "$ROOT" > "$TMPROOT/fonts.txt"
grep -q 'raw/fonts checked: 10, failed: 0' "$TMPROOT/fonts.txt"
grep -q 'skipped non-font records: 2' "$TMPROOT/fonts.txt"
echo "raw font parser validated against supplied load-object font corpus"

FONTROOT="$TMPROOT/font_source"
mkdir -p "$FONTROOT/zone_source" "$FONTROOT/raw/english/fonts" "$FONTROOT/raw/english/materials/fonts" "$FONTROOT/zone/english"
printf 'font,fonts/normalfont\nfont,fonts/boldfont\n' > "$FONTROOT/zone_source/font_only.csv"
cp "$ROOT/raw/english/fonts/normalFont" "$FONTROOT/raw/english/fonts/normalFont"
cp "$ROOT/raw/english/fonts/boldFont" "$FONTROOT/raw/english/fonts/boldFont"
cp "$ROOT/raw/english/materials/fonts/gamefonts_pc" "$FONTROOT/raw/english/materials/fonts/gamefonts_pc"
cp "$ROOT/raw/english/materials/fonts/gamefonts_pc_glow" "$FONTROOT/raw/english/materials/fonts/gamefonts_pc_glow"
"./$BUILD_DIR/linker_pc" --build-source "$FONTROOT" font_only "$FONTROOT/zone/english/font_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$FONTROOT/zone/english/font_only.ff" > "$TMPROOT/font_only.info.txt"
grep -q '19 font.*2' "$TMPROOT/font_only.info.txt"
grep -q '4 material.*2' "$TMPROOT/font_only.info.txt"
grep -q '5 techset.*1' "$TMPROOT/font_only.info.txt"
grep -q '6 image.*1' "$TMPROOT/font_only.info.txt"
echo "font source emission produced Font_s assets with glyph data and material dependencies"

PHYSPRESETROOT="$TMPROOT/physpreset_source"
mkdir -p "$PHYSPRESETROOT/zone_source" "$PHYSPRESETROOT/raw/physic" "$PHYSPRESETROOT/zone/english"
printf 'physpreset,bottle_plastic
physpreset,default
' > "$PHYSPRESETROOT/zone_source/physpreset_only.csv"
cp "$ROOT/raw/physic/bottle_plastic" "$PHYSPRESETROOT/raw/physic/bottle_plastic"
cp "$ROOT/raw/physic/default" "$PHYSPRESETROOT/raw/physic/default"
"./$BUILD_DIR/linker_pc" --build-source "$PHYSPRESETROOT" physpreset_only "$PHYSPRESETROOT/zone/english/physpreset_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$PHYSPRESETROOT/zone/english/physpreset_only.ff" > "$TMPROOT/physpreset_only.info.txt"
grep -q '1 physpreset.*2' "$TMPROOT/physpreset_only.info.txt"
echo "physpreset source emission produced PhysPreset assets from raw physic configstrings"

"./$BUILD_DIR/linker_pc" --validate-xanims "$ROOT" > "$TMPROOT/xanims.txt"
grep -q 'raw/xanim checked: 5258, failed: 0' "$TMPROOT/xanims.txt"
echo "raw xanim parser validated against supplied animation corpus"

"./$BUILD_DIR/linker_pc" --inspect-soundalias "$ROOT" common > "$TMPROOT/soundalias_common.txt"
grep -q 'entries: 9426' "$TMPROOT/soundalias_common.txt"
grep -q 'unique aliases: 2851' "$TMPROOT/soundalias_common.txt"
"./$BUILD_DIR/linker_pc" --validate-soundaliases "$ROOT" > "$TMPROOT/soundaliases.txt"
grep -q 'raw/soundaliases checked: 10, failed: 0' "$TMPROOT/soundaliases.txt"
grep -q 'total alias entries: 30332' "$TMPROOT/soundaliases.txt"
grep -q 'volume-mod entries: 26741' "$TMPROOT/soundaliases.txt"
grep -q 'master/slave totals: master=3427 slave=22273' "$TMPROOT/soundaliases.txt"
grep -q 'platform-excluded rows: 143' "$TMPROOT/soundaliases.txt"
echo "sound alias parser validated against supplied alias corpus including PC platform filtering, volume-mod, and master/slave metadata"

"./$BUILD_DIR/linker_pc" --inspect-wav "$ROOT" explosions/exp_car_close02.wav > "$TMPROOT/wav_exp_car.txt"
grep -q 'sample rate: 44100' "$TMPROOT/wav_exp_car.txt"
grep -q 'data bytes: 254832' "$TMPROOT/wav_exp_car.txt"
SNDROOT="$TMPROOT/loadedsound_source"
mkdir -p "$SNDROOT/zone_source" "$SNDROOT/raw/sound/explosions" "$SNDROOT/zone/english"
printf 'loadedsound,explosions/exp_car_close02.wav\n' > "$SNDROOT/zone_source/snd_only.csv"
cp "$ROOT/raw/sound/explosions/exp_car_close02.wav" "$SNDROOT/raw/sound/explosions/exp_car_close02.wav"
"./$BUILD_DIR/linker_pc" --build-source "$SNDROOT" snd_only "$SNDROOT/zone/english/snd_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$SNDROOT/zone/english/snd_only.ff" > "$TMPROOT/snd_only.info.txt"
grep -q '9 loadedsound' "$TMPROOT/snd_only.info.txt"
"./$BUILD_DIR/linker_pc" --validate-wavs "$ROOT" > "$TMPROOT/wavs.txt"
grep -q 'raw/sound WAV files checked: 116, failed: 0' "$TMPROOT/wavs.txt"
grep -q 'sample rates: .*\[44100:97\]' "$TMPROOT/wavs.txt"
echo "sound WAV parser and standalone LoadedSound source emission validated against supplied PCM corpus"

SNDALIASROOT="$TMPROOT/soundalias_source"
mkdir -p "$SNDALIASROOT/zone_source" "$SNDALIASROOT/raw/soundaliases" "$SNDALIASROOT/raw/sound/explosions" "$SNDALIASROOT/zone/english"
printf 'sound,unit_sound,mp_test,!all_mp\n' > "$SNDALIASROOT/zone_source/sound_alias_only.csv"
cat > "$SNDALIASROOT/raw/soundaliases/unit_sound.csv" <<'EOF_SOUNDALIAS'
name,sequence,file,vol_min,vol_max,pitch_min,pitch_max,dist_min,dist_max,channel,type,probability,loop,masterslave,loadspec,subtitle,secondaryaliasname,chainaliasname,startdelay,reverb,lfe percentage,center percentage,envelop_min,envelop_max,envelop percentage
unit_loaded,1,explosions/exp_car_close02.wav,0.5,0.75,0.9,1.1,10,1000,weapon,loaded,1,nonlooping,,mp_test,LOCALIZE_TEST,,,12,nowetlevel,0.1,0.2,1,2,0.5
unit_loaded,2,explosions/exp_car_close02.wav,0.4,0.6,1,1,20,900,weapon,loaded,0.5,looping,master,mp_test,,,,0,,0,0,0,0,0
unit_stream,1,streamed/path/unit_stream.wav,1,1,1,1,120,0,music,streamed,1,nonlooping,,mp_test,,,,0,,0,0,0,0,0
unit_excluded,1,explosions/exp_car_close02.wav,1,1,1,1,120,0,weapon,loaded,1,nonlooping,,other_map,,,,0,,0,0,0,0,0
EOF_SOUNDALIAS
cp "$ROOT/raw/sound/explosions/exp_car_close02.wav" "$SNDALIASROOT/raw/sound/explosions/exp_car_close02.wav"
"./$BUILD_DIR/linker_pc" --build-source "$SNDALIASROOT" sound_alias_only "$SNDALIASROOT/zone/english/sound_alias_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$SNDALIASROOT/zone/english/sound_alias_only.ff" > "$TMPROOT/sound_alias_only.info.txt"
grep -q '7 sound.*2' "$TMPROOT/sound_alias_only.info.txt"
echo "sound alias source emission produced snd_alias_list_t assets with loaded and streamed SoundFile payloads"
SNDPLATFORMROOT="$TMPROOT/soundalias_platform_source"
mkdir -p "$SNDPLATFORMROOT/zone_source" "$SNDPLATFORMROOT/raw/soundaliases" "$SNDPLATFORMROOT/raw/sound/explosions" "$SNDPLATFORMROOT/zone/english"
printf 'sound,unit_sound,mp_test,!all_mp\n' > "$SNDPLATFORMROOT/zone_source/sound_alias_platform.csv"
cat > "$SNDPLATFORMROOT/raw/soundaliases/unit_sound.csv" <<'EOF_SOUNDPLATFORM'
name,sequence,file,platform,vol_min,vol_max,pitch_min,pitch_max,dist_min,dist_max,channel,type,loop,loadspec,vol_mod,masterslave,reverb,probability,lfe percentage,center percentage,startdelay,envelop_min,envelop_max,envelop percentage,volumefalloffcurve,speakermap
active_alias,1,explosions/exp_car_close02.wav,,0.5,0.5,1,1,120,600,auto,loaded,,mp_test,,master,,1,0,0,0,0,0,0,,
excluded_alias,1,explosions/exp_car_close02.wav,!PC,0.5,0.5,1,1,120,600,auto,loaded,,mp_test,,master,,1,0,0,0,0,0,0,,
EOF_SOUNDPLATFORM
cp "$ROOT/raw/sound/explosions/exp_car_close02.wav" "$SNDPLATFORMROOT/raw/sound/explosions/exp_car_close02.wav"
"./$BUILD_DIR/linker_pc" --build-source "$SNDPLATFORMROOT" sound_alias_platform "$SNDPLATFORMROOT/zone/english/sound_alias_platform.ff" --verify
python3 - "$SNDPLATFORMROOT/zone/english/sound_alias_platform.ff" <<'PY_SOUND_PLATFORM'
import sys, zlib
payload = zlib.decompress(open(sys.argv[1], 'rb').read()[12:])
active = payload.count(b'active_alias\0')
excluded = payload.count(b'excluded_alias\0')
print(f'sound alias platform regression active={active} excluded={excluded}')
if active < 1 or excluded != 0:
    raise SystemExit('sound alias PC platform filter regression failed')
PY_SOUND_PLATFORM
echo "sound alias source emission filters platform-excluded !PC rows"

SNDVOLMODROOT="$TMPROOT/soundalias_volmod_source"
mkdir -p "$SNDVOLMODROOT/zone_source" "$SNDVOLMODROOT/raw/soundaliases" "$SNDVOLMODROOT/raw/sound/explosions" "$SNDVOLMODROOT/zone/english"
printf 'sound,unit_sound,mp_test,!all_mp\n' > "$SNDVOLMODROOT/zone_source/sound_alias_volmod.csv"
cat > "$SNDVOLMODROOT/raw/soundaliases/volumemodgroups.def" <<'EOF_VOLMOD'
volumemodgroups
quiet 0.5
loud 1.5
EOF_VOLMOD
cat > "$SNDVOLMODROOT/raw/soundaliases/unit_sound.csv" <<'EOF_VOLMODALIAS'
name,sequence,file,vol_min,vol_max,vol_mod,pitch_min,pitch_max,dist_min,dist_max,channel,type,probability,loop,masterslave,loadspec,subtitle,secondaryaliasname,chainaliasname,startdelay,reverb,lfe percentage,center percentage,envelop_min,envelop_max,envelop percentage
unit_volmod,1,explosions/exp_car_close02.wav,0.6,1.0,quiet,1,1,10,1000,weapon,loaded,1,nonlooping,0.25,mp_test,,,,0,nowetlevel,0,0,0,0,0
unit_master,1,explosions/exp_car_close02.wav,1,1,loud,1,1,10,1000,weapon,loaded,1,looping,master,mp_test,,,,0,nowetlevel,0,0,0,0,0
EOF_VOLMODALIAS
cp "$ROOT/raw/sound/explosions/exp_car_close02.wav" "$SNDVOLMODROOT/raw/sound/explosions/exp_car_close02.wav"
"./$BUILD_DIR/linker_pc" --build-source "$SNDVOLMODROOT" sound_alias_volmod "$SNDVOLMODROOT/zone/english/sound_alias_volmod.ff" --verify
python3 - "$SNDVOLMODROOT/zone/english/sound_alias_volmod.ff" <<'PY_SOUND_VOLMOD'
import struct
import sys
import zlib
from pathlib import Path
data = zlib.decompress(Path(sys.argv[1]).read_bytes()[12:])
needle = struct.pack('<ffffff', 0.3, 0.5, 1.0, 1.0, 10.0, 1000.0)
pos = data.find(needle)
if pos < 24:
    raise SystemExit('scaled sound-alias volume row not found')
row = pos - 24
flags = struct.unpack_from('<I', data, row + 48)[0]
slave = struct.unpack_from('<f', data, row + 52)[0]
if not (flags & 0x04):
    raise SystemExit('slave masterslave flag was not serialized')
if abs(slave - 0.25) > 1e-6:
    raise SystemExit('slave percentage was not serialized')
found_master = False
for off in range(0, len(data) - 92):
    if struct.unpack_from('<I', data, off + 48)[0] & 0x02:
        vals = struct.unpack_from('<ffffff', data, off + 24)
        if vals == (1.0, 1.0, 1.0, 1.0, 10.0, 1000.0):
            found_master = True
            break
if not found_master:
    raise SystemExit('master masterslave flag was not serialized')
print('SoundAlias volume-mod and master/slave regression passed')
PY_SOUND_VOLMOD
echo "sound alias source emission applied volume-mod scaling and master/slave flags"

SNDCURVEROOT="$TMPROOT/sndcurve_source"
mkdir -p "$SNDCURVEROOT/zone_source" "$SNDCURVEROOT/raw/soundaliases" "$SNDCURVEROOT/raw/sound/explosions" "$SNDCURVEROOT/zone/english"
printf 'sndcurve,weapon1\nsound,unit_sound,mp_test,!all_mp\n' > "$SNDCURVEROOT/zone_source/sndcurve_sound_alias.csv"
cp "$ROOT/raw/soundaliases/weapon1.vfcurve" "$SNDCURVEROOT/raw/soundaliases/weapon1.vfcurve"
cp "$ROOT/raw/soundaliases/radio.spkrmap" "$SNDCURVEROOT/raw/soundaliases/radio.spkrmap"
cp "$ROOT/raw/sound/explosions/exp_car_close02.wav" "$SNDCURVEROOT/raw/sound/explosions/exp_car_close02.wav"
cat > "$SNDCURVEROOT/raw/soundaliases/unit_sound.csv" <<'EOF_SNDCURVEALIAS'
name,sequence,file,vol_min,vol_max,pitch_min,pitch_max,dist_min,dist_max,channel,type,probability,loop,masterslave,loadspec,subtitle,secondaryaliasname,chainaliasname,volumefalloffcurve,startdelay,speakermap,reverb,lfe percentage,center percentage,envelop_min,envelop_max,envelop percentage
unit_curve_loaded,1,explosions/exp_car_close02.wav,0.5,0.75,0.9,1.1,10,1000,weapon,loaded,1,nonlooping,,mp_test,LOCALIZE_TEST,,,weapon1,12,radio,nowetlevel,0.1,0.2,1,2,0.5
EOF_SNDCURVEALIAS
"./$BUILD_DIR/linker_pc" --build-source "$SNDCURVEROOT" sndcurve_sound_alias "$SNDCURVEROOT/zone/english/sndcurve_sound_alias.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$SNDCURVEROOT/zone/english/sndcurve_sound_alias.ff" > "$TMPROOT/sndcurve_sound_alias.info.txt"
grep -q '7 sound.*1' "$TMPROOT/sndcurve_sound_alias.info.txt"
grep -q '8 sndcurve.*1' "$TMPROOT/sndcurve_sound_alias.info.txt"
echo "sndcurve source asset emission and sound-alias curve/speaker-map embedding validated"


"./$BUILD_DIR/linker_pc" --inspect-fx "$ROOT" explosions/large_vehicle_explosion > "$TMPROOT/fx_large_vehicle.txt"
grep -q 'version: 2' "$TMPROOT/fx_large_vehicle.txt"
grep -q 'elements: 10' "$TMPROOT/fx_large_vehicle.txt"
grep -q 'material refs:.*gfx_fire_ball_atlas' "$TMPROOT/fx_large_vehicle.txt"
grep -q 'emitted sample rows: velocity=' "$TMPROOT/fx_large_vehicle.txt"
"./$BUILD_DIR/linker_pc" --validate-fx "$ROOT" > "$TMPROOT/fx.txt"
grep -q 'raw/fx checked: 1010, failed: 0' "$TMPROOT/fx.txt"
grep -q 'total FX elements: 4711' "$TMPROOT/fx.txt"
grep -q 'runtime looping elems: 1818' "$TMPROOT/fx.txt"
grep -q 'runtime one-shot elems: 2893' "$TMPROOT/fx.txt"
grep -q 'total visual refs: 4907' "$TMPROOT/fx.txt"
grep -q 'trail defs: 22' "$TMPROOT/fx.txt"
grep -q 'runtime trail defs: 19' "$TMPROOT/fx.txt"
grep -q 'trail runtime verts: 216' "$TMPROOT/fx.txt"
grep -q 'trail runtime indices: 216' "$TMPROOT/fx.txt"
grep -q 'graph blocks: 56532' "$TMPROOT/fx.txt"
grep -q 'velocity graph blocks: 28266' "$TMPROOT/fx.txt"
grep -q 'visual graph blocks: 28266' "$TMPROOT/fx.txt"
grep -q 'velocity sample rows:' "$TMPROOT/fx.txt"
grep -q 'visual sample rows:' "$TMPROOT/fx.txt"
grep -q 'elem type histogram: billboardSprite=2652' "$TMPROOT/fx.txt"
"./$BUILD_DIR/linker_pc" --inspect-impactfx "$ROOT" iw_impacts.csv > "$TMPROOT/impactfx.txt"
grep -q 'entries: 380' "$TMPROOT/impactfx.txt"
grep -q 'fx refs: 105' "$TMPROOT/impactfx.txt"
"./$BUILD_DIR/linker_pc" --validate-impactfx "$ROOT" > "$TMPROOT/impactfx_all.txt"
grep -q 'raw/fx impact tables checked: 4, failed: 0' "$TMPROOT/impactfx_all.txt"
grep -q 'unique fx refs: 111' "$TMPROOT/impactfx_all.txt"
echo "FX and impact-FX parsers validated against supplied source corpus"

FXROOT="$TMPROOT/fx_source"
mkdir -p "$FXROOT/zone_source" "$FXROOT/raw/fx/explosions" "$FXROOT/raw/materials" "$FXROOT/zone/english"
printf 'fx,explosions/large_vehicle_explosion\n' > "$FXROOT/zone_source/fx_only.csv"
cp "$ROOT/raw/fx/explosions/large_vehicle_explosion.efx" "$FXROOT/raw/fx/explosions/large_vehicle_explosion.efx"
for m in gfx_crater_blacktop gfx_dark_smoke_atlas_bg gfx_dirt_splash_inside gfx_smk_white_atlas gfx_explosion_flash_atlas gfx_fire_ball_atlas; do
  cp "$ROOT/raw/materials/$m" "$FXROOT/raw/materials/$m"
done
"./$BUILD_DIR/linker_pc" --build-source "$FXROOT" fx_only "$FXROOT/zone/english/fx_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$FXROOT/zone/english/fx_only.ff" > "$TMPROOT/fx_only.info.txt"
grep -q '25 fx.*1' "$TMPROOT/fx_only.info.txt"
grep -q '4 material.*7' "$TMPROOT/fx_only.info.txt"
grep -q '5 techset.*5' "$TMPROOT/fx_only.info.txt"
grep -q '6 image.*7' "$TMPROOT/fx_only.info.txt"
python3 - "$FXROOT/zone/english/fx_only.ff" <<'PY_FX_ELEMDEF'
import struct
import sys
import zlib
from collections import Counter
raw = zlib.decompress(open(sys.argv[1], 'rb').read()[12:])
hits = []
for off in range(0, max(0, len(raw) - 32)):
    name, flags, total, life, looping, oneshot, emission, elem_ptr = struct.unpack_from('<8I', raw, off)
    if name == 0xffffffff and elem_ptr == 0xffffffff and total > 32 and looping == 7 and oneshot == 3 and emission == 0:
        hits.append((off, total, looping, oneshot, emission))
if not hits:
    raise SystemExit('source-built FX elemDef array was not found')
rows = []
for off in range(0, max(0, len(raw) - 252 * 10)):
    types = [raw[off + i * 252 + 176] for i in range(10)]
    if Counter(types) != Counter({0: 8, 2: 1, 9: 1}):
        continue
    vel = [raw[off + i * 252 + 178] for i in range(10)]
    vis = [raw[off + i * 252 + 179] for i in range(10)]
    if not all(v > 0 for v in vel) or not all(v > 0 for v in vis):
        continue
    if not all(struct.unpack_from('<I', raw, off + i * 252 + 180)[0] == 0xffffffff for i in range(10)):
        continue
    if not all(struct.unpack_from('<I', raw, off + i * 252 + 184)[0] == 0xffffffff for i in range(10)):
        continue
    rows.append((off, types, sum(v + 1 for v in vel), sum(v + 1 for v in vis)))
    break
if not rows:
    raise SystemExit('source-built FX sampled velocity/visual row pointers were not found')
print('source-built FX emitted inline elemDef array and sampled rows:', hits[0], rows[0])
PY_FX_ELEMDEF
echo "FX source emission produced sampled velocity/visual-state payloads with material-derived dependencies"

FXTRAILROOT="$TMPROOT/fx_trail_source"
mkdir -p "$FXTRAILROOT/zone_source" "$FXTRAILROOT/raw/fx/smoke" "$FXTRAILROOT/raw/materials" "$FXTRAILROOT/zone/english"
printf 'fx,smoke/smoke_geotrail_rpg\n' > "$FXTRAILROOT/zone_source/fx_trail.csv"
cp "$ROOT/raw/fx/smoke/smoke_geotrail_rpg.efx" "$FXTRAILROOT/raw/fx/smoke/smoke_geotrail_rpg.efx"
for m in gfx_smoke_trail02_godray gfx_fire_patch_pm gfx_spotlight_lensflare_z80 gfx_smk_white_atlas; do
  cp "$ROOT/raw/materials/$m" "$FXTRAILROOT/raw/materials/$m"
done
"./$BUILD_DIR/linker_pc" --build-source "$FXTRAILROOT" fx_trail "$FXTRAILROOT/zone/english/fx_trail.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$FXTRAILROOT/zone/english/fx_trail.ff" > "$TMPROOT/fx_trail.info.txt"
grep -q '25 fx.*1' "$TMPROOT/fx_trail.info.txt"
python3 - "$FXTRAILROOT/zone/english/fx_trail.ff" <<'PY_FX_TRAILDEF'
import struct
import sys
import zlib
raw = zlib.decompress(open(sys.argv[1], 'rb').read()[12:])
headers = []
for off in range(0, max(0, len(raw) - 32)):
    name, flags, total, life, looping, oneshot, emission, elem_ptr = struct.unpack_from('<8I', raw, off)
    if name == 0xffffffff and elem_ptr == 0xffffffff and total > 32 and looping == 7 and oneshot == 0 and emission == 0:
        headers.append((off, total, life))
if not headers:
    raise SystemExit('source-built FX trail header was not found')
elem_rows = []
for off in range(0, max(0, len(raw) - 252 * 7)):
    if raw[off + 176] == 3 and raw[off + 178] > 0 and raw[off + 179] > 0:
        vel_ptr = struct.unpack_from('<I', raw, off + 180)[0]
        vis_ptr = struct.unpack_from('<I', raw, off + 184)[0]
        trail_ptr = struct.unpack_from('<I', raw, off + 244)[0]
        if vel_ptr == 0xffffffff and vis_ptr == 0xffffffff and trail_ptr == 0xffffffff:
            elem_rows.append((off, raw[off + 178], raw[off + 179]))
if not elem_rows:
    raise SystemExit('source-built FX trail elem row with sampled curves was not found')
trail_defs = []
for off in range(0, max(0, len(raw) - 28)):
    scroll, repeat, split, vert_count, vert_ptr, ind_count, ind_ptr = struct.unpack_from('<7I', raw, off)
    if scroll == 0xfffe7960 and repeat == 128 and split == 100 and vert_count == 16 and ind_count == 16 and vert_ptr == 0xffffffff and ind_ptr == 0xffffffff:
        trail_defs.append(off)
if not trail_defs:
    raise SystemExit('source-built runtime FxTrailDef payload was not found')
print('source-built FX emitted sampled row and trailDef:', elem_rows[0], trail_defs[0])
PY_FX_TRAILDEF
echo "FX source emission produced sampled curve payloads and runtime FxTrailDef data"

IMPACTROOT="$TMPROOT/impactfx_source"
mkdir -p "$IMPACTROOT/zone_source" "$IMPACTROOT/raw/fx" "$IMPACTROOT/zone/english"
printf 'impactfx,void\n' > "$IMPACTROOT/zone_source/impact_only.csv"
cp "$ROOT/raw/fx/iw_impacts.csv" "$IMPACTROOT/raw/fx/iw_impacts.csv"
"./$BUILD_DIR/linker_pc" --build-source "$IMPACTROOT" impact_only "$IMPACTROOT/zone/english/impact_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$IMPACTROOT/zone/english/impact_only.ff" > "$TMPROOT/impact_only.info.txt"
grep -q '25 fx.*105' "$TMPROOT/impact_only.info.txt"
grep -q '26 impactfx.*1' "$TMPROOT/impact_only.info.txt"
echo "impact-FX source emission produced FxImpactTable assets with aliased FX handles"

"./$BUILD_DIR/linker_pc" --inspect-menufile "$ROOT" ui_mp/main.menu > "$TMPROOT/menu_main.txt"
grep -q 'menuDef blocks: 4' "$TMPROOT/menu_main.txt"
grep -q 'menu names: .*\[main\]' "$TMPROOT/menu_main.txt"
grep -q 'parsed menuDef blocks: 4' "$TMPROOT/menu_main.txt"
grep -q 'parsed itemDef blocks: 2' "$TMPROOT/menu_main.txt"
"./$BUILD_DIR/linker_pc" --inspect-menufile "$ROOT" ui_mp/cdkey.menu > "$TMPROOT/menu_cdkey.txt"
grep -q 'menu names: .*\[cdkey_menu\]' "$TMPROOT/menu_cdkey.txt"
grep -q 'parsed itemDef blocks: 3' "$TMPROOT/menu_cdkey.txt"
"./$BUILD_DIR/linker_pc" --inspect-menufile "$ROOT" ui_mp/menus.txt > "$TMPROOT/menu_list.txt"
grep -q 'loadMenu refs: 43' "$TMPROOT/menu_list.txt"
"./$BUILD_DIR/linker_pc" --validate-menufiles "$ROOT" > "$TMPROOT/menufiles.txt"
grep -q 'raw/ui_mp menu-like files checked: 148, failed: 0' "$TMPROOT/menufiles.txt"
grep -q 'total menuDef blocks: 185' "$TMPROOT/menufiles.txt"
grep -q 'parsed menuDef blocks: 185' "$TMPROOT/menufiles.txt"
grep -q 'parsed itemDef blocks: 502' "$TMPROOT/menufiles.txt"
echo "UI menufile parser validated against supplied menu corpus"

MENUROOT="$TMPROOT/menufile_source"
mkdir -p "$MENUROOT/zone_source" "$MENUROOT/raw/materials" "$MENUROOT/raw/english/localizedstrings" "$MENUROOT/zone/english"
printf 'menufile,ui_mp/main.menu\n' > "$MENUROOT/zone_source/menu_only.csv"
cp -a "$ROOT/raw/ui" "$MENUROOT/raw/ui"
cp -a "$ROOT/raw/ui_mp" "$MENUROOT/raw/ui_mp"
cp "$ROOT/raw/english/localizedstrings/menu.str" "$MENUROOT/raw/english/localizedstrings/menu.str"
cp "$ROOT/raw/english/localizedstrings/mpui.str" "$MENUROOT/raw/english/localizedstrings/mpui.str"
cp "$ROOT/raw/materials/logo_cod2" "$MENUROOT/raw/materials/logo_cod2"
"./$BUILD_DIR/linker_pc" --build-source "$MENUROOT" menu_only "$MENUROOT/zone/english/menu_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$MENUROOT/zone/english/menu_only.ff" > "$TMPROOT/menu_only.info.txt"
grep -q '20 menulist.*1' "$TMPROOT/menu_only.info.txt"
grep -q '21 menu.*2' "$TMPROOT/menu_only.info.txt"
grep -q '4 material.*1' "$TMPROOT/menu_only.info.txt"
grep -q '5 techset.*1' "$TMPROOT/menu_only.info.txt"
grep -q '6 image.*1' "$TMPROOT/menu_only.info.txt"
grep -q '22 localize.*15' "$TMPROOT/menu_only.info.txt"
python3 - "$MENUROOT/zone/english/menu_only.ff" <<'PYSCAN' > "$TMPROOT/menu_only.scan.txt"
import struct, sys, zlib
ff = open(sys.argv[1], 'rb').read()
data = zlib.decompress(ff[12:])
hits = []
for off in range(0, max(0, len(data) - 284)):
    if struct.unpack_from('<I', data, off)[0] == 0xffffffff and struct.unpack_from('<I', data, off + 164)[0] == 2 and struct.unpack_from('<I', data, off + 280)[0] == 0xffffffff:
        hits.append(off)
print('inline menuDef itemCount=2 hits:', len(hits))
if not hits:
    raise SystemExit(1)
PYSCAN
grep -q 'inline menuDef itemCount=2 hits: 1' "$TMPROOT/menu_only.scan.txt"
echo "menufile source emission produced MenuList and concrete menu item arrays with material and localize dependencies"

MENULISTROOT="$TMPROOT/menufile_recursive_source"
mkdir -p "$MENULISTROOT/zone_source" "$MENULISTROOT/zone/english"
ln -s "$ROOT/raw" "$MENULISTROOT/raw"
printf 'menufile,ui_mp/menus.txt\n' > "$MENULISTROOT/zone_source/menus_recursive.csv"
"./$BUILD_DIR/linker_pc" --build-source "$MENULISTROOT" menus_recursive "$MENULISTROOT/zone/english/menus_recursive.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$MENULISTROOT/zone/english/menus_recursive.ff" > "$TMPROOT/menus_recursive.info.txt"
grep -q '20 menulist.*1' "$TMPROOT/menus_recursive.info.txt"
grep -q '21 menu.*32' "$TMPROOT/menus_recursive.info.txt"
grep -q '22 localize.*320' "$TMPROOT/menus_recursive.info.txt"
grep -q '4 material.*8' "$TMPROOT/menus_recursive.info.txt"
grep -q '6 image.*7' "$TMPROOT/menus_recursive.info.txt"
echo "recursive menufile source emission expanded loadMenu references with menu, localize, and material dependencies"


MPTYPEROOT="$TMPROOT/mptype_source"
mkdir -p "$MPTYPEROOT/zone_source" "$MPTYPEROOT/raw/mptype" "$MPTYPEROOT/raw/character" "$MPTYPEROOT/raw/xmodel" "$MPTYPEROOT/raw/xmodelparts" "$MPTYPEROOT/raw/materials" "$MPTYPEROOT/zone/english"
printf 'mptype,mptype_ally_rifleman
' > "$MPTYPEROOT/zone_source/mptype_only.csv"
cp "$ROOT/raw/mptype/mptype_ally_rifleman.csv" "$MPTYPEROOT/raw/mptype/mptype_ally_rifleman.csv"
cp "$ROOT/raw/mptype/mptype_ally_rifleman.gsc" "$MPTYPEROOT/raw/mptype/mptype_ally_rifleman.gsc"
cp "$ROOT/raw/character/character_mp_usmc_assault.csv" "$MPTYPEROOT/raw/character/character_mp_usmc_assault.csv"
cp "$ROOT/raw/character/character_mp_usmc_assault.gsc" "$MPTYPEROOT/raw/character/character_mp_usmc_assault.gsc"
cp "$ROOT/raw/xmodel/viewmodel_base_viewhands" "$MPTYPEROOT/raw/xmodel/viewmodel_base_viewhands"
cp "$ROOT/raw/xmodelparts/viewhands_usmc3" "$MPTYPEROOT/raw/xmodelparts/viewhands_usmc3"
cp "$ROOT/raw/materials/mtl_marine_glove" "$MPTYPEROOT/raw/materials/mtl_marine_glove"
cp "$ROOT/raw/materials/mtl_marine_glovesleeve" "$MPTYPEROOT/raw/materials/mtl_marine_glovesleeve"
"./$BUILD_DIR/linker_pc" --build-source "$MPTYPEROOT" mptype_only "$MPTYPEROOT/zone/english/mptype_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$MPTYPEROOT/zone/english/mptype_only.ff" > "$TMPROOT/mptype_only.info.txt"
grep -q '28 mptype.*1' "$TMPROOT/mptype_only.info.txt"
grep -q '29 character.*1' "$TMPROOT/mptype_only.info.txt"
grep -q '31 rawfile.*2' "$TMPROOT/mptype_only.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/mptype_only.info.txt"
grep -q '4 material.*2' "$TMPROOT/mptype_only.info.txt"
echo "mptype source emission produced MpType and Character assets with rawfile and xmodel dependency assets"

XMODELALIASROOT="$TMPROOT/xmodelalias_source"
mkdir -p "$XMODELALIASROOT/zone_source" "$XMODELALIASROOT/raw/character" "$XMODELALIASROOT/raw/xmodelalias" "$XMODELALIASROOT/zone/english"
printf 'character,character_sp_arab_regular
' > "$XMODELALIASROOT/zone_source/character_alias.csv"
cp "$ROOT/raw/character/character_sp_arab_regular.csv" "$XMODELALIASROOT/raw/character/character_sp_arab_regular.csv"
cp "$ROOT/raw/character/character_sp_arab_regular.gsc" "$XMODELALIASROOT/raw/character/character_sp_arab_regular.gsc"
cp "$ROOT/raw/xmodelalias/alias_sp_arab_regular.csv" "$XMODELALIASROOT/raw/xmodelalias/alias_sp_arab_regular.csv"
cp "$ROOT/raw/xmodelalias/alias_sp_arab_regular.gsc" "$XMODELALIASROOT/raw/xmodelalias/alias_sp_arab_regular.gsc"
"./$BUILD_DIR/linker_pc" --build-source "$XMODELALIASROOT" character_alias "$XMODELALIASROOT/zone/english/character_alias.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$XMODELALIASROOT/zone/english/character_alias.ff" > "$TMPROOT/character_alias.info.txt"
grep -q '29 character.*1' "$TMPROOT/character_alias.info.txt"
grep -q '30 xmodelalias.*1' "$TMPROOT/character_alias.info.txt"
grep -q '31 rawfile.*2' "$TMPROOT/character_alias.info.txt"
echo "character source emission followed xmodelalias dependency CSVs and emitted XModelAlias assets"

AITYPEROOT="$TMPROOT/aitype_source"
mkdir -p "$AITYPEROOT/zone_source" "$AITYPEROOT/raw/aitype" "$AITYPEROOT/raw/character" "$AITYPEROOT/raw/xmodel" "$AITYPEROOT/raw/xmodelparts" "$AITYPEROOT/raw/materials" "$AITYPEROOT/source_data" "$AITYPEROOT/zone/english"
printf 'aitype,enemy_dog
' > "$AITYPEROOT/zone_source/aitype_only.csv"
cp "$ROOT/raw/aitype/enemy_dog.csv" "$AITYPEROOT/raw/aitype/enemy_dog.csv"
cp "$ROOT/raw/aitype/enemy_dog.gsc" "$AITYPEROOT/raw/aitype/enemy_dog.gsc"
cp "$ROOT/raw/character/character_sp_german_sheperd_dog.csv" "$AITYPEROOT/raw/character/character_sp_german_sheperd_dog.csv"
cp "$ROOT/raw/character/character_sp_german_sheperd_dog.gsc" "$AITYPEROOT/raw/character/character_sp_german_sheperd_dog.gsc"
cp "$ROOT/raw/xmodel/german_sheperd_dog" "$AITYPEROOT/raw/xmodel/german_sheperd_dog"
cp "$ROOT/raw/xmodelparts/german_shepherd_lod01" "$AITYPEROOT/raw/xmodelparts/german_shepherd_lod01"
cp "$ROOT/raw/materials/mtl_german_shepherd" "$AITYPEROOT/raw/materials/mtl_german_shepherd"
cp "$ROOT/raw/materials/mtl_german_shepherd_fur" "$AITYPEROOT/raw/materials/mtl_german_shepherd_fur"
cp "$ROOT/source_data/weaponsettings.gdt" "$AITYPEROOT/source_data/weaponsettings.gdt"
"./$BUILD_DIR/linker_pc" --build-source "$AITYPEROOT" aitype_only "$AITYPEROOT/zone/english/aitype_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$AITYPEROOT/zone/english/aitype_only.ff" > "$TMPROOT/aitype_only.info.txt"
grep -q '27 aitype.*1' "$TMPROOT/aitype_only.info.txt"
grep -q '29 character.*1' "$TMPROOT/aitype_only.info.txt"
grep -q '23 weapon.*1' "$TMPROOT/aitype_only.info.txt"
grep -q '31 rawfile.*2' "$TMPROOT/aitype_only.info.txt"
grep -q '3 xmodel.*1' "$TMPROOT/aitype_only.info.txt"
grep -q '4 material.*2' "$TMPROOT/aitype_only.info.txt"
grep -q '7 sound.*3' "$TMPROOT/aitype_only.info.txt"
grep -q 'script strings: 56' "$TMPROOT/aitype_only.info.txt"
echo "aitype source emission produced AiType assets with character, weapon, rawfile, xmodel, and material dependencies"

/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --inspect-weapon "$ROOT" mp/ak47_mp > "$TMPROOT/weapon_ak47.txt"
grep -q 'weapon/mp/ak47_mp' "$TMPROOT/weapon_ak47.txt"
grep -q 'fields: 358' "$TMPROOT/weapon_ak47.txt"
grep -q 'sound alias refs: 10' "$TMPROOT/weapon_ak47.txt"
grep -q 'fx refs: 4' "$TMPROOT/weapon_ak47.txt"
grep -q 'notetrack sound map pairs: 5' "$TMPROOT/weapon_ak47.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --inspect-weapon "$ROOT" sp/ak47 > "$TMPROOT/weapon_sp_ak47.txt"
grep -q 'accuracy graph refs: 2' "$TMPROOT/weapon_sp_ak47.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --inspect-weapon "$ROOT" mp/frag_grenade_mp > "$TMPROOT/weapon_mp_frag_grenade.txt"
grep -q 'bounce sound base: grenade_bounce' "$TMPROOT/weapon_mp_frag_grenade.txt"
grep -q 'bounce sound aliases: 29' "$TMPROOT/weapon_mp_frag_grenade.txt"
grep -q 'bounce sound default fallbacks: 1' "$TMPROOT/weapon_mp_frag_grenade.txt"
grep -q 'foilage=grenade_bounce_default' "$TMPROOT/weapon_mp_frag_grenade.txt"
grep -q 'resolved accuracy graphs: 2' "$TMPROOT/weapon_sp_ak47.txt"
grep -q 'aiVsAiAccuracyGraph: assault_rifle.accu knots=6' "$TMPROOT/weapon_sp_ak47.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --inspect-weapon "$ROOT" sp/fraggrenade > "$TMPROOT/weapon_sp_fraggrenade.txt"
grep -q 'bounce sound base: grenade_bounce' "$TMPROOT/weapon_sp_fraggrenade.txt"
grep -q 'bounce sound aliases: 29' "$TMPROOT/weapon_sp_fraggrenade.txt"
grep -q 'bounce sound default fallbacks: 1' "$TMPROOT/weapon_sp_fraggrenade.txt"
grep -q 'missing bounce sound aliases: 0' "$TMPROOT/weapon_sp_fraggrenade.txt"
grep -q 'foilage=grenade_bounce_default' "$TMPROOT/weapon_sp_fraggrenade.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --validate-accuracy "$ROOT" > "$TMPROOT/accuracy.txt"
grep -q 'raw/accuracy checked: 15, failed: 0' "$TMPROOT/accuracy.txt"
grep -q 'total knots: 74' "$TMPROOT/accuracy.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --inspect-accuracy "$ROOT" aivsplayer/assault_rifle.accu > "$TMPROOT/accuracy_assault_player.txt"
grep -q 'knots: 6' "$TMPROOT/accuracy_assault_player.txt"
/usr/bin/timeout 60 "./$BUILD_DIR/linker_pc" --validate-weapons "$ROOT" > "$TMPROOT/weapons.txt"
grep -q 'weapon GDT files checked: 2, failed: 0' "$TMPROOT/weapons.txt"
grep -q 'weapon objects: 217' "$TMPROOT/weapons.txt"
grep -q 'unique anim refs: 877' "$TMPROOT/weapons.txt"
grep -q 'unique sound alias refs: 389' "$TMPROOT/weapons.txt"
grep -q 'weapons with hide tags: 63' "$TMPROOT/weapons.txt"
grep -q 'notetrack sound map pairs: 941' "$TMPROOT/weapons.txt"
grep -q 'weapons with bounce sounds: 37' "$TMPROOT/weapons.txt"
grep -q 'unique bounce sound bases: 5' "$TMPROOT/weapons.txt"
grep -q 'generated bounce sound aliases: 1073' "$TMPROOT/weapons.txt"
grep -q 'bounce sound default fallbacks: 37' "$TMPROOT/weapons.txt"
grep -q 'missing bounce sound aliases: 0' "$TMPROOT/weapons.txt"
grep -q 'weapons with accuracy graphs: 67' "$TMPROOT/weapons.txt"
grep -q 'accuracy graph refs: 134' "$TMPROOT/weapons.txt"
grep -q 'missing accuracy graph refs: 0' "$TMPROOT/weapons.txt"
echo "weapon GDT, bounce-sound expansion, and accuracy graph parsers validated against supplied corpora"

WEAPONROOT="$TMPROOT/weapon_source"
mkdir -p "$WEAPONROOT/zone_source" "$WEAPONROOT/zone/english"
ln -s "$ROOT/raw" "$WEAPONROOT/raw"
ln -s "$ROOT/source_data" "$WEAPONROOT/source_data"
printf 'weapon,mp/deserteagle_mp
' > "$WEAPONROOT/zone_source/weapon_only.csv"
"./$BUILD_DIR/linker_pc" --build-source "$WEAPONROOT" weapon_only "$WEAPONROOT/zone/english/weapon_only.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$WEAPONROOT/zone/english/weapon_only.ff" > "$TMPROOT/weapon_only.info.txt"
grep -q '23 weapon.*1' "$TMPROOT/weapon_only.info.txt"
grep -q '3 xmodel.*5' "$TMPROOT/weapon_only.info.txt"
grep -q '4 material.*6' "$TMPROOT/weapon_only.info.txt"
grep -q '7 sound.*10' "$TMPROOT/weapon_only.info.txt"
grep -q '25 fx.*4' "$TMPROOT/weapon_only.info.txt"
python3 - "$WEAPONROOT/zone/english/weapon_only.ff" <<'PY_WEAPONDEF'
import struct
import sys
import zlib
from pathlib import Path
ff = Path(sys.argv[1]).read_bytes()
data = zlib.decompress(ff[12:])
needle = b'mp/deserteagle_mp\0'
pos = data.find(needle)
if pos < 2168:
    raise SystemExit('weapon internal-name string not found after WeaponDef payload')
base = pos - 2168
def u32(off): return struct.unpack_from('<I', data, base + off)[0]
def i32(off): return struct.unpack_from('<i', data, base + off)[0]
def f32(off): return struct.unpack_from('<f', data, base + off)[0]
checks = [
    (u32(0) == 0xffffffff, 'internal-name pointer'),
    (u32(4) == 0xffffffff, 'display-name pointer'),
    (i32(296) == 2, 'playerAnimType pistol enum'),
    (i32(300) == 0, 'weaponType bullet enum'),
    (i32(304) == 4, 'weaponClass pistol enum'),
    (i32(308) == 2, 'penetrateType medium enum'),
    (i32(312) == 2, 'impactType bullet_large enum'),
    (i32(320) == 1, 'fireType Single Shot enum'),
    (i32(844) == 50 and i32(848) == 150 and i32(2048) == 30, 'damage integers'),
    (i32(904) == 1960 and i32(912) == 2100 and i32(936) == 550, 'time fields converted to milliseconds'),
    (abs(f32(1052) - 2.0) < 1e-6 and abs(f32(1060) - 65.0) < 1e-6, 'float aim fields'),
    (abs(f32(1468) - 0.33) < 0.001 and abs(f32(2056) - 350.0) < 0.001, 'range/warning floats'),
    (u32(1304) != 0, 'killIcon material handle'),
    (all(struct.unpack_from('<H', data, base + 232 + i * 2)[0] != 0 for i in range(5)), 'notetrack script-string keys'),
]
failed = [name for ok, name in checks if not ok]
if failed:
    raise SystemExit('WeaponDef source-field regression failed: ' + ', '.join(failed))
print('WeaponDef source-field regression passed')
PY_WEAPONDEF
echo "weapon source emission serialized WeaponDef GDT enums, scalar fields, string pointers, handles, times, floats, and script-string maps"

printf 'weapon,sp/ak47
' > "$WEAPONROOT/zone_source/weapon_accuracy.csv"
"./$BUILD_DIR/linker_pc" --build-source "$WEAPONROOT" weapon_accuracy "$WEAPONROOT/zone/english/weapon_accuracy.ff" --verify
python3 - "$WEAPONROOT/zone/english/weapon_accuracy.ff" <<'PY_WEAPON_ACCURACY'
import struct
import sys
import zlib
from pathlib import Path
ff = Path(sys.argv[1]).read_bytes()
data = zlib.decompress(ff[12:])
needle = b'sp/ak47\0'
pos = data.find(needle)
if pos < 2168:
    raise SystemExit('weapon internal-name string not found after WeaponDef payload')
base = pos - 2168
def u32(off): return struct.unpack_from('<I', data, base + off)[0]
if u32(1900) != 0xffffffff or u32(1904) != 0xffffffff:
    raise SystemExit('accuracy graph names were not serialized as XStrings')
if u32(1908) != 0xffffffff or u32(1912) != 0xffffffff or u32(1916) != 0xffffffff or u32(1920) != 0xffffffff:
    raise SystemExit('accuracy graph knot pointers were not serialized inline')
if (u32(1924), u32(1928), u32(1932), u32(1936)) != (6, 6, 6, 6):
    raise SystemExit('unexpected accuracy graph knot counts')
needle = struct.pack('<ff', 0.0, 1.0) + struct.pack('<ff', 0.0605, 1.0)
if data.find(needle, pos) < 0:
    raise SystemExit('accuracy graph knot payload was not found')
print('WeaponDef accuracy graph regression passed')
PY_WEAPON_ACCURACY
echo "weapon source emission serialized inline accuracy graph knot arrays"

printf 'weapon,mp/frag_grenade_mp
' > "$WEAPONROOT/zone_source/weapon_bounce.csv"
"./$BUILD_DIR/linker_pc" --build-source "$WEAPONROOT" weapon_bounce "$WEAPONROOT/zone/english/weapon_bounce.ff" --verify
"./$BUILD_DIR/linker_pc" --info "$WEAPONROOT/zone/english/weapon_bounce.ff" > "$TMPROOT/weapon_bounce.info.txt"
grep -q '23 weapon.*1' "$TMPROOT/weapon_bounce.info.txt"
grep -q '7 sound.*31' "$TMPROOT/weapon_bounce.info.txt"
python3 - "$WEAPONROOT/zone/english/weapon_bounce.ff" <<'PY_WEAPON_BOUNCE'
import struct
import sys
import zlib
from pathlib import Path
ff = Path(sys.argv[1]).read_bytes()
data = zlib.decompress(ff[12:])
needle = b'mp/frag_grenade_mp\0'
pos = data.find(needle)
if pos < 2168:
    raise SystemExit('weapon internal-name string not found after WeaponDef payload')
base = pos - 2168
def u32(off): return struct.unpack_from('<I', data, base + off)[0]
if u32(520) != 0xffffffff:
    raise SystemExit('WeaponDef::bounceSound pointer was not marked inline')
candidates = []
for align in range(4):
    for off in range(base + 2168 + align, len(data) - 116, 4):
        vals = struct.unpack_from('<29I', data, off)
        if all((v & 0xf0000000) == 0x40000000 for v in vals):
            candidates.append((off, vals))
if not candidates:
    raise SystemExit('inline 29-entry bounceSound handle array was not found')
if not any(vals[8] == vals[0] for _, vals in candidates):
    raise SystemExit('foilage bounceSound slot did not fall back to default alias')
print('WeaponDef bounce sound regression passed')
PY_WEAPON_BOUNCE
echo "weapon source emission serialized the 29-entry bounce-sound surface alias array"

"./$BUILD_DIR/linker_pc" --audit-zone-assets "$ROOT" mp_test > "$TMPROOT/mp_test.audit.txt"
grep -q 'clippvs.*1.*1' "$TMPROOT/mp_test.audit.txt"
grep -q 'gameworld_mp.*1.*1' "$TMPROOT/mp_test.audit.txt"
grep -q 'sound alias sources:' "$TMPROOT/mp_test.audit.txt"
"./$BUILD_DIR/linker_pc" --audit-zone-assets "$ROOT" test > "$TMPROOT/test.audit.txt"
grep -q 'clipmap.*1.*1' "$TMPROOT/test.audit.txt"
grep -q 'gameworld_sp.*1.*1' "$TMPROOT/test.audit.txt"
"./$BUILD_DIR/linker_pc" --audit-zone-assets "$ROOT" common_mp_ingameui > "$TMPROOT/common_mp_ingameui.audit.txt"
grep -q 'menufile sources:' "$TMPROOT/common_mp_ingameui.audit.txt"
grep -q 'menulist.*2.*0' "$TMPROOT/common_mp_ingameui.audit.txt"
/usr/bin/timeout 300 "./$BUILD_DIR/linker_pc" --audit-zone-assets "$ROOT" common_mp_weapons > "$TMPROOT/common_mp_weapons.audit.txt"
grep -q 'weapon sources:' "$TMPROOT/common_mp_weapons.audit.txt"
grep -q 'weapon.*109.*0' "$TMPROOT/common_mp_weapons.audit.txt"
echo "zone asset audit matched source-derived map, UI menufile, and weapon counts to fixture counts where present"
