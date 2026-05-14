#include "imagepreprocessor.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iostream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
std::string buildTimestampName() {
    const std::time_t now = std::time(nullptr);
    tm localTime {};
#ifdef _WIN32
    localtime_s(&localTime, &now);
#else
    localtime_r(&now, &localTime);
#endif

    char buffer[32] = {0};
    std::strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", &localTime);
    return std::string(buffer);
}
}

ImagePreprocessor::ImagePreprocessor() : m_outputDir("D:/clearpng") {
    createOutputDirectory();
}

void ImagePreprocessor::setOutputDir(const std::string& dir) {
    m_outputDir = dir;
    createOutputDirectory();
}

void ImagePreprocessor::createOutputDirectory() {
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesA(m_outputDir.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryA(m_outputDir.c_str(), nullptr)) {
            std::cout << "Create output directory failed: " << m_outputDir
                      << ", error=" << GetLastError() << std::endl;
        }
    }
#endif
}

std::string ImagePreprocessor::getProcessedPath() {
    return m_processedPath;
}

cv::Mat ImagePreprocessor::enhanceForText(const cv::Mat& src) {
    cv::Mat gray;
    if (src.channels() == 3) {
        cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = src.clone();
    }

    // 轻度Gamma校正，保留文字细节（降低gamma值避免过度增强）
    cv::Mat gammaCorrected;
    const double gamma = 1.1;  // 降低gamma值，温和增强对比度
    gray.convertTo(gammaCorrected, CV_32F, 1.0 / 255.0);
    cv::pow(gammaCorrected, gamma, gammaCorrected);
    gammaCorrected.convertTo(gammaCorrected, CV_8U, 255.0);

    cv::Mat normalized;
    cv::normalize(gammaCorrected, normalized, 0, 255, cv::NORM_MINMAX);

    // 降低CLAHE强度，避免过度增强导致文字丢失
    cv::Mat claheResult;
    cv::Ptr<cv::CLAHE> clahe = cv::createCLAHE(1.5, cv::Size(16, 16));  // 降低clipLimit，增大tileGridSize
    clahe->apply(normalized, claheResult);

    // 轻度锐化，保护文字边缘不被破坏
    cv::Mat sharpened;
    cv::GaussianBlur(claheResult, sharpened, cv::Size(0, 0), 1.5);
    cv::addWeighted(claheResult, 1.2, sharpened, -0.2, 0, sharpened);

    return sharpened;
}

cv::Mat ImagePreprocessor::denoise(const cv::Mat& src) {
    cv::Mat gray;
    if (src.channels() == 3) {
        cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = src.clone();
    }

    // 降低去噪强度，保留文字细节
    cv::Mat nlm;
    cv::fastNlMeansDenoising(gray, nlm, 10.0f, 5, 15);

    cv::Mat bilateral;
    cv::bilateralFilter(nlm, bilateral, 5, 30, 30);

    return bilateral;
}

cv::Mat ImagePreprocessor::binarize(const cv::Mat& src) {
    cv::Mat gray;
    if (src.channels() == 3) {
        cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = src.clone();
    }

    // 温和Gamma校正，保留文字细节
    cv::Mat gammaCorrected;
    const double gamma = 1.05;  // 非常温和的gamma校正
    gray.convertTo(gammaCorrected, CV_32F, 1.0 / 255.0);
    cv::pow(gammaCorrected, gamma, gammaCorrected);
    gammaCorrected.convertTo(gammaCorrected, CV_8U, 255.0);

    // 使用更保守的自适应阈值参数，避免文字丢失
    // 增大blockSize，减小C值，更适合模糊文字识别
    cv::Mat adaptiveBinary;
    cv::adaptiveThreshold(
        gammaCorrected, adaptiveBinary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
        cv::THRESH_BINARY, 25, 3);  // 增大blockSize，减小C值

    return adaptiveBinary;
}

cv::Mat ImagePreprocessor::cleanBinaryNoise(const cv::Mat& binary) {
    cv::Mat cleaned = binary.clone();
    // 使用更小的内核，减少形态学操作强度
    cv::Mat openKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 1));
    cv::Mat closeKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(2, 2));
    cv::morphologyEx(cleaned, cleaned, cv::MORPH_OPEN, openKernel);
    cv::morphologyEx(cleaned, cleaned, cv::MORPH_CLOSE, closeKernel);
    // 不使用中值滤波，避免过度模糊
    return cleaned;
}

double ImagePreprocessor::calculateSkewAngle(const cv::Mat& img) {
    cv::Mat gray;
    if (img.channels() == 3) {
        cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = img.clone();
    }

    cv::Mat inverted;
    cv::bitwise_not(gray, inverted);

    std::vector<cv::Point> points;
    cv::findNonZero(inverted, points);
    if (points.size() < 32) {
        return 0.0;
    }

    const cv::RotatedRect box = cv::minAreaRect(points);
    double angle = box.angle;
    if (angle < -45.0) {
        angle += 90.0;
    } else if (angle > 45.0) {
        angle -= 90.0;
    }

    if (std::abs(angle) > 0.3 && std::abs(angle) < 25.0) {
        return angle;
    }
    return calculateSkewAngleByHough(gray);
}

double ImagePreprocessor::calculateSkewAngleByHough(const cv::Mat& gray) {
    cv::Mat edges;
    cv::Canny(gray, edges, 50, 150, 3);

    std::vector<cv::Vec4i> lines;
    cv::HoughLinesP(edges, lines, 1, CV_PI / 180.0, 80, 60, 10);
    if (lines.empty()) {
        return 0.0;
    }

    std::vector<double> angles;
    for (const auto& line : lines) {
        const double dx = line[2] - line[0];
        const double dy = line[3] - line[1];
        if (std::abs(dx) < 1.0) {
            continue;
        }
        const double angle = std::atan2(dy, dx) * 180.0 / CV_PI;
        if (std::abs(angle) < 20.0) {
            angles.push_back(angle);
        }
    }

    if (angles.empty()) {
        return 0.0;
    }

    std::sort(angles.begin(), angles.end());
    const size_t mid = angles.size() / 2;
    const double median = (angles.size() % 2 == 0)
        ? (angles[mid - 1] + angles[mid]) / 2.0
        : angles[mid];

    return std::abs(median) < 0.3 ? 0.0 : median;
}

cv::Mat ImagePreprocessor::deskew(const cv::Mat& src) {
    const double angle = calculateSkewAngle(src);
    return rotateByAngle(src, angle);
}

cv::Mat ImagePreprocessor::rotateByAngle(const cv::Mat& src, double angle) {
    if (std::abs(angle) < 0.3) {
        return src.clone();
    }

    cv::Point2f center(src.cols / 2.0f, src.rows / 2.0f);
    cv::Mat rotation = cv::getRotationMatrix2D(center, angle, 1.0);
    cv::Rect2f bbox = cv::RotatedRect(center, src.size(), static_cast<float>(angle)).boundingRect2f();

    rotation.at<double>(0, 2) += bbox.width / 2.0 - center.x;
    rotation.at<double>(1, 2) += bbox.height / 2.0 - center.y;

    cv::Mat result;
    cv::warpAffine(
        src, result, rotation, bbox.size(), cv::INTER_CUBIC,
        cv::BORDER_CONSTANT, cv::Scalar(255, 255, 255));

    return result;
}

cv::Mat ImagePreprocessor::ensureOcrFriendlyFormat(const cv::Mat& src) {
    if (src.channels() == 3) {
        return src;
    }

    cv::Mat bgr;
    cv::cvtColor(src, bgr, cv::COLOR_GRAY2BGR);
    return bgr;
}

bool ImagePreprocessor::saveProcessedImage(const cv::Mat& img, const std::string& fileName) {
    if (img.empty()) {
        std::cout << "saveProcessedImage failed: img is empty" << std::endl;
        return false;
    }

    createOutputDirectory();
    m_processedPath = m_outputDir + "/" + fileName + ".png";
    
    bool success = cv::imwrite(m_processedPath, img);
    if (success) {
        std::cout << "[ImagePreprocessor] Saved: " << m_processedPath << std::endl;
    } else {
        std::cout << "[ImagePreprocessor] Save failed: " << m_processedPath << std::endl;
    }
    
    return success;
}

cv::Mat ImagePreprocessor::process(const cv::Mat& src, bool saveResult) {
    return processForHandwriting(src, buildTimestampName(), saveResult);
}

cv::Mat ImagePreprocessor::process(const cv::Mat& src, const std::string& fileName, bool saveResult) {
    return processForHandwriting(src, fileName, saveResult);
}

cv::Mat ImagePreprocessor::processForHandwriting(const cv::Mat& src, bool saveResult) {
    return processForHandwriting(src, buildTimestampName(), saveResult);
}

cv::Mat ImagePreprocessor::processForPrinted(const cv::Mat& src, bool saveResult) {
    return processForPrinted(src, buildTimestampName(), saveResult);
}

cv::Mat ImagePreprocessor::processForHandwriting(const cv::Mat& src, const std::string& fileName, bool saveResult) {
    if (src.empty()) {
        return src;
    }

    try {
        cv::Mat gray;
        if (src.channels() == 3) {
            cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = src.clone();
        }

        // 温和Gamma校正，保留文字细节
        cv::Mat gammaCorrected;
        const double gamma = 1.05;  // 降低gamma值，避免过度增强
        gray.convertTo(gammaCorrected, CV_32F, 1.0 / 255.0);
        cv::pow(gammaCorrected, gamma, gammaCorrected);
        gammaCorrected.convertTo(gammaCorrected, CV_8U, 255.0);

        // 轻度高斯滤波去噪，保护文字细节
        cv::Mat denoised;
        cv::GaussianBlur(gammaCorrected, denoised, cv::Size(3, 3), 0.8);

        // 降低CLAHE强度，避免过度增强
        cv::Mat normalized;
        cv::normalize(denoised, normalized, 0, 255, cv::NORM_MINMAX);
        cv::Ptr<cv::CLAHE> clahe = cv::createCLAHE(1.2, cv::Size(16, 16));  // 降低clipLimit，增大tileGridSize
        cv::Mat enhanced;
        clahe->apply(normalized, enhanced);

        // 倾斜校正（基于边缘检测）
        const double angle = calculateSkewAngle(enhanced);
        cv::Mat deskewed = rotateByAngle(enhanced, angle);

        // 轻度锐化，保护文字边缘不被破坏
        cv::Mat blur;
        cv::GaussianBlur(deskewed, blur, cv::Size(0, 0), 2.0);
        cv::addWeighted(deskewed, 1.15, blur, -0.15, 0, deskewed);

        // 不进行二值化，保留灰度信息（更适合OCR）
        cv::Mat finalResult = ensureOcrFriendlyFormat(deskewed);

        // 智能放大：根据图片大小选择不同缩放比例
        double scale = 2.0;
        if (finalResult.cols < 500) {
            scale = 2.5;
        } else if (finalResult.cols > 1500) {
            scale = 1.5;
        }
        cv::resize(finalResult, finalResult, cv::Size(), scale, scale, cv::INTER_CUBIC);

        if (saveResult && !saveProcessedImage(finalResult, fileName)) {
            std::cout << "Save processed image failed: " << fileName << std::endl;
        }

        return finalResult;
    } catch (const std::exception& e) {
        std::cout << "Handwriting preprocess failed: " << e.what() << std::endl;
        m_processedPath.clear();
        return src.clone();
    }
}

cv::Mat ImagePreprocessor::processForPrinted(const cv::Mat& src, const std::string& fileName, bool saveResult) {
    if (src.empty()) {
        return src;
    }

    try {
        // 直接使用原图进行二值化，减少预处理步骤
        cv::Mat gray;
        if (src.channels() == 3) {
            cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = src.clone();
        }

        // 温和Gamma校正
        cv::Mat gammaCorrected;
        const double gamma = 1.05;
        gray.convertTo(gammaCorrected, CV_32F, 1.0 / 255.0);
        cv::pow(gammaCorrected, gamma, gammaCorrected);
        gammaCorrected.convertTo(gammaCorrected, CV_8U, 255.0);

        // 轻度去噪
        cv::Mat denoised;
        cv::GaussianBlur(gammaCorrected, denoised, cv::Size(3, 3), 0.5);

        // 使用更保守的二值化参数
        cv::Mat adaptiveBinary;
        cv::adaptiveThreshold(denoised, adaptiveBinary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C, cv::THRESH_BINARY, 21, 2);

        // 形态学操作（轻度）
        cv::Mat cleaned;
        cv::morphologyEx(adaptiveBinary, cleaned, cv::MORPH_OPEN, cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 1)));

        const cv::Mat deskewed = deskew(cleaned);
        cv::Mat finalResult = ensureOcrFriendlyFormat(deskewed);

        // 智能放大
        double scale = 2.0;
        if (finalResult.cols < 500) {
            scale = 2.5;
        } else if (finalResult.cols > 1500) {
            scale = 1.5;
        }
        cv::resize(finalResult, finalResult, cv::Size(), scale, scale, cv::INTER_CUBIC);

        if (saveResult && !saveProcessedImage(finalResult, fileName)) {
            std::cout << "Save processed image failed: " << fileName << std::endl;
        }

        return finalResult;
    } catch (const std::exception& e) {
        std::cout << "Printed preprocess failed: " << e.what() << std::endl;
        m_processedPath.clear();
        return src.clone();
    }
}

// 对比度增强预处理
cv::Mat ImagePreprocessor::processForContrast(const cv::Mat& src, bool saveResult) {
    return processForContrast(src, buildTimestampName(), saveResult);
}

cv::Mat ImagePreprocessor::processForContrast(const cv::Mat& src, const std::string& fileName, bool saveResult) {
    if (src.empty()) {
        return src;
    }

    try {
        cv::Mat gray;
        if (src.channels() == 3) {
            cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = src.clone();
        }

        // 温和Gamma校正，保留文字细节
        cv::Mat gammaCorrected;
        const double gamma = 1.05;  // 降低gamma值
        gray.convertTo(gammaCorrected, CV_32F, 1.0 / 255.0);
        cv::pow(gammaCorrected, gamma, gammaCorrected);
        gammaCorrected.convertTo(gammaCorrected, CV_8U, 255.0);

        // 轻度CLAHE对比度增强，避免过度增强
        cv::Ptr<cv::CLAHE> clahe = cv::createCLAHE(1.2, cv::Size(16, 16));  // 降低clipLimit
        cv::Mat enhanced;
        clahe->apply(gammaCorrected, enhanced);

        // 自动对比度（温和）
        cv::Mat normalized;
        cv::normalize(enhanced, normalized, 0, 255, cv::NORM_MINMAX);

        // 使用更保守的自适应阈值参数
        cv::Mat binary;
        cv::adaptiveThreshold(normalized, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C, cv::THRESH_BINARY_INV, 25, 2);  // 增大blockSize，减小C值

        // 轻度形态学操作
        cv::Mat cleaned;
        cv::morphologyEx(binary, cleaned, cv::MORPH_OPEN, cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 1)));

        cv::Mat deskewed = deskew(cleaned);
        cv::Mat finalResult = ensureOcrFriendlyFormat(deskewed);

        // 智能放大
        double scale = 2.0;
        if (finalResult.cols < 500) {
            scale = 2.5;
        } else if (finalResult.cols > 1500) {
            scale = 1.5;
        }
        cv::resize(finalResult, finalResult, cv::Size(), scale, scale, cv::INTER_CUBIC);

        if (saveResult && !saveProcessedImage(finalResult, fileName)) {
            std::cout << "Save processed image failed: " << fileName << std::endl;
        }

        return finalResult;
    } catch (const std::exception& e) {
        std::cout << "Contrast preprocess failed: " << e.what() << std::endl;
        m_processedPath.clear();
        return src.clone();
    }
}

// 边缘增强预处理
cv::Mat ImagePreprocessor::processForEdge(const cv::Mat& src, bool saveResult) {
    return processForEdge(src, buildTimestampName(), saveResult);
}

cv::Mat ImagePreprocessor::processForEdge(const cv::Mat& src, const std::string& fileName, bool saveResult) {
    if (src.empty()) {
        return src;
    }

    try {
        cv::Mat gray;
        if (src.channels() == 3) {
            cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = src.clone();
        }

        // 轻度高斯模糊去噪
        cv::Mat blurred;
        cv::GaussianBlur(gray, blurred, cv::Size(3, 3), 0.5);

        // 轻度边缘检测，保护文字细节
        cv::Mat gradX, gradY;
        cv::Sobel(blurred, gradX, CV_16S, 1, 0, 3);
        cv::Sobel(blurred, gradY, CV_16S, 0, 1, 3);

        cv::Mat absGradX, absGradY;
        cv::convertScaleAbs(gradX, absGradX);
        cv::convertScaleAbs(gradY, absGradY);

        // 合并边缘（降低权重，保留原图细节）
        cv::Mat edge;
        cv::addWeighted(absGradX, 0.3, absGradY, 0.3, 0.4, edge);  // 增加原图权重

        // 温和的二值化
        cv::Mat binary;
        cv::adaptiveThreshold(edge, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C, cv::THRESH_BINARY_INV, 25, 2);

        // 轻度形态学操作
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 1));
        cv::morphologyEx(binary, binary, cv::MORPH_CLOSE, kernel);

        cv::Mat deskewed = deskew(binary);
        cv::Mat finalResult = ensureOcrFriendlyFormat(deskewed);

        // 智能放大
        double scale = 2.0;
        if (finalResult.cols < 500) {
            scale = 2.5;
        } else if (finalResult.cols > 1500) {
            scale = 1.5;
        }
        cv::resize(finalResult, finalResult, cv::Size(), scale, scale, cv::INTER_CUBIC);

        if (saveResult && !saveProcessedImage(finalResult, fileName)) {
            std::cout << "Save processed image failed: " << fileName << std::endl;
        }

        return finalResult;
    } catch (const std::exception& e) {
        std::cout << "Edge preprocess failed: " << e.what() << std::endl;
        m_processedPath.clear();
        return src.clone();
    }
}
