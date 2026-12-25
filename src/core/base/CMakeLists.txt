# What the C++ standard library does not have: text, translations, files, settings, JSON, HTTP,
# processes and the event loop.
find_package(Boost 1.86 REQUIRED COMPONENTS filesystem process)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(KOBOLD_BASE REQUIRED IMPORTED_TARGET glib-2.0>=2.80 libcurl>=8.5 sqlite3 libarchive>=3.7 libxml-2.0>=2.12
    libpng>=1.6 libjpeg>=2 libwebp>=1.2)

add_library(kobold-base STATIC
    archive.cpp archive.h
    checksum.cpp checksum.h
    configfile.cpp configfile.h
    containers.h
    database.cpp database.h
    datetime.cpp datetime.h
    eventloop.cpp eventloop.h
    files.cpp files.h
    httpclient.cpp httpclient.h
    i18n.cpp i18n.h
    image.cpp image.h
    json.cpp json.h
    logging.cpp logging.h
    processrunner.cpp processrunner.h
    text.cpp text.h
    url.cpp url.h
    xml.cpp xml.h
)
target_include_directories(kobold-base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(kobold-base
    PUBLIC Boost::headers Boost::filesystem Boost::process nlohmann_json::nlohmann_json Threads::Threads
    PRIVATE PkgConfig::KOBOLD_BASE kobold-warnings)
target_compile_definitions(kobold-base PRIVATE
    KOBOLD_BUILD_DIR="${PROJECT_BINARY_DIR}"
    KOBOLD_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
