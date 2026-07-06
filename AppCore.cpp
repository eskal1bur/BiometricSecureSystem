#include "AppCore.h"
#include "Logger.h"
#include "UI.h"
#include "ProjectSettings.h"
#include "AdminMenu.h"
#include <regex>
#include <future>

// Конструктор класса. Инициализирует индекс текущей камеры значением -1, что логически на уровне архитектуры означает отсутствие подключенного устройства 
// до явного успешного вызова метода инициализации. Это защищает систему от случайных обращений к неинициализированной памяти.
AppCore::AppCore() : currentCamIndex_(-1) {}

// Деструктор по умолчанию. 
// Компилятор автоматически сгенерирует безопасный код для уничтожения объектов в правильном порядке.
AppCore::~AppCore() {}

bool AppCore::isCameraOnline(const std::string& camUrl) {
    // В OpenCV индексы локальных камер передаются как обычные числа (0, 1, 2).
    // Если строка состоит только из цифр, устройство подключено по USB или шине материнской платы, следовательно, сетевая проверка (пинг) не требуется.
    if (std::all_of(camUrl.begin(), camUrl.end(), ::isdigit)) return true;

    // Регулярное выражение для извлечения IPv4-адреса из сложных ссылок,
    // включающих протоколы, логины, пароли и пути к потокам (например, rtsp://user:pass@192.168.1.10/stream).
    std::regex ipRegex(R"([0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3})");
    std::smatch match;

    if (std::regex_search(camUrl, match, ipRegex)) {
        // Асинхронная проверка доступности IP-камеры.
        // Выполняется кроссплатформенный вызов системной утилиты ping.
#ifdef _WIN32
// Для Windows: 
// -n 1 (отправить один пакет)
// -w 1000 (ограничить ожидание ответа одной секундой, задается в миллисекундах)
// Вывод перенаправляется в nul, чтобы скрыть технический спам из консоли программы.
        std::string cmd = "ping -n 1 -w 1000 " + match.str() + " > nul 2>&1";
#else
// Для Linux (Raspberry Pi): 
// -c 1 (count: отправить один пакет)
// -W 1 (ограничить ожидание одной секундой, задается в секундах)
// Вывод перенаправляется в /dev/null — мусорку Unix-систем.
        std::string cmd = "ping -c 1 -W 1 " + match.str() + " > /dev/null 2>&1";
#endif
        return (system(cmd.c_str()) == 0);
    }
    // Если IP-адрес не найден (например, используется localhost или доменное имя), 
    // ответственность за проверку доступности делегируется библиотеке OpenCV.
    return true;
}

bool AppCore::switchCamera(int index) {
    std::string camUrl = ProjectSettings::CAMERAS[index];

    // Определение аппаратного типа источника видеосигнала. Если строка конфигурации состоит исключительно из цифровых символов (например, "0"), 
    // система идентифицирует устройство как локальную USB-камеру. 
    // Это критически важно для выбора правильного механизма подключения, так как к локальным камерам не применяются сетевые таймауты.
    bool isUsbCamera = !camUrl.empty() && std::all_of(camUrl.begin(), camUrl.end(), ::isdigit);

    // Приведение адреса к нижнему регистру для упрощения последующего поиска подстрок протоколов (http, rtsp).
    std::string lowerUrl = camUrl;
    std::transform(lowerUrl.begin(), lowerUrl.end(), lowerUrl.begin(), ::tolower);

    Logger::info("Подключение к камере [" + std::to_string(index) + "]");

    if (!isUsbCamera && !isCameraOnline(camUrl)) {
        Logger::error("Камера физически недоступна!");
        return false;
    }

    // Блок асинхронной проверки потока для сетевых камер.
    // Если камера пингуется, но её видеосервер завис или не принимает пароль, синхронный вызов cap.open() заблокировал бы интерфейс программы на долгое время.
    if (!isUsbCamera) {
        // Объект promise используется для передачи результата из изолированного потока в основной.
        auto p = std::make_shared<std::promise<bool>>();
        auto future = p->get_future();

        // Запуск изолированного системного потока-разведчика. 
        // Функция открытия сетевого потока в OpenCV является синхронной и блокирующей. Вынесение этой операции в отдельный поток 
        // позволяет основному приложению жестко контролировать время ожидания ответа.
        std::thread scout([camUrl, lowerUrl, p]() {
            cv::VideoCapture cap;
            // OpenCV может использовать разные бэкенды для декодирования.
            // Для HTTP потоков предпочтительнее внутренний парсер (CAP_ANY), а для сложных протоколов типа RTSP стабильнее работает FFMPEG.
            int backend = (lowerUrl.find("http") == 0) ? cv::CAP_ANY : cv::CAP_FFMPEG;
            bool res = cap.open(camUrl, backend);
            if (cap.isOpened()) cap.release();

            // Безопасная передача результата. Блок try/catch предотвращает краш, если основной поток уже уничтожил promise по таймауту.
            try { p->set_value(res); }
            catch (...) {}
            });

        // Ожидание ответа от тестового потока максимум 4 секунды.
        if (future.wait_for(std::chrono::milliseconds(4000)) == std::future_status::timeout) {
            // Если таймаут истек, тестовый поток отсоединяется (detach). Он завершит свою работу в фоне, не блокируя работу всего приложения.
            scout.detach();
            Logger::error("Видеопоток недоступен (Таймаут).");
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            return false;
        }

        // Корректное завершение потока, если ответ был получен вовремя.
        scout.join();
        if (!future.get()) {
            Logger::error("Камера отклонила подключение.");
            return false;
        }
    }

    // Инициализация рабочего объекта управления камерой с правильным типом конструктора.
    cameraPtr_ = isUsbCamera ? std::make_unique<CameraManager>(std::stoi(camUrl)) : std::make_unique<CameraManager>(camUrl);

    if (!cameraPtr_->open()) {
        Logger::error("Не удалось инициализировать видеопоток!");
        return false;
    }

    currentCamIndex_ = index;
    return true;
}

bool AppCore::initialize() {
    if (!ProjectSettings::loadConfig("config/config.json")) {
        Logger::error("Не удалось загрузить настройки!");
    }
    Logger::separator();

    settings_ = {
        ProjectSettings::PREPARE_TIME_MS, ProjectSettings::SCAN_FRAMES, ProjectSettings::SPOOF_THRESHOLD,
        ProjectSettings::RECOGNITION_THRESHOLD, ProjectSettings::LIVENESS_RATIO_THRESHOLD,
        ProjectSettings::AUTO_SCAN_DELAY_MS, ProjectSettings::ADMIN_PASSWORD,
        ProjectSettings::FOCUS_THRESHOLD, ProjectSettings::FACE_RATIO_MIN, ProjectSettings::FACE_RATIO_MAX,
        ProjectSettings::RECOGNITION_RATE, ProjectSettings::AI_SKIP_RATE,
        ProjectSettings::FAS_SCALE_SMALL, ProjectSettings::FAS_SCALE_MEDIUM, ProjectSettings::FAS_SCALE_LARGE,
        ProjectSettings::PIN_LENGTH, ProjectSettings::DEBUG_MODE
    };

    // Последовательный перебор всех камер, указанных в конфигурации.
    // Система автоматически пропустит нерабочие адреса и подключится к первому доступному устройству, что обеспечивает отказоустойчивость при старте.
    bool cameraOpened = false;
    for (int i = 0; i < ProjectSettings::CAMERAS.size(); ++i) {
        if (switchCamera(i)) { cameraOpened = true; break; }
    }
    if (!cameraOpened) return false;

    // Выделение памяти под вычислительные модули с передачей путей к файлам моделей из конфигурации.
    detector_ = std::make_unique<FaceDetector>(ProjectSettings::MODEL_DETECTOR);
    recognizer_ = std::make_unique<FaceRecognizer>(ProjectSettings::MODEL_RECOGNIZER);
    antiSpoof_ = std::make_unique<AntiSpoofing>(ProjectSettings::MODEL_ANTISPOOF);
    userDB_ = std::make_unique<UserDatabase>(ProjectSettings::DB_PATH);

    door_ = std::make_unique<DoorController>(ProjectSettings::COM_PORT);

    Logger::info("Загрузка нейросетевых моделей...");
    if (!detector_->init() || !recognizer_->init() || !antiSpoof_->init()) return false;

    Logger::info("Чтение базы данных пользователей...");
    userDB_->loadAllUsers();

    // Передача ссылок на инициализированные объекты в менеджер авторизации.
    // Использование ссылок предотвращает копирование тяжелых моделей в памяти.
    authManager_ = std::make_unique<AuthManager>(*detector_, *recognizer_, *antiSpoof_, *userDB_, *door_, settings_);

    Logger::success("ГОТОВО! Система защиты активна.");
    Logger::separator();
    return true;
}

// Метод валидации пространственного положения лица.
// Использует координаты ключевых точек для оценки поворота (Yaw) и наклона (Roll) головы.
bool AppCore::isValidFaceGeometry(const cv::Mat& frame, const FaceInfo& faceInfo) const {
    cv::Rect face = faceInfo.rect;

    // Вычисление относительного размера лица в кадре.
    // Отсекает людей, стоящих на дальнем фоне или находящихся слишком близко к объективу.
    float faceRatio = (float)face.width / frame.cols;

    // Расстояние между зрачками, используемое как база для вычисления пропорций.
    float dx = abs(faceInfo.rightEye.x - faceInfo.leftEye.x);
    float eyeCenter_x = (faceInfo.rightEye.x + faceInfo.leftEye.x) / 2.0f;

    // Оценка поворота головы влево или вправо (Yaw).
    // Вычисляется через смещение кончика носа относительно центра линии глаз.
    float noseOffset = abs(faceInfo.nose.x - eyeCenter_x);

    // Оценка наклона головы к плечу (Roll).
    // Вычисляется через разницу высот (координат Y) левого и правого глаза.
    float eyesTilt = abs(faceInfo.rightEye.y - faceInfo.leftEye.y);

    // Комплексная проверка: лицо имеет подходящий размер, не отвернуто в сторону 
    // (смещение носа менее 15% от ширины глаз) и не наклонено (разница высот менее 20%).
    return ((faceRatio > settings_.faceRatioMin && faceRatio < settings_.faceRatioMax) &&
        (dx > 5.0f && (noseOffset / dx) < 0.15f && (eyesTilt / dx) < 0.20f));
}

void AppCore::run() {
    cv::Mat frame;

    // Переменные для высокоточного отслеживания временных интервалов удержания зрительного контакта.
    // Использование steady_clock критически важно: в отличие от system_clock, он гарантирует 
    // строгую монотонность отсчета времени, защищая логику программы от сбоев при переводах часов ОС.
    auto faceInFrameStartTime = std::chrono::steady_clock::now();
    bool isFacePresent = false;

    int frameCounter = 0;
    // Параметр, определяющий частоту вызова детектора в режиме простоя.
    int currentAiSkipRate = settings_.aiSkipRate;

    std::vector<FaceInfo> cachedFaces;
    bool cachedValidFaceFound = false;

    // Переменные для контроля потери связи.
    // Использование таймера реального времени (вместо счетчика кадров) защищает логику
    // от аномалий, когда драйвер камеры мгновенно спамит ошибками при потере устройства.
    auto lastFrameTime = std::chrono::steady_clock::now();
    bool forceSwitch = false;

    while (true) {
        // Извлечение нормализованного кадра из разделяемой памяти менеджера камер.
        // Если принудительное переключение не запрошено, пытаемся получить кадр.
        if (!forceSwitch && !cameraPtr_->getFrame(frame)) {

            auto now = std::chrono::steady_clock::now();
            // Вычисляем, сколько секунд прошло с момента последнего нормального кадра.
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastFrameTime).count();

            // Динамическое разрешение заглушки.
            // Берется ширина из конфига, высота высчитываеся математически, 
            // сохраняя стандартные пропорции веб-камер 4:3.
            int w = ProjectSettings::CAMERA_RESOLUTION;
            int h = (w * 3) / 4;
            frame = cv::Mat::zeros(cv::Size(w, h), CV_8UC3);

            UI::drawTextCentered(frame, "CONNECTION LOST", frame.rows / 2 - 20, cv::Scalar(0, 0, 255), 1.2, 2);

            int camTimeout = ProjectSettings::CAMERA_TIMEOUT_SEC;
            // Первые 15 секунд даем фоновому потоку шанс переподключиться к упавшей камере
            if (elapsed < camTimeout) {
                UI::drawTextCentered(frame, "Attempting to reconnect...", frame.rows / 2 + 20, cv::Scalar(0, 255, 255), 0.7, 2);
                UI::drawTextCentered(frame, "Auto-switch in: " + std::to_string(15 - elapsed), frame.rows / 2 + 50, cv::Scalar(0, 165, 255), 0.6, 2);
            }
            else {
                // Если связи нет — инициируем переключение
                Logger::error("Таймаут ожидания. Принудительное переключение камеры...");
                forceSwitch = true;
            }

            UI::drawMainHUD(frame, currentCamIndex_);
            cv::imshow("Secure Face Auth", frame);

            // Обработка клавиш не блокируется! Пользователь может нажать 'C', чтобы не ждать 15 секунд.
            char key = (char)cv::waitKey(10);
            if (key == 27) break;
            if (key == 'c' || key == 'C') forceSwitch = true;

            continue;
        }

        // Если код дошел сюда, значит кадр успешно получен.
        // Сбрасываем таймер "отвала" камеры на текущее время.
        lastFrameTime = std::chrono::steady_clock::now();

        // Зеркальное отражение кадра по горизонтали.
        // Необходимо для того, чтобы пользователь видел себя как в зеркале, что делает процесс позиционирования лица интуитивно понятным.
        cv::flip(frame, frame, 1);

        frameCounter++;
        if (frameCounter % currentAiSkipRate == 0) {
            cachedFaces = detector_->detect(frame);
            cachedValidFaceFound = false;

            // Вызов изолированного метода валидации геометрии.
            // Поиск первого подходящего кандидата для старта таймера зрительного контакта.
            for (const auto& faceInfo : cachedFaces) {
                if (isValidFaceGeometry(frame, faceInfo)) {
                    cachedValidFaceFound = true;
                    break;
                }
            }
        }

        // Логика эксклюзивной визуализации захваченного объекта.
        // Переменная targetLockedThisFrame выступает в роли защелки, гарантируя, что яркой интерфейсной рамкой будет выделено строго одно лицо в кадре. 
        // Даже если детектор обнаружил несколько кандидатов, прошедших валидацию на одном кадре,
        // фокус будет удержан на приоритетном, а остальные останутся визуально приглушенными.
        bool targetLockedThisFrame = false;
        for (const auto& faceInfo : cachedFaces) {
            if (cachedValidFaceFound && !targetLockedThisFrame) {
                // Выделение идеального кандидата для сканирования ярким цветом.
                UI::drawCorners(frame, faceInfo.rect, cv::Scalar(0, 255, 255), 2, 20);
                targetLockedThisFrame = true;
            }
            else {
                // Тусклая индикация для лиц на заднем фоне или не прошедших геометрическую валидацию.
                UI::drawCorners(frame, faceInfo.rect, cv::Scalar(100, 100, 100), 1, 10);
            }
        }

        // Логика автоматического старта процесса авторизации на основе зрительного контакта.
        if (cachedValidFaceFound) {
            // Динамическое увеличение частоты работы детектора.
            // При обнаружении лица сеть начинает работать на каждом кадре для максимально точного удержания рамки и предотвращения срыва таймера.
            currentAiSkipRate = 1;

            // Регистрация момента первичного обнаружения качественного лица.
            // При захвате объекта флаг состояния переключается, и в память фиксируется точная временная метка.
            if (!isFacePresent) {
                isFacePresent = true;
                faceInFrameStartTime = std::chrono::steady_clock::now();
            }
            else {
                // Вычисление чистого времени, прошедшего с момента фиксации объекта в кадре.
                // Приведение дельты времени строго к целочисленным миллисекундам позволяет математически корректно использовать это значение для расчета пиксельной 
                // ширины графического индикатора прогресса на экране и сравнения с порогом настроек.
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - faceInFrameStartTime).count();

                // Расчет длины графической полосы прогресса пропорционально прошедшему времени.
                int barWidth = (int)((elapsed * frame.cols) / settings_.autoScanDelayMs);
                UI::drawOverlay(frame, cv::Rect(0, 50, barWidth, 4), cv::Scalar(0, 255, 255), 0.8);
                UI::drawTextCentered(frame, "LOCKING TARGET...", 75, cv::Scalar(0, 255, 255), 0.6, 2);

                // Передача управления модулю авторизации после заполнения шкалы ожидания.
                if (elapsed >= settings_.autoScanDelayMs) {
                    authManager_->processEntryRequest(*cameraPtr_);

                    // Сброс локальных счетчиков и состояния трекинга после завершения сеанса 
                    // (независимо от результата авторизации).
                    isFacePresent = false; cachedValidFaceFound = false; cachedFaces.clear();
                    currentAiSkipRate = settings_.aiSkipRate;

                    // Обновление таймера потери связи, чтобы система не запаниковала 
                    // из-за отсутствия кадров во время работы модуля авторизации.
                    lastFrameTime = std::chrono::steady_clock::now();
                    continue;
                }
            }
        }
        else {
            // Если лицо исчезло или пользователь отвернулся, прогресс немедленно обнуляется, а частота работы детектора снижается для экономии ресурсов.
            isFacePresent = false; currentAiSkipRate = settings_.aiSkipRate;
        }

        UI::drawMainHUD(frame, currentCamIndex_);
        cv::imshow("Secure Face Auth", frame);

        // Обработка аппаратных прерываний (ввод с клавиатуры).
        char key = (char)cv::waitKey(10);
        if (key == 27) break;

        if (key == 'e' || key == 'E') {
            authManager_->processEntryRequest(*cameraPtr_);
            isFacePresent = false;
            lastFrameTime = std::chrono::steady_clock::now(); // Обновление таймера после возврата
            // Очистка буфера клавиатуры для предотвращения ложных срабатываний при последующих вызовах системных функций чтения ввода.
            while (cv::waitKey(1) != -1) {}
            continue;
        }

        if (key == 'n' || key == 'N') {
            authManager_->processRegistrationRequest(*cameraPtr_);
            isFacePresent = false;
            lastFrameTime = std::chrono::steady_clock::now();
            while (cv::waitKey(1) != -1) {}
            continue;
        }

        if (key == 'u' || key == 'U') {
            runAdminMenu(*userDB_);
            lastFrameTime = std::chrono::steady_clock::now();
            while (cv::waitKey(1) != -1) {}
        }

        // Блок логики ручного ИЛИ автоматического переключения источников видеосигнала.
        if (forceSwitch || key == 'c' || key == 'C') {
            forceSwitch = false;
            isFacePresent = false;

            // Вывод затемняющей плашки для визуального подтверждения начала процесса переподключения.
            UI::drawOverlay(frame, cv::Rect(0, 0, frame.cols, frame.rows), cv::Scalar(0, 0, 0), 0.9);
            UI::drawTextCentered(frame, "CONNECTING...", frame.rows / 2, cv::Scalar(0, 255, 255), 1.0, 2);
            cv::imshow("Secure Face Auth", frame); cv::waitKey(10);

            // Полное освобождение аппаратных дескрипторов старой камеры перед поиском новой.
            // Принудительный сброс умного указателя (reset) и кратковременная пауза (sleep)
            // предотвращают конфликт на уровне драйверов ОС (особенно для встроенных веб-камер Windows),
            // гарантируя, что старое устройство успеет аппаратно выключиться.
            if (cameraPtr_) {
                cameraPtr_->release();
                cameraPtr_.reset();
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }

            int startCamIndex = currentCamIndex_;
            bool success = false;

            // Поиск следующего доступного адреса путем циклического перебора массива настроек.
            // Оператор деления по модулю (%) обеспечивает возврат к началу списка при достижении конца.
            for (int i = 1; i <= ProjectSettings::CAMERAS.size(); ++i) {
                int nextIndex = (startCamIndex + i) % ProjectSettings::CAMERAS.size();
                if (nextIndex == startCamIndex) continue;
                if (switchCamera(nextIndex)) { success = true; break; }
            }

            // Если все остальные камеры недоступны, производится повторное подключение к текущей.
            if (!success) switchCamera(startCamIndex);

            // Сброс таймера потери связи после успешного переключения.
            lastFrameTime = std::chrono::steady_clock::now();
            continue;
        }
    }

    Logger::info("Завершение работы системы...");
    cv::destroyAllWindows();
    // if (cameraPtr_) cameraPtr_->release();
    // ExitProcess(0);
    return;
}