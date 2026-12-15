// GRW Suppression prototype for ScriptHook Reforged.
//
// This is an .asi plugin (not a Forge .forge asset). It uses the Reforged
// frame/player exports and probes for optional upstream combat/camera/HUD
// exports at runtime. If a given Reforged build does not export ShOnFire or
// the camera/HUD functions, the plugin remains safe but those features stay
// inactive. See the accompanying notes before treating it as drop-in ready.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

// namespace {

struct Vec3 {
    float x, y, z;
};

// ABI-compatible with the upstream ShShot layout. Reforged's current public
// scripthook.h does not declare this type, so it is only used when ShOnFire
// is actually exported by the loaded ScriptHook DLL.
struct ShotCompat {
    std::uint64_t shooter;
    int kind;
    int byPlayer;
    Vec3 origin;
    Vec3 dir;
    float yaw;
    float pitch;
    float range;
    std::uint64_t projectile;
};

// ABI-compatible with the upstream ShCameraOverride layout. The camera API
// is optional and is resolved by name rather than imported at link time.
struct CameraOverrideCompat {
    std::uint32_t apply;
    Vec3 pos;
    float yaw;
    float pitch;
    float roll;
    float fov;
    float skewX;
    float skewY;
    int mode;
};

using FrameFn = void (__cdecl*)(void* user);
using RegisterFrameFn = int (__cdecl*)(FrameFn fn, void* user);
using GetPlayerPositionFn = int (__cdecl*)(Vec3* out);

using FireFn = void (__cdecl*)(const ShotCompat* shot, void* user);
using HitHookInstallFn = int (__cdecl*)();
using OnFireFn = int (__cdecl*)(FireFn fn, void* user, int flags);

using CameraHookInstallFn = int (__cdecl*)();
using CameraAnglesFn = int (__cdecl*)(float* yaw, float* pitch);
using CameraApplyFn = int (__cdecl*)(const CameraOverrideCompat* value);
using CameraReleaseFieldsFn = void (__cdecl*)(std::uint32_t fields);

using HudCreateFn = std::uint32_t (__cdecl*)(const char* name, int anchor, int priority);
using HudSetFn = int (__cdecl*)(std::uint32_t hud, const char* text);
using HudColourFn = int (__cdecl*)(std::uint32_t hud, std::uint32_t rgb);
using HudShowFn = int (__cdecl*)(std::uint32_t hud, int visible);

constexpr int kKindNpc = 2;       // SH_KIND_NPC in ScriptHook's entity-kind enum
constexpr int kKindTurret = 6;    // SH_KIND_TURRET
constexpr float kNearMissRadius = 2.4f;  // metres from the player's body
constexpr float kSuppressionDecay = 0.38f; // meter units per second
constexpr std::uint32_t kCameraRotateField = 0x02; // SH_CAM_ROT in upstream API
constexpr int kHudBottomLeft = 2;  // SH_HUD_BOTTOMLEFT in upstream API

struct PendingShot {
    Vec3 origin{};
    Vec3 direction{};
    float range = 0.0f;
    int kind = 0;
};

constexpr std::size_t kQueueCapacity = 64;
std::array<PendingShot, kQueueCapacity> g_shotQueue{};
std::size_t g_queueHead = 0;
std::size_t g_queueTail = 0;
std::size_t g_queueCount = 0;
std::mutex g_queueMutex;

HMODULE g_scriptHookModule = nullptr;
RegisterFrameFn g_registerFrame = nullptr;
GetPlayerPositionFn g_getPlayerPosition = nullptr;
HitHookInstallFn g_hitHookInstall = nullptr;
OnFireFn g_onFire = nullptr;

CameraHookInstallFn g_cameraHookInstall = nullptr;
CameraAnglesFn g_cameraAngles = nullptr;
CameraApplyFn g_cameraApply = nullptr;
CameraReleaseFieldsFn g_cameraReleaseFields = nullptr;
bool g_cameraReady = false;
bool g_cameraHeld = false;

HudCreateFn g_hudCreate = nullptr;
HudSetFn g_hudSet = nullptr;
HudColourFn g_hudColour = nullptr;
HudShowFn g_hudShow = nullptr;
std::uint32_t g_hudId = 0;

bool g_fireEventsReady = false;
float g_suppression = 0.0f; // 0..1; touched only by the frame callback
ULONGLONG g_previousTick = 0;
ULONGLONG g_lastHudUpdate = 0;

// Configurable settings loaded from GRW_Suppression_gpt.ini
bool g_enabled = true;
float g_nearMissRadius = kNearMissRadius;
float g_suppressionDecay = kSuppressionDecay;
float g_suppressionGain = 0.35f;
float g_maxCameraShakeDeg = 1.2f;
bool g_showHud = true;
bool g_hooksAttempted = false;
float g_shakePhase = 0.0f;
float g_lastPitchOff = 0.0f;
float g_lastYawOff = 0.0f;

float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Sub(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 AddScaled(const Vec3& a, const Vec3& direction, float scale) {
    return {a.x + direction.x * scale,
            a.y + direction.y * scale,
            a.z + direction.z * scale};
}

float ClampFloat(float value, float lo, float hi) {
    return std::min(hi, std::max(lo, value));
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
        std::size_t baseLen = static_cast<std::size_t>(lastDot - outPath);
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
    char iniPath[MAX_PATH]{};
    BuildIniPath(hModule, iniPath, MAX_PATH, "GRW_Suppression_gpt.ini");

    constexpr const char* kSection = "Suppression";
    g_enabled = GetPrivateProfileIntA(kSection, "Enabled", 1, iniPath) != 0;
    g_nearMissRadius = ReadIniFloat(iniPath, kSection, "NearMissRadius", kNearMissRadius, 0.5f, 10.0f);
    g_suppressionDecay = ReadIniFloat(iniPath, kSection, "SuppressionDecay", kSuppressionDecay, 0.05f, 2.0f);
    g_suppressionGain = ReadIniFloat(iniPath, kSection, "SuppressionGain", 0.35f, 0.05f, 1.0f);
    g_maxCameraShakeDeg = ReadIniFloat(iniPath, kSection, "MaxCameraShakeDeg", 1.2f, 0.0f, 5.0f);
    g_showHud = GetPrivateProfileIntA(kSection, "ShowHud", 1, iniPath) != 0;
}

float DistanceToShotSegment(const Vec3& point, const Vec3& origin, const Vec3& dir, float range) {
    float segLen = range > 0.1f ? range : 200.0f;
    float dirLenSq = Dot(dir, dir);
    if (dirLenSq < 0.0001f) {
        Vec3 d = Sub(point, origin);
        return std::sqrt(Dot(d, d));
    }
    float invLen = 1.0f / std::sqrt(dirLenSq);
    Vec3 unitDir{dir.x * invLen, dir.y * invLen, dir.z * invLen};
    Vec3 end = AddScaled(origin, unitDir, segLen);
    Vec3 ab = Sub(end, origin);
    Vec3 ap = Sub(point, origin);
    float abLenSq = Dot(ab, ab);
    if (abLenSq < 0.0001f) {
        return std::sqrt(Dot(ap, ap));
    }
    float t = ClampFloat(Dot(ap, ab) / abLenSq, 0.0f, 1.0f);
    Vec3 closest = AddScaled(origin, ab, t);
    Vec3 diff = Sub(point, closest);
    return std::sqrt(Dot(diff, diff));
}

void ReleaseCamera() {
    if (g_cameraHeld && g_cameraReleaseFields) {
        g_cameraReleaseFields(kCameraRotateField);
        g_cameraHeld = false;
    }
    g_lastPitchOff = 0.0f;
    g_lastYawOff = 0.0f;
}

void __cdecl OnFire(const ShotCompat* shot, void* /*user*/) {
    if (!g_enabled || !shot || shot->byPlayer) {
        return;
    }
    if (shot->kind != kKindNpc && shot->kind != kKindTurret) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_queueMutex);
    if (g_queueCount >= kQueueCapacity) {
        g_queueHead = (g_queueHead + 1) % kQueueCapacity;
        --g_queueCount;
    }
    g_shotQueue[g_queueTail] = {shot->origin, shot->dir, shot->range, shot->kind};
    g_queueTail = (g_queueTail + 1) % kQueueCapacity;
    ++g_queueCount;
}

void __cdecl OnFrame(void* /*user*/) {
    if (!g_hooksAttempted) {
        g_hooksAttempted = true;
        if (g_hitHookInstall && g_onFire) {
            g_hitHookInstall();
            g_fireEventsReady = (g_onFire(OnFire, nullptr, 0) != 0);
        }
        if (g_cameraHookInstall && g_cameraAngles && g_cameraApply && g_cameraReleaseFields) {
            g_cameraReady = (g_cameraHookInstall() != 0);
        }
    }

    ULONGLONG now = GetTickCount64();
    float dt = 0.016f;
    if (g_previousTick != 0 && now >= g_previousTick) {
        dt = ClampFloat(static_cast<float>(now - g_previousTick) / 1000.0f, 0.0f, 0.1f);
    }
    g_previousTick = now;

    if (!g_enabled) {
        g_suppression = 0.0f;
        ReleaseCamera();
        if (g_hudId != 0 && g_hudShow) {
            g_hudShow(g_hudId, 0);
        }
        return;
    }

    Vec3 playerPos{};
    bool hasPlayer = g_getPlayerPosition && (g_getPlayerPosition(&playerPos) != 0);
    if (hasPlayer) {
        playerPos.z += 1.5f; // Approximate head height
    }

    std::array<PendingShot, kQueueCapacity> localShots{};
    std::size_t shotCount = 0;
    {
        std::lock_guard<std::mutex> lock(g_queueMutex);
        while (g_queueCount > 0 && shotCount < kQueueCapacity) {
            localShots[shotCount++] = g_shotQueue[g_queueHead];
            g_queueHead = (g_queueHead + 1) % kQueueCapacity;
            --g_queueCount;
        }
    }

    if (hasPlayer && g_nearMissRadius > 0.01f) {
        for (std::size_t i = 0; i < shotCount; ++i) {
            const PendingShot& s = localShots[i];
            float dist = DistanceToShotSegment(playerPos, s.origin, s.direction, s.range);
            if (dist < g_nearMissRadius) {
                float proximity = 1.0f - (dist / g_nearMissRadius);
                g_suppression = std::min(1.0f, g_suppression + (0.08f + proximity * g_suppressionGain));
            }
        }
    }

    if (g_suppression > 0.0f) {
        g_suppression = std::max(0.0f, g_suppression - dt * g_suppressionDecay);
    }

    if (g_showHud && g_hudId != 0 && g_hudSet && g_hudShow && (now - g_lastHudUpdate >= 50)) {
        g_lastHudUpdate = now;
        if (g_suppression > 0.01f) {
            char hudText[64]{};
            std::snprintf(hudText, sizeof(hudText), "SUPPRESSED: %.0f%%", g_suppression * 100.0f);
            g_hudSet(g_hudId, hudText);
            if (g_hudColour) {
                g_hudColour(g_hudId, g_suppression > 0.65f ? 0xFF4444u : 0xFFCC44u);
            }
            g_hudShow(g_hudId, 1);
        } else {
            g_hudShow(g_hudId, 0);
        }
    }

    if (g_cameraReady && g_maxCameraShakeDeg > 0.0f && g_suppression > 0.01f) {
        float yaw = 0.0f;
        float pitch = 0.0f;
        if (g_cameraAngles(&yaw, &pitch)) {
            if (g_cameraHeld) {
                pitch -= g_lastPitchOff;
                yaw -= g_lastYawOff;
            }
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            g_shakePhase += dt * (4.0f + g_suppression * 6.0f);
            float ampRad = (g_suppression * g_suppression) * g_maxCameraShakeDeg * kDegToRad;
            float pitchOff = std::sin(g_shakePhase) * ampRad;
            float yawOff = std::cos(g_shakePhase * 0.77f) * ampRad;

            CameraOverrideCompat ov{};
            ov.apply = kCameraRotateField;
            ov.yaw = yaw + yawOff;
            ov.pitch = ClampFloat(pitch + pitchOff, -1.55f, 1.55f);
            if (g_cameraApply(&ov)) {
                g_cameraHeld = true;
                g_lastPitchOff = pitchOff;
                g_lastYawOff = yawOff;
            }
        } else {
            ReleaseCamera();
        }
    } else {
        ReleaseCamera();
    }
}

template <typename Fn>
void ResolveOptional(HMODULE mod, Fn& out, const char* name) {
    out = reinterpret_cast<Fn>(GetProcAddress(mod, name));
}

void PluginStartup(HMODULE hModule) {
    LoadConfig(hModule);

    g_scriptHookModule = GetModuleHandleA("dinput8.dll");
    if (!g_scriptHookModule) {
        return;
    }

    ResolveOptional(g_scriptHookModule, g_registerFrame, "ShRegisterFrameCallback");
    ResolveOptional(g_scriptHookModule, g_getPlayerPosition, "ShGetPlayerPosition");
    ResolveOptional(g_scriptHookModule, g_hitHookInstall, "ShHitHookInstall");
    ResolveOptional(g_scriptHookModule, g_onFire, "ShOnFire");
    ResolveOptional(g_scriptHookModule, g_cameraHookInstall, "ShCameraHookInstall");
    ResolveOptional(g_scriptHookModule, g_cameraAngles, "ShCameraAngles");
    ResolveOptional(g_scriptHookModule, g_cameraApply, "ShCameraApply");
    ResolveOptional(g_scriptHookModule, g_cameraReleaseFields, "ShCameraReleaseFields");
    ResolveOptional(g_scriptHookModule, g_hudCreate, "ShHudCreate");
    ResolveOptional(g_scriptHookModule, g_hudSet, "ShHudSet");
    ResolveOptional(g_scriptHookModule, g_hudColour, "ShHudColour");
    ResolveOptional(g_scriptHookModule, g_hudShow, "ShHudShow");

    if (g_showHud && g_hudCreate) {
        g_hudId = g_hudCreate("GRW_Suppression_GPT", kHudBottomLeft, 10);
        if (g_hudId != 0 && g_hudShow) {
            g_hudShow(g_hudId, 0);
        }
    }

    if (g_registerFrame) {
        g_registerFrame(OnFrame, nullptr);
    }
}

void PluginShutdown(bool processTerminating) {
    if (!processTerminating) {
        ReleaseCamera();
        if (g_hudId != 0 && g_hudShow) {
            g_hudShow(g_hudId, 0);
        }
    }
}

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