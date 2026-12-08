cmake_minimum_required(VERSION 3.16)
project(archero2_bot CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(A2BOT_OCR "Build with text recognition (ocr-cpp, needs OpenCV 5)" ON)

find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)

add_executable(a2bot
    src/main.cpp
    src/Config.cpp
    src/Log.cpp
    src/Adb.cpp
    src/Vision.cpp
    src/Bot.cpp
    src/TaskScript.cpp
    src/ChapterRunner.cpp
    src/SelfTest.cpp
)

target_include_directories(a2bot PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(a2bot PRIVATE ${OpenCV_LIBS})

if(A2BOT_OCR)
    if(OpenCV_VERSION VERSION_LESS 5.0)
        message(FATAL_ERROR "OCR needs OpenCV 5 (found ${OpenCV_VERSION}). "
                            "Install OpenCV 5 or configure with -DA2BOT_OCR=OFF.")
    endif()
    # ocr-cpp: a local copy (external/ocr-cpp, or ../ocr-cpp next to this folder) if there
    # is one, otherwise it is downloaded from GitHub (needs git).
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/ocr-cpp/CMakeLists.txt")
        set(_ocr_default "${CMAKE_CURRENT_SOURCE_DIR}/external/ocr-cpp")
    else()
        set(_ocr_default "${CMAKE_CURRENT_SOURCE_DIR}/../ocr-cpp")
    endif()
    set(OCRCPP_DIR "${_ocr_default}" CACHE PATH "ocr-cpp source folder")
    if(EXISTS "${OCRCPP_DIR}/CMakeLists.txt")
        add_subdirectory("${OCRCPP_DIR}" "${CMAKE_BINARY_DIR}/ocr-cpp")
    else()
        include(FetchContent)
        FetchContent_Declare(ocrcpp
            GIT_REPOSITORY https://github.com/antonis-selinis/ocr-cpp.git
            GIT_TAG main
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(ocrcpp)
    endif()
    target_link_libraries(a2bot PRIVATE ocrcpp::ocrcpp)
    target_compile_definitions(a2bot PRIVATE A2BOT_WITH_OCR)
    # The bot runs from this folder and loads the models from ./ocr_models (bot.ini: ocr_models).
    file(COPY "${OCRCPP_MODELS_DIR}/" DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/ocr_models")
endif()
