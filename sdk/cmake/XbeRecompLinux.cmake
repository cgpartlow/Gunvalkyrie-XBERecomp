# The native Linux build: XbeRecomp.cmake's targets with the runtime's Windows host left out for runtime/platform/linux
# (an SDL3 window, sound and controllers, stand-ins for the Win32 calls the rest makes) and the Vulkan renderer alone.
#
# Nothing of the game is needed: xbe_recomp --host writes what the executable is built with from the config, and each
# player's PC builds the game's code from its own copy on the first start (platform/linux/game_code_linux.cpp), with
# the compiler folder made here. XBE_LINUX_TOOLCHAIN names a folder whose bin has the clang and ld.lld to ship; the
# distribution's, by default, only run where the same LLVM libraries are.
get_filename_component(XBE_SDK_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "The runtime is clang's: configure with -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++")
endif()

include(FetchContent)
set(ZYDIS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_DOXYGEN OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zydis GIT_REPOSITORY https://github.com/zyantific/zydis.git GIT_TAG v4.1.1 GIT_SHALLOW TRUE)
FetchContent_Declare(tomlplusplus GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git GIT_TAG v3.4.0 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.0 GIT_SHALLOW TRUE)
FetchContent_Declare(vulkan_headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git GIT_TAG v1.4.304
    GIT_SHALLOW TRUE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
# SDL has no other way to show a picture in a Wayland window (linux_host.cpp ShowPicture)
set(SDL_RENDER ON CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_ASSERTIONS release CACHE STRING "" FORCE)
# SDL's own for the string functions glibc has since 2.38 alone (runtime/platform/linux/old_glibc.cpp)
foreach(name STRLCPY STRLCAT WCSLCPY WCSLCAT)
    set(LIBC_HAS_${name} "" CACHE INTERNAL "" FORCE)
endforeach()
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.16 GIT_SHALLOW TRUE)
# Direct3D's types (ID3DBlob, DXGI_FORMAT, ComPtr), which the shared part of the renderers uses: headers alone
set(DXHEADERS_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(DXHEADERS_BUILD_GOOGLE_TEST OFF CACHE BOOL "" FORCE)
set(DXHEADERS_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(dxheaders GIT_REPOSITORY https://github.com/microsoft/DirectX-Headers.git GIT_TAG v1.614.1
    GIT_SHALLOW TRUE)
# HLSL to SPIR-V, the version the Windows build ships
FetchContent_Declare(dxc
    URL https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/linux_dxc_2025_07_14.x86_64.tar.gz
    URL_HASH SHA256=f2213da1fc99dc8778c8823078e16ba97c7f80f86a1d4520ab1adf4b462bc48c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(zydis tomlplusplus imgui vulkan_headers SDL3 dxheaders dxc)

set(XBE_HEADERS ${XBE_SDK_DIR}/runtime/platform/linux/include)
set(XBE_DX_HEADERS ${dxheaders_SOURCE_DIR}/include/wsl/stubs ${dxheaders_SOURCE_DIR}/include/directx
    ${dxheaders_SOURCE_DIR}/include)

set(XBE_IMGUI_SOURCES
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)

# x86 to C++ recompiler, for the build and for the player's PC. The C++ runtime in it: it runs from the compiler folder
set(XBE_COMPILER_DIR ${CMAKE_BINARY_DIR}/compiler)
file(GLOB XBE_RECOMP_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/tools/recomp/*.cpp ${XBE_SDK_DIR}/runtime/kernel/ordinals.cpp
     ${XBE_SDK_DIR}/runtime/platform/linux/old_glibc.cpp)
add_executable(xbe_recomp ${XBE_RECOMP_SOURCES})
set_target_properties(xbe_recomp PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${XBE_COMPILER_DIR})
target_include_directories(xbe_recomp PRIVATE ${XBE_SDK_DIR}/runtime ${XBE_SDK_DIR}/tools/recomp)
target_link_libraries(xbe_recomp PRIVATE Zydis tomlplusplus::tomlplusplus)
target_link_options(xbe_recomp PRIVATE -static-libstdc++ -static-libgcc)

# the compiler folder, as XbeRecomp.cmake's
set(XBE_LINUX_TOOLCHAIN "" CACHE PATH "A folder with bin/clang and bin/ld.lld to ship, empty for the ones found here")
if(XBE_LINUX_TOOLCHAIN)
    set(XBE_CLANG ${XBE_LINUX_TOOLCHAIN}/bin/clang)
    set(XBE_LLD ${XBE_LINUX_TOOLCHAIN}/bin/ld.lld)
else()
    get_filename_component(XBE_CLANG ${CMAKE_CXX_COMPILER} REALPATH)
    find_program(XBE_LLD ld.lld REQUIRED)
endif()
get_filename_component(XBE_CLANG ${XBE_CLANG} REALPATH)
get_filename_component(XBE_LLD ${XBE_LLD} REALPATH)
file(GLOB XBE_GAME_CONFIGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml
    ${CMAKE_CURRENT_SOURCE_DIR}/config/missed.txt)
file(GLOB XBE_FREESTANDING_HEADERS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/cpu/freestanding/*)
file(GLOB XBE_LAYOUTS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/xdk/*/layout.toml)
set(XBE_COPY_LAYOUTS)
foreach(layout ${XBE_LAYOUTS})
    get_filename_component(build_dir ${layout} DIRECTORY)
    get_filename_component(build ${build_dir} NAME)
    list(APPEND XBE_COPY_LAYOUTS COMMAND ${CMAKE_COMMAND} -E make_directory ${XBE_COMPILER_DIR}/xdk/${build}
         COMMAND ${CMAKE_COMMAND} -E copy_if_different ${layout} ${XBE_COMPILER_DIR}/xdk/${build})
endforeach()
add_custom_target(compiler_files ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${XBE_COMPILER_DIR}/config ${XBE_COMPILER_DIR}/include/cpu
            ${XBE_COMPILER_DIR}/include/freestanding
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_CLANG} ${XBE_COMPILER_DIR}/clang
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_LLD} ${XBE_COMPILER_DIR}/ld.lld
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_SDK_DIR}/tools/LLVM-LICENSE.txt ${XBE_COMPILER_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_GAME_CONFIGS} ${XBE_COMPILER_DIR}/config
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_SDK_DIR}/runtime/cpu/x86_ops.h
            ${XBE_SDK_DIR}/runtime/cpu/x86_context.h ${XBE_COMPILER_DIR}/include/cpu
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_FREESTANDING_HEADERS} ${XBE_COMPILER_DIR}/include/freestanding
    ${XBE_COPY_LAYOUTS}
    VERBATIM)

# the runtime without its Windows host and Direct3D's renderers
file(GLOB XBE_RUNTIME_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/*/*.cpp ${XBE_SDK_DIR}/runtime/platform/linux/*.cpp)
list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX
     "/app/(main|game_code|splash|handover|system_info|panel)\\.cpp$|/audio/xaudio2\\.cpp$|/gpu/(d3d11|d3d12)\\.cpp$")
set(XBE_GPU_SOURCES ${XBE_RUNTIME_SOURCES})
list(FILTER XBE_GPU_SOURCES INCLUDE REGEX "/gpu/|/platform/linux/(dxc|images)_linux\\.cpp$")

# Linux's stand-ins for Windows' headers, then what every target of the runtime is compiled with
function(xbe_linux_target target)
    target_include_directories(${target} BEFORE PRIVATE ${XBE_HEADERS})
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src ${XBE_SDK_DIR}/runtime)
    target_include_directories(${target} SYSTEM PRIVATE ${XBE_DX_HEADERS} ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_compile_options(${target} PRIVATE -fno-strict-aliasing -Wno-unknown-pragmas
                           "SHELL:-include ${XBE_HEADERS}/wide_files.h")
    target_compile_definitions(${target} PRIVATE IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(${target} PRIVATE tomlplusplus::tomlplusplus Vulkan::Headers SDL3::SDL3-static
                          ${CMAKE_DL_LIBS} pthread)
    target_link_options(${target} PRIVATE -fuse-ld=lld -static-libgcc)
    # DXC's own headers, which bring other stand-ins for the same types, go to the one file that uses them
    set_source_files_properties(${XBE_SDK_DIR}/runtime/platform/linux/dxc_linux.cpp PROPERTIES
        COMPILE_OPTIONS "-idirafter;${dxc_SOURCE_DIR}/include;-Wno-everything")
endfunction()
function(add_xbe_image target xbe config partitions game_dir)
    set(GEN ${CMAKE_BINARY_DIR}/generated/${game_dir})
    file(GLOB configs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml ${XBE_SDK_DIR}/xdk/*/layout.toml)
    add_custom_command(
        OUTPUT ${GEN}/image_symbols.h ${GEN}/host_bridge.cpp
        COMMAND xbe_recomp config/${config} ${GEN} --xdk ${XBE_SDK_DIR}/xdk --host
        COMMAND ${CMAKE_COMMAND} -E touch ${GEN}/image_symbols.h ${GEN}/host_bridge.cpp
        DEPENDS xbe_recomp ${configs}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        VERBATIM)
    # the xbe the config was made for: the executable checks the game it finds is that release. Its SHA-1 is in the
    # config, as no copy is here
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/config/${config} sha1 REGEX "^sha1 *=" LIMIT_COUNT 1)
    if(NOT sha1 MATCHES "\"([0-9a-f]+)\"")
        message(FATAL_ERROR "config/${config}: [xbe] needs sha1 = \"...\", the xbe's")
    endif()
    set(XBE_HASH ${CMAKE_CURRENT_BINARY_DIR}/${target}_xbe.cpp)
    file(CONFIGURE OUTPUT ${XBE_HASH} CONTENT "extern const char kImageSha1[] = \"${CMAKE_MATCH_1}\";\n")
    file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${game_dir}/*.cpp)
    add_executable(${target} ${XBE_RUNTIME_SOURCES} ${XBE_HOST_SOURCES} ${GAME_SOURCES} ${XBE_IMGUI_SOURCES} ${XBE_HASH}
                   ${GEN}/image_symbols.h ${GEN}/host_bridge.cpp)
    add_dependencies(${target} compiler_files)
    xbe_linux_target(${target})
    target_include_directories(${target} PRIVATE ${GEN})
    # the game's code finds the runtime in the executable's symbols
    set_target_properties(${target} PROPERTIES ENABLE_EXPORTS ON)
    target_link_options(${target} PRIVATE -rdynamic)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>/lib
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${dxc_SOURCE_DIR}/lib/libdxcompiler.so $<TARGET_FILE_DIR:${target}>/lib)
endfunction()
