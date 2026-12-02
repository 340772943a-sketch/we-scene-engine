cmake_minimum_required(VERSION 3.20)
project(we-scene-engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Qml)
find_package(LayerShellQt REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(PkgConfig REQUIRED)

pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswscale)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse-simple libpulse)
pkg_check_modules(LZ4 REQUIRED IMPORTED_TARGET liblz4)

add_executable(we-scene-engine
    src/main.cpp
    src/shader_headers.hpp
    src/shader_compiler.hpp
    src/shader_compiler.cpp
    src/media.hpp
    src/media.cpp
    src/audio_fft.hpp
    src/audio_fft.cpp
    src/scene.hpp
    src/scene.cpp
    src/script_engine.hpp
    src/script_engine.cpp
    src/mdl.hpp
    src/mdl.cpp
    src/particles.hpp
    src/particles.cpp
    src/renderer.hpp
    src/renderer.cpp
)

target_link_libraries(we-scene-engine PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Qml
    LayerShellQt::Interface
    nlohmann_json::nlohmann_json
    PkgConfig::FFMPEG
    PkgConfig::PULSE
    PkgConfig::LZ4
)

install(TARGETS we-scene-engine RUNTIME DESTINATION bin)
