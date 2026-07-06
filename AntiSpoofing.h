#pragma once
#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <string>

// Модуль защиты от презентационных атак (антиспуфинг).
// Анализирует текстуру кадра для отличия живого лица от фотографий или экранов устройств.
class AntiSpoofing {
public:
    // Конструктор принимает путь к файлу весов модели (.onnx).
    AntiSpoofing(const std::string& modelPath);

    // Инициализация нейросети в оперативной памяти.
    bool init();

    // Сравнивает вычисленную вероятность подлинности лица с порогом threshold.
    bool isReal(const cv::Mat& faceROI, float threshold = 0.50f);

    // Основной метод инференса. Принимает обрезанное изображение лица и 
    // возвращает вероятность принадлежности к классу "Живой человек" (от 0.0 до 1.0).
    float getLivenessScore(const cv::Mat& faceROI);

private:
    // Путь к файлу модели на диске, необходимый для загрузки графа нейросети в методе init().
    std::string modelPath_;

    // Внутренний объект модуля OpenCV DNN, хранящий архитектуру и веса нейросети.
    cv::dnn::Net net_;
};