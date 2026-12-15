#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "scripthook.h" // From GameXueRen/grw-scripthook
#include "vignette_dx11.h"

SH_REQUIRES_API(SH_API_VERSION);

namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr const char* kPluginTitle = "Squad Suppression Mod";

// Dynamically resolved exports from dinput8.dll (no import .lib required)
struct ShApi {
    decltype(&::ShPluginBlacklist)         PluginBlacklist         = nullptr;
    decltype(&::ShPluginAllowed)           PluginAllowed           = nullptr;
    decltype(&::ShInDrone)                 InDrone                 = nullptr;
    decltype(&::ShInLoadout)               InLoadout               = nullptr;
    decltype(&::ShInMap)                   InMap                   = nullptr;
    decltype(&::ShInBinocular)             InBinocular             = nullptr;
    decltype(&::ShInPauseMenu)             InPauseMenu             = nullptr;
    decltype(&::ShGetPlayer)               GetPlayer               = nullptr;
    decltype(&::ShGetEntityTransform)      GetEntityTransform      = nullptr;
    decltype(&::ShGetEntityKind)           GetEntityKind           = nullptr;
    decltype(&::ShRegisterFrameCallback)   RegisterFrameCallback   = nullptr;
    decltype(&::ShUnregisterFrameCallback) UnregisterFrameCallback = nullptr;
    decltype(&::ShHitHookInstall)          HitHookInstall          = nullptr;
    decltype(&::ShHitHookReady)            HitHookReady            = nullptr;
    decltype(&::ShOnHit)                   OnHit                   = nullptr;
    decltype(&::ShOffHit)                  OffHit                  = nullptr;
    decltype(&::ShMenuCreate)              MenuCreate              = nullptr;
    decltype(&::ShMenuToggle)              MenuToggle              = nullptr;
    decltype(&::ShMenuSetValue)            MenuSetValue            = nullptr;
    decltype(&::ShMenuDestroy)             MenuDestroy             = nullptr;
    decltype(&::ShMenuIsOpen)              MenuIsOpen              = nullptr;
    decltype(&::ShDrawAdd)                 DrawAdd                 = nullptr;
    decltype(&::ShDrawDel)                 DrawDel                 = nullptr;
    decltype(&::ShDrawShow)                DrawShow                = nullptr;
    decltype(&::ShDrawText)                DrawText                = nullptr;
    decltype(&::ShDrawSpacing)             DrawSpacing             = nullptr;
    decltype(&::ShDrawSeparator)           DrawSeparator           = nullptr;
    decltype(&::ShDrawRect)                DrawRect                = nullptr;
    decltype(&::ShDrawButton)              DrawButton              = nullptr;
    decltype(&::ShDrawToggle)              DrawToggle              = nullptr;
    decltype(&::ShDrawSlider)              DrawSlider              = nullptr;
    decltype(&::ShCameraHookInstall)       CameraHookInstall       = nullptr;
    decltype(&::ShCameraReady)             CameraReady             = nullptr;
    decltype(&::ShGetCamera)               GetCamera               = nullptr;
    decltype(&::ShCameraAngles)            CameraAngles            = nullptr;
    decltype(&::ShCameraReleaseFields)     CameraReleaseFields     = nullptr;
    decltype(&::ShCameraApply)             CameraApply             = nullptr;
    decltype(&::ShFovEngine)               FovEngine               = nullptr;
};

ShApi g_sh;

template <typename Fn>
bool ResolveSh(HMODULE mod, Fn& out, const char* name) {
    out = reinterpret_cast<Fn>(GetProcAddress(mod, name));
    return out != nullptr;
}

bool InitShApi() {
    HMODULE mod = GetModuleHandleA("dinput8.dll");
    if (!mod) return false;

    bool ok = true;
    ok &= ResolveSh(mod, g_sh.PluginBlacklist,         "ShPluginBlacklist");
    ok &= ResolveSh(mod, g_sh.PluginAllowed,           "ShPluginAllowed");
    ok &= ResolveSh(mod, g_sh.InDrone,                 "ShInDrone");
    ok &= ResolveSh(mod, g_sh.InLoadout,               "ShInLoadout");
    ok &= ResolveSh(mod, g_sh.InMap,                   "ShInMap");
    ok &= ResolveSh(mod, g_sh.InBinocular,             "ShInBinocular");
    ok &= ResolveSh(mod, g_sh.InPauseMenu,             "ShInPauseMenu");
    ok &= ResolveSh(mod, g_sh.GetPlayer,               "ShGetPlayer");
    ok &= ResolveSh(mod, g_sh.GetEntityTransform,      "ShGetEntityTransform");
    ok &= ResolveSh(mod, g_sh.GetEntityKind,           "ShGetEntityKind");
    ok &= ResolveSh(mod, g_sh.RegisterFrameCallback,   "ShRegisterFrameCallback");
    ok &= ResolveSh(mod, g_sh.UnregisterFrameCallback, "ShUnregisterFrameCallback");
    ok &= ResolveSh(mod, g_sh.HitHookInstall,          "ShHitHookInstall");
    ok &= ResolveSh(mod, g_sh.HitHookReady,            "ShHitHookReady");
    ok &= ResolveSh(mod, g_sh.OnHit,                   "ShOnHit");
    ok &= ResolveSh(mod, g_sh.OffHit,                  "ShOffHit");
    ok &= ResolveSh(mod, g_sh.MenuCreate,              "ShMenuCreate");
    ok &= ResolveSh(mod, g_sh.MenuToggle,              "ShMenuToggle");
    ok &= ResolveSh(mod, g_sh.MenuSetValue,            "ShMenuSetValue");
    ok &= ResolveSh(mod, g_sh.MenuDestroy,             "ShMenuDestroy");
    ok &= ResolveSh(mod, g_sh.MenuIsOpen,              "ShMenuIsOpen");
    ok &= ResolveSh(mod, g_sh.DrawAdd,                 "ShDrawAdd");
    ok &= ResolveSh(mod, g_sh.DrawDel,                 "ShDrawDel");
    ok &= ResolveSh(mod, g_sh.DrawShow,                "ShDrawShow");
    ok &= ResolveSh(mod, g_sh.DrawText,                "ShDrawText");
    ok &= ResolveSh(mod, g_sh.DrawSpacing,             "ShDrawSpacing");
    ResolveSh(mod, g_sh.DrawSeparator,                 "ShDrawSeparator");
    ok &= ResolveSh(mod, g_sh.DrawRect,                "ShDrawRect");
    ResolveSh(mod, g_sh.DrawButton,                    "ShDrawButton");
    ok &= ResolveSh(mod, g_sh.DrawToggle,              "ShDrawToggle");
    ok &= ResolveSh(mod, g_sh.DrawSlider,              "ShDrawSlider");
    ok &= ResolveSh(mod, g_sh.CameraHookInstall,       "ShCameraHookInstall");
    ok &= ResolveSh(mod, g_sh.CameraReady,             "ShCameraReady");
    ok &= ResolveSh(mod, g_sh.GetCamera,               "ShGetCamera");
    ok &= ResolveSh(mod, g_sh.CameraAngles,            "ShCameraAngles");
    ok &= ResolveSh(mod, g_sh.CameraReleaseFields,     "ShCameraReleaseFields");
    ok &= ResolveSh(mod, g_sh.CameraApply,             "ShCameraApply");
    ok &= ResolveSh(mod, g_sh.FovEngine,               "ShFovEngine");
    return ok;
}

// --- Live Tunable Settings ---
std::atomic<bool>  g_enabled{true};
std::atomic<float> g_maxRadius{3.5f};        // Meters from head/camera to trigger suppression
std::atomic<float> g_buildRate{0.30f};       // Suppression added per close round
std::atomic<float> g_decayRate{0.22f};       // Suppression lost per second
std::atomic<float> g_holdDuration{0.55f};    // Delay before decay begins (seconds)
std::atomic<float> g_flinchStrength{1.0f};   // Multiplier for camera roll/pitch kick
std::atomic<float> g_swayStrength{1.0f};     // Multiplier for sustained aim sway
std::atomic<float> g_fovPunchStrength{3.5f}; // Degrees of FOV narrowing at max suppression

// --- Live Tunable Vignette Settings ---
std::atomic<bool>  g_vigEnabled{true};
std::atomic<bool>  g_vigPreview{false};      // Temporary live preview for tuning in safe areas
std::atomic<float> g_vigIntensity{0.78f};    // Max corner alpha (0.0 - 1.0)
std::atomic<float> g_vigRadius{0.45f};       // Inner clear radius at max suppression (0.15 - 0.95)
std::atomic<float> g_vigSoftness{0.38f};     // Edge feathering width (0.05 - 0.80)
std::atomic<float> g_vigCurve{1.0f};         // Response curve exponent (0.50 - 2.50)
std::atomic<float> g_vigPulse{0.15f};        // Subtle heartbeat pulse (0.0 - 1.0)
std::atomic<float> g_vigColorR{0.0f};        // Tint R (0.0 - 1.0)
std::atomic<float> g_vigColorG{0.0f};        // Tint G (0.0 - 1.0)
std::atomic<float> g_vigColorB{0.0f};        // Tint B (0.0 - 1.0)
float              g_vigTimeSec = 0.0f;

// --- Runtime State (guarded by g_stateLock where shared across threads) ---
CRITICAL_SECTION g_stateLock;
bool             g_lockInit    = false;
bool             g_apiReady    = false;
float            g_suppression = 0.0f;       // 0.0 (calm) -> 1.0 (fully pinned)
float            g_holdTimer   = 0.0f;
float            g_flinchPitch = 0.0f;       // Degrees
float            g_flinchRoll  = 0.0f;       // Degrees

// Game-thread only state
float            g_swayPhase      = 0.0f;
float            g_lastPitchOff   = 0.0f;    // Radians applied on previous frame
float            g_lastYawOff     = 0.0f;    // Radians applied on previous frame
bool             g_rotOwned       = false;
bool             g_fovOwned       = false;
bool             g_hooksAttempted = false;
LARGE_INTEGER    g_qpcFreq        = {};
LARGE_INTEGER    g_lastFrameTime  = {};
bool             g_timerInit      = false;

// UI handles
uint32_t         g_menuId         = 0;

// --- INI Persistence ---
char             g_iniPath[MAX_PATH]    = {};
std::atomic<bool> g_configDirty{false};
std::atomic<ULONGLONG> g_lastConfigEditTick{0};

// --- Shared Memory for Optional ReShade Vignette/Blur ---
HANDLE           g_hMapFile       = nullptr;
float*           g_pSharedSupp    = nullptr;

void InitSharedMemory() {
    g_hMapFile = CreateFileMappingA(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(float),
        "Local\\GRW_SuppressionLevel"
    );
    if (g_hMapFile) {
        g_pSharedSupp = static_cast<float*>(
            MapViewOfFile(g_hMapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(float))
        );
        if (g_pSharedSupp) {
            *g_pSharedSupp = 0.0f;
        }
    }
}

void CleanupSharedMemory() {
    if (g_pSharedSupp) {
        UnmapViewOfFile(g_pSharedSupp);
        g_pSharedSupp = nullptr;
    }
    if (g_hMapFile) {
        CloseHandle(g_hMapFile);
        g_hMapFile = nullptr;
    }
}

float ClampFloat(float v, float lo, float hi) {
    return std::min(hi, std::max(lo, v));
}

bool BuildIniPath(HMODULE hModule, char* outPath, DWORD outSize, const char* fallbackName) {
    DWORD len = GetModuleFileNameA(hModule, outPath, outSize);
    if (len == 0 || len >= outSize) {
        std::snprintf(outPath, outSize, "%s", fallbackName);
        return true;
    }
    char* lastSlash = std::strrchr(outPath, '\\');
    char* lastDot = std::strrchr(outPath, '.');
    if (lastDot && (!lastSlash || lastDot > lastSlash)) {
        size_t baseLen = static_cast<size_t>(lastDot - outPath);
        if (baseLen + 5 <= outSize) {
            std::memcpy(lastDot, ".ini", 5);
            return true;
        }
    }
    std::snprintf(outPath, outSize, "%s", fallbackName);
    return true;
}

float ReadIniFloat(const char* iniPath, const char* section, const char* key, float defaultVal, float minVal, float maxVal) {
    char buf[64]{};
    DWORD n = GetPrivateProfileStringA(section, key, "", buf, sizeof(buf), iniPath);
    if (n == 0) {
        return defaultVal;
    }
    char* end = nullptr;
    float parsed = std::strtof(buf, &end);
    if (end == buf || !std::isfinite(parsed)) {
        return defaultVal;
    }
    return ClampFloat(parsed, minVal, maxVal);
}

void LoadConfig(HMODULE hModule) {
    BuildIniPath(hModule, g_iniPath, MAX_PATH, "GRW_Suppression.ini");

    constexpr const char* kSection = "Suppression";
    int enabled = GetPrivateProfileIntA(kSection, "Enabled", 1, g_iniPath);
    g_enabled.store(enabled != 0, std::memory_order_relaxed);
    g_maxRadius.store(ReadIniFloat(g_iniPath, kSection, "TriggerRadius", 3.5f, 1.0f, 8.0f), std::memory_order_relaxed);
    g_buildRate.store(ReadIniFloat(g_iniPath, kSection, "BuildupPerShot", 0.30f, 0.05f, 0.80f), std::memory_order_relaxed);
    g_decayRate.store(ReadIniFloat(g_iniPath, kSection, "DecayRate", 0.22f, 0.05f, 1.00f), std::memory_order_relaxed);
    g_holdDuration.store(ReadIniFloat(g_iniPath, kSection, "HoldDuration", 0.55f, 0.0f, 2.0f), std::memory_order_relaxed);
    g_flinchStrength.store(ReadIniFloat(g_iniPath, kSection, "FlinchStrength", 1.0f, 0.0f, 3.0f), std::memory_order_relaxed);
    g_swayStrength.store(ReadIniFloat(g_iniPath, kSection, "AimSwayStrength", 1.0f, 0.0f, 3.0f), std::memory_order_relaxed);
    g_fovPunchStrength.store(ReadIniFloat(g_iniPath, kSection, "TunnelFovPunch", 3.5f, 0.0f, 10.0f), std::memory_order_relaxed);

    constexpr const char* kVigSection = "Vignette";
    g_vigEnabled.store(GetPrivateProfileIntA(kVigSection, "Enabled", 1, g_iniPath) != 0, std::memory_order_relaxed);
    g_vigIntensity.store(ReadIniFloat(g_iniPath, kVigSection, "Intensity", 0.78f, 0.0f, 1.0f), std::memory_order_relaxed);
    g_vigRadius.store(ReadIniFloat(g_iniPath, kVigSection, "Radius", 0.45f, 0.15f, 0.95f), std::memory_order_relaxed);
    g_vigSoftness.store(ReadIniFloat(g_iniPath, kVigSection, "Softness", 0.38f, 0.05f, 0.80f), std::memory_order_relaxed);
    g_vigCurve.store(ReadIniFloat(g_iniPath, kVigSection, "Curve", 1.0f, 0.50f, 2.50f), std::memory_order_relaxed);
    g_vigPulse.store(ReadIniFloat(g_iniPath, kVigSection, "Pulse", 0.15f, 0.0f, 1.0f), std::memory_order_relaxed);
    g_vigColorR.store(ReadIniFloat(g_iniPath, kVigSection, "ColorR", 0.0f, 0.0f, 1.0f), std::memory_order_relaxed);
    g_vigColorG.store(ReadIniFloat(g_iniPath, kVigSection, "ColorG", 0.0f, 0.0f, 1.0f), std::memory_order_relaxed);
    g_vigColorB.store(ReadIniFloat(g_iniPath, kVigSection, "ColorB", 0.0f, 0.0f, 1.0f), std::memory_order_relaxed);
}

void WriteIniFloat(const char* section, const char* key, float val) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f", val);
    WritePrivateProfileStringA(section, key, buf, g_iniPath);
}

void SaveConfig() {
    if (g_iniPath[0] == '\0') {
        return;
    }
    constexpr const char* kSection = "Suppression";
    WritePrivateProfileStringA(
        kSection, "Enabled",
        g_enabled.load(std::memory_order_relaxed) ? "1" : "0",
        g_iniPath
    );
    WriteIniFloat(kSection, "TriggerRadius", g_maxRadius.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "BuildupPerShot", g_buildRate.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "DecayRate", g_decayRate.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "HoldDuration", g_holdDuration.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "FlinchStrength", g_flinchStrength.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "AimSwayStrength", g_swayStrength.load(std::memory_order_relaxed));
    WriteIniFloat(kSection, "TunnelFovPunch", g_fovPunchStrength.load(std::memory_order_relaxed));

    constexpr const char* kVigSection = "Vignette";
    WritePrivateProfileStringA(
        kVigSection, "Enabled",
        g_vigEnabled.load(std::memory_order_relaxed) ? "1" : "0",
        g_iniPath
    );
    WriteIniFloat(kVigSection, "Intensity", g_vigIntensity.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "Radius", g_vigRadius.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "Softness", g_vigSoftness.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "Curve", g_vigCurve.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "Pulse", g_vigPulse.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "ColorR", g_vigColorR.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "ColorG", g_vigColorG.load(std::memory_order_relaxed));
    WriteIniFloat(kVigSection, "ColorB", g_vigColorB.load(std::memory_order_relaxed));
    g_configDirty.store(false, std::memory_order_relaxed);
}

vignette_dx11::VignetteParams SnapshotVignetteParams() {
    vignette_dx11::VignetteParams p{};
    p.enabled = g_vigEnabled.load(std::memory_order_relaxed);
    p.intensity = g_vigIntensity.load(std::memory_order_relaxed);
    p.radius = g_vigRadius.load(std::memory_order_relaxed);
    p.softness = g_vigSoftness.load(std::memory_order_relaxed);
    p.curve = g_vigCurve.load(std::memory_order_relaxed);
    p.pulse = g_vigPulse.load(std::memory_order_relaxed);
    p.colorR = g_vigColorR.load(std::memory_order_relaxed);
    p.colorG = g_vigColorG.load(std::memory_order_relaxed);
    p.colorB = g_vigColorB.load(std::memory_order_relaxed);
    return p;
}

void MarkConfigDirty() {
    g_lastConfigEditTick.store(GetTickCount64(), std::memory_order_relaxed);
    g_configDirty.store(true, std::memory_order_relaxed);
}

float DistPoint(ShVec3 a, ShVec3 b) {
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// 3D Closest Point of Approach from point P to segment AB
float DistPointToSegment(ShVec3 p, ShVec3 a, ShVec3 b) {
    float abx = b.x - a.x;
    float aby = b.y - a.y;
    float abz = b.z - a.z;

    float apx = p.x - a.x;
    float apy = p.y - a.y;
    float apz = p.z - a.z;

    float abLenSq = abx * abx + aby * aby + abz * abz;
    if (abLenSq < 0.0001f) {
        return std::sqrt(apx * apx + apy * apy + apz * apz);
    }

    float t = (apx * abx + apy * aby + apz * abz) / abLenSq;
    t = ClampFloat(t, 0.0f, 1.0f);

    float cx = a.x + t * abx;
    float cy = a.y + t * aby;
    float cz = a.z + t * abz;

    float dx = p.x - cx;
    float dy = p.y - cy;
    float dz = p.z - cz;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float NextRandomSign() {
    static std::atomic<uint32_t> rngState{0x12345678u};
    uint32_t x = rngState.load(std::memory_order_relaxed);
    uint32_t next;
    do {
        next = x ^ (x << 13);
        next ^= next >> 17;
        next ^= next << 5;
    } while (!rngState.compare_exchange_weak(x, next, std::memory_order_relaxed));
    return (next & 1u) ? 1.0f : -1.0f;
}

float ComputeDeltaTime() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (!g_timerInit) {
        QueryPerformanceFrequency(&g_qpcFreq);
        g_lastFrameTime = now;
        g_timerInit = true;
        return 0.016f;
    }
    double elapsed = static_cast<double>(now.QuadPart - g_lastFrameTime.QuadPart) /
                     static_cast<double>(g_qpcFreq.QuadPart);
    g_lastFrameTime = now;
    return ClampFloat(static_cast<float>(elapsed), 0.0f, 0.1f);
}

void ReleaseCameraOverrides() {
    uint32_t toRelease = 0;
    if (g_rotOwned) {
        toRelease |= SH_CAM_ROT;
        g_rotOwned = false;
    }
    if (g_fovOwned) {
        toRelease |= SH_CAM_FOV;
        g_fovOwned = false;
    }
    if (toRelease != 0 && g_sh.CameraReleaseFields) {
        g_sh.CameraReleaseFields(toRelease);
    }
    g_lastPitchOff = 0.0f;
    g_lastYawOff = 0.0f;
}

// Triggered by ScriptHook on its worker thread when a bullet impacts
void OnBulletHit(const ShHit* hit, void* /*user*/) {
    if (!g_enabled.load(std::memory_order_relaxed) || !hit) return;
    if (!g_sh.PluginAllowed()) return;
    if (hit->byPlayer) return;

    if (hit->shooter != 0) {
        ShPlayer player{};
        if (g_sh.GetPlayer(&player) && hit->shooter == player.entity) {
            return;
        }
        int kind = g_sh.GetEntityKind(hit->shooter);
        if (kind == SH_KIND_TEAMMATE || kind == SH_KIND_PLAYER) {
            return;
        }
    }

    ShCamera cam{};
    if (!g_sh.GetCamera(&cam)) return;

    float missDist = 0.0f;
    ShVec3 shooterPos{};
    if (hit->shooter != 0 &&
        g_sh.GetEntityTransform(hit->shooter, &shooterPos, nullptr, nullptr, nullptr)) {
        shooterPos.z += 1.5f; // Approximate standing enemy muzzle height
        missDist = DistPointToSegment(cam.pos, shooterPos, hit->pos);
    } else {
        missDist = DistPoint(cam.pos, hit->pos);
    }

    float maxRadius = g_maxRadius.load(std::memory_order_relaxed);
    if (missDist < maxRadius && maxRadius > 0.01f) {
        float proximity = 1.0f - (missDist / maxRadius);
        float buildRate = g_buildRate.load(std::memory_order_relaxed);
        float holdDur = g_holdDuration.load(std::memory_order_relaxed);
        float flinchStr = g_flinchStrength.load(std::memory_order_relaxed);
        float side = NextRandomSign();

        EnterCriticalSection(&g_stateLock);
        g_suppression = std::min(1.0f, g_suppression + (0.10f + proximity * buildRate));
        g_holdTimer = holdDur;

        // Squad-style supersonic crack flinch (degrees)
        g_flinchRoll += side * (1.2f + proximity * 2.6f) * flinchStr;
        g_flinchPitch += (0.5f + proximity * 1.4f) * flinchStr;
        LeaveCriticalSection(&g_stateLock);
    }
}

// Runs every frame on the game thread
void OnUpdate(void* /*user*/) {
    if (!g_hooksAttempted) {
        g_hooksAttempted = true;
        if (!g_sh.HitHookReady()) {
            g_sh.HitHookInstall();
        }
        if (!g_sh.CameraReady()) {
            g_sh.CameraHookInstall();
        }
        vignette_dx11::InstallHook();
    }

    float dt = ComputeDeltaTime();
    g_vigTimeSec += dt;
    if (g_configDirty.load(std::memory_order_relaxed)) {
        ULONGLONG now = GetTickCount64();
        ULONGLONG lastEdit = g_lastConfigEditTick.load(std::memory_order_relaxed);
        if (now - lastEdit >= 400) {
            SaveConfig();
        }
    }
    bool allowed = g_enabled.load(std::memory_order_relaxed) && (g_sh.PluginAllowed() != 0);
    bool preview = g_vigPreview.load(std::memory_order_relaxed);
    vignette_dx11::VignetteParams vigParams = SnapshotVignetteParams();

    if (!allowed) {
        EnterCriticalSection(&g_stateLock);
        g_suppression = 0.0f;
        g_holdTimer = 0.0f;
        g_flinchPitch = 0.0f;
        g_flinchRoll = 0.0f;
        LeaveCriticalSection(&g_stateLock);

        g_swayPhase = 0.0f;
        if (g_pSharedSupp) *g_pSharedSupp = 0.0f;
        vignette_dx11::SetState(0.0f, g_vigTimeSec, vigParams);
        ReleaseCameraOverrides();
        return;
    }

    // Do not fight the engine camera in menus, drone, binoculars, map, or loadout
    if (g_sh.InPauseMenu() || g_sh.InDrone() || g_sh.InBinocular() ||
        g_sh.InMap() || g_sh.InLoadout() || g_sh.MenuIsOpen()) {
        vignette_dx11::SetState(preview ? 1.0f : 0.0f, g_vigTimeSec, vigParams);
        ReleaseCameraOverrides();
        return;
    }

    float decayRate = g_decayRate.load(std::memory_order_relaxed);
    float swayStr = g_swayStrength.load(std::memory_order_relaxed);
    float fovPunchDeg = g_fovPunchStrength.load(std::memory_order_relaxed);

    float suppression = 0.0f;
    float flinchPitch = 0.0f;
    float flinchRoll = 0.0f;

    EnterCriticalSection(&g_stateLock);
    if (g_holdTimer > 0.0f) {
        g_holdTimer = std::max(0.0f, g_holdTimer - dt);
    } else if (g_suppression > 0.0f) {
        g_suppression = std::max(0.0f, g_suppression - dt * decayRate);
    }

    float damping = std::pow(0.015f, dt);
    g_flinchRoll *= damping;
    g_flinchPitch *= damping;

    suppression = g_suppression;
    flinchPitch = g_flinchPitch;
    flinchRoll = g_flinchRoll;
    LeaveCriticalSection(&g_stateLock);

    if (g_pSharedSupp) {
        *g_pSharedSupp = suppression;
    }
    vignette_dx11::SetState(preview ? 1.0f : suppression, g_vigTimeSec, vigParams);

    if (suppression > 0.005f || std::fabs(flinchRoll) > 0.005f || std::fabs(flinchPitch) > 0.005f) {
        g_swayPhase += dt * (3.2f + suppression * 4.5f);

        float yaw = 0.0f;
        float pitch = 0.0f;
        if (!g_sh.CameraAngles(&yaw, &pitch)) {
            ReleaseCameraOverrides();
            return;
        }

        // Remove previously applied offset if ShCameraAngles reflects the overridden pose
        if (g_rotOwned) {
            pitch -= g_lastPitchOff;
            yaw -= g_lastYawOff;
        }

        float swayAmpDeg = (suppression * suppression) * 1.35f * swayStr;
        float pitchOffRad = (flinchPitch + std::sin(g_swayPhase) * swayAmpDeg) * kDegToRad;
        float yawOffRad = (std::cos(g_swayPhase * 0.77f) * swayAmpDeg) * kDegToRad;
        float rollOffRad = flinchRoll * kDegToRad;

        ShCameraOverride ov{};
        ov.apply = SH_CAM_ROT;
        ov.yaw = yaw + yawOffRad;
        ov.pitch = ClampFloat(pitch + pitchOffRad, -1.55f, 1.55f);
        ov.roll = rollOffRad;

        float engineFov = g_sh.FovEngine();
        if (engineFov > 0.0f && fovPunchDeg > 0.0f) {
            ov.apply |= SH_CAM_FOV;
            ov.fov = std::max(0.1f, engineFov - (suppression * fovPunchDeg * kDegToRad));
            g_fovOwned = true;
        } else if (g_fovOwned) {
            g_sh.CameraReleaseFields(SH_CAM_FOV);
            g_fovOwned = false;
        }

        if (g_sh.CameraApply(&ov)) {
            g_rotOwned = true;
            g_lastPitchOff = pitchOffRad;
            g_lastYawOff = yawOffRad;
        }
    } else {
        ReleaseCameraOverrides();
    }
}

void OnMenuToggleEnabled(uint32_t /*menu*/, uint32_t /*item*/, int value, void* /*user*/) {
    g_enabled.store(value != 0, std::memory_order_relaxed);
    MarkConfigDirty();
}

void OnMenuToggleWindow(uint32_t /*menu*/, uint32_t /*item*/, int value, void* /*user*/) {
    g_sh.DrawShow(kPluginTitle, value != 0 ? 1 : 0);
}

// Renders inside the ScriptHook overlay via ShDrawAdd
void OnDrawUI(void* /*user*/) {
    int enabledInt = g_enabled.load(std::memory_order_relaxed) ? 1 : 0;
    if (g_sh.DrawToggle("Enable Suppression", &enabledInt)) {
        g_enabled.store(enabledInt != 0, std::memory_order_relaxed);
        if (g_menuId != 0) {
            g_sh.MenuSetValue(g_menuId, "Enable Suppression", enabledInt);
        }
        MarkConfigDirty();
    }

    float supp = 0.0f;
    EnterCriticalSection(&g_stateLock);
    supp = g_suppression;
    LeaveCriticalSection(&g_stateLock);

    char label[64];
    std::snprintf(label, sizeof(label), "Suppression: %.0f%%", supp * 100.0f);
    g_sh.DrawText(label);
    g_sh.DrawRect(220.0f * supp, 8.0f, supp > 0.65f ? SH_DRAW_COL_WARN : SH_DRAW_COL_HI, 220);
    g_sh.DrawSpacing();

    float maxRadius = g_maxRadius.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Trigger Radius (m)", &maxRadius, 1.0f, 8.0f)) {
        g_maxRadius.store(maxRadius, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float buildRate = g_buildRate.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Buildup Per Shot", &buildRate, 0.05f, 0.80f)) {
        g_buildRate.store(buildRate, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float decayRate = g_decayRate.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Decay Rate (/sec)", &decayRate, 0.05f, 1.00f)) {
        g_decayRate.store(decayRate, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float holdDuration = g_holdDuration.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Hold Duration (sec)", &holdDuration, 0.0f, 2.0f)) {
        g_holdDuration.store(holdDuration, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float flinchStrength = g_flinchStrength.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Flinch Strength", &flinchStrength, 0.0f, 3.0f)) {
        g_flinchStrength.store(flinchStrength, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float swayStrength = g_swayStrength.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Aim Sway Strength", &swayStrength, 0.0f, 3.0f)) {
        g_swayStrength.store(swayStrength, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float fovPunch = g_fovPunchStrength.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Tunnel FOV Punch (deg)", &fovPunch, 0.0f, 10.0f)) {
        g_fovPunchStrength.store(fovPunch, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    if (g_sh.DrawSeparator) {
        g_sh.DrawSeparator();
    } else {
        g_sh.DrawSpacing();
    }
    g_sh.DrawText("Vignette");

    int vigEnabled = g_vigEnabled.load(std::memory_order_relaxed) ? 1 : 0;
    if (g_sh.DrawToggle("Enable Vignette", &vigEnabled)) {
        g_vigEnabled.store(vigEnabled != 0, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    int vigPreview = g_vigPreview.load(std::memory_order_relaxed) ? 1 : 0;
    if (g_sh.DrawToggle("Preview Vignette (Test)", &vigPreview)) {
        g_vigPreview.store(vigPreview != 0, std::memory_order_relaxed);
    }

    float vigIntensity = g_vigIntensity.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Intensity", &vigIntensity, 0.0f, 1.0f)) {
        g_vigIntensity.store(vigIntensity, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigRadius = g_vigRadius.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Clear Radius", &vigRadius, 0.15f, 0.95f)) {
        g_vigRadius.store(vigRadius, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigSoftness = g_vigSoftness.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Softness", &vigSoftness, 0.05f, 0.80f)) {
        g_vigSoftness.store(vigSoftness, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigCurve = g_vigCurve.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Curve", &vigCurve, 0.50f, 2.50f)) {
        g_vigCurve.store(vigCurve, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigPulse = g_vigPulse.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Pulse", &vigPulse, 0.0f, 1.0f)) {
        g_vigPulse.store(vigPulse, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigR = g_vigColorR.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Red", &vigR, 0.0f, 1.0f)) {
        g_vigColorR.store(vigR, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigG = g_vigColorG.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Green", &vigG, 0.0f, 1.0f)) {
        g_vigColorG.store(vigG, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    float vigB = g_vigColorB.load(std::memory_order_relaxed);
    if (g_sh.DrawSlider("Vignette Blue", &vigB, 0.0f, 1.0f)) {
        g_vigColorB.store(vigB, std::memory_order_relaxed);
        MarkConfigDirty();
    }

    if (g_sh.DrawButton && g_sh.DrawButton("Reset Vignette Defaults")) {
        g_vigEnabled.store(true, std::memory_order_relaxed);
        g_vigIntensity.store(0.78f, std::memory_order_relaxed);
        g_vigRadius.store(0.45f, std::memory_order_relaxed);
        g_vigSoftness.store(0.38f, std::memory_order_relaxed);
        g_vigCurve.store(1.0f, std::memory_order_relaxed);
        g_vigPulse.store(0.15f, std::memory_order_relaxed);
        g_vigColorR.store(0.0f, std::memory_order_relaxed);
        g_vigColorG.store(0.0f, std::memory_order_relaxed);
        g_vigColorB.store(0.0f, std::memory_order_relaxed);
        MarkConfigDirty();
    }
}

void PluginStartup(HMODULE hModule) {
    LoadConfig(hModule);

    if (!InitShApi()) {
        return;
    }
    g_apiReady = true;

    InitializeCriticalSection(&g_stateLock);
    g_lockInit = true;

    InitSharedMemory();

    g_sh.PluginBlacklist(SH_MODE_BLACKLIST_GHOST_WAR | SH_MODE_BLACKLIST_MERCENARIES);
    g_sh.OnHit(OnBulletHit, nullptr, SH_EVT_NO_SELF);
    g_sh.RegisterFrameCallback(OnUpdate, nullptr);

    g_menuId = g_sh.MenuCreate(kPluginTitle);
    if (g_menuId != 0) {
        int enabledInt = g_enabled.load(std::memory_order_relaxed) ? 1 : 0;
        g_sh.MenuToggle(g_menuId, "Enable Suppression", enabledInt, OnMenuToggleEnabled, nullptr);
        g_sh.MenuToggle(g_menuId, "Settings Window", 0, OnMenuToggleWindow, nullptr);
    }

    g_sh.DrawAdd(kPluginTitle, OnDrawUI, nullptr);
    g_sh.DrawShow(kPluginTitle, 0); // Hidden until toggled from F4 menu
}

void PluginShutdown(bool processTerminating) {
    if (g_configDirty.load(std::memory_order_relaxed)) {
        SaveConfig();
    }

    if (g_apiReady && !processTerminating) {
        g_sh.OffHit(OnBulletHit);
        g_sh.UnregisterFrameCallback(OnUpdate);
        g_sh.DrawDel(kPluginTitle);
        if (g_menuId != 0) {
            g_sh.MenuDestroy(g_menuId);
            g_menuId = 0;
        }
        ReleaseCameraOverrides();
    }

    CleanupSharedMemory();
    vignette_dx11::RemoveHook(processTerminating);

    if (g_lockInit) {
        DeleteCriticalSection(&g_stateLock);
        g_lockInit = false;
    }
    g_apiReady = false;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            PluginStartup(hModule);
            break;
        case DLL_PROCESS_DETACH:
            PluginShutdown(lpReserved != nullptr);
            break;
        default:
            break;
    }
    return TRUE;
}
