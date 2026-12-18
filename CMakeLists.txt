cmake_minimum_required(VERSION 3.20)

project(encrypt-ui-gtk VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(RESOURCE_XML ${CMAKE_CURRENT_SOURCE_DIR}/resources/encrypt-ui.gresource.xml)
set(RESOURCE_C ${CMAKE_CURRENT_BINARY_DIR}/encrypt-ui-resources.c)

add_custom_command(
    OUTPUT ${RESOURCE_C}
    COMMAND ${GLIB_COMPILE_RESOURCES} ${RESOURCE_XML}
            --sourcedir=${CMAKE_CURRENT_SOURCE_DIR}/resources
            --c-name=anymous_files
            --generate-source
            --target=${RESOURCE_C}
    DEPENDS ${RESOURCE_XML}
    VERBATIM
)

add_executable(encrypt-ui
    src/main.cpp
    src/app.cpp
    ${RESOURCE_C}
)

target_include_directories(encrypt-ui PRIVATE src ${GTK3_INCLUDE_DIRS})
target_link_libraries(encrypt-ui PRIVATE ${GTK3_LIBRARIES})
target_compile_options(encrypt-ui PRIVATE ${GTK3_CFLAGS_OTHER} -Wall -Wextra)

install(TARGETS encrypt-ui RUNTIME DESTINATION bin)
install(FILES data/org.anymous.files.desktop DESTINATION share/applications)
install(FILES data/org.anymous.files.policy DESTINATION share/polkit-1/actions)
install(FILES assets/encrypt-ui.svg DESTINATION share/icons/hicolor/scalable/apps)
