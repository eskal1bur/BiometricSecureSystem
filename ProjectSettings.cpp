#include "ProjectSettings.h"
#include "json.hpp" 
#include <fstream>
#include <iostream>
#include "Crypto.h"
#include <filesystem>

// Использование ordered_json гарантирует сохранение исходного порядка ключей 
// при записи структуры в файл, предотвращая автоматическую алфавитную сортировку 
// элементов стандартным парсером nlohmann::json.
using ordered_json = nlohmann::ordered_json;
using json = nlohmann::json;

// Алиас для удобства. Необходимо для работы с файловой системой.
namespace fs = std::filesystem;

namespace ProjectSettings {

    bool loadConfig(const std::string& filename) {
        std::ifstream file(filename);

        // Блок генерации конфигурационного файла по умолчанию.
        // Выполняется первично при отсутствии файла на диске.
        if (!file.is_open()) {

            // Вызов std::filesystem::create_directories гарантирует создание целевой подпапки 
            // ("config/"), предотвращая ошибку при попытке 
            // записи файла по физически несуществующему пути в чистой директории.
            fs::path pathObj(filename);
            if (pathObj.has_parent_path() && !fs::exists(pathObj.parent_path())) {
                fs::create_directories(pathObj.parent_path());
            }

            std::cout << "[CONFIG] Файл конфигурации не найден. Создаем стандартный: " << filename << "\n";

            ordered_json j;

            j["PREPARE_TIME_MS"] = 2000;
            j["SCAN_FRAMES"] = 60;

            // Запись дробных чисел без суффикса 'f' типизирует их как 64-битный double.
            // Это предотвращает появление артефактов точности плавающей запятой в JSON-файле 
            // (например, сохраняет "0.55" вместо визуального мусора "0.549999976...").
            j["SPOOF_THRESHOLD"] = 0.80;
            j["RECOGNITION_THRESHOLD"] = 0.60;
            j["LIVENESS_RATIO_THRESHOLD"] = 0.80;
            j["AUTO_SCAN_DELAY_MS"] = 2000;

            // Эталонный хэш для пароля "admin" по умолчанию.
            j["ADMIN_PASSWORD"] = "8c6976e5b5410415bde908bd4dee15dfb167a9c873fc4bb8a81f6f2ab448a918";

            j["MODEL_DETECTOR"] = "models/face_detection_yunet.onnx";
            j["MODEL_RECOGNIZER"] = "models/face_recognition_sface.onnx";
            j["MODEL_ANTISPOOF"] = "models/MiniFASNetV2.onnx";
            j["DB_PATH"] = "data/users.xml";

            j["COM_PORT"] = "\\\\.\\COM8";

            // Архитектурно установленный порядок инициализации источников видеосигнала.
            // 0 - Локальная камера.
            j["CAMERAS"] = {
                "0",
                "http://admin:password@192.168.7.171/video/mjpg.cgi",
                "rtsp://login:password@192.168.7.204/stream1"
            };

            // Динамическая калибровка оптики и геометрии
            j["FOCUS_THRESHOLD"] = 20.0;     // Базовый порог резкости для стандартной веб-камеры
            j["FACE_RATIO_MIN"] = 0.20;      // Отсечение лиц на заднем фоне (дальше ~1.5 метров)
            j["FACE_RATIO_MAX"] = 0.35;      // Запрет сканирования вплотную (потеря контекста)

            // Профилирование производительности CPU
            j["RECOGNITION_RATE"] = 5;       // Извлечение 128D вектора через SFace каждый 5-й кадр
            j["CAMERA_RESOLUTION"] = 480;    // Разрешение камеры
            j["DOOR_OPEN_DELAY_MS"] = 2000;  // Продолжительность открытости замка
            j["AI_SKIP_RATE"] = 5;           // Анализ каждого 5-го кадра в режиме ожидания

            // Масштабирование контекста 
            j["FAS_SCALE_SMALL"] = 1.5;      // Анализ текстуры кожи
            j["FAS_SCALE_MEDIUM"] = 2.7;     // Анализ ближнего фона (края маски)
            j["FAS_SCALE_LARGE"] = 3.5;      // Анализ глубокого контекста (рамки телефона)

            j["CAMERA_TIMEOUT_SEC"] = 15;    // 15 секунд на переподключение
            j["PIN_LENGTH"] = 5;             // Стандартный 5-значный пин-код
            j["DEBUG_MODE"] = true;          // По умолчанию отладка для тестов


            // Сериализация JSON-объекта в файл с применением форматирования (отступ 4 пробела).
            std::ofstream outFile(filename);
            outFile << j.dump(4);
            outFile.close();

            // Повторное открытие созданного файла для передачи дескриптора в блок чтения.
            file.open(filename);
        }

        try {
            json j;
            file >> j;

            PREPARE_TIME_MS = j.value("PREPARE_TIME_MS", 2000);
            SCAN_FRAMES = j.value("SCAN_FRAMES", 60);

            // Чтение параметров с использованием значений по умолчанию.
            // Защищает приложение от сбоев при добавлении новых ключей в будущих версиях, если пользователь использует старый файл конфигурации.
            // Метод j.value() является шаблонным. Передавая 0.65f (с суффиксом 'f'), жестко задается тип аргумента как float. 
            // Библиотека JSON берет считанный из файла double, автоматически преобразует его во float и возвращает.
            SPOOF_THRESHOLD = j.value("SPOOF_THRESHOLD", 0.85f);
            RECOGNITION_THRESHOLD = j.value("RECOGNITION_THRESHOLD", 0.60f);
            LIVENESS_RATIO_THRESHOLD = j.value("LIVENESS_RATIO_THRESHOLD", 0.85f);
            AUTO_SCAN_DELAY_MS = j.value("AUTO_SCAN_DELAY_MS", 2000);

            std::string rawPass = j.value("ADMIN_PASSWORD", "8c6976e5b5410415bde908bd4dee15dfb167a9c873fc4bb8a81f6f2ab448a918");

            // Проверка формата строки пароля. 
            // Алгоритм SHA-256 возвращает ровно 64 символа, состоящих исключительно из шестнадцатеричных цифр.
            bool isAlreadyHash = (rawPass.length() == 64 &&
                std::all_of(rawPass.begin(), rawPass.end(), [](unsigned char c) { return std::isxdigit(c); }));

            // Механизм защиты учетных данных.
            // Если администратор указал в JSON пароль открытым текстом, система выполняет его хэширование 
            // в оперативной памяти и инициирует перезапись файла, скрывая оригинал.
            if (isAlreadyHash) {
                ADMIN_PASSWORD = rawPass;
            }
            else {
                ADMIN_PASSWORD = Crypto::hashSHA256(rawPass);

                j["ADMIN_PASSWORD"] = ADMIN_PASSWORD;
                std::ofstream updateFile(filename);
                if (updateFile.is_open()) {
                    updateFile << j.dump(4);
                    updateFile.close();
                    std::cout << "[БЕЗОПАСНОСТЬ] Новый пароль обнаружен и зашифрован в config.json\n";
                }
            }

            MODEL_DETECTOR = j.value("MODEL_DETECTOR", "models/face_detection_yunet.onnx");
            MODEL_RECOGNIZER = j.value("MODEL_RECOGNIZER", "models/face_recognition_sface.onnx");
            MODEL_ANTISPOOF = j.value("MODEL_ANTISPOOF", "models/MiniFASNetV2.onnx");
            DB_PATH = j.value("DB_PATH", "data/users.xml");
            COM_PORT = j.value("COM_PORT", "\\\\.\\COM8");
            CAMERAS = j.value("CAMERAS", std::vector<std::string>{
                "0",
                "http://admin:password@192.168.7.171/video/mjpg.cgi",
                "rtsp://login:password@192.168.7.204/stream1"
            });

            FOCUS_THRESHOLD = j.value("FOCUS_THRESHOLD", 20.0);
            FACE_RATIO_MIN = j.value("FACE_RATIO_MIN", 0.20f);
            FACE_RATIO_MAX = j.value("FACE_RATIO_MAX", 0.35f);
            RECOGNITION_RATE = j.value("RECOGNITION_RATE", 5);
            CAMERA_RESOLUTION = j.value("CAMERA_RESOLUTION", 480);    // Разрешение камеры
            DOOR_OPEN_DELAY_MS = j.value("DOOR_OPEN_DELAY_MS", 2000);  // Продолжительность открытости замка
            AI_SKIP_RATE = j.value("AI_SKIP_RATE", 5);
            FAS_SCALE_SMALL = j.value("FAS_SCALE_SMALL", 1.5f);
            FAS_SCALE_MEDIUM = j.value("FAS_SCALE_MEDIUM", 2.7f);
            FAS_SCALE_LARGE = j.value("FAS_SCALE_LARGE", 3.5f);
            CAMERA_TIMEOUT_SEC = j.value("CAMERA_TIMEOUT_SEC", 15);
            PIN_LENGTH = j.value("PIN_LENGTH", 5);
            DEBUG_MODE = j.value("DEBUG_MODE", true);

            std::cout << "[CONFIG] Настройки успешно загружены из " << filename << "\n";
            return true;
        }
        catch (const std::exception& e) {
            std::cerr << "[CONFIG] Ошибка чтения JSON: " << e.what() << "\n";
            return false;
        }
    }
}