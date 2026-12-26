cmake_minimum_required(VERSION 3.16)

# Firmware version: version.txt (one line, e.g. 1.0.0). The release workflow checks that the git tag matches.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(campusfleet-rfid-reader)
