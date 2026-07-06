#include "UserDatabase.h"
#include "Logger.h"
#include "FaceRecognizer.h"
#include <filesystem>

namespace fs = std::filesystem;

// Конструктор инициализирует путь к файлу БД.
// Вызов std::filesystem::create_directories гарантирует создание нужных папок (например, "data/"), 
// предотвращая ошибку сохранения при первом запуске приложения на чистой системе.
UserDatabase::UserDatabase(const std::string& dbPath) : dbFilePath_(dbPath) {
    fs::path pathObj(dbFilePath_);
    if (pathObj.has_parent_path() && !fs::exists(pathObj.parent_path())) {
        fs::create_directories(pathObj.parent_path());
    }
}

// Генерация пути к файлу резервной копии.
std::string UserDatabase::getBackupPath() const {
    fs::path p(dbFilePath_);
    // Формирование имени бэкапа ("users.xml" делает "users_backup.xml").
    return (p.parent_path() / (p.stem().string() + "_backup" + p.extension().string())).string();
}

// Создание копии файла базы данных.
void UserDatabase::createBackup() {
    try {
        if (fs::exists(dbFilePath_)) {
            // Флаг overwrite_existing принудительно заменяет старую резервную копию 
            // актуальной версией файла без выдачи ошибок.
            fs::copy_file(dbFilePath_, getBackupPath(), fs::copy_options::overwrite_existing);
        }
    }
    catch (const std::exception& e) {
        Logger::error(std::string("Ошибка создания бэкапа БД: ") + e.what());
    }
}

// Механизм восстановления файла БД из бэкапа при обнаружении повреждений.
bool UserDatabase::restoreFromBackup() {
    std::string backupPath = getBackupPath();
    if (fs::exists(backupPath)) {
        try {
            Logger::warning("Обнаружен сбой основной БД! Попытка восстановления из резервной копии...");
            fs::copy_file(backupPath, dbFilePath_, fs::copy_options::overwrite_existing);
            Logger::success("База данных успешно восстановлена из бэкапа!");
            return true;
        }
        catch (const std::exception& e) {
            Logger::error(std::string("Критический сбой восстановления БД: ") + e.what());
        }
    }
    return false;
}

// Внутренний метод выгрузки всех данных из памяти в XML-файл.
bool UserDatabase::saveToDisk() {
    cv::FileStorage fs(dbFilePath_, cv::FileStorage::WRITE);
    if (!fs.isOpened()) {
        Logger::error("Невозможно открыть XML файл БД для записи.");
        return false;
    }

    // Имена пользователей выступают в качестве тегов в структуре XML.
    // XML не разрешает тегам содержать пробелы или начинаться с цифры, 
    // поэтому имена жестко проверяются при регистрации.
    for (const auto& [u_name, u_data] : users_) {
        fs << u_name << "{";
        fs << "embedding" << u_data.embedding;
        fs << "pin" << u_data.pin;
        fs << "}";
    }
    fs.release();

    createBackup();

    return true;
}

// Добавление нового пользователя в оперативную память с последующим сохранением на диск.
bool UserDatabase::saveUser(const std::string& name, const cv::Mat& embedding, const std::string& pin) {
    users_[name] = { embedding.clone(), pin };
    return saveToDisk();
}

// Первичная загрузка пользователей из XML-файла в память при старте системы.
bool UserDatabase::loadAllUsers() {
    users_.clear();

    if (!fs::exists(dbFilePath_)) {
        // Если файла нет, пытаемся восстановить его из бэкапа.
        // Если бэкапа тоже нет (самый первый запуск), создаем пустой XML файл, 
        // чтобы избежать ошибок чтения при дальнейшей работе.
        if (!restoreFromBackup()) {
            Logger::info("База данных не найдена. Создание новой чистой БД...");
            cv::FileStorage fs(dbFilePath_, cv::FileStorage::WRITE);
            fs.release();
            return false;
        }
    }

    try {
        cv::FileStorage fs(dbFilePath_, cv::FileStorage::READ);
        if (!fs.isOpened()) {
            throw std::runtime_error("File is corrupted or locked");
        }

        // Обход всех корневых тегов XML файла.
        cv::FileNode root = fs.root();
        for (auto it = root.begin(); it != root.end(); ++it) {
            std::string name = (*it).name();
            cv::Mat emb;
            std::string pin = "";

            // Оператор чтения (>>) автоматически собирает матрицу cv::Mat обратно из текста, записанного в файле.
            (*it)["embedding"] >> emb;
            (*it)["pin"] >> pin;
            users_[name] = { emb, pin };
        }
        fs.release();

        Logger::info("Успешно загружено " + std::to_string(users_.size()) + " пользователей.");

        // Создание отдельной теневой копии базы при старте приложения.
        try {
            fs::path p(dbFilePath_);
            std::string startupBackup = (p.parent_path() / (p.stem().string() + "_startup" + p.extension().string())).string();
            fs::copy_file(dbFilePath_, startupBackup, fs::copy_options::overwrite_existing);
        }
        catch (const std::exception& e) {
            Logger::warning(std::string("ВНИМАНИЕ! Не удалось создать теневую копию БД при запуске: ") + e.what());
        }

        return !users_.empty();
    }
    catch (...) {
        // Перехват ошибок чтения. Повреждение файла возникает при отключении 
        // питания прямо в момент записи. В этом случае происходит откат к бэкапу.
        Logger::error("Файл БД поврежден!");
        if (restoreFromBackup()) {
            return loadAllUsers();
        }
        return false;
    }
}

// Поиск лица по базе. Возвращает имя и процент совпадения для самого похожего пользователя, 
// если результат превышает заданный порог threshold.
std::pair<std::string, float> UserDatabase::identify(const cv::Mat& unknownEmb, float threshold) {
    std::string bestName = "Unknown";
    float bestScore = 0.0f;

    // Поочередное сравнение вектора неизвестного лица со всеми векторами из базы.
    for (const auto& [name, storedData] : users_) {
        // Расчет математического сходства (косинусное расстояние).
        // Скалярное произведение векторов. Показывает степень их сонаправленности.
        float score = FaceRecognizer::cosineSimilarity(unknownEmb, storedData.embedding);

        if (score > bestScore) {
            bestScore = score;
            bestName = name;
        }
    }

    if (bestScore >= threshold) return { bestName, bestScore };
    return { "Unknown", bestScore };
}

// Поиск и возврат сохраненного хэша PIN-кода. Возвращает пустую строку, если пользователь не найден.
std::string UserDatabase::getUserPin(const std::string& name) {
    auto it = users_.find(name);
    if (it != users_.end()) return it->second.pin;
    return "";
}

// Извлечение массива имен всех зарегистрированных пользователей.
std::vector<std::string> UserDatabase::getAllUserNames() const {
    std::vector<std::string> names;
    for (const auto& pair : users_) names.push_back(pair.first);
    return names;
}

// Удаление учетной записи пользователя из оперативной памяти.
bool UserDatabase::deleteUser(const std::string& name, bool autoSave) {
    if (users_.erase(name)) {
        if (autoSave) return saveToDisk();
        return true;
    }
    return false;
}

// Замена PIN-кода у существующей учетной записи.
bool UserDatabase::updatePin(const std::string& name, const std::string& newPin, bool autoSave) {
    auto it = users_.find(name);
    if (it != users_.end()) {
        it->second.pin = newPin;
        if (autoSave) return saveToDisk();
        return true;
    }
    return false;
}

// Принудительное сохранение текущего состояния памяти на диск. 
// Вызывается вручную при массовых изменениях, если флаг autoSave был установлен в false. 
// Используется для того, чтобы при массовой перезаписи данных не обращаться каждый раз к БД, а один раз перезаписать все данные.
bool UserDatabase::saveState() {
    return saveToDisk();
}