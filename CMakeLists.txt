cmake_minimum_required(VERSION 3.20)
project(aj_web_desktop_app LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    # Windows 8.1 API baseline for all AJ hosts. Check prebuilt DLL imports separately.
    add_compile_definitions(WINVER=0x0603 _WIN32_WINNT=0x0603)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
        message(FATAL_ERROR "The Win32 runtime needs an x86 compiler. Select Win32.")
    endif()
    set(runtime "${CMAKE_CURRENT_SOURCE_DIR}/runtime/win32")
    if(NOT EXISTS "${runtime}/xul.dll")
        message(FATAL_ERROR "Prepare runtime/win32 with scripts/prepare-runtime.ps1 first.")
    endif()
    file(SHA256 "${runtime}/xul.dll" xul_hash)
    if(NOT xul_hash STREQUAL "d0f9123747eb2c669cd5906097d451a786b5d3309b405b71bdcea52a0d6ab919")
        message(FATAL_ERROR "Check XPCOM ABI before changing runtimes.")
    endif()
    add_executable(aj src/windows/main.cpp)
    target_link_libraries(aj PRIVATE user32 shlwapi gdi32)
    set_target_properties(aj PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist/win32/$<0:>")
    add_custom_target(aj_assets ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${runtime}" "$<TARGET_FILE_DIR:aj>/runtime"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/web/vendor" "$<TARGET_FILE_DIR:aj>/vendor"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html" "$<TARGET_FILE_DIR:aj>/index.html"
        DEPENDS aj VERBATIM)
    option(AJ_COMPARE_FLTK "Build both Win32 hosts with the same UXP and Vue assets" OFF)
    if(AJ_COMPARE_FLTK)
        find_package(FLTK 1.4.5 EXACT CONFIG REQUIRED)
        foreach(backend IN ITEMS win32 fltk)
            add_executable(aj-${backend} src/windows/main.cpp)
            target_link_libraries(aj-${backend} PRIVATE user32 shlwapi gdi32)
            set_target_properties(aj-${backend} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist/compare/$<0:>")
        endforeach()
        target_compile_definitions(aj-fltk PRIVATE AJ_FLTK)
        target_link_libraries(aj-fltk PRIVATE fltk::fltk comctl32 winspool)
        add_custom_target(aj-compare ALL
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${runtime}" "$<TARGET_FILE_DIR:aj-fltk>/runtime"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/web/vendor" "$<TARGET_FILE_DIR:aj-fltk>/vendor"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html" "$<TARGET_FILE_DIR:aj-fltk>/index.html"
            DEPENDS aj-win32 aj-fltk VERBATIM)
    endif()
elseif(APPLE)
    add_executable(aj-probe src/macos/probe.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(aj-probe src/linux/probe.cpp)
    target_link_libraries(aj-probe PRIVATE ${CMAKE_DL_LIBS})
else()
    message(FATAL_ERROR "Unsupported target platform")
endif()
