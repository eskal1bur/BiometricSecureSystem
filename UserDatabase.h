#pragma once
#include <opencv2/opencv.hpp>
#include <string>
#include <map>
#include <vector>

// Структура учетной записи пользователя.
struct UserData {
    cv::Mat embedding; // 112-мерный вектор биометрических признаков SFace
    std::string pin;   // Криптографический хэш PIN-кода (SHA-256)
};

// Модуль хранения и управления биометрическими эталонами.
// Сохраняет данные в формате XML и защищает их с помощью автоматических бэкапов.
class UserDatabase {
public:
    UserDatabase(const std::string& dbPath = "data/users.xml");

    // Добавление нового пользователя с мгновенным сохранением изменений на диск.
    bool saveUser(const std::string& name, const cv::Mat& embedding, const std::string& pin);

    // Первичная выгрузка пользователей из файла при старте системы.
    bool loadAllUsers();

    // Поиск лица по базе. Возвращает имя и процент совпадения для самого похожего пользователя, 
    // если результат превышает заданный порог (threshold).
    std::pair<std::string, float> identify(const cv::Mat& unknownEmbedding, float threshold);

    // Возвращает сохраненный хэш PIN-кода. Если пользователя нет, вернет пустую строку.
    std::string getUserPin(const std::string& name);

    // Формирует массив имен всех пользователей, находящихся в базе.
    std::vector<std::string> getAllUserNames() const;

    // Методы управления записями. Флаг autoSave позволяет отключить мгновенную 
    // перезапись файла при массовых операциях (например, удалении сразу группы людей).
    bool deleteUser(const std::string& name, bool autoSave = true);
    bool updatePin(const std::string& name, const std::string& newPin, bool autoSave = true);

    // Принудительное сохранение текущего состояния памяти в XML-файл.
    bool saveState();

private:
    std::string dbFilePath_;

    // Основная структура хранения в памяти. Использование std::map обеспечивает быстрый поиск по имени.
    std::map<std::string, UserData> users_;

    // Внутренняя функция для записи всех данных из памяти в файл.
    bool saveToDisk();

    // Вспомогательная функция для генерации пути к резервной копии.
    std::string getBackupPath() const;

    // Создание копии файла базы данных после каждого успешного изменения.
    void createBackup();

    // Механизм восстановления файла БД из бэкапа при обнаружении повреждений.
    bool restoreFromBackup();
};