CMAKE_MINIMUM_REQUIRED (VERSION 3.16)

uise_demo(
    NAME zipperreveal-demo
    TITLE "Zipper Reveal"
    DESCRIPTION "Zipper that opens from the bottom up over a chat page area and reveals the loaded messages, with a protection badge and selectable fabric textures."
    SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp
)
