#include "fastfile.hpp"
#include "linker_cli.hpp"
#include "zone_csv.hpp"
#include "source_builder.hpp"
#include "source_inspect.hpp"
#include "zone_audit.hpp"

#include <exception>
#include <iostream>
#include <string>

namespace
{

void usage()
{
    std::cout <<
        "linker_pc reimplementation compatibility build\n"
        "\n"
        "Original-style linker mode:\n"
        "  linker_pc [-language <language>] [-compress] [-cleanup] [options] <zone> [zone...]\n"
        "\n"
        "Supported original options:\n"
        "  -language <name>          Target language folder. Default: english.\n"
        "  -compress                 Accepted for compatibility. IW3 unsigned FFs are zlib-compressed.\n"
        "  -cleanup                  Remove temporary zone_source/_internal*.csv files.\n"
        "  -verbose                  Print parsed zone_source and asset summaries.\n"
        "  -summary / -nosummary     Enable or disable summary output.\n"
        "  -nopause                  Accepted for batch compatibility.\n"
        "  -noauth / -auth           Accepted; only unsigned IWffu100 output is emitted.\n"
        "  -nolocalizedassets        Skip localize rows while parsing zone_source CSV.\n"
        "  -nofiltercolor            Accepted for compatibility.\n"
        "  -sndmemoryusage           Accepted for compatibility.\n"
        "  -warnNullSounds           Accepted for compatibility.\n"
        "  -mapEntsFileName <file>   Accepted for compatibility.\n"
        "\n"
        "Extra diagnostic commands:\n"
        "  --root <path> may be used with original-style mode when not running from bin/.\n"
        "  --info <file.ff>\n"
        "  --roundtrip <in.ff> <out.ff> [--verify]\n"
        "  --verify-root <cod4mw_modtools_v1>\n"
        "  --inspect-zone <cod4mw_modtools_v1> <zone>\n"
        "  --validate-zone-sources <cod4mw_modtools_v1>\n"
        "  --build-fixture <cod4mw_modtools_v1> <zone> <out.ff> [--verify]\n"
        "  --build-source <cod4mw_modtools_v1> <zone> <out.ff> [--language <name>] [--verify]\n"
        "  --inspect-bsp <cod4mw_modtools_v1> <raw bsp path>\n"
        "  --validate-bsps <cod4mw_modtools_v1>\n"
        "  --inspect-mapents <cod4mw_modtools_v1> <raw bsp path>\n"
        "  --verify-mapents <cod4mw_modtools_v1> <zone> [--language <name>]\n"
        "  --inspect-material <cod4mw_modtools_v1> <name>\n"
        "  --validate-materials <cod4mw_modtools_v1>\n"
        "  --inspect-statemap <cod4mw_modtools_v1> <name>\n"
        "  --validate-statemaps <cod4mw_modtools_v1>\n"
        "  --inspect-technique <cod4mw_modtools_v1> <name>\n"
        "  --validate-techniques <cod4mw_modtools_v1>\n"
        "  --inspect-techset <cod4mw_modtools_v1> <name>\n"
        "  --validate-techsets <cod4mw_modtools_v1>\n"
        "  --inspect-font <cod4mw_modtools_v1> <name> [--language <name>]\n"
        "  --validate-fonts <cod4mw_modtools_v1> [--language <name>]\n"
        "  --inspect-lightdef <cod4mw_modtools_v1> <name>\n"
        "  --validate-lightdefs <cod4mw_modtools_v1>\n"
        "  --inspect-physpreset <cod4mw_modtools_v1> <name>\n"
        "  --validate-physpresets <cod4mw_modtools_v1>\n"
        "  --inspect-physcollmap <cod4mw_modtools_v1> <name>\n"
        "  --validate-physcollmaps <cod4mw_modtools_v1>\n"
        "  --inspect-xmodel <cod4mw_modtools_v1> <name>\n"
        "  --validate-xmodels <cod4mw_modtools_v1>\n"
        "  --inspect-xmodelparts <cod4mw_modtools_v1> <name>\n"
        "  --inspect-xmodelsurfs <cod4mw_modtools_v1> <name>\n"
        "  --validate-xmodelsurfs <cod4mw_modtools_v1>\n"
        "  --inspect-xmodelpieces <cod4mw_modtools_v1> <name>\n"
        "  --validate-xmodelpieces <cod4mw_modtools_v1>\n"
        "  --inspect-xanim <cod4mw_modtools_v1> <name>\n"
        "  --validate-xanims <cod4mw_modtools_v1>\n"
        "  --inspect-soundalias <cod4mw_modtools_v1> <name|file.csv>\n"
        "  --validate-soundaliases <cod4mw_modtools_v1>\n"
        "  --inspect-wav <cod4mw_modtools_v1> <sound path.wav>\n"
        "  --validate-wavs <cod4mw_modtools_v1>\n"
        "  --inspect-fx <cod4mw_modtools_v1> <name>\n"
        "  --validate-fx <cod4mw_modtools_v1>\n"
        "  --inspect-impactfx <cod4mw_modtools_v1> <name|path.csv>\n"
        "  --validate-impactfx <cod4mw_modtools_v1>\n"
        "  --inspect-menufile <cod4mw_modtools_v1> <ui path>\n"
        "  --validate-menufiles <cod4mw_modtools_v1>\n"
        "  --inspect-accuracy <cod4mw_modtools_v1> <aivsai/name|aivsplayer/name>\n"
        "  --validate-accuracy <cod4mw_modtools_v1>\n"
        "  --inspect-weapon <cod4mw_modtools_v1> <sp/name|mp/name>\n"
        "  --validate-weapons <cod4mw_modtools_v1>\n"
        "  --audit-zone-assets <cod4mw_modtools_v1> <zone> [--language <name>]\n";
}

bool isDiagnosticCommand(const std::string& cmd)
{
    return cmd == "--help" || cmd == "-help" || cmd == "/?" || cmd == "--info" ||
           cmd == "--roundtrip" || cmd == "--verify-root" || cmd == "--inspect-zone" ||
           cmd == "--validate-zone-sources" ||
           cmd == "--build-fixture" || cmd == "--build-source" || cmd == "--inspect-bsp" || cmd == "--validate-bsps" || cmd == "--inspect-mapents" ||
           cmd == "--verify-mapents" || cmd == "--inspect-material" || cmd == "--validate-materials" ||
           cmd == "--inspect-statemap" || cmd == "--validate-statemaps" ||
           cmd == "--inspect-technique" || cmd == "--validate-techniques" ||
           cmd == "--inspect-shaderbin" || cmd == "--validate-shaderbin" ||
           cmd == "--inspect-techset" || cmd == "--validate-techsets" ||
           cmd == "--inspect-font" || cmd == "--validate-fonts" ||
           cmd == "--inspect-lightdef" || cmd == "--validate-lightdefs" ||
           cmd == "--inspect-physpreset" || cmd == "--validate-physpresets" ||
           cmd == "--inspect-physcollmap" || cmd == "--validate-physcollmaps" ||
           cmd == "--inspect-xmodel" || cmd == "--validate-xmodels" || cmd == "--inspect-xmodelparts" ||
           cmd == "--inspect-xmodelsurfs" || cmd == "--validate-xmodelsurfs" ||
           cmd == "--inspect-xmodelpieces" || cmd == "--validate-xmodelpieces" || cmd == "--inspect-xanim" ||
           cmd == "--validate-xanims" || cmd == "--inspect-soundalias" ||
           cmd == "--validate-soundaliases" || cmd == "--inspect-fx" ||
           cmd == "--validate-fx" || cmd == "--inspect-impactfx" ||
           cmd == "--validate-impactfx" || cmd == "--inspect-menufile" ||
           cmd == "--validate-menufiles" || cmd == "--inspect-accuracy" ||
           cmd == "--validate-accuracy" || cmd == "--inspect-weapon" ||
           cmd == "--validate-weapons" || cmd == "--inspect-wav" ||
           cmd == "--validate-wavs" || cmd == "--audit-zone-assets";
}

void inspectZoneCsv(const iw3::fs::path& root, const std::string& zone)
{
    const auto graph = iw3::loadZoneGraph(root, zone);
    iw3::printZoneGraphSummary(graph);
}

void buildFixture(const iw3::fs::path& root, const std::string& zone, const iw3::fs::path& out, bool verify)
{
    const iw3::fs::path fixture = root / "zone" / "english" / (zone + ".ff");
    if (!iw3::fs::exists(fixture))
        throw std::runtime_error("no existing fixture fastfile found: " + fixture.string());
    iw3::roundTripFile(fixture, out, verify);
}

void buildSource(const iw3::fs::path& root, const std::string& zone, const iw3::fs::path& out,
                 const std::string& language, bool verify)
{
    const auto result = iw3::buildSimpleSourceZone(root, language, zone);
    iw3::writeFile(out, result.fastfile);
    if (verify)
    {
        const auto info = iw3::parseInfo(result.fastfile);
        if (info.assetList.assetCount != result.assetCount)
            throw std::runtime_error("verification failed: asset count mismatch after writing source fastfile");
    }
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        if (argc < 2)
        {
            usage();
            return 2;
        }

        const std::string cmd = argv[1];
        if (!isDiagnosticCommand(cmd))
        {
            const auto options = iw3::parseOriginalLinkerArgs(argc, argv, 1);
            iw3::runOriginalLinkerMode(options, argv[0]);
            return 0;
        }

        if ((cmd == "--help" || cmd == "-help" || cmd == "/?") && argc == 2)
        {
            usage();
            return 0;
        }
        if (cmd == "--info" && argc == 3)
        {
            iw3::printInfo(argv[2]);
            return 0;
        }
        if (cmd == "--roundtrip" && (argc == 4 || argc == 5))
        {
            const bool verify = (argc == 5 && std::string(argv[4]) == "--verify");
            if (argc == 5 && !verify)
                throw std::runtime_error("unknown option for --roundtrip: " + std::string(argv[4]));
            iw3::roundTripFile(argv[2], argv[3], verify);
            return 0;
        }
        if (cmd == "--verify-root" && argc == 3)
        {
            iw3::verifyRoot(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-zone" && argc == 4)
        {
            inspectZoneCsv(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-zone-sources" && argc == 3)
        {
            iw3::validateZoneSources(argv[2]);
            return 0;
        }
        if (cmd == "--build-fixture" && (argc == 5 || argc == 6))
        {
            const bool verify = (argc == 6 && std::string(argv[5]) == "--verify");
            if (argc == 6 && !verify)
                throw std::runtime_error("unknown option for --build-fixture: " + std::string(argv[5]));
            buildFixture(argv[2], argv[3], argv[4], verify);
            return 0;
        }


        if (cmd == "--inspect-bsp" && argc == 4)
        {
            iw3::printBspInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-bsps" && argc == 3)
        {
            iw3::validateBsps(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-mapents" && argc == 4)
        {
            iw3::printMapEntsInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--verify-mapents" && argc >= 4)
        {
            std::string language = "english";
            for (int i = 4; i < argc; ++i)
            {
                const std::string arg = argv[i];
                if (arg == "--language")
                {
                    if (i + 1 >= argc)
                        throw std::runtime_error("missing value for --language");
                    language = argv[++i];
                }
                else
                {
                    throw std::runtime_error("unknown option for --verify-mapents: " + arg);
                }
            }
            iw3::printMapEntsFixtureCheck(argv[2], argv[3], language);
            return 0;
        }
        if (cmd == "--inspect-material" && argc == 4)
        {
            iw3::printMaterialInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-materials" && argc == 3)
        {
            iw3::validateMaterials(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-statemap" && argc == 4)
        {
            iw3::printStateMapInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-statemaps" && argc == 3)
        {
            iw3::validateStateMaps(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-technique" && argc == 4)
        {
            iw3::printTechniqueInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-techniques" && argc == 3)
        {
            iw3::validateTechniques(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-shaderbin" && argc == 6)
        {
            iw3::printShaderBinInfo(argv[2], argv[3], argv[4], argv[5]);
            return 0;
        }
        if (cmd == "--validate-shaderbin" && argc == 3)
        {
            iw3::validateShaderBin(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-techset" && argc == 4)
        {
            iw3::printTechsetInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-techsets" && argc == 3)
        {
            iw3::validateTechsets(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-font" && argc >= 4)
        {
            std::string language = "english";
            for (int i = 4; i < argc; ++i)
            {
                const std::string arg = argv[i];
                if (arg == "--language")
                {
                    if (i + 1 >= argc)
                        throw std::runtime_error("missing value for --language");
                    language = argv[++i];
                }
                else
                {
                    throw std::runtime_error("unknown option for --inspect-font: " + arg);
                }
            }
            iw3::printFontInfo(argv[2], argv[3], language);
            return 0;
        }
        if (cmd == "--validate-fonts" && argc >= 3)
        {
            std::string language = "english";
            for (int i = 3; i < argc; ++i)
            {
                const std::string arg = argv[i];
                if (arg == "--language")
                {
                    if (i + 1 >= argc)
                        throw std::runtime_error("missing value for --language");
                    language = argv[++i];
                }
                else
                {
                    throw std::runtime_error("unknown option for --validate-fonts: " + arg);
                }
            }
            iw3::validateFonts(argv[2], language);
            return 0;
        }
        if (cmd == "--inspect-lightdef" && argc == 4)
        {
            iw3::printLightDefInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-lightdefs" && argc == 3)
        {
            iw3::validateLightDefs(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-physpreset" && argc == 4)
        {
            iw3::printPhysPresetInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-physpresets" && argc == 3)
        {
            iw3::validatePhysPresets(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-physcollmap" && argc == 4)
        {
            iw3::printPhysCollmapInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-physcollmaps" && argc == 3)
        {
            iw3::validatePhysCollmaps(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-xmodel" && argc == 4)
        {
            iw3::printXModelInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-xmodels" && argc == 3)
        {
            iw3::validateXModels(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-xmodelparts" && argc == 4)
        {
            iw3::printXModelPartsInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--inspect-xmodelsurfs" && argc == 4)
        {
            iw3::printXModelSurfsInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-xmodelsurfs" && argc == 3)
        {
            iw3::validateXModelSurfs(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-xmodelpieces" && argc == 4)
        {
            iw3::printXModelPiecesInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-xmodelpieces" && argc == 3)
        {
            iw3::validateXModelPieces(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-xanim" && argc == 4)
        {
            iw3::printXAnimInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-xanims" && argc == 3)
        {
            iw3::validateXAnims(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-soundalias" && argc == 4)
        {
            iw3::printSoundAliasInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-soundaliases" && argc == 3)
        {
            iw3::validateSoundAliases(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-wav" && argc == 4)
        {
            iw3::printSoundWavInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-wavs" && argc == 3)
        {
            iw3::validateSoundWavs(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-fx" && argc == 4)
        {
            iw3::printFxInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-fx" && argc == 3)
        {
            iw3::validateFx(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-impactfx" && argc == 4)
        {
            iw3::printImpactFxInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-impactfx" && argc == 3)
        {
            iw3::validateImpactFx(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-menufile" && argc == 4)
        {
            iw3::printMenuFileInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-menufiles" && argc == 3)
        {
            iw3::validateMenuFiles(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-accuracy" && argc == 4)
        {
            iw3::printAccuracyGraphInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-accuracy" && argc == 3)
        {
            iw3::validateAccuracyGraphs(argv[2]);
            return 0;
        }
        if (cmd == "--inspect-weapon" && argc == 4)
        {
            iw3::printWeaponInfo(argv[2], argv[3]);
            return 0;
        }
        if (cmd == "--validate-weapons" && argc == 3)
        {
            iw3::validateWeapons(argv[2]);
            return 0;
        }
        if (cmd == "--audit-zone-assets" && argc >= 4)
        {
            std::string language = "english";
            for (int i = 4; i < argc; ++i)
            {
                const std::string arg = argv[i];
                if (arg == "--language")
                {
                    if (i + 1 >= argc)
                        throw std::runtime_error("missing value for --language");
                    language = argv[++i];
                }
                else
                {
                    throw std::runtime_error("unknown option for --audit-zone-assets: " + arg);
                }
            }
            iw3::printZoneAssetAudit(argv[2], argv[3], language);
            return 0;
        }

        if (cmd == "--build-source" && argc >= 5)
        {
            std::string language = "english";
            bool verify = false;
            for (int i = 5; i < argc; ++i)
            {
                const std::string arg = argv[i];
                if (arg == "--verify")
                {
                    verify = true;
                }
                else if (arg == "--language")
                {
                    if (i + 1 >= argc)
                        throw std::runtime_error("missing value for --language");
                    language = argv[++i];
                }
                else
                {
                    throw std::runtime_error("unknown option for --build-source: " + arg);
                }
            }
            buildSource(argv[2], argv[3], argv[4], language, verify);
            return 0;
        }

        usage();
        return 2;
    }
    catch (const std::exception& e)
    {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 1;
    }
}
