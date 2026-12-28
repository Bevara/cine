cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(CINE_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_cine.c
        ${CMAKE_CURRENT_SOURCE_DIR}/cine.c
        ${CMAKE_CURRENT_SOURCE_DIR}/sensor.c
)

SET(CINE_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)

add_filter(cine
        "${CINE_SRC}"
        ""
        []
        ""
        "${CINE_INC}"
        ""
        "1")
