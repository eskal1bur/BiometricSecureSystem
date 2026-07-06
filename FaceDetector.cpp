#include "FaceDetector.h"
#include <iostream>

// Инициализация объекта детектора.
FaceDetector::FaceDetector(const std::string& modelPath, int inputWidth, int inputHeight, float confThreshold)
    : modelPath_(modelPath), inputWidth_(inputWidth), inputHeight_(inputHeight), confThreshold_(confThreshold) {}

bool FaceDetector::init() {
    try {
        // Инициализация нейросети YuNet через встроенный модуль OpenCV Face.
        detector_ = cv::FaceDetectorYN::create(
            modelPath_, "", cv::Size(inputWidth_, inputHeight_),
            confThreshold_, // Базовый порог уверенности (confidence)
            0.3f,           // Порог NMS (Non-Maximum Suppression) для удаления дублирующихся рамок одного лица
            5000            // Лимит на максимальное количество обрабатываемых лиц в кадре
        );
    }
    catch (const std::exception& e) {
        std::cerr << "[Detector] Error: YuNet initialization failed. Exception: " << e.what() << "\n";
        return false;
    }
    // Проверка успешности выделения памяти под объект детектора.
    return detector_ != nullptr;
}

// Основной метод инференса детектора.
// Выполняет прямой проход нейросети по переданному кадру и формирует структурированный массив найденных лиц.
std::vector<FaceInfo> FaceDetector::detect(const cv::Mat& frame) {
    std::vector<FaceInfo> faces;
    if (frame.empty()) return faces;

    cv::Mat detections;
    // Динамическая адаптация входного размера тензора под текущее разрешение кадра.
    // Обязательный шаг для корректной работы сверточных слоев YuNet при изменении пропорций окна.
    detector_->setInputSize(frame.size());

    // Прямой проход нейросети. Результаты инференса записываются в матрицу detections.
    detector_->detect(frame, detections);

    // Парсинг выходного тензора модели.
    for (int i = 0; i < detections.rows; i++) {
        // Извлечение вероятности обнаружения лица. В YuNet она находится по индексу 14.
        float confidence = detections.at<float>(i, 14);

        // Фильтрация результатов, не прошедших заданный порог уверенности.
        if (confidence >= confThreshold_) {
            // Извлечение координат ограничивающего прямоугольника.
            int x = static_cast<int>(detections.at<float>(i, 0));
            int y = static_cast<int>(detections.at<float>(i, 1));
            int w = static_cast<int>(detections.at<float>(i, 2));
            int h = static_cast<int>(detections.at<float>(i, 3));

            cv::Rect faceRect(x, y, w, h);

            // Операция побитового И (&) пересекает рамку лица с физическими границами кадра.
            // Предотвращает выход координат в отрицательную зону или за пределы матрицы,
            // что исключает возникновение ошибки Segmentation Fault при последующей обрезке.
            faceRect = faceRect & cv::Rect(0, 0, frame.cols, frame.rows);

            // Сохранение объекта, если после обрезки рамка сохранила валидные размеры.
            if (faceRect.width > 0 && faceRect.height > 0) {
                FaceInfo info;
                info.rect = faceRect;
                // Извлечение координат ключевых точек согласно спецификации.
                info.rightEye = cv::Point2f(detections.at<float>(i, 4), detections.at<float>(i, 5));
                info.leftEye = cv::Point2f(detections.at<float>(i, 6), detections.at<float>(i, 7));
                info.nose = cv::Point2f(detections.at<float>(i, 8), detections.at<float>(i, 9));
                info.rightMouth = cv::Point2f(detections.at<float>(i, 10), detections.at<float>(i, 11));
                info.leftMouth = cv::Point2f(detections.at<float>(i, 12), detections.at<float>(i, 13));

                faces.push_back(info);
            }
        }
    }
    return faces;
}