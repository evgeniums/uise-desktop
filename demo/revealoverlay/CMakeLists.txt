CMAKE_MINIMUM_REQUIRED (VERSION 3.16)

uise_demo(
    NAME revealoverlay-demo
    TITLE "Reveal Overlay"
    DESCRIPTION "Sheet with a protection badge that covers a chat page area while it loads, then reveals the messages with one of several effects: seal, iris, dissolve or curtain."
    SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp
)
