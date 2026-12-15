// GRW Suppression prototype for ScriptHook Reforged.
//
// This is an .asi plugin (not a Forge .forge asset). It uses the Reforged
// frame/player exports and probes for optional upstream combat/camera/HUD
// exports at runtime. If a given Reforged build does not export ShOnFire or
// the camera/HUD functions, the plugin remains safe but those features stay
// inactive. See the accompanying notes before treating it as drop-in ready.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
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