#pragma once
#include <opencv2/opencv.hpp>
#include <string>
#include "CameraManager.h"
#include "FaceDetector.h"
#include "FaceRecognizer.h"
#include "AntiSpoofing.h"
#include "UserDatabase.h"
#include "DoorController.h"

// Структура для передачи конфигурационных параметров.
// Группировка настроек предотвращает создание перегруженных конструкторов с большим количеством аргументов.
struct AppSettings {
    int prepareTimeMs;              // Время (в миллисекундах) на подготовку пользователя перед сканированием.
    int scanFrames;                 // Количество кадров, необходимых для принятия решения (длительность сканирования).
    float spoofThreshold;           // Минимально допустимая вероятность "живого лица" для прохождения проверки.
    float recognitionThreshold;     // Минимальный коэффициент косинусного сходства векторов для идентификации.
    float livenessRatioThreshold;   // Процент успешно пройденных кадров антиспуфинга от общего числа scanFrames.
    int autoScanDelayMs;            // Задержка удержания зрительного контакта для автозапуска сканирования.
    std::string adminPassword;      // Хэш пароля администратора.

    double focusThreshold;          // Допустимая дисперсия оператора Лапласа (замыленность).
    float faceRatioMin;             // Минимальная относительная ширина лица.
    float faceRatioMax;             // Максимальная относительная ширина лица.
    int recognitionRate;            // Делитель частоты вызовов SFace.
    int aiSkipRate;                 // Делитель частоты работы детектора YuNet в простое.
    float fasScaleSmall;            // Коэффициент обрезки x1 (Кожа).
    float fasScaleMedium;              // Коэффициент обрезки x2 (Ближний фон).
    float fasScaleLarge;            // Коэффициент обрезки x3 (Глубокий контекст).

    int pinLength;                  // Длина PIN-кода
    bool debugMode;                 // Флаг отображения отладочной информации на экране
};

// Главный контроллер процесса биометрической авторизации и регистрации.
// Обеспечивает последовательное взаимодействие нейросетей, камеры, базы данных и аппаратного реле.
class AuthManager {
public:
    // Конструктор инициализирует ссылки на все внешние модули системы.
    AuthManager(FaceDetector& det, FaceRecognizer& rec, AntiSpoofing& spoof,
        UserDatabase& db, DoorController& door, const AppSettings& settings);

    // Метод обработки запроса на вход.
    // Запускает сканирование, верифицирует лицо, запрашивает PIN-код и подает сигнал на открытие двери.
    void processEntryRequest(CameraManager& cam);

    // Метод регистрации нового пользователя.
    // Собирает биометрию, усредняет вектор признаков и сохраняет запись в XML-базу.
    void processRegistrationRequest(CameraManager& cam);

private:
    // Использование ссылок (&) вместо полноценных объектов предотвращает 
    // копирование загруженных моделей нейросетей в оперативной памяти.
    FaceDetector& det_;
    FaceRecognizer& rec_;
    AntiSpoofing& spoof_;
    UserDatabase& db_;
    DoorController& door_;
    const AppSettings& settings_;

    // Вспомогательный метод подготовки изображения для модуля AntiSpoofing.
    // Извлекает область лица из кадра с дополнительным захватом фона на основе коэффициента scale.
    cv::Mat getFASBox(const cv::Mat& frame, cv::Rect face, float scale);

    // Логика консольного взаимодействия для назначения или генерации случайного PIN-кода.
    std::string handleUserPinSetup(const std::string& name);

    // Вспомогательный метод оценки оптической резкости.
    // Изолирует математику вычисления дисперсии Лапласиана от основной логики.
    double calculateFocusScore(const cv::Mat& faceROI);
};