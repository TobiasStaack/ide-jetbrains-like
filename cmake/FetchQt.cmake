# Automatically downloads a prebuilt Qt into the build tree when it is not
# already discoverable (Qt6_DIR / CMAKE_PREFIX_PATH). Uses aqtinstall (Python).
set(TS_QT_VERSION "6.8.3" CACHE STRING "Qt version to auto-download")
set(TS_QT_ARCH "win64_msvc2022_64" CACHE STRING "aqtinstall arch")
set(TS_QT_ROOT "${CMAKE_BINARY_DIR}/_deps/qt" CACHE PATH "Where auto-downloaded Qt goes")

find_package(Qt6 QUIET COMPONENTS Widgets Svg)
if(NOT Qt6_FOUND)
    if(NOT WIN32)
        message(FATAL_ERROR "Qt6 not found; auto-download is only set up for Windows. Set CMAKE_PREFIX_PATH.")
    endif()
    set(_qt_prefix "${TS_QT_ROOT}/${TS_QT_VERSION}/msvc2022_64")
    if(NOT EXISTS "${_qt_prefix}/lib/cmake/Qt6/Qt6Config.cmake")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        message(STATUS "Qt6 not found - downloading Qt ${TS_QT_VERSION} (${TS_QT_ARCH}) via aqtinstall...")
        execute_process(COMMAND ${Python3_EXECUTABLE} -m pip install --quiet --upgrade aqtinstall
                        RESULT_VARIABLE _r)
        if(_r)
            message(FATAL_ERROR "pip install aqtinstall failed")
        endif()
        execute_process(COMMAND ${Python3_EXECUTABLE} -m aqt install-qt windows desktop
                                ${TS_QT_VERSION} ${TS_QT_ARCH} --outputdir "${TS_QT_ROOT}"
                        RESULT_VARIABLE _r)
        if(_r)
            message(FATAL_ERROR "aqt install-qt failed")
        endif()
    endif()
    list(PREPEND CMAKE_PREFIX_PATH "${_qt_prefix}")
    set(Qt6_DIR "${_qt_prefix}/lib/cmake/Qt6" CACHE PATH "" FORCE)
endif()
