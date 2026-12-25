pkg_check_modules(KOBOLD_APP REQUIRED IMPORTED_TARGET gio-2.0>=2.80)

# What the application does, without its interface: the controllers in C++, and the C interface over them.
add_library(kobold-app STATIC
    appcontroller.cpp
    kobobookscontroller.cpp
    kobold-app.cpp
    shelfeditcontroller.cpp
)
target_include_directories(kobold-app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kobold-app PUBLIC kobold-services PkgConfig::KOBOLD_APP PRIVATE kobold-warnings)
target_compile_definitions(kobold-app PRIVATE
    KOBOLD_INSTALLED_ICONS="${CMAKE_INSTALL_FULL_DATADIR}/kobold/icons"
    KOBOLD_SOURCE_ICONS="${PROJECT_SOURCE_DIR}/data/icons")
