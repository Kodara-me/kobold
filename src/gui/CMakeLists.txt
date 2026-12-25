# The GTK 4 and libadwaita application, in C. It only knows the controllers through src/app/kobold-app.h.
pkg_check_modules(KOBOLD_GUI REQUIRED IMPORTED_TARGET libadwaita-1>=1.8)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(KOBOLD_ICONS ${PROJECT_SOURCE_DIR}/data/icons)
add_custom_command(
    OUTPUT kobold-resources.c
    COMMAND ${GLIB_COMPILE_RESOURCES} --generate-source --sourcedir=${KOBOLD_ICONS}
            --target=kobold-resources.c ${CMAKE_CURRENT_SOURCE_DIR}/kobold.gresource.xml
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/kobold.gresource.xml ${KOBOLD_ICONS}/kobold-peek.svg
    VERBATIM)

# The interface, shared by the program and its test.
add_library(kobold-gui-core STATIC
    kobold-content.c
    kobold-cover.c
    kobold-dialogs.c
    kobold-kobo-books.c
    kobold-library.c
    kobold-list.c
    kobold-kobo-page.c
    kobold-settings.c
    kobold-shelf-editor.c
    kobold-ui.c
    kobold-window.c
)
target_include_directories(kobold-gui-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kobold-gui-core PUBLIC kobold-app PkgConfig::KOBOLD_GUI PRIVATE kobold-warnings)
# GObject callbacks rarely need every parameter.
target_compile_options(kobold-gui-core PRIVATE -Wshadow -Wconversion -Wno-unused-parameter)
target_compile_definitions(kobold-gui-core PRIVATE G_LOG_DOMAIN="kobold")

# Apart from the library: the linker would leave it out.
add_library(kobold-gui-resources OBJECT ${CMAKE_CURRENT_BINARY_DIR}/kobold-resources.c)
target_link_libraries(kobold-gui-resources PRIVATE PkgConfig::KOBOLD_GUI)

add_executable(kobold-gui kobold-gui.c)
target_link_libraries(kobold-gui PRIVATE kobold-gui-core kobold-gui-resources)
target_compile_options(kobold-gui PRIVATE -Wall -Wextra -Wno-unused-parameter)
set_target_properties(kobold-gui PROPERTIES LINKER_LANGUAGE CXX)
install(TARGETS kobold-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
