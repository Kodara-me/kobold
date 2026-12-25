# Orchestration shared by the command line and the application (SPEC-APP.md §3).
add_library(kobold-services STATIC
    bookformat.cpp
    bookformat.h
    comicsetup.cpp
    comicsetup.h
    diagnosticsrunner.cpp
    diagnosticsrunner.h
    exitcode.h
    installhint.cpp
    installhint.h
    kobomounter.cpp
    kobomounter.h
    kobosyncrunner.cpp
    kobosyncrunner.h
    kobotarget.cpp
    kobotarget.h
    komgasession.cpp
    komgasession.h
    parentalfilter.cpp
    parentalfilter.h
    parentallock.cpp
    parentallock.h
    progressrunner.cpp
    progressrunner.h
    runner.h
    syncrunner.cpp
    syncrunner.h
)
target_include_directories(kobold-services PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kobold-services
    PUBLIC kobold-core
    PRIVATE kobold-warnings)
