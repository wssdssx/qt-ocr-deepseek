#include "mainwindow.h"
#include <QApplication>
#include <QStyleFactory>
int main(int argc, char *argv[])
{
    qDebug() << "支持的驱动：" << QSqlDatabase::drivers();
    QApplication a(argc, argv);
    a.setStyle(QStyleFactory::create("Fusion"));
    a.setStyleSheet(R"(
        QDialog, QMainWindow {
            background-color: #f8f9fa;
        }
        QPushButton {
            background-color: #4a6cf7;
            color: white;
            border: none;
            padding: 8px 12px;
            border-radius: 6px;
            font-size: 14px;
        }
        QPushButton:hover {
            background-color: #3a5ce7;
        }
        QPushButton:pressed {
            background-color: #2b4cd7;
        }
        QLineEdit {
            border: 1px solid #ddd;
            padding: 6px;
            border-radius: 5px;
            font-size: 14px;
        }
        QTableWidget, QTableView {
            gridline-color: #eee;
            background-color: white;
            border: 1px solid #eee;
        }
        QHeaderView::section {
            background-color: #f0f0f0;
            padding: 4px;
            border-style: none;
        }
    )");
    MainWindow w;
    w.show();

    return a.exec();
}
