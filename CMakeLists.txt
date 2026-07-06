cmake_minimum_required(VERSION 3.10)
project(SecureFaceAuth)

# Включаем стандарт C++17
set(CMAKE_CXX_STANDARD 17)

# Ищем библиотеку OpenCV
find_package(OpenCV REQUIRED)

# Список всех твоих исходников
set(SOURCES
    main.cpp
    AdminMenu.cpp
    AntiSpoofing.cpp
    AppCore.cpp
    AuthManager.cpp
    CameraManager.cpp
    DoorController.cpp
    FaceDetector.cpp
    FaceRecognizer.cpp
    Logger.cpp
    ProjectSettings.cpp
    UI.cpp
    UserDatabase.cpp
)

# Создаем исполняемый файл
add_executable(FaceAuthApp ${SOURCES})

# Привязываем OpenCV к нашему приложению
target_link_libraries(FaceAuthApp ${OpenCV_LIBS})