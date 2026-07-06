#include "FaceRecognizer.h"
#include <iostream>

// Инициализация объекта. Сохранение пути к модели.
FaceRecognizer::FaceRecognizer(const std::string& modelPath) : modelPath_(modelPath) {}

bool FaceRecognizer::init() {
    try {
        // Создание объекта модели SFace. 
        recognizer_ = cv::FaceRecognizerSF::create(modelPath_, "");
    }
    catch (const std::exception& e) {
        std::cerr << "[Recognizer] Error: FaceRecognizer initialization failed. Exception: " << e.what() << "\n";
        return false;
    }
    return recognizer_ != nullptr;
}

cv::Mat FaceRecognizer::extractEmbedding(const cv::Mat& frame, const FaceInfo& faceInfo) {
    // Защищает программу от вылета, если с камеры или из-за сетевой ошибки 
    // пришла пустая картинка.
    if (frame.empty()) return cv::Mat();

    // Упаковка координат лица в специальный массив.
    // Встроенная функция OpenCV для выравнивания лица строго требует передавать данные 
    // в виде одной строки из 15 чисел. Сюда входят: координаты прямоугольной рамки (4 числа), 
    // координаты 5 ключевых точек лица (10 чисел) и уровень уверенности детектора (1 число).
    float data[15] = {
        (float)faceInfo.rect.x, (float)faceInfo.rect.y, (float)faceInfo.rect.width, (float)faceInfo.rect.height,
        faceInfo.rightEye.x, faceInfo.rightEye.y,
        faceInfo.leftEye.x, faceInfo.leftEye.y,
        faceInfo.nose.x, faceInfo.nose.y,
        faceInfo.rightMouth.x, faceInfo.rightMouth.y,
        faceInfo.leftMouth.x, faceInfo.leftMouth.y,
        1.0f // Заглушка (этого требует архитектура функции)
    };
    // Конвертация обычного массива C++ в формат библиотеки OpenCV.
    // Создается матрица (1 строка на 15 колонок) с дробными числами (CV_32F).
    // Это необходимо, так как функция alignCrop не умеет читать стандартные массивы 
    // и строго требует передачи координат в виде объекта cv::Mat.
    cv::Mat faceBox(1, 15, CV_32F, data);

    cv::Mat alignedFace, embedding;

    try {
        // Идеальное геометрическое выравнивание.
        // Родная функция SFace сама берет 5 точек лица, вычисляет нужный угол, 
        // поворачивает картинку так, чтобы глаза были строго на одной горизонтальной прямой, 
        // и вырезает лицо в стандартный квадрат размером 112x112 пикселей.
        recognizer_->alignCrop(frame, faceBox, alignedFace);

        // Извлечение биометрического вектора.
        // Нейросеть читает выровненное лицо и превращает его уникальные черты 
        // в набор из 128 чисел (эмбеддинг). 
        recognizer_->feature(alignedFace, embedding);
    }
    catch (...) {
        // Если при выравнивании или работе нейросети произошел сбой, 
        // возвращаем пустую матрицу. Основной цикл программы просто проигнорирует 
        // этот бракованный кадр и возьмет с камеры следующий.
        return cv::Mat();
    }

    return embedding;
}

float FaceRecognizer::cosineSimilarity(const cv::Mat& v1, const cv::Mat& v2) {
    // Вычисление косинусного сходства между двумя эмбеддингами.
    // Защита от деления на ноль встроена за счет проверки длины векторов.
    // Результат варьируется от -1.0 (полностью разные) до 1.0 (идентичные).
    double norm1 = cv::norm(v1);
    double norm2 = cv::norm(v2);
    if (norm1 == 0 || norm2 == 0) return 0.0f;

    return v1.dot(v2) / (norm1 * norm2);
}