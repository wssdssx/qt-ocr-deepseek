#ifndef IMAGEPREPROCESSOR_H
#define IMAGEPREPROCESSOR_H

#include <opencv2/opencv.hpp>

#include <string>

class ImagePreprocessor {
public:
    ImagePreprocessor();

    void setOutputDir(const std::string& dir);
    cv::Mat process(const cv::Mat& src, bool saveResult = true);
    cv::Mat process(const cv::Mat& src, const std::string& fileName, bool saveResult = true);
    cv::Mat processForHandwriting(const cv::Mat& src, bool saveResult = true);
    cv::Mat processForHandwriting(const cv::Mat& src, const std::string& fileName, bool saveResult = true);
    cv::Mat processForPrinted(const cv::Mat& src, bool saveResult = true);
    cv::Mat processForPrinted(const cv::Mat& src, const std::string& fileName, bool saveResult = true);
    cv::Mat processForContrast(const cv::Mat& src, bool saveResult = true);
    cv::Mat processForContrast(const cv::Mat& src, const std::string& fileName, bool saveResult = true);
    cv::Mat processForEdge(const cv::Mat& src, bool saveResult = true);
    cv::Mat processForEdge(const cv::Mat& src, const std::string& fileName, bool saveResult = true);

    cv::Mat binarize(const cv::Mat& src);
    cv::Mat denoise(const cv::Mat& src);
    cv::Mat deskew(const cv::Mat& src);
    std::string getProcessedPath();

private:
    void createOutputDirectory();
    cv::Mat enhanceForText(const cv::Mat& src);
    cv::Mat cleanBinaryNoise(const cv::Mat& binary);
    cv::Mat ensureOcrFriendlyFormat(const cv::Mat& src);
    bool saveProcessedImage(const cv::Mat& img, const std::string& fileName);
    double calculateSkewAngle(const cv::Mat& img);
    double calculateSkewAngleByHough(const cv::Mat& gray);
    cv::Mat rotateByAngle(const cv::Mat& src, double angle);

    std::string m_outputDir;
    std::string m_processedPath;
};

#endif // IMAGEPREPROCESSOR_H
