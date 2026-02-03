cmake_minimum_required(VERSION 3.16)

set(PROJECT_NAME kern)

project(${PROJECT_NAME} C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

#add_compile_options(-Wall -Wextra -Werror)

include(CTest)
enable_testing()

file(GLOB MODULE_DIRS CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/src/*
)

set(PROJECT_LIBS "")

foreach(MODULE_PATH ${MODULE_DIRS})
    if (IS_DIRECTORY ${MODULE_PATH})

        get_filename_component(MODULE_NAME ${MODULE_PATH} NAME)

        file(GLOB MODULE_SOURCES CONFIGURE_DEPENDS
                ${MODULE_PATH}/*.c
        )

        if (MODULE_SOURCES)
            add_library(${MODULE_NAME}
                    ${MODULE_SOURCES}
            )

            target_include_directories(${MODULE_NAME}
                    PUBLIC
                    ${CMAKE_SOURCE_DIR}/include
            )

            list(APPEND PROJECT_LIBS ${MODULE_NAME})
        endif()
    endif()
endforeach()


add_executable(kern
        src/main.c
)

target_link_libraries(kern
        PRIVATE
        ${PROJECT_LIBS}
)

add_subdirectory(tests)
