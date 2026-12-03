cmake_minimum_required(VERSION 3.20)
project(we-scene-engine VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(WE_BUILD_QML_PLUGIN "Build native Qt6 QML SHM wallpaper plugin" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Qml)
if(WE_BUILD_QML_PLUGIN)
    find_package(Qt6 REQUIRED COMPONENTS Quick)
endif()
find_package(LayerShellQt QUIET)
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
    nlohmann_json::nlohmann_json
    PkgConfig::FFMPEG
    PkgConfig::PULSE
    PkgConfig::LZ4
)

if(LayerShellQt_FOUND)
    target_link_libraries(we-scene-engine PRIVATE LayerShellQt::Interface)
    target_compile_definitions(we-scene-engine PRIVATE WE_HAVE_LAYERSHELLQT=1)
endif()

include(GNUInstallDirs)
install(TARGETS we-scene-engine RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WE_BUILD_QML_PLUGIN)
    add_library(we_scene_qml MODULE
        src/qml_plugin.cpp
        src/shm_frame.hpp
    )
    target_link_libraries(we_scene_qml PRIVATE
        Qt6::Quick
        Qt6::Qml
        Qt6::Gui
        Qt6::Core
    )
    install(TARGETS we_scene_qml
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/qt6/qml/com/we/sceneengine)
    install(FILES src/qmldir
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/qt6/qml/com/we/sceneengine)
endif()
install(DIRECTORY kde-plugin/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/plasma/wallpapers/com.we.sceneengine
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE)

set(CPACK_PACKAGE_NAME "we-scene-engine")
set(CPACK_PACKAGE_VENDOR "340772943a-sketch")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Wallpaper Engine Scene OpenGL 3.3 renderer & KDE Plasma 6 wallpaper plugin")
set(CPACK_PACKAGE_CONTACT "340772943a-sketch@users.noreply.github.com")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "kde")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "python3")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
include(CPack)
