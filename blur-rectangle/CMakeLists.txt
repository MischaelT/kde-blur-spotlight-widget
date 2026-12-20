cmake_minimum_required(VERSION 3.20)

project(blur-rectangle VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

find_package(Qt6 REQUIRED COMPONENTS DBus Widgets)
find_package(KF6 REQUIRED COMPONENTS WindowSystem)
find_package(OpenCV REQUIRED COMPONENTS core imgproc video tracking objdetect dnn)

add_executable(blur-rectangle
    src/main.cpp
    src/blurwindow.cpp
    src/blurwindow.h
    src/blurwindow_constants.h
    src/blurwindow_menu.cpp
    src/blurwindow_tracking.cpp
    src/facepick.cpp
    src/facepick.h
    src/facetracker.cpp
    src/facetracker.h
    src/framesource.cpp
    src/framesource.h
    src/jitterfilter.cpp
    src/jitterfilter.h
    src/matcher.cpp
    src/matcher.h
    src/objecttracker.cpp
    src/objecttracker.h
    src/oneeurofilter.cpp
    src/oneeurofilter.h
    src/tracker.h
    src/wordcycler.cpp
    src/wordcycler.h
)

target_link_libraries(blur-rectangle
    PRIVATE
        Qt6::Widgets
        Qt6::DBus
        KF6::WindowSystem
        ${OpenCV_LIBS}
)

target_include_directories(blur-rectangle SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
# Lets a build that is not installed find the face model in the source tree.
target_compile_definitions(blur-rectangle PRIVATE BLUR_RECTANGLE_MODEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")

enable_testing()
add_executable(matcher-test tests/matcher_test.cpp src/matcher.cpp src/matcher.h)
target_link_libraries(matcher-test PRIVATE ${OpenCV_LIBS})
target_include_directories(matcher-test SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
target_include_directories(matcher-test PRIVATE src)
add_test(NAME matcher COMMAND matcher-test)
add_executable(jitterfilter-test tests/jitterfilter_test.cpp src/jitterfilter.cpp src/jitterfilter.h)
target_link_libraries(jitterfilter-test PRIVATE ${OpenCV_LIBS})
target_include_directories(jitterfilter-test SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
target_include_directories(jitterfilter-test PRIVATE src)
add_test(NAME jitterfilter COMMAND jitterfilter-test)
add_executable(facepick-test tests/facepick_test.cpp src/facepick.cpp src/facepick.h)
target_link_libraries(facepick-test PRIVATE ${OpenCV_LIBS})
target_include_directories(facepick-test SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
target_include_directories(facepick-test PRIVATE src)
add_test(NAME facepick COMMAND facepick-test)
add_executable(oneeurofilter-test tests/oneeurofilter_test.cpp src/oneeurofilter.cpp src/oneeurofilter.h)
target_link_libraries(oneeurofilter-test PRIVATE ${OpenCV_LIBS})
target_include_directories(oneeurofilter-test SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
target_include_directories(oneeurofilter-test PRIVATE src)
add_test(NAME oneeurofilter COMMAND oneeurofilter-test)
add_executable(wordcycler-test tests/wordcycler_test.cpp src/wordcycler.cpp src/wordcycler.h)
target_link_libraries(wordcycler-test PRIVATE Qt6::Widgets)
target_include_directories(wordcycler-test PRIVATE src)
add_test(NAME wordcycler COMMAND wordcycler-test)

install(TARGETS blur-rectangle DESTINATION bin)
install(FILES packaging/org.local.blurrectangle.desktop DESTINATION share/applications)
install(FILES models/face_detection_yunet_2023mar.onnx models/face_detection_yunet.LICENSE DESTINATION share/blur-rectangle)
