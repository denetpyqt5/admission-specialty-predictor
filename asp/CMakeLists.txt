cmake_minimum_required(VERSION 3.16)

project(asp VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Путь к Qt каждый задаёт в своём окружении/IDE (CMAKE_PREFIX_PATH или Qt6_DIR).
# Если переменная окружения CMAKE_PREFIX_PATH задана, подхватим её автоматически:
if(NOT DEFINED CMAKE_PREFIX_PATH AND DEFINED ENV{CMAKE_PREFIX_PATH})
    set(CMAKE_PREFIX_PATH "$ENV{CMAKE_PREFIX_PATH}")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Quick Network Sql)

qt_standard_project_setup(REQUIRES 6.10)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/importedcontent/CMakeLists.txt")
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/importedcontent")
endif()

qt_add_executable(appasp
    main.cpp
)

qt_add_qml_module(appasp
    URI asp
    QML_FILES
        Main.qml
    SOURCES
        applicant.h
        applicant.cpp
        constants.h
        education.h
        admissionmatcher.h
        admissionmatcher.cpp
        irecommendationservice.h
        mockrecommendationservice.h
        mockrecommendationservice.cpp
        sqliterecommendationservice.h
        sqliterecommendationservice.cpp
        profilestorage.h
)

set_target_properties(appasp PROPERTIES
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

target_link_libraries(appasp
    PRIVATE
        Qt6::Core
        Qt6::Quick
        Qt6::Network
        Qt6::Sql
)

install(TARGETS appasp
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

add_executable(parser
    parser.cpp
)

target_link_libraries(parser
    PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Sql
)

if(WIN32)
    get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")

    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET appasp POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}"
                "$<TARGET_FILE:appasp>"
            COMMENT "Deploying Qt dependencies for appasp..."
        )

        add_custom_command(TARGET parser POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                "$<TARGET_FILE:parser>"
            COMMENT "Deploying Qt dependencies for parser..."
        )
    endif()
endif()
