cmake_minimum_required(VERSION 3.18)
project(ru.abedul.tinytex VERSION 2.1.3 LANGUAGES C CXX)

set(ABEDUL_PACKAGE_VERSION "${PROJECT_VERSION}" CACHE STRING "Installed package version")
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

find_package(Qt5 REQUIRED COMPONENTS Core Gui DBus Quick Network)
find_package(PkgConfig REQUIRED)
find_package(ZLIB REQUIRED)
pkg_check_modules(AURORA REQUIRED IMPORTED_TARGET auroraapp)
pkg_check_modules(LZMA REQUIRED liblzma)
find_package(Threads REQUIRED)
set(_saved_library_suffixes "${CMAKE_FIND_LIBRARY_SUFFIXES}")
set(CMAKE_FIND_LIBRARY_SUFFIXES ".a")
find_library(LZMA_STATIC_LIBRARY NAMES lzma
    PATHS "${CMAKE_SYSROOT}/usr/lib" "${CMAKE_SYSROOT}/usr/lib64"
    NO_DEFAULT_PATH)
set(CMAKE_FIND_LIBRARY_SUFFIXES "${_saved_library_suffixes}")
if(NOT LZMA_STATIC_LIBRARY)
    message(FATAL_ERROR "The target sysroot must provide static liblzma.a.")
endif()

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(TINYTEX_PLATFORM "aarch64-linux")
    set(GPG_HOST "aarch64-meego-linux-gnu")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
    set(TINYTEX_PLATFORM "armhf-linux")
    set(GPG_HOST "armv7hl-meego-linux-gnueabi")
else()
    message(FATAL_ERROR "TinyTeX supports only Aurora ARM64 and armv7hl targets.")
endif()

add_executable(${PROJECT_NAME}
    src/main.cpp src/service.cpp src/service.h
    src/projectsnapshot.cpp src/projectsnapshot.h
    src/compilejob.cpp src/compilejob.h
    src/texcatalog.cpp src/texcatalog.h
    src/texverification.cpp src/texverification.h
    src/texarchive.cpp src/texarchive.h
    src/texdownload.cpp src/texdownload.h
    src/texstore.cpp src/texstore.h
    src/cachecontroller.cpp src/cachecontroller.h
    src/texinstaller.cpp src/texinstaller.h)
target_compile_definitions(${PROJECT_NAME} PRIVATE ABEDUL_TINYTEX_VERSION="${ABEDUL_PACKAGE_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt5::Core Qt5::Gui Qt5::DBus Qt5::Quick Qt5::Network PkgConfig::AURORA
    "${LZMA_STATIC_LIBRARY}" Threads::Threads ZLIB::ZLIB)

set(GPG_ARCHIVE "${CMAKE_BINARY_DIR}/gnupg-1.4.23.tar.bz2")
set(GPG_SHA256 "c9462f17e651b6507848c08c430c791287cd75491f8b5a8b50c6ed46b12678ba")
if(EXISTS "${GPG_ARCHIVE}")
    file(SHA256 "${GPG_ARCHIVE}" GPG_ACTUAL_SHA256)
    if(NOT GPG_ACTUAL_SHA256 STREQUAL GPG_SHA256)
        message(FATAL_ERROR "The cached GnuPG source archive has an unexpected SHA-256.")
    endif()
else()
    file(DOWNLOAD "https://www.gnupg.org/ftp/gcrypt/gnupg/gnupg-1.4.23.tar.bz2"
        "${GPG_ARCHIVE}" EXPECTED_HASH "SHA256=${GPG_SHA256}"
        TLS_VERIFY ON STATUS GPG_DOWNLOAD_STATUS)
    list(GET GPG_DOWNLOAD_STATUS 0 GPG_DOWNLOAD_CODE)
    if(NOT GPG_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "Could not download GnuPG source: ${GPG_DOWNLOAD_STATUS}")
    endif()
endif()

set(GPG_SOURCE_DIR "${CMAKE_BINARY_DIR}/gnupg-1.4.23")
if(NOT EXISTS "${GPG_SOURCE_DIR}/configure" OR NOT EXISTS "${GPG_SOURCE_DIR}/COPYING")
    file(ARCHIVE_EXTRACT INPUT "${GPG_ARCHIVE}" DESTINATION "${CMAKE_BINARY_DIR}")
endif()
find_program(GNU_MAKE_EXECUTABLE NAMES gmake make)
if(NOT GNU_MAKE_EXECUTABLE)
    message(FATAL_ERROR "GNU make is required to build the GnuPG verifier.")
endif()
include(ExternalProject)
set(GPG_CFLAGS "${CMAKE_C_FLAGS} -O2 -fcommon")
if(CMAKE_SYSROOT)
    string(APPEND GPG_CFLAGS " --sysroot=${CMAKE_SYSROOT}")
endif()
ExternalProject_Add(tinytex-gpgv
    SOURCE_DIR "${GPG_SOURCE_DIR}"
    BINARY_DIR "${CMAKE_BINARY_DIR}/gnupg-build"
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env "CC=${CMAKE_C_COMPILER}" "CFLAGS=${GPG_CFLAGS}"
        "${GPG_SOURCE_DIR}/configure" --host=${GPG_HOST}
        --disable-nls --disable-rpath --disable-keyserver-helpers --disable-ldap
        --disable-mailto --disable-finger
    BUILD_COMMAND "${GNU_MAKE_EXECUTABLE}"
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${CMAKE_BINARY_DIR}/gnupg-build/g10/gpgv")
add_dependencies(${PROJECT_NAME} tinytex-gpgv)

set(TINYTEX_ARCHIVE "${CMAKE_BINARY_DIR}/TinyTeX-1-linux-arm64-v2026.11.tar.xz")
set(TINYTEX_SHA256 "b351c365e4085a179c8d76fddadff612d4e4fd16a946953fb8b9d331f4f7344a")
if(EXISTS "${TINYTEX_ARCHIVE}")
    file(SHA256 "${TINYTEX_ARCHIVE}" TINYTEX_ACTUAL_SHA256)
    if(NOT TINYTEX_ACTUAL_SHA256 STREQUAL TINYTEX_SHA256)
        message(FATAL_ERROR "The cached TinyTeX archive has an unexpected SHA-256.")
    endif()
else()
    file(DOWNLOAD
        "https://github.com/rstudio/tinytex-releases/releases/download/v2026.11/TinyTeX-1-linux-arm64-v2026.11.tar.xz"
        "${TINYTEX_ARCHIVE}" EXPECTED_HASH "SHA256=${TINYTEX_SHA256}"
        TLS_VERIFY ON STATUS TINYTEX_DOWNLOAD_STATUS)
    list(GET TINYTEX_DOWNLOAD_STATUS 0 TINYTEX_DOWNLOAD_CODE)
    if(NOT TINYTEX_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "Could not download the TinyTeX archive: ${TINYTEX_DOWNLOAD_STATUS}")
    endif()
endif()

set(TINYTEX_DIRECTORY "${CMAKE_BINARY_DIR}/tinytex")
set(TINYTEX_EXTRACTED_MARKER "${TINYTEX_DIRECTORY}/.extracted-${TINYTEX_SHA256}")
if(NOT EXISTS "${TINYTEX_EXTRACTED_MARKER}"
   OR NOT EXISTS "${TINYTEX_DIRECTORY}/.TinyTeX/bin/aarch64-linux/pdflatex"
   OR NOT EXISTS "${TINYTEX_DIRECTORY}/.TinyTeX/texmf.cnf"
   OR NOT EXISTS "${TINYTEX_DIRECTORY}/.TinyTeX/texmf-var/web2c/pdftex/pdflatex.fmt")
    file(REMOVE "${TINYTEX_EXTRACTED_MARKER}")
    file(MAKE_DIRECTORY "${TINYTEX_DIRECTORY}")
    file(ARCHIVE_EXTRACT INPUT "${TINYTEX_ARCHIVE}" DESTINATION "${TINYTEX_DIRECTORY}")
    foreach(required_file
            ".TinyTeX/bin/aarch64-linux/pdflatex"
            ".TinyTeX/texmf.cnf"
            ".TinyTeX/texmf-var/web2c/pdftex/pdflatex.fmt")
        if(NOT EXISTS "${TINYTEX_DIRECTORY}/${required_file}")
            message(FATAL_ERROR "The extracted TinyTeX archive is missing ${required_file}.")
        endif()
    endforeach()
    file(WRITE "${TINYTEX_EXTRACTED_MARKER}" "${TINYTEX_SHA256}\n")
endif()

if(TINYTEX_PLATFORM STREQUAL "aarch64-linux")
    set(TINYTEX_ENGINE_SOURCE "${TINYTEX_DIRECTORY}/.TinyTeX/bin/aarch64-linux/pdftex")
else()
    set(TINYTEX_ARMHF_ARCHIVE "${CMAKE_BINARY_DIR}/pdftex.armhf-linux.tar.xz")
    set(TINYTEX_ARMHF_SHA256 "28df72daf980f467c292ecd095cc7541b1d62350fc1bd5b6ee1c41110e31c360")
    if(EXISTS "${TINYTEX_ARMHF_ARCHIVE}")
        file(SHA256 "${TINYTEX_ARMHF_ARCHIVE}" TINYTEX_ARMHF_ACTUAL_SHA256)
        if(NOT TINYTEX_ARMHF_ACTUAL_SHA256 STREQUAL TINYTEX_ARMHF_SHA256)
            message(FATAL_ERROR "The cached ARMhf pdfTeX archive has an unexpected SHA-256.")
        endif()
    else()
        file(DOWNLOAD
            "https://ctan.math.illinois.edu/systems/texlive/tlnet/archive/pdftex.armhf-linux.tar.xz"
            "${TINYTEX_ARMHF_ARCHIVE}" EXPECTED_HASH "SHA256=${TINYTEX_ARMHF_SHA256}"
            TLS_VERIFY ON STATUS TINYTEX_ARMHF_DOWNLOAD_STATUS)
        list(GET TINYTEX_ARMHF_DOWNLOAD_STATUS 0 TINYTEX_ARMHF_DOWNLOAD_CODE)
        if(NOT TINYTEX_ARMHF_DOWNLOAD_CODE EQUAL 0)
            message(FATAL_ERROR "Could not download the ARMhf pdfTeX archive: ${TINYTEX_ARMHF_DOWNLOAD_STATUS}")
        endif()
    endif()

    set(TINYTEX_ARMHF_DIRECTORY "${CMAKE_BINARY_DIR}/tinytex-armhf")
    set(TINYTEX_ARMHF_ENGINE "${TINYTEX_ARMHF_DIRECTORY}/bin/armhf-linux/pdftex")
    if(NOT EXISTS "${TINYTEX_ARMHF_ENGINE}"
       OR NOT EXISTS "${TINYTEX_ARMHF_DIRECTORY}/tlpkg/tlpobj/pdftex.armhf-linux.tlpobj")
        file(REMOVE_RECURSE "${TINYTEX_ARMHF_DIRECTORY}")
        file(MAKE_DIRECTORY "${TINYTEX_ARMHF_DIRECTORY}")
        file(ARCHIVE_EXTRACT INPUT "${TINYTEX_ARMHF_ARCHIVE}" DESTINATION "${TINYTEX_ARMHF_DIRECTORY}")
    endif()
    if(NOT EXISTS "${TINYTEX_ARMHF_ENGINE}")
        message(FATAL_ERROR "The ARMhf pdfTeX archive does not contain its engine.")
    endif()
    file(READ "${TINYTEX_DIRECTORY}/.TinyTeX/tlpkg/tlpobj/pdftex.aarch64-linux.tlpobj"
         TINYTEX_AARCH64_PDFTEX_RECORD)
    file(READ "${TINYTEX_ARMHF_DIRECTORY}/tlpkg/tlpobj/pdftex.armhf-linux.tlpobj"
         TINYTEX_ARMHF_PDFTEX_RECORD)
    string(REGEX MATCH "revision[ \t]+([0-9]+)" _ "${TINYTEX_AARCH64_PDFTEX_RECORD}")
    set(TINYTEX_AARCH64_PDFTEX_REVISION "${CMAKE_MATCH_1}")
    string(REGEX MATCH "revision[ \t]+([0-9]+)" _ "${TINYTEX_ARMHF_PDFTEX_RECORD}")
    set(TINYTEX_ARMHF_PDFTEX_REVISION "${CMAKE_MATCH_1}")
    if(NOT TINYTEX_AARCH64_PDFTEX_REVISION
       OR NOT TINYTEX_AARCH64_PDFTEX_REVISION STREQUAL TINYTEX_ARMHF_PDFTEX_REVISION)
        message(FATAL_ERROR "The ARMhf pdfTeX revision does not match the pinned TinyTeX snapshot.")
    endif()
    set(TINYTEX_ENGINE_SOURCE "${TINYTEX_ARMHF_ENGINE}")
endif()

set(CM_SUPER_ARCHIVE "${CMAKE_BINARY_DIR}/cm-super-texlive-2026.tar.xz")
set(CM_SUPER_SHA512 "45638ebf4ef2ffb7c4b74669ea089a9f8d3ab4b98e555b3f9b2e9bd9732b48fdba61dc91188e2c8962b8bfa3caaab31c10d1ccd3e0aa9e26197b148e59576f8f")
if(EXISTS "${CM_SUPER_ARCHIVE}")
    file(SHA512 "${CM_SUPER_ARCHIVE}" CM_SUPER_ACTUAL_SHA512)
    if(NOT CM_SUPER_ACTUAL_SHA512 STREQUAL CM_SUPER_SHA512)
        message(FATAL_ERROR "The cached CM-Super archive has an unexpected SHA-512.")
    endif()
else()
    file(DOWNLOAD "https://ctan.math.illinois.edu/systems/texlive/tlnet/archive/cm-super.tar.xz"
        "${CM_SUPER_ARCHIVE}" EXPECTED_HASH "SHA512=${CM_SUPER_SHA512}"
        TLS_VERIFY ON STATUS CM_SUPER_DOWNLOAD_STATUS)
    list(GET CM_SUPER_DOWNLOAD_STATUS 0 CM_SUPER_DOWNLOAD_CODE)
    if(NOT CM_SUPER_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "Could not download CM-Super fonts: ${CM_SUPER_DOWNLOAD_STATUS}")
    endif()
endif()

set(CM_SUPER_DOC_ARCHIVE "${CMAKE_BINARY_DIR}/cm-super-doc-texlive-2026.tar.xz")
set(CM_SUPER_DOC_SHA512 "5b524c55dbcfa1db87484d3437156ca9987fcca66e2c2e6d69e562c48ae708e51f089051524f324cbafb72a29e08f90e70c408d7fea7341e9ef0b5d53288b7d3")
if(EXISTS "${CM_SUPER_DOC_ARCHIVE}")
    file(SHA512 "${CM_SUPER_DOC_ARCHIVE}" CM_SUPER_DOC_ACTUAL_SHA512)
    if(NOT CM_SUPER_DOC_ACTUAL_SHA512 STREQUAL CM_SUPER_DOC_SHA512)
        message(FATAL_ERROR "The cached CM-Super documentation has an unexpected SHA-512.")
    endif()
else()
    file(DOWNLOAD "https://ctan.math.illinois.edu/systems/texlive/tlnet/archive/cm-super.doc.tar.xz"
        "${CM_SUPER_DOC_ARCHIVE}" EXPECTED_HASH "SHA512=${CM_SUPER_DOC_SHA512}"
        TLS_VERIFY ON STATUS CM_SUPER_DOC_DOWNLOAD_STATUS)
    list(GET CM_SUPER_DOC_DOWNLOAD_STATUS 0 CM_SUPER_DOC_DOWNLOAD_CODE)
    if(NOT CM_SUPER_DOC_DOWNLOAD_CODE EQUAL 0)
        message(FATAL_ERROR "Could not download CM-Super documentation: ${CM_SUPER_DOC_DOWNLOAD_STATUS}")
    endif()
endif()
set(CM_SUPER_DOC_DIRECTORY "${CMAKE_BINARY_DIR}/cm-super-doc")
if(NOT EXISTS "${CM_SUPER_DOC_DIRECTORY}/doc/fonts/cm-super/README"
   OR NOT EXISTS "${CM_SUPER_DOC_DIRECTORY}/doc/fonts/cm-super/COPYING")
    file(MAKE_DIRECTORY "${CM_SUPER_DOC_DIRECTORY}")
    file(ARCHIVE_EXTRACT INPUT "${CM_SUPER_DOC_ARCHIVE}" DESTINATION "${CM_SUPER_DOC_DIRECTORY}")
    if(NOT EXISTS "${CM_SUPER_DOC_DIRECTORY}/doc/fonts/cm-super/README"
       OR NOT EXISTS "${CM_SUPER_DOC_DIRECTORY}/doc/fonts/cm-super/COPYING")
        message(FATAL_ERROR "The CM-Super documentation is missing its license.")
    endif()
endif()

set(CM_SUPER_DIRECTORY "${CMAKE_BINARY_DIR}/cm-super-fonts")
set(CM_SUPER_MARKER "${CMAKE_BINARY_DIR}/cm-super-extracted-${CM_SUPER_SHA512}")
if(NOT EXISTS "${CM_SUPER_MARKER}"
   OR NOT EXISTS "${CM_SUPER_DIRECTORY}/fonts/type1/public/cm-super/sfrm1000.pfb"
   OR NOT EXISTS "${CM_SUPER_DIRECTORY}/fonts/map/dvips/cm-super/cm-super-ts1.map")
    file(REMOVE "${CM_SUPER_MARKER}")
    file(MAKE_DIRECTORY "${CM_SUPER_DIRECTORY}")
    file(ARCHIVE_EXTRACT INPUT "${CM_SUPER_ARCHIVE}" DESTINATION "${CM_SUPER_DIRECTORY}")
    foreach(encoding t1 t2a t2b t2c ts1 x2)
        if(NOT EXISTS "${CM_SUPER_DIRECTORY}/fonts/map/dvips/cm-super/cm-super-${encoding}.map"
           OR NOT EXISTS "${CM_SUPER_DIRECTORY}/fonts/enc/dvips/cm-super/cm-super-${encoding}.enc")
            message(FATAL_ERROR "The CM-Super archive is missing the ${encoding} font map or encoding.")
        endif()
    endforeach()
    if(NOT EXISTS "${CM_SUPER_DIRECTORY}/fonts/type1/public/cm-super/sfrm1000.pfb")
        message(FATAL_ERROR "The CM-Super archive is missing its Type 1 fonts.")
    endif()
    file(WRITE "${CM_SUPER_MARKER}" "${CM_SUPER_SHA512}\n")
endif()
set(CM_SUPER_PDF_MAP "${CM_SUPER_DIRECTORY}/fonts/map/pdftex/updmap/pdftex.map")
file(MAKE_DIRECTORY "${CM_SUPER_DIRECTORY}/fonts/map/pdftex/updmap")
file(READ "${TINYTEX_DIRECTORY}/.TinyTeX/texmf-var/fonts/map/pdftex/updmap/pdftex.map" CM_SUPER_COMBINED_MAP)
foreach(encoding t1 t2a t2b t2c ts1 x2)
    file(READ "${CM_SUPER_DIRECTORY}/fonts/map/dvips/cm-super/cm-super-${encoding}.map" CM_SUPER_MAP)
    string(APPEND CM_SUPER_COMBINED_MAP "\n${CM_SUPER_MAP}")
endforeach()
file(WRITE "${CM_SUPER_PDF_MAP}" "${CM_SUPER_COMBINED_MAP}")
file(GLOB CM_SUPER_TYPE1_FONTS "${CM_SUPER_DIRECTORY}/fonts/type1/public/cm-super/*.pfb")
if(NOT CM_SUPER_TYPE1_FONTS)
    message(FATAL_ERROR "The CM-Super archive contains no Type 1 fonts.")
endif()
set(CM_SUPER_FONT_LIST "")
foreach(font IN LISTS CM_SUPER_TYPE1_FONTS)
    get_filename_component(font_name "${font}" NAME)
    string(APPEND CM_SUPER_FONT_LIST "${font_name}\n")
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/cm-super-fonts.list" "${CM_SUPER_FONT_LIST}")

add_executable(ru.abedul.tinytex-launcher src/sandboxlauncher.cpp)
target_compile_definitions(ru.abedul.tinytex-launcher PRIVATE ABEDUL_AURORA_OUTER_SANDBOX)
set(TINYTEX_RUNTIME_INSTALL_DIR "${CMAKE_INSTALL_LIBEXECDIR}/${PROJECT_NAME}")
set(TINYTEX_RUNTIME_FULL_DIR "${CMAKE_INSTALL_FULL_LIBEXECDIR}/${PROJECT_NAME}")
target_compile_definitions(${PROJECT_NAME} PRIVATE
    ABEDUL_TINYTEX_RUNTIME_DIR="${TINYTEX_RUNTIME_FULL_DIR}")
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(TARGETS ru.abedul.tinytex-launcher RUNTIME DESTINATION "${TINYTEX_RUNTIME_INSTALL_DIR}")
install(PROGRAMS "${TINYTEX_ENGINE_SOURCE}"
        DESTINATION "${TINYTEX_RUNTIME_INSTALL_DIR}" RENAME pdflatex)
install(FILES ru.abedul.tinytex.desktop DESTINATION share/applications)
install(FILES qml/TinyTeX.qml DESTINATION "share/${PROJECT_NAME}/qml")
install(FILES qml/icons/tinytex-background.png DESTINATION "share/${PROJECT_NAME}/qml/icons")
install(FILES package/tinytex/manifest.json DESTINATION share/common/ru.abedul/tinytex)
install(FILES LICENSE README.md DESTINATION "share/${PROJECT_NAME}")
install(DIRECTORY "${TINYTEX_DIRECTORY}/.TinyTeX/" DESTINATION "share/${PROJECT_NAME}/tinytex"
        FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                            WORLD_READ WORLD_EXECUTE
        PATTERN "bin" EXCLUDE
        PATTERN "installer" EXCLUDE
        REGEX "/texmf-var/web2c/(luatex|luahbtex|xetex)(/|$)" EXCLUDE)
install(FILES "${CM_SUPER_PDF_MAP}"
        DESTINATION "share/${PROJECT_NAME}/tinytex/texmf-abedul-fonts/fonts/map/pdftex/updmap")
install(DIRECTORY "${CM_SUPER_DIRECTORY}/fonts/enc/dvips/cm-super/"
        DESTINATION "share/${PROJECT_NAME}/tinytex/texmf-abedul-fonts/fonts/enc/dvips/cm-super")
install(FILES "${CMAKE_BINARY_DIR}/cm-super-fonts.list"
        DESTINATION "share/${PROJECT_NAME}/tinytex/texmf-abedul-fonts")
install(DIRECTORY "${CM_SUPER_DOC_DIRECTORY}/doc/fonts/cm-super/"
        DESTINATION "share/${PROJECT_NAME}/tinytex/texmf-abedul-fonts/doc/fonts/cm-super"
        FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
install(PROGRAMS "${CMAKE_BINARY_DIR}/gnupg-build/g10/gpgv"
        DESTINATION "${TINYTEX_RUNTIME_INSTALL_DIR}" RENAME abedul-gpgv)
install(FILES "${GPG_ARCHIVE}" DESTINATION "share/${PROJECT_NAME}/sources")
install(FILES "${GPG_SOURCE_DIR}/COPYING"
        DESTINATION "share/${PROJECT_NAME}/sources" RENAME GnuPG-COPYING)
foreach(size 86x86 108x108 128x128 172x172)
    install(FILES "icons/${size}/ru.abedul.tinytex.png"
        DESTINATION "share/icons/hicolor/${size}/apps")
endforeach()
