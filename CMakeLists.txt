cmake_minimum_required(VERSION 3.28)

cmake_policy(SET CMP0091 NEW)
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "ProgramDatabase")

project(VoxelizeEngine VERSION 0.2.0 LANGUAGES CXX)

if(MSVC)
    add_compile_options(/Zi)
endif()

include(CTest)
include(GNUInstallDirs)

option(VOXELIZE_BUILD_TESTS "Build native unit tests" ${BUILD_TESTING})
set(VOXELIZE_RENDERER_BACKEND "vulkan" CACHE STRING "Renderer backend used by the demo app")
set_property(CACHE VOXELIZE_RENDERER_BACKEND PROPERTY STRINGS vulkan diligent)

if(NOT VOXELIZE_RENDERER_BACKEND STREQUAL "vulkan" AND
   NOT VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
    message(FATAL_ERROR "VOXELIZE_RENDERER_BACKEND must be either 'vulkan' or 'diligent'")
endif()

if(VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
    include(FetchContent)

    # DiligentFX depends on DiligentTools. Build only the native candidate
    # backend for this platform and the FX components used by the prototype.
    set(DILIGENT_BUILD_TOOLS ON CACHE BOOL "Build DiligentTools required by DiligentFX" FORCE)
    set(DILIGENT_BUILD_FX ON CACHE BOOL "Build DiligentFX for renderer evaluation" FORCE)
    set(DILIGENT_BUILD_SAMPLES OFF CACHE BOOL "Do not build upstream Diligent samples" FORCE)
    set(DILIGENT_BUILD_TESTS OFF CACHE BOOL "Do not build upstream Diligent tests" FORCE)
    set(DILIGENT_BUILD_CORE_TESTS OFF CACHE BOOL "Do not build upstream Diligent tests" FORCE)
    set(DILIGENT_BUILD_TOOLS_TESTS OFF CACHE BOOL "Do not build upstream Diligent tests" FORCE)
    set(DILIGENT_BUILD_FX_TESTS OFF CACHE BOOL "Do not build upstream Diligent tests" FORCE)
    set(DILIGENT_BUILD_SAMPLES_TESTS OFF CACHE BOOL "Do not build upstream Diligent tests" FORCE)
    set(DILIGENT_NO_DIRECT3D11 ON CACHE BOOL "Disable unused Direct3D 11 backend" FORCE)
    set(DILIGENT_NO_OPENGL ON CACHE BOOL "Disable unused OpenGL backend" FORCE)
    if(WIN32)
        set(DILIGENT_NO_DIRECT3D12 OFF CACHE BOOL "Enable the native Windows backend" FORCE)
        set(DILIGENT_NO_VULKAN ON CACHE BOOL "Disable the unused Vulkan backend on Windows" FORCE)
    else()
        set(DILIGENT_NO_DIRECT3D12 ON CACHE BOOL "Disable the unused Direct3D 12 backend" FORCE)
        set(DILIGENT_NO_VULKAN OFF CACHE BOOL "Enable the Vulkan backend" FORCE)
    endif()
    set(DILIGENT_NO_WEBGPU ON CACHE BOOL "Build only the Vulkan candidate backend" FORCE)
    set(DILIGENT_NO_ARCHIVER ON CACHE BOOL "Disable unused Diligent archiver" FORCE)
    set(DILIGENT_NO_RENDER_STATE_PACKAGER ON CACHE BOOL "Disable unused Diligent tool" FORCE)

    FetchContent_Declare(diligent_engine
        GIT_REPOSITORY https://github.com/DiligentGraphics/DiligentEngine.git
        GIT_TAG 5301bfd3bb36fe231fee31ae2a28a4e5175a7551
        GIT_SUBMODULES DiligentCore DiligentFX DiligentTools
        GIT_SUBMODULES_RECURSE TRUE
    )
    FetchContent_MakeAvailable(diligent_engine)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 CONFIG REQUIRED)
find_package(flecs CONFIG REQUIRED)
find_package(Vulkan REQUIRED)
find_package(vk-bootstrap CONFIG REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
find_path(TASKFLOW_INCLUDE_DIR NAMES taskflow/taskflow.hpp REQUIRED)
find_program(VOXELIZE_GLSLANG_VALIDATOR
    NAMES glslangValidator
    HINTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/glslang"
    NO_DEFAULT_PATH
    REQUIRED
)

set(VOXELIZE_SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/shaders")
set(VOXELIZE_VERTEX_SHADER "${VOXELIZE_SHADER_OUTPUT_DIR}/voxel_scene.vert.spv")
set(VOXELIZE_FRAGMENT_SHADER "${VOXELIZE_SHADER_OUTPUT_DIR}/voxel_scene.frag.spv")
add_custom_command(
    OUTPUT "${VOXELIZE_VERTEX_SHADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${VOXELIZE_SHADER_OUTPUT_DIR}"
    COMMAND "${VOXELIZE_GLSLANG_VALIDATOR}" -V --target-env vulkan1.0
        -o "${VOXELIZE_VERTEX_SHADER}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/voxel_scene.vert"
    DEPENDS shaders/voxel_scene.vert
    VERBATIM
)
add_custom_command(
    OUTPUT "${VOXELIZE_FRAGMENT_SHADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${VOXELIZE_SHADER_OUTPUT_DIR}"
    COMMAND "${VOXELIZE_GLSLANG_VALIDATOR}" -V --target-env vulkan1.0
        -o "${VOXELIZE_FRAGMENT_SHADER}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/voxel_scene.frag"
    DEPENDS shaders/voxel_scene.frag
    VERBATIM
)
add_custom_target(voxelize_shaders DEPENDS
    "${VOXELIZE_VERTEX_SHADER}"
    "${VOXELIZE_FRAGMENT_SHADER}"
)

add_library(voxelize_core
    src/engine/core/assert.cpp
    src/engine/core/frame_clock.cpp
    src/engine/core/frame_profiler.cpp
    src/engine/core/logger.cpp
    src/engine/core/memory_resource.cpp
    src/engine/core/performance_profile.cpp
    src/engine/core/resource_budget.cpp
)
target_include_directories(voxelize_core PUBLIC src/engine)
target_compile_definitions(voxelize_core PUBLIC VOXELIZE_VERSION="${PROJECT_VERSION}")

add_library(voxelize_jobs src/engine/jobs/job_system.cpp)
target_include_directories(voxelize_jobs PUBLIC src/engine)
target_include_directories(voxelize_jobs SYSTEM PUBLIC "${TASKFLOW_INCLUDE_DIR}")
target_link_libraries(voxelize_jobs PUBLIC voxelize_core)

add_library(voxelize_gameplay
    src/engine/gameplay/entity_world.cpp
)
target_include_directories(voxelize_gameplay PUBLIC src/engine)
target_link_libraries(voxelize_gameplay PUBLIC
    voxelize_core
    $<IF:$<TARGET_EXISTS:flecs::flecs>,flecs::flecs,flecs::flecs_static>
)

add_library(voxelize_world
    src/engine/world/voxel_chunk.cpp
)
target_include_directories(voxelize_world PUBLIC src/engine)
target_link_libraries(voxelize_world PUBLIC voxelize_core)

if(VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
    add_library(voxelize_renderer src/engine/renderer/diligent_renderer.cpp)
else()
    add_library(voxelize_renderer src/engine/renderer/vulkan_renderer.cpp)
endif()
target_include_directories(voxelize_renderer PUBLIC src/engine)
target_link_libraries(voxelize_renderer PRIVATE voxelize_core SDL3::SDL3)
if(VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
    target_include_directories(voxelize_renderer SYSTEM PRIVATE
        "${diligent_engine_SOURCE_DIR}/DiligentCore"
        "${diligent_engine_SOURCE_DIR}/DiligentFX"
    )
    if(WIN32)
        target_link_libraries(voxelize_renderer PRIVATE
            Diligent-GraphicsEngineD3D12-static
            DiligentFX
        )
    else()
        target_link_libraries(voxelize_renderer PRIVATE
            Diligent-GraphicsEngineVk-static
            DiligentFX
        )
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
        pkg_check_modules(X11_XCB REQUIRED IMPORTED_TARGET x11-xcb)
        target_link_libraries(voxelize_renderer PRIVATE PkgConfig::XCB PkgConfig::X11_XCB)
    endif()
else()
    target_link_libraries(voxelize_renderer PRIVATE
        Vulkan::Vulkan
        vk-bootstrap::vk-bootstrap
        GPUOpen::VulkanMemoryAllocator
    )
endif()

add_library(voxelize_platform_sdl
    src/engine/platform/hardware_detection.cpp
    src/engine/platform/sdl_application.cpp
)
target_include_directories(voxelize_platform_sdl PUBLIC src/engine)
target_link_libraries(voxelize_platform_sdl PUBLIC voxelize_core SDL3::SDL3)

add_executable(voxelize_app src/app/main.cpp)
target_link_libraries(voxelize_app PRIVATE
    voxelize_core
    voxelize_jobs
    voxelize_gameplay
    voxelize_world
    voxelize_renderer
    voxelize_platform_sdl
)
if(VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
    target_compile_definitions(voxelize_app PRIVATE VOXELIZE_USE_DILIGENT_RENDERER=1)
    if(WIN32)
        target_compile_definitions(voxelize_app PRIVATE VOXELIZE_USE_DILIGENT_D3D12=1)
    endif()
endif()
if(MSVC)
    target_link_libraries(voxelize_app PRIVATE Dbghelp)
endif()
set_target_properties(voxelize_app PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
if(MSVC)
    target_link_options(voxelize_app PRIVATE
        "/DEBUG"
        "/MAP:$<TARGET_FILE_DIR:voxelize_app>/$<TARGET_FILE_BASE_NAME:voxelize_app>.map"
    )
endif()
add_dependencies(voxelize_app voxelize_shaders)
add_custom_command(TARGET voxelize_app POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:voxelize_app>/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${VOXELIZE_VERTEX_SHADER}" "$<TARGET_FILE_DIR:voxelize_app>/shaders/voxel_scene.vert.spv"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${VOXELIZE_FRAGMENT_SHADER}" "$<TARGET_FILE_DIR:voxelize_app>/shaders/voxel_scene.frag.spv"
    VERBATIM
)

function(voxelize_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

voxelize_enable_warnings(voxelize_core)
voxelize_enable_warnings(voxelize_jobs)
voxelize_enable_warnings(voxelize_gameplay)
voxelize_enable_warnings(voxelize_world)
voxelize_enable_warnings(voxelize_renderer)
voxelize_enable_warnings(voxelize_platform_sdl)
voxelize_enable_warnings(voxelize_app)

if(VOXELIZE_BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)
    find_package(EnTT CONFIG REQUIRED)

    add_executable(voxelize_tests tests/core_tests.cpp)
    if(VOXELIZE_RENDERER_BACKEND STREQUAL "diligent")
        target_compile_definitions(voxelize_tests PRIVATE VOXELIZE_USE_DILIGENT_RENDERER=1)
    endif()
    target_link_libraries(voxelize_tests PRIVATE
        voxelize_core
        voxelize_jobs
        voxelize_gameplay
        voxelize_world
        voxelize_renderer
        EnTT::EnTT
        GTest::gtest_main
    )
    set_target_properties(voxelize_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    voxelize_enable_warnings(voxelize_tests)

    add_test(NAME voxelize_native_tests COMMAND voxelize_tests)

    add_executable(voxelize_ecs_comparison tests/ecs_comparison.cpp)
    target_link_libraries(voxelize_ecs_comparison PRIVATE
        voxelize_gameplay
        EnTT::EnTT
    )
    set_target_properties(voxelize_ecs_comparison PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    voxelize_enable_warnings(voxelize_ecs_comparison)
endif()

install(TARGETS voxelize_app RUNTIME DESTINATION .)
install(FILES
    "${VOXELIZE_VERTEX_SHADER}"
    "${VOXELIZE_FRAGMENT_SHADER}"
    DESTINATION shaders
)
install(FILES
    README.md
    ARCHITECTURE.md
    THIRD_PARTY.md
    NOTICE.md
    RELEASING.md
    DESTINATION .
)
