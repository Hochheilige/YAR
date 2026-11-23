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

bool d3d12_init_render(yar_device* device)
{
    return true;
}

void d3d12_terminate_render()
{
}
