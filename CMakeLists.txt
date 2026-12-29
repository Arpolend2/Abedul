cmake_minimum_required(VERSION 3.18)
project(ru.abedul.abedul VERSION 2.1.4 LANGUAGES C CXX)

set(ABEDUL_PACKAGE_RELEASE "" CACHE STRING "RPM release, supplied by the package build")
if(ABEDUL_PACKAGE_RELEASE AND NOT ABEDUL_PACKAGE_RELEASE MATCHES "^[0-9]+$")
    message(FATAL_ERROR "ABEDUL_PACKAGE_RELEASE must be a numeric RPM release")
endif()

find_package(Qt5 REQUIRED COMPONENTS Core DBus Gui Network Qml Quick)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(AURORA REQUIRED IMPORTED_TARGET auroraapp)
pkg_check_modules(WEBVIEW REQUIRED IMPORTED_TARGET aurorawebview)
pkg_check_modules(RUNTIME_MANAGER REQUIRED IMPORTED_TARGET runtime-manager-qt5)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

find_program(LRELEASE_EXECUTABLE NAMES lrelease NO_CMAKE_FIND_ROOT_PATH)
if(NOT LRELEASE_EXECUTABLE)
    message(FATAL_ERROR "Qt lrelease is required to build translations")
endif()
set(ABEDUL_TRANSLATION "${CMAKE_CURRENT_BINARY_DIR}/translations/Abedul_ru.qm")
add_custom_command(
    OUTPUT "${ABEDUL_TRANSLATION}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/translations"
    COMMAND "${LRELEASE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/translations/Abedul_ru.ts"
            -qm "${ABEDUL_TRANSLATION}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/Abedul_ru.ts"
    VERBATIM)
add_custom_target(abedul_translations ALL DEPENDS "${ABEDUL_TRANSLATION}")

set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/PdfViewer/amberpdf/CMakeLists.txt")
    message(FATAL_ERROR "Initialize dependencies with git submodule update --init --recursive")
endif()
include(ProcessorCount)
ProcessorCount(NCPU)
if(NOT NCPU)
    set(NCPU 1)
elseif(NCPU GREATER 4)
    set(NCPU 4)
endif()
set(APP_TARGET_NAME ${PROJECT_NAME})
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x64|x86_64)")
    set(PDFIUM_CPU x64)
    set(PDFIUM_SHA256 654bd3e7741c76d8ad88a0d57eecd7b857f528e4bbaba08f362d43b303d440ee)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^x86")
    set(PDFIUM_CPU x86)
    set(PDFIUM_SHA256 af2a88a161375a03ec4dbe18517a39ed3f50d297bec6878170bd4247ad75da08)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64|ARM64EC|arm64ec|ARM64E|arm64e)")
    set(PDFIUM_CPU arm64)
    set(PDFIUM_SHA256 816ea6df63094189776f89e856f6ff6ece70eb2cb090c5887828df7caf9e1ce7)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM|armv7hl|armv7l|armv7)")
    set(PDFIUM_CPU arm)
    set(PDFIUM_SHA256 9a2c5997fe28b76761977962025be8ccf3c9ec43c26a26eab8d010df129c3f61)
else()
    message(FATAL_ERROR "Unsupported architecture: ${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(PDFIUM_RELEASE_DIR "${CMAKE_BINARY_DIR}/pdfium/chromium%2F7415")
set(PDFIUM_ARCHIVE "${PDFIUM_RELEASE_DIR}/pdfium-linux-${PDFIUM_CPU}.tgz")
file(MAKE_DIRECTORY "${PDFIUM_RELEASE_DIR}")
if(NOT EXISTS "${PDFIUM_ARCHIVE}")
    file(DOWNLOAD
        "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F7415/pdfium-linux-${PDFIUM_CPU}.tgz"
        "${PDFIUM_ARCHIVE}" EXPECTED_HASH "SHA256=${PDFIUM_SHA256}"
        TLS_VERIFY ON STATUS PDFIUM_DOWNLOAD_STATUS)
    list(GET PDFIUM_DOWNLOAD_STATUS 0 PDFIUM_DOWNLOAD_CODE)
    if(NOT PDFIUM_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "Could not download PDFium: ${PDFIUM_DOWNLOAD_STATUS}")
    endif()
endif()
file(SHA256 "${PDFIUM_ARCHIVE}" PDFIUM_ACTUAL_SHA256)
if(NOT PDFIUM_ACTUAL_SHA256 STREQUAL PDFIUM_SHA256)
    message(FATAL_ERROR "PDFium archive checksum mismatch: ${PDFIUM_ARCHIVE}")
endif()
file(ARCHIVE_EXTRACT INPUT "${PDFIUM_ARCHIVE}" DESTINATION "${PDFIUM_RELEASE_DIR}")
add_subdirectory(vendor/PdfViewer/3rdparty/pdfium)
include(ExternalProject)
ExternalProject_Add(libjpeg-bundle
    URL https://codeload.github.com/libjpeg-turbo/libjpeg-turbo/tar.gz/6c87537f60941f3c265c339fe60d1e31d2a42ccf
    URL_HASH SHA256=da120914ad47147c4e53624324612a85ee16cc01a04edff473be0a44495a2259
    SOURCE_DIR "${CMAKE_BINARY_DIR}/libjpeg-src"
    BINARY_DIR "${CMAKE_BINARY_DIR}/libjpeg-build"
    CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DENABLE_SHARED=ON -DENABLE_STATIC=OFF -DWITH_JPEG8=ON
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> -- -j${NCPU}
    INSTALL_COMMAND ""
    LOG_DOWNLOAD 1 LOG_CONFIGURE 1 LOG_BUILD 1)
add_subdirectory(vendor/PdfViewer/amberpdf)
add_subdirectory(vendor/PdfViewer/amberpdfqmlplugin)
set(AMBER_MODULE_DIR "${CMAKE_BINARY_DIR}/qml/ru/auroraos/amberpdf")
file(MAKE_DIRECTORY "${AMBER_MODULE_DIR}")
file(GLOB AMBER_QML_FILES "${CMAKE_CURRENT_SOURCE_DIR}/vendor/PdfViewer/amberpdfqmlplugin/*.qml")
file(COPY ${AMBER_QML_FILES} DESTINATION "${AMBER_MODULE_DIR}")
file(READ vendor/PdfViewer/amberpdfqmlplugin/qmldir AMBER_QMLDIR)
file(WRITE "${AMBER_MODULE_DIR}/qmldir"
    "${AMBER_QMLDIR}\nPainterArea 1.0 PainterArea.qml\n")
install(FILES "${AMBER_MODULE_DIR}/qmldir"
    DESTINATION "share/${PROJECT_NAME}/ru/auroraos/amberpdf")
set_target_properties(amberpdfqmlplugin PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${AMBER_MODULE_DIR}"
    BUILD_RPATH "${CMAKE_BINARY_DIR}/vendor/PdfViewer/amberpdf;${CMAKE_BINARY_DIR}/pdfium/lib;${CMAKE_BINARY_DIR}/libjpeg-build"
    INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/share/${PROJECT_NAME}/lib")
set_target_properties(amberpdf PROPERTIES
    INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/share/${PROJECT_NAME}/lib")
install(CODE "
    execute_process(COMMAND chmod 644
        \"\$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/share/${PROJECT_NAME}/ru/auroraos/amberpdf/libamberpdfqmlplugin.so\"
        RESULT_VARIABLE chmod_result)
    if(NOT chmod_result EQUAL 0)
        message(FATAL_ERROR \"Could not set AmberPDF plugin permissions\")
    endif()
")
install(CODE "
    file(GLOB jpeg_libraries \"${CMAKE_BINARY_DIR}/libjpeg-build/*.so*\")
    if(NOT jpeg_libraries)
        message(FATAL_ERROR \"libjpeg-turbo libraries were not built\")
    endif()
    file(INSTALL DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/${PROJECT_NAME}/lib\"
        TYPE FILE FILES \${jpeg_libraries})
")
install(FILES vendor/PdfViewer/LICENSE.BSD-3-Clause.md
    DESTINATION "share/${PROJECT_NAME}/licenses" RENAME AmberPDF-BSD-3-Clause.md)
install(FILES licenses/RheniumBeta-BSD-3-Clause.txt DESTINATION "share/${PROJECT_NAME}/licenses")
install(FILES licenses/SyncTeX-X11.txt DESTINATION "share/${PROJECT_NAME}/licenses")
install(FILES README.md LICENSE DESTINATION "share/${PROJECT_NAME}")
install(FILES "${CMAKE_BINARY_DIR}/pdfium/chromium%2F7415/LICENSE"
    DESTINATION "share/${PROJECT_NAME}/licenses" RENAME PDFium-LICENSE)
install(DIRECTORY "${CMAKE_BINARY_DIR}/pdfium/chromium%2F7415/licenses"
    DESTINATION "share/${PROJECT_NAME}/licenses/pdfium")
install(FILES "${CMAKE_BINARY_DIR}/libjpeg-src/LICENSE.md"
              "${CMAKE_BINARY_DIR}/libjpeg-src/README.ijg"
    DESTINATION "share/${PROJECT_NAME}/licenses")

add_executable(${PROJECT_NAME}
    src/main.cpp
    src/draftstore.cpp
    src/draftstore.h
    src/compileoutput.cpp
    src/compileoutput.h
    src/synctex.cpp
    src/synctex.h
    src/pdfgeometry.cpp
    src/pdfgeometry.h
    src/doubletapmonitor.cpp
    src/doubletapmonitor.h
    src/waylandpointertracker.cpp
    src/waylandpointertracker.h
    src/relativepointertracker.cpp
    src/relativepointertracker.h
    src/completionkeyfilter.cpp
    src/completionkeyfilter.h
    src/openrouterclient.cpp
    src/openrouterclient.h
    src/wolframalphaclient.cpp
    src/wolframalphaclient.h
    src/reversoclient.cpp
    src/reversoclient.h
    src/doiclient.cpp
    src/doiclient.h
    src/socketprotocol.cpp
    src/socketprotocol.h
    src/realtimesocket.cpp
    src/realtimesocket.h
    src/latexhighlighter.cpp
    src/latexhighlighter.h
    src/overleafclient.cpp
    src/overleafclient.h
    src/onboardingstore.h
    src/localprojects.cpp
    src/localprojects.h
    src/openrequestqueue.cpp
    src/openrequestqueue.h
    src/localprojectclient.cpp
    src/localprojectclient.h
    src/localsynctex.cpp
    src/localsynctex.h
    vendor/synctex/synctex_parser.c
    vendor/synctex/synctex_parser_utils.c
    src/tinytexclient.cpp
    src/tinytexclient.h
    src/packageprogresspoller.h
    src/typstclient.cpp
    src/typstclient.h
    src/pythonclient.cpp
    src/pythonclient.h
    src/plugininstaller.cpp
    src/plugininstaller.h
    src/projectcollaboration.cpp
    src/projectcollaboration.h
    src/overleafhtml.cpp
    src/overleafhtml.h
    src/projectlist.cpp
    src/projectlist.h
)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt5::Core Qt5::DBus Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick
    PkgConfig::AURORA PkgConfig::WEBVIEW PkgConfig::RUNTIME_MANAGER PkgConfig::WAYLAND_CLIENT amberpdf ZLIB::ZLIB
    "${CMAKE_BINARY_DIR}/pdfium/lib/libpdfium.so"
)
target_include_directories(${PROJECT_NAME} PRIVATE
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
    vendor/synctex
    vendor/PdfViewer/amberpdf/src
    vendor/PdfViewer/amberpdf/src/tasks
    "${CMAKE_BINARY_DIR}/pdfium/include")
target_link_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_BINARY_DIR}/pdfium/lib" "${CMAKE_BINARY_DIR}/libjpeg-build")
target_compile_definitions(${PROJECT_NAME} PRIVATE TASK_PRIORITY_RATIO=10 ABEDUL_VERSION="${PROJECT_VERSION}"
    ABEDUL_PACKAGE_RELEASE="${ABEDUL_PACKAGE_RELEASE}")
set_target_properties(${PROJECT_NAME} PROPERTIES
    BUILD_RPATH "${CMAKE_BINARY_DIR}/vendor/PdfViewer/amberpdf;${CMAKE_BINARY_DIR}/pdfium/lib;${CMAKE_BINARY_DIR}/libjpeg-build"
    INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/share/${PROJECT_NAME}/lib")
add_dependencies(${PROJECT_NAME} amberpdfqmlplugin abedul_translations)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)
install(DIRECTORY qml DESTINATION share/${PROJECT_NAME})
install(FILES "${ABEDUL_TRANSLATION}" DESTINATION share/${PROJECT_NAME}/translations)
install(FILES ${PROJECT_NAME}.desktop DESTINATION share/applications)
install(DIRECTORY icons/hicolor DESTINATION share/icons)

add_custom_target(distfiles SOURCES
    README.md
    translations/Abedul_ru.ts
    ${PROJECT_NAME}.desktop
    rpm/${PROJECT_NAME}.spec
    qml/OverleafClient.qml
    qml/PythonInsertion.js
    qml/PythonCompletion.js
    qml/TinyTeXDownloadNotification.qml
    qml/pages/AutoLogin.qml
    qml/pages/BackgroundLogin.qml
    qml/pages/BackgroundCookieService.qml
    qml/pages/ServerCookieRemoval.qml
    qml/pages/ServerCookieRemovalService.qml
    qml/pages/CoverPage.qml
    qml/pages/CompileRootPage.qml
    qml/pages/CompileProgress.qml
    qml/pages/EditorPage.qml
    qml/pages/DoiCompletion.qml
    qml/pages/DoiInsertDialog.qml
    qml/pages/BibtexIcon.qml
    qml/pages/ReversoPopup.qml
    qml/pages/ErrorNotice.qml
    qml/pages/ErrorNotices.js
    qml/pages/ReversoLanguagePicker.qml
    qml/icons/translate.png
    qml/icons/ai.png
    qml/icons/comments.png
    qml/icons/abedul-about.png
    qml/icons/plugin-tinytex.png
    qml/icons/plugin-typst.png
    qml/icons/plugin-python.png
    qml/icons/rheniumbeta.png
    qml/icons/rheniumbeta-dark.png
    qml/icons/rheniumbeta-light.png
    qml/icons/scihub.png
    qml/icons/scihub-light.png
    qml/icons/scihub-hat.png
    qml/icons/birches/winter-left-dark.png
    qml/icons/birches/winter-left-light.png
    qml/icons/birches/winter-right-dark.png
    qml/icons/birches/winter-right-light.png
    qml/icons/birches/spring-left-dark.png
    qml/icons/birches/spring-left-light.png
    qml/icons/birches/spring-right-dark.png
    qml/icons/birches/spring-right-light.png
    qml/icons/birches/summer-left-dark.png
    qml/icons/birches/summer-left-light.png
    qml/icons/birches/summer-right-dark.png
    qml/icons/birches/summer-right-light.png
    qml/icons/birches/autumn-left-dark.png
    qml/icons/birches/autumn-left-light.png
    qml/icons/birches/autumn-right-dark.png
    qml/icons/birches/autumn-right-light.png
    qml/pages/LoginPage.qml
    qml/pages/PageOnboarding.qml
    qml/pages/ProjectsPage.qml
    qml/pages/LocalProjectsPage.qml
    qml/pages/SeasonalBirches.qml
    qml/pages/LocalUpload.qml
    qml/pages/LocalProjectFilesPage.qml
    qml/pages/ProjectFilesPage.qml
    qml/pages/ExternalTexPage.qml
    qml/pages/ExternalPythonPage.qml
    qml/pages/ProjectCollaborationPage.qml
    qml/pages/WebLoginPage.qml
    qml/pages/WheelScroll.qml
    qml/pages/MouseNavigation.qml
    qml/pages/OpenCachedPdf.qml
    qml/pages/SettingsPage.qml
    qml/pages/AiAssistantPopup.qml
    qml/pages/OpenRouterLoginPage.qml
)

file(WRITE "${CMAKE_BINARY_DIR}/QtCreatorDeployment.txt"
    "${CMAKE_INSTALL_PREFIX}\n${CMAKE_BINARY_DIR}/${PROJECT_NAME}:bin\n"
)

option(BUILD_TESTS "Build focused tests" OFF)
if(BUILD_TESTS)
    find_package(Qt5 REQUIRED COMPONENTS Test)
    enable_testing()
    add_executable(plugininstaller_tests tests/plugininstaller_tests.cpp
        src/plugininstaller.cpp src/plugininstaller.h)
    target_include_directories(plugininstaller_tests PRIVATE src tests)
    target_link_libraries(plugininstaller_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME plugininstaller_tests COMMAND $<TARGET_FILE:plugininstaller_tests>)
    add_executable(plugininstallerui_tests tests/plugininstallerui_tests.cpp)
    target_link_libraries(plugininstallerui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
    add_test(NAME plugininstallerui_tests COMMAND $<TARGET_FILE:plugininstallerui_tests>)
    set_tests_properties(plugininstallerui_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;PLUGIN_SETTINGS_QML=${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/SettingsPage.qml")
    add_executable(onboardingstore_tests tests/onboardingstore_tests.cpp src/onboardingstore.h)
    target_include_directories(onboardingstore_tests PRIVATE src)
    target_link_libraries(onboardingstore_tests PRIVATE Qt5::Core Qt5::Test)
    add_test(NAME onboardingstore_tests COMMAND $<TARGET_FILE:onboardingstore_tests>)
    add_executable(onboardingui_tests tests/onboardingui_tests.cpp)
    target_compile_definitions(onboardingui_tests PRIVATE
        ONBOARDING_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/PageOnboarding.qml")
    target_link_libraries(onboardingui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
    add_test(NAME onboardingui_tests COMMAND $<TARGET_FILE:onboardingui_tests>)
    set_tests_properties(onboardingui_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software")
    add_executable(tinytexclient_tests tests/tinytexclient_tests.cpp
        src/tinytexclient.cpp src/tinytexclient.h src/localprojects.cpp src/localprojects.h
        src/localprojectclient.cpp src/localprojectclient.h src/typstclient.cpp src/typstclient.h src/localsynctex.cpp src/localsynctex.h
        vendor/synctex/synctex_parser.c vendor/synctex/synctex_parser_utils.c)
    target_include_directories(tinytexclient_tests PRIVATE src vendor/synctex ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_compile_definitions(tinytexclient_tests PRIVATE
        LOCAL_SYNCTEX_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/data/local-synctex")
    target_link_libraries(tinytexclient_tests PRIVATE Qt5::Core Qt5::DBus Qt5::Gui Qt5::Test ZLIB::ZLIB)
    find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
    if(DBUS_RUN_SESSION_EXECUTABLE)
        add_test(NAME tinytexclient_tests
            COMMAND "${DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:tinytexclient_tests>)
        add_executable(typstclient_tests tests/typstclient_tests.cpp
            src/typstclient.cpp src/typstclient.h src/tinytexclient.cpp src/tinytexclient.h
            src/localprojects.cpp src/localprojects.h src/localprojectclient.cpp src/localprojectclient.h
            src/localsynctex.cpp src/localsynctex.h src/latexhighlighter.cpp src/latexhighlighter.h
            vendor/synctex/synctex_parser.c vendor/synctex/synctex_parser_utils.c)
        target_include_directories(typstclient_tests PRIVATE src vendor/synctex ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
        target_link_libraries(typstclient_tests PRIVATE
            Qt5::Core Qt5::DBus Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test ZLIB::ZLIB)
        add_test(NAME typstclient_tests
            COMMAND "${DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:typstclient_tests>)
        set_tests_properties(typstclient_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
        add_executable(typstui_tests tests/typstui_tests.cpp)
        target_compile_definitions(typstui_tests PRIVATE
            LOCAL_PROJECTS_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/LocalProjectsPage.qml"
            EDITOR_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/EditorPage.qml")
        target_link_libraries(typstui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME typstui_tests COMMAND $<TARGET_FILE:typstui_tests>)
        set_tests_properties(typstui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
        add_executable(externaltexui_tests tests/externaltexui_tests.cpp)
        add_executable(projectcreation_ui_tests tests/projectcreation_ui_tests.cpp)
        target_compile_definitions(projectcreation_ui_tests PRIVATE
            PROJECT_FILES_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/ProjectFilesPage.qml")
        target_link_libraries(projectcreation_ui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME projectcreation_ui_tests COMMAND $<TARGET_FILE:projectcreation_ui_tests>)
        set_tests_properties(projectcreation_ui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
        target_compile_definitions(externaltexui_tests PRIVATE
            EXTERNAL_TEX_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/ExternalTexPage.qml")
        target_link_libraries(externaltexui_tests PRIVATE
            Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME externaltexui_tests COMMAND $<TARGET_FILE:externaltexui_tests>)
        set_tests_properties(externaltexui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
        add_executable(externalpythonui_tests tests/externalpythonui_tests.cpp)
        target_compile_definitions(externalpythonui_tests PRIVATE
            EXTERNAL_PYTHON_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/ExternalPythonPage.qml")
        target_link_libraries(externalpythonui_tests PRIVATE
            Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME externalpythonui_tests COMMAND $<TARGET_FILE:externalpythonui_tests>)
        set_tests_properties(externalpythonui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
        add_executable(pythonclient_tests tests/pythonclient_tests.cpp
            src/pythonclient.cpp src/pythonclient.h)
        target_link_libraries(pythonclient_tests PRIVATE Qt5::Core Qt5::DBus Qt5::Gui Qt5::Test)
        add_test(NAME pythonclient_tests
            COMMAND "${DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:pythonclient_tests>)
        add_executable(pythonresult_ui_tests tests/pythonresult_ui_tests.cpp)
        target_link_libraries(pythonresult_ui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME pythonresult_ui_tests COMMAND $<TARGET_FILE:pythonresult_ui_tests>)
        set_tests_properties(pythonresult_ui_tests PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;EDITOR_QML_PATH=${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/EditorPage.qml")
        add_executable(tinytexdownloadnotification_tests tests/tinytexdownloadnotification_tests.cpp)
        target_compile_definitions(tinytexdownloadnotification_tests PRIVATE
            TINYTEX_NOTIFICATION_QML_PATH="${CMAKE_SOURCE_DIR}/qml/TinyTeXDownloadNotification.qml")
        target_link_libraries(tinytexdownloadnotification_tests PRIVATE
            Qt5::Core Qt5::DBus Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Test)
        add_test(NAME tinytexdownloadnotification_tests
            COMMAND "${DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:tinytexdownloadnotification_tests>)
        set_tests_properties(tinytexdownloadnotification_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software")
    endif()
    find_program(NODE_EXECUTABLE NAMES node)
    if(NODE_EXECUTABLE)
        add_test(NAME onboarding_logic_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/onboarding_logic_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/PageOnboarding.qml")
        add_test(NAME pythonblocks_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/pythonblocks_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/PythonBlocks.js")
        add_test(NAME pythoncompletion_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/pythoncompletion_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/PythonCompletion.js")
        add_test(NAME pythoneditor_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/pythoneditor_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/EditorPage.qml"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/PythonBlocks.js")
        add_test(NAME pythoninsertion_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/pythoninsertion_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/PythonInsertion.js")
        add_test(NAME externalopen_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/externalopen_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/OverleafClient.qml")
        add_test(NAME localfileimport_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/localfileimport_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/LocalProjectFilesPage.qml")
        add_test(NAME localprojectdraft_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/localprojectdraft_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/EditorPage.qml"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/LocalProjectFilesPage.qml")
        add_test(NAME cloudfileimport_tests COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/cloudfileimport_tests.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/ProjectFilesPage.qml")
    endif()
    add_executable(localprojects_tests tests/localprojects_tests.cpp
        src/localprojects.cpp src/localprojects.h src/draftstore.cpp src/draftstore.h)
    target_include_directories(localprojects_tests PRIVATE src ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_compile_definitions(localprojects_tests PRIVATE
        EDITOR_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/EditorPage.qml")
    target_link_libraries(localprojects_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Qml Qt5::Test ZLIB::ZLIB)
    add_test(NAME localprojects_tests COMMAND localprojects_tests)
    add_executable(openrequestqueue_tests tests/openrequestqueue_tests.cpp
        src/openrequestqueue.cpp src/openrequestqueue.h)
    target_include_directories(openrequestqueue_tests PRIVATE src)
    target_link_libraries(openrequestqueue_tests PRIVATE Qt5::Core Qt5::Test)
    add_test(NAME openrequestqueue_tests COMMAND openrequestqueue_tests)
    add_executable(openrouterclient_tests tests/openrouterclient_tests.cpp
        src/openrouterclient.cpp src/openrouterclient.h)
    target_include_directories(openrouterclient_tests PRIVATE src)
    target_link_libraries(openrouterclient_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME openrouterclient_tests COMMAND openrouterclient_tests)
    add_executable(wolframalphaclient_tests tests/wolframalphaclient_tests.cpp
        src/wolframalphaclient.cpp src/wolframalphaclient.h)
    target_include_directories(wolframalphaclient_tests PRIVATE src)
    target_link_libraries(wolframalphaclient_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME wolframalphaclient_tests COMMAND wolframalphaclient_tests)
    add_executable(reversoclient_tests tests/reversoclient_tests.cpp
        src/reversoclient.cpp src/reversoclient.h)
    target_include_directories(reversoclient_tests PRIVATE src)
    target_link_libraries(reversoclient_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Network Qt5::Test)
    add_test(NAME reversoclient_tests COMMAND reversoclient_tests)
    add_executable(doiclient_tests tests/doiclient_tests.cpp src/doiclient.cpp src/doiclient.h)
    target_include_directories(doiclient_tests PRIVATE src)
    target_link_libraries(doiclient_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME doiclient_tests COMMAND doiclient_tests)
    add_executable(doiui_tests tests/doiui_tests.cpp src/doiclient.cpp src/doiclient.h
        src/completionkeyfilter.cpp src/completionkeyfilter.h)
    target_include_directories(doiui_tests PRIVATE src)
    target_compile_definitions(doiui_tests PRIVATE
        DOI_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages")
    target_link_libraries(doiui_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick Qt5::Test)
    add_test(NAME doiui_tests COMMAND doiui_tests)
    set_tests_properties(doiui_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
    add_executable(reversopopup_tests tests/reversopopup_tests.cpp
        src/reversoclient.cpp src/reversoclient.h)
    target_include_directories(reversopopup_tests PRIVATE src)
    target_compile_definitions(reversopopup_tests PRIVATE
        REVERSO_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages")
    target_link_libraries(reversopopup_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick Qt5::Test)
    add_test(NAME reversopopup_tests COMMAND reversopopup_tests)
    set_tests_properties(reversopopup_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic")
    add_executable(projectlist_tests
        tests/projectlist_tests.cpp src/projectlist.cpp src/projectlist.h
        src/compileoutput.cpp src/compileoutput.h
        src/synctex.cpp src/synctex.h
        src/socketprotocol.cpp src/socketprotocol.h
        src/realtimesocket.cpp src/realtimesocket.h
        src/overleafclient.cpp src/overleafclient.h
        src/projectcollaboration.cpp src/projectcollaboration.h
        src/overleafhtml.cpp src/overleafhtml.h
        src/localprojects.cpp src/localprojects.h)
    target_include_directories(projectlist_tests PRIVATE src ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_link_libraries(projectlist_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Network Qt5::Test ZLIB::ZLIB)
    add_test(NAME projectlist_tests COMMAND projectlist_tests)
    add_executable(autologin_tests
        tests/autologin_tests.cpp src/overleafclient.cpp src/overleafclient.h
        src/projectcollaboration.cpp src/projectcollaboration.h
        src/compileoutput.cpp src/compileoutput.h
        src/synctex.cpp src/synctex.h
        src/socketprotocol.cpp src/socketprotocol.h
        src/realtimesocket.cpp src/realtimesocket.h
        src/overleafhtml.cpp src/overleafhtml.h src/projectlist.cpp src/projectlist.h
        src/latexhighlighter.cpp src/latexhighlighter.h
        src/draftstore.cpp src/draftstore.h
        src/pdfgeometry.cpp src/pdfgeometry.h
        src/doubletapmonitor.cpp src/doubletapmonitor.h
        src/waylandpointertracker.cpp src/waylandpointertracker.h
        src/relativepointertracker.cpp src/relativepointertracker.h
        src/completionkeyfilter.cpp src/completionkeyfilter.h)
    target_sources(autologin_tests PRIVATE src/openrouterclient.cpp src/openrouterclient.h)
    target_sources(autologin_tests PRIVATE src/wolframalphaclient.cpp src/wolframalphaclient.h)
    target_sources(autologin_tests PRIVATE src/reversoclient.cpp src/reversoclient.h)
    target_sources(autologin_tests PRIVATE src/doiclient.cpp src/doiclient.h)
    target_sources(autologin_tests PRIVATE src/localprojects.cpp src/localprojects.h
        src/localprojectclient.cpp src/localprojectclient.h src/tinytexclient.cpp src/tinytexclient.h src/typstclient.cpp src/typstclient.h
        src/localsynctex.cpp src/localsynctex.h
        vendor/synctex/synctex_parser.c vendor/synctex/synctex_parser_utils.c)
    target_include_directories(autologin_tests PRIVATE src vendor/synctex ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_include_directories(autologin_tests PRIVATE vendor/PdfViewer/amberpdf/src
        vendor/PdfViewer/amberpdf/src/tasks "${CMAKE_BINARY_DIR}/pdfium/include")
    target_link_directories(autologin_tests PRIVATE
        "${CMAKE_BINARY_DIR}/pdfium/lib" "${CMAKE_BINARY_DIR}/libjpeg-build")
    target_compile_definitions(autologin_tests PRIVATE TASK_PRIORITY_RATIO=10)
    add_dependencies(autologin_tests amberpdfqmlplugin abedul_translations)
    set_target_properties(autologin_tests PROPERTIES
        BUILD_RPATH "${CMAKE_BINARY_DIR}/vendor/PdfViewer/amberpdf;${CMAKE_BINARY_DIR}/pdfium/lib;${CMAKE_BINARY_DIR}/libjpeg-build")
    target_compile_definitions(autologin_tests PRIVATE
        ABEDUL_VERSION="${PROJECT_VERSION}"
        AUTO_LOGIN_QML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/pages/AutoLogin.qml"
        ABEDUL_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}/translations")
    target_link_libraries(autologin_tests PRIVATE
        Qt5::Core Qt5::DBus Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick Qt5::Test amberpdf ZLIB::ZLIB PkgConfig::WAYLAND_CLIENT
        "${CMAKE_BINARY_DIR}/pdfium/lib/libpdfium.so")
    add_test(NAME autologin_tests COMMAND autologin_tests)
    add_executable(projectcollaboration_tests tests/projectcollaboration_tests.cpp
        src/projectcollaboration.cpp src/projectcollaboration.h src/overleafhtml.cpp src/overleafhtml.h)
    target_include_directories(projectcollaboration_tests PRIVATE src)
    target_link_libraries(projectcollaboration_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME projectcollaboration_tests COMMAND projectcollaboration_tests)
    set_tests_properties(autologin_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=software;QSG_RENDER_LOOP=basic;QML2_IMPORT_PATH=${CMAKE_BINARY_DIR}/qml;LD_LIBRARY_PATH=/usr/lib/cef:$ENV{LD_LIBRARY_PATH}")
    add_executable(draftstore_tests tests/draftstore_tests.cpp src/draftstore.cpp src/draftstore.h)
    target_include_directories(draftstore_tests PRIVATE src)
    target_link_libraries(draftstore_tests PRIVATE Qt5::Core Qt5::Test)
    add_test(NAME draftstore_tests COMMAND draftstore_tests)
    add_executable(realtimesocket_tests
        tests/realtimesocket_tests.cpp src/realtimesocket.cpp src/realtimesocket.h
        src/socketprotocol.cpp src/socketprotocol.h)
    target_include_directories(realtimesocket_tests PRIVATE src)
    target_link_libraries(realtimesocket_tests PRIVATE Qt5::Core Qt5::Network Qt5::Test)
    add_test(NAME realtimesocket_tests COMMAND realtimesocket_tests)
endif()
