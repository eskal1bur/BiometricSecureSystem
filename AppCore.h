#pragma once
#include <memory>
#include "CameraManager.h"
#include "FaceDetector.h"
#include "FaceRecognizer.h"
#include "AntiSpoofing.h"
#include "UserDatabase.h"
#include "DoorController.h"
#include "AuthManager.h"

// Центральный класс приложения, инкапсулирующий всю высокоуровневую логику системы контроля доступа.
// Выступает в роли фасадного паттерна, объединяя управление потоком видео, нейросетевым конвейером,
// пользовательским интерфейсом и взаимодействием с аппаратным обеспечением (реле).
class AppCore {
public:
    AppCore();
    ~AppCore();

    // Метод выполняет полную загрузку и валидацию всех компонентов системы.
    // Возвращает статус готовности к запуску основного цикла обработки видео.
    bool initialize();

    // Блокирующий метод, запускающий бесконечный цикл захвата и анализа кадров.
    // Завершается только по явной команде пользователя (нажатие клавиши выхода).
    void run();

private:
    // Функция предварительной проверки доступности сетевого адреса камеры.
    // Использование встроенных таймаутов OpenCV часто приводит к длительному зависанию 
    // основного потока, если устройство физически обесточено.
    // Пинг позволяет отсеять недоступные адреса за одну секунду.
    bool isCameraOnline(const std::string& camUrl);

    // Метод инициализации подключения к конкретному источнику видео.
    // Содержит логику защиты от зависаний при проблемах с RTSP/HTTP потоками.
    bool switchCamera(int index);

    // Валидация геометрических параметров лица (поворот, наклон, дистанция).
    bool isValidFaceGeometry(const cv::Mat& frame, const FaceInfo& faceInfo) const;

    // Локальная копия конфигурационных параметров для быстрой передачи в зависимые модули.
    AppSettings settings_;

    // Индекс видеопотока из загруженного конфигурационного файла, который обрабатывается в данный момент.
    int currentCamIndex_;

    // Использование умных указателей (std::unique_ptr) гарантирует автоматическое освобождение
    // памяти и закрытие дескрипторов устройств при уничтожении объекта AppCore или при 
    // переназначении указателя на другой объект (например, при переключении камеры).
    std::unique_ptr<CameraManager> cameraPtr_;
    std::unique_ptr<FaceDetector> detector_;
    std::unique_ptr<FaceRecognizer> recognizer_;
    std::unique_ptr<AntiSpoofing> antiSpoof_;
    std::unique_ptr<UserDatabase> userDB_;
    std::unique_ptr<DoorController> door_;
    std::unique_ptr<AuthManager> authManager_;
};