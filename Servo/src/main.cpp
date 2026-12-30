#include "MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QStyleFactory>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ServoControlSystem"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QApplication::setOrganizationName(QStringLiteral("iSpace"));

    // Fusion 风格对 QSS 的接管最完整（下拉箭头、微调按钮等）。
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    // 应用图标（窗口标题栏 / 任务栏）
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app_icon.png")));

    // 加载深色主题
    QFile styleFile(QStringLiteral(":/theme/dark.qss"));
    if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text))
        app.setStyleSheet(QString::fromUtf8(styleFile.readAll()));

    MainWindow window;
    window.show();

    const QStringList args = QApplication::arguments();
    const int shotIndex = args.indexOf(QStringLiteral("--shot"));

    if (shotIndex > 0 && shotIndex + 1 < args.size()) {
        // 界面走查模式：抓取各页面截图后退出
        const QString outputDir = args.at(shotIndex + 1);
        QDir().mkpath(outputDir);
        QTimer::singleShot(1200, &window, [&window, outputDir]() {
            window.captureShots(outputDir);
            QCoreApplication::exit(0);
        });
    } else {
        // 正常启动：先弹出通信端口配置
        QTimer::singleShot(260, &window, &MainWindow::openSerialConfig);
    }

    return app.exec();
}
