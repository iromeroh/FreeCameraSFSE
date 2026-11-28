#pragma once

#include "logger.h"

#include "sfse/PluginAPI.h"

// Floating camera that leaves the player exactly as they are (also in furniture animations).
//
// Vanilla `tfc` feeds movement to the player, which exits furniture even with controls disabled. Here the game
// never sees the input: Starfield reads keyboard and mouse only through Raw Input (GetRawInputData is its only input
// import), so while the camera floats our import-table wrapper hands the game zeroed mouse motion/buttons and ignored
// keys (except Esc, the console key, the toggle key and F12), and the camera is driven from the captured mouse motion
// and the movement keys.
namespace FreeCamera
{
struct Config
{
    bool enabled{ true };
    int toggleKey{ 0x24 };          // Home
    float speed{ 3.0f };            // metres per second (Shift x4)
    float mouseSensitivity{ 0.0025f };   // radians per mouse count
    bool hideHud{ true };           // hide the HUD while the camera floats (menus still show)
};

bool install(const SFSEInterface* sfse, Logger& logger, const Config& config);

// True while the camera floats.
bool active();

// Main-thread task, every frame: toggle key, camera motion, writes.
void frame();
}
