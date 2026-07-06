cmake_minimum_required(VERSION 3.10)
project(SecureFaceAuth)

# Стандарт C++17
set(CMAKE_CXX_STANDARD 17)

# Поиск библиотеки OpenCV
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

# Создание исполняемого файла
add_executable(FaceAuthApp ${SOURCES})

# Привязка OpenCV к приложению
target_link_libraries(FaceAuthApp ${OpenCV_LIBS})