#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "authdialog.h"

#include <QImage>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDebug>
#include <QTimer>

#include <string>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <QDateTime>
#include <QDate>
#include <QDateEdit>
#include <QBoxLayout>
#include <QFrame>
#include <QHeaderView>
#include <QLineEdit>
#include <QStringList>
#include <QTableWidget>
#include <QTextStream>
#include <QSqlRecord>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QStyle>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QUrl>

#include <algorithm>
MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    manager = new QNetworkAccessManager;

    // 初始化数据库
    if(!initDatabase1()){
        QMessageBox::critical(this,"错误","数据库连接失败！");
        qApp->exit(1);
        return;
    }

    // 登录验证
    AuthDialog authDialog(m_db, this);
    if (authDialog.exec() != QDialog::Accepted) {
        writeLog("INFO", "用户取消登录，程序退出");
        qApp->exit(0);
        return;
    }
    m_currentUserId = authDialog.userId();
    m_currentUsername = authDialog.username();
    writeLog("INFO", QString("用户 %1 (ID:%2) 登录成功").arg(m_currentUsername).arg(m_currentUserId));
    
    // 读取用户头像
    QSqlQuery avatarQuery(m_db);
    avatarQuery.prepare("SELECT avatar_path FROM users WHERE id = ?");
    avatarQuery.addBindValue(m_currentUserId);
    if (avatarQuery.exec() && avatarQuery.next()) {
        QString avatarPath = avatarQuery.value("avatar_path").toString();
        if (!avatarPath.isEmpty() && QFile::exists(avatarPath)) {
            m_avatarPath = avatarPath;
        }
    }
    writeLog("INFO","程序启动成功");

    ui->splitter->widget(0)->resize(512,512);
    m_label=new QLabel(ui->widget);
    m_label->setAlignment(Qt::AlignCenter);
    m_label->setScaledContents(false);
    m_label->hide();
    ui->widget->layout()->addWidget(m_label);
    //PaddleOCR::OCRConfig config("E:/qtproject/paddleOCRDemo/config.txt");
    try {
        PaddleOCR::OCRConfig config("./config.txt");
        writeLog("INFO", "配置文件加载成功");

        m_det=new PaddleOCR::DBDetector(config.det_model_dir, config.use_gpu, config.gpu_id,
                         config.gpu_mem, config.cpu_math_library_num_threads,
                         config.use_mkldnn, config.max_side_len, config.det_db_thresh,
                         config.det_db_box_thresh, config.det_db_unclip_ratio,
                         config.visualize, config.use_tensorrt, config.use_fp16);
        writeLog("INFO", "检测模型加载成功");

        m_rec=new PaddleOCR::CRNNRecognizer(config.rec_model_dir, config.use_gpu, config.gpu_id,
                           config.gpu_mem, config.cpu_math_library_num_threads,
                           config.use_mkldnn, config.char_list_file,
                           config.use_tensorrt, config.use_fp16);
        if (!config.rec_model_dir_en.empty() && !config.char_list_file_en.empty()
            && QFile::exists(QString::fromStdString(config.rec_model_dir_en) + "/inference.pdmodel")
            && QFile::exists(QString::fromStdString(config.char_list_file_en))) {
            m_recEnglish = new PaddleOCR::CRNNRecognizer(
                config.rec_model_dir_en, config.use_gpu, config.gpu_id,
                config.gpu_mem, config.cpu_math_library_num_threads,
                config.use_mkldnn, config.char_list_file_en,
                config.use_tensorrt, config.use_fp16);
            writeLog("INFO", "English OCR recognizer loaded");
        }
        if (!config.rec_model_dir_latin.empty() && !config.char_list_file_latin.empty()
            && QFile::exists(QString::fromStdString(config.rec_model_dir_latin) + "/inference.pdmodel")
            && QFile::exists(QString::fromStdString(config.char_list_file_latin))) {
            m_recLatin = new PaddleOCR::CRNNRecognizer(
                config.rec_model_dir_latin, config.use_gpu, config.gpu_id,
                config.gpu_mem, config.cpu_math_library_num_threads,
                config.use_mkldnn, config.char_list_file_latin,
                config.use_tensorrt, config.use_fp16);
            writeLog("INFO", "Latin multilingual OCR recognizer loaded");
        }
        writeLog("INFO", "识别模型加载成功");
    } catch (const std::exception& e) {
        writeLog("ERROR", QString("模型加载失败: %1").arg(e.what()));
        QMessageBox::critical(this, "错误", QString("模型加载失败: %1").arg(e.what()));
        qApp->exit(1);
        return;
    }

    // 初始化图像预处理器
    try {
        m_preprocessor = new ImagePreprocessor();
        m_preprocessor->setOutputDir("D:/clearpng");
        writeLog("INFO", "图像预处理器初始化成功");
    } catch (const std::exception& e) {
        m_preprocessor = nullptr;
        writeLog("WARN", QString("图像预处理器初始化失败: %1").arg(e.what()));
        QMessageBox::warning(this, "警告", "图像预处理器初始化失败，将使用原始图片进行识别");
    }

    m_offlineTimer = new QTimer(this);
    m_offlineTimer->setInterval(30000);
    connect(m_offlineTimer, &QTimer::timeout, this, &MainWindow::processOfflineQueue);
    m_offlineTimer->start();

    ui->checkBox_imgvis->setChecked(true);
    if (QBoxLayout *ocrActionLayout = qobject_cast<QBoxLayout*>(ui->checkBox_imgvis->parentWidget()->layout())) {
        m_previewToggle = new QCheckBox(QString::fromUtf8("显示预处理图"), this);
        m_previewToggle->setChecked(true);
        m_previewToggle->setToolTip(QString::fromUtf8("关闭后可切换查看原图，便于对比预处理效果"));
        const int insertIndex = ocrActionLayout->indexOf(ui->pushButton_setImage);
        if (insertIndex >= 0) {
            ocrActionLayout->insertWidget(insertIndex, m_previewToggle);
        } else {
            ocrActionLayout->addWidget(m_previewToggle);
        }
        connect(m_previewToggle, &QCheckBox::stateChanged, this, [this]() {
            if (ui->checkBox_imgvis->isChecked()) {
                ui->checkBox_imgvis->setChecked(false);
            }
            updateImagePreview();
        });
    }
    QObject::connect(ui->pushButton_setImage,&QPushButton::clicked,this,&MainWindow::SetImage);
    QObject::connect(ui->checkBox_imgvis,&QCheckBox::stateChanged,[this](){
        m_det->SetVisualize(ui->checkBox_imgvis->isChecked());
        updateImagePreview();
    });
    QObject::connect(ui->btn_setAvatar, &QPushButton::clicked, this, &MainWindow::on_btn_setAvatar_clicked);
    QObject::connect(ui->btn_searchLog1, &QPushButton::clicked, this, &MainWindow::on_btn_searchLog_clicked);
    QObject::connect(ui->btn_setBackground, &QPushButton::clicked, this, &MainWindow::on_btn_setBackground_clicked);
    QObject::connect(ui->btn_ClearAi, &QPushButton::clicked, ui->textEdit_ai, &QTextEdit::clear);
    QObject::connect(ui->btn_ClearAi, &QPushButton::clicked, ui->plainTextEdit_ai, &QPlainTextEdit::clear);
    //std::vector<std::vector<std::vector<int>>> boxes;
    //m_det->Run(srcimg, boxes);
    //std::vector<std::string> res=m_rec->Run(boxes, srcimg, nullptr);
    //for(auto s:res)
    //{
    //    ui->textBrowser->append(s.data());
    //}

    // ui->btn_history->hide();
    // ui->btn_searchLog->hide();
    setupDashboardUi();
}

MainWindow::~MainWindow()
{
    delete ui;
    delete m_det;
    delete m_rec;
    delete m_recEnglish;
    delete m_recLatin;
    delete m_preprocessor;
    if(m_db.isOpen()) m_db.close();
}

void MainWindow::setupDashboardUi()
{
    const QString baseGlassTheme = R"(
QWidget#centralWidget {
    border-image: none;
    background-position: center;
    background-repeat: no-repeat;
}
QFrame#navFrame {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 rgba(8, 25, 50, 0.98), stop:1 rgba(4, 15, 30, 0.99));
    border-right: 1px solid rgba(31, 211, 221, 0.2);
    box-shadow: 2px 0 20px rgba(31, 211, 221, 0.08);
}
QFrame[card='true'] {
    background: rgba(10, 25, 45, 0.9);
    border: 1px solid rgba(31, 211, 221, 0.18);
    border-radius: 14px;
    box-shadow: 0 4px 20px rgba(0, 0, 0, 0.3);
}
QFrame[panel='true'] {
    background: rgba(12, 28, 48, 0.92);
    border: 1px solid rgba(31, 211, 221, 0.15);
    border-radius: 12px;
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.05);
}
QTextEdit,
QPlainTextEdit,
QTextBrowser {
    background: rgba(8, 18, 32, 0.95);
    border: 1px solid rgba(31, 211, 221, 0.12);
    border-radius: 10px;
    color: #e8f4f5;
    padding: 10px;
    selection-background-color: rgba(31, 211, 221, 0.3);
}
QTextEdit:focus,
QPlainTextEdit:focus,
QTextBrowser:focus {
    border-color: rgba(31, 211, 221, 0.4);
    outline: none;
}
QTableWidget {
    background: rgba(8, 18, 32, 0.95);
    border: 1px solid rgba(31, 211, 221, 0.12);
    border-radius: 10px;
    gridline-color: rgba(31, 211, 221, 0.08);
    alternate-background-color: rgba(31, 211, 221, 0.03);
}
QTableWidget::item {
    color: #e8f4f5;
    padding: 8px;
}
QTableWidget::item:selected {
    background: rgba(31, 211, 221, 0.25);
}
QTableWidget::horizontalHeader {
    background: rgba(31, 211, 221, 0.1);
    color: #1fd3dd;
    font-weight: 600;
}
QPushButton#btn_logout {
    background: rgba(239, 68, 68, 0.12);
    border: 1px solid rgba(239, 68, 68, 0.35);
    border-radius: 10px;
    color: #ef4444;
    padding: 10px 20px;
    font-size: 13px;
    font-weight: 500;
}
QPushButton#btn_logout:hover {
    background: rgba(239, 68, 68, 0.22);
    border-color: rgba(239, 68, 68, 0.55);
}
QLabel#label_userInfo {
    color: rgba(255, 255, 255, 0.7);
    font-size: 12px;
}
QLabel[sectionTag='true'] {
    color: rgba(185, 230, 236, 0.72);
    font-size: 12px;
    font-weight: 600;
    letter-spacing: 1px;
    padding: 6px 8px 2px 8px;
}
)";
    setStyleSheet(styleSheet() + baseGlassTheme);
    setWindowTitle(QString::fromUtf8("AI OCR 文本识别与整理台"));

    ui->stackedWidget->setCurrentIndex(0);
    updateNavigationState(0);

    ui->label_brandAccent->setText("OCR");
    ui->label_brandTitle->setText(QString::fromUtf8("文档识别与整理台"));

    ui->plainTextEdit_ai->setPlaceholderText(QString::fromUtf8("这里显示 AI 整理结果、追问回复和格式化后的内容"));
    ui->plainTextEdit_ai->setReadOnly(true);
    ui->textEdit_ai->setPlaceholderText(QString::fromUtf8("例如：整理成条目、修复格式、补齐上下文、保留原语言"));
    ui->textEdit_ai->setToolTip(QString::fromUtf8("可以直接追问，也可以要求 AI 按指定格式整理 OCR 文本"));
    ui->btn_sendAi->setEnabled(false);
    ui->btn_sendAi->setText(QString::fromUtf8("发送整理请求"));
    ui->btn_sendAi->setToolTip(QString::fromUtf8("提交当前指令，让 AI 对 OCR 文本继续整理或分析"));
    ui->btn_ClearAi->setText(QString::fromUtf8("清空会话"));
    ui->btn_ClearAi->setToolTip(QString::fromUtf8("清空当前 AI 输入和输出内容"));
    ui->btn_setAvatar->setToolTip(QString::fromUtf8("设置当前用户头像"));
    ui->btn_setBackground->setText(QString::fromUtf8("界面背景"));
    ui->btn_setBackground->setToolTip(QString::fromUtf8("选择并应用新的界面背景图片"));
    QObject::connect(ui->textEdit_ai, &QTextEdit::textChanged, this, [this]() {
        if (m_aiBusy) {
            ui->btn_sendAi->setEnabled(false);
            return;
        }
        ui->btn_sendAi->setEnabled(!ui->textEdit_ai->toPlainText().trimmed().isEmpty());
    });
    
    // OCR识别页面的文本纠错按钮
    QObject::connect(ui->pushButton_correct, &QPushButton::clicked, this, &MainWindow::on_btn_correct_clicked);
    ui->pushButton_setImage->setText(QString::fromUtf8("导入图片并识别"));
    ui->pushButton_correct->setText(QString::fromUtf8("纠错与整理"));
    ui->pushButton_correct->setToolTip(QString::fromUtf8("基于上下文对 OCR 文本做纠错、断句和格式整理"));

    ui->label_ocrTitle->setText(QString::fromUtf8("OCR 识别工作台"));
    ui->label_ocrSubtitle->setText(QString::fromUtf8("按“导入图片并识别”后，系统会自动预处理、识别并生成可继续整理的文本。"));
    ui->label_imageTitle->setText(QString::fromUtf8("图像预览"));
    ui->label_imageSubtitle->setText(QString::fromUtf8("支持原图、预处理图和检测框三种视图切换，便于核对识别前后的差异。"));
    ui->label_resultTitle->setText(QString::fromUtf8("OCR 输出"));
    ui->label_resultSubtitle->setText(QString::fromUtf8("结果按行展示，可直接纠错、复制或发送到 AI 页面继续整理。"));
    ui->label_aiTitle->setText(QString::fromUtf8("AI 整理与追问"));
    ui->label_aiSubtitle->setText(QString::fromUtf8("结合 OCR 文本和上下文继续提问、生成摘要、重组格式或保留原语言输出。"));
    ui->label_aiOutputTitle->setText(QString::fromUtf8("整理结果 / 对话记录"));
    ui->label_aiInputTitle->setText(QString::fromUtf8("继续提问或下达整理要求"));
    ui->label_historyTitle->setText(QString::fromUtf8("识别档案库"));
    ui->label_historySubtitle->setText(QString::fromUtf8("浏览历史识别记录，并联动查看对应的 OCR 文本和 AI 整理结果。"));
    ui->label_historyOcrTitle->setText(QString::fromUtf8("OCR 原始文本"));
    ui->label_historyAiTitle->setText(QString::fromUtf8("AI 整理结果"));
    ui->label_logTitle->setText(QString::fromUtf8("运行日志中心"));
    ui->label_logSubtitle->setText(QString::fromUtf8("查看最近的识别、纠错和系统运行记录，便于回溯问题。"));

    ui->textBrowser->setPlaceholderText(QString::fromUtf8("导入图片后，这里显示分行 OCR 文本。建议先核对预处理图，再决定是否执行纠错与整理。"));
    ui->text_history_ocr->setPlaceholderText(QString::fromUtf8("选择一条识别档案后，这里显示当时保存的 OCR 文本。"));
    ui->text_history_ai->setPlaceholderText(QString::fromUtf8("如果该记录执行过 AI 整理，这里会显示对应内容。"));
    ui->text_history_ocr->setReadOnly(true);
    ui->text_history_ai->setReadOnly(true);

    const QList<QTableWidget*> tables = {
        ui->tableWidget_history,
        ui->tableWidget_log
    };
    for (QTableWidget* table : tables) {
        table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setShowGrid(false);
        table->setWordWrap(false);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(40);
        table->horizontalHeader()->setStretchLastSection(true);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    }

    ui->tableWidget_history->setToolTip(QString::fromUtf8("双击或点击记录后，可在下方查看 OCR 与 AI 详情"));
    ui->tableWidget_log->setToolTip(QString::fromUtf8("展示最近 100 条系统日志"));
    ui->splitter->setChildrenCollapsible(false);
    ui->splitter->setStretchFactor(0, 11);
    ui->splitter->setStretchFactor(1, 10);
    ui->horizontalLayout_historyDetail->setStretch(0, 1);
    ui->horizontalLayout_historyDetail->setStretch(1, 1);
    ui->btn_searchLog1->setText(QString::fromUtf8("刷新当前日志"));
    ui->btn_searchLog1->setToolTip(QString::fromUtf8("重新加载最近的系统日志"));

    ui->plainTextEdit_ai->setPlainText(
        QString::fromUtf8(
            "AI 整理页已准备就绪\n"
            "可直接使用下面这些指令：\n"
            "1. 按标题、正文、备注重新整理格式\n"
            "2. 结合上下文修复错别字和断句问题\n"
            "3. 提取时间、人物、地点和编号信息\n"
            "4. 对英文或多语言内容保持原语言输出\n"));

    // 显示当前登录用户名（居中显示）
    ui->label_sideBrand->setText(QString(
        "<html><div style='text-align:center; padding:6px 8px;'>"
        "<div style='color:rgba(194,235,239,0.72); font-size:11px; letter-spacing:1px;'>当前用户</div>"
        "<div style='color:#1fd3dd; font-size:16px; font-weight:600; margin-top:4px;'>%1</div>"
        "</div></html>").arg(m_currentUsername));
    ui->label_sideBrand->setAlignment(Qt::AlignCenter);
    ui->label_sideBrand->setStyleSheet("background: rgba(31, 211, 221, 0.1); border-radius: 8px; margin: 0 10px;");
    
    // 添加用户信息标签
    ui->label_sideBrand->setToolTip(QString("用户ID: %1").arg(m_currentUserId));
    ui->label_sideMetricLine->setText(QString::fromUtf8("数据概览"));
    ui->label_sideMetricLine->setProperty("subtitle", true);
    ui->label_sideMetricLine->setAlignment(Qt::AlignCenter);
    
    // 创建退出登录按钮
    QPushButton *logoutBtn = new QPushButton("退出登录", this);
    logoutBtn->setObjectName("btn_logout");
    logoutBtn->setFixedWidth(120);
    logoutBtn->setToolTip("点击退出当前账号，切换用户");
    connect(logoutBtn, &QPushButton::clicked, this, &MainWindow::on_btn_logout_clicked);
    
    // 将退出按钮添加到侧边栏布局
    QVBoxLayout *sideLayout = qobject_cast<QVBoxLayout*>(ui->navFrame->layout());
    if (sideLayout) {
        ui->btn_regn->setText(QString::fromUtf8("识别工作台"));
        ui->btn_zhaiyao->setText(QString::fromUtf8("AI 整理"));
        ui->btn_history->setText(QString::fromUtf8("识别档案"));
        ui->btn_searchLog->setText(QString::fromUtf8("运行日志"));
        ui->btn_regn->setToolTip(QString::fromUtf8("导入图片、查看预处理结果并执行 OCR 识别"));
        ui->btn_zhaiyao->setToolTip(QString::fromUtf8("围绕当前 OCR 文本继续整理、提问和总结"));
        ui->btn_history->setToolTip(QString::fromUtf8("浏览历史 OCR 识别档案"));
        ui->btn_searchLog->setToolTip(QString::fromUtf8("查看系统运行和错误日志"));

        m_btnConversationHistory = new QPushButton(QString::fromUtf8("对话档案"), this);
        m_btnConversationHistory->setProperty("nav", true);
        m_btnConversationHistory->setToolTip(QString::fromUtf8("查询 conversation_history 中保存的历史对话"));
        connect(m_btnConversationHistory, &QPushButton::clicked,
                this, &MainWindow::on_btn_conversationHistory_clicked);

        QLabel *workflowLabel = new QLabel(QString::fromUtf8("工作流程"), this);
        workflowLabel->setProperty("sectionTag", true);
        QLabel *archiveLabel = new QLabel(QString::fromUtf8("记录中心"), this);
        archiveLabel->setProperty("sectionTag", true);

        const int navStartIndex = sideLayout->indexOf(ui->btn_regn);
        sideLayout->insertWidget(navStartIndex, workflowLabel);
        sideLayout->insertWidget(navStartIndex + 1, ui->btn_regn);
        sideLayout->insertWidget(navStartIndex + 2, ui->btn_zhaiyao);
        sideLayout->insertWidget(navStartIndex + 3, archiveLabel);
        sideLayout->insertWidget(navStartIndex + 4, ui->btn_history);
        sideLayout->insertWidget(navStartIndex + 5, m_btnConversationHistory);
        sideLayout->insertWidget(navStartIndex + 6, ui->btn_searchLog);
        sideLayout->addWidget(logoutBtn, 0, Qt::AlignCenter);
        sideLayout->addSpacing(10);
    }
    buildConversationHistoryPage();
    
    QSettings settings("qt_ocr_deepseek", "MainWindow");
    QString savedBackground = settings.value("ui/backgroundImage").toString();
    
    // 如果没有保存的背景路径，检查程序目录下是否有默认背景图片
    if (savedBackground.isEmpty()) {
        QString defaultBgPath = QCoreApplication::applicationDirPath() + "/background.jpg";
        if (QFile::exists(defaultBgPath)) {
            savedBackground = defaultBgPath;
        }
    }
    
    // 加载用户头像（优先从数据库读取）
    if (!m_avatarPath.isEmpty()) {
        applyAvatarImage(m_avatarPath, false);
    }
    
    if (!savedBackground.isEmpty()) {
        applyBackgroundImage(savedBackground, false);
    }
    updateSidebarStats();

    statusBar()->showMessage("准备就绪，导入图片后开始识别");
}

void MainWindow::buildConversationHistoryPage()
{
    if (m_pageConversationHistory != nullptr) {
        return;
    }

    m_pageConversationHistory = new QWidget(this);
    QVBoxLayout *pageLayout = new QVBoxLayout(m_pageConversationHistory);
    pageLayout->setContentsMargins(0, 0, 0, 0);

    QFrame *pageCard = new QFrame(m_pageConversationHistory);
    pageCard->setProperty("card", true);
    pageCard->setFrameShape(QFrame::NoFrame);
    QVBoxLayout *cardLayout = new QVBoxLayout(pageCard);
    cardLayout->setSpacing(16);
    cardLayout->setContentsMargins(20, 20, 20, 20);

    QLabel *title = new QLabel(QString::fromUtf8("对话历史查询"), pageCard);
    title->setProperty("title", true);
    cardLayout->addWidget(title);

    QLabel *subtitle = new QLabel(
        QString::fromUtf8("支持时间范围、关键字筛选、记录浏览和导出，适合回看 AI 对话、问答整理和纠错过程。"),
        pageCard);
    subtitle->setProperty("subtitle", true);
    subtitle->setWordWrap(true);
    cardLayout->addWidget(subtitle);

    QFrame *filterCard = new QFrame(pageCard);
    filterCard->setProperty("panel", true);
    filterCard->setFrameShape(QFrame::NoFrame);
    QHBoxLayout *filterLayout = new QHBoxLayout(filterCard);
    filterLayout->setSpacing(12);
    filterLayout->setContentsMargins(16, 16, 16, 16);

    QLabel *startLabel = new QLabel(QString::fromUtf8("开始日期"), filterCard);
    filterLayout->addWidget(startLabel);
    m_conversationStartDate = new QDateEdit(QDate::currentDate().addMonths(-1), filterCard);
    m_conversationStartDate->setCalendarPopup(true);
    m_conversationStartDate->setDisplayFormat("yyyy-MM-dd");
    filterLayout->addWidget(m_conversationStartDate);

    QLabel *endLabel = new QLabel(QString::fromUtf8("结束日期"), filterCard);
    filterLayout->addWidget(endLabel);
    m_conversationEndDate = new QDateEdit(QDate::currentDate(), filterCard);
    m_conversationEndDate->setCalendarPopup(true);
    m_conversationEndDate->setDisplayFormat("yyyy-MM-dd");
    filterLayout->addWidget(m_conversationEndDate);

    QLabel *keywordLabel = new QLabel(QString::fromUtf8("关键字"), filterCard);
    filterLayout->addWidget(keywordLabel);
    m_conversationKeywordEdit = new QLineEdit(filterCard);
    m_conversationKeywordEdit->setPlaceholderText(QString::fromUtf8("输入对话内容关键字，如：摘要、编号、英语"));
    filterLayout->addWidget(m_conversationKeywordEdit, 1);

    QPushButton *queryButton = new QPushButton(QString::fromUtf8("查询记录"), filterCard);
    connect(queryButton, &QPushButton::clicked, this, &MainWindow::loadConversationHistoryPage);
    filterLayout->addWidget(queryButton);

    QPushButton *exportButton = new QPushButton(QString::fromUtf8("导出 CSV"), filterCard);
    connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportConversationHistory);
    filterLayout->addWidget(exportButton);

    cardLayout->addWidget(filterCard);

    QSplitter *contentSplitter = new QSplitter(Qt::Horizontal, pageCard);
    contentSplitter->setChildrenCollapsible(false);

    QFrame *listCard = new QFrame(contentSplitter);
    listCard->setProperty("panel", true);
    listCard->setFrameShape(QFrame::NoFrame);
    QVBoxLayout *listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(16, 16, 16, 16);
    listLayout->setSpacing(10);

    QLabel *listTitle = new QLabel(QString::fromUtf8("对话记录列表"), listCard);
    listTitle->setProperty("title", true);
    listLayout->addWidget(listTitle);

    QLabel *listHint = new QLabel(QString::fromUtf8("按时间倒序展示，点击任意一条可在右侧查看完整内容。"), listCard);
    listHint->setProperty("subtitle", true);
    listHint->setWordWrap(true);
    listLayout->addWidget(listHint);

    m_tableConversationHistory = new QTableWidget(listCard);
    m_tableConversationHistory->setColumnCount(3);
    m_tableConversationHistory->setHorizontalHeaderLabels(
        {QString::fromUtf8("ID"), QString::fromUtf8("时间"), QString::fromUtf8("内容预览")});
    m_tableConversationHistory->setAlternatingRowColors(true);
    m_tableConversationHistory->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableConversationHistory->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableConversationHistory->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableConversationHistory->setShowGrid(false);
    m_tableConversationHistory->setWordWrap(false);
    m_tableConversationHistory->verticalHeader()->setVisible(false);
    m_tableConversationHistory->verticalHeader()->setDefaultSectionSize(40);
    m_tableConversationHistory->horizontalHeader()->setStretchLastSection(true);
    m_tableConversationHistory->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tableConversationHistory->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    connect(m_tableConversationHistory, &QTableWidget::cellClicked,
            this, &MainWindow::on_tableWidget_conversation_cellClicked);
    listLayout->addWidget(m_tableConversationHistory, 1);

    QFrame *detailCard = new QFrame(contentSplitter);
    detailCard->setProperty("panel", true);
    detailCard->setFrameShape(QFrame::NoFrame);
    QVBoxLayout *detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(16, 16, 16, 16);
    detailLayout->setSpacing(10);

    QLabel *detailTitle = new QLabel(QString::fromUtf8("完整对话内容"), detailCard);
    detailTitle->setProperty("title", true);
    detailLayout->addWidget(detailTitle);

    QLabel *detailHint = new QLabel(QString::fromUtf8("保留保存时的原始文本，用于回看上下文、纠错结果和提问过程。"), detailCard);
    detailHint->setProperty("subtitle", true);
    detailHint->setWordWrap(true);
    detailLayout->addWidget(detailHint);

    m_textConversationDetail = new QTextEdit(detailCard);
    m_textConversationDetail->setReadOnly(true);
    m_textConversationDetail->setPlaceholderText(QString::fromUtf8("选择左侧记录后，这里显示完整对话内容。"));
    detailLayout->addWidget(m_textConversationDetail);

    contentSplitter->setStretchFactor(0, 11);
    contentSplitter->setStretchFactor(1, 10);

    cardLayout->addWidget(contentSplitter, 1);
    pageLayout->addWidget(pageCard);

    ui->stackedWidget->addWidget(m_pageConversationHistory);
    m_conversationPageIndex = ui->stackedWidget->indexOf(m_pageConversationHistory);
}

void MainWindow::loadConversationHistoryPage()
{
    if (m_tableConversationHistory == nullptr || !m_db.isOpen()) {
        return;
    }

    QSqlQuery createQuery(m_db);
    createQuery.exec("CREATE TABLE IF NOT EXISTS conversation_history ("
                     "id INT PRIMARY KEY AUTO_INCREMENT,"
                     "user_id INT NOT NULL,"
                     "conversation TEXT NOT NULL,"
                     "create_time DATETIME DEFAULT CURRENT_TIMESTAMP)");

    m_tableConversationHistory->setRowCount(0);
    if (m_textConversationDetail != nullptr) {
        m_textConversationDetail->clear();
    }

    QSqlQuery query(m_db);
    QString sql =
        "SELECT id, create_time, conversation "
        "FROM conversation_history "
        "WHERE user_id = ? AND create_time BETWEEN ? AND ? ";

    const QString keyword = m_conversationKeywordEdit != nullptr
        ? m_conversationKeywordEdit->text().trimmed() : QString();
    if (!keyword.isEmpty()) {
        sql += "AND conversation LIKE ? ";
    }
    sql += "ORDER BY create_time DESC";

    query.prepare(sql);
    query.addBindValue(m_currentUserId);
    query.addBindValue(m_conversationStartDate->date().toString("yyyy-MM-dd") + " 00:00:00");
    query.addBindValue(m_conversationEndDate->date().toString("yyyy-MM-dd") + " 23:59:59");
    if (!keyword.isEmpty()) {
        query.addBindValue("%" + keyword + "%");
    }

    if (!query.exec()) {
        writeLog("ERROR", "conversation_history query failed: " + query.lastError().text());
        return;
    }

    int row = 0;
    while (query.next()) {
        m_tableConversationHistory->insertRow(row);
        m_tableConversationHistory->setItem(row, 0, new QTableWidgetItem(query.value("id").toString()));
        m_tableConversationHistory->setItem(row, 1, new QTableWidgetItem(query.value("create_time").toString()));

        QString preview = query.value("conversation").toString();
        preview.replace('\n', ' ');
        if (preview.size() > 120) {
            preview = preview.left(120) + "...";
        }
        m_tableConversationHistory->setItem(row, 2, new QTableWidgetItem(preview));
        row++;
    }
}

void MainWindow::exportConversationHistory()
{
    if (!m_db.isOpen()) {
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        QString::fromUtf8("导出历史对话"),
        QDir::homePath() + "/conversation_history.csv",
        "CSV File (*.csv)");

    if (filePath.isEmpty()) {
        return;
    }

    QSqlQuery query(m_db);
    QString sql =
        "SELECT id, create_time, conversation "
        "FROM conversation_history "
        "WHERE user_id = ? AND create_time BETWEEN ? AND ? ";

    const QString keyword = m_conversationKeywordEdit != nullptr
        ? m_conversationKeywordEdit->text().trimmed() : QString();
    if (!keyword.isEmpty()) {
        sql += "AND conversation LIKE ? ";
    }
    sql += "ORDER BY create_time DESC";

    query.prepare(sql);
    query.addBindValue(m_currentUserId);
    query.addBindValue(m_conversationStartDate->date().toString("yyyy-MM-dd") + " 00:00:00");
    query.addBindValue(m_conversationEndDate->date().toString("yyyy-MM-dd") + " 23:59:59");
    if (!keyword.isEmpty()) {
        query.addBindValue("%" + keyword + "%");
    }

    if (!query.exec()) {
        writeLog("ERROR", "conversation_history export query failed: " + query.lastError().text());
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        writeLog("ERROR", "export file open failed: " + file.errorString());
        return;
    }

    QTextStream out(&file);
    out.setCodec("UTF-8");
    out << "id,create_time,conversation\n";
    while (query.next()) {
        QString conversation = query.value("conversation").toString();
        conversation.replace('"', "\"\"");
        conversation.replace('\r', ' ');
        conversation.replace('\n', ' ');
        out << query.value("id").toString() << ","
            << query.value("create_time").toString() << ","
            << "\"" << conversation << "\"\n";
    }
    file.close();
    statusBar()->showMessage(QString::fromUtf8("历史对话已导出: %1").arg(filePath));
}

void MainWindow::applyAvatarImage(const QString &imagePath, bool persist)
{
    const QFileInfo fileInfo(imagePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        statusBar()->showMessage("头像图片不存在，已保留当前头像");
        return;
    }

    QPixmap avatar(imagePath);
    if (avatar.isNull()) {
        statusBar()->showMessage("头像图片加载失败");
        return;
    }

    m_avatarPath = fileInfo.absoluteFilePath();
    
    // 头像框大小
    const int avatarSize = 88;
    
    // 计算裁剪区域，居中裁剪以适应头像框
    QPixmap croppedAvatar;
    if (avatar.width() > avatar.height()) {
        // 图片宽度大于高度，裁剪左右两侧
        int cropWidth = avatar.height();
        int cropX = (avatar.width() - cropWidth) / 2;
        croppedAvatar = avatar.copy(cropX, 0, cropWidth, avatar.height());
    } else if (avatar.height() > avatar.width()) {
        // 图片高度大于宽度，裁剪上下两侧
        int cropHeight = avatar.width();
        int cropY = (avatar.height() - cropHeight) / 2;
        croppedAvatar = avatar.copy(0, cropY, avatar.width(), cropHeight);
    } else {
        // 正方形图片，直接使用
        croppedAvatar = avatar;
    }
    
    // 缩放头像到头像框大小（使用KeepAspectRatio确保图片比例正确）
    QPixmap scaledAvatar = croppedAvatar.scaled(avatarSize, avatarSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    
    // 再次裁剪以确保正好是正方形
    if (scaledAvatar.width() > avatarSize || scaledAvatar.height() > avatarSize) {
        int offsetX = (scaledAvatar.width() - avatarSize) / 2;
        int offsetY = (scaledAvatar.height() - avatarSize) / 2;
        scaledAvatar = scaledAvatar.copy(offsetX, offsetY, avatarSize, avatarSize);
    }
    
    ui->btn_setAvatar->setText("");
    ui->btn_setAvatar->setIcon(QIcon(scaledAvatar));
    ui->btn_setAvatar->setIconSize(QSize(avatarSize, avatarSize));
    ui->btn_setAvatar->setStyleSheet(QString(
        "QPushButton {"
        "border-radius: %1px;"
        "border: 2px solid rgba(31,211,221,0.4);"
        "background: rgba(10, 25, 45, 0.9);"
        "min-width: %2px;"
        "min-height: %2px;"
        "max-width: %2px;"
        "max-height: %2px;"
        "padding: 0px;"
        "}"
        "QPushButton:hover {"
        "border: 2px solid rgba(31,211,221,0.8);"
        "box-shadow: 0 0 15px rgba(31,211,221,0.3);"
        "}"
        "QPushButton:pressed {"
        "border: 2px solid rgba(31,211,221,1.0);"
        "}"
    ).arg(avatarSize / 2).arg(avatarSize));

    if (persist) {
        // 保存到数据库
        QSqlQuery query(m_db);
        query.prepare("UPDATE users SET avatar_path = ? WHERE id = ?");
        query.addBindValue(m_avatarPath);
        query.addBindValue(m_currentUserId);
        if (query.exec()) {
            writeLog("INFO", QString("用户 %1 头像已更新").arg(m_currentUsername));
        }
    }

    statusBar()->showMessage(QString("头像已更新: %1").arg(fileInfo.fileName()));
}

void MainWindow::applyBackgroundImage(const QString &imagePath, bool persist)
{
    const QFileInfo fileInfo(imagePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        statusBar()->showMessage("背景图片不存在，已保留当前主题");
        return;
    }

    m_backgroundPath = fileInfo.absoluteFilePath();
    
    // 加载图片
    QPixmap bgPixmap(m_backgroundPath);
    if (bgPixmap.isNull()) {
        statusBar()->showMessage("背景图片加载失败");
        return;
    }
    
    // 使用 QPalette 设置背景
    QPalette palette = ui->centralWidget->palette();
    palette.setBrush(QPalette::Window, QBrush(bgPixmap.scaled(
        ui->centralWidget->size(), 
        Qt::IgnoreAspectRatio, 
        Qt::SmoothTransformation
    )));
    ui->centralWidget->setPalette(palette);
    ui->centralWidget->setAutoFillBackground(true);

    if (persist) {
        QSettings settings("qt_ocr_deepseek", "MainWindow");
        settings.setValue("ui/backgroundImage", m_backgroundPath);
    }

    statusBar()->showMessage(QString("背景图片已更新: %1").arg(fileInfo.fileName()));
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    
    // 如果有背景图片，重新调整背景
    if (!m_backgroundPath.isEmpty() && QFile::exists(m_backgroundPath)) {
        applyBackgroundImage(m_backgroundPath, false);
    }

    updateImagePreview();
}

QImage MainWindow::matToPreviewImage(const cv::Mat& mat, bool rgbSwap) const
{
    if (mat.empty()) {
        return QImage();
    }

    if (mat.type() == CV_8UC1) {
        return QImage(mat.data, mat.cols, mat.rows, mat.step, QImage::Format_Grayscale8).copy();
    }

    if (mat.type() == CV_8UC3) {
        QImage image(mat.data, mat.cols, mat.rows, mat.step, QImage::Format_RGB888);
        return (rgbSwap ? image.rgbSwapped() : image).copy();
    }

    if (mat.type() == CV_8UC4) {
        return QImage(mat.data, mat.cols, mat.rows, mat.step, QImage::Format_ARGB32).copy();
    }

    return QImage();
}

void MainWindow::updateImagePreview()
{
    QImage preview;
    if (ui->checkBox_imgvis->isChecked() && !m_visualizedPreviewImage.isNull()) {
        preview = m_visualizedPreviewImage;
    } else if (m_previewToggle != nullptr && m_previewToggle->isChecked() && !m_processedPreviewImage.isNull()) {
        preview = m_processedPreviewImage;
    } else if (!m_originalPreviewImage.isNull()) {
        preview = m_originalPreviewImage;
    }

    if (preview.isNull()) {
        m_label->hide();
        ui->imagePreview->show();
        return;
    }

    ui->imagePreview->hide();
    m_label->resize(ui->widget->size());
    m_label->setPixmap(QPixmap::fromImage(
        preview.scaled(m_label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    m_label->show();
}

double MainWindow::evaluateTextQuality(const QString& text) const
{
    if (text.trimmed().isEmpty()) {
        return -100.0;
    }

    double score = 0.0;
    int weirdChars = 0;
    int punctuationCount = 0;
    int alphaWordBonus = 0;
    QChar lastChar;
    int repeatCount = 0;

    for (const QChar& ch : text) {
        if (ch == '\n' || ch == '\r' || ch == '\t' || ch.isSpace()) {
            score += 0.15;
            repeatCount = 0;
            continue;
        }

        if (ch == QChar::ReplacementCharacter || ch.unicode() == '?') {
            score -= 2.8;
            ++weirdChars;
        } else if (ch.isLetterOrNumber()) {
            score += 1.25;
        } else if (QString(".,;:!?()[]{}<>\"'/-_@&").contains(ch)) {
            score += 0.3;
            ++punctuationCount;
        } else {
            score -= 0.8;
            ++weirdChars;
        }

        if (ch == lastChar) {
            ++repeatCount;
            if (repeatCount >= 3) {
                score -= 0.7;
            }
        } else {
            repeatCount = 0;
            lastChar = ch;
        }
    }

    QRegularExpression latinWordRegex("\\b[A-Za-z]{2,}\\b");
    alphaWordBonus += text.count(latinWordRegex);
    QRegularExpression cjkRegex("[\\x{4e00}-\\x{9fff}]");
    const int cjkCount = text.count(cjkRegex);

    score += alphaWordBonus * 0.8;
    score += cjkCount * 0.12;
    score -= weirdChars * 1.5;

    if (punctuationCount > text.size() / 3) {
        score -= 4.0;
    }

    return score;
}

MainWindow::OcrAttemptResult MainWindow::runSingleOcrAttempt(const cv::Mat& image, const QString& strategyName)
{
    OcrAttemptResult attempt;
    attempt.strategyName = strategyName;
    attempt.sourceImage = image.clone();

    if (image.empty()) {
        return attempt;
    }

    std::vector<std::vector<std::vector<int>>> boxes;
    cv::Mat working = image.clone();
    attempt.visualizedImage = m_det->Run(working, boxes);
    if (boxes.empty()) {
        return attempt;
    }

    // 语言检测函数：根据文本内容自动判断语言类型（优化中文检测）
    auto detectTextLanguage = [](const QString& text) -> QString {
        int chinese = 0, english = 0, latin = 0;
        int spaces = 0;  // 空格不计入统计
        for (QChar c : text) {
            ushort ucs = c.unicode();
            // 中文：CJK统一表意文字区
            if ((ucs >= 0x4E00 && ucs <= 0x9FFF) || 
                (ucs >= 0x3400 && ucs <= 0x4DBF) ||
                (ucs >= 0x20000 && ucs <= 0x2A6DF)) {  // 扩展区
                chinese++;
            }
            // 英文：ASCII字母
            else if ((ucs >= 'A' && ucs <= 'Z') || (ucs >= 'a' && ucs <= 'z')) {
                english++;
            }
            // 拉丁字母扩展
            else if ((ucs >= 0xC0 && ucs <= 0xFF) || 
                     (ucs >= 0x100 && ucs <= 0x17F)) {
                latin++;
            }
            // 空格
            else if (ucs == ' ' || ucs == '\t' || ucs == '\n') {
                spaces++;
            }
        }
        
        const int total = chinese + english + latin;
        if (total == 0) return "中文通用";
        
        // 优化：中文优先策略
        // 如果有中文且占比超过20%，优先识别为中文
        double chineseRatio = static_cast<double>(chinese) / total;
        double englishRatio = static_cast<double>(english) / total;
        
        qDebug() << "[语言检测] 中文:" << chinese << " 英文:" << english << " 拉丁:" << latin 
                 << " 中文比例:" << chineseRatio << " 英文比例:" << englishRatio;
        
        // 中文优先：只要有中文且占比超过10%，就认为是中文
        if (chinese > 0 && chineseRatio > 0.1) {
            return "中文通用";
        }
        // 英文优先：英文占比超过50%
        if (english > 0 && englishRatio > 0.5) {
            return "英文增强";
        }
        // 中文占比不高但有英文混合
        if (english >= chinese && english >= latin) {
            return "英文增强";
        }
        if (chinese >= english && chinese >= latin) {
            return "中文通用";
        }
        return "拉丁多语";
    };

    auto convertResult = [this, &strategyName, &image, &boxes](PaddleOCR::CRNNRecognizer* recognizer,
                                                               const QString& recognizerName) {
        OcrAttemptResult candidate;
        candidate.strategyName = strategyName + " / " + recognizerName;
        candidate.sourceImage = image.clone();

        if (recognizer == nullptr) {
            return candidate;
        }

        cv::Mat recognizerInput = image.clone();
        const std::vector<PaddleOCR::RecognitionResult> detailed =
            recognizer->RunDetailed(boxes, recognizerInput, nullptr);

        QStringList lines;
        double totalScore = 0.0;
        for (const auto& item : detailed) {
            lines << QString::fromUtf8(item.text.c_str());
            totalScore += item.score;
            candidate.lines.push_back(item.text);
            candidate.scores.push_back(item.score);  // 保存每条识别结果的置信度
        }

        candidate.text = lines.join("\n");
        candidate.averageScore = detailed.empty() ? 0.0 : (totalScore / detailed.size());
        candidate.qualityScore = evaluateTextQuality(candidate.text);
        candidate.valid = !candidate.text.trimmed().isEmpty();
        return candidate;
    };

    std::vector<OcrAttemptResult> recognizerResults;
    recognizerResults.push_back(convertResult(m_rec, QString::fromUtf8("中文通用")));
    recognizerResults.push_back(convertResult(m_recEnglish, QString::fromUtf8("英文增强")));
    recognizerResults.push_back(convertResult(m_recLatin, QString::fromUtf8("拉丁多语")));

    // 改进的模型选择策略：双向语言验证 + 质量回退
    double bestComposite = -1e9;
    double overallBestScore = -1;
    
    for (const auto& candidate : recognizerResults) {
        if (!candidate.valid) {
            continue;
        }
        
        // 对每个模型的识别结果进行语言检测
        QString detectedLang = detectTextLanguage(candidate.text);
        
        // 判断模型语言是否与检测语言匹配
        QString modelLang;
        if (candidate.strategyName.contains(QString::fromUtf8("中文通用"))) {
            modelLang = QString::fromUtf8("中文通用");
        } else if (candidate.strategyName.contains(QString::fromUtf8("英文增强"))) {
            modelLang = QString::fromUtf8("英文增强");
        } else if (candidate.strategyName.contains(QString::fromUtf8("拉丁多语"))) {
            modelLang = QString::fromUtf8("拉丁多语");
        }
        
        // 语言匹配评分：匹配加分，不匹配扣分（增强中文优先）
        double languageScore = 0.0;
        if (modelLang == detectedLang) {
            // 中文模型匹配加更高分
            if (modelLang == QString::fromUtf8("中文通用")) {
                languageScore = 80.0;  // 中文模型匹配加80分
            } else {
                languageScore = 50.0;  // 其他模型匹配加50分
            }
        } else if (detectedLang == QString::fromUtf8("中文通用") && 
                   modelLang != QString::fromUtf8("中文通用")) {
            languageScore = -200.0;  // 中文内容用非中文模型识别，严重扣分（增加扣分力度）
        } else if (detectedLang == QString::fromUtf8("英文增强") && 
                   modelLang != QString::fromUtf8("英文增强")) {
            languageScore = -50.0;   // 英文内容用非英文模型识别，扣分
        }
        
        // 综合评分：置信度为主，语言匹配为辅（中文模型额外加分）
        double chineseModelBonus = 0.0;
        if (modelLang == QString::fromUtf8("中文通用")) {
            chineseModelBonus = 10.0;  // 中文模型额外加10分
        }
        
        const double composite = candidate.averageScore * 200.0 + candidate.qualityScore + languageScore + chineseModelBonus;
        
        qDebug() << "[模型选择] 模型:" << candidate.strategyName 
                 << " 检测语言:" << detectedLang 
                 << " 模型语言:" << modelLang
                 << " 置信度:" << candidate.averageScore 
                 << " 语言评分:" << languageScore 
                 << " 中文模型加分:" << chineseModelBonus
                 << " 综合评分:" << composite;
        
        if (!attempt.valid || composite > bestComposite) {
            attempt = candidate;
            bestComposite = composite;
            overallBestScore = candidate.averageScore;
        }
    }
    
    // 质量回退机制：如果所有模型识别质量都太差，使用原图直接识别
    // 置信度低于0.5说明识别质量很差，可能是预处理过度导致
    if (overallBestScore < 0.5 && !attempt.valid) {
        qDebug() << "所有模型识别质量过低，使用原图直接识别";
        cv::Mat gray;
        if (image.channels() == 3) {
            cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = image.clone();
        }
        // 使用中文模型直接识别原图
        if (m_rec != nullptr) {
            std::vector<std::vector<std::vector<int>>> rawBoxes;
            cv::Mat temp = gray.clone();
            m_det->Run(temp, rawBoxes);
            if (!rawBoxes.empty()) {
                const std::vector<PaddleOCR::RecognitionResult> detailed =
                    m_rec->RunDetailed(rawBoxes, gray, nullptr);
                QStringList lines;
                double totalScore = 0.0;
                for (const auto& item : detailed) {
                    lines << QString::fromUtf8(item.text.c_str());
                    totalScore += item.score;
                    attempt.lines.push_back(item.text);
                }
                attempt.text = lines.join("\n");
                attempt.averageScore = detailed.empty() ? 0.0 : (totalScore / detailed.size());
                attempt.strategyName = QString::fromUtf8("原图直识别");
                attempt.valid = !attempt.text.trimmed().isEmpty();
                qDebug() << "原图直识别结果:" << attempt.text << "置信度:" << attempt.averageScore;
            }
        }
    }

    attempt.visualizedImage = m_det->Run(working, boxes);
    return attempt;
}

// 英文单词分割函数：处理OCR识别时单词拼接问题
QString MainWindow::splitConcatenatedWords(const QString& text) {
    QString result = text;
    
    // 常见的单词边界模式（使用QVector避免初始化列表问题）
    QVector<QPair<QRegularExpression, QString>> patterns;
    patterns.append(qMakePair(QRegularExpression("([a-z])([A-Z])"), QString("\\1 \\2")));
    patterns.append(qMakePair(QRegularExpression("([A-Z])([a-z]+)([A-Z])"), QString("\\1\\2 \\3")));
    patterns.append(qMakePair(QRegularExpression("([0-9])([A-Za-z])"), QString("\\1 \\2")));
    patterns.append(qMakePair(QRegularExpression("([A-Za-z])([0-9])"), QString("\\1 \\2")));
    patterns.append(qMakePair(QRegularExpression("([A-Z]+)([A-Z][a-z])"), QString("\\1 \\2")));
    patterns.append(qMakePair(QRegularExpression("([A-Z])([A-Z]{2,}[a-z])"), QString("\\1 \\2")));
    
    for (const auto& pattern : patterns) {
        result.replace(pattern.first, pattern.second);
    }
    
    // 处理连续的重复字符（OCR常见错误）
    result.replace(QRegularExpression("(.)\\1{3,}"), "\\1");
    
    // 规范化空格
    result.replace(QRegularExpression("\\s+"), " ");
    result = result.trimmed();
    
    return result;
}

// 文本格式化处理：针对英文的格式化和上下文补充
// 中文文本格式化
QString MainWindow::formatChineseText(const QString& text) {
    QString result = text;
    
    // 1. 去除多余空格
    result = result.replace(QRegularExpression("\\s+"), "");
    
    // 2. 中文标点规范化
    // 全角转半角（数字和字母）
    for (int i = 0; i < result.length(); ++i) {
        QChar c = result.at(i);
        ushort ucs = c.unicode();
        // 全角数字转半角
        if (ucs >= 0xFF10 && ucs <= 0xFF19) {
            result.replace(i, 1, QChar(ucs - 0xFEE0));
        }
        // 全角字母转半角
        else if ((ucs >= 0xFF21 && ucs <= 0xFF3A) || (ucs >= 0xFF41 && ucs <= 0xFF5A)) {
            result.replace(i, 1, QChar(ucs - 0xFEE0));
        }
    }
    
    // 3. 标点符号规范化
    result.replace("，", "，");
    result.replace("。", "。");
    result.replace("！", "！");
    result.replace("？", "？");
    result.replace("；", "；");
    result.replace("：", "：");
    result.replace("（", "（");
    result.replace("）", "）");
    result.replace("【", "【");
    result.replace("】", "】");
    result.replace("、", "、");
    
    // 4. 去除重复标点
    result.replace(QRegularExpression("([，。！？；：、])\\1+"), "\\1");
    
    // 5. 段落规范化：多个空行合并为一个
    result.replace(QRegularExpression("\\n\\s*\\n"), "\n\n");
    
    return result.trimmed();
}

// 英文文本格式化
QString MainWindow::formatEnglishText(const QString& text) {
    QString result = text;
    
    // 1. 分割拼接的单词
    result = splitConcatenatedWords(result);
    
    // 2. 句子开头大写（手动处理，不使用lambda）
    QRegularExpression sentenceRegex("(^|\\.\\s+)([a-z])");
    QRegularExpressionMatchIterator it = sentenceRegex.globalMatch(result);
    QString processedResult = result;
    int offset = 0;
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        QString captured = match.captured(2);
        int pos = match.capturedStart(2) + offset;
        processedResult.replace(pos, 1, captured.toUpper());
        offset += 0; // 替换不改变长度
    }
    result = processedResult;
    
    // 3. 常见缩写规范化
    QMap<QString, QString> abbreviations = {
        {"dr\\.", "Dr."}, {"mr\\.", "Mr."}, {"mrs\\.", "Mrs."}, {"ms\\.", "Ms."},
        {"st\\.", "St."}, {"ave\\.", "Ave."}, {"rd\\.", "Rd."}, {"blvd\\.", "Blvd."},
        {"jan\\.", "Jan."}, {"feb\\.", "Feb."}, {"mar\\.", "Mar."}, {"apr\\.", "Apr."},
        {"may\\.", "May."}, {"jun\\.", "Jun."}, {"jul\\.", "Jul."}, {"aug\\.", "Aug."},
        {"sep\\.", "Sep."}, {"oct\\.", "Oct."}, {"nov\\.", "Nov."}, {"dec\\.", "Dec."},
        {"etc\\.", "etc."}, {"e\\.g\\.", "e.g."}, {"i\\.e\\.", "i.e."}, {"vs\\.", "vs."},
        {"u\\.s\\.", "U.S."}, {"u\\.k\\.", "U.K."}, {"p\\.m\\.", "p.m."}, {"a\\.m\\.", "a.m."}
    };
    
    for (const auto& abbr : abbreviations.keys()) {
        result.replace(QRegularExpression("\\b" + abbr + "\\b"), abbreviations[abbr]);
    }
    
    // 4. 大写单词后的句号（如单词全部大写可能是缩写）
    result = result.replace(QRegularExpression("\\b([A-Z]{2,})\\b\\."), "\\1. ");
    
    // 5. 修复可能的断词（连字符在行尾）
    result.replace(QRegularExpression("-(\\s+|$)"), "");
    
    // 6. 正确处理引号
    result.replace("\"", "\"");
    result.replace("''", "\"");
    
    // 7. 段落规范化：多个空行合并为一个
    result.replace(QRegularExpression("\\n\\s*\\n"), "\n\n");
    
    return result.trimmed();
}

// 根据语言类型选择格式化方式
QString MainWindow::formatTextByLanguage(const QString& text) {
    if (text.isEmpty()) {
        return text;
    }
    
    // 检测文本语言类型
    int chinese = 0, english = 0;
    for (QChar c : text) {
        ushort ucs = c.unicode();
        if ((ucs >= 0x4E00 && ucs <= 0x9FFF) || 
            (ucs >= 0x3400 && ucs <= 0x4DBF)) {
            chinese++;
        } else if ((ucs >= 'A' && ucs <= 'Z') || (ucs >= 'a' && ucs <= 'z')) {
            english++;
        }
    }
    
    QString result;
    if (chinese > english) {
        // 中文为主，使用中文格式化
        result = formatChineseText(text);
        qDebug() << "[文本格式化] 使用中文格式化";
    } else if (english > chinese) {
        // 英文为主，使用英文格式化
        result = formatEnglishText(text);
        qDebug() << "[文本格式化] 使用英文格式化";
    } else {
        // 混合语言或无法判断，两种格式化都应用
        result = formatChineseText(text);
        result = formatEnglishText(result);
        qDebug() << "[文本格式化] 使用混合格式化";
    }
    
    return result;
}

// 保存预处理图片到D:\clearpng目录
QString MainWindow::saveProcessedImage(const cv::Mat& img, const QString& fileName) {
    QString outputDir = "D:/clearpng";
    QDir dir(outputDir);
    if (!dir.exists()) {
        bool created = dir.mkpath(outputDir);
        qDebug() << "[MainWindow] 创建目录: " << outputDir << " 结果:" << created;
    }
    
    QString filePath = outputDir + "/" + fileName + ".png";
    cv::Mat saveImg = img.clone();
    if (saveImg.channels() == 1) {
        cv::cvtColor(saveImg, saveImg, cv::COLOR_GRAY2BGR);
    }
    bool saved = cv::imwrite(filePath.toStdString(), saveImg);
    qDebug() << "[MainWindow] 保存图片: " << filePath << " 结果:" << saved;
    
    // 验证保存是否成功
    if (saved && QFile::exists(filePath)) {
        QFileInfo info(filePath);
        qDebug() << "[MainWindow] 图片已保存，大小: " << info.size() << " bytes";
    } else {
        qDebug() << "[MainWindow] 图片保存失败!";
    }
    
    return filePath;
}

// 评估图片质量的函数（用于选择最佳预处理效果）
double MainWindow::evaluateImageQuality(const cv::Mat& img) {
    if (img.empty()) return 0.0;
    
    cv::Mat gray;
    if (img.channels() == 3) {
        cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = img.clone();
    }
    
    // 计算梯度（边缘强度）
    cv::Mat gradX, gradY;
    cv::Sobel(gray, gradX, CV_64F, 1, 0, 3);
    cv::Sobel(gray, gradY, CV_64F, 0, 1, 3);
    
    cv::Mat magnitude;
    cv::magnitude(gradX, gradY, magnitude);
    
    // 计算平均梯度值（越高表示越清晰）
    cv::Scalar meanMag = cv::mean(magnitude);
    
    // 计算对比度
    cv::Scalar mean, stddev;
    cv::meanStdDev(gray, mean, stddev);
    
    // 综合评分：梯度*权重 + 对比度*权重
    return meanMag[0] * 0.6 + stddev[0] * 0.4;
}

// 计算稳定性评分：S_stable = 1 - Var(confidence)
// 稳定性越高越好，方差越小越稳定
double MainWindow::calculateStabilityScore(const OcrAttemptResult& attempt) const {
    const std::vector<double>& scores = attempt.scores;
    
    if (scores.size() < 2) {
        // 如果只有一条或没有识别结果，认为稳定性最高
        return 1.0;
    }
    
    // 计算平均值
    double sum = 0.0;
    for (double score : scores) {
        sum += score;
    }
    double mean = sum / scores.size();
    
    // 计算方差
    double variance = 0.0;
    for (double score : scores) {
        double diff = score - mean;
        variance += diff * diff;
    }
    variance /= scores.size();
    
    // S_stable = 1 - Var(confidence)
    // 方差范围通常在0到0.25之间（置信度0-1）
    // 限制结果在0到1之间
    double stability = 1.0 - variance;
    if (stability < 0.0) stability = 0.0;
    if (stability > 1.0) stability = 1.0;
    
    qDebug() << "[稳定性评分] 样本数:" << scores.size() << " 均值:" << mean << " 方差:" << variance << " 稳定性:" << stability;
    
    return stability;
}

MainWindow::OcrAttemptResult MainWindow::runBestOcrAttempt(const cv::Mat& originalImage)
{
    OcrAttemptResult best;
    if (originalImage.empty()) {
        qDebug() << "[runBestOcrAttempt] 原始图片为空，直接返回";
        return best;
    }

    qDebug() << "[runBestOcrAttempt] ========== 开始执行所有预处理策略 ==========";
    
    m_processedImgPath.clear();
    m_selectedPreprocessStrategy.clear();

    // 首先评估原图质量
    double originalQuality = evaluateImageQuality(originalImage);
    qDebug() << "[runBestOcrAttempt] 原图质量评分:" << originalQuality;

    // 定义预处理策略结构体
    struct PreprocessStrategy {
        QString name;
        cv::Mat processedImage;
        QString processedPath;
        double qualityScore;
    };
    
    std::vector<PreprocessStrategy> strategies;
    
    // 策略1：原图（始终保留作为基准）
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString originalFileName = timestamp + "_original";
    QString originalPath = saveProcessedImage(originalImage, originalFileName);
    qDebug() << "【保存】原图: " << originalPath;
    strategies.push_back({QString::fromUtf8("原图"), originalImage.clone(), originalPath, originalQuality});
    
    // 策略2：原图放大（始终执行，确保保存）
    cv::Mat enlargedOriginal;
    cv::resize(originalImage, enlargedOriginal, cv::Size(), 1.4, 1.4, cv::INTER_CUBIC);
    QString enlargedFileName = timestamp + "_enlarged";
    QString enlargedPath = saveProcessedImage(enlargedOriginal, enlargedFileName);
    qDebug() << "【保存】原图放大: " << enlargedPath;
    strategies.push_back({QString::fromUtf8("原图放大"), enlargedOriginal, enlargedPath, evaluateImageQuality(enlargedOriginal)});

    if (m_preprocessor != nullptr) {
        qDebug() << "[runBestOcrAttempt] === 开始执行所有预处理策略 ===";
        
        // 策略3：手写增强
        const QString hwFileName = timestamp + "_hw";
        qDebug() << "[runBestOcrAttempt] 正在执行策略3-手写增强，文件名: " << hwFileName;
        cv::Mat hwProcessed = m_preprocessor->processForHandwriting(originalImage, hwFileName.toStdString(), true);
        QString hwPath = QString::fromStdString(m_preprocessor->getProcessedPath());
        qDebug() << "[runBestOcrAttempt] 策略3-手写增强完成，路径=" << hwPath << " 宽=" << hwProcessed.cols << " 高=" << hwProcessed.rows;
        strategies.push_back({QString::fromUtf8("手写增强"), hwProcessed, hwPath, evaluateImageQuality(hwProcessed)});
        
        // 策略4：二值化增强
        const QString printFileName = timestamp + "_print";
        qDebug() << "[runBestOcrAttempt] 正在执行策略4-二值化增强，文件名: " << printFileName;
        cv::Mat printProcessed = m_preprocessor->processForPrinted(originalImage, printFileName.toStdString(), true);
        QString printPath = QString::fromStdString(m_preprocessor->getProcessedPath());
        qDebug() << "[runBestOcrAttempt] 策略4-二值化增强完成，路径=" << printPath << " 宽=" << printProcessed.cols << " 高=" << printProcessed.rows;
        strategies.push_back({QString::fromUtf8("二值化增强"), printProcessed, printPath, evaluateImageQuality(printProcessed)});
        
        // 策略5：对比度增强
        const QString contrastFileName = timestamp + "_contrast";
        qDebug() << "[runBestOcrAttempt] 正在执行策略5-对比度增强，文件名: " << contrastFileName;
        cv::Mat contrastProcessed = m_preprocessor->processForContrast(originalImage, contrastFileName.toStdString(), true);
        QString contrastPath = QString::fromStdString(m_preprocessor->getProcessedPath());
        qDebug() << "[runBestOcrAttempt] 策略5-对比度增强完成，路径=" << contrastPath << " 宽=" << contrastProcessed.cols << " 高=" << contrastProcessed.rows;
        strategies.push_back({QString::fromUtf8("对比度增强"), contrastProcessed, contrastPath, evaluateImageQuality(contrastProcessed)});
        
        // 策略6：边缘增强
        const QString edgeFileName = timestamp + "_edge";
        qDebug() << "[runBestOcrAttempt] 正在执行策略6-边缘增强，文件名: " << edgeFileName;
        cv::Mat edgeProcessed = m_preprocessor->processForEdge(originalImage, edgeFileName.toStdString(), true);
        QString edgePath = QString::fromStdString(m_preprocessor->getProcessedPath());
        qDebug() << "[runBestOcrAttempt] 策略6-边缘增强完成，路径=" << edgePath << " 宽=" << edgeProcessed.cols << " 高=" << edgeProcessed.rows;
        strategies.push_back({QString::fromUtf8("边缘增强"), edgeProcessed, edgePath, evaluateImageQuality(edgeProcessed)});
        
        qDebug() << "[runBestOcrAttempt] === 所有预处理策略执行完成 ===";
    } else {
        qDebug() << "[runBestOcrAttempt] 警告：m_preprocessor为空，跳过手写/二值化/对比度/边缘增强策略";
    }

    // 输出所有策略的质量评估结果
    qDebug() << "[runBestOcrAttempt] === 预处理质量评估 ===";
    for (const auto& s : strategies) {
        qDebug() << "[runBestOcrAttempt] 策略:" << s.name << " 质量评分:" << s.qualityScore << " 保存路径:" << s.processedPath;
    }
    
    qDebug() << "[runBestOcrAttempt] 共 " << strategies.size() << " 个预处理策略";
    
    // 对所有策略进行OCR识别（不再限制只选前3名，确保所有预处理图片都被使用）
    qDebug() << "[runBestOcrAttempt] === 开始对所有策略进行OCR识别 ===";
    std::vector<OcrAttemptResult> attempts;
    for (size_t i = 0; i < strategies.size(); ++i) {
        const auto& strategy = strategies[i];
        qDebug() << "[runBestOcrAttempt] 正在处理策略 " << (i+1) << "/" << strategies.size() << ": " << strategy.name;
        OcrAttemptResult result = runSingleOcrAttempt(strategy.processedImage, strategy.name);
        result.processedPath = strategy.processedPath;
        result.qualityScore = strategy.qualityScore;
        attempts.push_back(result);
        qDebug() << "[runBestOcrAttempt] 策略 " << strategy.name << " 识别完成，有效:" << result.valid;
    }

    // 步骤2：根据OCR识别结果选择最佳策略（使用新评分方案）
    // 评分方案：
    // 1. 平均置信度评分 S_conf = 1/N * Σ confidence_i
    // 2. 文本检测数量评分 S_count = N_detected / N_max (归一化)
    // 3. 稳定性评分 S_stable = 1 - Var(confidence)
    // 4. OCR综合评分 Score_ocr = 0.5*S_conf + 0.3*S_count + 0.2*S_stable
    // 5. 完整评分 Score_final = 0.6*Score_image + 0.4*Score_ocr
    
    // 第一步：计算所有策略的文本检测数量最大值（用于归一化）
    int maxTextLength = 0;
    for (const auto& attempt : attempts) {
        if (attempt.valid && attempt.text.length() > maxTextLength) {
            maxTextLength = attempt.text.length();
        }
    }
    if (maxTextLength == 0) maxTextLength = 1;  // 防止除零
    
    qDebug() << "[评分方案] 最大文本长度（用于归一化）:" << maxTextLength;
    
    double bestComposite = -1e9;
    
    for (const auto& attempt : attempts) {
        if (!attempt.valid) {
            continue;
        }
        
        const int textLength = attempt.text.length();
        
        // ===== 1. 平均置信度评分 S_conf =====
        // S_conf = 1/N * Σ confidence_i
        // 已经通过 attempt.averageScore 计算好了
        double S_conf = attempt.averageScore;
        
        // ===== 2. 文本检测数量评分 S_count =====
        // S_count = N_detected / N_max (归一化)
        double S_count = static_cast<double>(textLength) / maxTextLength;
        
        // ===== 3. 稳定性评分 S_stable =====
        // S_stable = 1 - Var(confidence)
        // 从 attempt.lines 获取每条识别结果的置信度来计算方差
        double S_stable = calculateStabilityScore(attempt);
        
        // ===== 4. OCR综合评分 Score_ocr =====
        // Score_ocr = 0.5*S_conf + 0.3*S_count + 0.2*S_stable
        double Score_ocr = 0.5 * S_conf + 0.3 * S_count + 0.2 * S_stable;
        
        // ===== 5. 完整评分 Score_final =====
        // Score_final = 0.6*Score_image + 0.4*Score_ocr
        // Score_image 使用 attempt.qualityScore（已归一化到0-1范围）
        double Score_image = attempt.qualityScore / 100.0;  // 归一化到0-1
        double Score_final = 0.6 * Score_image + 0.4 * Score_ocr;
        
        // 判断是否包含中文字符（用于评分偏好）
        bool containsChinese = false;
        for (const QChar& c : attempt.text) {
            if (c.unicode() >= 0x4E00 && c.unicode() <= 0x9FFF) {
                containsChinese = true;
                break;
            }
        }
        
        // 中文识别加分（提高中文识别准确性）
        double chineseBonus = containsChinese ? 0.05 : 0.0;  // 在最终评分上额外加5%
        
        // 策略偏好：手写增强和对比度增强更适合中文
        double strategyBonus = 0.0;
        if (containsChinese && (attempt.strategyName.contains(QString::fromUtf8("手写增强")) || 
                                attempt.strategyName.contains(QString::fromUtf8("对比度增强")))) {
            strategyBonus = 0.03;  // 额外加3%
        }
        
        // ===== 原图优先级加分 =====
        // 当原图足够清晰时，优先使用原图进行OCR识别
        double originalBonus = 0.0;
        bool isOriginal = attempt.strategyName.contains(QString::fromUtf8("原图")) && 
                         !attempt.strategyName.contains(QString::fromUtf8("放大"));
        if (isOriginal) {
            // 原图质量评分阈值，超过此阈值给予额外加分
            const double qualityThreshold = 50.0;  // 质量阈值
            if (attempt.qualityScore >= qualityThreshold) {
                // 根据质量评分给予不同程度的加分
                // 质量越高，加分越多
                originalBonus = 0.05 + (attempt.qualityScore - qualityThreshold) / 200.0;
                // 最大加分限制在15%
                if (originalBonus > 0.15) originalBonus = 0.15;
                qDebug() << "[原图优先级] 原图质量评分:" << attempt.qualityScore 
                         << " 超过阈值(" << qualityThreshold << ")，加分:" << originalBonus;
            }
        }
        
        // 最终综合评分
        const double composite = Score_final + chineseBonus + strategyBonus + originalBonus;
        
        qDebug() << "[评分方案] 策略:" << attempt.strategyName 
                 << " S_conf:" << S_conf 
                 << " S_count:" << S_count 
                 << " S_stable:" << S_stable
                 << " Score_ocr:" << Score_ocr
                 << " Score_image:" << Score_image
                 << " Score_final:" << Score_final
                 << " 中文:" << containsChinese 
                 << " 中文加分:" << chineseBonus
                 << " 策略加分:" << strategyBonus
                 << " 原图加分:" << originalBonus
                 << " 综合评分:" << composite;
        
        if (!best.valid || composite > bestComposite) {
            best = attempt;
            bestComposite = composite;
        }
    }

    if (!best.valid) {
        return best;
    }

    if (best.strategyName != QString::fromUtf8("原图") && m_preprocessor != nullptr) {
        const QString fileName =
            QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");

        cv::Mat savedMat;
        if (best.strategyName == QString::fromUtf8("手写增强")) {
            savedMat = m_preprocessor->processForHandwriting(originalImage, fileName.toStdString(), true);
        } else {
            savedMat = m_preprocessor->processForPrinted(originalImage, fileName.toStdString(), true);
        }

        m_processedImgPath = QString::fromStdString(m_preprocessor->getProcessedPath());
        cv::Mat finalInput = savedMat;
        if (!m_processedImgPath.isEmpty() && QFile::exists(m_processedImgPath)) {
            cv::Mat reload = cv::imread(m_processedImgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
            if (!reload.empty()) {
                finalInput = reload;
            }
        }

        OcrAttemptResult finalAttempt = runSingleOcrAttempt(finalInput, best.strategyName);
        if (finalAttempt.valid) {
            finalAttempt.processedPath = m_processedImgPath;
            best = finalAttempt;
        } else {
            best.processedPath = m_processedImgPath;
        }
    }

    m_selectedPreprocessStrategy = best.strategyName;
    return best;
}

void MainWindow::updateSidebarStats()
{
    QSqlQuery historyQuery(m_db);
    historyQuery.prepare("SELECT COUNT(*) FROM ocr_records WHERE user_id = ?");
    historyQuery.addBindValue(m_currentUserId);
    int historyCount = 0;
    if (historyQuery.exec() && historyQuery.next()) {
        historyCount = historyQuery.value(0).toInt();
    }

    int conversationCount = 0;
    QSqlQuery ensureConversationQuery(m_db);
    ensureConversationQuery.exec("CREATE TABLE IF NOT EXISTS conversation_history ("
                                 "id INT PRIMARY KEY AUTO_INCREMENT,"
                                 "user_id INT NOT NULL,"
                                 "conversation TEXT NOT NULL,"
                                 "create_time DATETIME DEFAULT CURRENT_TIMESTAMP)");

    QSqlQuery conversationQuery(m_db);
    conversationQuery.prepare("SELECT COUNT(*) FROM conversation_history WHERE user_id = ?");
    conversationQuery.addBindValue(m_currentUserId);
    if (conversationQuery.exec() && conversationQuery.next()) {
        conversationCount = conversationQuery.value(0).toInt();
    }

    const auto formatMetric = [](int value, const QString& label) {
        return QString(
            "<html><div style='text-align:center;'>"
            "<div style='color:#19d4de; font-size:30px; font-weight:700;'>%1</div>"
            "<div style='color:rgba(239,247,255,0.68); font-size:11px; margin-top:2px;'>%2</div>"
            "</div></html>").arg(value).arg(label);
    };

    ui->label_sideMetricA->setText(formatMetric(historyCount, QString::fromUtf8("识别档案")));
    ui->label_sideMetricB->setText(formatMetric(conversationCount, QString::fromUtf8("对话档案")));
    ui->label_sideMetricA->setToolTip(QString::fromUtf8("当前用户累计保存的 OCR 识别记录"));
    ui->label_sideMetricB->setToolTip(QString::fromUtf8("当前用户累计保存的 AI 对话记录"));
}

void MainWindow::appendAiMessage(const QString &speaker, const QString &content)
{
    ui->plainTextEdit_ai->moveCursor(QTextCursor::End);
    if (!ui->plainTextEdit_ai->toPlainText().trimmed().isEmpty()) {
        ui->plainTextEdit_ai->appendPlainText("");
    }
    ui->plainTextEdit_ai->appendPlainText(QString("[%1]").arg(speaker));
    ui->plainTextEdit_ai->appendPlainText(content.trimmed());
}

QString MainWindow::buildAiPrompt(const QString &userInput) const
{
    const QString trimmedInput = userInput.trimmed();
    const QString ocrText = ui->textBrowser->toPlainText().trimmed();

    if (ocrText.isEmpty()) {
        return trimmedInput;
    }

    return QString(
        "请基于以下 OCR 文本进行分析。\n\n"
        "OCR 文本：\n%1\n\n"
        "我的要求：\n%2\n\n"
        "请用清晰的中文回答，优先给出摘要，再给出关键词或补充说明。")
        .arg(ocrText, trimmedInput);
}

void MainWindow::setAiBusy(bool busy, const QString &statusText)
{
    m_aiBusy = busy;
    ui->btn_sendAi->setEnabled(!busy && !ui->textEdit_ai->toPlainText().trimmed().isEmpty());
    ui->btn_sendAi->setText(busy ? "AI 思考中..." : "发送给 AI");
    ui->textEdit_ai->setEnabled(!busy);

    if (!statusText.isEmpty()) {
        statusBar()->showMessage(statusText);
    }
}

void MainWindow::updateNavigationState(int index)
{
    QList<QPushButton*> buttons = {
        ui->btn_regn,
        ui->btn_zhaiyao,
        ui->btn_history
    };
    if (m_btnConversationHistory != nullptr) {
        buttons.append(m_btnConversationHistory);
    }
    buttons.append(ui->btn_searchLog);

    for (int i = 0; i < buttons.size(); ++i) {
        buttons[i]->setProperty("active", i == index);
        buttons[i]->style()->unpolish(buttons[i]);
        buttons[i]->style()->polish(buttons[i]);
        buttons[i]->update();
    }
}
// ===================== 数据库初始化 =====================
bool MainWindow::initDatabase1()
{
    m_db = QSqlDatabase::addDatabase("QMYSQL");
    m_db.setHostName("localhost");
    m_db.setPort(3306);
    m_db.setDatabaseName("my_db");
    m_db.setUserName("root");
    m_db.setPassword("123456"); // 改成你的密码

    bool ok = m_db.open();
    if(!ok){
        qDebug()<<"数据库打开失败："<<m_db.lastError().text();
    }else {
        qDebug() << "数据库打开成功！";
    }
    return ok;
}

// ===================== 保存OCR结果 =====================
void MainWindow::saveOcrResult(const QString &imgPath, const QString &ocrText)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO ocr_records(user_id, img_path, ocr_text) VALUES(?,?,?)");
    query.addBindValue(m_currentUserId);
    query.addBindValue(imgPath);
    query.addBindValue(ocrText);

    if(query.exec()){
        lastOcrId = query.lastInsertId().toInt();
        writeLog("OCR","识别成功，已保存到数据库 ID:"+QString::number(lastOcrId));
        updateSidebarStats();
    }else{
        writeLog("ERROR","OCR保存失败："+query.lastError().text());
    }
}

// ===================== 保存AI分析结果 =====================
void MainWindow::saveAiAnalyze(int ocrId, const QString &analyzeText)
{
    if(ocrId <=0) return;
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO ai_analysis(ocr_id, user_id, analyze_text) VALUES(?,?,?)");
    query.addBindValue(ocrId);
    query.addBindValue(m_currentUserId);
    query.addBindValue(analyzeText);

    if(query.exec()){
        writeLog("AI","分析完成，已关联OCR ID:"+QString::number(ocrId));
    }else{
        writeLog("ERROR","AI保存失败："+query.lastError().text());
    }
}

// ===================== 保存对话历史到数据库 =====================
void MainWindow::saveConversationHistory(const QString &conversation)
{
    if (!m_db.isOpen()) {
        writeLog("ERROR", "数据库未打开，无法保存对话历史");
        return;
    }
    
    QSqlQuery query(m_db);
    // 确保表存在
    query.exec("CREATE TABLE IF NOT EXISTS conversation_history ("
               "id INT PRIMARY KEY AUTO_INCREMENT,"
               "user_id INT NOT NULL,"
               "conversation TEXT NOT NULL,"
               "create_time DATETIME DEFAULT CURRENT_TIMESTAMP)");
    
    // 检查是否已存在相同的记录（文本内容和AI分析都一致）
    query.prepare("SELECT id FROM conversation_history WHERE user_id = ? AND conversation = ?");
    query.addBindValue(m_currentUserId);
    query.addBindValue(conversation);
    
    if (query.exec() && query.next()) {
        // 已存在相同记录，不保存
        writeLog("AI", "对话历史已存在，跳过保存");
        return;
    }
    
    // 不存在相同记录，执行插入
    query.prepare("INSERT INTO conversation_history(user_id, conversation) VALUES(?,?)");
    query.addBindValue(m_currentUserId);
    query.addBindValue(conversation);

    if(query.exec()){
        writeLog("AI", "对话历史已保存");
    }else{
        writeLog("ERROR", "对话历史保存失败：" + query.lastError().text());
    }
}

// ===================== 日志写入 =====================
void MainWindow::writeLog(const QString &type, const QString &content)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO system_logs(log_type, content) VALUES(?,?)");
    query.addBindValue(type);
    query.addBindValue(content);
    query.exec();
    if (ui) {
        updateSidebarStats();
    }
}

// ===================== 加载日志到UI =====================
void MainWindow::loadLogToUI()
{
    ui->tableWidget_log->setColumnCount(4);
    ui->tableWidget_log->setHorizontalHeaderLabels({"ID","类型","内容","时间"});
    ui->tableWidget_log->setRowCount(0);
    // 隐藏左边序号列
    ui->tableWidget_log->verticalHeader()->setVisible(false);

    // 铺满窗口、自适应列宽
    ui->tableWidget_log->horizontalHeader()->setStretchLastSection(true);
    ui->tableWidget_log->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM system_logs ORDER BY create_time DESC LIMIT 100");

    int row=0;
    while(query.next()){
        ui->tableWidget_log->insertRow(row);
        ui->tableWidget_log->setItem(row,0,new QTableWidgetItem(query.value("id").toString()));
        ui->tableWidget_log->setItem(row,1,new QTableWidgetItem(query.value("log_type").toString()));
        ui->tableWidget_log->setItem(row,2,new QTableWidgetItem(query.value("content").toString()));
        ui->tableWidget_log->setItem(row,3,new QTableWidgetItem(query.value("create_time").toString()));
        row++;
    }
}

// ===================== 加载历史记录 =====================
void MainWindow::loadHistoryToUI()
{
    ui->tableWidget_history->setColumnCount(3);
    ui->tableWidget_history->setHorizontalHeaderLabels({"ID","时间","图片路径"});
    ui->tableWidget_history->setRowCount(0);
    // 隐藏左边序号列
    ui->tableWidget_history->verticalHeader()->setVisible(false);

    // 铺满窗口、自适应列宽
    ui->tableWidget_history->horizontalHeader()->setStretchLastSection(true);
    ui->tableWidget_history->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT o.id,o.img_path,o.ocr_text,o.create_time,a.analyze_text
        FROM ocr_records o
        LEFT JOIN ai_analysis a ON o.id=a.ocr_id
        WHERE o.user_id = ?
        ORDER BY o.create_time DESC
    )");
    query.addBindValue(m_currentUserId);
    query.exec();

    int row=0;
    while(query.next()){
        ui->tableWidget_history->insertRow(row);
        ui->tableWidget_history->setItem(row,0,new QTableWidgetItem(query.value("id").toString()));
        ui->tableWidget_history->setItem(row,1,new QTableWidgetItem(query.value("create_time").toString()));
        ui->tableWidget_history->setItem(row,2,new QTableWidgetItem(query.value("img_path").toString()));
        row++;
    }
}
// ===================== 图像预处理 =====================
cv::Mat MainWindow::preprocessImage(const QString& imgPath) {
    if (m_preprocessor == nullptr) {
        qDebug() << "Image preprocessor not initialized";
        return cv::Mat();
    }
    
    cv::Mat src = cv::imread(imgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
    if (src.empty()) {
        qDebug() << "Failed to read image:" << imgPath;
        return cv::Mat();
    }
    
    // 生成唯一文件名（使用时间戳）
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    
    // 执行预处理：增强 + 二值化 + 去噪 + 倾斜校正，并保存到 D:/clearpng
    cv::Mat processed = m_preprocessor->process(src, timestamp.toStdString(), true);
    
    // 保存处理后的图片路径
    m_processedImgPath = QString::fromStdString(m_preprocessor->getProcessedPath());
    
    qDebug() << "Image preprocessing completed. Processed image saved to:" << m_processedImgPath;

    if (!m_processedImgPath.isEmpty() && QFile::exists(m_processedImgPath)) {
        cv::Mat savedProcessed = cv::imread(m_processedImgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
        if (!savedProcessed.empty()) {
            return savedProcessed;
        }
    }

    return processed;
}

// 图像预处理（带记录ID）
cv::Mat MainWindow::preprocessImage(const QString& imgPath, int recordId) {
    if (m_preprocessor == nullptr) {
        qDebug() << "Image preprocessor not initialized";
        return cv::Mat();
    }
    
    cv::Mat src = cv::imread(imgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
    if (src.empty()) {
        qDebug() << "Failed to read image:" << imgPath;
        return cv::Mat();
    }
    
    // 使用记录ID作为文件名
    QString fileName = QString::number(recordId);
    
    // 执行预处理：增强 + 二值化 + 去噪 + 倾斜校正，并保存到 D:/clearpng
    cv::Mat processed = m_preprocessor->process(src, fileName.toStdString(), true);
    
    // 保存处理后的图片路径
    m_processedImgPath = QString::fromStdString(m_preprocessor->getProcessedPath());
    
    qDebug() << "Image preprocessing completed. Processed image saved to:" << m_processedImgPath;

    if (!m_processedImgPath.isEmpty() && QFile::exists(m_processedImgPath)) {
        cv::Mat savedProcessed = cv::imread(m_processedImgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
        if (!savedProcessed.empty()) {
            return savedProcessed;
        }
    }

    return processed;
}

// ===================== 选择图片 + OCR识别 =====================
void MainWindow::SetImage()
{
    ui->stackedWidget->setCurrentIndex(0);
    updateNavigationState(0);
    ui->textBrowser->clear();
    statusBar()->showMessage("正在等待选择图片...");
    m_imgPath = QFileDialog::getOpenFileName(this, "导入图片", "", "Image File (*.png *.jpg *.bmp)");
    if (m_imgPath.isEmpty()) {
        statusBar()->showMessage("已取消导入图片");
        return;
    }

    statusBar()->showMessage("正在进行图像预处理和多策略识别...");

    cv::Mat originalImg = cv::imread(m_imgPath.toLocal8Bit().constData(), cv::IMREAD_COLOR);
    if (originalImg.empty()) {
        statusBar()->showMessage("图片读取失败");
        return;
    }

    m_originalPreviewImage = QImage(m_imgPath);
    m_processedPreviewImage = QImage();
    m_visualizedPreviewImage = QImage();
    m_processedImgPath.clear();

    // 先运行OCR识别，找到最佳策略
    OcrAttemptResult bestAttempt = runBestOcrAttempt(originalImg);
    if (!bestAttempt.valid) {
        statusBar()->showMessage("未识别到可用文本");
        return;
    }

    // 使用最佳策略对应的预处理图片作为显示和保存的图片
    if (m_preprocessor != nullptr && !bestAttempt.processedPath.isEmpty() && QFile::exists(bestAttempt.processedPath)) {
        m_processedImgPath = bestAttempt.processedPath;
        m_processedPreviewImage = QImage(bestAttempt.processedPath);
    } else if (!bestAttempt.sourceImage.empty()) {
        // 如果没有保存的文件，使用内存中的处理后图片
        const QString fileName = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
        cv::Mat finalProcessed = m_preprocessor->process(originalImg, fileName.toStdString(), true);
        m_processedImgPath = QString::fromStdString(m_preprocessor->getProcessedPath());
        m_processedPreviewImage = matToPreviewImage(finalProcessed);
    } else if (m_processedPreviewImage.isNull()) {
        m_processedPreviewImage = matToPreviewImage(bestAttempt.sourceImage);
    }
    m_visualizedPreviewImage = matToPreviewImage(bestAttempt.visualizedImage);
    updateImagePreview();

    QString ocrText;
    for (const auto& s : bestAttempt.lines) {
        const QString line = QString::fromUtf8(s.c_str());
        ui->textBrowser->append(line);
        ocrText += line + "\n";
    }
    
    // 英文文本格式化已移至文本纠错功能中处理

    if (!m_processedImgPath.isEmpty() && QFile::exists(m_processedImgPath)) {
        statusBar()->showMessage(QString("已使用%1完成预处理并保存到 %2，正在展示识别结果")
                                 .arg(m_selectedPreprocessStrategy, m_processedImgPath));
    } else {
        statusBar()->showMessage(QString("已使用%1完成识别").arg(m_selectedPreprocessStrategy));
    }

    if (!ocrText.isEmpty()) {
        // 保存OCR识别结果，记录原始图片路径和处理后图片路径
        if (m_db.isOpen()) {
            // 如果有处理后的图片，保存处理后的路径；否则保存原始路径
            QString savePath = m_processedImgPath.isEmpty() ? m_imgPath : m_processedImgPath;
            saveOcrResult(savePath, ocrText);
            
            // 将预处理后的图片重命名为记录ID
            if (!m_processedImgPath.isEmpty() && lastOcrId > 0) {
                QString newPath = QString("D:/clearpng/%1.png").arg(lastOcrId);
                QFile::rename(m_processedImgPath, newPath);
                m_processedImgPath = newPath;
                
                // 更新数据库中的图片路径
                QSqlQuery updateQuery(m_db);
                updateQuery.prepare("UPDATE ocr_records SET img_path = ? WHERE id = ?");
                updateQuery.addBindValue(newPath);
                updateQuery.addBindValue(lastOcrId);
                updateQuery.exec();
            }
            
            statusBar()->showMessage("OCR识别完成，结果已写入历史记录");
        } else {
            m_offlineQueue.enqueue(qMakePair(m_imgPath, ocrText));
            statusBar()->showMessage(QString("数据库离线，已加入待处理队列（共 %1 条）").arg(m_offlineQueue.size()));
            writeLog("WARN", "数据库离线，OCR结果已加入离线队列");
        }
    } else {
        statusBar()->showMessage("未识别到可用文本");
    }
}

#include<QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QJsonDocument>

// ===================== 异步自动纠错OCR文本 =====================
void MainWindow::autoCorrectOcrText(const QString &imgPath, const QString &originalText)
{
    if (m_aiBusy) {
        // 如果AI正在忙，加入队列稍后处理
        m_offlineQueue.enqueue(qMakePair(imgPath, originalText));
        return;
    }
    
    setAiBusy(true, "正在进行OCR文本纠错...");
    
    QString prompt = QString(
        "你是一个专业的多语言文本处理专家，请对以下OCR识别文本进行全面处理：\n\n"
        "处理要求：\n"
        "1. 语言识别：自动识别文本的语言类型（中文、英文、混合语言等）\n"
        "2. 修正错别字：只修正因OCR识别产生的错别字、漏字、连字和断字\n"
        "3. 整理格式：去除多余的空格、空行和重复字符\n"
        "4. 标点修正：确保使用正确的标点符号（中文用中文标点，英文用英文标点）\n"
        "5. 段落重组：合理划分段落，使文本结构清晰\n"
        "6. 大小写规范：根据上下文规范大小写\n"
        "7. 保持原语言：绝对不要翻译，不要改写成中文；英文输出英文，日文输出日文，混合语言保持混合\n"
        "8. 不要解释，不要总结，只输出纠错后的原文\n\n"
        "待处理文本：\n%1\n\n"
        "请直接输出处理后的文本，不要添加额外说明。").arg(originalText);
    
    QNetworkRequest request;
    request.setUrl(QUrl("https://api.deepseek.com/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer sk-493f1a82b42b46c09b55d2099f055a9b");

    QJsonArray messages;
    QJsonObject systemMsg;
    systemMsg["role"] = "system";
    systemMsg["content"] = "You are a multilingual OCR correction engine. Never translate. Keep the original language and script exactly as the source text.";
    
    QJsonObject userMsg;
    userMsg["role"] = "user";
    userMsg["content"] = prompt;
    
    messages.append(systemMsg);
    messages.append(userMsg);

    QJsonObject requestBody;
    requestBody["messages"] = messages;
    requestBody["model"] = "deepseek-chat";
    requestBody["max_tokens"] = 2048;
    requestBody["stream"] = false;  // 非流式返回，方便处理结果
    requestBody["temperature"] = 0.3;  // 较低温度，更保守的纠错

    QNetworkReply *reply = manager->post(request, QJsonDocument(requestBody).toJson());
    
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        QString correctedText = originalText;  // 默认使用原始文本
        
        if (reply->error() == QNetworkReply::NoError) {
            QByteArray response = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(response);
            
            if (!doc.isNull() && doc.isObject()) {
                QJsonObject obj = doc.object();
                if (obj.contains("choices")) {
                    QJsonArray choices = obj["choices"].toArray();
                    if (!choices.isEmpty()) {
                        QJsonObject choice = choices[0].toObject();
                        if (choice.contains("message")) {
                            QJsonObject message = choice["message"].toObject();
                            correctedText = message["content"].toString().trimmed();
                            
                            // 如果纠错结果为空，使用原始文本
                            if (correctedText.isEmpty()) {
                                correctedText = originalText;
                            } else {
                                writeLog("AI", "OCR文本纠错完成");
                            }
                            
                            // 对纠错后的文本进行格式化处理
                            correctedText = formatTextByLanguage(correctedText);
                        }
                    }
                }
            }
        } else {
            writeLog("ERROR", "OCR文本纠错失败: " + reply->errorString());
        }
        
        // 保存纠错后的文本到数据库
        if (m_db.isOpen()) {
            saveOcrResult(imgPath, correctedText);
            
            // 如果纠错后的文本与原文本不同，显示纠错结果
            if (correctedText != originalText) {
                ui->textBrowser->clear();
                ui->textBrowser->append("【纠错后文本】");
                ui->textBrowser->append(correctedText);
                statusBar()->showMessage("OCR识别完成，文本已自动纠错");
            } else {
                statusBar()->showMessage("OCR识别完成");
            }
        } else {
            m_offlineQueue.enqueue(qMakePair(imgPath, correctedText));
            statusBar()->showMessage(QString("数据库离线，已加入待处理队列（共 %1 条）").arg(m_offlineQueue.size()));
            writeLog("WARN", "数据库离线，OCR结果已加入离线队列");
        }
        
        setAiBusy(false, "OCR识别完成");
        reply->deleteLater();
    });
    
    connect(reply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::errorOccurred), this, [=](QNetworkReply::NetworkError) {
        // 如果纠错失败，保存原始文本
        if (m_db.isOpen()) {
            saveOcrResult(imgPath, originalText);
            statusBar()->showMessage("OCR识别完成，纠错失败，已保存原始文本");
        }
        setAiBusy(false, "OCR识别完成");
        reply->deleteLater();
    });
}

// ===================== 自动生成摘要 =====================
void MainWindow::generateSummary(const QString &text)
{
    if (text.isEmpty()) {
        return;
    }
    
    statusBar()->showMessage("正在生成文本摘要...");
    writeLog("INFO", "开始自动生成摘要");
    
    QString prompt = QString(
        "请提炼这段文本的核心摘要，并列出 3 到 5 个关键词。\n\n"
        "文本内容：\n%1").arg(text);
    
    QNetworkRequest request;
    request.setUrl(QUrl("https://api.deepseek.com/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer sk-493f1a82b42b46c09b55d2099f055a9b");

    QJsonArray messages;
    QJsonObject systemMsg;
    systemMsg["role"] = "system";
    systemMsg["content"] = "You are a helpful assistant";
    
    QJsonObject userMsg;
    userMsg["role"] = "user";
    userMsg["content"] = prompt;
    
    messages.append(systemMsg);
    messages.append(userMsg);

    QJsonObject requestBody;
    requestBody["messages"] = messages;
    requestBody["model"] = "deepseek-chat";
    requestBody["max_tokens"] = 1024;
    requestBody["stream"] = false;
    requestBody["temperature"] = 0.7;

    QNetworkReply *reply = manager->post(request, QJsonDocument(requestBody).toJson());
    
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        if (reply->error() == QNetworkReply::NoError) {
            QByteArray response = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(response);
            
            if (!doc.isNull() && doc.isObject()) {
                QJsonObject obj = doc.object();
                if (obj.contains("choices")) {
                    QJsonArray choices = obj["choices"].toArray();
                    if (!choices.isEmpty()) {
                        QJsonObject choice = choices[0].toObject();
                        if (choice.contains("message")) {
                            QJsonObject message = choice["message"].toObject();
                            QString summary = message["content"].toString().trimmed();
                            
                            if (!summary.isEmpty()) {
                                // 显示摘要到AI分析区域
                                ui->stackedWidget->setCurrentIndex(1);
                                updateNavigationState(1);
                                appendAiMessage("文本摘要", summary);
                                writeLog("AI", "摘要生成完成");
                                statusBar()->showMessage("摘要生成完成");
                                
                                // 保存AI分析结果到数据库
                                if (lastOcrId > 0 && m_db.isOpen()) {
                                    saveAiAnalyze(lastOcrId, summary);
                                }
                            }
                        }
                    }
                }
            }
        } else {
            writeLog("ERROR", "摘要生成失败: " + reply->errorString());
            statusBar()->showMessage("摘要生成失败");
        }
        
        reply->deleteLater();
    });
    
    connect(reply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::errorOccurred), this, [=](QNetworkReply::NetworkError) {
        reply->deleteLater();
    });
}
#include<QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QJsonDocument>
QString aiResult;
// ===================== AI发送 =====================
void MainWindow::on_btn_sendAi_clicked()
{
    //获取文本框内容
    QString text = ui->textEdit_ai->toPlainText();
    if (m_aiBusy) {
        statusBar()->showMessage("AI 正在处理中，请稍候");
        return;
    }
    if (text.trimmed().isEmpty()) {
        statusBar()->showMessage("请输入补充说明后再发送给 AI");
        return;
    }

    const QString finalPrompt = buildAiPrompt(text);

    ui->textEdit_ai->clear();
    appendAiMessage("我的问题", text);
    appendAiMessage("AI 助手", "正在整理 OCR 上下文并生成回答，请稍候...");

    //https://platform.deepseek.com/api_keys
    QNetworkRequest request;
    request.setUrl(QUrl("https://api.deepseek.com/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer sk-493f1a82b42b46c09b55d2099f055a9b");

    QJsonArray messages;

    QJsonObject systemMsg;
    systemMsg["role"] = "system";
    systemMsg["content"] = "You are a helpful assistant";

    QJsonObject userMsg;
    userMsg["role"] = "user";
    userMsg["content"] = finalPrompt;

    messages.append(systemMsg);
    messages.append(userMsg);

    QJsonObject requestBody;
    requestBody["messages"] = messages;
    requestBody["model"] = "deepseek-chat";
    requestBody["max_tokens"] = 2048;
    requestBody["stream"] = true;
    requestBody["temperature"] = 1;

    //发送请求
    QNetworkReply *reply = manager->post(request, QJsonDocument(requestBody).toJson());
    aiResult.clear();
    ui->plainTextEdit_ai->moveCursor(QTextCursor::End);
    setAiBusy(true, "AI 请求已发送，正在接收结果...");
    qDebug() << "99999";
    //处理数据
    connect(reply, &QNetworkReply::readyRead, this, [=]{
        qDebug() << "111";
        while (reply->canReadLine())
        {
            QString line = reply->readLine().trimmed();

            qDebug() << line;
            if (line.startsWith("data: "))    //以 data: 开头的数据
            {
                line.remove(0, 6);

                QJsonParseError error;

                QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &error);

                if (error.error == QJsonParseError::NoError)    //是个json对象
                {
                    QString content = doc.object()["choices"].toArray().first()
                    .toObject()["delta"].toObject()["content"].toString();

                    if (!content.isEmpty())
                    {
                        if (aiResult.isEmpty()) {
                            const QString buffer = ui->plainTextEdit_ai->toPlainText();
                            const QString marker = "[AI 助手]\n正在整理 OCR 上下文并生成回答，请稍候...";
                            if (buffer.endsWith(marker)) {
                                ui->plainTextEdit_ai->setPlainText(buffer.left(buffer.size() - marker.size()).trimmed());
                                ui->plainTextEdit_ai->moveCursor(QTextCursor::End);
                                if (!ui->plainTextEdit_ai->toPlainText().trimmed().isEmpty()) {
                                    ui->plainTextEdit_ai->appendPlainText("");
                                }
                                ui->plainTextEdit_ai->appendPlainText("[AI 助手]");
                            }
                        }
                        ui->plainTextEdit_ai->moveCursor(QTextCursor::End);
                        ui->plainTextEdit_ai->insertPlainText(content);
                        aiResult += content;
                    }
                }
            }
        }
    });

    connect(reply, &QNetworkReply::finished, this, [=]{
        qDebug() << "33";
        if (aiResult.trimmed().isEmpty()) {
            appendAiMessage("系统提示", "本次未收到有效回复，请稍后重试。");
        }
        ui->plainTextEdit_ai->moveCursor(QTextCursor::End);
        ui->plainTextEdit_ai->insertPlainText("\n");
        
        // 保存对话输出框的完整内容到数据库
        QString fullConversation = ui->plainTextEdit_ai->toPlainText();
        saveConversationHistory(fullConversation);
        
        setAiBusy(false, "AI 分析完成");
        reply->deleteLater();
    });
    // 处理网络请求错误
    connect(reply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::errorOccurred), this, [=](QNetworkReply::NetworkError code) {
        qDebug() << "Network error occurred:" << code << reply->errorString();
        appendAiMessage("系统提示", "网络请求出错: " + reply->errorString());
        setAiBusy(false, "AI 请求失败: " + reply->errorString());
        reply->deleteLater();
    });

}
// ===================== 摘要提取（手动触发） =====================
void MainWindow::on_btn_zhaiyao_clicked()
{
    // 获取当前显示的文本（优先使用已纠错的文本）
    QString currentText = ui->textBrowser->toPlainText().trimmed();
    
    if (currentText.isEmpty()) {
        statusBar()->showMessage("请先进行OCR识别或文本纠错，获取文本后再生成摘要");
        return;
    }
    
    // 切换到AI页面
    ui->stackedWidget->setCurrentIndex(1);
    updateNavigationState(1);
    
    // 使用当前显示的文本生成摘要
    generateSummary(currentText);
    
    statusBar()->showMessage("正在生成文本摘要...");
    writeLog("UI", "手动触发AI摘要生成");
}

// ===================== OCR文本纠错（手动触发） =====================
void MainWindow::on_btn_correct_clicked()
{
    QString ocrText = ui->textBrowser->toPlainText().trimmed();
    
    if (ocrText.isEmpty()) {
        statusBar()->showMessage("请先进行OCR识别，获取文本后再进行纠错");
        return;
    }
    
    // 使用独立的AI请求进行文本纠错
    manualCorrectOcrText(ocrText);
    
    statusBar()->showMessage("正在进行OCR文本纠错...");
    writeLog("AI", "手动触发OCR文本纠错");
}

// ===================== 手动触发文本纠错（独立AI请求） =====================
void MainWindow::manualCorrectOcrText(const QString &originalText)
{
    if (m_aiBusy) {
        statusBar()->showMessage("AI 正在处理中，请稍候");
        return;
    }
    
    setAiBusy(true, "正在进行文本纠错...");
    
    QString prompt = QString(
        "你是一个专业的多语言文本处理专家，请对以下OCR识别文本进行全面处理：\n\n"
        "处理要求：\n"
        "1. 语言识别：自动识别文本的语言类型（中文、英文、混合语言等）\n"
        "2. 修正错别字：只修正因OCR识别产生的错别字、漏字、连字和断字\n"
        "3. 整理格式：去除多余的空格、空行和重复字符\n"
        "4. 标点修正：确保使用正确的标点符号（中文用中文标点，英文用英文标点）\n"
        "5. 段落重组：合理划分段落，使文本结构清晰\n"
        "6. 大小写规范：根据上下文规范大小写\n"
        "7. 保持原语言：绝对不要翻译，不要改写成中文；英文输出英文，日文输出日文，混合语言保持混合\n"
        "8. 不要解释，不要总结，只输出纠错后的原文\n\n"
        "待处理文本：\n%1\n\n"
        "请直接输出处理后的文本，不要添加额外说明。").arg(originalText);
    
    QNetworkRequest request;
    request.setUrl(QUrl("https://api.deepseek.com/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", "Bearer sk-493f1a82b42b46c09b55d2099f055a9b");

    QJsonArray messages;
    QJsonObject systemMsg;
    systemMsg["role"] = "system";
    systemMsg["content"] = "You are a multilingual OCR correction engine. Never translate. Keep the original language and script exactly as the source text.";
    
    QJsonObject userMsg;
    userMsg["role"] = "user";
    userMsg["content"] = prompt;
    
    messages.append(systemMsg);
    messages.append(userMsg);

    QJsonObject requestBody;
    requestBody["messages"] = messages;
    requestBody["model"] = "deepseek-chat";
    requestBody["max_tokens"] = 2048;
    requestBody["stream"] = false;
    requestBody["temperature"] = 0.3;

    QNetworkReply *reply = manager->post(request, QJsonDocument(requestBody).toJson());
    
    connect(reply, &QNetworkReply::finished, this, [=, this]() {
        QString correctedText = originalText;
        
        if (reply->error() == QNetworkReply::NoError) {
            QByteArray response = reply->readAll();
            QJsonDocument doc = QJsonDocument::fromJson(response);
            
            if (!doc.isNull() && doc.isObject()) {
                QJsonObject obj = doc.object();
                if (obj.contains("choices")) {
                    QJsonArray choices = obj["choices"].toArray();
                    if (!choices.isEmpty()) {
                        QJsonObject choice = choices[0].toObject();
                        if (choice.contains("message")) {
                            QJsonObject message = choice["message"].toObject();
                            correctedText = message["content"].toString().trimmed();
                            
                            if (correctedText.isEmpty()) {
                                correctedText = originalText;
                            }
                        }
                    }
                }
            }
        }
        
        // 更新显示的文本
        ui->textBrowser->clear();
        ui->textBrowser->append("【纠错后文本】");
        ui->textBrowser->append(correctedText);
        
        // 保存到数据库
        if (m_db.isOpen() && !m_imgPath.isEmpty()) {
            saveOcrResult(m_imgPath, correctedText);
        }
        
        statusBar()->showMessage("文本纠错完成");
        writeLog("AI", "手动文本纠错完成");
        setAiBusy(false, "文本纠错完成");
        reply->deleteLater();
    });
    
    connect(reply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::errorOccurred), this, [=](QNetworkReply::NetworkError) {
        statusBar()->showMessage("文本纠错失败");
        setAiBusy(false, "文本纠错失败");
        reply->deleteLater();
    });
}


void MainWindow::on_btn_regn_clicked()
{
    ui->stackedWidget->setCurrentIndex(0);
    updateNavigationState(0);
    statusBar()->showMessage("已切换到文本识别页面");
}

// ===================== 历史记录 =====================
void MainWindow::on_btn_history_clicked()
{
    ui->stackedWidget->setCurrentIndex(2);
    updateNavigationState(2);
    loadHistoryToUI();
    statusBar()->showMessage("已加载历史记录");
    writeLog("UI","打开历史记录页面");
}

void MainWindow::on_btn_conversationHistory_clicked()
{
    if (m_conversationPageIndex < 0) {
        return;
    }

    ui->stackedWidget->setCurrentIndex(m_conversationPageIndex);
    updateNavigationState(3);
    loadConversationHistoryPage();
    statusBar()->showMessage(QString::fromUtf8("已加载历史对话记录"));
    writeLog("UI", QString::fromUtf8("打开对话历史页面"));
}
// ===================== 日志查询 =====================
void MainWindow::on_btn_searchLog_clicked()
{
    loadLogToUI();
    ui->stackedWidget->setCurrentIndex(3);
    updateNavigationState(4);
    statusBar()->showMessage("已刷新系统日志");
    writeLog("UI","打开日志记录页面");
    qDebug()<<"11111111111";
}

void MainWindow::on_btn_setAvatar_clicked()
{
    const QString startPath = m_avatarPath.isEmpty() ? "D:/bisheibackground" : QFileInfo(m_avatarPath).absolutePath();
    const QString imagePath = QFileDialog::getOpenFileName(
        this,
        "选择头像图片",
        startPath,
        "Image File (*.png *.jpg *.jpeg *.bmp)"
    );

    if (imagePath.isEmpty()) {
        statusBar()->showMessage("已取消设置头像");
        return;
    }

    applyAvatarImage(imagePath, true);
}

void MainWindow::on_btn_setBackground_clicked()
{
    const QString startPath = m_backgroundPath.isEmpty() ? "D:/bisheibackground" : QFileInfo(m_backgroundPath).absolutePath();
    const QString imagePath = QFileDialog::getOpenFileName(
        this,
        "选择背景图片",
        startPath,
        "Image File (*.png *.jpg *.jpeg *.bmp)"
    );

    if (imagePath.isEmpty()) {
        statusBar()->showMessage("已取消更换背景图片");
        return;
    }

    applyBackgroundImage(imagePath, true);
}
// ===================== 点击历史查看详情 =====================
void MainWindow::on_tableWidget_history_cellClicked(int row, int)
{
    QString id = ui->tableWidget_history->item(row,0)->text();
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT o.ocr_text,a.analyze_text
        FROM ocr_records o
        LEFT JOIN ai_analysis a ON o.id=a.ocr_id WHERE o.id=?
    )");
    query.addBindValue(id);
    if(query.exec() && query.next()){
        ui->text_history_ocr->setText(query.value("ocr_text").toString());
        ui->text_history_ai->setText(query.value("analyze_text").toString());
    }
}

void MainWindow::on_tableWidget_conversation_cellClicked(int row, int)
{
    if (m_tableConversationHistory == nullptr || m_textConversationDetail == nullptr) {
        return;
    }

    QTableWidgetItem *idItem = m_tableConversationHistory->item(row, 0);
    if (idItem == nullptr) {
        return;
    }

    QSqlQuery query(m_db);
    query.prepare("SELECT conversation FROM conversation_history WHERE id = ? AND user_id = ?");
    query.addBindValue(idItem->text());
    query.addBindValue(m_currentUserId);
    if (query.exec() && query.next()) {
        m_textConversationDetail->setPlainText(query.value("conversation").toString());
    }
}

void MainWindow::processOfflineQueue()
{
    if (m_offlineQueue.isEmpty()) return;
    if (!m_db.isOpen() && !m_db.open()) return;

    int processed = 0;
    while (!m_offlineQueue.isEmpty()) {
        const auto item = m_offlineQueue.dequeue();
        saveOcrResult(item.first, item.second);
        ++processed;
    }
    statusBar()->showMessage(QString("离线队列已处理 %1 条记录").arg(processed));
    writeLog("INFO", QString("离线队列处理完成，共 %1 条").arg(processed));
}

// ===================== 退出登录/切换用户 =====================
void MainWindow::on_btn_logout_clicked()
{
    writeLog("INFO", QString("用户 %1 退出登录").arg(m_currentUsername));
    
    // 关闭数据库连接
    if (m_db.isOpen()) {
        m_db.close();
    }
    
    // 关闭当前窗口并重新启动登录流程
    this->close();
    
    // 创建新的主窗口实例，触发登录流程
    MainWindow *newMainWindow = new MainWindow();
    newMainWindow->show();
}
