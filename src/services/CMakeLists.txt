# Orchestration shared by the CLI and the application (SPEC-APP.md §3).
add_library(kobold-services STATIC
    aboutdata.cpp
    bookformat.cpp
    comicsetup.cpp
    diagnosticsrunner.cpp
    kobomounter.cpp
    kobosyncrunner.cpp
    kobotarget.cpp
    komgasession.cpp
    parentalfilter.cpp
    parentallock.cpp
    progressrunner.cpp
    runner.h
    syncrunner.cpp
    translations.cpp
)

target_include_directories(kobold-services
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(kobold-services
    PUBLIC
        kobold-core
)
if(KOBOLD_USE_KDE)
    target_link_libraries(kobold-services PUBLIC KF6::CoreAddons KF6::I18n)
else()
    # Without ki18n the gettext catalogs are embedded and read by translations.cpp.
    file(GLOB KOBOLD_PO_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/po/*/kobold.po)
    set(KOBOLD_PO_RESOURCES)
    foreach(po ${KOBOLD_PO_FILES})
        get_filename_component(language "${po}" DIRECTORY)
        get_filename_component(language "${language}" NAME)
        set_source_files_properties(${po} PROPERTIES QT_RESOURCE_ALIAS ${language}/kobold.po)
        list(APPEND KOBOLD_PO_RESOURCES ${po})
    endforeach()
    qt_add_resources(kobold-services kobold_po PREFIX /kobold/po FILES ${KOBOLD_PO_RESOURCES})
    target_compile_definitions(kobold-services PRIVATE KOBOLD_COMPAT_I18N)
endif()

# The build tree, where useBuildTreeTranslations() looks for compiled catalogs.
target_compile_definitions(kobold-services PRIVATE KOBOLD_BUILD_DIR="${PROJECT_BINARY_DIR}")
