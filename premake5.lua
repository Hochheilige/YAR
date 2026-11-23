
toolset "msc"
filter { "system:windows", "kind:StaticLib" }
    systemversion "latest"

workspace "Yet_Another_Renderer"
    architecture "x64"
    configurations { "Debug", "Release", "Profile" }
    startproject "Application"

    outputdir = "build/%{cfg.architecture}/%{cfg.buildcfg}/output"

project "Engine"
    location "makefiles"
    kind "StaticLib"
    language "C++"
    compileas "C++"
    cppdialect "C++latest"
    staticruntime "off"

    debugdir (outputdir)
    targetdir ("build/%{cfg.architecture}/%{cfg.buildcfg}/lib")
    objdir ("build/%{cfg.architecture}/%{cfg.buildcfg}/intermediate")

    files {
        "source/engine/**.cpp",
        "source/engine/render_impl/**.cpp",
        "source/engine/math/**.cpp",
        "external/glad/src/**.c",
        "external/imgui/imgui.cpp",
        "external/imgui/imgui_draw.cpp",
        "external/imgui/imgui_demo.cpp",
        "external/imgui/imgui_tables.cpp",
        "external/imgui/imgui_widgets.cpp",
        "external/imgui/backends/imgui_impl_win32.cpp",
        "external/imgui/backends/imgui_impl_opengl3.cpp",
        "external/spirv-reflect/spirv_reflect.cpp",
        "external/spirv-cross/spirv_parser.cpp",
        "external/spirv-cross/spirv_glsl.cpp",
        "external/spirv-cross/spirv_cross.cpp",
        "external/spirv-cross/spirv_cross_util.cpp",
        "external/spirv-cross/spirv_cross_parsed_ir.cpp",
        "external/spirv-cross/spirv_cfg.cpp",
        "source/engine/**.h",
        "source/engine/math/**.h",
    }

    includedirs {
        "external/agility_sdk/include",
        "external/glad/include",
        "external/imgui",
        "external/spirv-reflect",
        "external/spirv-cross",
        "external/stb",
        "external/assimp/include",
        "external/assimp/build/include",
        "external/meshoptimizer/src",
        "external/directx-math/Inc",
        "external/directx-tex/DirectXTex"
    }

    filter { "configurations:Debug" }
        libdirs {
            "external/lib/Debug"
        }
        links {
            "opengl32",
            "dwmapi",
            "d3d12",
            "dxgi",
            "dxguid",
            "dxcompiler",
            "zlibstaticd",
            "assimp-vc143-mtd",
            "meshoptimizer",
            "DirectXTex"
        }
        symbols "On"
        runtime "Debug"

    filter { "configurations:Release" }
        libdirs {
            "external/lib/Release"
        }
        links {
            "opengl32",
            "dwmapi",
            "d3d12",
            "dxgi",
            "dxguid",
            "dxcompiler",
            "zlibstatic",
            "assimp-vc143-mt",
            "meshoptimizer",
            "DirectXTex"
        }
        optimize "On"
        runtime "Release"

    -- Optimized build with the CPU/GPU profiler compiled in.
    filter { "configurations:Profile" }
        libdirs {
            "external/lib/Release"
        }
        links {
            "opengl32",
            "dwmapi",
            "d3d12",
            "dxgi",
            "dxguid",
            "dxcompiler",
            "zlibstatic",
            "assimp-vc143-mt",
            "meshoptimizer",
            "DirectXTex"
        }
        defines { "YAR_PROFILE_ENABLED" }
        optimize "On"
        symbols "On"
        runtime "Release"

project "Application"
    location "makefiles"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++latest"
    staticruntime "off"

    targetdir (outputdir)
    debugdir (outputdir)
    objdir ("build/%{cfg.architecture}/%{cfg.buildcfg}/intermediate")
    targetname "Application"

    files {
        "source/application/app.cpp"
    }

    includedirs {
        "source/engine/",
        "external/glad/include",
        "external/imgui",
        "external/directx-math/Inc",
        "external/stb",
        "external/assimp/include",
        "external/assimp/build/include",
        "external/meshoptimizer/src",
    }

    libdirs {
        "build/%{cfg.architecture}/%{cfg.buildcfg}/lib"
    }
    links {
        "Engine",
    }

    -- D3D12SDKPath in render_d3d12.cpp points the runtime at this folder.
    postbuildcommands {
        "{MKDIR} \"%{cfg.targetdir}/D3D12\"",
        "{COPYFILE} \"%{wks.location}/external/agility_sdk/bin/D3D12Core.dll\" \"%{cfg.targetdir}/D3D12\"",
        "{COPYFILE} \"%{wks.location}/external/agility_sdk/bin/d3d12SDKLayers.dll\" \"%{cfg.targetdir}/D3D12\"",
    }

    filter { "configurations:Debug" }
        symbols "On"
        runtime "Debug"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\"",
            "{COPY} \"%{wks.location}/assets\" \"%{cfg.targetdir}/assets\""
        }

    filter { "configurations:Release" }
        optimize "On"
        runtime "Release"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\"",
            "{COPY} \"%{wks.location}/assets\" \"%{cfg.targetdir}/assets\""
        }

    filter { "configurations:Profile" }
        defines { "YAR_PROFILE_ENABLED" }
        optimize "On"
        symbols "On"
        runtime "Release"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\"",
            "{COPY} \"%{wks.location}/assets\" \"%{cfg.targetdir}/assets\""
        }

        
project "Raytracer"
    location "makefiles"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++latest"
    staticruntime "off"

    targetdir (outputdir)
    debugdir (outputdir)
    objdir ("build/%{cfg.architecture}/%{cfg.buildcfg}/intermediate/Raytracer")
    targetname "Raytracer"

    files {
        "source/application/raytracing_app.cpp"
    }

    includedirs {
        "source/engine/",
        "external/glad/include",
        "external/imgui",
        "external/directx-math/Inc",
        "external/stb",
        "external/assimp/include",
        "external/assimp/build/include",
        "external/meshoptimizer/src",
    }

    libdirs {
        "build/%{cfg.architecture}/%{cfg.buildcfg}/lib"
    }
    links {
        "Engine",
    }

    -- D3D12SDKPath in render_d3d12.cpp points the runtime at this folder.
    postbuildcommands {
        "{MKDIR} \"%{cfg.targetdir}/D3D12\"",
        "{COPYFILE} \"%{wks.location}/external/agility_sdk/bin/D3D12Core.dll\" \"%{cfg.targetdir}/D3D12\"",
        "{COPYFILE} \"%{wks.location}/external/agility_sdk/bin/d3d12SDKLayers.dll\" \"%{cfg.targetdir}/D3D12\"",
    }

    filter { "configurations:Debug" }
        symbols "On"
        runtime "Debug"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\""
        }

    filter { "configurations:Release" }
        optimize "On"
        runtime "Release"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\""
        }

    filter { "configurations:Profile" }
        defines { "YAR_PROFILE_ENABLED" }
        optimize "On"
        symbols "On"
        runtime "Release"
        postbuildcommands {
            "py \"%{prj.location}/scripts/compile_shaders_to_spirv.py\" \"%{wks.location}/source/shaders\" \"%{cfg.targetdir}/shaders\""
        }
