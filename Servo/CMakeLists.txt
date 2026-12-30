cmake_minimum_required(VERSION 3.21)
project(ServoControlSystem VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg SerialPort)

set(PROJECT_SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/widgets/CommonWidgets.cpp
    src/widgets/CommonWidgets.h
    src/serial/SerialLink.cpp
    src/serial/SerialLink.h
    src/protocol/ServoProtocol.cpp
    src/protocol/ServoProtocol.h
    src/chart/ChannelSeries.cpp
    src/chart/ChannelSeries.h
    src/log/TestDataLogger.cpp
    src/log/TestDataLogger.h
    src/dialogs/SerialConfigDialog.cpp
    src/dialogs/SerialConfigDialog.h
    src/pages/CommandPage.cpp
    src/pages/CommandPage.h
    src/pages/AutoTestPage.cpp
    src/pages/AutoTestPage.h
    src/pages/ParameterPage.cpp
    src/pages/ParameterPage.h
    src/pages/ReplayPage.cpp
    src/pages/ReplayPage.h
    src/panels/MonitorPanel.cpp
    src/panels/MonitorPanel.h
    resources/resources.qrc
    app.rc
)

qt_add_executable(ServoControlSystem WIN32 ${PROJECT_SOURCES})

target_include_directories(ServoControlSystem PRIVATE src)

target_link_libraries(ServoControlSystem PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::SerialPort
)
