#include "UI.h"
#include "ProjectSettings.h"

namespace UI {
    void drawOverlay(cv::Mat& frame, cv::Rect rect, cv::Scalar color, double alpha) {
        // Операция побитового И (&) пересекает заданный прямоугольник с физическими границами кадра.
        // Защищает от аварийного завершения программы при попытке выделения области за пределами кадра.
        rect &= cv::Rect(0, 0, frame.cols, frame.rows);

        if (rect.area() > 0) {
            cv::Mat roi = frame(rect);
            // Создание сплошной цветовой матрицы того же размера, что и целевая область.
            cv::Mat colorMat(roi.size(), CV_8UC3, color);
            // Линейное смешивание пикселей исходного кадра и цветовой матрицы 
            // на основе заданного коэффициента прозрачности (alpha).
            cv::addWeighted(colorMat, alpha, roi, 1.0 - alpha, 0.0, roi);
        }
    }

    void drawTextOutline(cv::Mat& frame, const std::string& text, cv::Point pos, cv::Scalar color, double scale, int thickness) {
        // Построение контура. Сначала отрисовывается черный текст с увеличенной толщиной (+2 пикселя),
        // затем поверх него накладывается основной цветной текст, формируя эффект обводки.
        //cv::putText(frame, text, pos, cv::FONT_HERSHEY_SIMPLEX, scale, cv::Scalar(0, 0, 0), thickness + 2); ВРЕМЕННО ОТКЛЮЧИЛ
        cv::putText(frame, text, pos, cv::FONT_HERSHEY_SIMPLEX, scale, color, thickness);
    }

    void drawTextCentered(cv::Mat& frame, const std::string& text, int y, cv::Scalar color, double scale, int thickness) {
        int baseline = 0;
        // Предварительное вычисление габаритов текстового блока в пикселях без его фактической отрисовки.
        // Необходимо для точного математического позиционирования начала строки.
        cv::Size textSize = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, scale, thickness, &baseline);
        cv::Point textOrg((frame.cols - textSize.width) / 2, y);
        drawTextOutline(frame, text, textOrg, color, scale, thickness);
    }

    void drawCorners(cv::Mat& frame, cv::Rect rect, cv::Scalar color, int thickness, int lineLength) {
        int x = rect.x, y = rect.y, w = rect.width, h = rect.height;
        // Отрисовка тонкого базового контура по всему периметру.
        cv::rectangle(frame, rect, color, 1);

        // Математическое построение 8 утолщенных отрезков, формирующих акцентированные углы рамки.
        cv::line(frame, cv::Point(x, y), cv::Point(x + lineLength, y), color, thickness);
        cv::line(frame, cv::Point(x, y), cv::Point(x, y + lineLength), color, thickness);

        cv::line(frame, cv::Point(x + w, y), cv::Point(x + w - lineLength, y), color, thickness);
        cv::line(frame, cv::Point(x + w, y), cv::Point(x + w, y + lineLength), color, thickness);

        cv::line(frame, cv::Point(x, y + h), cv::Point(x + lineLength, y + h), color, thickness);
        cv::line(frame, cv::Point(x, y + h), cv::Point(x, y + h - lineLength), color, thickness);

        cv::line(frame, cv::Point(x + w, y + h), cv::Point(x + w - lineLength, y + h), color, thickness);
        cv::line(frame, cv::Point(x + w, y + h), cv::Point(x + w, y + h - lineLength), color, thickness);
    }

    void drawMainHUD(cv::Mat& frame, int currentCamIndex) {
        // Отрисовка верхней информационной панели
        drawOverlay(frame, cv::Rect(0, 0, frame.cols, 50), cv::Scalar(20, 20, 20), 0.7);
        drawTextCentered(frame, "SECURE ACCESS CONTROL", 35, cv::Scalar(255, 255, 255), 0.7, 2);

        // Индикатор текущего видеопотока
        std::string camInfo = "CAM: " + std::to_string(currentCamIndex);
        drawTextOutline(frame, camInfo, cv::Point(frame.cols - 80, 35), cv::Scalar(0, 255, 255), 0.6, 2);

        // Отрисовка нижней панели с подсказками интерфейса
        drawOverlay(frame, cv::Rect(0, frame.rows - 80, frame.cols, 80), cv::Scalar(20, 20, 20), 0.5);
        
        if (ProjectSettings::DEBUG_MODE) {
            drawTextCentered(frame, "Auto-scan / Press [E]", frame.rows - 35, cv::Scalar(0, 255, 0), 0.6, 2);

            drawTextOutline(frame, "[N] Admin", cv::Point(10, frame.rows - 35), cv::Scalar(200, 200, 200), 0.5, 1);
            drawTextOutline(frame, "[C] Switch Camera", cv::Point(10, frame.rows - 15), cv::Scalar(200, 200, 200), 0.5, 1);
            drawTextOutline(frame, "[ESC] Exit", cv::Point(frame.cols - 130, frame.rows - 15), cv::Scalar(100, 100, 255), 0.5, 1);
            drawTextOutline(frame, "[U] Edit Users", cv::Point(frame.cols - 130, frame.rows - 35), cv::Scalar(100, 100, 255), 0.5, 1);
        } else {
            drawTextCentered(frame, "Face Auto-Scan Active", frame.rows - 35, cv::Scalar(0, 255, 0), 0.6, 2);
        }

    }
}