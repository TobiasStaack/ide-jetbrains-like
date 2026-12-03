cmake_minimum_required(VERSION 3.20)
project(ts_ide LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)

# Headers live in include/ts_ide/<category>/, implementations in source/<category>/.
# Headers are listed as sources so AUTOMOC finds the Q_OBJECT classes.
file(GLOB_RECURSE TS_IDE_HEADERS CONFIGURE_DEPENDS include/ts_ide/*.h)
file(GLOB_RECURSE TS_IDE_SOURCES CONFIGURE_DEPENDS source/*.cpp)

add_executable(ts_ide ${TS_IDE_SOURCES} ${TS_IDE_HEADERS} fonts.qrc icons.qrc)
target_include_directories(ts_ide PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(ts_ide PRIVATE -Wall -Wextra)
target_link_libraries(ts_ide PRIVATE Qt6::Widgets Qt6::Svg)
