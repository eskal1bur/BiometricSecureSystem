#pragma once
#include <string>
#include <vector>
#include <opencv2/opencv.hpp> 

// Пространство имен для хранения конфигурации приложения.
// inline позволяет объявить глобальные переменные в заголовочном файле.
// Благодаря этому любой модуль программы может легко прочитать нужную настройку, 
// а компилятор при сборке не выдаст ошибку о дублировании переменных.
namespace ProjectSettings {

    // Время (в миллисекундах), предоставляемое пользователю для позиционирования лица перед началом сканирования.
    inline int PREPARE_TIME_MS;

    // Количество кадров, необходимых для формирования итогового решения авторизации.
    inline int SCAN_FRAMES;

    // Пороговое значение нейросети AntiSpoofing для классификации лица как живого (от 0.0 до 1.0).
    inline float SPOOF_THRESHOLD;

    // Минимальный коэффициент косинусного сходства для подтверждения совпадения биометрических эталонов.
    inline float RECOGNITION_THRESHOLD;

    // Минимально допустимая доля кадров от общего числа (SCAN_FRAMES), успешно прошедших проверку на Liveness.
    inline float LIVENESS_RATIO_THRESHOLD;

    // Длительность непрерывного удержания лица в кадре для автоматического запуска процесса сканирования.
    inline int AUTO_SCAN_DELAY_MS;

    // Криптографический хэш (SHA-256) пароля администратора системы.
    inline std::string ADMIN_PASSWORD;

    inline std::string MODEL_DETECTOR;
    inline std::string MODEL_RECOGNIZER;
    inline std::string MODEL_ANTISPOOF;
    inline std::string DB_PATH;
    inline std::string COM_PORT;

    // Массив строк подключения. Может содержать как системные индексы USB-камер, так и URL-адреса сетевых потоков.
    inline std::vector<std::string> CAMERAS;

    // Минимальное значение дисперсии Лапласиана. Зависит от качества оптики.
    inline double FOCUS_THRESHOLD;

    // Геометрический коридор сканирования. Зависит от физических габаритов помещения. 
    // Представляет собой процентное соотношение от общего размера кадра.
    inline float FACE_RATIO_MIN;
    inline float FACE_RATIO_MAX;

    // Частота вызова SFace.
    inline int RECOGNITION_RATE;

    // Разрешение камеры по ширине (высота вычисляется автоматически)
    inline int CAMERA_RESOLUTION;

    // Время удержания реле для открытия двери (в миллисекундах)
    inline int DOOR_OPEN_DELAY_MS;

    // Частота поиска лиц в режиме простоя (AppCore). Минимизирует процессорное время в режиме простоя.
    inline int AI_SKIP_RATE;

    // Допустимое время отсутствия кадров (в секундах) перед автоматическим переключением камеры.
    inline int CAMERA_TIMEOUT_SEC;

    // Длина PIN-кода для двухфакторной аутентификации.
    inline int PIN_LENGTH;

    // Режим отладки. Если true, на экран выводятся вероятности нейросетей, метрики фокуса и технические рамки.
    // Если false, интерфейс становится минималистичным и понятным конечному пользователю.
    inline bool DEBUG_MODE;

    // Коэффициенты расширения рамок для AntiSpoofing.
    inline float FAS_SCALE_SMALL;
    inline float FAS_SCALE_MEDIUM;
    inline float FAS_SCALE_LARGE;

    // Функция десериализации конфигурационного файла формата JSON.
    bool loadConfig(const std::string& filename = "config/config.json");
}