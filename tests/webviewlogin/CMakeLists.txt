cmake_minimum_required(VERSION 3.18)
project(WebViewLoginTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_AUTOMOC ON)
find_package(Qt5 REQUIRED COMPONENTS Quick Network DBus Test)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WEBVIEW REQUIRED IMPORTED_TARGET aurorawebview)
pkg_check_modules(QCA REQUIRED IMPORTED_TARGET qca2-qt5)
get_filename_component(ABEDUL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(webviewlogin_tests main.cpp
    "${ABEDUL_SOURCE_DIR}/src/overleafclient.cpp" "${ABEDUL_SOURCE_DIR}/src/overleafclient.h"
    "${ABEDUL_SOURCE_DIR}/src/projectcollaboration.cpp" "${ABEDUL_SOURCE_DIR}/src/projectcollaboration.h"
    "${ABEDUL_SOURCE_DIR}/src/compileoutput.cpp" "${ABEDUL_SOURCE_DIR}/src/compileoutput.h"
    "${ABEDUL_SOURCE_DIR}/src/synctex.cpp" "${ABEDUL_SOURCE_DIR}/src/synctex.h"
    "${ABEDUL_SOURCE_DIR}/src/socketprotocol.cpp" "${ABEDUL_SOURCE_DIR}/src/socketprotocol.h"
    "${ABEDUL_SOURCE_DIR}/src/realtimesocket.cpp" "${ABEDUL_SOURCE_DIR}/src/realtimesocket.h"
    "${ABEDUL_SOURCE_DIR}/src/overleafhtml.cpp" "${ABEDUL_SOURCE_DIR}/src/overleafhtml.h"
    "${ABEDUL_SOURCE_DIR}/src/projectlist.cpp" "${ABEDUL_SOURCE_DIR}/src/projectlist.h"
    "${ABEDUL_SOURCE_DIR}/src/localprojects.cpp" "${ABEDUL_SOURCE_DIR}/src/localprojects.h"
    "${ABEDUL_SOURCE_DIR}/src/draftstore.cpp" "${ABEDUL_SOURCE_DIR}/src/draftstore.h")
target_include_directories(webviewlogin_tests PRIVATE
    "${ABEDUL_SOURCE_DIR}/src" ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
target_compile_definitions(webviewlogin_tests PRIVATE
    WEBVIEW_LOGIN_QML_PATH="${ABEDUL_SOURCE_DIR}/qml/pages/WebLoginPage.qml")
target_link_libraries(webviewlogin_tests PRIVATE
    Qt5::Quick Qt5::Network Qt5::DBus Qt5::Test PkgConfig::WEBVIEW PkgConfig::QCA ZLIB::ZLIB)
