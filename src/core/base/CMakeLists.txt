# What the C++ standard library does not have: text, translations, files, settings, JSON, HTTP,
# processes and the event loop.
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

find_package(Boost 1.86 REQUIRED COMPONENTS filesystem process)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(KOBOLD_BASE REQUIRED IMPORTED_TARGET glib-2.0>=2.80 libcurl>=8.5)

add_library(kobold-base STATIC
    checksum.cpp checksum.h
    configfile.cpp configfile.h
    datetime.cpp datetime.h
    eventloop.cpp eventloop.h
    files.cpp files.h
    httpclient.cpp httpclient.h
    i18n.cpp i18n.h
    json.cpp json.h
    logging.cpp logging.h
    processrunner.cpp processrunner.h
    text.cpp text.h
    url.cpp url.h
)
target_include_directories(kobold-base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(kobold-base
    PUBLIC Boost::headers Boost::filesystem Boost::process nlohmann_json::nlohmann_json Threads::Threads
    PRIVATE PkgConfig::KOBOLD_BASE)
target_compile_definitions(kobold-base PRIVATE
    KOBOLD_BUILD_DIR="${PROJECT_BINARY_DIR}"
    KOBOLD_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
# KDE's compiler settings turn exceptions off.
target_compile_options(kobold-base PUBLIC -fexceptions)
