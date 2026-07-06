#include "AuthManager.h"
#include "Logger.h"
#include "UI.h"
#include "ProjectSettings.h"
#include "Crypto.h"
#include <iostream>
#include <random>
#include <algorithm>
#include <cmath> 

// Конструктор класса AuthManager.
// Выполняет инициализацию внутренних ссылок на все аппаратно-программные модули системы.
// Использование списков инициализации гарантирует корректное связывание констант и ссылок.
AuthManager::AuthManager(FaceDetector& det, FaceRecognizer& rec,
    AntiSpoofing& spoof, UserDatabase& db, DoorController& door, const AppSettings& settings)
    : det_(det), rec_(rec), spoof_(spoof), db_(db), door_(door), settings_(settings) {}

// Метод извлечения области лица с дополнительным фоном (контекстом) для алгоритма AntiSpoofing.
// Нейросети выявления подделок требуется анализировать не только текстуру кожи, но и границы 
// объектов (например, края смартфона или рамку фотографии).
cv::Mat AuthManager::getFASBox(const cv::Mat& frame, cv::Rect face, float scale) {
    int w = frame.cols;
    int h = frame.rows;

    // Определение геометрического центра исходной рамки лица.
    int cx = face.x + face.width / 2;
    int cy = face.y + face.height / 2;

    // Выбор максимальной стороны (ширины или высоты) для формирования ровного квадрата.
    int s = (std::max)(face.width, face.height);

    // Вычисление итогового размера стороны квадрата с применением коэффициента масштабирования (scale).
    // Использование std::min гарантирует, что размер вырезаемой области не превысит физическое разрешение кадра.
    int side = (std::min)({ static_cast<int>(s * scale), w, h });

    // Вычисление координат левого верхнего угла новой области на основе центра.
    int x1 = cx - side / 2;
    int y1 = cy - side / 2;

    // Корректировка координат для предотвращения выхода за границы матрицы (ошибка Segmentation Fault).
    // Сдвиг отрицательных координат к нулю.
    if (x1 < 0) x1 = 0; if (y1 < 0) y1 = 0;

    // Сдвиг координат, превышающих ширину или высоту кадра, к максимальным допустимым значениям.
    if (x1 + side > w) x1 = w - side; if (y1 + side > h) y1 = h - side;

    // Возврат глубокой копии (clone) вырезанной области для предотвращения изменения исходного кадра.
    return frame(cv::Rect(x1, y1, side, side)).clone();
}

// Метод оценки размытия.
// Вычисляет дисперсию оператора Лапласа (второй производной матрицы изображения).
// Чем выше значение, тем больше четких границ (фокуса) присутствует на лице.
double AuthManager::calculateFocusScore(const cv::Mat& faceROI) {
    cv::Mat gray, laplacian, mean, stddev;
    cv::cvtColor(faceROI, gray, cv::COLOR_BGR2GRAY);
    cv::Laplacian(gray, laplacian, CV_64F);
    cv::meanStdDev(laplacian, mean, stddev);
    // Возвращатся квадрат стандартного отклонения (дисперсия)
    return stddev.at<double>(0, 0) * stddev.at<double>(0, 0);
}

// Метод валидации строки перед ее использованием в качестве ключа базы данных.
bool isValidUsername(const std::string& name) {
    if (name.empty()) return false;

    // В архитектуре БД имена пользователей используются как теги формата XML.
    // Согласно спецификации XML 1.0, имя тега обязано начинаться строго с латинской буквы.
    if (!((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= 'A' && name[0] <= 'Z'))) {
        return false;
    }

    // Последующие символы могут содержать только латиницу, цифры и нижние подчеркивания.
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        });
}

// Метод консольного взаимодействия для назначения или генерации случайного PIN-кода.
std::string AuthManager::handleUserPinSetup(const std::string& name) {
    // Выполнение запроса в базу на наличие пользователя с аналогичным ключом.
    // При обновлении биометрии существующего сотрудника возврат старого PIN-кода 
    // сохраняет работоспособность его текущего пропуска.
    std::string existingPin = db_.getUserPin(name);
    if (!existingPin.empty()) {
        Logger::setConsoleColor(14);
        std::cout << "[ВНИМАНИЕ] Пользователь '" << name << "' уже существует в базе.\n";
        std::cout << "Его биометрия будет обновлена, а старый PIN-код сохранен.\n";
        Logger::resetConsoleColor();
        return existingPin;
    }

    Logger::setConsoleColor(11);
    std::cout << "Введите " << ProjectSettings::PIN_LENGTH << "-значный PIN-код (или введите '0' для случайной генерации): ";
    Logger::resetConsoleColor();

    std::string pinInput;

    // Цикл валидации формата ввода.
    while (true) {
        std::getline(std::cin, pinInput);

        // Блок генерации криптографически безопасного псевдослучайного числа.
        if (pinInput == "0") {
            // Инициализация системного генератора энтропии для получения сида.
            std::random_device rd;
            // Использование алгоритма Вихря Мерсенна для генерации последовательности.
            std::mt19937 gen(rd());

            // Динамический расчет минимального и максимального значения PIN-кода.
            // Например, для длины 5: min = 10^4 (10000), max = 10^5 - 1 (99999).
            int minPin = static_cast<int>(std::pow(10, settings_.pinLength - 1));
            int maxPin = static_cast<int>(std::pow(10, settings_.pinLength)) - 1;

            // Задание равномерного распределения чисел в диапазоне.
            std::uniform_int_distribution<> distrib(minPin, maxPin);
            return std::to_string(distrib(gen));
        }

        // Проверка ручного ввода: соответствие длины и типа символов.
        if (pinInput.length() == settings_.pinLength && std::all_of(pinInput.begin(), pinInput.end(), ::isdigit)) {
            return pinInput;
        }

        Logger::setConsoleColor(12);
        std::cout << "Ошибка! Введите ровно " << ProjectSettings::PIN_LENGTH << " цифр (или '0' для авто-генерации): ";
        Logger::resetConsoleColor();
    }
}

// Основной метод обработки запроса на авторизацию.
// Реализует конвейер: захват кадров -> поиск лиц -> антиспуфинг -> верификация вектора -> 2FA -> открытие двери.
void AuthManager::processEntryRequest(CameraManager& cam) {
    cv::Mat frame;
    Logger::separator();
    Logger::info("Запрос на вход. Подготовка камеры...");

    // Цикл предварительной задержки.
    // Предоставляет время для стабилизации фокуса камеры и занятия пользователем корректной позиции. 
    auto startWait = std::chrono::steady_clock::now();
    while (true) {
        if (!cam.getFrame(frame)) break;
        cv::flip(frame, frame, 1);
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startWait).count();

        // Выход из цикла по достижении таймера prepareTimeMs.
        if (elapsed > settings_.prepareTimeMs) break;

        UI::drawOverlay(frame, cv::Rect(0, 0, frame.cols, frame.rows), cv::Scalar(0, 0, 0), 0.6);
        UI::drawTextCentered(frame, "HOLD STILL...", frame.rows / 2, cv::Scalar(0, 255, 255), 1.2, 2);
        cv::imshow("Secure Face Auth", frame);
        cv::waitKey(1);
    }

    Logger::info("Начало биометрического сканирования...");

    // Переменные для сбора статистики за весь цикл сканирования.
    int framesWithFace = 0; // Общее количество кадров, на которых нейросеть смогла найти лицо.
    int realVotes = 0;      // Количество кадров, прошедших проверку антиспуфинга (признанных живыми).
    std::vector<std::string> foundNames; // Массив всех распознанных имен. Используется для финального голосования.

    // Переменные для кэширования результатов биометрической идентификации.
    // Используются для реализации паттерна снижения частоты инференса.
    std::string cachedName = "Unknown";
    float cachedSimilarity = 0.0f;

    // Принцип нулевого доверия. Начальные значения устанавливаются в 0.0f 
    // (максимальная угроза/подделка). Система не доверяет кэшу до тех пор, 
    // пока не получит реальные данные от полных проходов нейросети.
    float lastScoreSmall = 0.0f;
    float lastScoreMedium = 0.0f;
    float lastScoreLarge = 0.0f;
    int fasScaleState = 0; // Переменная-счетчик

    // Флаг первичного прогрева.
    bool isFasCacheFilled = false;

    // Флаг принудительной отмены. Гарантирует, что при экстренном прерывании (ESC) 
    // система не попытается провести аналитику и выдать результат по обрывкам данных.
    bool isCancelled = false;

    for (int i = 0; i < settings_.scanFrames; i++) {
        // Попытка извлечения кадра из буфера менеджера камер. 
        // При обрыве связи цикл экстренно прерывается для предотвращения зависания потока.
        if (!cam.getFrame(frame)) break;

        // Зеркальное отражение матрицы изображения по горизонтали.
        // Обеспечивает эффект "зеркала" на экране, что интуитивно привычнее для пользователя.
        cv::flip(frame, frame, 1);

        // Передача матрицы кадра в нейросеть детекции лиц YuNet.
        auto faces = det_.detect(frame);

        // Сортировка вектора найденных лиц по площади ограничивающего прямоугольника.
        // Математически гарантирует анализ лица человека, находящегося ближе всего к объективу, 
        // отсекая случайных прохожих на заднем фоне.
        if (faces.size() > 1) {
            std::sort(faces.begin(), faces.end(), [](const FaceInfo& a, const FaceInfo& b) {
                return (a.rect.width * a.rect.height) > (b.rect.width * b.rect.height);
                });
        }

        // Динамическое вычисление пиксельной ширины полосы прогресса на основе текущего шага итерации.
        int barWidth = (frame.cols * (i + 1)) / settings_.scanFrames;
        UI::drawOverlay(frame, cv::Rect(0, frame.rows - 10, barWidth, 10), cv::Scalar(255, 255, 0), 0.8);

        // Последовательно отсекаем все аномалии кадра. Если срабатывает хотя бы 
        // одно условие ошибки, кадр бракуется, и выполнение уходит к cv::imshow.
        if (!faces.empty()) {
            cv::Rect face = faces[0].rect;

            // Вычисление относительного размера лица в кадре. 
            // Формирует гибкий геометрический коридор, не зависящий от разрешения матрицы камеры.
            float faceRatio = (float)face.width / frame.cols;

            // Вызов изолированного метода оценки оптической резкости (Blur Detection).
            double focusScore = calculateFocusScore(frame(face));

            // Блокировка сканирования при чрезмерном сближении с камерой.
            // Компенсирует нехватку контекстного фона (краёв) для нейросети AntiSpoofing.
            if (faceRatio > settings_.faceRatioMax) {
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "MOVE BACK!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);
            }
            // Блокировка сканирования издалека (недостаточная пиксельная плотность для SFace).
            else if (faceRatio < settings_.faceRatioMin) {
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "COME CLOSER!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);
            }
            // Отбраковка размытых кадров. 
            // Защищает от атаки экраном: хакеры часто подносят телефон вплотную к камере, 
            // чтобы размыть пиксельную сетку матрицы устройства.
            else if (focusScore < settings_.focusThreshold) {
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "OUT OF FOCUS!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);

                // Вывод текущей метрики фокуса на экран для калибровки линз в реальном времени.
                std::string blurTxt = "Focus: " + std::to_string((int)focusScore);
                UI::drawTextOutline(frame, blurTxt, cv::Point(face.x, face.y + face.height + 20), cv::Scalar(0, 255, 255), 0.5, 2);
            }
            else {
                // Код доходит только если лицо нужного размера и в пределах фокуса.
                framesWithFace++;

                // Динамическое распределение нагрузки.
                if (!isFasCacheFilled) {
                    // Этап прогрева. На первом валидном кадре система обязана честно 
                    // вычислить все три масштаба для заполнения кэша реальными данными.
                    lastScoreSmall = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleSmall));
                    lastScoreMedium = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleMedium));
                    lastScoreLarge = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleLarge));
                    isFasCacheFilled = true;
                }
                else {
                    // Этап "Карусели". На последующих кадрах вычислительная нагрузка снижается 
                    // ровно в 3 раза. Нейросеть анализирует только один масштаб за итерацию.
                    if (fasScaleState == 0) lastScoreSmall = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleSmall));
                    else if (fasScaleState == 1) lastScoreMedium = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleMedium));
                    else lastScoreLarge = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleLarge));

                    // Оператор % 3 закольцовывает счетчик масштабов (0 -> 1 -> 2 -> 0 ...)
                    fasScaleState = (fasScaleState + 1) % 3;
                }

                // Эффект "Токсичного кэша". Благодаря std::min, если любой из закэшированных 
                // масштабов обнаружил подделку на предыдущих микросекундах, он будет занижать
                // итоговую оценку, пока сам не обновится и не убедится, что угрозы нет.
                float livenessScore = (std::min)({ lastScoreSmall, lastScoreMedium, lastScoreLarge });

                // Ограничение оценки в пределах вероятностей от 0.0 до 1.0
                // для предотвращения сбоев при математических аномалиях слоя Softmax.
                livenessScore = std::clamp(livenessScore, 0.0f, 1.0f);

                // Извлечение 128D эмбеддинга и поиск по БД — тяжелые матричные операции.
                // Выполнение происходит только на первом кадре и далее каждый N-й валидный кадр.
                // Оператор остатка от деления (%) гарантирует периодичность вызова.
                if (framesWithFace % settings_.recognitionRate == 1) {
                    cv::Mat emb = rec_.extractEmbedding(frame, faces[0]);
                    auto res = db_.identify(emb, settings_.recognitionThreshold);
                    cachedName = res.first;
                    cachedSimilarity = res.second * 100.0f;
                }

                // Цветовая индикация графической рамки на основе результатов проверки антиспуфинга.
                cv::Scalar livenessColor = (livenessScore >= settings_.spoofThreshold) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255);

                // Блок условной отрисовки технической информации (Debug Mode)
                if (settings_.debugMode) {
                    UI::drawCorners(frame, face, livenessColor, 3, 20);

                    int realPercent = (int)(livenessScore * 100.0f);
                    int fakePercent = 100 - realPercent;

                    // Отрисовка текстовых показателей на экране с контрастной обводкой.
                    // Вывод Similarity использует кэшированное значение для плавности интерфейса без рывков.
                    UI::drawTextOutline(frame, "Real: " + std::to_string(realPercent) + "%", cv::Point(face.x, face.y - 30), cv::Scalar(0, 255, 0), 0.5, 2);
                    UI::drawTextOutline(frame, "Fake: " + std::to_string(fakePercent) + "%", cv::Point(face.x + 80, face.y - 30), cv::Scalar(0, 0, 255), 0.5, 2);
                    UI::drawTextOutline(frame, "Sim: " + std::to_string((int)cachedSimilarity) + "%", cv::Point(face.x, face.y - 10), cv::Scalar(255, 255, 255), 0.6, 2);
                }
                else {
                    // Минималистичный интерфейс для конечного пользователя (тонкая рамка без цифр)
                    UI::drawCorners(frame, face, livenessColor, 1, 15);
                }

                // Регистрация успешного кадра в финальной статистике сеанса авторизации.
                if (livenessScore >= settings_.spoofThreshold) {
                    realVotes++;

                    // Сохранение математической корректности алгоритма "Голосование большинством".
                    // На промежуточных (пропущенных) кадрах в статистику копируется результат 
                    // последнего успешного распознавания, сохраняя вес найденного лица в итоговой выборке.
                    foundNames.push_back(cachedName);
                }
            }
        } // Конец ветки валидации (!faces.empty())

        cv::imshow("Secure Face Auth", frame);

        // Обработка аппаратного прерывания (клавиша ESC - ASCII код 27).
        // Установка флага isCancelled блокирует выполнение аналитического блока внизу функции.
        if (cv::waitKey(1) == 27) {
            Logger::warning("Операция принудительно прервана пользователем.");
            isCancelled = true;
            break;
        }
    }

    // Отмена сканирования пользователем.
    if (isCancelled) {
        Logger::separator();
        return;
    }

    std::string resultText;
    cv::Scalar resultColor;

    // Валидация процесса сканирования на основе собранной статистики.
    // Если качественные лица присутствовали менее чем на трети кадров — отказ.
    if (framesWithFace < (settings_.scanFrames / 3)) {
        resultText = "FACE NOT DETECTED";
        resultColor = cv::Scalar(0, 165, 255);
        Logger::warning("Лицо не зафиксировано.");
    }
    else {
        // Вычисление процента кадров, признанных подлинными.
        float livenessRatio = (float)realVotes / framesWithFace;

        // Сравнение результата с заданным в конфигурации порогом безопасности Liveness.
        if (livenessRatio < settings_.livenessRatioThreshold) {
            resultText = "ACCESS DENIED (SPOOF)";
            resultColor = cv::Scalar(0, 0, 255);
            Logger::error("Обнаружена подделка.");
        }
        else {
            // Реализация алгоритма голосование большинством.
            // Подсчет частоты появления каждого распознанного имени.
            // Метод нивелирует случайные ошибки идентификации на нестандартных кадрах.
            std::map<std::string, int> counts;
            for (const auto& n : foundNames) counts[n]++;
            std::string bestName = "Unknown";
            int maxC = 0;
            for (const auto& p : counts) {
                if (p.second > maxC) { maxC = p.second; bestName = p.first; }
            }

            // Верификация результата: победитель голосования должен присутствовать минимум на 30% кадров.
            if (bestName == "Unknown" || maxC < (framesWithFace * 0.3)) {
                resultText = "UNKNOWN USER";
                resultColor = cv::Scalar(0, 0, 255);
                Logger::error("Лицо не найдено в базе.");
            }
            else {
                // Инициация двухфакторной аутентификации в графическом интерфейсе.
                Logger::warning("Лицо распознано: " + bestName + ". Ожидание PIN...");

                // Очистка внутреннего аппаратного буфера OpenCV от случайных нажатий, 
                // которые могли накопиться во время сканирования.
                while (cv::waitKey(1) != -1) {}

                std::string enteredPin = "";
                bool isPinCancelled = false;

                // Сохраняем "замороженный" кадр с лицом
                cv::Mat frozenFrame = frame.clone();

                // Цикл захвата нажатий клавиш напрямую из графического окна OpenCV.
                while (enteredPin.length() < settings_.pinLength) {

                    // Клонируем чистый замороженный кадр на каждой итерации.
                    // Если этого не сделать, при нажатии Backspace новые звездочки 
                    // будут рисоваться поверх старых, превращаясь в кашу.
                    cv::Mat displayFrame = frozenFrame.clone();

                    // Отрисовка плашки запроса PIN-кода
                    UI::drawOverlay(displayFrame, cv::Rect(0, displayFrame.rows / 2 - 50, displayFrame.cols, 100), cv::Scalar(0, 150, 255), 0.8);
                    UI::drawTextCentered(displayFrame, "ENTER PIN:", displayFrame.rows / 2 - 15, cv::Scalar(255, 255, 255), 1.0, 2);

                    // Формируется строка со звездочками и подчеркиваниями.
                    // Для длинных паролей (больше 5 символов) используется одинарный отступ вместо двойного.
                    std::string space = (settings_.pinLength > 5) ? " " : "  ";
                    std::string displayStr = "";
                    for (int j = 0; j < settings_.pinLength; ++j) {
                        if (j < enteredPin.length()) displayStr += "*" + space;
                        else displayStr += "_" + space;
                    }

                    // Алгоритм динамического масштабирования шрифта под ширину окна.
                    double fontScale = 1.2;
                    int thickness = 3;
                    int baseline = 0;

                    // Предварительное вычисление габаритов текста в пикселях при текущем масштабе.
                    cv::Size textSize = cv::getTextSize(displayStr, cv::FONT_HERSHEY_SIMPLEX, fontScale, thickness, &baseline);

                    // Цикличное уменьшение шрифта, если текст выходит за границы экрана (с учетом отступов 40px).
                    while (textSize.width > displayFrame.cols - 40 && fontScale > 0.4) {
                        fontScale -= 0.1;
                        thickness = (fontScale > 0.8) ? 3 : 2; // Уменьшение толщины для мелкого шрифта
                        textSize = cv::getTextSize(displayStr, cv::FONT_HERSHEY_SIMPLEX, fontScale, thickness, &baseline);
                    }

                    UI::drawTextCentered(displayFrame, displayStr, displayFrame.rows / 2 + 25, cv::Scalar(0, 255, 255), fontScale, thickness);
                    cv::imshow("Secure Face Auth", displayFrame);

                    // Чтение нажатий клавиш
                    char key = (char)cv::waitKey(30);

                    if (key >= '0' && key <= '9') {
                        enteredPin += key; // Если нажата цифра — добавляем в пароль
                    }
                    else if (key == 8 || key == 127) {
                        // Обработка Backspace (код 8 в Windows, 127 в Linux) для стирания
                        if (!enteredPin.empty()) enteredPin.pop_back();
                    }
                    else if (key == 27) {
                        // Обработка ESC для принудительной отмены ввода
                        isPinCancelled = true;
                        break;
                    }
                }

                // Возвращаем чистый кадр в главную переменную, чтобы последующие 
                // анимации (WELCOME / WRONG PIN) ложились поверх него красиво
                frame = frozenFrame;

                // Если пользователь нажал ESC
                if (isPinCancelled || enteredPin.length() < settings_.pinLength) {
                    Logger::warning("Ввод PIN-кода прерван пользователем.");
                    Logger::separator();
                    return; // Возврат в главный цикл сканирования AppCore
                }

                std::string correctPin = db_.getUserPin(bestName);

                // Верификация хэш-сумм PIN-кода для предотвращения утечки паролей из памяти.
                if (Crypto::hashSHA256(enteredPin) == correctPin && !correctPin.empty()) {
                    resultText = "WELCOME!";
                    resultColor = cv::Scalar(0, 200, 0);
                    Logger::success("PIN-код принят. Дверь открыта!");

                    // Асинхронная передача управляющего сигнала на класс аппаратного реле.
                    door_.triggerOpen();
                }
                else {
                    resultText = "WRONG PIN";
                    resultColor = cv::Scalar(0, 0, 255);
                    Logger::error("Неверный PIN-код!");
                }
            }
        }
    }

    Logger::separator();

    // Отрисовка финального статуса на заданное количество кадров.
    // Блокирует интерфейс, предоставляя пользователю время для визуального ознакомления с результатом.
    for (int i = 0; i < 90; i++) {
        if (!cam.getFrame(frame)) break;
        cv::flip(frame, frame, 1);
        UI::drawOverlay(frame, cv::Rect(0, frame.rows / 2 - 40, frame.cols, 80), resultColor, 0.7);
        UI::drawTextCentered(frame, resultText, frame.rows / 2 + 10, cv::Scalar(255, 255, 255), 1.0, 2);
        cv::imshow("Secure Face Auth", frame);
        cv::waitKey(30);
    }
}

// Метод захвата биометрии и внесения нового пользователя в систему.
// Отличается от процесса авторизации повышенными требованиями к качеству кадров 
// и алгоритмом усреднения векторов признаков.
void AuthManager::processRegistrationRequest(CameraManager& cam) {
    Logger::separator();

    Logger::setConsoleColor(11);
    std::cout << ">>> РЕЖИМ РЕГИСТРАЦИИ <<<\n";
    Logger::resetConsoleColor();
    std::cout << "Введите пароль доступа: ";

    // Очистка буфера клавиатуры перед запросом мастер-пароля.
    Logger::clearKeyboardBuffer();

    std::string pwd;
    std::getline(std::cin, pwd);

    if (Crypto::hashSHA256(pwd) != settings_.adminPassword) {
        Logger::error("Неверный пароль администратора!");
        Logger::separator();
        return;
    }

    cv::Mat frame;
    Logger::info("Подготовка камеры...");
    auto startWait = std::chrono::steady_clock::now();
    while (true) {
        if (!cam.getFrame(frame)) break;
        cv::flip(frame, frame, 1);

        // Расчет времени, прошедшего с момента запуска цикла ожидания.
        // Выход из цикла происходит автоматически по истечении параметра prepareTimeMs.
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startWait).count();
        if (elapsed > settings_.prepareTimeMs) break;

        UI::drawOverlay(frame, cv::Rect(0, 0, frame.cols, frame.rows), cv::Scalar(0, 0, 0), 0.6);
        UI::drawTextCentered(frame, "GET READY...", frame.rows / 2 - 20, cv::Scalar(255, 255, 255), 1.2, 2);
        cv::imshow("Secure Face Auth", frame);
        cv::waitKey(1);
    }

    // Переменные для контроля качества собранных данных при регистрации.
    int validFrames = 0;   // Кадры, прошедшие проверку на антиспуфинг.
    int tooFarFrames = 0;  // Кадры, отбракованные из-за дистанции.
    int lostFrames = 0;    // Кадры, на которых детектор не нашел лица.
    int fasScaleState = 0; // Переменная счётчик

    // Вектор для агрегации биометрических матриц (эмбеддингов) со всех успешных кадров.
    std::vector<cv::Mat> embeddings;

    // Принцип нулевого доверия. Начальные значения устанавливаются в 0.0f 
    // (максимальная угроза/подделка). Система не доверяет кэшу до тех пор, 
    // пока не получит реальные данные от полных проходов нейросети.
    float lastScoreSmall = 0.0f;
    float lastScoreMedium = 0.0f;
    float lastScoreLarge = 0.0f;

    // Флаг первичного прогрева предотвращает уязвимость холодного старта.
    bool isFasCacheFilled = false;

    // Флаг принудительной отмены операции пользователем.
    bool isCancelled = false;

    Logger::info("Сбор биометрии...");

    // Основной цикл захвата биометрических параметров. 
    // Количество итераций задается параметром scanFrames.
    for (int i = 0; i < settings_.scanFrames; i++) {
        // Извлечение актуального кадра из буфера менеджера камер. 
        // При обрыве связи цикл экстренно прерывается.
        if (!cam.getFrame(frame)) break;

        // Зеркальное отражение матрицы изображения по горизонтали
        cv::flip(frame, frame, 1);

        // Передача матрицы кадра в нейросеть детекции лиц.
        auto faces = det_.detect(frame);

        // Использование лямбда-выражения для сортировки массива обнаруженных лиц 
        // по площади ограничивающего прямоугольника по убыванию.
        // Вычисление производится умножением ширины на высоту (rect.width * rect.height).
        // Сортировка гарантирует перенос самого крупного лица (находящегося ближе всего к камере) 
        // в индекс 0, отсекая случайные лица на заднем фоне.
        if (faces.size() > 1) {
            std::sort(faces.begin(), faces.end(), [](const FaceInfo& a, const FaceInfo& b) {
                return (a.rect.width * a.rect.height) > (b.rect.width * b.rect.height);
                });
        }

        // Динамическое вычисление ширины индикатора прогресса 
        // на основе доли пройденных итераций цикла.
        int barWidth = (frame.cols * (i + 1)) / settings_.scanFrames;
        UI::drawOverlay(frame, cv::Rect(0, frame.rows - 10, barWidth, 10), cv::Scalar(0, 255, 0), 0.8);

        // Последовательно отбраковывается кадр при малейших аномалиях.
        if (faces.empty()) {
            lostFrames++;
            UI::drawTextCentered(frame, "FACE LOST!", frame.rows / 2, cv::Scalar(0, 0, 255), 1.0, 2);
        }
        else if (faces.size() > 1) {
            // Блокировка при обнаружении нескольких лиц в кадре.
            // Гарантирует, что биометрический эталон будет привязан к единственному субъекту.
            lostFrames++;
            UI::drawOverlay(frame, cv::Rect(0, 0, frame.cols, frame.rows), cv::Scalar(0, 0, 255), 0.3);
            UI::drawTextCentered(frame, "MULTIPLE FACES DETECTED!", frame.rows / 2, cv::Scalar(0, 0, 255), 1.0, 3);
        }
        else {
            cv::Rect face = faces[0].rect;

            // Вычисление относительного размера лица в кадре. 
            // Формирует гибкий геометрический коридор, не зависящий от разрешения матрицы камеры.
            float faceRatio = (float)face.width / frame.cols;

            // Вызов изолированного метода оценки блюра.
            double focusScore = calculateFocusScore(frame(face));

            if (faceRatio > settings_.faceRatioMax) {
                // Блокировка записи при аномально близком расположении лица (отсутствии фона).
                tooFarFrames++;
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "MOVE BACK!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);
            }
            else if (faceRatio < settings_.faceRatioMin) {
                // Отсев лиц, находящихся за пределами эффективной дистанции распознавания.
                // Инкрементация счетчика бракованных кадров по причине большой дистанции.
                tooFarFrames++;
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "COME CLOSER!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);
            }
            else if (focusScore < settings_.focusThreshold) {
                // Отбраковка размытых кадров (Blur Detection).
                // Инкрементация счетчика кадров с полной потерей качества (приравнивается к потере лица).
                lostFrames++;
                UI::drawCorners(frame, face, cv::Scalar(0, 165, 255), 2, 10);
                UI::drawTextCentered(frame, "OUT OF FOCUS!", face.y - 15, cv::Scalar(0, 165, 255), 0.7, 2);
            }
            else {
                // Код доходит сюда, только если лицо нужного размера и в пределах фокуса.

                // Динамическое распределение нагрузки.
                if (!isFasCacheFilled) {
                    // Этап прогрева. На первом валидном кадре система обязана честно 
                    // вычислить все три масштаба.
                    lastScoreSmall = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleSmall));
                    lastScoreMedium = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleMedium));
                    lastScoreLarge = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleLarge));
                    isFasCacheFilled = true;
                }
                else {
                    // На последующих кадрах вычислительная нагрузка снижается ровно в 3 раза.
                    // Нейросеть анализирует только один масштаб за итерацию, обновляя соответствующий кэш.
                    if (fasScaleState == 0) {
                        lastScoreSmall = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleSmall));
                    }
                    else if (fasScaleState == 1) {
                        lastScoreMedium = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleMedium));
                    }
                    else {
                        lastScoreLarge = spoof_.getLivenessScore(getFASBox(frame, face, settings_.fasScaleLarge));
                    }
                    // Увеличиваем счетчик на 1. 
                    // Оператор % 3 делает так, чтобы после 2 счетчик снова стал 0 (0 -> 1 -> 2 -> 0 -> 1...)
                    fasScaleState = (fasScaleState + 1) % 3;
                }

                // Использование std::min формирует эффект токсичного кэша.
                // Если на предыдущем кадре широкий масштаб (3.5x) обнаружил подделку (оценка 0.1),
                // это значение сохранится в кэше и будет занижать итоговую оценку 
                // двух следующих кадров, обеспечивая отбраковку презентационной атаки.
                float livenessScore = (std::min)({ lastScoreSmall, lastScoreMedium, lastScoreLarge });

                // Жесткое ограничение оценки в пределах вероятностей от 0.0 до 1.0.
                livenessScore = std::clamp(livenessScore, 0.0f, 1.0f);

                // Цветовое кодирование графической рамки на основе результатов проверки.
                cv::Scalar livenessColor = (livenessScore >= settings_.spoofThreshold) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255);
                // Блок условной отрисовки технической информации (Debug Mode)
                if (settings_.debugMode) {
                    UI::drawCorners(frame, face, livenessColor, 3, 20);

                    int realPercent = (int)(livenessScore * 100.0f);
                    int fakePercent = 100 - realPercent;

                    std::string realTxt = "Real: " + std::to_string(realPercent) + "%";
                    std::string fakeTxt = "Fake: " + std::to_string(fakePercent) + "%";

                    UI::drawTextOutline(frame, realTxt, cv::Point(face.x, face.y - 30), cv::Scalar(0, 255, 0), 0.5, 2);
                    UI::drawTextOutline(frame, fakeTxt, cv::Point(face.x + 80, face.y - 30), cv::Scalar(0, 0, 255), 0.5, 2);
                }
                else {
                    // Минималистичный интерфейс для конечного пользователя (тонкая рамка без цифр)
                    UI::drawCorners(frame, face, livenessColor, 1, 15);
                }

                if (livenessScore >= settings_.spoofThreshold) {
                    validFrames++;
                    UI::drawTextCentered(frame, "SCANNING: REAL FACE", 40, cv::Scalar(0, 255, 0), 0.7, 2);

                    // В отличие от модуля AntiSpoofing, нейросеть извлечения признаков SFace 
                    // вызывается строго на каждом кадре. Это необходимо для сбора максимально 
                    // полной выборки и последующего вычисления "идеального математического центроида", 
                    // компенсирующего микромимику и артефакты освещения.
                    embeddings.push_back(rec_.extractEmbedding(frame, faces[0]));
                }
                else {
                    UI::drawTextCentered(frame, "SPOOF DETECTED!", 40, cv::Scalar(0, 0, 255), 0.7, 2);
                }
            } // Конец блока Payload
        } // Конец блока валидации

        cv::imshow("Secure Face Auth", frame);

        // Обработка аппаратного прерывания (клавиша ESC - ASCII код 27).
        // Установка флага isCancelled блокирует дальнейшую обработку бракованных данных.
        if (cv::waitKey(1) == 27) {
            Logger::warning("Операция принудительно прервана администратором.");
            isCancelled = true;
            break;
        }
    }

    // Блокировка сохранения некорректных данных при отмене.
    if (isCancelled) {
        Logger::separator();
        return;
    }

    // Вычисление итогового соотношения кадров, пригодных для формирования эталона.
    float quality = (float)validFrames / settings_.scanFrames;

    std::string failReason = "";
    // Архитектурно установленные повышенные требования к качеству данных при регистрации.
    // Ограничение гарантирует запись в БД эталонного вектора высокой точности без шумов.
    if (lostFrames >= (settings_.scanFrames / 3)) {
        failReason = "FACE NOT DETECTED";
        Logger::error("Регистрация отклонена: Лицо потеряно из кадра.");
    }
    else if (tooFarFrames >= (settings_.scanFrames / 3)) {
        failReason = "BAD POSITION";
        Logger::error("Регистрация отклонена: Пользователь не удерживал лицо в зоне сканирования.");
    }
    else if (quality < settings_.livenessRatioThreshold) {
        failReason = "SPOOF DETECTED";
        Logger::error("Регистрация отклонена: Подозрение на подделку. Живых кадров: " + std::to_string((int)(quality * 100)) + "%");
    }

    // Обработка успешной валидации биометрических данных.
    if (failReason.empty()) {
        Logger::success("Личность подтверждена.");

        if (cam.getFrame(frame)) {
            cv::flip(frame, frame, 1);
            UI::drawOverlay(frame, cv::Rect(0, frame.rows / 2 - 50, frame.cols, 100), cv::Scalar(0, 150, 0), 0.8);
            UI::drawTextCentered(frame, "BIOMETRICS SAVED!", frame.rows / 2 - 10, cv::Scalar(255, 255, 255), 1.0, 2);
            UI::drawTextCentered(frame, "FINISH SETUP IN CONSOLE", frame.rows / 2 + 30, cv::Scalar(0, 255, 255), 0.7, 2);
            cv::imshow("Secure Face Auth", frame);
            cv::waitKey(1);
        }

        Logger::setConsoleColor(11);
        std::cout << "Введите имя пользователя (латиницей, без пробелов): ";
        Logger::resetConsoleColor();

        std::string name;
        while (true) {
            std::getline(std::cin, name);

            if (isValidUsername(name)) break;

            Logger::setConsoleColor(12);
            std::cout << "[Ошибка] Имя должно начинаться с буквы и содержать только английские символы или цифры!\n";
            std::cout << "Повторите ввод: ";
            Logger::resetConsoleColor();
        }

        std::string finalPin = handleUserPinSetup(name);

        // Усреднение матриц эмбеддингов.
        // Массив векторов, полученных с разных кадров, суммируется и делится на их общее количество.
        // Результат представляет собой усредненный эталон, компенсирующий артефакты отдельных кадров 
        // (изменение освещенности, микромимика, искажения камеры).
        cv::Mat finalEmbedding = embeddings[0].clone();
        for (size_t i = 1; i < embeddings.size(); ++i) finalEmbedding += embeddings[i];
        finalEmbedding /= (float)embeddings.size();

        // Передача сформированного вектора и захэшированного PIN-кода в компонент БД.
        db_.saveUser(name, finalEmbedding, Crypto::hashSHA256(finalPin));

        // Принудительная перезагрузка базы данных в память обеспечивает немедленную 
        // возможность авторизации нового пользователя без перезапуска системы.
        db_.loadAllUsers();
        Logger::success("Пользователь '" + name + "' успешно сохранен.");

        Logger::setConsoleColor(10);
        std::cout << "\n========================================================\n";
        std::cout << "  ВАШ ПЕРСОНАЛЬНЫЙ PIN-КОД: " << finalPin << "\n";
        std::cout << "========================================================\n\n";
        Logger::resetConsoleColor();

    }
    else {
        // Отрисовка отказа при неудовлетворительном качестве данных.
        for (int i = 0; i < 90; i++) {
            if (cam.getFrame(frame)) {
                cv::flip(frame, frame, 1);
                UI::drawOverlay(frame, cv::Rect(0, frame.rows / 2 - 50, frame.cols, 100), cv::Scalar(0, 0, 255), 0.7);
                UI::drawTextCentered(frame, "REGISTRATION FAILED", frame.rows / 2 - 10, cv::Scalar(255, 255, 255), 1.0, 2);
                UI::drawTextCentered(frame, failReason, frame.rows / 2 + 30, cv::Scalar(0, 255, 255), 0.7, 2);
                cv::imshow("Secure Face Auth", frame);
                cv::waitKey(30);
            }
        }
    }
    Logger::separator();
}