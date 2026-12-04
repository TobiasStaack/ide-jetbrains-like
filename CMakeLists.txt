cmake_minimum_required(VERSION 3.20)
project(ts_ide LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(FetchQt)
find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Sql Network)

# Headers live in include/<category>/, implementations in source/<category>/.
# Headers are listed as sources so AUTOMOC finds the Q_OBJECT classes.
file(GLOB_RECURSE TS_IDE_HEADERS CONFIGURE_DEPENDS include/*.h)
file(GLOB_RECURSE TS_IDE_SOURCES CONFIGURE_DEPENDS source/*.cpp)

add_executable(ts_ide ${TS_IDE_SOURCES} ${TS_IDE_HEADERS} fonts.qrc icons.qrc)
target_include_directories(ts_ide PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(MSVC)
    target_compile_options(ts_ide PRIVATE /W4 /utf-8 /permissive-)
    set_target_properties(ts_ide PROPERTIES WIN32_EXECUTABLE ON)
else()
    target_compile_options(ts_ide PRIVATE -Wall -Wextra)
endif()
target_link_libraries(ts_ide PRIVATE Qt6::Widgets Qt6::Svg Qt6::Sql Qt6::Network)

# Copy Qt runtime DLLs/plugins next to the exe so it runs straight from the build dir.
if(WIN32)
    get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin "${_qmake}" DIRECTORY)
    add_custom_command(TARGET ts_ide POST_BUILD
        COMMAND "${_qt_bin}/windeployqt.exe" --no-translations --no-compiler-runtime
                "$<IF:$<CONFIG:Debug>,--debug,--release>" "$<TARGET_FILE:ts_ide>"
        VERBATIM)
endif()

# Desktop integration on Linux: the Wayland compositor matches the window's app id ("ts-ide", set through
# QGuiApplication::setDesktopFileName) with ts-ide.desktop and takes the taskbar icon from the icon theme.
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS ts_ide RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES resources/ts-ide.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES icons/ts-ide.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
