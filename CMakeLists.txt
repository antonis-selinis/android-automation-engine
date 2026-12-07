cmake_minimum_required(VERSION 3.16)
project(archero2_bot CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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
)

target_include_directories(a2bot PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(a2bot PRIVATE ${OpenCV_LIBS})
