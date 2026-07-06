#pragma once
#include <string>

// Пространство имен предоставляет глобальные методы для форматированного вывода текста в консоль.
namespace Logger {
    // Инициализация параметров консоли для корректного отображения кириллицы.
    void init();

    // Вывод графического ASCII-логотипа при старте программы.
    void printLogo();

    // Стандартные методы логирования различного уровня критичности.
    void info(const std::string& msg);
    void success(const std::string& msg);
    void error(const std::string& msg);
    void warning(const std::string& msg);

    // Вывод визуального разделителя.
    void separator();

    // Принудительная очистка буфера клавиатуры ОС от случайных нажатий.
    void clearKeyboardBuffer();

    // Вспомогательные методы управления цветом текста через WinAPI.
    void setConsoleColor(int colorCode);
    void resetConsoleColor();
}