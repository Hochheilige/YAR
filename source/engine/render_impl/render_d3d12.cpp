#include "../render.h"
#include "../window.h"
#include "../render_internal.h"

#define NOMINMAX
#include <Windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>

// Read by the system d3d12.dll from the exe to load D3D12Core.dll from the Agility SDK.
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

struct yar_d3d12_device
{
    IDXGIFactory7* factory;
    IDXGIAdapter3* adapter;
    ID3D12Device16* device;
    ID3D12DebugDevice2* debug_device;
};

static yar_d3d12_device d3d12 = {};

static constexpr bool d3d12_gpu_based_validation = false;

bool d3d12_init_render(yar_device* device)
{
    HRESULT hr = S_OK;

    UINT dxgi_factory_flags = 0u;

#if (_DEBUG)
    ID3D12Debug* debug = nullptr;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
    {
        debug->EnableDebugLayer();

        ID3D12Debug1* debug1 = nullptr;
        if (d3d12_gpu_based_validation && SUCCEEDED(debug->QueryInterface(IID_PPV_ARGS(&debug1))))
        {
            debug1->SetEnableGPUBasedValidation(TRUE);
            debug1->Release();
        }

        debug->Release();
        dxgi_factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
    }
#endif

    hr = CreateDXGIFactory2(dxgi_factory_flags, IID_PPV_ARGS(&d3d12.factory));
    if (FAILED(hr) && dxgi_factory_flags != 0u)
        hr = CreateDXGIFactory2(0u, IID_PPV_ARGS(&d3d12.factory));

    if (FAILED(hr))
        return false;

    for (uint32_t i = 0; 
        d3d12.factory->EnumAdapterByGpuPreference(i, 
            DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&d3d12.adapter)) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc = {};
        d3d12.adapter->GetDesc1(&desc);

        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            d3d12.adapter->Release();
            d3d12.adapter = nullptr;
            continue;
        }

        if (SUCCEEDED(D3D12CreateDevice(d3d12.adapter, D3D_FEATURE_LEVEL_12_0, __uuidof(ID3D12Device), nullptr)))
            break;

        d3d12.adapter->Release();
        d3d12.adapter = nullptr;
    }

    if (d3d12.adapter == nullptr)
        return false;

    hr = D3D12CreateDevice(d3d12.adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d3d12.device));
    if (FAILED(hr))
        return false;

#if (_DEBUG)
    d3d12.device->QueryInterface(IID_PPV_ARGS(&d3d12.debug_device));
#endif

    return true;
}

void d3d12_terminate_render()
{
    if (d3d12.device)
        d3d12.device->Release();
    if (d3d12.adapter)
        d3d12.adapter->Release();
    if (d3d12.factory)
        d3d12.factory->Release();

    if (d3d12.debug_device)
    {
        d3d12.debug_device->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
        d3d12.debug_device->Release();
    }

    d3d12 = {};
}
