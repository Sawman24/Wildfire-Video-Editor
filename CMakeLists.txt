cmake_minimum_required(VERSION 3.22)
project(WildfireVideoEditor VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Enable Qt-specific CMake automatic tool triggers
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# -----------------------------------------------------------------------------
# Platform & Architecture Specific Setup
# -----------------------------------------------------------------------------
if(APPLE)
    # Support both Apple Silicon (/opt/homebrew) and Intel x86_64 (/usr/local)
    list(APPEND CMAKE_PREFIX_PATH
        "/opt/homebrew"
        "/opt/homebrew/opt/qt"
        "/opt/homebrew/opt/qt@6"
        "/opt/homebrew/opt/ffmpeg"
        "/usr/local"
        "/usr/local/opt/qt"
        "/usr/local/opt/qt@6"
        "/usr/local/opt/ffmpeg"
    )
    list(APPEND CMAKE_INCLUDE_PATH
        "/opt/homebrew/include"
        "/usr/local/include"
    )
    list(APPEND CMAKE_LIBRARY_PATH
        "/opt/homebrew/lib"
        "/usr/local/lib"
    )
    # Set PKG_CONFIG_PATH fallback for Homebrew if pkg-config is available
    if(DEFINED ENV{PKG_CONFIG_PATH})
        set(ENV{PKG_CONFIG_PATH} "/opt/homebrew/lib/pkgconfig:/usr/local/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    else()
        set(ENV{PKG_CONFIG_PATH} "/opt/homebrew/lib/pkgconfig:/usr/local/lib/pkgconfig")
    endif()
elseif(WIN32)
    # Support FFMPEG_DIR variable or environment variable
    if(DEFINED FFMPEG_DIR)
        list(APPEND CMAKE_PREFIX_PATH "${FFMPEG_DIR}")
        list(APPEND CMAKE_INCLUDE_PATH "${FFMPEG_DIR}/include" "${FFMPEG_DIR}")
        list(APPEND CMAKE_LIBRARY_PATH "${FFMPEG_DIR}/lib" "${FFMPEG_DIR}/bin" "${FFMPEG_DIR}")
    endif()
    if(DEFINED ENV{FFMPEG_DIR})
        list(APPEND CMAKE_PREFIX_PATH "$ENV{FFMPEG_DIR}")
        list(APPEND CMAKE_INCLUDE_PATH "$ENV{FFMPEG_DIR}/include" "$ENV{FFMPEG_DIR}")
        list(APPEND CMAKE_LIBRARY_PATH "$ENV{FFMPEG_DIR}/lib" "$ENV{FFMPEG_DIR}/bin" "$ENV{FFMPEG_DIR}")
    endif()
endif()

# -----------------------------------------------------------------------------
# Dependency Resolution: Qt 6
# -----------------------------------------------------------------------------
find_package(Qt6 6.2 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    OpenGL
    OpenGLWidgets
    Multimedia
)

# -----------------------------------------------------------------------------
# Dependency Resolution: OpenGL
# -----------------------------------------------------------------------------
find_package(OpenGL REQUIRED)

# -----------------------------------------------------------------------------
# Dependency Resolution: FFmpeg C APIs (libavformat, libavcodec, libswscale, libavutil, libswresample)
# -----------------------------------------------------------------------------
find_package(PkgConfig QUIET)

set(FFMPEG_LIBRARIES "")
set(FFMPEG_INCLUDE_DIRS "")

set(FFMPEG_COMPONENTS avformat avcodec swscale avutil swresample avfilter)

if(PKG_CONFIG_FOUND)
    foreach(COMPONENT ${FFMPEG_COMPONENTS})
        pkg_check_modules(PKG_${COMPONENT} QUIET IMPORTED_TARGET lib${COMPONENT})
    endforeach()
endif()

# Fallback: Manual search using find_path and find_library for systems without pkg-config
foreach(COMPONENT ${FFMPEG_COMPONENTS})
    if(TARGET PkgConfig::PKG_${COMPONENT})
        list(APPEND FFMPEG_LIBRARIES PkgConfig::PKG_${COMPONENT})
    else()
        find_path(FFMPEG_${COMPONENT}_INCLUDE_DIR
            NAMES lib${COMPONENT}/${COMPONENT}.h
            HINTS
                ${CMAKE_INCLUDE_PATH}
                $ENV{FFMPEG_DIR}/include
                $ENV{FFMPEG_DIR}
                /opt/homebrew/include
                /opt/homebrew/opt/ffmpeg/include
                /usr/local/include
                /usr/local/opt/ffmpeg/include
                /usr/include
                ENV FFMPEG_DIR
            PATH_SUFFIXES
                include
        )

        find_library(FFMPEG_${COMPONENT}_LIBRARY
            NAMES ${COMPONENT} lib${COMPONENT} ${COMPONENT}.lib lib${COMPONENT}.lib
            HINTS
                ${CMAKE_LIBRARY_PATH}
                $ENV{FFMPEG_DIR}/lib
                $ENV{FFMPEG_DIR}/bin
                $ENV{FFMPEG_DIR}
                /opt/homebrew/lib
                /opt/homebrew/opt/ffmpeg/lib
                /usr/local/lib
                /usr/local/opt/ffmpeg/lib
                /usr/lib
                /usr/lib/x86_64-linux-gnu
                /usr/lib/aarch64-linux-gnu
                ENV FFMPEG_DIR
            PATH_SUFFIXES
                lib
                bin
        )

        if(FFMPEG_${COMPONENT}_INCLUDE_DIR AND FFMPEG_${COMPONENT}_LIBRARY)
            list(APPEND FFMPEG_INCLUDE_DIRS ${FFMPEG_${COMPONENT}_INCLUDE_DIR})
            list(APPEND FFMPEG_LIBRARIES ${FFMPEG_${COMPONENT}_LIBRARY})
            message(STATUS "Found FFmpeg component: ${COMPONENT} -> ${FFMPEG_${COMPONENT}_LIBRARY}")
        else()
            message(FATAL_ERROR "Could NOT find required FFmpeg component: lib${COMPONENT}. Please install FFmpeg development packages or set FFMPEG_DIR.")
        endif()
    endif()
endforeach()

list(REMOVE_DUPLICATES FFMPEG_INCLUDE_DIRS)

if(MSVC)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
    add_compile_options(/utf-8)
endif()

# -----------------------------------------------------------------------------
# Target Definitions
# -----------------------------------------------------------------------------
set(SOURCES
    main.cpp
    MainWindow.cpp
    TimelineWidget.cpp
    VideoViewport.cpp
    VideoDecoder.cpp
    VideoExporter.cpp
    ExportDialog.cpp
    InspectorWidget.cpp
    AudioMeterWidget.cpp
    ProjectManager.cpp
    AudioEngine.cpp
    UndoCommands.cpp
    MediaPoolWidget.cpp
)

set(HEADERS
    MainWindow.h
    TimelineWidget.h
    VideoViewport.h
    VideoDecoder.h
    VideoExporter.h
    ExportDialog.h
    InspectorWidget.h
    AudioMeterWidget.h
    ProjectManager.h
    AudioEngine.h
    UndoCommands.h
    MediaPoolWidget.h
)

if(APPLE)
    add_executable(WildfireVideoEditor MACOSX_BUNDLE
        ${SOURCES}
        ${HEADERS}
    )
    set_target_properties(WildfireVideoEditor PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "Wildfire Video Editor"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.torsioninteractive.wildfire"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}"
    )
elseif(WIN32)
    # WIN32 flag sets the Windows GUI subsystem — no console window appears at startup.
    # Qt provides the WinMain entry-point shim automatically via Qt6::Widgets.
    add_executable(WildfireVideoEditor WIN32
        ${SOURCES}
        ${HEADERS}
        app_win.rc       # Windows version info + embedded application manifest
    )
    set_target_properties(WildfireVideoEditor PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
else()
    add_executable(WildfireVideoEditor
        ${SOURCES}
        ${HEADERS}
    )
endif()

target_include_directories(WildfireVideoEditor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${FFMPEG_INCLUDE_DIRS}
)

target_link_libraries(WildfireVideoEditor PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Multimedia
    OpenGL::GL
    ${FFMPEG_LIBRARIES}
)

# Platform-specific link requirements
if(APPLE)
    find_library(CORE_FOUNDATION CoreFoundation REQUIRED)
    find_library(CORE_MEDIA CoreMedia REQUIRED)
    find_library(CORE_VIDEO CoreVideo REQUIRED)
    find_library(VIDEO_TOOLBOX VideoToolbox REQUIRED)
    find_library(AUDIO_TOOLBOX AudioToolbox REQUIRED)
    target_link_libraries(WildfireVideoEditor PRIVATE
        ${CORE_FOUNDATION}
        ${CORE_MEDIA}
        ${CORE_VIDEO}
        ${VIDEO_TOOLBOX}
        ${AUDIO_TOOLBOX}
    )
elseif(WIN32)
    target_link_libraries(WildfireVideoEditor PRIVATE
        ws2_32
        secur32
        bcrypt
    )
elseif(UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(WildfireVideoEditor PRIVATE
        Threads::Threads
        ${CMAKE_DL_LIBS}
    )
endif()

# Compiler warnings and optimizations
if(MSVC)
    target_compile_options(WildfireVideoEditor PRIVATE /W3 /O2)
else()
    target_compile_options(WildfireVideoEditor PRIVATE -Wall -Wextra -Wpedantic -O3)
endif()
