#pragma once

#include "fastfile.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace iw3
{


struct ShaderUniformInfo
{
    std::string name;
    uint16_t registerSet{};
    uint16_t registerIndex{};
    uint16_t registerCount{};
    uint16_t parameterIndex{};
    uint16_t resourceDest{};
    uint16_t parameterType{}; // 0=float4, 1=sampler2D, 2=sampler3D, 3=samplerCube.
    bool isTransposed{};
};

struct StateMapRuleInfo
{
    uint32_t stateBitsMask[2]{};
    uint32_t stateBitsValue[2]{};
    uint32_t stateBitsSet[2]{};
    uint32_t stateBitsClear[2]{0xffffffffu, 0xffffffffu};
    bool defaultRule{};
    bool passthrough{};
    std::string conditionText;
    std::string valueText;
};

struct StateMapRuleSetInfo
{
    std::string name;
    std::vector<StateMapRuleInfo> rules;
};

struct StateMapSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t ruleSetCount{};
    uint32_t totalRules{};
    uint32_t passthroughRules{};
    uint32_t conditionalRules{};
    std::vector<StateMapRuleSetInfo> ruleSets;
};

struct StateMapCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t totalRuleSets{};
    uint32_t totalRules{};
    uint32_t passthroughRules{};
    uint32_t conditionalRules{};
    std::vector<std::string> stateMapSamples;
    std::vector<std::string> ruleSetSamples;
    std::vector<std::string> failureSamples;
};


struct TechniqueShaderAssignment
{
    std::string paramName;
    std::string sourceExpression;
};

struct TechniquePassArgumentRecord
{
    uint16_t type{};
    uint16_t dest{};
    uint32_t data{};
    std::array<float, 4> literal{{0.0f, 0.0f, 0.0f, 1.0f}};
    bool hasInlineLiteral{};
    uint8_t updateFrequency{2};
    std::string paramName;
    std::string sourceExpression;
};

struct ShaderProgramInfo
{
    std::string shaderType;      // "vs" or "ps".
    std::string declaredModel;   // Model written in the .tech file, for example "2.0".
    std::string sourceName;      // HLSL name written in the .tech file.
    uint32_t sourceNameHash{};   // R_HashAssetName(sourceName).
    uint32_t cacheNameHash{};    // Hash suffix from raw/shader_bin/shader_names.
    bool nameTablePresent{};
    bool nameTableEntryPresent{};
    bool bytecodePresent{};
    std::string targetName;      // Raw shader-bin target prefix, for example "ps_3_0".
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t programBytes{};
    uint32_t programDwords{};
    uint8_t bytecodeMajor{};
    uint8_t bytecodeMinor{};
    uint16_t bytecodeType{};
    uint16_t loadForRenderer{};
    std::vector<uint8_t> programData;
    std::vector<ShaderUniformInfo> uniforms;
};

struct ShaderCacheCorpusInfo
{
    uint32_t vertexNameEntries{};
    uint32_t pixelNameEntries{};
    uint32_t bytecodeFiles{};
    uint32_t parseFailures{};
    uint32_t vertexBytecodeFiles{};
    uint32_t pixelBytecodeFiles{};
    uint32_t unmatchedBytecodeFiles{};
    uint32_t techniqueVertexRefs{};
    uint32_t techniquePixelRefs{};
    uint32_t missingVertexNameRefs{};
    uint32_t missingPixelNameRefs{};
    uint32_t missingVertexBytecodeRefs{};
    uint32_t missingPixelBytecodeRefs{};
    uint32_t resolvedVertexBytecodeRefs{};
    uint32_t resolvedPixelBytecodeRefs{};
    uint32_t uniqueResolvedVertexBytecode{};
    uint32_t uniqueResolvedPixelBytecode{};
    uint64_t totalProgramBytes{};
    uint64_t totalProgramDwords{};
    std::map<std::string, uint32_t> targetCounts;
    std::vector<std::string> bytecodeSamples;
    std::vector<std::string> missingNameSamples;
    std::vector<std::string> missingBytecodeSamples;
    std::vector<std::string> unmatchedBytecodeSamples;
    std::vector<std::string> failureSamples;
};

struct TechniqueVertexRouting
{
    std::string destName;
    std::string sourceName;
    uint8_t streamDest{};
    uint8_t resourceDest{};
    uint8_t source{};
};


struct TechniquePassSourceInfo
{
    uint32_t passIndex{};
    std::string stateMapName;
    bool stateMapPresent{};
    std::string vertexShaderModel;
    std::string vertexShaderName;
    std::string pixelShaderModel;
    std::string pixelShaderName;
    ShaderProgramInfo vertexShaderProgram;
    ShaderProgramInfo pixelShaderProgram;
    uint32_t vertexArgAssignments{};
    uint32_t pixelArgAssignments{};
    uint32_t samplerArgAssignments{};
    uint32_t materialArgAssignments{};
    uint32_t codeArgAssignments{};
    uint32_t literalArgAssignments{};
    uint32_t vertexDeclAssignments{};
    uint32_t resolvedArgAssignments{};
    uint32_t ignoredArgAssignments{};
    uint32_t unsupportedArgAssignments{};
    uint8_t perPrimArgCount{};
    uint8_t perObjArgCount{};
    uint8_t stableArgCount{};
    uint8_t customSamplerFlags{};
    uint16_t inferredTechniqueFlags{};
    bool vertexDeclHasOptionalSource{};
    std::vector<TechniqueVertexRouting> vertexRouting;
    std::vector<TechniqueShaderAssignment> vertexAssignments;
    std::vector<TechniqueShaderAssignment> pixelAssignments;
    std::vector<TechniquePassArgumentRecord> materialArgs;
};

struct TechniqueSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t passCount{};
    uint32_t vertexArgAssignments{};
    std::string stateMapName;
    bool stateMapPresent{};
    std::string vertexShaderModel;
    std::string vertexShaderName;
    std::string pixelShaderModel;
    std::string pixelShaderName;
    ShaderProgramInfo vertexShaderProgram;
    ShaderProgramInfo pixelShaderProgram;
    uint32_t pixelArgAssignments{};
    uint32_t samplerArgAssignments{};
    uint32_t materialArgAssignments{};
    uint32_t codeArgAssignments{};
    uint32_t literalArgAssignments{};
    uint32_t vertexDeclAssignments{};
    uint32_t resolvedArgAssignments{};
    uint32_t ignoredArgAssignments{};
    uint32_t unsupportedArgAssignments{};
    uint8_t perPrimArgCount{};
    uint8_t perObjArgCount{};
    uint8_t stableArgCount{};
    uint8_t customSamplerFlags{};
    bool vertexDeclHasOptionalSource{};
    std::vector<TechniqueVertexRouting> vertexRouting;
    std::vector<TechniquePassSourceInfo> passes;
};

struct TechniqueCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t missingStateMaps{};
    uint32_t missingShaderDecls{};
    uint32_t uniqueStateMaps{};
    uint32_t uniqueVertexShaders{};
    uint32_t uniquePixelShaders{};
    uint32_t totalTechniquePasses{};
    uint32_t multiPassTechniques{};
    uint32_t resolvedVertexShaderPrograms{};
    uint32_t resolvedPixelShaderPrograms{};
    uint32_t missingVertexShaderPrograms{};
    uint32_t missingPixelShaderPrograms{};
    uint32_t uniqueVertexShaderPrograms{};
    uint32_t uniquePixelShaderPrograms{};
    uint32_t totalVertexArgAssignments{};
    uint32_t totalPixelArgAssignments{};
    uint32_t totalVertexDeclAssignments{};
    uint32_t totalResolvedArgAssignments{};
    uint32_t totalIgnoredArgAssignments{};
    uint32_t totalUnsupportedArgAssignments{};
    uint32_t totalPerPrimArgs{};
    uint32_t totalPerObjArgs{};
    uint32_t totalStableArgs{};
    uint32_t passesWithCustomSamplerFlags{};
    uint32_t uniqueVertexDeclarations{};
    uint32_t optionalVertexDeclarations{};
    std::vector<std::string> techniqueSamples;
    std::vector<std::string> stateMapSamples;
    std::vector<std::string> vertexShaderSamples;
    std::vector<std::string> pixelShaderSamples;
    std::vector<std::string> vertexProgramSamples;
    std::vector<std::string> pixelProgramSamples;
    std::vector<std::string> missingProgramSamples;
    std::vector<std::string> failureSamples;
};

struct TechsetTechniqueSourceInfo
{
    uint32_t slot{};
    std::string label;
    std::string techniqueName;
    bool techniqueFilePresent{};
    TechniqueSourceInfo technique;
    bool hasTechniqueInfo{};
};

struct TechsetSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t populatedSlotCount{};
    uint32_t uniqueTechniqueCount{};
    uint32_t aliasLabelCount{};
    std::vector<TechsetTechniqueSourceInfo> techniques;
    std::vector<std::string> techniqueSamples;
    std::vector<std::string> missingTechniqueRefs;
};

struct TechsetCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t techniqueRefs{};
    uint32_t uniqueTechniqueRefs{};
    uint32_t missingTechniqueRefs{};
    std::vector<std::string> techsetSamples;
    std::vector<std::string> techniqueSamples;
    std::vector<std::string> missingTechniqueSamples;
};

struct FontSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    std::string fontName;
    std::string materialName;
    std::string glowMaterialName;
    int32_t pixelHeight{};
    uint32_t glyphCount{};
    uint32_t glyphBytes{};
    std::vector<uint8_t> glyphData;
};

struct FontCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t skippedNonFontRecords{};
    uint32_t uniqueMaterials{};
    uint32_t totalGlyphs{};
    std::vector<std::string> fontSamples;
    std::vector<std::string> materialSamples;
};

struct LightDefSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint8_t samplerState{};
    std::string imageName;
};

struct LightDefCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t uniqueImages{};
    std::vector<std::string> lightSamples;
    std::vector<std::string> imageSamples;
};

struct PhysPresetSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    std::string sndAliasPrefix;
    float mass{};
    float bounce{};
    float friction{};
    bool isFrictionInfinity{};
    float effectiveFriction{};
    float bulletForceScale{};
    float explosiveForceScale{};
    float piecesSpreadFraction{};
    float piecesUpwardVelocity{};
    bool tempDefaultToCylinder{};
    uint32_t fieldCount{};
};

struct PhysPresetCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t infiniteFrictionCount{};
    uint32_t cylinderDefaultCount{};
    uint32_t uniqueSoundAliasPrefixes{};
    std::vector<std::string> presetSamples;
    std::vector<std::string> soundAliasPrefixSamples;
};


struct PhysGeomPrimitiveSource
{
    uint32_t type{};
    float orientation[3][3]{};
    float offset[3]{};
    float halfLengths[3]{};
};

struct PhysBrushPlaneSource
{
    float normal[3]{};
    float dist{};
};

struct PhysBrushSource
{
    float mins[3]{};
    float maxs[3]{};
    std::vector<PhysBrushPlaneSource> planes;
};

struct PhysCollmapSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t explicitBoxCount{};
    uint32_t explicitCylinderCount{};
    uint32_t brushLikeCount{};
    std::vector<PhysGeomPrimitiveSource> geoms;
    std::vector<PhysBrushSource> brushes;
};

struct PhysCollmapCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t filesWithExplicitGeoms{};
    uint32_t totalExplicitGeoms{};
    uint32_t totalBoxes{};
    uint32_t totalCylinders{};
    uint32_t brushLikeGeoms{};
    std::vector<std::string> collmapSamples;
};

struct BspLumpInfo
{
    uint32_t type{};
    uint32_t length{};
    uint32_t offset{};
};

struct BspMaterialInfo
{
    std::string name;
    uint32_t surfaceFlags{};
    uint32_t contentFlags{};
};

struct BspInfo
{
    uint32_t ident{};
    uint32_t version{};
    uint32_t chunkCount{};
    uint32_t fileSize{};
    std::vector<BspLumpInfo> lumps;
    std::map<uint32_t, uint32_t> lumpRecordCounts;
    std::vector<BspMaterialInfo> materials;
    std::vector<std::string> materialNames;
    std::vector<std::string> materialSamples;
    uint32_t lightGridRowCount{};
    uint32_t lightGridEntryCount{};
    uint32_t lightGridColorCount{};
    uint32_t planeCount{};
    uint32_t brushSideCount{};
    uint32_t brushSideEdgeCount{};
    uint32_t brushEdgeCount{};
    uint32_t brushCount{};
    uint32_t drawTriangleCount{};
    uint32_t drawVertexCount{};
    uint32_t drawIndexCount{};
    uint32_t aabbTreeCount{};
    uint32_t cellCount{};
    uint32_t nodeCount{};
    uint32_t leafCount{};
    uint32_t leafBrushCount{};
    uint32_t collisionVertexCount{};
    uint32_t collisionTriangleCount{};
    uint32_t collisionEdgeWalkableCount{};
    uint32_t collisionBorderCount{};
    uint32_t collisionPartitionCount{};
    uint32_t collisionAabbCount{};
    uint32_t modelCount{};
    uint32_t primaryLightCount{};
    uint32_t reflectionProbeCount{};
    uint32_t unlayeredTriangleCount{};
    uint32_t unlayeredDrawVertexCount{};
    uint32_t unlayeredDrawIndexCount{};
    uint32_t unlayeredAabbTreeCount{};
    uint32_t entityBytes{};
    uint32_t pathConnectionBytes{};
};

struct BspCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t totalMaterialRefs{};
    uint32_t uniqueMaterialRefs{};
    uint32_t totalChunks{};
    uint64_t totalFileBytes{};
    uint64_t totalPlanes{};
    uint64_t totalBrushes{};
    uint64_t totalBrushSides{};
    uint64_t totalDrawVerts{};
    uint64_t totalDrawIndices{};
    uint64_t totalDrawTriangles{};
    uint64_t totalCollisionVerts{};
    uint64_t totalCollisionTris{};
    uint64_t totalCollisionAabbs{};
    uint64_t totalModels{};
    uint64_t totalPrimaryLights{};
    uint64_t totalReflectionProbes{};
    uint64_t totalEntityBytes{};
    uint64_t totalPathConnectionBytes{};
    std::vector<std::string> bspSamples;
    std::vector<std::string> materialSamples;
};


struct MapEntsInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint32_t originalBytes{};
    uint32_t compiledBytes{};
    uint32_t originalEntityCount{};
    uint32_t emittedEntityCount{};
    uint32_t strippedMiscModelCount{};
    std::vector<std::string> classnameSamples;
    std::vector<uint8_t> compiledEntityString;
};

struct MapEntsFixtureCheck
{
    std::string zone;
    std::string bspPath;
    uint32_t compiledBytes{};
    uint32_t fixtureLengthField{};
    size_t fixtureOffset{};
    bool matched{};
};

struct MaterialTextureSourceInfo
{
    std::string name;
    uint8_t samplerState{};
    uint8_t semantic{};
    std::string imageName;
};

struct MaterialSourceInfo
{
    std::string sourceName;
    std::string materialName;
    std::string refImageName;
    std::string techSetName;
    uint8_t gameFlags{};
    uint8_t sortKey{};
    uint8_t textureAtlasRowCount{};
    uint8_t textureAtlasColumnCount{};
    uint16_t toolFlags{};
    uint32_t surfaceFlags{};
    uint32_t refStateBits[2]{};
    uint16_t textureCount{};
    uint16_t constantCount{};
    size_t fileBytes{};
    std::vector<MaterialTextureSourceInfo> textures;
};

struct XSurfaceCollisionNodeInfo
{
    std::array<uint16_t, 3> mins{};
    std::array<uint16_t, 3> maxs{};
    uint16_t childBeginIndex{};
    uint16_t childCount{};
};

struct XSurfaceCollisionTreeInfo
{
    bool present{};
    std::array<float, 3> trans{};
    std::array<float, 3> scale{};
    std::vector<XSurfaceCollisionNodeInfo> nodes;
    std::vector<uint16_t> leafTriangleBeginIndices;
};

struct XModelRigidListInfo
{
    uint16_t vertCount{};
    uint16_t boneIndex{};
    uint16_t triOffset{};
    uint16_t triCount{};
    XSurfaceCollisionTreeInfo collisionTree;
};

struct XModelSurfaceInfo
{
    uint8_t tileMode{};
    uint16_t vertexCount{};
    uint16_t triangleCount{};
    uint16_t rigidListCount{};
    uint16_t rigidVertexCount{};
    uint16_t blendCount{};
    bool deformed{};
    std::array<uint16_t, 4> vertInfoCounts{};
    std::array<uint32_t, 4> partBits{};
    std::vector<XModelRigidListInfo> rigidLists;
    std::vector<uint16_t> triIndices;
    std::vector<uint8_t> packedVerts;
    std::vector<uint8_t> vertsBlend;
};

struct XModelLodSource
{
    float dist{};
    std::string file;
    uint16_t surfaceCount{};
    std::vector<std::string> materialNames;
    bool surfacesFilePresent{};
    bool surfacesParsed{};
    std::vector<XModelSurfaceInfo> surfaces;
};

struct XModelPartInfo
{
    uint16_t version{};
    uint16_t childBones{};
    uint16_t rootBones{};
    uint16_t totalBones{};
    bool useBones{};
    std::vector<std::string> boneSamples;
    std::vector<std::string> boneNames;
    std::vector<uint8_t> parentList;
    std::vector<int16_t> quats;
    std::vector<float> translations;
    std::vector<uint8_t> partClassification;
};

struct XModelCollTriSource
{
    float plane[4]{};
    float svec[4]{};
    float tvec[4]{};
};

struct XModelCollSurfaceInfo
{
    uint32_t triangleCount{};
    float mins[3]{};
    float maxs[3]{};
    int32_t boneIndex{};
    uint32_t contents{};
    uint32_t surfaceFlags{};
    std::vector<XModelCollTriSource> triangles;
};

struct XModelBoneInfoSource
{
    float bounds[2][3]{};
    float offset[3]{};
    float radiusSquared{};
};

struct XModelSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint16_t version{};
    uint8_t flags{};
    float mins[3]{};
    float maxs[3]{};
    std::string physicsPreset;
    PhysCollmapSourceInfo physCollmap;
    bool physCollmapFilePresent{};
    int32_t collisionLod{};
    uint32_t collisionSurfaceCount{};
    std::vector<XModelCollSurfaceInfo> collisionSurfaces;
    std::vector<XModelLodSource> lods;
    XModelPartInfo parts;
    bool partsFilePresent{};
    std::vector<XModelBoneInfoSource> boneInfos;
    size_t consumedBytes{};
    size_t fileBytes{};
};

struct XModelSurfsInfo
{
    uint16_t version{};
    uint16_t surfaceCount{};
    std::vector<XModelSurfaceInfo> surfaces;
    size_t consumedBytes{};
    size_t fileBytes{};
};

struct XModelPieceSourceInfo
{
    std::string modelName;
    float offset[3]{};
    bool modelFilePresent{};
};

struct XModelCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t modelsWithPhysicsPreset{};
    uint32_t uniquePhysicsPresets{};
    uint32_t modelsWithPhysCollmap{};
    uint32_t physCollmapExplicitGeoms{};
    uint32_t physCollmapBrushLikeGeoms{};
    uint32_t modelsWithCollision{};
    uint32_t collisionSurfaces{};
    uint32_t collisionTriangles{};
    uint32_t modelsWithXModelParts{};
    uint32_t modelsWithXModelSurfs{};
    std::vector<std::string> modelSamples;
    std::vector<std::string> physicsPresetSamples;
};

struct XModelPiecesInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint16_t version{};
    uint16_t pieceCount{};
    size_t consumedBytes{};
    size_t fileBytes{};
    std::vector<XModelPieceSourceInfo> pieces;
    std::vector<std::string> modelSamples;
    std::vector<std::string> missingModelRefs;
};


struct SoundAliasEntryInfo
{
    uint32_t line{};
    std::string name;
    std::string sequence;
    std::string file;
    std::string channel;
    std::string type;
    std::string loop;
    std::string loadspec;
    std::string platform;
    std::string volumeModGroup;
    std::string masterSlave;
    std::string volumeFalloffCurve;
    std::string speakerMap;
    std::string subtitle;
    float volMin{1.0f};
    float volMax{1.0f};
    float pitchMin{1.0f};
    float pitchMax{1.0f};
    float distMin{120.0f};
    float distMax{0.0f};
    float volumeMod{1.0f};
    float slavePercentage{1.0f};
    bool hasVolumeMod{};
    bool master{};
    bool slave{};
    bool nullFile{};
    bool soundFilePresent{};
};

struct SoundAliasFileInfo
{
    std::string sourceName;
    fs::path sourcePath;
    std::vector<std::string> keys;
    std::vector<SoundAliasEntryInfo> entries;
    uint32_t rowsRead{};
    uint32_t commentRows{};
    uint32_t ignoredRows{};
    uint32_t loadedCount{};
    uint32_t streamedCount{};
    uint32_t primedCount{};
    uint32_t loopingCount{};
    uint32_t nullFileCount{};
    uint32_t missingSoundFileCount{};
    uint32_t platformExcludedRows{};
    uint32_t volumeModEntryCount{};
    uint32_t uniqueVolumeModGroupCount{};
    uint32_t masterCount{};
    uint32_t slaveCount{};
    uint32_t volumeFalloffCurveRefCount{};
    uint32_t speakerMapRefCount{};
    uint32_t uniqueAliasCount{};
    uint32_t uniqueSoundFileCount{};
    uint32_t uniqueLoadspecTokenCount{};
    std::vector<std::string> aliasSamples;
    std::vector<std::string> missingSoundFileSamples;
    std::vector<std::string> loadspecSamples;
    std::vector<std::string> platformExcludedSamples;
    std::vector<std::string> volumeModSamples;
    std::vector<std::string> masterSlaveSamples;
};




struct WavChunkInfo
{
    std::string id;
    uint32_t size{};
};

struct SoundWavInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint32_t riffSize{};
    uint16_t audioFormat{};
    uint16_t channelCount{};
    uint32_t sampleRate{};
    uint32_t byteRate{};
    uint16_t blockAlign{};
    uint16_t bitsPerSample{};
    uint32_t dataBytes{};
    uint32_t dataOffset{};
    uint32_t frameCount{};
    uint32_t durationMs{};
    size_t fileBytes{};
    std::vector<WavChunkInfo> chunks;
};

struct SoundWavCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint64_t dataBytes{};
    uint64_t frameCount{};
    std::map<uint32_t, uint32_t> sampleRateCounts;
    std::map<uint16_t, uint32_t> channelCounts;
    std::map<uint16_t, uint32_t> bitsPerSampleCounts;
    std::map<uint16_t, uint32_t> formatCounts;
    std::vector<std::string> fileSamples;
};


struct FxFloatRangeSourceInfo
{
    float base{};
    float amplitude{};
};

struct FxIntRangeSourceInfo
{
    int32_t base{};
    int32_t amplitude{};
};

struct FxGraphPointSourceInfo
{
    float time{};
    std::array<float, 3> value{{0.0f, 0.0f, 0.0f}};
};

struct FxGraphSourceInfo
{
    bool present{};
    float scale{};
    uint8_t componentCount{};
    std::vector<FxGraphPointSourceInfo> basePoints;
    std::vector<FxGraphPointSourceInfo> amplitudePoints;
};

struct FxTrailVertexSourceInfo
{
    std::array<float, 2> pos{{0.0f, 0.0f}};
    std::array<float, 2> normal{{0.0f, 0.0f}};
    float texCoord{};
};

struct FxElementSourceInfo
{
    uint32_t index{};
    uint32_t line{};
    std::string name;
    std::string visualType;
    uint8_t elemType{11};
    uint8_t visualCount{};
    uint32_t editorFlags{};
    uint32_t flags{};
    FxFloatRangeSourceInfo spawnRange{};
    FxFloatRangeSourceInfo fadeInRange{};
    FxFloatRangeSourceInfo fadeOutRange{};
    float spawnFrustumCullRadius{};
    int32_t spawnLoopingIntervalMsec{};
    int32_t spawnLoopingCount{};
    FxIntRangeSourceInfo spawnOneShotCount{};
    FxIntRangeSourceInfo spawnDelayMsec{};
    FxIntRangeSourceInfo lifeSpanMsec{};
    std::array<FxFloatRangeSourceInfo, 3> spawnOrigin{};
    FxFloatRangeSourceInfo spawnOffsetRadius{};
    FxFloatRangeSourceInfo spawnOffsetHeight{};
    std::array<FxFloatRangeSourceInfo, 3> spawnAngles{};
    std::array<FxFloatRangeSourceInfo, 3> angularVelocity{};
    FxFloatRangeSourceInfo initialRotation{};
    FxFloatRangeSourceInfo gravity{};
    FxFloatRangeSourceInfo elasticity{};
    std::array<FxGraphSourceInfo, 6> velGraphs;
    FxGraphSourceInfo rotGraph;
    FxGraphSourceInfo sizeGraph0;
    FxGraphSourceInfo sizeGraph1;
    FxGraphSourceInfo scaleGraph;
    FxGraphSourceInfo colorGraph;
    FxGraphSourceInfo alphaGraph;
    uint32_t graphBlockCount{};
    uint32_t graphCurveCount{};
    uint32_t graphPointCount{};
    uint8_t atlasBehavior{};
    uint8_t atlasIndex{};
    uint8_t atlasFps{};
    uint8_t atlasLoopCount{};
    uint8_t atlasColIndexBits{};
    uint8_t atlasRowIndexBits{};
    int16_t atlasEntryCount{};
    float lightingFrac{};
    std::array<float, 3> collOffset{};
    float collRadius{};
    std::string effectOnImpact;
    std::string effectOnDeath;
    std::string effectEmitted;
    int32_t sortOrder{5};
    FxFloatRangeSourceInfo emitDist{};
    FxFloatRangeSourceInfo emitDistVariance{};
    int32_t trailSplitDist{};
    int32_t trailRepeatDist{};
    float trailScrollTime{};
    uint16_t trailVertexCount{};
    uint16_t trailIndexCount{};
    bool hasTrailDef{};
    std::vector<FxTrailVertexSourceInfo> trailVertices;
    std::vector<uint16_t> trailIndices;
    std::vector<std::string> visualRefs;
    std::vector<std::string> materialRefs;
    std::vector<std::string> modelRefs;
    std::vector<std::string> runnerRefs;
    std::vector<std::string> soundRefs;
};

struct FxSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint32_t version{};
    uint32_t elementCount{};
    uint32_t maxBraceDepth{};
    uint32_t tokenCount{};
    size_t fileBytes{};
    std::vector<FxElementSourceInfo> elements;
    std::vector<std::string> materialRefs;
    std::vector<std::string> modelRefs;
    std::vector<std::string> runnerRefs;
    std::vector<std::string> soundRefs;
    std::vector<std::string> elementNameSamples;
};

struct ImpactFxTableInfo
{
    std::string sourceName;
    fs::path sourcePath;
    uint32_t rowsRead{};
    uint32_t commentRows{};
    uint32_t ignoredRows{};
    uint32_t entryRows{};
    uint32_t uniqueImpactTypes{};
    uint32_t uniqueSurfaceTypes{};
    uint32_t uniqueFxRefs{};
    std::vector<std::string> impactSamples;
    std::vector<std::string> surfaceSamples;
    std::vector<std::string> fxSamples;
    std::vector<std::string> impactTypes;
    std::vector<std::string> surfaceTypes;
    std::vector<std::string> fxRefs;
};


struct MenuWindowSourceInfo
{
    std::string name;
    std::string group;
    std::string background;
    bool hasRect{};
    std::array<float, 4> rect{{0.0f, 0.0f, 0.0f, 0.0f}};
    std::array<int32_t, 2> rectAlign{{0, 0}};
    int32_t style{};
    int32_t border{};
    int32_t ownerDraw{};
    int32_t ownerDrawFlags{};
    float borderSize{1.0f};
    int32_t staticFlags{};
    int32_t dynamicFlags{};
    std::array<float, 4> foreColor{{1.0f, 1.0f, 1.0f, 1.0f}};
    std::array<float, 4> backColor{{0.0f, 0.0f, 0.0f, 0.0f}};
    std::array<float, 4> borderColor{{0.0f, 0.0f, 0.0f, 0.0f}};
    std::array<float, 4> outlineColor{{0.0f, 0.0f, 0.0f, 0.0f}};
};

struct MenuItemSourceInfo
{
    uint32_t line{};
    MenuWindowSourceInfo window;
    int32_t type{};
    int32_t dataType{};
    int32_t alignment{};
    int32_t fontEnum{};
    int32_t textAlignMode{};
    float textalignx{};
    float textaligny{};
    float textscale{0.55f};
    int32_t textStyle{};
    int32_t gameMsgWindowIndex{};
    int32_t gameMsgWindowMode{};
    std::string text;
    int32_t itemFlags{};
    std::string mouseEnterText;
    std::string mouseExitText;
    std::string mouseEnter;
    std::string mouseExit;
    std::string action;
    std::string onAccept;
    std::string onFocus;
    std::string leaveFocus;
    std::string dvar;
    std::string dvarTest;
    std::string enableDvar;
    int32_t dvarFlags{};
    std::string focusSound;
    float special{};
    int32_t imageTrack{};
};

struct MenuDefSourceInfo
{
    std::string name;
    std::string sourceName;
    fs::path sourcePath;
    uint32_t line{};
    MenuWindowSourceInfo window;
    std::string font;
    int32_t fullScreen{};
    int32_t fontIndex{};
    int32_t cursorItem{};
    int32_t fadeCycle{};
    float fadeClamp{};
    float fadeAmount{};
    float fadeInAmount{};
    float blurRadius{};
    std::string onOpen;
    std::string onClose;
    std::string onESC;
    std::string allowedBinding;
    std::string soundName;
    int32_t imageTrack{};
    std::array<float, 4> focusColor{{1.0f, 1.0f, 1.0f, 1.0f}};
    std::array<float, 4> disableColor{{0.0f, 0.0f, 0.0f, 0.0f}};
    std::vector<MenuItemSourceInfo> items;
};

struct MenuFileInfo
{
    std::string sourceName;
    fs::path sourcePath;
    size_t fileBytes{};
    uint32_t lineCount{};
    uint32_t includeCount{};
    uint32_t defineCount{};
    uint32_t assetGlobalDefCount{};
    uint32_t menuDefCount{};
    uint32_t itemDefCount{};
    uint32_t parsedMenuDefCount{};
    uint32_t parsedItemDefCount{};
    uint32_t menusWithParsedItems{};
    uint32_t menuBackgroundHandleCount{};
    uint32_t itemBackgroundHandleCount{};
    uint32_t focusSoundHandleCount{};
    uint32_t menuScriptStringCount{};
    uint32_t itemScriptStringCount{};
    uint32_t loadMenuCount{};
    uint32_t localizeRefCount{};
    uint32_t materialRefCount{};
    uint32_t soundRefCount{};
    uint32_t missingIncludeCount{};
    uint32_t missingLoadMenuCount{};
    std::vector<std::string> includeRefs;
    std::vector<std::string> menuNames;
    std::vector<std::string> loadMenuRefs;
    std::vector<std::string> localizeRefs;
    std::vector<std::string> materialRefs;
    std::vector<std::string> soundRefs;
    std::vector<std::string> missingRefs;
    std::vector<MenuDefSourceInfo> parsedMenus;
};

struct GdtObjectInfo
{
    std::string name;
    std::string gdf;
    std::map<std::string, std::string> fields;
};


struct AccuracyGraphInfo
{
    std::string sourceName;
    fs::path sourcePath;
    std::string category;
    std::string name;
    uint32_t knotCount{};
    std::vector<std::array<float, 2>> knots;
};

struct AccuracyGraphCorpusInfo
{
    uint32_t filesRead{};
    uint32_t parseFailures{};
    uint32_t totalKnots{};
    uint32_t minKnots{};
    uint32_t maxKnots{};
    std::vector<std::string> graphSamples;
};

struct WeaponSourceInfo
{
    std::string sourceName;
    fs::path sourcePath;
    std::string objectName;
    std::string folderPrefix;
    std::string gdf;
    std::string weaponType;
    std::string weaponClass;
    std::string inventoryType;
    std::string displayName;
    std::map<std::string, std::string> fields;
    std::vector<std::string> hideTags;
    std::vector<std::pair<std::string, std::string>> notetrackSoundMap;
    std::string bounceSoundBase;
    std::array<std::string, 29> bounceSoundAliases{};
    uint32_t bounceSoundAliasCount{};
    uint32_t bounceSoundDefaultFallbackCount{};
    uint32_t bounceSoundMissingCount{};
    std::array<std::string, 2> accuracyGraphNames;
    std::array<AccuracyGraphInfo, 2> accuracyGraphs;
    std::array<bool, 2> hasAccuracyGraph{{false, false}};
    uint32_t fieldCount{};
    uint32_t modelRefCount{};
    uint32_t animRefCount{};
    uint32_t soundRefCount{};
    uint32_t fxRefCount{};
    uint32_t materialRefCount{};
    std::vector<std::string> modelRefs;
    std::vector<std::string> animRefs;
    std::vector<std::string> soundRefs;
    std::vector<std::string> fxRefs;
    std::vector<std::string> materialRefs;
    std::vector<std::string> missingModelRefs;
    std::vector<std::string> missingAnimRefs;
    std::vector<std::string> missingFxRefs;
    std::vector<std::string> unresolvedSoundRefs;
};

struct WeaponCorpusInfo
{
    uint32_t filesRead{};
    uint32_t objectCount{};
    uint32_t parseFailures{};
    uint32_t uniqueModelRefs{};
    uint32_t uniqueAnimRefs{};
    uint32_t uniqueSoundRefs{};
    uint32_t uniqueFxRefs{};
    uint32_t uniqueMaterialRefs{};
    uint32_t missingModelRefs{};
    uint32_t missingAnimRefs{};
    uint32_t missingFxRefs{};
    uint32_t weaponsWithHideTags{};
    uint32_t hideTagRefs{};
    uint32_t weaponsWithNotetrackMaps{};
    uint32_t notetrackSoundMapPairs{};
    uint32_t weaponsWithBounceSounds{};
    uint32_t uniqueBounceSoundBases{};
    uint32_t generatedBounceSoundAliases{};
    uint32_t bounceSoundDefaultFallbacks{};
    uint32_t bounceSoundMissingAliases{};
    uint32_t weaponsWithAccuracyGraphs{};
    uint32_t accuracyGraphRefs{};
    uint32_t missingAccuracyGraphRefs{};
    std::vector<std::string> weaponSamples;
    std::vector<std::string> missingModelSamples;
    std::vector<std::string> missingAnimSamples;
    std::vector<std::string> missingFxSamples;
    std::vector<std::string> bounceSoundSamples;
    std::vector<std::string> missingBounceSoundSamples;
    std::vector<std::string> missingAccuracyGraphSamples;
};

struct XAnimSourceInfo
{
    uint16_t version{};
    uint16_t numFramesOnDisk{};
    uint16_t numFrames{};
    uint16_t numBones{};
    uint8_t partFlags{};
    bool loop{};
    bool delta{};
    uint8_t assetType{};
    int16_t framerate{};
    uint8_t noteTrackCount{};
    uint32_t quatTracks{};
    uint32_t transTracks{};
    uint32_t simpleQuatBones{};
    uint32_t flipQuatBones{};
    bool deltaQuat{};
    bool deltaTrans{};
    size_t consumedBytes{};
    size_t fileBytes{};
    std::vector<std::string> boneSamples;
    std::vector<std::string> noteSamples;
};

BspInfo readBspInfo(const fs::path& root, const std::string& relPath);
BspCorpusInfo readBspCorpusInfo(const fs::path& root);
MapEntsInfo readMapEntsInfo(const fs::path& root, const std::string& relPath);
MapEntsFixtureCheck verifyMapEntsAgainstFixture(const fs::path& root, const std::string& zone, const std::string& language = "english");
MaterialSourceInfo readMaterialSourceInfo(const fs::path& root, const std::string& name);
StateMapSourceInfo readStateMapSourceInfo(const fs::path& root, const std::string& name);
StateMapCorpusInfo readStateMapCorpusInfo(const fs::path& root);
std::array<uint32_t, 2> remapStateBitsForStateMap(const StateMapSourceInfo& stateMap, uint16_t toolFlags, const std::array<uint32_t, 2>& refStateBits);
TechniqueSourceInfo readTechniqueSourceInfo(const fs::path& root, const std::string& name);
TechniqueCorpusInfo readTechniqueCorpusInfo(const fs::path& root);
ShaderProgramInfo resolveShaderProgramInfo(const fs::path& root, const std::string& shaderType, const std::string& declaredModel, const std::string& sourceName);
ShaderCacheCorpusInfo readShaderCacheCorpusInfo(const fs::path& root);
TechsetSourceInfo readTechsetSourceInfo(const fs::path& root, const std::string& name);
TechsetCorpusInfo readTechsetCorpusInfo(const fs::path& root);
FontSourceInfo readFontSourceInfo(const fs::path& root, const std::string& name, const std::string& language = "english");
FontCorpusInfo readFontCorpusInfo(const fs::path& root, const std::string& language = "english");
LightDefSourceInfo readLightDefSourceInfo(const fs::path& root, const std::string& name);
LightDefCorpusInfo readLightDefCorpusInfo(const fs::path& root);
PhysPresetSourceInfo readPhysPresetSourceInfo(const fs::path& root, const std::string& name);
PhysPresetCorpusInfo readPhysPresetCorpusInfo(const fs::path& root);
PhysCollmapSourceInfo readPhysCollmapSourceInfo(const fs::path& root, const std::string& name);
PhysCollmapCorpusInfo readPhysCollmapCorpusInfo(const fs::path& root);
XModelPartInfo readXModelPartInfo(const fs::path& root, const std::string& name);
XModelSourceInfo readXModelSourceInfo(const fs::path& root, const std::string& name);
XModelCorpusInfo readXModelCorpusInfo(const fs::path& root);
XModelSurfsInfo readXModelSurfsInfo(const fs::path& root, const std::string& name);
XModelPiecesInfo readXModelPiecesInfo(const fs::path& root, const std::string& name);
XAnimSourceInfo readXAnimSourceInfo(const fs::path& root, const std::string& name);
SoundAliasFileInfo readSoundAliasFileInfo(const fs::path& root, const std::string& name);
SoundWavInfo readSoundWavInfo(const fs::path& root, const std::string& name);
SoundWavCorpusInfo readSoundWavCorpusInfo(const fs::path& root);

FxSourceInfo readFxSourceInfo(const fs::path& root, const std::string& name);
ImpactFxTableInfo readImpactFxTableInfo(const fs::path& root, const std::string& name);
MenuFileInfo readMenuFileInfo(const fs::path& root, const std::string& name);
AccuracyGraphInfo readAccuracyGraphInfo(const fs::path& root, const std::string& spec);
AccuracyGraphCorpusInfo readAccuracyGraphCorpusInfo(const fs::path& root);
WeaponSourceInfo readWeaponSourceInfo(const fs::path& root, const std::string& name);
WeaponCorpusInfo readWeaponCorpusInfo(const fs::path& root);

void printBspInfo(const fs::path& root, const std::string& relPath);
void validateBsps(const fs::path& root);
void printMapEntsInfo(const fs::path& root, const std::string& relPath);
void printMapEntsFixtureCheck(const fs::path& root, const std::string& zone, const std::string& language = "english");
void printMaterialInfo(const fs::path& root, const std::string& name);
void printStateMapInfo(const fs::path& root, const std::string& name);
void validateStateMaps(const fs::path& root);
void printTechniqueInfo(const fs::path& root, const std::string& name);
void validateTechniques(const fs::path& root);
void printShaderBinInfo(const fs::path& root, const std::string& shaderType, const std::string& declaredModel, const std::string& sourceName);
void validateShaderBin(const fs::path& root);
void printTechsetInfo(const fs::path& root, const std::string& name);
void validateTechsets(const fs::path& root);
void printFontInfo(const fs::path& root, const std::string& name, const std::string& language = "english");
void validateFonts(const fs::path& root, const std::string& language = "english");
void validateMaterials(const fs::path& root);
void printLightDefInfo(const fs::path& root, const std::string& name);
void validateLightDefs(const fs::path& root);
void printPhysPresetInfo(const fs::path& root, const std::string& name);
void validatePhysPresets(const fs::path& root);
void printPhysCollmapInfo(const fs::path& root, const std::string& name);
void validatePhysCollmaps(const fs::path& root);
void printXModelInfo(const fs::path& root, const std::string& name);
void validateXModels(const fs::path& root);
void printXModelPartsInfo(const fs::path& root, const std::string& name);
void printXModelSurfsInfo(const fs::path& root, const std::string& name);
void validateXModelSurfs(const fs::path& root);
void printXModelPiecesInfo(const fs::path& root, const std::string& name);
void validateXModelPieces(const fs::path& root);
void printXAnimInfo(const fs::path& root, const std::string& name);
void validateXAnims(const fs::path& root);
void printSoundAliasInfo(const fs::path& root, const std::string& name);
void validateSoundAliases(const fs::path& root);
void printSoundWavInfo(const fs::path& root, const std::string& name);
void validateSoundWavs(const fs::path& root);

void printFxInfo(const fs::path& root, const std::string& name);
void validateFx(const fs::path& root);
void printImpactFxInfo(const fs::path& root, const std::string& name);
void validateImpactFx(const fs::path& root);
void printMenuFileInfo(const fs::path& root, const std::string& name);
void validateMenuFiles(const fs::path& root);
void printAccuracyGraphInfo(const fs::path& root, const std::string& spec);
void validateAccuracyGraphs(const fs::path& root);
void printWeaponInfo(const fs::path& root, const std::string& name);
void validateWeapons(const fs::path& root);

} // namespace iw3
