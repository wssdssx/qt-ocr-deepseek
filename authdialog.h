#ifndef AUTHDIALOG_H
#define AUTHDIALOG_H

#include <QDialog>
#include <QSqlDatabase>

class QLabel;
class QLineEdit;
class QPushButton;

class AuthDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AuthDialog(QSqlDatabase db, QWidget *parent = nullptr);
    int userId() const;
    QString username() const;

private slots:
    void handleLogin();
    void handleRegister();

private:
    QString hashPassword(const QString &password) const;
    bool validateInput(QString *username, QString *password);
    void updateStatus(const QString &message, bool error = false);

    QSqlDatabase m_db;
    QLineEdit *m_usernameEdit;
    QLineEdit *m_passwordEdit;
    QLabel *m_statusLabel;
    QPushButton *m_loginButton;
    QPushButton *m_registerButton;
    int m_userId = -1;
    QString m_username;
};

#endif // AUTHDIALOG_H