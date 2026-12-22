cmake_minimum_required(VERSION 3.20)
project(ISODatamosh VERSION 1.54.61 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(ISO_BUILD_PLUGIN "Build the FFGL plugin (Linux module is for verification only)" ON)
set(FFGLITCH_BUILD_DIR "" CACHE PATH "Configured FFglitch build directory containing the codec and utility static archives")
set(ISO_EXTRA_NATIVE_INCLUDE_DIR "" CACHE PATH "Optional native EGL/OpenGL header prefix (normally unnecessary)")
if(WIN32)
    set(_iso_zlib_platform windows)
else()
    set(_iso_zlib_platform native)
endif()
set(ISO_ZLIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/build/zlib-${_iso_zlib_platform}/install" CACHE PATH "Matching pinned static zlib installation from scripts/build_zlib.sh")
if(NOT EXISTS "${ISO_ZLIB_ROOT}/lib/libz.a")
    message(FATAL_ERROR "Missing ${ISO_ZLIB_ROOT}/lib/libz.a. Build matching zlib with scripts/build_zlib.sh or scripts/build_ffglitch.sh first.")
endif()
add_library(iso_zlib STATIC IMPORTED)
set_target_properties(iso_zlib PROPERTIES IMPORTED_LOCATION "${ISO_ZLIB_ROOT}/lib/libz.a"
    INTERFACE_INCLUDE_DIRECTORIES "${ISO_ZLIB_ROOT}/include")

if(NOT FFGLITCH_BUILD_DIR)
    message(FATAL_ERROR "Set FFGLITCH_BUILD_DIR to a matching build made by scripts/build_ffglitch.sh.")
endif()
if(WIN32 AND NOT MINGW)
    message(FATAL_ERROR "This release uses the MinGW-w64 POSIX toolchain and matching FFglitch archives. Use the documented MinGW-w64 build.")
endif()

find_package(Threads REQUIRED)
set(_ffglitch_source "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffglitch")
foreach(_component avcodec avutil)
    set(_archive "${FFGLITCH_BUILD_DIR}/lib${_component}/lib${_component}.a")
    if(NOT EXISTS "${_archive}")
        message(FATAL_ERROR "Missing ${_archive}. Build the matching FFglitch static libraries first.")
    endif()
    add_library(ffglitch_${_component} STATIC IMPORTED)
    set_target_properties(ffglitch_${_component} PROPERTIES IMPORTED_LOCATION "${_archive}")
endforeach()

add_library(iso_codec STATIC src/codec/MoshCodec.cpp src/codec/ColorConversion.cpp
    src/codec/FFEditBridge.c src/codec/MoshMotion.c src/codec/MoshDecoder.cpp
    src/scripts/ScriptRuntime.c src/scripts/NativeScripts.cpp src/scripts/NativeScriptFrame.c
    src/scripts/NativeScriptsA.cpp src/scripts/NativeScriptsB.cpp src/scripts/SharedScriptControls.cpp)
target_include_directories(iso_codec PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(iso_codec PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/scripts")
target_include_directories(iso_codec SYSTEM PRIVATE "${FFGLITCH_BUILD_DIR}" "${_ffglitch_source}")
target_link_libraries(iso_codec PUBLIC ffglitch_avcodec ffglitch_avutil iso_zlib Threads::Threads)
if(WIN32)
    target_link_libraries(iso_codec PUBLIC ole32 user32 iphlpapi winmm bcrypt atomic m)
elseif(APPLE)
    # Darwin provides the used atomics, math and dynamic-loader functions in
    # the system runtime. Linux's separate libatomic is not a Mac dependency.
    target_link_libraries(iso_codec PUBLIC m ${CMAKE_DL_LIBS})
else()
    target_link_libraries(iso_codec PUBLIC m atomic ${CMAKE_DL_LIBS})
endif()

add_library(iso_worker STATIC src/MoshWorker.cpp)
target_include_directories(iso_worker PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(iso_worker PUBLIC iso_codec Threads::Threads)

if(ISO_BUILD_PLUGIN)
    add_library(iso_gl_environment INTERFACE)
    target_include_directories(iso_gl_environment INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffgl/source/lib")
    if(NOT APPLE)
        target_include_directories(iso_gl_environment INTERFACE
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glew/include")
        target_compile_definitions(iso_gl_environment INTERFACE GLEW_STATIC GLEW_NO_GLU)
    endif()
    if(WIN32)
        target_compile_definitions(iso_gl_environment INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
        target_link_libraries(iso_gl_environment INTERFACE opengl32 gdi32 user32)
    elseif(APPLE)
        # FFGL still exchanges OpenGL textures with the host. Codec compute
        # uses Metal through the private IOSurface interoperability bridge.
        find_library(ISO_OPENGL_FRAMEWORK OpenGL REQUIRED)
        target_link_libraries(iso_gl_environment INTERFACE "${ISO_OPENGL_FRAMEWORK}")
    else()
        find_path(ISO_EGL_INCLUDE_DIR EGL/egl.h HINTS "${ISO_EXTRA_NATIVE_INCLUDE_DIR}" REQUIRED)
        find_path(ISO_GL_INCLUDE_DIR GL/gl.h HINTS "${ISO_EXTRA_NATIVE_INCLUDE_DIR}" REQUIRED)
        find_library(ISO_EGL_LIBRARY NAMES EGL libEGL.so.1 REQUIRED)
        find_library(ISO_GL_LIBRARY NAMES GL OpenGL libGL.so.1 REQUIRED)
        target_include_directories(iso_gl_environment INTERFACE "${ISO_EGL_INCLUDE_DIR}" "${ISO_GL_INCLUDE_DIR}")
        target_compile_definitions(iso_gl_environment INTERFACE GLEW_EGL)
        target_link_libraries(iso_gl_environment INTERFACE "${ISO_EGL_LIBRARY}" "${ISO_GL_LIBRARY}" ${CMAKE_DL_LIBS})
    endif()
    add_library(iso_gpu STATIC src/gpu/GpuCodecEngine.cpp)
    target_link_libraries(iso_gpu PUBLIC iso_gl_environment)
    add_subdirectory(src/gpu/mpeg4)
    target_sources(iso_gpu PRIVATE src/gpu/GpuMotionController.cpp
        src/gpu/GpuRefreshAnalysis.cpp
        src/gpu/GpuMotionLooper.cpp
        src/gpu/mods/GpuModRuntime.cpp
        src/gpu/mods/GpuModCompiler.cpp
        src/gpu/mods/GpuModCoordinator.cpp
        src/gpu/mods/GpuNativeMods.cpp
        src/gpu/mods/legacy/GpuLegacyMods.cpp
        src/gpu/mpeg2/LiveMpeg2Pipeline.cpp)
    target_compile_definitions(iso_gpu PRIVATE ISO_GPU_CODECS)
    if(WIN32)
        target_sources(iso_gpu PRIVATE
            src/gpu/windows/WindowsGLDispatch.cpp
            src/gpu/windows/SharedComputeContext.cpp
            src/gpu/windows/WindowsGpuWorker.cpp
            src/gpu/windows/WindowsModCompiler.cpp)
        target_link_libraries(iso_gpu PUBLIC Threads::Threads)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_custom_target(iso_windows_source_check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/windows_candidates.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/mods/embed_native_shader.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/mpeg2/embed_shaders.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/windows/check_dispatch.py"
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
            add_dependencies(iso_gpu iso_windows_source_check)
        endif()
    endif()
    # The GPU Mod adapters share catalog/control metadata with iso_codec;
    # no codec image/motion processing is invoked through this dependency.
    target_link_libraries(iso_gpu PRIVATE iso_mpeg4_gpu iso_codec)
    # Matching the reference float arithmetic requires separate operations.
    target_compile_options(iso_gpu PRIVATE -fno-fast-math -ffp-contract=off)
    if(APPLE)
        find_library(ISO_METAL_FRAMEWORK Metal REQUIRED)
        find_library(ISO_FOUNDATION_FRAMEWORK Foundation REQUIRED)
        find_library(ISO_IOSURFACE_FRAMEWORK IOSurface REQUIRED)
        # A separate bridge archive avoids a static-library dependency cycle:
        # both codec schedulers and the MPEG-4 host call this private API.
        option(ISO_SPLIT_METAL_REGISTRY "Compile the embedded shader strings in smaller units" OFF)
        set(_registry src/gpu/metal/EmbeddedMetalShaders.cpp)
        if(ISO_SPLIT_METAL_REGISTRY)
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            set(_parts "${CMAKE_CURRENT_BINARY_DIR}/metal-registry")
            set(_registry "${_parts}/registry.cpp")
            foreach(_i RANGE 0 15)
                list(APPEND _registry "${_parts}/strings-${_i}.cpp")
            endforeach()
            add_custom_command(OUTPUT ${_registry}
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/split_metal_registry.py"
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal/EmbeddedMetalShaders.cpp" "${_parts}" 16
                DEPENDS scripts/split_metal_registry.py src/gpu/metal/EmbeddedMetalShaders.cpp
                VERBATIM)
        endif()
        add_library(iso_metal STATIC src/gpu/metal/MetalDevice.mm ${_registry})
        target_include_directories(iso_metal PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal")
        set_source_files_properties(src/gpu/metal/MetalDevice.mm PROPERTIES
            COMPILE_OPTIONS "-fobjc-arc;-fblocks")
        target_compile_definitions(iso_metal PRIVATE ISO_METAL_CODECS)
        target_include_directories(iso_metal PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/mpeg4/include")
        target_compile_options(iso_metal PRIVATE -fno-fast-math -ffp-contract=off)
        target_link_libraries(iso_metal PUBLIC iso_gl_environment
            "${ISO_METAL_FRAMEWORK}" "${ISO_FOUNDATION_FRAMEWORK}" "${ISO_IOSURFACE_FRAMEWORK}")
        target_compile_definitions(iso_gpu PUBLIC ISO_METAL_CODECS)
        target_compile_definitions(iso_mpeg4_gpu PRIVATE ISO_METAL_CODECS)
        target_include_directories(iso_mpeg4_gpu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_link_libraries(iso_mpeg4_gpu PRIVATE iso_metal)
        target_link_libraries(iso_gpu PRIVATE iso_metal)
        # Runtime needs no third-party shader compiler. The checked-in MSL
        # registry is generated offline; verify its source hashes when Python
        # is available, without requiring glslang or SPIRV-Cross on the Mac.
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_custom_target(iso_metal_shader_source_check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal/generate_shaders.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal/generate_epzs.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal/generate_epzs4.py" --check
                COMMAND "${Python3_EXECUTABLE}" -B -X utf8
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/metal/generate_variants.py" --check
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                VERBATIM)
            add_dependencies(iso_metal iso_metal_shader_source_check)
        else()
            message(WARNING "Python3 is unavailable: generated Metal shader source-hash validation was not run")
        endif()
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        # The effect includes static text. Check the committed catalog only
        # when a generator, authoritative input or generated file changes.
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/help-catalog.checked"
            COMMAND "${Python3_EXECUTABLE}" -B -X utf8 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.py" --check
            COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/help-catalog.checked"
            DEPENDS scripts/generate_help.py scripts/generate_shared_controls.py scripts/generate_native_scripts.py
                docs/help/en.json docs/help/ExpectedHelp.inc src/help/HelpCatalog.inc src/ISODatamosh.hpp
                include/DatamoshTypes.hpp src/ScriptOptions.inc src/scripts/SharedScriptCatalog.inc
                src/scripts/SharedScriptCounts.h docs/help/attribute_contract.txt
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
        add_custom_target(iso_help_catalog_check DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/help-catalog.checked")
    endif()
    add_library(iso_plugin_objects OBJECT
        src/ISODatamosh.cpp
        src/GpuColorPipeline.cpp
        third_party/ffgl/source/lib/FFGLSDK.cpp)
    if(NOT APPLE)
        target_sources(iso_plugin_objects PRIVATE third_party/glew/src/glew.c)
    endif()
    if(TARGET iso_help_catalog_check)
        add_dependencies(iso_plugin_objects iso_help_catalog_check)
    endif()
    target_link_libraries(iso_plugin_objects PUBLIC iso_gl_environment iso_worker iso_gpu)

    add_library(ISODatamosh MODULE $<TARGET_OBJECTS:iso_plugin_objects>)
    target_link_libraries(ISODatamosh PRIVATE iso_gl_environment iso_worker iso_gpu)
    set_target_properties(ISODatamosh PROPERTIES PREFIX "" OUTPUT_NAME "ISODataMosh")
    if(WIN32)
        enable_language(RC)
        target_sources(ISODatamosh PRIVATE src/version.rc cmake/ISODatamosh.def)
        target_link_options(ISODatamosh PRIVATE -static -static-libgcc -static-libstdc++ "-Wl,--exclude-all-symbols")
    elseif(APPLE)
        if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
            message(FATAL_ERROR "Set CMAKE_OSX_DEPLOYMENT_TARGET before configuring the Mac build (release: 11.0).")
        endif()
        set_target_properties(ISODatamosh PROPERTIES
            BUNDLE TRUE BUNDLE_EXTENSION "bundle" SUFFIX ""
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/Info.plist.in")
        # Install the bundle metadata after linking both native and cross builds.
        configure_file(cmake/macos/Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/ISODataMosh-Info.plist" @ONLY)
        add_custom_command(TARGET ISODatamosh POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_BINARY_DIR}/ISODataMosh-Info.plist"
                "$<TARGET_BUNDLE_DIR:ISODatamosh>/Contents/Info.plist"
            VERBATIM)
        target_link_options(ISODatamosh PRIVATE
            "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/exports.txt")
        set_property(TARGET ISODatamosh APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/exports.txt")
    elseif(UNIX AND NOT APPLE)
        target_link_options(ISODatamosh PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports.map")
        set_property(TARGET ISODatamosh APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/exports.map")
    endif()
endif()
