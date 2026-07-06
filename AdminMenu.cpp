#include "AdminMenu.h"
#include "ProjectSettings.h"
#include "Logger.h"
#include "Crypto.h"
#include <iostream>
#include <vector>
#include <string>
#include <sstream>

// Проверка строки на соответствие формату PIN-кода: длина задается из конфигурации, допускаются только числовые символы.
bool isValidPin(const std::string& pin) {
    if (pin.length() != ProjectSettings::PIN_LENGTH) return false;
    return std::all_of(pin.begin(), pin.end(), [](unsigned char c) { return std::isdigit(c); });
}

// Запрос подтверждения перед выполнением деструктивных действий (удаление записей, смена паролей).
bool confirmAction() {
    std::cout << "Вы уверены? (y/n): ";
    char confirm;
    std::cin >> confirm;

    // Очистка буфера ввода от символа переноса строки ('\n'). 
    // Если этого не сделать, следующий вызов std::getline считает пустую строку 
    // вместо реального ввода пользователя.
    std::cin.clear();
    std::cin.ignore((std::numeric_limits<std::streamsize>::max)(), '\n');

    if (confirm != 'y' && confirm != 'Y') {
        Logger::warning("Операция отменена администратором.");
        return false;
    }
    return true;
}

// Основная логика меню администратора.
void runAdminMenu(UserDatabase& userDB) {
    // Отрисовка шапки меню. Смена цвета используется для визуального отделения 
    // интерфейса от стандартного вывода логов.
    Logger::separator();
    Logger::setConsoleColor(11);
    std::cout << "\n=== МЕНЮ АДМИНИСТРАТОРА ===\n";
    Logger::resetConsoleColor();
    std::cout << "Введите пароль: ";

    // Принудительная очистка аппаратного буфера клавиатуры от фантомных нажатий перед запросом пароля.
    Logger::clearKeyboardBuffer();

    std::string pass;
    std::getline(std::cin, pass);

    // Введенный пароль хэшируется алгоритмом SHA-256 и сравнивается с эталонным 
    // хэшем из конфигурационного файла.
    if (Crypto::hashSHA256(pass) != ProjectSettings::ADMIN_PASSWORD) {
        Logger::error("Неверный пароль! Попытка несанкционированного доступа к меню администратора.");
        Logger::separator();
        return;
    }

    Logger::info("Успешный вход в меню администратора.");

    // Цикл меню работает до явного ввода команды выхода.
    while (true) {
        // Запрос списка зарегистрированных пользователей. Блокировка меню при пустой базе.
        auto names = userDB.getAllUserNames();
        if (names.empty()) {
            Logger::warning("База данных пуста.");
            return;
        }

        // Вывод пронумерованного списка сотрудников.
        std::cout << "\n--- Список пользователей ---\n";
        for (size_t i = 0; i < names.size(); ++i) {
            std::cout << "[" << i + 1 << "] " << names[i] << "\n";
        }
        std::cout << "[0] Выход\n";

        std::cout << "\nВведите идентификаторы пользователей через пробел ('1 3') или 0 чтобы выйти: ";

        std::string input;
        std::getline(std::cin, input);

        if (input == "0" || input.empty()) {
            Logger::separator();
            break; // Выход из меню и возврат к обработке видеопотока.
        }

        // Использование stringstream для парсинга строки с несколькими ID. 
        // Позволяет применять действия сразу к группе выбранных пользователей.
        std::stringstream ss(input);
        int id;
        std::vector<std::string> selectedUsers;

        // Конвертация введенных чисел в реальные имена пользователей из базы.
        while (ss >> id) {
            if (id > 0 && id <= names.size()) {
                selectedUsers.push_back(names[id - 1]);
            }
        }

        // Блокировка дальнейших действий при некорректном вводе индексов.
        if (selectedUsers.empty()) {
            std::cout << "Пользователи не выбраны.\n";
            continue;
        }

        std::cout << "Выбрано " << selectedUsers.size() << " пользователей. Действия:\n";
        std::cout << "1 - Изменить PIN\n";
        std::cout << "2 - Удалить\n";
        std::cout << "0 - Отмена\n";
        std::cout << "Выбор: ";

        int action;
        std::cin >> action;

        // Повторная очистка буфера после чтения числовой переменной.
        std::cin.clear();
        std::cin.ignore((std::numeric_limits<std::streamsize>::max)(), '\n');

        // Блок удаления выбранных пользователей.
        if (action == 0) {
            std::cout << "Действие отменено.\n";
            continue;
        }

        if (action == 1) { // БЛОК СМЕНЫ PIN-КОДА (ТЕПЕРЬ ПОД НОМЕРОМ 1)
            std::string newPin;

            // Красивый цикл без дублирования кода
            while (true) {
                std::cout << "Введите новый " << ProjectSettings::PIN_LENGTH << "-значный PIN для выбранных пользователей (или 0 для отмены): ";
                std::getline(std::cin, newPin);

                // Если ввели 0 или правильный PIN — выходим из цикла проверки
                if (newPin == "0" || isValidPin(newPin)) {
                    break;
                }

                // Если дошли сюда, значит PIN кривой
                Logger::setConsoleColor(12);
                std::cout << "[Ошибка] PIN должен состоять из " << ProjectSettings::PIN_LENGTH << " цифр!\n";
                Logger::resetConsoleColor();
            }

            // Проверяем причину выхода из цикла
            if (newPin == "0") {
                std::cout << "Смена PIN-кода отменена.\n";
                continue;
            }

            // Подтверждение запрашивается один раз для всей группы.
            if (confirmAction()) {
                bool isChanged = false;

                // Вычисление хэша выполняется единожды для оптимизации ресурсов процессора.
                std::string hashedPin = Crypto::hashSHA256(newPin);

                // Применение нового пароля ко всем пользователям из списка.
                for (const auto& user : selectedUsers) {
                    // Передача false для отключения мгновенной записи на диск каждой итерации.
                    if (userDB.updatePin(user, hashedPin, false)) {
                        Logger::success("PIN-код для '" + user + "' успешно изменен.");
                        isChanged = true;
                    }
                }
                // Выполнение единой записи на диск после обработки всего списка.
                if (isChanged) {
                    userDB.saveState();
                }
            }
        }
        // Блок групповой смены PIN-кодов.
        else if (action == 2) {
            if (!confirmAction()) {
                continue;
            }
            else {
                bool isChanged = false;
                for (const auto& user : selectedUsers) {
                    // Передача false для отключения мгновенной записи на диск каждой итерации.
                    if (userDB.deleteUser(user, false)) {
                        Logger::success("Пользователь '" + user + "' удален администратором.");
                        isChanged = true;
                    }
                }
                // Выполнение единой записи на диск после обработки всего списка для снижения нагрузки на файловую систему.
                if (isChanged) {
                    userDB.saveState();
                }
            }
        }
    }
}