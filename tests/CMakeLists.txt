pkg_check_modules(KOBOLD_TEST_PNG REQUIRED IMPORTED_TARGET libpng)

# Each file is one test program; the libraries it tests follow the name.
function(kobold_add_test name)
    add_executable(${name} ${name}.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE ${ARGN} kobold-warnings)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

kobold_add_test(basetest kobold-core PkgConfig::KOBOLD_TEST_PNG)

foreach(name IN ITEMS
    browsingtest
    comicconvertertest
    convertertest
    deviceidentitytest
    devicelocatortest
    filenamingtest
    kobobookstest
    koboconftest
    kobodatabasetest
    kobostoragetest
    koboregistrytest
    komgabooktest
    komgabrowsingtest
    komgaclienttest
    manifesttest
    metadatalookuptest
    parentaltest
    progresscalculatortest
    progresssynctest
    selectionresolvertest
    selectionstoretest
    settingstest
    shelfscannertest
    syncexecutortest
    syncplannertest
    thumbnailcachetest
    volumerangetest
)
    kobold_add_test(${name} kobold-core)
endforeach()
kobold_add_test(shelfeditstest kobold-core PkgConfig::KOBOLD_TEST_PNG)
kobold_add_test(shelfmetadatatest kobold-core PkgConfig::KOBOLD_TEST_PNG)

# Empty when kepubify is not installed: the real conversion test is then skipped.
if(Kepubify_FOUND)
    set(KOBOLD_TEST_KEPUBIFY "${Kepubify_EXECUTABLE}")
endif()
target_compile_definitions(convertertest PRIVATE
    KOBOLD_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    KOBOLD_KEPUBIFY_EXECUTABLE="${KOBOLD_TEST_KEPUBIFY}"
)

foreach(name IN ITEMS installhinttest kobomountertest kobosyncrunnertest parentallocktest syncrunnertest)
    kobold_add_test(${name} kobold-services)
endforeach()

kobold_add_test(appcontrollertest kobold-app)
kobold_add_test(koboldapptest kobold-app PkgConfig::KOBOLD_TEST_PNG)

# The window itself, on a virtual display. It has no session bus: neither the keyring nor the desktop's
# settings can be reached. Each test program starts its own display, from a number of its own.
find_program(XVFB_RUN xvfb-run)
add_executable(interfacetest interfacetest.cpp)
target_include_directories(interfacetest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(interfacetest PRIVATE kobold-gui-core kobold-gui-resources PkgConfig::KOBOLD_TEST_PNG kobold-warnings)
if(XVFB_RUN)
    set(display 100)
    foreach(tests IN ITEMS
        "tellsThatNoKeyIsSet letsEverythingGo followsAndChecks coversComeOnceKomgaAnswers searches"
        "syncs choosesAmongSeveralKobos tellsThatASyncFailed asksBeforeClosingDuringASync"
        "hidesAdultContent changesTheSettings opensEveryPage"
        "fitsANarrowWindow editsAShelf changesTheBooksOfAKobo"
    )
        separate_arguments(names UNIX_COMMAND "${tests}")
        list(GET names 0 first)
        add_test(NAME interfacetest-${first}
            COMMAND ${XVFB_RUN} -a -n ${display} -s "-screen 0 1280x1024x24" $<TARGET_FILE:interfacetest> ${names})
        list(APPEND KOBOLD_INTERFACE_TESTS interfacetest-${first})
        math(EXPR display "${display} + 10")
    endforeach()
else()
    message(WARNING "xvfb-run was not found: the window of the application is not tested")
endif()

add_executable(commandlinetest commandlinetest.cpp ${PROJECT_SOURCE_DIR}/src/cli/commandline.cpp)
target_include_directories(commandlinetest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src/cli)
target_link_libraries(commandlinetest PRIVATE kobold-services kobold-warnings)
add_test(NAME commandlinetest COMMAND commandlinetest)

foreach(name IN ITEMS parentalcli localfilescli shelfcli kobobookscli kobosynccli)
    add_test(NAME ${name} COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/${name}.sh $<TARGET_FILE:kobold>)
endforeach()

# Tests check English messages, whatever the language of the machine (SPEC-I18N.md §6).
get_property(kobold_tests DIRECTORY PROPERTY TESTS)
set_tests_properties(${kobold_tests} PROPERTIES ENVIRONMENT_MODIFICATION "LANGUAGE=set:en")

if(KOBOLD_INTERFACE_TESTS)
    set_tests_properties(${KOBOLD_INTERFACE_TESTS} PROPERTIES ENVIRONMENT
        "DBUS_SESSION_BUS_ADDRESS=disabled:;GDK_BACKEND=x11;GSK_RENDERER=cairo;GTK_A11Y=none;GSETTINGS_BACKEND=memory;ADW_DISABLE_PORTAL=1")
endif()

add_test(NAME getkobold COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/getkobold.sh ${PROJECT_SOURCE_DIR}/scripts/get-kobold.sh)
set_tests_properties(getkobold PROPERTIES SKIP_RETURN_CODE 77)

# Translations (SPEC-I18N.md §7): complete French catalog, CLI in both languages.
add_test(NAME translations-complete COMMAND ${PROJECT_SOURCE_DIR}/scripts/update-translations.sh --check)
add_test(NAME translations-cli-fr COMMAND kobold --help)
# LANGUAGE is ignored under the C locale: it goes on top of the first other one of the system.
execute_process(COMMAND locale -a OUTPUT_VARIABLE KOBOLD_LOCALES ERROR_QUIET)
string(REGEX MATCH "[a-z][a-z]_[A-Z][A-Z]\\.(utf8|UTF-8)" KOBOLD_TEST_LOCALE "${KOBOLD_LOCALES}")
if(NOT KOBOLD_TEST_LOCALE)
    set(KOBOLD_TEST_LOCALE en_US.UTF-8)
endif()
set_tests_properties(translations-cli-fr PROPERTIES
    ENVIRONMENT "LANGUAGE=fr;LANG=${KOBOLD_TEST_LOCALE};LC_ALL="
    PASS_REGULAR_EXPRESSION "Commandes"
    FAIL_REGULAR_EXPRESSION "Commands:")
add_test(NAME translations-cli-en COMMAND kobold --help)
set_tests_properties(translations-cli-en PROPERTIES
    ENVIRONMENT "LANGUAGE=en;LANG=${KOBOLD_TEST_LOCALE};LC_ALL="
    PASS_REGULAR_EXPRESSION "Commands:")
# The author and the license, without the email address of the author (SPEC-ABOUT.md §5).
add_test(NAME cli-author COMMAND kobold --author)
set_tests_properties(cli-author PROPERTIES
    ENVIRONMENT "LANGUAGE=en"
    PASS_REGULAR_EXPRESSION "written by:\n    Jonathan St-Michel\n.*Kodara-me/kobold/issues"
    FAIL_REGULAR_EXPRESSION "@")
add_test(NAME cli-license COMMAND kobold --license)
set_tests_properties(cli-license PROPERTIES
    ENVIRONMENT "LANGUAGE=en"
    PASS_REGULAR_EXPRESSION "MIT License.*Permission is hereby granted")
add_test(NAME translations-cli-fallback COMMAND kobold --help)
set_tests_properties(translations-cli-fallback PROPERTIES
    ENVIRONMENT "LANGUAGE=de;LANG=de_DE.UTF-8"
    PASS_REGULAR_EXPRESSION "Commands:")

# No test ever reads or writes the system keychain: keys live in memory (SPEC-INSTALL.md §8).
get_property(KOBOLD_ALL_TESTS DIRECTORY PROPERTY TESTS)
set_property(TEST ${KOBOLD_ALL_TESTS} APPEND PROPERTY ENVIRONMENT "KOBOLD_KEYCHAIN=memory")

# What `kobold` does, compared with version 0.2.0 on a fake Komga server, fake Kobos and a keyring in
# memory on a private session bus. The tool needs dbus-daemon and the Python modules dbus and gi.
find_package(Python3 COMPONENTS Interpreter)
find_program(DBUS_DAEMON_EXECUTABLE dbus-daemon)
if(Python3_FOUND AND DBUS_DAEMON_EXECUTABLE)
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import dbus, gi" RESULT_VARIABLE KOBOLD_NO_PYTHON_DBUS ERROR_QUIET)
    if(KOBOLD_NO_PYTHON_DBUS)
        message(WARNING "The behavior test is skipped: the Python modules dbus and gi are not installed.")
    else()
        add_test(NAME behavior COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/behavior/behavior.py $<TARGET_FILE:kobold>)
    endif()
endif()

# Takes the screenshots of the README with demo data (scripts/demo/screenshots.sh).
add_executable(kobold-gui-screenshots guiscreenshots.cpp)
target_link_libraries(kobold-gui-screenshots PRIVATE kobold-gui-core kobold-gui-resources kobold-warnings)
