#include "d3d11_hooks.h"

#include "engine_hooks.h"
#include "log.h"
#include "renderer.h"
#include "screen_assets.h"
#include "screen_fit.h"
#include "touch.h"

#include <MinHook.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#include <mutex>

namespace ep {
namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using PSSetSRVFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*);
using CreateSRVFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, ID3D11Resource*,
                                                const D3D11_SHADER_RESOURCE_VIEW_DESC*,
                                                ID3D11ShaderResourceView**);
using CreateTex2DFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*,
                                                  const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);

PresentFn g_present;
Present1Fn g_present1;
PSSetSRVFn g_psSetSrv;
CreateSRVFn g_createSrv;
CreateTex2DFn g_createTex2D;
std::atomic<bool> g_off{false};

// ---------------------------------------------------------------------------------------------
// Cabin screen. The game loads our 64x2048 BC3 placeholder (see screen_assets.h) in place of its GPS
// texture and fills it itself. We leave that texture completely alone and only swap the view at bind
// time: whenever the game binds a shader resource view of the placeholder, the pixel shader gets a view
// of our own BGRA texture instead. The renderer's frames are copied into that texture from Present.
// ---------------------------------------------------------------------------------------------
std::mutex g_screenMx;
ID3D11Texture2D* g_placeholder = nullptr;  // the game's texture (we keep one reference to compare pointers safely)
ID3D11Texture2D* g_ourTex = nullptr;       // our private BGRA texture
ID3D11ShaderResourceView* g_ourSrv = nullptr;
std::atomic<ID3D11ShaderResourceView*> g_ourSrvAtomic{nullptr};
ID3D11ShaderResourceView* g_retiredSrv = nullptr;
bool g_placeholderSrgb = false;

constexpr int kMaxSwap = 8;
std::atomic<ID3D11ShaderResourceView*> g_swap[kMaxSwap];  // the game's views of the placeholder

uint64_t g_screenUploaded = 0;
ID3D11Texture2D* g_screenUploadedTo = nullptr;
bool g_replaceTexture = true;
bool g_uploadFrames = true;
std::atomic<uint64_t> g_uploadCount{0};
std::atomic<bool> g_viewSeen{false};
ULONGLONG g_lastHeartbeat = 0;
bool g_removedLogged = false;

const char* RemovedReasonName(HRESULT hr) {
    switch (hr) {
        case S_OK: return "S_OK";
        case DXGI_ERROR_DEVICE_HUNG: return "DEVICE_HUNG";
        case DXGI_ERROR_DEVICE_REMOVED: return "DEVICE_REMOVED";
        case DXGI_ERROR_DEVICE_RESET: return "DEVICE_RESET";
        case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "DRIVER_INTERNAL_ERROR";
        case DXGI_ERROR_INVALID_CALL: return "INVALID_CALL";
        default: return "other";
    }
}

void LogDesc(const char* what, const D3D11_TEXTURE2D_DESC& d, bool hasInit) {
    Logf("SCREEN %s: %ux%u fmt=%u mips=%u array=%u samples=%u usage=%u bind=0x%x cpu=0x%x misc=0x%x init=%d", what, d.Width,
         d.Height, static_cast<unsigned>(d.Format), d.MipLevels, d.ArraySize, d.SampleDesc.Count,
         static_cast<unsigned>(d.Usage), d.BindFlags, d.CPUAccessFlags, d.MiscFlags, hasInit ? 1 : 0);
}

// Our placeholder file is a plain BC3 texture with one mip level, created without data, shortly after the game was made to
// look it up. Other game textures can have the same size (a curb strip is 64x2048 too), so every one of these has to match:
// the same size alone once made the plugin treat a road texture as the screen.
bool IsPlaceholder(const D3D11_TEXTURE2D_DESC* d) {
    return d->Width == kPlaceholderWidth && d->Height == kPlaceholderHeight && d->ArraySize == 1 && d->MipLevels == 1 &&
           d->SampleDesc.Count == 1 && d->Usage == D3D11_USAGE_DEFAULT && d->BindFlags == D3D11_BIND_SHADER_RESOURCE &&
           d->CPUAccessFlags == 0 && d->MiscFlags == 0 &&
           (d->Format == DXGI_FORMAT_BC3_UNORM || d->Format == DXGI_FORMAT_BC3_UNORM_SRGB ||
            d->Format == DXGI_FORMAT_BC3_TYPELESS) &&
           EngineRedirectRecent(60000);
}

bool IsSwapSrv(ID3D11ShaderResourceView* s) {
    for (auto& slot : g_swap) {
        if (slot.load(std::memory_order_relaxed) == s) return true;
    }
    return false;
}

void AddSwapSrv(ID3D11ShaderResourceView* s) {
    for (auto& slot : g_swap) {
        if (slot.load() == s) return;
    }
    for (auto& slot : g_swap) {
        ID3D11ShaderResourceView* expected = nullptr;
        if (slot.compare_exchange_strong(expected, s)) return;
    }
    Logf("SCREEN too many views of the placeholder, ignoring one");
}

void RemoveSwapSrv(ID3D11ShaderResourceView* s) {
    for (auto& slot : g_swap) {
        ID3D11ShaderResourceView* expected = s;
        slot.compare_exchange_strong(expected, nullptr);
    }
}

// A bind on the render thread may still be using the old view: it lives until the next one is retired.
void RetireViewLocked(ID3D11ShaderResourceView* view) {
    if (!view) return;
    if (g_retiredSrv) g_retiredSrv->Release();
    g_retiredSrv = view;
}

// The game created its placeholder texture: make our private texture next to it.
void OnPlaceholderCreated(ID3D11Device* dev, const D3D11_TEXTURE2D_DESC& d, ID3D11Texture2D* placeholder, bool hasInit) {
    LogDesc("placeholder created by the game", d, hasInit);

    D3D11_TEXTURE2D_DESC nd{};
    nd.Width = kScreenWidth;
    nd.Height = kScreenHeight;
    nd.MipLevels = 1;
    nd.ArraySize = 1;
    nd.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
    nd.SampleDesc.Count = 1;
    nd.Usage = D3D11_USAGE_DEFAULT;
    nd.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D* tex = nullptr;
    HRESULT hr = g_createTex2D(dev, &nd, nullptr, &tex);  // the original function: do not re-enter our hook
    if (FAILED(hr) || !tex) {
        Logf("SCREEN could not create our texture: 0x%08lx", static_cast<unsigned long>(hr));
        return;
    }
    std::lock_guard<std::mutex> lock(g_screenMx);
    if (g_ourSrv) {
        g_ourSrvAtomic = nullptr;
        RetireViewLocked(g_ourSrv);
        g_ourSrv = nullptr;
    }
    if (g_ourTex) g_ourTex->Release();
    if (g_placeholder) g_placeholder->Release();
    g_ourTex = tex;
    g_placeholder = placeholder;
    g_placeholder->AddRef();
    g_placeholderSrgb = d.Format == DXGI_FORMAT_BC3_UNORM_SRGB;
    Logf("SCREEN our %ux%u texture created next to the game's placeholder %p (thread %lu)", nd.Width, nd.Height,
         static_cast<void*>(placeholder), GetCurrentThreadId());
    FitReset("new screen texture");  // a new truck / reload: measure the display again
    TouchResetScan();
}

// The game made a view of the placeholder: make the matching view of our texture.
void OnPlaceholderViewCreated(ID3D11Device* dev, ID3D11ShaderResourceView* gameView,
                              const D3D11_SHADER_RESOURCE_VIEW_DESC* desc) {
    std::lock_guard<std::mutex> lock(g_screenMx);
    if (!g_ourTex) return;
    bool srgb = desc ? desc->Format == DXGI_FORMAT_BC3_UNORM_SRGB : g_placeholderSrgb;

    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
    vd.Format = srgb ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM;
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* ours = nullptr;
    HRESULT hr = g_createSrv(dev, g_ourTex, &vd, &ours);
    if (FAILED(hr) || !ours) {
        Logf("SCREEN could not create our view: 0x%08lx", static_cast<unsigned long>(hr));
        return;
    }
    ID3D11ShaderResourceView* old = g_ourSrv;
    g_ourSrv = ours;
    g_ourSrvAtomic = ours;
    g_viewSeen = true;
    TouchSetScreenView(ours);
    RetireViewLocked(old);
    AddSwapSrv(gameView);
    Logf("SCREEN game view %p of the placeholder will show our texture (%s)", static_cast<void*>(gameView),
         srgb ? "sRGB" : "linear");
}

HRESULT STDMETHODCALLTYPE HookCreateTexture2D(ID3D11Device* dev, const D3D11_TEXTURE2D_DESC* desc,
                                              const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture2D** out) {
    HRESULT hr = g_createTex2D(dev, desc, init, out);
    if (g_off || !desc || !out) return hr;
    if (FAILED(hr)) {
        static std::atomic<int> failures{0};
        if (failures.fetch_add(1) < 12) {
            LogDesc("CreateTexture2D FAILED", *desc, init != nullptr);
            Logf("SCREEN   hr=0x%08lx deviceRemovedReason=%s", static_cast<unsigned long>(hr),
                 RemovedReasonName(dev->GetDeviceRemovedReason()));
        }
        return hr;
    }
    if (g_replaceTexture && *out && IsPlaceholder(desc)) OnPlaceholderCreated(dev, *desc, *out, init != nullptr);
    return hr;
}

void UploadScreenFrame() {
    ID3D11Texture2D* tex = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_screenMx);
        tex = g_ourTex;
        if (tex) tex->AddRef();
    }
    if (!tex) return;

    ID3D11Device* dev = nullptr;
    tex->GetDevice(&dev);
    if (dev) {
        if (!g_removedLogged) {
            HRESULT reason = dev->GetDeviceRemovedReason();
            if (reason != S_OK) {
                g_removedLogged = true;
                Logf("SCREEN !!! the graphics device was removed: %s (0x%08lx) after %llu uploads", RemovedReasonName(reason),
                     static_cast<unsigned long>(reason), static_cast<unsigned long long>(g_uploadCount));
            }
        }
        ULONGLONG now = GetTickCount64();
        if (now - g_lastHeartbeat > 60000) {
            g_lastHeartbeat = now;
            Logf("SCREEN alive: %llu frames uploaded so far", static_cast<unsigned long long>(g_uploadCount));
        }
    }

    if (g_uploadFrames && dev && !g_removedLogged) {
        if (tex != g_screenUploadedTo) {
            g_screenUploadedTo = tex;
            g_screenUploaded = 0;
        }
        FrameView frame;
        if (RendererLockFrame(g_screenUploaded, &frame)) {
            ID3D11DeviceContext* ctx = nullptr;
            dev->GetImmediateContext(&ctx);
            if (ctx) {
                ctx->UpdateSubresource(tex, 0, nullptr, frame.data, frame.pitch, 0);
                ctx->Release();
                if (g_uploadCount == 0) Logf("SCREEN first frame uploaded (%ux%u)", frame.width, frame.height);
                ++g_uploadCount;
            }
            g_screenUploaded = frame.version;
            RendererUnlockFrame();
        }
    }
    if (dev) dev->Release();
    tex->Release();
}

void STDMETHODCALLTYPE HookPSSetSRV(ID3D11DeviceContext* ctx, UINT start, UINT n, ID3D11ShaderResourceView* const* srvsIn) {
    if (g_off || !srvsIn || n == 0 || n > 128) return g_psSetSrv(ctx, start, n, srvsIn);

    // Cabin screen: the game binds its view of the placeholder, the shader gets ours.
    ID3D11ShaderResourceView* swapped[128];
    ID3D11ShaderResourceView* const* srvs = srvsIn;
    if (ID3D11ShaderResourceView* ours = g_ourSrvAtomic.load(std::memory_order_relaxed)) {
        bool any = false;
        bool isScreen[128];
        for (UINT i = 0; i < n; ++i) {
            ID3D11ShaderResourceView* s = srvsIn[i];
            isScreen[i] = s && IsSwapSrv(s);
            if (isScreen[i]) {
                if (!any) {
                    memcpy(swapped, srvsIn, n * sizeof(swapped[0]));
                    any = true;
                }
                swapped[i] = ours;
            }
        }
        if (any) srvs = swapped;
        if (any || TouchHasBindings()) TouchNoteBind(ctx, start, n, isScreen);  // where is the screen bound?
    }
    g_psSetSrv(ctx, start, n, srvs);
}

HRESULT STDMETHODCALLTYPE HookCreateSRV(ID3D11Device* dev, ID3D11Resource* res,
                                        const D3D11_SHADER_RESOURCE_VIEW_DESC* desc, ID3D11ShaderResourceView** out) {
    HRESULT hr = g_createSrv(dev, res, desc, out);
    if (g_off) return hr;
    static std::atomic<int> srvFailures{0};
    if (FAILED(hr) && srvFailures.fetch_add(1) < 12) {
        Logf("SCREEN CreateShaderResourceView FAILED hr=0x%08lx deviceRemovedReason=%s", static_cast<unsigned long>(hr),
             RemovedReasonName(dev->GetDeviceRemovedReason()));
    }
    if (SUCCEEDED(hr) && out && *out) {
        // A new view may reuse the address of a released one: forget what we knew about it.
        RemoveSwapSrv(*out);
        bool isPlaceholder = false;
        if (res) {
            std::lock_guard<std::mutex> lock(g_screenMx);
            isPlaceholder = res == g_placeholder;
        }
        if (isPlaceholder) OnPlaceholderViewCreated(dev, *out, desc);
    }
    return hr;
}

void OnFrame(IDXGISwapChain* sc) {
    UploadScreenFrame();
    TouchOnPresent(sc);
}

thread_local int t_presentDepth = 0;

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (!g_off && t_presentDepth == 0) OnFrame(sc);
    ++t_presentDepth;
    HRESULT hr = g_present(sc, sync, flags);
    --t_presentDepth;
    return hr;
}

// Mouse: the draw calls that show the screen are repeated once into a 1x1 probe target.
using DrawIndexedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
using DrawIndexedInstancedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
DrawIndexedFn g_drawIndexed;
DrawIndexedInstancedFn g_drawIndexedInstanced;

// The display mesh is read once per screen (shape for the fit), and replayed for the mouse / orientation scan.
void STDMETHODCALLTYPE HookDrawIndexed(ID3D11DeviceContext* ctx, UINT count, UINT start, INT base) {
    if (!g_off) {
        if (TouchHasBindings() && FitNeedsGeometry() && TouchScreenBound(ctx)) FitCaptureGeometry(ctx, count, start, base);
        if (TouchNeedsReplay(ctx)) TouchReplay(ctx, [&] { g_drawIndexed(ctx, count, start, base); });
    }
    g_drawIndexed(ctx, count, start, base);
}

void STDMETHODCALLTYPE HookDrawIndexedInstanced(ID3D11DeviceContext* ctx, UINT count, UINT instances, UINT start, INT base,
                                                UINT startInstance) {
    if (!g_off) {
        if (TouchHasBindings() && FitNeedsGeometry() && TouchScreenBound(ctx)) FitCaptureGeometry(ctx, count, start, base);
        if (TouchNeedsReplay(ctx)) {
            TouchReplay(ctx, [&] { g_drawIndexedInstanced(ctx, count, instances, start, base, startInstance); });
        }
    }
    g_drawIndexedInstanced(ctx, count, instances, start, base, startInstance);
}

using CreateInputLayoutFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_INPUT_ELEMENT_DESC*, UINT, const void*,
                                                        SIZE_T, ID3D11InputLayout**);
CreateInputLayoutFn g_createInputLayout;

HRESULT STDMETHODCALLTYPE HookCreateInputLayout(ID3D11Device* dev, const D3D11_INPUT_ELEMENT_DESC* elements, UINT count,
                                                const void* code, SIZE_T codeLen, ID3D11InputLayout** out) {
    HRESULT hr = g_createInputLayout(dev, elements, count, code, codeLen, out);
    if (SUCCEEDED(hr) && out && *out && !g_off) FitOnCreateInputLayout(*out, elements, count);  // remembered for the screen fit
    return hr;
}

HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* pp) {
    if (!g_off && t_presentDepth == 0) OnFrame(sc);
    ++t_presentDepth;
    HRESULT hr = g_present1(sc, sync, flags, pp);
    --t_presentDepth;
    return hr;
}

LRESULT CALLBACK DummyWndProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

}  // namespace

bool D3D11HooksInstall(bool replaceTexture, bool uploadFrames, bool touch) {
    g_replaceTexture = replaceTexture;
    g_uploadFrames = uploadFrames;
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DummyWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EtsNowPlayingDummy";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 16, 16, nullptr, nullptr,
                                wc.hInstance, nullptr);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = sd.BufferDesc.Height = 16;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                               D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
    if (FAILED(hr)) {
        Logf("D3D11 dummy device failed: 0x%08lx", static_cast<unsigned long>(hr));
        if (hwnd) DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    auto vt = [](void* obj) { return *reinterpret_cast<void***>(obj); };
    void* present = vt(sc)[8];
    void* createTex2D = vt(dev)[5];
    void* createSrv = vt(dev)[7];
    void* psSetSrv = vt(ctx)[8];
    void* drawIndexed = vt(ctx)[12];
    void* drawIndexedInstanced = vt(ctx)[20];
    void* createInputLayout = vt(dev)[11];
    void* present1 = nullptr;
    IDXGISwapChain1* sc1 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&sc1)))) {
        present1 = vt(sc1)[22];
        sc1->Release();
    }

    ctx->Release();
    dev->Release();
    sc->Release();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    bool ok = true;
    auto hook = [&](const char* name, void* target, void* detour, void** orig) {
        if (!target) return;
        MH_STATUS st = MH_CreateHook(target, detour, orig);
        if (st != MH_OK) {
            Logf("D3D11 hook %s failed: %s", name, MH_StatusToString(st));
            ok = false;
        }
    };
    hook("Present", present, reinterpret_cast<void*>(&HookPresent), reinterpret_cast<void**>(&g_present));
    hook("Present1", present1, reinterpret_cast<void*>(&HookPresent1), reinterpret_cast<void**>(&g_present1));
    hook("CreateTexture2D", createTex2D, reinterpret_cast<void*>(&HookCreateTexture2D),
         reinterpret_cast<void**>(&g_createTex2D));
    hook("CreateShaderResourceView", createSrv, reinterpret_cast<void*>(&HookCreateSRV),
         reinterpret_cast<void**>(&g_createSrv));
    hook("PSSetShaderResources", psSetSrv, reinterpret_cast<void*>(&HookPSSetSRV),
         reinterpret_cast<void**>(&g_psSetSrv));
    if (touch || FitEnabled()) {  // draw hooks cost a little on every draw call, so only when they are needed
        hook("DrawIndexed", drawIndexed, reinterpret_cast<void*>(&HookDrawIndexed), reinterpret_cast<void**>(&g_drawIndexed));
        hook("DrawIndexedInstanced", drawIndexedInstanced, reinterpret_cast<void*>(&HookDrawIndexedInstanced),
             reinterpret_cast<void**>(&g_drawIndexedInstanced));
    }
    if (FitEnabled()) {
        hook("CreateInputLayout", createInputLayout, reinterpret_cast<void*>(&HookCreateInputLayout),
             reinterpret_cast<void**>(&g_createInputLayout));
    }
    if (!ok) return false;
    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        Logf("D3D11 MH_EnableHook failed");
        return false;
    }
    TouchInit(touch, g_psSetSrv);
    Logf("D3D11 hooks installed (Present=%p Present1=%p CreateTex2D=%p CreateSRV=%p PSSetSRV=%p)", present, present1,
         createTex2D, createSrv, psSetSrv);
    return true;
}

bool D3D11ScreenSeen() {
    const bool view = g_viewSeen.load();
    const uint64_t uploads = g_uploadCount.load();
    const bool seen = view && (!g_uploadFrames || uploads > 0);
    if (!seen) Logf("SCREEN state: view=%d frames uploaded=%llu", view ? 1 : 0, static_cast<unsigned long long>(uploads));
    return seen;
}

void D3D11HooksDisable() {
    g_off = true;
}

}  // namespace ep
