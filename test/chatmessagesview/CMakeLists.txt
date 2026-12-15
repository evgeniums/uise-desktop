CMAKE_MINIMUM_REQUIRED (VERSION 3.16)
PROJECT (chatmessagesview-test LANGUAGES CXX)

SET (HEADERS
)

SET (SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/testhistoryfloor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/testchatsectiondates.cpp
)

INCLUDE (../inc/test.inc.cmake)
