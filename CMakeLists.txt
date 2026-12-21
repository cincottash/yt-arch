cmake_minimum_required(VERSION 3.21)

# The app's name lives here (and nowhere else): rename it in one place.
set(APP_NAME "yt-arch")
set(APP_ORG "cincottash")
project(yt_arch VERSION 0.1.0 LANGUAGES CXX)
# Release builds pass the real version (e.g. -DRELEASE_VERSION=1.2.3); local builds show 0.1.0-dev.
set(RELEASE_VERSION "" CACHE STRING "Version shown in the app (set by the release workflow)")
if(RELEASE_VERSION)
    set(APP_VERSION "${RELEASE_VERSION}")
else()
    set(APP_VERSION "${PROJECT_VERSION}-dev")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# STATIC_BUILD=ON (with a static Qt) makes one self-contained exe: Qt and every library it uses are linked in,
# so nothing has to be installed next to it. Development builds leave it OFF for faster linking.
option(STATIC_BUILD "Link everything statically (release exe)" OFF)
if(STATIC_BUILD AND MINGW)
    set(CMAKE_FIND_LIBRARY_SUFFIXES .a)          # prefer libfoo.a over the DLL import library libfoo.dll.a
    set(PKG_CONFIG_USE_STATIC_LIBS ON)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
    # Libraries the static Qt dependencies (OpenSSL's libcrypto, FreeType) need but don't declare. They must come
    # last on the link line, after the libraries that use them.
    set(CMAKE_CXX_STANDARD_LIBRARIES "${CMAKE_CXX_STANDARD_LIBRARIES} -lbz2 -lbrotlidec -lbrotlicommon -lws2_32 -lcrypt32 -liphlpapi -lbcrypt")
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Network Sql)
find_package(ZLIB REQUIRED)   # reading IMDb's .gz title files
if(STATIC_BUILD AND MINGW AND TARGET harfbuzz::harfbuzz)
    # harfbuzz's CMake package always points at its DLL; use the static library instead.
    find_library(HARFBUZZ_STATIC NAMES libharfbuzz.a REQUIRED)
    set_target_properties(harfbuzz::harfbuzz PROPERTIES IMPORTED_LOCATION "${HARFBUZZ_STATIC}" IMPORTED_IMPLIB "${HARFBUZZ_STATIC}")
    # ...and everything the static harfbuzz needs (graphite2, glib, ...), as its pkg-config file lists them.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HB_STATIC REQUIRED harfbuzz)
    foreach(lib IN LISTS HB_STATIC_STATIC_LIBRARIES)
        string(APPEND CMAKE_CXX_STANDARD_LIBRARIES " -l${lib}")
    endforeach()
endif()
qt_standard_project_setup()

file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp)
file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/app/*.cpp)
set(SOURCES ${CORE_SOURCES} ${APP_SOURCES})

if(WIN32)
    # The icon and the Properties details (name, version) of the exe: packaging/app.rc.in is filled in from the
    # values above and written to the build folder as app.rc. The version's numbers ("1,2,3,0") come from
    # APP_VERSION: a release's own on a release, 0.1.0 on local builds.
    if(APP_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
        set(APP_VERSION_RC "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
    else()
        set(APP_VERSION_RC "0,0,0,0")   # not x.y.z: the text version still shows as given
    endif()
    set(APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.ico")
    if(EXISTS ${APP_ICON})
        configure_file(packaging/app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app.rc @ONLY)
        list(APPEND SOURCES ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
        # The build doesn't see that app.rc uses icon.ico: without this, a new icon keeps the old one in the exe.
        set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/app.rc PROPERTIES OBJECT_DEPENDS ${APP_ICON})
    endif()
endif()

qt_add_executable(app WIN32 ${SOURCES})
set_target_properties(app PROPERTIES OUTPUT_NAME ${APP_NAME})
target_include_directories(app PRIVATE src)
target_compile_definitions(app PRIVATE
    APP_NAME="${APP_NAME}" APP_ORG="${APP_ORG}" APP_VERSION="${APP_VERSION}")
target_link_libraries(app PRIVATE Qt6::Widgets Qt6::Svg Qt6::Network Qt6::Sql ZLIB::ZLIB)
# The built-in torrent engine: libtorrent (Boost's headers, OpenSSL). Its CMake package points at the DLL and
# declares TORRENT_LINKING_SHARED, so its static library is linked directly, with the settings it was built with
# (as its pkg-config file lists them). They're only needed where libtorrent's headers are included.
find_package(Threads REQUIRED)
find_library(LIBTORRENT_STATIC NAMES libtorrent-rasterbar.a REQUIRED)
set(LIBTORRENT_DEFS BOOST_ASIO_NO_DEPRECATED BOOST_SYSTEM_USE_UTF8 BOOST_ASIO_ENABLE_CANCELIO TORRENT_ABI_VERSION=2
    TORRENT_USE_OPENSSL TORRENT_USE_LIBCRYPTO TORRENT_SSL_PEERS OPENSSL_NO_SSL2 OPENSSL_NO_SSL3 OPENSSL_NO_TLS1
    OPENSSL_NO_TLS1_1 OPENSSL_NO_DTLS1)
set_source_files_properties(src/app/BuiltinTorrents.cpp PROPERTIES COMPILE_DEFINITIONS "${LIBTORRENT_DEFS}")
# MSYS2's libtorrent is built with WebTorrent, which needs libdatachannel (and its libjuice and usrsctp): the same
# package ships them as static libraries.
find_library(DATACHANNEL_STATIC NAMES libdatachannel-static.a REQUIRED)
find_library(JUICE_STATIC NAMES libjuice-static.a REQUIRED)
find_library(USRSCTP_STATIC NAMES libusrsctp.a REQUIRED)
target_link_libraries(app PRIVATE ${LIBTORRENT_STATIC} ${DATACHANNEL_STATIC} ${JUICE_STATIC} ${USRSCTP_STATIC} ssl crypto Threads::Threads)
if(WIN32)
    target_link_libraries(app PRIVATE mswsock iphlpapi)
endif()
# SSH and SFTP (libssh2, with OpenSSL's libcrypto) for the Server, Transfer and Console pages; libvterm for the
# Console's terminal. In the static build the linker takes their .a files.
target_link_libraries(app PRIVATE vterm ssh2 crypto)
if(WIN32)
    target_link_libraries(app PRIVATE ws2_32 crypt32 bcrypt)
endif()

if(STATIC_BUILD)
    # Only the image plugins the app uses: SVG for icons and style-sheet images, JPEG for video thumbnails.
    qt_import_plugins(app
        INCLUDE_BY_TYPE imageformats Qt6::QSvgPlugin Qt6::QJpegPlugin
        INCLUDE_BY_TYPE iconengines Qt6::QSvgIconPlugin
        INCLUDE_BY_TYPE sqldrivers Qt6::QSQLiteDriverPlugin)   # the IMDb title list (only SQLite: lessons-freereader 6.1)
    if(WIN32)
        # The normal Windows display plugin, plus "offscreen" for invisible tests (QT_QPA_PLATFORM=offscreen).
        qt_import_plugins(app INCLUDE_BY_TYPE platforms Qt6::QWindowsIntegrationPlugin Qt6::QOffscreenIntegrationPlugin)
        # HTTPS through Windows' own TLS (Schannel): no OpenSSL to ship.
        qt_import_plugins(app INCLUDE_BY_TYPE tls Qt6::QSchannelBackendPlugin EXCLUDE_BY_TYPE networkinformation)
    endif()
endif()

qt_add_resources(app resources PREFIX "/" BASE resources FILES
    resources/check.svg resources/check_dark.svg resources/icon.svg
    resources/down_light.svg resources/down_dark.svg resources/up_light.svg resources/up_dark.svg)

if(WIN32)
    target_compile_definitions(app PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(app PRIVATE advapi32)   # Credential Manager (the Jellyfin API key)
    if(MINGW)
        # No compiler runtime DLLs next to the exe; strip debug symbols from release builds.
        target_link_options(app PRIVATE -static-libgcc -static-libstdc++ $<$<CONFIG:Release>:-s>)
    endif()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(app PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

install(TARGETS app RUNTIME DESTINATION bin)
