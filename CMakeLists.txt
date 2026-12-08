cmake_minimum_required(VERSION 3.15)
project(ducker VERSION 0.1.0 LANGUAGES C CXX)

# The finished plugin bundles are copied here after each build. The build
# directory keeps the intermediate files, the tests and the tools.
set(DUCKER_OUTPUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/output" CACHE PATH
    "Directory that receives the finished VST3, CLAP, LV2 and Audio Unit bundles")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DUCKER_BUILD_PLUGIN "Build the DPF plugin bundles" ON)
# The standalone programs are development tools: the plugin as a program, the
# preview for `just ui`, and the capture build for `just screenshots`. They
# need an audio backend on the build machine. A release build turns them off.
option(DUCKER_BUILD_STANDALONE "Build the standalone, preview and capture programs" ON)
set(DUCKER_DPF_DIR "" CACHE PATH "Existing DPF source tree; empty fetches the pinned revision")

if(DUCKER_BUILD_PLUGIN)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    if(DUCKER_DPF_DIR)
        if(NOT EXISTS "${DUCKER_DPF_DIR}/CMakeLists.txt")
            message(FATAL_ERROR "DUCKER_DPF_DIR does not contain a DPF source tree")
        endif()
        add_subdirectory("${DUCKER_DPF_DIR}" "${CMAKE_BINARY_DIR}/_deps/dpf-build")
    else()
        include(FetchContent)
        FetchContent_Declare(
            dpf
            GIT_REPOSITORY https://github.com/DISTRHO/DPF.git
            GIT_TAG 4238e1c7f0351bbe488d79f0899c540543ac7583
            GIT_PROGRESS TRUE
        )
        set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
        FetchContent_MakeAvailable(dpf)
        # The patches are text replacements. The macOS ones change files
        # that other platforms do not compile.
        execute_process(
            COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_dpf.py"
                    "${DPF_ROOT_DIR}"
            RESULT_VARIABLE _patch_dpf_result
        )
        if(NOT _patch_dpf_result EQUAL 0)
            message(FATAL_ERROR "Failed to patch the DPF sources")
        endif()
    endif()

    # The pinned DPF CMake helper passes false options as generator-expression
    # strings, which makes CMake treat them as true during configuration. Create
    # the native UI target first so unused WebView code is not compiled into
    # the plugin. The file browser is on: the editor opens and saves preset
    # files with the file window of the system.
    dpf__add_dgl_opengl(TRUE TRUE FALSE)

    # On macOS, DGL's pugl.mm defines Objective-C classes whose names include
    # DISTRHO_MACOS_NAMESPACE_TIME (defaulting to __apple_build_version__).
    # Another DPF plugin in the same host, built with the same compiler, would
    # define the same class names. Compile pugl.mm with a prefix of this
    # plugin.
    if(APPLE)
        get_target_property(_dgl_sources dgl-opengl SOURCES)
        list(REMOVE_ITEM _dgl_sources "${DPF_ROOT_DIR}/dgl/src/pugl.mm")
        set_target_properties(dgl-opengl PROPERTIES SOURCES "${_dgl_sources}")

        dpf__add_static_library(dgl-pugl-ducker STATIC
            "${DPF_ROOT_DIR}/dgl/src/pugl.mm")
        target_include_directories(dgl-pugl-ducker PRIVATE
            "${DPF_ROOT_DIR}/dgl"
            "${DPF_ROOT_DIR}/dgl/src/pugl-upstream/include"
            "${OPENGL_INCLUDE_DIR}")
        target_compile_definitions(dgl-pugl-ducker PRIVATE
            "GL_SILENCE_DEPRECATION"
            "DGL_USE_FILE_BROWSER"
            "DISTRHO_MACOS_NAMESPACE_TIME=Ducker")
        target_link_libraries(dgl-pugl-ducker PRIVATE
            dgl-opengl-definitions
            dgl-system-libs
            "${OPENGL_gl_LIBRARY}")
    endif()

    set(DUCKER_UI_RESOURCE_DIR "${CMAKE_BINARY_DIR}/generated/ducker-ui")
    set(DUCKER_UI_RESOURCE_CPP
        "${DUCKER_UI_RESOURCE_DIR}/DuckerUIResources.cpp")
    set(DUCKER_UI_RESOURCE_HPP
        "${DUCKER_UI_RESOURCE_DIR}/DuckerUIResources.hpp")
    add_custom_command(
        OUTPUT "${DUCKER_UI_RESOURCE_CPP}" "${DUCKER_UI_RESOURCE_HPP}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DUCKER_UI_RESOURCE_DIR}"
        COMMAND "${Python3_EXECUTABLE}"
                "${DPF_ROOT_DIR}/utils/res2c.py"
                DuckerUIResources
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/runtime"
                "${DUCKER_UI_RESOURCE_DIR}"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/runtime/ui-regular.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/runtime/ui-bold.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/runtime/ui-mono.ttf"
            "${DPF_ROOT_DIR}/utils/res2c.py"
        VERBATIM
    )

    # One DPF plugin target with the sources and settings of Ducker.
    function(ducker_add_plugin name)
        dpf_add_plugin("${name}"
            TARGETS ${ARGN}
            FORCE_NATIVE_AUDIO_FALLBACK
            USE_FILE_BROWSER
            UI_TYPE opengl
            FILES_DSP
                plugin/DuckerPlugin.cpp
            FILES_UI
                plugin/DuckerUI.cpp
                "${DUCKER_UI_RESOURCE_CPP}"
        )
        # DPF requires PUBLIC usage requirements so they reach every format target.
        target_include_directories("${name}" PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/plugin"
            "${CMAKE_CURRENT_SOURCE_DIR}/dsp"
            "${DUCKER_UI_RESOURCE_DIR}"
        )
        if(APPLE)
            target_link_libraries("${name}-ui" PUBLIC dgl-pugl-ducker)
        endif()
    endfunction()

    # VST3, CLAP and LV2 have the stereo input and a stereo sidechain input
    # for the Audio trigger.
    ducker_add_plugin(Ducker vst3 clap lv2)

    # The Audio Unit has no sidechain input: the Audio Unit wrapper of DPF
    # gives a host one input bus. It is a second plugin target with
    # DUCKER_NO_SIDECHAIN, and it is copied to the output directory as
    # Ducker.component. The preview programs have no sidechain input either.
    if(APPLE)
        ducker_add_plugin(DuckerAU au)
        target_compile_definitions(DuckerAU PUBLIC
            DUCKER_NO_SIDECHAIN=1)
    endif()

    if(DUCKER_BUILD_STANDALONE)
        # Audible native preview for `just ui`. It plays a built-in test
        # signal. The released formats never compile the signal generator.
        ducker_add_plugin(DuckerPreview jack)
        target_compile_definitions(DuckerPreview PUBLIC
            DUCKER_NO_SIDECHAIN=1)
        target_compile_definitions(DuckerPreview-dsp PRIVATE DUCKER_PREVIEW=1)

        # Screenshot build for `just screenshots`. The UI writes each of its
        # states to an image file and quits. The target is silent.
        ducker_add_plugin(DuckerCapture jack)
        target_compile_definitions(DuckerCapture PUBLIC
            DUCKER_NO_SIDECHAIN=1)
        target_compile_definitions(DuckerCapture-dsp PRIVATE
            DUCKER_PREVIEW=1 DUCKER_PREVIEW_SILENT=1)
        target_compile_definitions(DuckerCapture-ui PRIVATE
            DUCKER_UI_CAPTURE=1)
    endif()

    if(APPLE)
        find_program(DUCKER_PLUTIL_EXECUTABLE plutil)
        find_program(DUCKER_CODESIGN_EXECUTABLE codesign)
        if(NOT DUCKER_PLUTIL_EXECUTABLE OR NOT DUCKER_CODESIGN_EXECUTABLE)
            message(FATAL_ERROR "The macOS plugin build requires plutil and codesign")
        endif()
    endif()

    # Finish one plugin format after its link step and copy the result to
    # DUCKER_OUTPUT_DIR. `format` is vst3, clap or au.
    #
    # On macOS every format is a bundle directory, and the bundle gets an
    # ad-hoc signature before the copy. DPF adds broad network and file access
    # to every generated Audio Unit plist. This plugin uses neither, so the
    # declaration is removed before signing. On other systems a VST3 is a
    # directory and a CLAP is one file.
    function(ducker_finish_format name format)
        set(target "${name}-${format}")
        if(NOT TARGET "${target}")
            return()
        endif()
        if(format STREQUAL "au")
            set(extension "component")
        else()
            set(extension "${format}")
        endif()
        set(built "${CMAKE_BINARY_DIR}/bin/${name}.${extension}")
        set(finished "${DUCKER_OUTPUT_DIR}/Ducker.${extension}")

        if(APPLE)
            if(format STREQUAL "au")
                add_custom_command(TARGET "${target}" POST_BUILD
                    COMMAND "${DUCKER_PLUTIL_EXECUTABLE}" -remove
                            AudioComponents.0.resourceUsage
                            "${built}/Contents/Info.plist"
                    VERBATIM
                )
            endif()
            add_custom_command(TARGET "${target}" POST_BUILD
                COMMAND "${DUCKER_CODESIGN_EXECUTABLE}" --force --deep
                        --sign - --timestamp=none "${built}"
                VERBATIM
            )
        endif()

        if(APPLE OR format STREQUAL "vst3")
            add_custom_command(TARGET "${target}" POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E rm -rf "${finished}"
                COMMAND "${CMAKE_COMMAND}" -E copy_directory
                        "${built}" "${finished}"
                VERBATIM
            )
        else()
            add_custom_command(TARGET "${target}" POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory
                        "${DUCKER_OUTPUT_DIR}"
                COMMAND "${CMAKE_COMMAND}" -E copy
                        "$<TARGET_FILE:${target}>" "${DUCKER_OUTPUT_DIR}"
                VERBATIM
            )
        endif()
    endfunction()

    # An LV2 bundle is a directory with two binaries, the DSP module and the
    # UI module, and the Turtle files that DPF generates after the DSP module
    # links. Copy the directory when both modules are complete. The binaries
    # are plain shared libraries, so the bundle needs no signature of its own.
    function(ducker_finish_lv2 name)
        if(NOT TARGET "${name}-lv2")
            return()
        endif()
        set(modules "${name}-lv2")
        if(TARGET "${name}-lv2-ui")
            list(APPEND modules "${name}-lv2-ui")
        endif()
        add_custom_target("${name}-lv2-output" ALL
            COMMAND "${CMAKE_COMMAND}" -E rm -rf
                    "${DUCKER_OUTPUT_DIR}/${name}.lv2"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                    "${CMAKE_BINARY_DIR}/bin/${name}.lv2"
                    "${DUCKER_OUTPUT_DIR}/${name}.lv2"
            DEPENDS ${modules}
            COMMENT "Copy ${name}.lv2 to the output directory"
            VERBATIM
        )
    endfunction()

    foreach(format vst3 clap)
        ducker_finish_format(Ducker "${format}")
    endforeach()
    ducker_finish_format(DuckerAU au)
    ducker_finish_lv2(Ducker)
endif()

include(CTest)
if(BUILD_TESTING)
    # One test program per area. None of them needs DPF.
    foreach(area width_filter linear_phase curve dsp parameter preset ui_model)
        add_executable("ducker-${area}-test" "tests/${area}_test.cpp")
        target_include_directories("ducker-${area}-test" PRIVATE plugin dsp tests)
        # The argument is a folder that the preset test writes a file to.
        add_test(NAME "ducker-${area}"
            COMMAND "ducker-${area}-test" "${CMAKE_CURRENT_BINARY_DIR}")
    endforeach()
endif()
