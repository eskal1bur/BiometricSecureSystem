#include "Logger.h"
#include <iostream>
#include <chrono>
#include <ctime>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#include <conio.h>
#else
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>

// Кроссплатформенная реализация функции проверки состояния клавиатуры для POSIX-систем (Linux).
// Ключевое слово static ограничивает область видимости функции пределами текущего файла.
static int _kbhit(void) {
    struct termios oldt, newt;
    int ch;
    int oldf;

    // Получение и сохранение текущих параметров системного терминала.
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;

    // Отключение канонического режима (ожидания нажатия Enter) вывода нажимаемых клавиш на экран.
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);

    // Получение текущих флагов файлового дескриптора стандартного ввода.
    oldf = fcntl(STDIN_FILENO, F_GETFL, 0);

    // Перевод потока ввода в неблокирующий режим.
    // Если буфер пуст, функция чтения не зависнет в ожидании, а мгновенно вернет ошибку.
    fcntl(STDIN_FILENO, F_SETFL, oldf | O_NONBLOCK);

    // Попытка извлечения символа из буфера.
    ch = getchar();

    // Восстановление исходных параметров терминала и режима блокировки потока.
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    fcntl(STDIN_FILENO, F_SETFL, oldf);

    // Если символ был успешно прочитан (не равен End-Of-File), он возвращается 
    // обратно во входной поток (ungetc), чтобы основная программа могла прочитать его позже.
    if (ch != EOF) {
        ungetc(ch, stdin);
        return 1;
    }
    return 0;
}

// Кроссплатформенная реализация функции мгновенного чтения одного символа без вывода его на экран.
static int _getch(void) {
    struct termios oldt, newt;
    int ch;

    // Получение параметров терминала.
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;

    // Отключение ожидания Enter и скрытие вводимого символа.
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);

    // Синхронное (блокирующее) ожидание нажатия клавиши.
    ch = getchar();

    // Восстановление исходных параметров терминала перед выходом из функции.
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);

    return ch;
}
#endif

namespace Logger {
    // Мьютекс предотвращает смешивание текста при одновременном обращении к консоли из разных потоков.
    static std::mutex logMutex;

    // Вспомогательная функция для получения текущего системного времени. 
    std::string getCurrentTime() {
        auto now = std::chrono::system_clock::now();
        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
        std::tm tm;

#ifdef _WIN32
        localtime_s(&tm, &now_time);
#else
        // Кроссплатформенный аналог для Linux
        localtime_r(&now_time, &tm);
#endif

        char buffer[32];
        std::strftime(buffer, sizeof(buffer), "[%H:%M:%S]", &tm);
        return std::string(buffer);
    }

    // Изменение цвета текста в терминале.
    void setConsoleColor(int colorCode) {
#ifdef _WIN32
        SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), colorCode);
#else
        // Маппинг виндовых кодов на ANSI-последовательности для Linux
        switch (colorCode) {
        case 8:  std::cout << "\033[90m"; break; // Dark Gray (Время)
        case 10: std::cout << "\033[92m"; break; // Light Green (Успех)
        case 11: std::cout << "\033[96m"; break; // Light Cyan (Инфо, Лого)
        case 12: std::cout << "\033[91m"; break; // Light Red (Отказ)
        case 14: std::cout << "\033[93m"; break; // Light Yellow (Внимание)
        case 15: std::cout << "\033[0m";  break; // White / Reset
        default: std::cout << "\033[0m";  break;
        }
#endif
    }

    // Сброс цвета текста на стандартный (белый на черном фоне).
    void resetConsoleColor() {
        setConsoleColor(15);
    }

    // Инициализация подсистемы логирования.
    void init() {
#ifdef _WIN32
        SetConsoleCP(CP_UTF8);
        SetConsoleOutputCP(CP_UTF8);
#endif
    }

    void printLogo() {
        setConsoleColor(11);
        std::cout << "  _____   ______   _____  _    _  _____   ______ \n";
        std::cout << " / ____| |  ____| / ____|| |  | ||  __ \\ |  ____|\n";
        std::cout << " | (___  | |__   | |     | |  | || |__) || |__   \n";
        std::cout << "  \\___ \\ |  __|  | |     | |  | ||  _  / |  __|  \n";
        std::cout << "  ____) || |____ | |____ | |__| || | \\ \\ | |____ \n";
        std::cout << " |_____/ |______| \\_____| \\____/ |_|  \\_\\|______|\n";
        setConsoleColor(8);
        std::cout << "=================================================\n";
        std::cout << "     СИСТЕМА БИОМЕТРИЧЕСКОГО КОНТРОЛЯ ДОСТУПА    \n";
        std::cout << "=================================================\n\n";
        setConsoleColor(15);
    }

    void info(const std::string& msg) {
        std::lock_guard<std::mutex> lock(logMutex);
        setConsoleColor(8);  std::cout << getCurrentTime() << " ";
        setConsoleColor(11); std::cout << "[ИНФО] ";
        setConsoleColor(15); std::cout << msg << "\n";
    }

    void success(const std::string& msg) {
        std::lock_guard<std::mutex> lock(logMutex);
        setConsoleColor(8);  std::cout << getCurrentTime() << " ";
        setConsoleColor(10); std::cout << "[УСПЕХ] ";
        setConsoleColor(15); std::cout << msg << "\n";
    }

    void error(const std::string& msg) {
        std::lock_guard<std::mutex> lock(logMutex);
        setConsoleColor(8);  std::cout << getCurrentTime() << " ";
        setConsoleColor(12); std::cout << "[ОТКАЗ] ";
        setConsoleColor(15); std::cout << msg << "\n";
    }

    void warning(const std::string& msg) {
        std::lock_guard<std::mutex> lock(logMutex);
        setConsoleColor(8);  std::cout << getCurrentTime() << " ";
        setConsoleColor(14); std::cout << "[ВНИМАНИЕ] ";
        setConsoleColor(15); std::cout << msg << "\n";
    }

    void separator() {
        std::lock_guard<std::mutex> lock(logMutex);
        setConsoleColor(8);
        std::cout << "--------------------------------------------------------\n";
        setConsoleColor(15);
    }

    void clearKeyboardBuffer() {
        std::lock_guard<std::mutex> lock(logMutex);
        std::cin.clear(); // Сброс возможных флагов ошибок потока ввода
        while (_kbhit()) {
            _getch(); // Очистка мусора
        }
    }
}