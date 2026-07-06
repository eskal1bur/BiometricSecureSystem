#pragma once
#include <opencv2/opencv.hpp>
#include <string>

// Модуль графического интерфейса пользователя.
// Предоставляет набор изолированных функций для отрисовки графических элементов, 
// полупрозрачных панелей и форматированного текста.
namespace UI {
    // Отрисовка полупрозрачного прямоугольника.
    void drawOverlay(cv::Mat& frame, cv::Rect rect, cv::Scalar color, double alpha);

    // Вывод текста с контрастной теневой обводкой для обеспечения читаемости на любом фоне.
    void drawTextOutline(cv::Mat& frame, const std::string& text, cv::Point pos, cv::Scalar color, double scale = 0.5, int thickness = 1);

    // Автоматическое позиционирование текстового блока по центру горизонтальной оси.
    void drawTextCentered(cv::Mat& frame, const std::string& text, int y, cv::Scalar color, double scale = 1.0, int thickness = 2);

    // Формирование прицельной рамки с утолщёнными углами для визуального выделения лиц.
    void drawCorners(cv::Mat& frame, cv::Rect rect, cv::Scalar color, int thickness = 2, int lineLength = 20);

    // Комплексная отрисовка статических элементов интерфейса (панели, подсказки горячих клавиш).
    void drawMainHUD(cv::Mat& frame, int currentCamIndex);
}