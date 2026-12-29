if(NOT WIN32)
    # the same on Linux, Vulkan alone: cmake --build --preset linux --target renderer_test
    add_executable(renderer_test EXCLUDE_FROM_ALL renderer_test.cpp ${XBE_GPU_SOURCES} ${XBE_IMGUI_SOURCES}
                   ${XBE_SDK_DIR}/runtime/platform/linux/win32_compat.cpp test_host_linux.cpp)
    set_target_properties(renderer_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    xbe_linux_target(renderer_test)
    return()
endif()

# renderer_test (tests\run.bat): the renderers alone, no part of the game. Not built with it: only when asked for
file(GLOB TEST_GPU_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/gpu/*.cpp)
add_executable(renderer_test EXCLUDE_FROM_ALL renderer_test.cpp ${TEST_GPU_SOURCES} ${XBE_IMGUI_SOURCES})
# beside the game's executable, where the Vulkan renderer's shader compiler is
set_target_properties(renderer_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
target_include_directories(renderer_test PRIVATE ${XBE_SDK_DIR}/runtime)
target_include_directories(renderer_test SYSTEM PRIVATE ${imgui_SOURCE_DIR})
target_compile_options(renderer_test PRIVATE -fno-strict-aliasing)
target_compile_definitions(renderer_test PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
target_link_libraries(renderer_test PRIVATE Vulkan::Headers d3d11 d3d12 dxgi dxguid d3dcompiler ole32 windowscodecs dwmapi)
add_custom_command(TARGET renderer_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_DXC_DIR}/dxcompiler.dll ${XBE_DXC_DIR}/dxil.dll
            $<TARGET_FILE_DIR:renderer_test>)
