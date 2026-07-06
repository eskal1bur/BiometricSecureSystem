#include "AntiSpoofing.h"
#include <iostream>

// Инициализация списка членов класса. Сохранение переданного пути к модели во внутреннюю переменную.
AntiSpoofing::AntiSpoofing(const std::string& modelPath) : modelPath_(modelPath) {}

bool AntiSpoofing::init() {
    try {
        net_ = cv::dnn::readNetFromONNX(modelPath_);

        // Выбор CPU в качестве вычислительного бэкенда.
        // Передача данных на GPU для данной легковесной сети нецелесообразна 
        // из-за накладных расходов на копирование памяти.
        net_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
        net_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
    }
    catch (const std::exception& e) {
        std::cerr << "[AntiSpoofing] Error: " << e.what() << "\n";
        return false;
    }
    return !net_.empty();
}

float AntiSpoofing::getLivenessScore(const cv::Mat& faceROI) {
    if (faceROI.empty()) return 0.0f;

    cv::Mat blob;
    // Приведение изображения к фиксированному размеру 80x80 пикселей, 
    // который требуется для входного слоя модели MiniFASNet.
    cv::Size targetSize(80, 80);

    // Создаем блоб (нормализованный тензор). Масштабный коэффициент 1.0, mean subtraction (0,0,0)
    // Нейросети "не любят" работать с такими большими и смещенными в одну сторону цифрами. 
    // Им математически проще и быстрее думать, когда данные центрированы вокруг нуля (например, от -127 до 128).
    // В данном случае вычитание среднего отключено. Функция на требует передать туда хоть что-то, поэтому передаем нули, чтобы просто заглушить этот параметр.
    cv::dnn::blobFromImage(faceROI, blob, 1.0, targetSize, cv::Scalar(0, 0, 0), true, false);

    try {
        net_.setInput(blob);
        // Прямой проход нейросети.
        cv::Mat prob = net_.forward();

        // Выходной слой содержит сырые логиты. 
        // Применение функции Softmax (экспонента, деленная на сумму экспонент) 
        // для преобразования логитов в распределение вероятностей от 0.0 до 1.0.
        cv::Mat softmaxProb;
        cv::exp(prob, softmaxProb);
        float sum = (float)cv::sum(softmaxProb)[0];
        softmaxProb /= sum;

        // Возврат значения по индексу 1, который соответствует классу "Real Face".
        // Индексы 0 и 2 зарезервированы для классов "Fake".
        return softmaxProb.at<float>(0, 1);
    }
    catch (const std::exception& e) {
        // При возникновении ошибки инференса (например, поврежденный кадр) возвращается 0.0. 
        // Это блокирует доступ при системных сбоях.
        std::cerr << "[AntiSpoofing] Ошибка инференса модели: " << e.what() << "\n";
        return 0.0f;
    }
    catch (...) {
        std::cerr << "[AntiSpoofing] Неизвестная критическая ошибка нейросети!\n";
        return 0.0f;
    }
}

// Вспомогательный метод. Возвращает логический результат проверки на основе заданного порога.
bool AntiSpoofing::isReal(const cv::Mat& faceROI, float threshold) {
    return getLivenessScore(faceROI) >= threshold;
}