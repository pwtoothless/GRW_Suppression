#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")

namespace vignette_dx11 {

struct VignetteParams {
    bool enabled = true;
    float intensity = 0.78f; // 0.0 - 1.0
    float radius = 0.45f;    // 0.15 - 0.95
    float softness = 0.38f;  // 0.05 - 0.80
    float curve = 1.0f;      // 0.50 - 2.50
    float pulse = 0.15f;     // 0.0 - 1.0
    float colorR = 0.0f;     // 0.0 - 1.0
    float colorG = 0.0f;     // 0.0 - 1.0
    float colorB = 0.0f;     // 0.0 - 1.0
};

namespace detail {

struct VignetteCBData {
    float colorAndAlpha[4];
    float shapeParams[4];
};

using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags);
using D3DCompileFn = HRESULT(WINAPI*)(
    LPCVOID pSrcData, SIZE_T SrcDataSize, LPCSTR pSourceName,
    const D3D_SHADER_MACRO* pDefines, ID3DInclude* pInclude,
    LPCSTR pEntrypoint, LPCSTR pTarget, UINT Flags1, UINT Flags2,
    ID3DBlob** ppCode, ID3DBlob** ppErrorMsgs);

struct VignetteState {
    CRITICAL_SECTION lock{};
    bool lockInit = false;
    VignetteParams params{};
    float suppression = 0.0f;
    float timeSec = 0.0f;

    std::atomic<bool> hookInstalled{false};
    void** swapVtable = nullptr;
    PresentFn origPresent = nullptr;

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain* lastSwapChain = nullptr;
    ID3D11Texture2D* lastBackBuffer = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11Buffer* cb = nullptr;
    ID3D11BlendState* blendState = nullptr;
    ID3D11RasterizerState* rastState = nullptr;
    ID3D11DepthStencilState* dsState = nullptr;
    bool shadersFailed = false;
};

inline VignetteState& S() {
    static VignetteState state;
    return state;
}

constexpr const char* kVsSource = R"(
struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = float2(uv.x, 1.0 - uv.y);
    o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return o;
}
)";

constexpr const char* kPsSource = R"(
cbuffer VignetteCB : register(b0) {
    float4 colorAndAlpha;
    float4 shapeParams;
};

struct PSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn input) : SV_TARGET {
    if (colorAndAlpha.a <= 0.001) {
        discard;
    }
    float2 p = input.uv * 2.0 - 1.0;
    float aspect = max(shapeParams.z, 0.5);
    float2 scaled = float2(p.x * lerp(1.0, aspect, 0.35), p.y);
    float dist = length(scaled) / 1.41421356;

    float inner = shapeParams.x;
    float outer = inner + max(shapeParams.y, 0.02);
    float vig = smoothstep(inner, outer, dist);

    float alpha = saturate(vig * colorAndAlpha.a);
    return float4(colorAndAlpha.rgb, alpha);
}
)";

template <typename T>
inline void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

inline D3DCompileFn LoadD3DCompile() {
    static const char* kDlls[] = {
        "d3dcompiler_47.dll",
        "d3dcompiler_46.dll",
        "d3dcompiler_43.dll"
    };
    for (const char* name : kDlls) {
        HMODULE mod = GetModuleHandleA(name);
        if (!mod) {
            mod = LoadLibraryA(name);
        }
        if (mod) {
            auto fn = reinterpret_cast<D3DCompileFn>(GetProcAddress(mod, "D3DCompile"));
            if (fn) {
                return fn;
            }
        }
    }
    return nullptr;
}

inline bool EnsureResources(IDXGISwapChain* swapChain) {
    if (S().shadersFailed) {
        return false;
    }

    if (!S().device || S().lastSwapChain != swapChain) {
        SafeRelease(S().rtv);
        S().lastBackBuffer = nullptr;
        SafeRelease(S().vs);
        SafeRelease(S().ps);
        SafeRelease(S().cb);
        SafeRelease(S().blendState);
        SafeRelease(S().rastState);
        SafeRelease(S().dsState);
        SafeRelease(S().context);
        SafeRelease(S().device);
        S().lastSwapChain = swapChain;

        if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&S().device))) || !S().device) {
            return false;
        }
        S().device->GetImmediateContext(&S().context);
        if (!S().context) {
            SafeRelease(S().device);
            return false;
        }

        D3DCompileFn compileFn = LoadD3DCompile();
        if (!compileFn) {
            S().shadersFailed = true;
            return false;
        }

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        HRESULT hrVs = compileFn(kVsSource, std::strlen(kVsSource), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vsBlob, nullptr);
        HRESULT hrPs = compileFn(kPsSource, std::strlen(kPsSource), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &psBlob, nullptr);
        if (FAILED(hrVs) || FAILED(hrPs) || !vsBlob || !psBlob) {
            SafeRelease(vsBlob);
            SafeRelease(psBlob);
            S().shadersFailed = true;
            return false;
        }

        hrVs = S().device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &S().vs);
        hrPs = S().device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &S().ps);
        SafeRelease(vsBlob);
        SafeRelease(psBlob);
        if (FAILED(hrVs) || FAILED(hrPs)) {
            S().shadersFailed = true;
            return false;
        }

        D3D11_BUFFER_DESC cbDesc{};
        cbDesc.ByteWidth = sizeof(VignetteCBData);
        cbDesc.Usage = D3D11_USAGE_DYNAMIC;
        cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(S().device->CreateBuffer(&cbDesc, nullptr, &S().cb))) {
            S().shadersFailed = true;
            return false;
        }

        D3D11_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        S().device->CreateBlendState(&blendDesc, &S().blendState);

        D3D11_RASTERIZER_DESC rastDesc{};
        rastDesc.FillMode = D3D11_FILL_SOLID;
        rastDesc.CullMode = D3D11_CULL_NONE;
        rastDesc.DepthClipEnable = TRUE;
        S().device->CreateRasterizerState(&rastDesc, &S().rastState);

        D3D11_DEPTH_STENCIL_DESC dsDesc{};
        dsDesc.DepthEnable = FALSE;
        dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        S().device->CreateDepthStencilState(&dsDesc, &S().dsState);
    }

    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer))) && backBuffer) {
        if (backBuffer != S().lastBackBuffer || !S().rtv) {
            SafeRelease(S().rtv);
            if (SUCCEEDED(S().device->CreateRenderTargetView(backBuffer, nullptr, &S().rtv))) {
                S().lastBackBuffer = backBuffer;
            }
        }
        backBuffer->Release();
    }

    return S().rtv && S().vs && S().ps && S().cb && S().blendState && S().rastState && S().dsState;
}

inline void RenderVignette(IDXGISwapChain* swapChain) {
    VignetteParams params{};
    float supp = 0.0f;
    float timeSec = 0.0f;

    if (S().lockInit) {
        EnterCriticalSection(&S().lock);
        params = S().params;
        supp = S().suppression;
        timeSec = S().timeSec;
        LeaveCriticalSection(&S().lock);
    }

    if (!params.enabled || supp <= 0.005f || params.intensity <= 0.005f) {
        return;
    }

    if (!EnsureResources(swapChain)) {
        return;
    }

    DXGI_SWAP_CHAIN_DESC scDesc{};
    if (FAILED(swapChain->GetDesc(&scDesc))) {
        return;
    }
    float width = static_cast<float>(scDesc.BufferDesc.Width > 0 ? scDesc.BufferDesc.Width : 1920);
    float height = static_cast<float>(scDesc.BufferDesc.Height > 0 ? scDesc.BufferDesc.Height : 1080);
    float aspect = width / height;

    float s = std::pow(std::min(1.0f, std::max(0.0f, supp)), std::max(0.1f, params.curve));
    float pulseMod = 1.0f;
    if (params.pulse > 0.001f && s > 0.05f) {
        pulseMod += params.pulse * 0.25f * s * std::sin(timeSec * (5.0f + s * 4.0f));
    }
    float effAlpha = std::min(1.0f, std::max(0.0f, params.intensity * s * pulseMod));
    float innerRadius = 0.85f + (params.radius - 0.85f) * s;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(S().context->Map(S().cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = static_cast<VignetteCBData*>(mapped.pData);
        cb->colorAndAlpha[0] = params.colorR;
        cb->colorAndAlpha[1] = params.colorG;
        cb->colorAndAlpha[2] = params.colorB;
        cb->colorAndAlpha[3] = effAlpha;
        cb->shapeParams[0] = innerRadius;
        cb->shapeParams[1] = params.softness;
        cb->shapeParams[2] = aspect;
        cb->shapeParams[3] = s;
        S().context->Unmap(S().cb, 0);
    }

    // Save minimal pipeline state before drawing fullscreen vignette
    ID3D11RenderTargetView* oldRtv = nullptr;
    ID3D11DepthStencilView* oldDsv = nullptr;
    S().context->OMGetRenderTargets(1, &oldRtv, &oldDsv);

    ID3D11BlendState* oldBlend = nullptr;
    FLOAT oldBlendFactor[4]{};
    UINT oldSampleMask = 0;
    S().context->OMGetBlendState(&oldBlend, oldBlendFactor, &oldSampleMask);

    ID3D11DepthStencilState* oldDs = nullptr;
    UINT oldStencilRef = 0;
    S().context->OMGetDepthStencilState(&oldDs, &oldStencilRef);

    ID3D11RasterizerState* oldRast = nullptr;
    S().context->RSGetState(&oldRast);

    D3D11_VIEWPORT oldVp{};
    UINT numVp = 1;
    S().context->RSGetViewports(&numVp, &oldVp);

    ID3D11InputLayout* oldIl = nullptr;
    S().context->IAGetInputLayout(&oldIl);
    D3D11_PRIMITIVE_TOPOLOGY oldTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    S().context->IAGetPrimitiveTopology(&oldTopo);

    ID3D11VertexShader* oldVs = nullptr;
    ID3D11PixelShader* oldPs = nullptr;
    S().context->VSGetShader(&oldVs, nullptr, nullptr);
    S().context->PSGetShader(&oldPs, nullptr, nullptr);

    ID3D11Buffer* oldCb = nullptr;
    S().context->PSGetConstantBuffers(0, 1, &oldCb);

    D3D11_VIEWPORT vp{0.0f, 0.0f, width, height, 0.0f, 1.0f};
    FLOAT blendFactor[4]{0.0f, 0.0f, 0.0f, 0.0f};

    S().context->OMSetRenderTargets(1, &S().rtv, nullptr);
    S().context->OMSetBlendState(S().blendState, blendFactor, 0xFFFFFFFFu);
    S().context->OMSetDepthStencilState(S().dsState, 0);
    S().context->RSSetState(S().rastState);
    S().context->RSSetViewports(1, &vp);
    S().context->IASetInputLayout(nullptr);
    S().context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    S().context->VSSetShader(S().vs, nullptr, 0);
    S().context->PSSetShader(S().ps, nullptr, 0);
    S().context->PSSetConstantBuffers(0, 1, &S().cb);
    S().context->Draw(3, 0);

    // Restore pipeline state
    S().context->PSSetConstantBuffers(0, 1, &oldCb);
    S().context->VSSetShader(oldVs, nullptr, 0);
    S().context->PSSetShader(oldPs, nullptr, 0);
    S().context->IASetInputLayout(oldIl);
    S().context->IASetPrimitiveTopology(oldTopo);
    if (numVp > 0) {
        S().context->RSSetViewports(numVp, &oldVp);
    }
    S().context->RSSetState(oldRast);
    S().context->OMSetDepthStencilState(oldDs, oldStencilRef);
    S().context->OMSetBlendState(oldBlend, oldBlendFactor, oldSampleMask);
    S().context->OMSetRenderTargets(1, &oldRtv, oldDsv);

    SafeRelease(oldCb);
    SafeRelease(oldPs);
    SafeRelease(oldVs);
    SafeRelease(oldIl);
    SafeRelease(oldRast);
    SafeRelease(oldDs);
    SafeRelease(oldBlend);
    SafeRelease(oldDsv);
    SafeRelease(oldRtv);
}

inline HRESULT __stdcall HookedPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    if (swapChain && (flags & DXGI_PRESENT_TEST) == 0) {
        RenderVignette(swapChain);
    }
    return S().origPresent(swapChain, syncInterval, flags);
}

} // namespace detail

inline void SetState(float suppression, float timeSec, const VignetteParams& params) {
    if (!detail::S().lockInit) {
        return;
    }
    EnterCriticalSection(&detail::S().lock);
    detail::S().suppression = suppression;
    detail::S().timeSec = timeSec;
    detail::S().params = params;
    LeaveCriticalSection(&detail::S().lock);
}

inline bool InstallHook() {
    if (detail::S().hookInstalled.load(std::memory_order_relaxed)) {
        return true;
    }

    if (!detail::S().lockInit) {
        InitializeCriticalSection(&detail::S().lock);
        detail::S().lockInit = true;
    }

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "GRW_Supp_DummyDX11";
    RegisterClassExA(&wc);

    HWND dummyWnd = CreateWindowExA(
        0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW,
        0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr
    );
    if (!dummyWnd) {
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC scDesc{};
    scDesc.BufferCount = 1;
    scDesc.BufferDesc.Width = 16;
    scDesc.BufferDesc.Height = 16;
    scDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.OutputWindow = dummyWnd;
    scDesc.SampleDesc.Count = 1;
    scDesc.Windowed = TRUE;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* dummySc = nullptr;
    ID3D11Device* dummyDev = nullptr;
    ID3D11DeviceContext* dummyCtx = nullptr;
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &featureLevel, 1, D3D11_SDK_VERSION,
        &scDesc, &dummySc, &dummyDev, nullptr, &dummyCtx
    );

    if (SUCCEEDED(hr) && dummySc) {
        void** vtable = *reinterpret_cast<void***>(dummySc);
        DWORD oldProtect = 0;
        if (VirtualProtect(&vtable[8], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            detail::S().swapVtable = vtable;
            detail::S().origPresent = reinterpret_cast<detail::PresentFn>(vtable[8]);
            vtable[8] = reinterpret_cast<void*>(&detail::HookedPresent);
            VirtualProtect(&vtable[8], sizeof(void*), oldProtect, &oldProtect);
            detail::S().hookInstalled.store(true, std::memory_order_relaxed);
        }
    }

    detail::SafeRelease(dummyCtx);
    detail::SafeRelease(dummyDev);
    detail::SafeRelease(dummySc);
    DestroyWindow(dummyWnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);

    return detail::S().hookInstalled.load(std::memory_order_relaxed);
}

inline void RemoveHook(bool processTerminating) {
    if (!processTerminating) {
        if (detail::S().hookInstalled.load(std::memory_order_relaxed) &&
            detail::S().swapVtable && detail::S().origPresent) {
            DWORD oldProtect = 0;
            if (VirtualProtect(&detail::S().swapVtable[8], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                detail::S().swapVtable[8] = reinterpret_cast<void*>(detail::S().origPresent);
                VirtualProtect(&detail::S().swapVtable[8], sizeof(void*), oldProtect, &oldProtect);
            }
            detail::S().hookInstalled.store(false, std::memory_order_relaxed);
        }

        detail::SafeRelease(detail::S().rtv);
        detail::S().lastBackBuffer = nullptr;
        detail::SafeRelease(detail::S().vs);
        detail::SafeRelease(detail::S().ps);
        detail::SafeRelease(detail::S().cb);
        detail::SafeRelease(detail::S().blendState);
        detail::SafeRelease(detail::S().rastState);
        detail::SafeRelease(detail::S().dsState);
        detail::SafeRelease(detail::S().context);
        detail::SafeRelease(detail::S().device);
    }

    if (detail::S().lockInit) {
        DeleteCriticalSection(&detail::S().lock);
        detail::S().lockInit = false;
    }
}

} // namespace vignette_dx11
