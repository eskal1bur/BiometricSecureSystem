#include "DoorController.h"
#include "ProjectSettings.h"
#include <chrono>

// Инициализация контроллера с сохранением системного адреса порта (например, COM8 или /dev/ttyUSB0).
DoorController::DoorController(const std::string& portName)
    : portName_(portName) {}

// Деструктор гарантирует корректное завершение аппаратного взаимодействия 
// перед уничтожением объекта, предотвращая зависание фонового потока.
DoorController::~DoorController() {
    if (doorThread_.joinable()) {
        doorThread_.join();
    }
}

// Асинхронный запуск процесса открытия двери.
void DoorController::triggerOpen() {
    // Проверка атомарного флага. Метод exchange устанавливает значение true и возвращает предыдущее.
    // Это предотвращает запуск нескольких параллельных потоков при многократных запросах (спам кнопками).
    if (isOpening_.exchange(true)) {
        return;
    }

    // Очистка ресурсов предыдущего завершенного потока.
    if (doorThread_.joinable()) {
        doorThread_.join();
    }

    // Создание локальной копии имени порта для безопасного использования внутри лямбда-функции.
    std::string safePortName = portName_;

    // Запуск изолированного системного потока.
    doorThread_ = std::thread([this, safePortName]() {

#ifdef _WIN32
        // РЕАЛИЗАЦИЯ ДЛЯ WINDOWS (WinAPI)
        std::wstring wPortName(safePortName.begin(), safePortName.end());

        // Получение аппаратного дескриптора для прямого взаимодействия с COM-портом через WinAPI.
        HANDLE hSerial = CreateFileW(
            wPortName.c_str(),             // Системный путь к устройству
            GENERIC_READ | GENERIC_WRITE,  // Запрос базовых прав на двунаправленный обмен данными (чтение и запись)
            0,                             // Режим эксклюзивного доступа (блокировка порта для других процессов ОС)
            NULL,                          // Стандартные атрибуты безопасности
            OPEN_EXISTING,                 // Строгое требование открытия только физически подключенного устройства
            0,                             // Использование синхронного (блокирующего) режима операций
            NULL                           // Отсутствие файла-шаблона атрибутов
        );

        if (hSerial == INVALID_HANDLE_VALUE) {
            std::cerr << "[FTDI] Ошибка: Невозможно открыть порт. Code: " << GetLastError() << "\n";
            isOpening_ = false;
            return;
        }

        // Структура DCB используется для конфигурации параметров последовательного соединения.
        DCB dcb = { 0 };
        dcb.DCBlength = sizeof(DCB);
        if (!GetCommState(hSerial, &dcb)) {
            std::cerr << "[FTDI] Ошибка: Не удалось получить состояние порта.\n";
            CloseHandle(hSerial);
            isOpening_ = false;
            return;
        }

        // Установка скорости обмена данными в 9600.
        dcb.BaudRate = CBR_9600;
        // Настройка формата пакета данных: 8 бит данных, без контроля четности, 1 стоп-бит.
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        // Принудительное отключение автоматического аппаратного контроля потока со стороны драйвера ОС.
        // Является обязательным условием для ручного программного управления линией DTR.
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;

        if (!SetCommState(hSerial, &dcb)) {
            std::cerr << "[FTDI] Ошибка: Не удалось установить параметры порта.\n";
            CloseHandle(hSerial);
            isOpening_ = false;
            return;
        }

        // Подача управляющего напряжения на сигнальную линию DTR (Data Terminal Ready).
        // Именно это действие физически замыкает контакты аппаратного реле.
        EscapeCommFunction(hSerial, SETDTR);

        // Отправка фиктивных данных используется исключительно для визуальной индикации.
        // Передача байта заставляет аппаратно мигнуть светодиод TX на плате контроллера.
        char dummy = 'T';
        DWORD written;
        WriteFile(hSerial, &dummy, 1, &written, NULL);
        std::this_thread::sleep_for(std::chrono::milliseconds(400));

        // Повторная отправка данных (двойное мигание) и удержание реле в открытом состоянии
        // в течение времени, заданного в конфигурационном файле.
        WriteFile(hSerial, &dummy, 1, &written, NULL);
        std::this_thread::sleep_for(std::chrono::milliseconds(ProjectSettings::DOOR_OPEN_DELAY_MS));

        // Снятие напряжения с линии DTR (размыкание реле) и освобождение порта.
        EscapeCommFunction(hSerial, CLRDTR);
        CloseHandle(hSerial);

#else
        // РЕАЛИЗАЦИЯ ДЛЯ LINUX (POSIX)
        // Открытие файла устройства без управления системным терминалом (O_NOCTTY) 
        // и в неблокирующем режиме (O_NDELAY).
        int fd = open(safePortName.c_str(), O_RDWR | O_NOCTTY | O_NDELAY);
        if (fd == -1) {
            std::cerr << "[FTDI] Ошибка: Невозможно открыть порт " << safePortName << "\n";
            isOpening_ = false;
            return;
        }

        // Структура termios управляет параметрами асинхронной связи в Unix-системах.
        struct termios options;
        if (tcgetattr(fd, &options) != 0) {
            std::cerr << "[FTDI] Ошибка: Не удалось получить атрибуты порта.\n";
            close(fd);
            isOpening_ = false;
            return;
        }

        // Установка скорости ввода и вывода данных.
        cfsetispeed(&options, B9600);
        cfsetospeed(&options, B9600);
        // Отключение бита контроля четности (Parity = None).
        options.c_cflag &= ~PARENB;
        // Использование строго одного стоп-бита.
        options.c_cflag &= ~CSTOPB;
        // Очистка битовой маски размера пакета и установка длины в 8 бит данных.
        options.c_cflag &= ~CSIZE;
        options.c_cflag |= CS8;
        // Игнорирование управляющих линий модема (CLOCAL) и активация приема данных (CREAD).
        options.c_cflag |= (CLOCAL | CREAD);
        // Деактивация аппаратного контроля потока (RTS/CTS) для обеспечения ручного управления пинами.
        options.c_cflag &= ~CRTSCTS;

        if (tcsetattr(fd, TCSANOW, &options) != 0) {
            std::cerr << "[FTDI] Ошибка: Не удалось применить настройки порта.\n";
            close(fd);
            isOpening_ = false;
            return;
        }

        // Низкоуровневое управление контактами через системный вызов ioctl.
        // Установка бита TIOCM_DTR подает напряжение на пин и замыкает реле.
        int status;
        ioctl(fd, TIOCMGET, &status);
        status |= TIOCM_DTR;
        ioctl(fd, TIOCMSET, &status);

        // Фиктивная отправка данных для визуальной индикации (первое мигание светодиода TX).
        char dummy = 'T';
        write(fd, &dummy, 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(400));

        // Второе мигание и удержание реле согласно настройкам конфигурации.
        write(fd, &dummy, 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(ProjectSettings::DOOR_OPEN_DELAY_MS));

        // Сброс бита DTR для деактивации реле.
        ioctl(fd, TIOCMGET, &status);
        status &= ~TIOCM_DTR;
        ioctl(fd, TIOCMSET, &status);

        close(fd);
#endif

        std::cout << "[FTDI] Доступ получен. Порт закрыт.\n";

        // Сброс флага разрешает прием новых запросов на открытие.
        isOpening_ = false;
        });
}