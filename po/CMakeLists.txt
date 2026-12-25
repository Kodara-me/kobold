# Compiled into <build>/locale and installed into share/locale (SPEC-I18N.md §6).
find_program(MSGFMT_EXECUTABLE msgfmt REQUIRED)

file(GLOB KOBOLD_CATALOGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*/kobold.po)
set(KOBOLD_COMPILED)
foreach(catalog ${KOBOLD_CATALOGS})
    get_filename_component(language ${catalog} DIRECTORY)
    get_filename_component(language ${language} NAME)
    set(folder ${PROJECT_BINARY_DIR}/locale/${language}/LC_MESSAGES)
    file(MAKE_DIRECTORY ${folder})
    add_custom_command(
        OUTPUT ${folder}/kobold.mo
        COMMAND ${MSGFMT_EXECUTABLE} --check-header -o ${folder}/kobold.mo ${catalog}
        DEPENDS ${catalog}
        VERBATIM)
    list(APPEND KOBOLD_COMPILED ${folder}/kobold.mo)
    install(FILES ${folder}/kobold.mo DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${language}/LC_MESSAGES)
endforeach()
add_custom_target(kobold-translations ALL DEPENDS ${KOBOLD_COMPILED})
