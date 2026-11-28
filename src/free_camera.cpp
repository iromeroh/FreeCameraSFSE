#include "free_camera.h"

#include "RE/P/PlayerCamera.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <windows.h>

namespace
{
using GetRawInputDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);

Logger* g_logger = nullptr;
FreeCamera::Config g_config;
GetRawInputDataFn g_realGetRawInputData = nullptr;

std::atomic<bool> g_active{ false };
std::atomic<long> g_mouseDx{ 0 };
std::atomic<long> g_mouseDy{ 0 };

// NiAVObject transforms: local rotation rows +0x40 (3 x float4), translate +0x70; world rotation rows +0x80,
// translate +0xB0. Column-vector convention: columns are the node's axes; the camera looks along its +Y column.
constexpr std::size_t kLocalRot = 0x40, kLocalPos = 0x70, kWorldRot = 0x80, kWorldPos = 0xB0;

// Menus show the mouse cursor; gameplay hides it.
bool menuMode()
{
    CURSORINFO ci{ sizeof(CURSORINFO) };
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING);
}

bool passThrough(USHORT vk)
{
    return vk == VK_ESCAPE || vk == VK_OEM_3 /* console ~ */ || vk == static_cast<USHORT>(g_config.toggleKey) ||
           vk == VK_F12;
}

// While the camera floats the game must not see movement or look input: mouse motion and buttons are zeroed, and
// every other key event is turned into a release of that key, so nothing gets pressed (and nothing sticks).
UINT WINAPI hookedGetRawInputData(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header)
{
    const UINT result = g_realGetRawInputData(input, command, data, size, header);
    if (!g_active.load(std::memory_order_relaxed) || command != RID_INPUT || !data || result == static_cast<UINT>(-1) ||
        result < sizeof(RAWINPUTHEADER)) {
        return result;
    }
    if (menuMode()) {
        return result;   // a menu is up (cursor shown): let it have the keys and the mouse
    }
    auto* raw = static_cast<RAWINPUT*>(data);
    if (raw->header.dwType == RIM_TYPEMOUSE) {
        auto& m = raw->data.mouse;
        if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            g_mouseDx.fetch_add(m.lLastX, std::memory_order_relaxed);
            g_mouseDy.fetch_add(m.lLastY, std::memory_order_relaxed);
        }
        m.lLastX = 0;
        m.lLastY = 0;
        m.usButtonFlags = 0;
        m.usButtonData = 0;
    } else if (raw->header.dwType == RIM_TYPEKEYBOARD) {
        auto& k = raw->data.keyboard;
        if (!passThrough(k.VKey)) {
            k.Flags |= RI_KEY_BREAK;
            k.Message = WM_KEYUP;
        }
    }
    return result;
}

bool patchImport(const char* dll, const char* function, void* replacement, void** original)
{
    auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), dll) != 0) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(byName->Name), function) != 0) continue;
            DWORD old = 0;
            VirtualProtect(&slots->u1.Function, sizeof(void*), PAGE_READWRITE, &old);
            *original = reinterpret_cast<void*>(slots->u1.Function);
            slots->u1.Function = reinterpret_cast<ULONGLONG>(replacement);
            VirtualProtect(&slots->u1.Function, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

bool readFloats(const void* base, std::size_t off, float* out, int n);
bool writeFloats(void* base, std::size_t off, const float* in, int n);

// --- scene graph helpers ---
// CommonLibSF's NiNode::children offset is wrong on 1.16.244. Find the children array structurally: a pointer field
// of the node whose entries are objects whose parent pointer (NiAVObject +0x38) is this node (a BSTArray-like
// layout); only the data pointer and how many leading entries pass the parent test are needed.
constexpr std::size_t kParent = 0x38;

void* readPtr(const void* base, std::size_t off)
{
    __try {
        return *reinterpret_cast<void* const*>(static_cast<const std::uint8_t*>(base) + off);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool isGameObject(const void* p)
{
    static const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    __try {
        const auto vt = *reinterpret_cast<const std::uintptr_t*>(p);
        return vt > base && vt < base + 0x8000000;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::size_t g_childArrayOffset = 0;   // offset of the data pointer in a NiNode, once found

int children(void* node, void** out, int max)
{
    auto collect = [&](std::size_t off) {
        void* data = readPtr(node, off);
        int n = 0;
        if (!data) return 0;
        for (int i = 0; i < 64 && n < max; ++i) {
            void* c = readPtr(data, 8 * i);
            if (!c) continue;
            if (!isGameObject(c) || readPtr(c, kParent) != node) break;
            out[n++] = c;
        }
        return n;
    };
    if (g_childArrayOffset) {
        return collect(g_childArrayOffset);
    }
    for (std::size_t off = 0x100; off <= 0x200; off += 8) {
        const int n = collect(off);
        if (n > 0) {
            g_childArrayOffset = off;
            char line[120];
            std::snprintf(line, sizeof(line), "[freecam] NiNode children data pointer at +%zX (%d children)", off, n);
            g_logger->info(line);
            return n;
        }
    }
    return 0;
}

void mul3(const float a[3][4], const float b[3][4], float out[3][4])
{
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
        out[i][3] = 0.0f;
    }
}

// world(child) = world(parent) * local(child), two levels deep (the render camera hangs below the root)
void propagate(void* node, const float rot[3][4], const float pos[3], int depth)
{
    void* kids[16];
    const int n = children(node, kids, 16);
    for (int k = 0; k < n; ++k) {
        float lrot[3][4]{}, lpos[3]{}, wrot[3][4]{}, wpos[3]{};
        if (!readFloats(kids[k], kLocalRot, &lrot[0][0], 12) || !readFloats(kids[k], kLocalPos, lpos, 3)) continue;
        mul3(rot, lrot, wrot);
        for (int i = 0; i < 3; ++i) {
            wpos[i] = rot[i][0] * lpos[0] + rot[i][1] * lpos[1] + rot[i][2] * lpos[2] + pos[i];
        }
        writeFloats(kids[k], kWorldRot, &wrot[0][0], 12);
        writeFloats(kids[k], kWorldPos, wpos, 3);
        if (depth < 2) propagate(kids[k], wrot, wpos, depth + 1);
    }
}

// --- engine camera state ---
// The renderer follows the active camera state, not the camera root's scene graph.
// Vanilla ToggleFlyCam (handler 0x1409FA920 -> 0x1409FA6A0) switches with PlayerCamera::SetCameraState
// 0x141E8D7B0 = ID 113409 (camera, state, flag) and separately pushes input context 0x13, which is what lets
// movement reach the player (and exit furniture). We switch the state only: no input context, and our raw-input
// filter keeps the player blind. CameraStates: 13 = kFreeWalk; PlayerCamera::cameraStates at +0x188 (8 bytes each).
using SetCameraStateFn = void (*)(void* camera, std::uint32_t state, bool flag, void* spare4, void* spare5);
constexpr std::uint32_t kFreeWalk = 13;
constexpr std::uint32_t kLeaveFreeCamera = 0x18;
constexpr std::size_t kCameraStates = 0x188;
constexpr std::size_t kStatePitch = 0x7C;   // FreeWalk state: pitch, then heading at +0x80

SetCameraStateFn setStateFunction()
{
    static REL::Relocation<SetCameraStateFn> fn{ REL::ID(113409) };
    return fn.get();
}

void* playerCamera()
{
    __try {
        return RE::PlayerCamera::GetSingleton();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool setCameraState(void* camera, std::uint32_t state)
{
    SetCameraStateFn fn = setStateFunction();
    __try {
        fn(camera, state, false, nullptr, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool firstPersonNow()
{
    __try {
        auto* camera = RE::PlayerCamera::GetSingleton();
        return camera && camera->IsInFirstPerson();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void restoreView(bool firstPerson)
{
    __try {
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (!camera) return;
        if (firstPerson) camera->ForceFirstPerson();
        else camera->ForceThirdPerson();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool inFreeWalk()
{
    __try {
        auto* camera = RE::PlayerCamera::GetSingleton();
        return camera && camera->currentState == camera->cameraStates[kFreeWalk];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* freeWalkState()
{
    void* camera = playerCamera();
    return camera ? readPtr(camera, kCameraStates + 8 * kFreeWalk) : nullptr;
}

std::size_t g_statePos = 0;   // offset of the FreeWalk state's position float3, found by matching the camera position
ULONGLONG g_findAt = 0;
bool g_prevFirstPerson = false;

std::size_t findPositionIn(void* state, const float want[3])
{
    for (std::size_t off = 0x08; off + 12 <= 0x300; off += 4) {
        float v[3]{};
        if (!readFloats(state, off, v, 3)) return 0;
        if (std::fabs(v[0] - want[0]) < 0.75f && std::fabs(v[1] - want[1]) < 0.75f && std::fabs(v[2] - want[2]) < 0.75f) {
            return off;
        }
    }
    return 0;
}

void dumpState(void* state)
{
    for (std::size_t off = 0; off < 0x180; off += 0x20) {
        float f[8]{};
        readFloats(state, off, f, 8);
        char line[220];
        std::snprintf(line, sizeof(line), "[freecam] state+%03zX: %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f", off,
                      f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
        g_logger->info(line);
    }
}

// --- HUD visibility (main thread) ---
// What the console's ToggleMenus (tm) does: UI::ShowMenus(ui, show) (ID 130443) sets UI +0x53A and queues the
// change for the renderer, then the menus-visible event (ID 130602) goes out on the dispatcher at ID 938533.
using ShowMenusFn = void (*)(void* ui, bool show);
using MenusVisibleEventFn = void (*)(void* dispatcher, bool show);
constexpr std::size_t kMenusVisible = 0x53A;

void* uiSingleton()
{
    static REL::Relocation<void**> ui{ REL::ID(937580) };
    return readPtr(ui.get(), 0);
}

bool menusVisible()
{
    void* ui = uiSingleton();
    std::uint8_t v = 1;
    if (ui) {
        __try {
            v = *(static_cast<const std::uint8_t*>(ui) + kMenusVisible);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return v != 0;
}

bool callShowMenus(ShowMenusFn show, MenusVisibleEventFn notify, void* ui, void* dispatcher, bool visible)
{
    __try {
        show(ui, visible);
        if (dispatcher) notify(dispatcher, visible);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void setMenusVisible(bool visible)
{
    static REL::Relocation<ShowMenusFn> show{ REL::ID(130443) };
    static REL::Relocation<MenusVisibleEventFn> notify{ REL::ID(130602) };
    static REL::Relocation<void**> dispatcher{ REL::ID(938533) };
    void* ui = uiSingleton();
    if (!ui || menusVisible() == visible) return;
    if (!callShowMenus(show.get(), notify.get(), ui, readPtr(dispatcher.get(), 0), visible)) {
        g_logger->warn("[freecam] showing / hiding the HUD failed");
    }
}

bool g_hudWasVisible = true;   // before the camera floated
bool g_hudHidden = false;      // we hid it
ULONGLONG g_menuSeen = 0;      // a menu / the console was opened or showed the cursor: when

// diagnostics: which camera state is current, the in-free-camera flag (+0x2E5), first person
void cameraNow(int& index, std::uint8_t& flag)
{
    __try {
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (camera) {
            for (int i = 0; i < static_cast<int>(RE::CameraState::kTotal); ++i) {
                if (camera->currentState == camera->cameraStates[i]) {
                    index = i;
                    break;
                }
            }
            flag = *(reinterpret_cast<const std::uint8_t*>(camera) + 0x2E5);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void cameraReport(const char* tag)
{
    int index = -1;
    std::uint8_t flag = 0xFF;
    cameraNow(index, flag);
    char line[160];
    std::snprintf(line, sizeof(line), "[freecam] %s: camera state %d, free-camera flag %u, first person %s", tag, index,
                  flag, firstPersonNow() ? "yes" : "no");
    g_logger->info(line);
}

ULONGLONG g_reportAt = 0;        // diagnostics: report the camera again a moment after leaving

// While floating: the HUD hidden, except while a menu or the console is up (they would be invisible too).
void updateHud(bool escape, bool console)
{
    if (!g_hudHidden) return;
    const ULONGLONG now = GetTickCount64();
    if (escape || console || menuMode()) g_menuSeen = now;
    const bool show = now - g_menuSeen < 600;
    setMenusVisible(show);
}

// --- camera state (main thread) ---
float g_pos[3]{};
float g_yaw = 0.0f, g_pitch = 0.0f;
ULONGLONG g_lastFrame = 0, g_lastLog = 0;
float g_written[3]{};
bool g_wroteOnce = false;

void* cameraRoot()
{
    __try {
        auto* camera = RE::PlayerCamera::GetSingleton();
        return camera && camera->cameraRoot ? camera->cameraRoot.get() : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool readFloats(const void* base, std::size_t off, float* out, int n)
{
    __try {
        std::memcpy(out, static_cast<const std::uint8_t*>(base) + off, sizeof(float) * n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool writeFloats(void* base, std::size_t off, const float* in, int n)
{
    __try {
        std::memcpy(static_cast<std::uint8_t*>(base) + off, in, sizeof(float) * n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool gameHasFocus()
{
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

bool down(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void start(void* root)
{
    float rot[3][4]{};
    readFloats(root, kWorldRot, &rot[0][0], 12);
    readFloats(root, kWorldPos, g_pos, 3);
    const float fx = rot[0][1], fy = rot[1][1], fz = rot[2][1];   // +Y column = view direction
    g_yaw = std::atan2(fx, fy);
    g_pitch = -std::asin(std::clamp(fz, -1.0f, 1.0f));
    g_mouseDx = 0;
    g_mouseDy = 0;
    g_wroteOnce = false;
    g_prevFirstPerson = firstPersonNow();
    g_menuSeen = 0;
    cameraReport("before");
    g_hudWasVisible = menusVisible();
    g_hudHidden = g_config.hideHud && g_hudWasVisible;
    if (g_hudHidden) setMenusVisible(false);
    void* camera = playerCamera();
    const bool switched = camera && setCameraState(camera, kFreeWalk);
    g_statePos = 0;
    g_findAt = GetTickCount64() + 150;   // let the state initialise from the current view
    g_active = true;
    g_logger->info(switched ? "[freecam] camera state -> FreeWalk (13)" : "[freecam] camera state switch FAILED");
    char line[160];
    std::snprintf(line, sizeof(line), "[freecam] ON at (%.2f, %.2f, %.2f) yaw %.1f pitch %.1f", g_pos[0], g_pos[1],
                  g_pos[2], g_yaw * 57.2958f, g_pitch * 57.2958f);
    g_logger->info(line);
}

void step(void* root, float dt)
{
    (void)root;
    void* state = freeWalkState();
    if (state && !g_statePos && GetTickCount64() >= g_findAt) {
        g_findAt = GetTickCount64() + 1000000;   // once per activation
        g_statePos = findPositionIn(state, g_pos);
        float ang[2]{};
        readFloats(state, kStatePitch, ang, 2);
        // the state's angles are the truth (Bethesda convention: heading +0x80, pitch +0x7C positive = down)
        g_pitch = std::remainder(ang[0], 6.2831853f);
        g_yaw = ang[1];
        char line[200];
        std::snprintf(line, sizeof(line), "[freecam] FreeWalk state %p: position at +%zX%s, heading %.1f pitch %.1f",
                      state, g_statePos, g_statePos ? "" : " (not found)", g_yaw * 57.2958f, g_pitch * 57.2958f);
        g_logger->info(line);
    }
    if (!state || !g_statePos) {
        return;
    }
    g_yaw += g_mouseDx.exchange(0) * g_config.mouseSensitivity;
    g_pitch += g_mouseDy.exchange(0) * g_config.mouseSensitivity;   // mouse down looks down
    g_pitch = std::clamp(g_pitch, -1.5f, 1.5f);
    const float ch = std::cos(g_yaw), sh = std::sin(g_yaw), cp = std::cos(g_pitch), sp = std::sin(g_pitch);
    const float fwd[3] = { sh * cp, ch * cp, -sp };
    const float right[3] = { ch, -sh, 0.0f };
    if (gameHasFocus()) {
        const float speed = g_config.speed * (down(VK_SHIFT) ? 4.0f : 1.0f) * dt;
        const float f = (down('W') ? 1.0f : 0.0f) - (down('S') ? 1.0f : 0.0f);
        const float r = (down('D') ? 1.0f : 0.0f) - (down('A') ? 1.0f : 0.0f);
        const float u = (down(VK_SPACE) ? 1.0f : 0.0f) - (down('C') ? 1.0f : 0.0f);
        for (int i = 0; i < 3; ++i) {
            g_pos[i] += (fwd[i] * f + right[i] * r) * speed;
        }
        g_pos[2] += u * speed;
    }
    const float ang[2] = { g_pitch, g_yaw };
    writeFloats(state, g_statePos, g_pos, 3);
    writeFloats(state, kStatePitch, ang, 2);
    const bool engineMoved = false;
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastLog >= 2000) {
        g_lastLog = now;
        char line[200];
        std::snprintf(line, sizeof(line), "[freecam] pos (%.2f, %.2f, %.2f) yaw %.1f pitch %.1f; engine rewrote root: %s",
                      g_pos[0], g_pos[1], g_pos[2], g_yaw * 57.2958f, g_pitch * 57.2958f, engineMoved ? "yes" : "no");
        g_logger->info(line);
    }
}

class Task : public SFSETaskInterface::ITaskDelegate
{
public:
    void Run() override { FreeCamera::frame(); }
    void Destroy() override {}
};
Task g_task;
}

bool FreeCamera::active()
{
    return g_active.load(std::memory_order_relaxed);
}

void FreeCamera::frame()
{
    static bool wasDown = false;
    const ULONGLONG now = GetTickCount64();
    const float dt = g_lastFrame ? (std::min)(0.1f, (now - g_lastFrame) / 1000.0f) : 0.016f;
    g_lastFrame = now;
    const bool pressed = gameHasFocus() && down(g_config.toggleKey);
    void* root = cameraRoot();
    if (g_reportAt && now >= g_reportAt) {
        g_reportAt = 0;
        cameraReport("1 s after leaving");
    }
    if (pressed && !wasDown) {
        if (g_active) {
            g_active = false;
            void* camera = playerCamera();
            // ToggleFreeCameraMode(camera, 0x18) is the exit: it clears the in-free-camera flag (+0x2E5) and restores
            // the previous camera. Any other state while free re-enters free camera with the flag still set, which
            // keeps routing movement to the camera.
            if (camera) setCameraState(camera, kLeaveFreeCamera);
            if (inFreeWalk()) restoreView(g_prevFirstPerson);
            if (g_hudHidden) setMenusVisible(g_hudWasVisible);
            g_hudHidden = false;
            g_logger->info(g_prevFirstPerson ? "[freecam] OFF (back to first person)" : "[freecam] OFF (back to third person)");
            cameraReport("after leaving");
            g_reportAt = now + 1000;
        } else if (root) {
            start(root);
        }
    }
    wasDown = pressed;
    static bool escWas = false, consoleWas = false;
    const bool focus = gameHasFocus();
    const bool esc = focus && down(VK_ESCAPE), console = focus && down(VK_OEM_3);
    if (g_active) updateHud(esc && !escWas, console && !consoleWas);
    escWas = esc;
    consoleWas = console;
    if (g_active && root && !menuMode()) {
        step(root, dt);
    }
}

bool FreeCamera::install(const SFSEInterface* sfse, Logger& logger, const Config& config)
{
    g_logger = &logger;
    g_config = config;
    if (!config.enabled) {
        return true;
    }
    void* original = nullptr;
    if (!patchImport("USER32.dll", "GetRawInputData", reinterpret_cast<void*>(&hookedGetRawInputData), &original)) {
        logger.warn("[freecam] GetRawInputData import not found: floating camera off");
        return false;
    }
    g_realGetRawInputData = reinterpret_cast<GetRawInputDataFn>(original);
    auto* tasks = static_cast<SFSETaskInterface*>(sfse->QueryInterface(kInterface_Task));
    if (!tasks || !tasks->AddTaskPermanent) {
        logger.warn("[freecam] SFSE task interface unavailable: floating camera off");
        return false;
    }
    tasks->AddTaskPermanent(&g_task);
    logger.info("[freecam] ready (toggle with the configured key)");
    return true;
}
