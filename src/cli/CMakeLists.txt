add_executable(kobold
    commandline.cpp
    commandline.h
    configcommand.cpp
    configcommand.h
    console.cpp
    console.h
    devicecommand.cpp
    devicecommand.h
    kobobookscommand.cpp
    kobobookscommand.h
    kobosynccommand.cpp
    kobosynccommand.h
    librarycommand.cpp
    librarycommand.h
    main.cpp
    parentalcommand.cpp
    parentalcommand.h
    removalprompt.cpp
    removalprompt.h
    selectcommand.cpp
    selectcommand.h
    shelfcommand.cpp
    shelfcommand.h
)
target_link_libraries(kobold PRIVATE kobold-services kobold-warnings)
add_dependencies(kobold kobold-translations)
install(TARGETS kobold)
