# The Ardoise Widgets application (stage 2 of the Windows port).
set(KOBOLD_ARDOISE_SOURCES main.cpp)
if(WIN32)
    enable_language(RC)
    # The icon of the executable (generated from data/icons/kobold-peek.svg).
    list(APPEND KOBOLD_ARDOISE_SOURCES kobold.rc)
endif()
add_executable(kobold-ardoise WIN32
    ${KOBOLD_ARDOISE_SOURCES}
    mainwindow.cpp
    sidebarpane.cpp
    contentpane.cpp
    kobopane.cpp
    rowdelegate.cpp
    settingsdialog.cpp
    komgapage.cpp
    signindialog.cpp
    diagnosticspage.cpp
    cachepage.cpp
    syncprogressdialog.cpp
    syncresultdialog.cpp
    removaldialog.cpp
    kobospage.cpp
    kobobookswindow.cpp
    parentalpindialog.cpp
    parentalpage.cpp
    appearancepage.cpp
    aboutpage.cpp
    shelvespage.cpp
    shelfeditordialog.cpp
    shelflookupdialog.cpp
    coverloader.cpp
    bookdelegate.cpp
)

target_link_libraries(kobold-ardoise
    PRIVATE
        kobold-app
        Ardoise::Widgets
        Qt6::Widgets
        Qt6::Svg
)

if(MSVC)
    target_compile_options(kobold-ardoise PRIVATE /utf-8)
    # A WIN32 executable still starts from main().
    target_link_options(kobold-ardoise PRIVATE /ENTRY:mainCRTStartup)
endif()
