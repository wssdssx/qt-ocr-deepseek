#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QLabel>
#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QQueue>
#include <QCheckBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTextEdit>
#include <QString>
#include <QTimer>
#include <QImage>

#include <memory>
#include <vector>

#include "authdialog.h"
#include "imagepreprocessor.h"
#include "paddle/config.h"
#include "paddle/ocr_det.h"
#include "paddle/ocr_rec.h"

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

    void SetImage();
    bool initDatabase1();
    bool ensureDatabaseSchema();
    void saveOcrResult(const QString& imgPath, const QString& ocrText);
    void saveAiAnalyze(int ocrId, const QString& analyzeText);
    void saveConversationHistory(const QString& conversation);
    void writeLog(const QString& type, const QString& content);
    void loadLogToUI();
    void loadHistoryToUI();

private slots:
    void on_btn_sendAi_clicked();
    void on_btn_zhaiyao_clicked();
    void on_btn_correct_clicked();
    void on_btn_regn_clicked();
    void on_btn_history_clicked();
    void on_btn_searchLog_clicked();
    void on_btn_setAvatar_clicked();
    void on_btn_setBackground_clicked();
    void on_btn_logout_clicked();
    void on_tableWidget_history_cellClicked(int row, int col);
    void on_tableWidget_conversation_cellClicked(int row, int col);
    void on_btn_conversationHistory_clicked();
    void processOfflineQueue();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    struct OcrAttemptResult {
        cv::Mat sourceImage;
        cv::Mat visualizedImage;
        QString text;
        QString processedPath;
        QString strategyName;
        QString baseStrategy;
        std::vector<std::string> lines;
        std::vector<double> scores;  // 存储每条识别结果的置信度，用于计算稳定性
        double averageScore = 0.0;
        double qualityScore = 0.0;
        bool valid = false;
        bool shouldSaveProcessed = false;
    };

    void applyAvatarImage(const QString& imagePath, bool persist = true);
    void applyBackgroundImage(const QString& imagePath, bool persist = true);
    void appendAiMessage(const QString& speaker, const QString& content);
    QString buildAiPrompt(const QString& userInput) const;
    void setAiBusy(bool busy, const QString& statusText = QString());
    void setupDashboardUi();
    void updateSidebarStats();
    void updateNavigationState(int index);
    void autoCorrectOcrText(const QString& imgPath, const QString& originalText);
    void manualCorrectOcrText(const QString& originalText);
    void generateSummary(const QString& text);
    void buildConversationHistoryPage();
    void loadConversationHistoryPage();
    void exportConversationHistory();
    cv::Mat preprocessImage(const QString& imgPath);
    cv::Mat preprocessImage(const QString& imgPath, int recordId);
    QString buildOcrCorrectionPrompt(const QString& originalText) const;
    QString extractRecentAiContext(int maxChars = 1500) const;
    OcrAttemptResult runSingleOcrAttempt(const cv::Mat& image, const QString& strategyName);
    OcrAttemptResult runBestOcrAttempt(const cv::Mat& originalImage);
    double evaluateTextQuality(const QString& text) const;
    double evaluateImageQuality(const cv::Mat& img);
    double calculateStabilityScore(const OcrAttemptResult& attempt) const;
    QString saveProcessedImage(const cv::Mat& img, const QString& fileName);
    QString splitConcatenatedWords(const QString& text);
    QString formatChineseText(const QString& text);
    QString formatEnglishText(const QString& text);
    QString formatTextByLanguage(const QString& text);
    void updateImagePreview();
    QImage matToPreviewImage(const cv::Mat& mat, bool rgbSwap = true) const;

    Ui::MainWindow *ui;

    QString m_imgPath;
    QString m_processedImgPath;
    QLabel *m_label;
    PaddleOCR::DBDetector *m_det;
    PaddleOCR::CRNNRecognizer *m_rec;
    PaddleOCR::CRNNRecognizer *m_recEnglish = nullptr;
    PaddleOCR::CRNNRecognizer *m_recLatin = nullptr;
    QNetworkAccessManager *manager;
    ImagePreprocessor *m_preprocessor = nullptr;
    QSqlDatabase m_db;
    int lastOcrId = -1;
    bool m_aiBusy = false;
    QString m_avatarPath;
    QString m_backgroundPath;
    QImage m_originalPreviewImage;
    QImage m_processedPreviewImage;
    QImage m_visualizedPreviewImage;
    QString m_selectedPreprocessStrategy;
    QCheckBox *m_previewToggle = nullptr;
    QPushButton *m_btnConversationHistory = nullptr;
    QWidget *m_pageConversationHistory = nullptr;
    QDateEdit *m_conversationStartDate = nullptr;
    QDateEdit *m_conversationEndDate = nullptr;
    QLineEdit *m_conversationKeywordEdit = nullptr;
    QTableWidget *m_tableConversationHistory = nullptr;
    QTextEdit *m_textConversationDetail = nullptr;
    int m_currentUserId = -1;
    int m_conversationPageIndex = -1;
    QString m_currentUsername;
    QTimer *m_offlineTimer = nullptr;
    QQueue<QPair<QString, QString>> m_offlineQueue;
};

#endif // MAINWINDOW_H
