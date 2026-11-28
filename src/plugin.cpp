// FreeCameraSFSE: a floating camera that leaves the player exactly as they are (also seated or dancing in furniture).
// See free_camera.h and README.md for how it works.
#include "free_camera.h"
#include "logger.h"

#include "sfse/PluginAPI.h"
#include "sfse_common/sfse_version.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

#include <windows.h>

namespace
{
Logger g_logger;
FreeCamera::Config g_config;

std::string trimCopy(std::string value)
{
    auto isSpace = [](unsigned char ch) { return std::isspace(ch) != 0; };
    const auto begin = std::find_if_not(value.begin(), value.end(), isSpace);
    const auto end = std::find_if_not(value.rbegin(), value.rend(), isSpace).base();
    return begin >= end ? std::string{} : std::string(begin, end);
}

std::string toLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool parseBool(const std::string& value)
{
    const std::string v = toLowerAscii(value);
    return v == "1" || v == "true" || v == "yes" || v == "on";
}

float parseFloat(const std::string& value, float fallback, float lo, float hi)
{
    try {
        return std::clamp(std::stof(value), lo, hi);
    } catch (...) {
        return fallback;
    }
}

// A single character ("K"), or a virtual-key code ("0x24", "36").
int parseKey(const std::string& value, int fallback)
{
    if (value.size() == 1) {
        return std::toupper(static_cast<unsigned char>(value[0]));
    }
    try {
        return static_cast<int>(std::stoul(value, nullptr, 0));
    } catch (...) {
        return fallback;
    }
}

void applyIniConfig()
{
    const std::filesystem::path iniPath = std::filesystem::path("Data") / "SFSE" / "Plugins" / "FreeCameraSFSE.ini";
    std::ifstream stream(iniPath);
    if (!stream.is_open()) {
        g_logger.info("Config not found at " + iniPath.string() + ", using defaults.");
        return;
    }
    std::string line, section;
    while (std::getline(stream, line)) {
        std::string s = trimCopy(line);
        if (s.empty() || s[0] == ';' || s[0] == '#') continue;
        if (s.front() == '[' && s.back() == ']') {
            section = toLowerAscii(trimCopy(s.substr(1, s.size() - 2)));
            continue;
        }
        const std::size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = toLowerAscii(trimCopy(s.substr(0, eq)));
        std::string value = trimCopy(s.substr(eq + 1));
        if (const auto sc = value.find(';'); sc != std::string::npos) value = trimCopy(value.substr(0, sc));
        FreeCamera::Config& c = g_config;
        if (key == "loglevel") {
            if (!g_logger.setLevelFromString(value)) g_logger.warn("Invalid log level '" + value + "'.");
        } else if (section != "freecamera") {
            continue;
        } else if (key == "enabled") c.enabled = parseBool(value);
        else if (key == "toggle_key") c.toggleKey = parseKey(value, c.toggleKey);
        else if (key == "speed") c.speed = parseFloat(value, c.speed, 0.1f, 100.0f);
        else if (key == "mouse_sensitivity") c.mouseSensitivity = parseFloat(value, c.mouseSensitivity, 0.0001f, 0.05f);
        else if (key == "hide_hud") c.hideHud = parseBool(value);
        else g_logger.warn("Unknown [FreeCamera] key '" + key + "'.");
    }
}
}

extern "C"
{
__declspec(dllexport) SFSEPluginVersionData SFSEPlugin_Version = {
    SFSEPluginVersionData::kVersion,
    1,
    "FreeCameraSFSE",
    "comespm",
    SFSEPluginVersionData::kAddressIndependence_AddressLibraryV2,
    SFSEPluginVersionData::kStructureIndependence_NoStructs,
    { RUNTIME_VERSION_1_15_222, 0 },
    0,
    0,
    0
};
}

extern "C" __declspec(dllexport) bool SFSEPlugin_Load(const SFSEInterface* sfse)
{
    try {
        if (!g_logger.initialize()) {
            return false;
        }
        applyIniConfig();
        g_logger.info("FreeCameraSFSE load start.");
        if (!FreeCamera::install(sfse, g_logger, g_config)) {
            g_logger.error("FreeCameraSFSE: not installed; see the lines above.");
            return true;
        }
        g_logger.info("FreeCameraSFSE loaded.");
        return true;
    } catch (const std::exception& ex) {
        g_logger.error(std::string("Unhandled exception in SFSEPlugin_Load: ") + ex.what());
        return false;
    } catch (...) {
        g_logger.error("Unhandled unknown exception in SFSEPlugin_Load.");
        return false;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
