#include "authdialog.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QVBoxLayout>
#include <QPainter>
#include <QGradient>

AuthDialog::AuthDialog(QSqlDatabase db, QWidget *parent)
    : QDialog(parent), m_db(db)
{
    setWindowTitle("AI OCR - 用户登录");
    setModal(true);
    resize(420, 420);
    setStyleSheet(R"(
        QDialog {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #0a1628, stop:1 #1a2a4a);
        }
    )");

    // 创建主容器
    auto *mainFrame = new QFrame(this);
    mainFrame->setObjectName("mainFrame");
    mainFrame->setStyleSheet(R"(
        QFrame#mainFrame {
            background: rgba(20, 30, 50, 0.9);
            border-radius: 16px;
            border: 1px solid rgba(31, 211, 221, 0.2);
        }
    )");
    
    // 添加阴影效果
    auto *shadowEffect = new QGraphicsDropShadowEffect(this);
    shadowEffect->setBlurRadius(20);
    shadowEffect->setColor(QColor(31, 211, 221, 80));
    shadowEffect->setOffset(0, 0);
    mainFrame->setGraphicsEffect(shadowEffect);

    // Logo区域
    auto *logoLabel = new QLabel(this);
    logoLabel->setFixedSize(80, 80);
    logoLabel->setStyleSheet(R"(
        QLabel {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #1fd3dd, stop:1 #0d9488);
            border-radius: 40px;
        }
    )");
    
    // 在logo上绘制简单图标
    QPixmap logoPixmap(80, 80);
    logoPixmap.fill(Qt::transparent);
    QPainter painter(&logoPixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(QColor(255, 255, 255), 3);
    painter.setPen(pen);
    painter.drawRect(20, 25, 40, 30);
    painter.drawLine(25, 30, 35, 40);
    painter.drawLine(35, 40, 55, 20);
    logoLabel->setPixmap(logoPixmap);

    auto *titleLabel = new QLabel("AI OCR 识别系统", this);
    titleLabel->setStyleSheet(R"(
        QLabel {
            font-size: 22px;
            font-weight: 700;
            color: #ffffff;
        }
    )");

    auto *subtitleLabel = new QLabel("登录或注册以开始使用", this);
    subtitleLabel->setStyleSheet(R"(
        QLabel {
            font-size: 14px;
            color: rgba(255, 255, 255, 0.6);
        }
    )");

    // 用户名输入
    auto *userFrame = new QFrame(this);
    userFrame->setStyleSheet(R"(
        QFrame {
            background: rgba(255, 255, 255, 0.05);
            border-radius: 10px;
            border: 1px solid rgba(255, 255, 255, 0.1);
        }
        QFrame:focus-within {
            border-color: rgba(31, 211, 221, 0.6);
        }
    )");

    auto *userIcon = new QLabel(this);
    userIcon->setFixedSize(24, 24);
    userIcon->setStyleSheet("color: rgba(31, 211, 221, 0.8);");
    userIcon->setText("👤");
    userIcon->setAlignment(Qt::AlignCenter);

    m_usernameEdit = new QLineEdit(this);
    m_usernameEdit->setPlaceholderText("请输入用户名");
    m_usernameEdit->setStyleSheet(R"(
        QLineEdit {
            background: transparent;
            border: none;
            color: #ffffff;
            font-size: 14px;
            padding: 12px;
        }
        QLineEdit::placeholder {
            color: rgba(255, 255, 255, 0.4);
        }
    )");

    auto *userLayout = new QHBoxLayout(userFrame);
    userLayout->setContentsMargins(12, 0, 0, 0);
    userLayout->addWidget(userIcon);
    userLayout->addWidget(m_usernameEdit);

    // 密码输入
    auto *passwordFrame = new QFrame(this);
    passwordFrame->setStyleSheet(R"(
        QFrame {
            background: rgba(255, 255, 255, 0.05);
            border-radius: 10px;
            border: 1px solid rgba(255, 255, 255, 0.1);
        }
        QFrame:focus-within {
            border-color: rgba(31, 211, 221, 0.6);
        }
    )");

    auto *passwordIcon = new QLabel(this);
    passwordIcon->setFixedSize(24, 24);
    passwordIcon->setText("🔒");
    passwordIcon->setAlignment(Qt::AlignCenter);

    m_passwordEdit = new QLineEdit(this);
    m_passwordEdit->setPlaceholderText("请输入密码");
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setStyleSheet(R"(
        QLineEdit {
            background: transparent;
            border: none;
            color: #ffffff;
            font-size: 14px;
            padding: 12px;
        }
        QLineEdit::placeholder {
            color: rgba(255, 255, 255, 0.4);
        }
    )");

    auto *passwordLayout = new QHBoxLayout(passwordFrame);
    passwordLayout->setContentsMargins(12, 0, 0, 0);
    passwordLayout->addWidget(passwordIcon);
    passwordLayout->addWidget(m_passwordEdit);

    // 状态标签
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet(R"(
        QLabel {
            font-size: 13px;
            min-height: 24px;
        }
    )");

    // 按钮
    m_loginButton = new QPushButton("登 录", this);
    m_loginButton->setStyleSheet(R"(
        QPushButton {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #1fd3dd, stop:1 #0d9488);
            color: #ffffff;
            font-size: 15px;
            font-weight: 600;
            border: none;
            border-radius: 10px;
            padding: 14px;
        }
        QPushButton:hover {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #25e8f0, stop:1 #11a89d);
        }
        QPushButton:pressed {
            transform: scale(0.98);
        }
    )");

    m_registerButton = new QPushButton("注 册", this);
    m_registerButton->setStyleSheet(R"(
        QPushButton {
            background: transparent;
            color: rgba(31, 211, 221, 0.9);
            font-size: 15px;
            font-weight: 600;
            border: 1px solid rgba(31, 211, 221, 0.5);
            border-radius: 10px;
            padding: 14px;
        }
        QPushButton:hover {
            background: rgba(31, 211, 221, 0.1);
            border-color: rgba(31, 211, 221, 0.8);
        }
        QPushButton:pressed {
            transform: scale(0.98);
        }
    )");

    connect(m_loginButton, &QPushButton::clicked, this, &AuthDialog::handleLogin);
    connect(m_registerButton, &QPushButton::clicked, this, &AuthDialog::handleRegister);

    // 按钮布局
    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->setSpacing(12);
    buttonLayout->addWidget(m_loginButton);
    buttonLayout->addWidget(m_registerButton);

    // 表单布局
    auto *formLayout = new QVBoxLayout(mainFrame);
    formLayout->setContentsMargins(30, 30, 30, 30);
    formLayout->setSpacing(20);
    formLayout->addWidget(logoLabel, 0, Qt::AlignCenter);
    formLayout->addWidget(titleLabel, 0, Qt::AlignCenter);
    formLayout->addWidget(subtitleLabel, 0, Qt::AlignCenter);
    formLayout->addWidget(userFrame);
    formLayout->addWidget(passwordFrame);
    formLayout->addWidget(m_statusLabel);
    formLayout->addLayout(buttonLayout);

    // 主布局
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(40, 40, 40, 40);
    layout->addWidget(mainFrame);

    // 设置焦点
    m_usernameEdit->setFocus();
}

int AuthDialog::userId() const
{
    return m_userId;
}

QString AuthDialog::username() const
{
    return m_username;
}

QString AuthDialog::hashPassword(const QString &password) const
{
    return QString::fromLatin1(
        QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool AuthDialog::validateInput(QString *username, QString *password)
{
    *username = m_usernameEdit->text().trimmed();
    *password = m_passwordEdit->text();

    if (username->isEmpty() || password->isEmpty()) {
        updateStatus("用户名和密码不能为空", true);
        return false;
    }

    if (username->size() < 3) {
        updateStatus("用户名至少需要 3 个字符", true);
        return false;
    }

    if (password->size() < 6) {
        updateStatus("密码至少需要 6 个字符", true);
        return false;
    }

    return true;
}

void AuthDialog::updateStatus(const QString &message, bool error)
{
    const QString color = error ? "#ff7b7b" : "#4ade80";
    m_statusLabel->setStyleSheet(QString("QLabel { color: %1; }").arg(color));
    m_statusLabel->setText(message);
}

void AuthDialog::handleLogin()
{
    QString username;
    QString password;
    if (!validateInput(&username, &password)) {
        return;
    }

    QSqlQuery query(m_db);
    query.prepare("SELECT id, password_hash FROM users WHERE username = ?");
    query.addBindValue(username);

    if (!query.exec()) {
        updateStatus("登录查询失败: " + query.lastError().text(), true);
        return;
    }

    if (!query.next()) {
        updateStatus("用户不存在，请先注册", true);
        return;
    }

    const QString expectedHash = query.value("password_hash").toString();
    if (expectedHash != hashPassword(password)) {
        updateStatus("密码错误，请重试", true);
        return;
    }

    m_userId = query.value("id").toInt();
    m_username = username;

    QSqlQuery updateQuery(m_db);
    updateQuery.prepare("UPDATE users SET last_login_at = ? WHERE id = ?");
    updateQuery.addBindValue(QDateTime::currentDateTime());
    updateQuery.addBindValue(m_userId);
    updateQuery.exec();

    accept();
}

void AuthDialog::handleRegister()
{
    QString username;
    QString password;
    if (!validateInput(&username, &password)) {
        return;
    }

    QSqlQuery checkQuery(m_db);
    checkQuery.prepare("SELECT id FROM users WHERE username = ?");
    checkQuery.addBindValue(username);
    if (checkQuery.exec() && checkQuery.next()) {
        updateStatus("用户名已存在，请直接登录", true);
        return;
    }

    QSqlQuery insertQuery(m_db);
    insertQuery.prepare(
        "INSERT INTO users(username, password_hash, create_time, last_login_at) VALUES(?,?,?,?)");
    insertQuery.addBindValue(username);
    insertQuery.addBindValue(hashPassword(password));
    insertQuery.addBindValue(QDateTime::currentDateTime());
    insertQuery.addBindValue(QDateTime::currentDateTime());

    if (!insertQuery.exec()) {
        updateStatus("注册失败: " + insertQuery.lastError().text(), true);
        return;
    }

    m_userId = insertQuery.lastInsertId().toInt();
    m_username = username;
    updateStatus("注册成功，已自动登录");
    accept();
}
