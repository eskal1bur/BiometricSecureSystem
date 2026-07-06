#include "CameraManager.h"
#include "ProjectSettings.h"
#include <iostream>
#include <cstdlib> // необходимо для функции setenv на Linux

// Инициализация объекта для работы с локальной камерой.
// Переданный индекс сохраняется в переменную класса, флаг сетевой камеры устанавливается в false.
CameraManager::CameraManager(int cameraIndex) : cameraIndex_(cameraIndex), isNetworkCamera_(false) {}

// Инициализация объекта для работы с IP-камерой.
// Переданный URL сохраняется, флаг сетевой камеры устанавливается в true.
CameraManager::CameraManager(const std::string& networkUrl) : networkUrl_(networkUrl), isNetworkCamera_(true) {}

// Деструктор
CameraManager::~CameraManager() { release(); }

// Инициализирует подключение к камере и запускает фоновый процесс считывания.
// Вызывается один раз при старте программы или при аппаратном переключении источника видео.
bool CameraManager::open() {

// В Linux OpenCV по умолчанию пытается открыть потоки через сложный движок GStreamer.
// GStreamer часто зависает намертво при работе с HTTP/RTSP ссылками (без выдачи ошибок).
// Этот блок принудительно заставляет OpenCV использовать стабильный драйвер FFMPEG или V4L2.
#ifndef _WIN32
    if (isNetworkCamera_) {
        // Для сетевых потоков ставим приоритет на FFMPEG
        setenv("OPENCV_VIDEOIO_PRIORITY_LIST", "FFMPEG", 1);
    }
    else {
        // Для локальных USB-камер ставим приоритет на стандартный линуксовый драйвер V4L2
        setenv("OPENCV_VIDEOIO_PRIORITY_LIST", "V4L2", 1);
    }
#endif
    if (isNetworkCamera_) {
        // При работе с сетевыми камерами целесообразно использовать бэкенд FFMPEG.
        // Стандартные средства OpenCV могут некорректно обрабатывать потерю пакетов.
        if (networkUrl_.find("rtsp") == 0 || networkUrl_.find("RTSP") == 0) {
            // Протокол RTSP по умолчанию передает видео по протоколу UDP, что может приводить 
            // к потере пакетов и появлению серых артефактов на кадрах. 
            // Параметр 'rtsp_transport;tcp' принудительно переводит передачу на надежный протокол TCP.
            // Параметры 'stimeout' и 'timeout' задаются в микросекундах (3000000 мкс = 3 секунды).
            // Они предотвращают вечную блокировку функции открытия потока, если камера отключена от сети.
#ifdef _WIN32
            _putenv_s("OPENCV_FFMPEG_CAPTURE_OPTIONS", "rtsp_transport;tcp|stimeout;3000000|timeout;3000000");
#else
            setenv("OPENCV_FFMPEG_CAPTURE_OPTIONS", "rtsp_transport;tcp|stimeout;3000000|timeout;3000000", 1);
#endif
            cap_.open(networkUrl_, cv::CAP_FFMPEG);
        }
        else if (networkUrl_.find("http") == 0 || networkUrl_.find("HTTP") == 0) {
            // Для HTTP потоков (например, MJPEG) TCP используется по умолчанию.
            // Оставляются только параметры таймаута. Бэкенд выставляется на CAP_ANY, 
            // так как встроенный HTTP-парсер OpenCV часто работает быстрее FFMPEG для таких ссылок.
#ifdef _WIN32
            _putenv_s("OPENCV_FFMPEG_CAPTURE_OPTIONS", "stimeout;3000000|timeout;3000000");
#else
            setenv("OPENCV_FFMPEG_CAPTURE_OPTIONS", "stimeout;3000000|timeout;3000000", 1);
#endif
            cap_.open(networkUrl_, cv::CAP_ANY);
        }
        else {
            cap_.open(networkUrl_, cv::CAP_FFMPEG);
        }
    }
    else {
        // Для локальных USB-камер параметры сети не применяются. 
        // OpenCV самостоятельно подхватывает драйвер устройства по индексу.
        cap_.open(cameraIndex_);
    }

    if (!cap_.isOpened()) {
        std::cerr << "[Camera] Error: Camera or stream not found.\n";
        return false;
    }

    isRunning_ = true;

    // Запуск фонового потока. В качестве исполняемой функции передается метод update() 
    // текущего экземпляра класса (this).
    captureThread_ = std::thread(&CameraManager::update, this);
    return true;
}
// Внутренний рабочий цикл фонового потока.
// Безостановочно извлекает кадры с матрицы камеры или из сетевого буфера, нормализует 
// их разрешение и сохраняет последний успешный кадр в разделяемую память.
void CameraManager::update() {
    cv::Mat tempFrame;
    int failCount = 0; // Счетчик последовательных неудачных попыток чтения кадра.

    // Для IP - камер(где тайм - аут 3 сек) ошибка наступает через 2 попытки(6 секунд).
    // Для USB-камер кадры летят быстро, поэтому ждем 30 пустых кадров.
    const int MAX_FAILS = isNetworkCamera_ ? 2 : 30;  // Максимально допустимое количество ошибок до инициации переподключения.

    while (isRunning_) {
        if (cap_.isOpened()) {
            bool success = cap_.read(tempFrame);

            // Обработка ситуации, когда драйвер камеры вернул ошибку или пустую матрицу.
            if (!success || tempFrame.empty()) {
                failCount++;

                // Кратковременная пауза снижает нагрузку на процессор при холостом выполнении цикла.
                std::this_thread::sleep_for(std::chrono::milliseconds(10));

                if (failCount > MAX_FAILS) {
                    std::cerr << "[Camera] Потерян сигнал. Попытка переподключения...\n";

                    // Освобождение зависшего дескриптора камеры перед новой попыткой.
                    cap_.release();

                    // В зависимости от аппаратного типа устройства вызывается соответствующий метод инициализации OpenCV.
                    // Сетевым камерам передается URL-адрес и форсируется использование бэкенда FFMPEG для декодирования потока.
                    // Локальным USB-камерам передается только аппаратный индекс в ОС.
                    if (isNetworkCamera_) cap_.open(networkUrl_, cv::CAP_FFMPEG);
                    else cap_.open(cameraIndex_);

                    failCount = 0;

                    // Пауза ожидания перед следующей проверкой связи разбита на 10 итераций по 100 мс.
                    // Причина: если программа инициирует закрытие (isRunning_ становится false), 
                    // цикл не будет заблокирован на целую секунду, а прервется мгновенно.
                    for (int i = 0; i < 10 && isRunning_; ++i) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                }
                continue; // Возврат в начало цикла для повторной попытки чтения.
            }

            failCount = 0;

            // Нормализация разрешения входящего кадра.
            // Независимо от аппаратного разрешения камеры, кадр масштабируется.
            // Фиксируется ширина (640 пикселей). Высота вычисляется математически через исходное 
            // соотношение сторон (аспект) для предотвращения геометрического искажения лиц.
            int targetWidth = ProjectSettings::CAMERA_RESOLUTION; // базово 640
            int targetHeight = (tempFrame.rows * targetWidth) / tempFrame.cols;
            cv::resize(tempFrame, tempFrame, cv::Size(targetWidth, targetHeight));

            // Блокировка мьютекса (взаимного исключения) перед записью в разделяемую память.
            // Предотвращает ошибку сегментации, которая неминуемо возникнет, 
            // если основной поток попытается прочитать матрицу latestFrame_ ровно в тот же момент, 
            // когда фоновый поток выполняет ее перезапись. Объект lock_guard автоматически снимет 
            // аппаратную блокировку при выходе из текущей области видимости.
            std::lock_guard<std::mutex> lock(frameMutex_);

            // Метод clone() создает глубокую копию матрицы, отвязывая ее от внутреннего буфера OpenCV.
            latestFrame_ = tempFrame.clone();

            hasNewFrame_ = true; // Сигнал для метода getFrame о готовности новых данных.
            // Будим поток, который ждет кадр в getFrame()
            frameCV_.notify_one();
        }
        else {
            for (int i = 0; i < 5 && isRunning_; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (isNetworkCamera_) cap_.open(networkUrl_, cv::CAP_FFMPEG);
            else cap_.open(cameraIndex_);
        }
    }
}

// Метод извлечения кадра для основного вычислительного потока программы.
// Синхронизируется с фоновым потоком и забирает копию изображения. Если устройство не предоставляет 
// кадр в течение безопасного таймаута (1 секунда), функция прерывает ожидание и возвращает false.
bool CameraManager::getFrame(cv::Mat& frame) {
    // Используем unique_lock (он нужен для работы condition_variable)
    std::unique_lock<std::mutex> lock(frameMutex_);

    // Поток засыпает (освобождая мьютекс) и проснется ТОЛЬКО в 3 случаях:
    // 1. Пришел сигнал notify_one() из update() И hasNewFrame_ стал true
    // 2. Приложение закрывается (isRunning_ стало false)
    // 3. Прошла 1 секунда (таймаут)
    bool received = frameCV_.wait_for(lock, std::chrono::seconds(1), [this]() {
        return hasNewFrame_ || !isRunning_;
        });

    // Если мы проснулись, кадр есть и программа не закрывается:
    if (received && hasNewFrame_ && !latestFrame_.empty()) {
        frame = latestFrame_.clone();
        hasNewFrame_ = false;
        return true;
    }

    // Если проснулись по таймауту (камера зависла) или при закрытии программы:
    return false;
}

// Процедура корректного завершения работы с оборудованием.
// Посылает сигнал остановки фоновому потоку, дожидается его полного завершения 
// и освобождает дескрипторы устройства на уровне драйверов операционной системы.
void CameraManager::release() {
    isRunning_ = false;
    frameCV_.notify_all(); // Принудительно будим getFrame, если он спит
    // Функция join() блокирует дальнейшее выполнение кода до тех пор, 
    // пока фоновый поток captureThread_ не завершит свой цикл while (isRunning_).
    if (captureThread_.joinable()) captureThread_.join();

    // Освобождение дескрипторов камеры на уровне ОС.
    if (cap_.isOpened()) cap_.release();
}