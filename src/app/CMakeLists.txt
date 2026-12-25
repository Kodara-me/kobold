# What the application does, without its interface: the controllers in C++.
add_library(kobold-app STATIC
    appcontroller.cpp
    kobobookscontroller.cpp
    shelfeditcontroller.cpp
)
target_include_directories(kobold-app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kobold-app PUBLIC kobold-services PRIVATE kobold-warnings)
