#pragma once
#include <opencv2/opencv.hpp>
#include <opencv2/objdetect.hpp>
#include "FaceDetector.h"

// Класс биометрической идентификации на базе архитектуры SFace.
// Отвечает за извлечение высокоуровневых признаков лица и генерацию нормализованного многомерного вектора (эмбеддинга).
class FaceRecognizer {
public:
    // Конструктор принимает системный путь к файлу весов модели.
    FaceRecognizer(const std::string& modelPath);

    // Загрузка графа вычислений нейросети в оперативную память.
    bool init();

    // Метод генерации биометрического вектора.
    // Включает в себя алгоритм предварительного геометрического выравнивания изображения по координатам глаз для повышения точности идентификации.
    cv::Mat extractEmbedding(const cv::Mat& frame, const FaceInfo& faceInfo);

    // Статический метод вычисления косинусного расстояния между двумя векторами.
    // Позволяет производить сравнение эталонов без инициализации объекта класса.
    static float cosineSimilarity(const cv::Mat& v1, const cv::Mat& v2);

private:
    std::string modelPath_; // Путь к файлу модели (.onnx)

    // Умный указатель OpenCV, автоматически управляющий памятью загруженной модели SFace.
    cv::Ptr<cv::FaceRecognizerSF> recognizer_;
};