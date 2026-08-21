#include "MainWindow.h"

#include <QApplication>
#include <QSurfaceFormat>

int main(int argc, char *argv[]) {
    // 1. Configure OpenGL Surface Format for hardware acceleration
    // OpenGL 3.3 Core Profile ensures compatibility across macOS, Linux, and Windows
    QSurfaceFormat format;
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    format.setSwapInterval(1); // Enable V-Sync to match monitor refresh rate
    QSurfaceFormat::setDefaultFormat(format);

    // 2. Initialize Qt Application
    QApplication app(argc, argv);
    app.setApplicationName("Wildfire Video Editor");
    app.setOrganizationName("Torsion Interactive");
    app.setOrganizationDomain("torsioninteractive.com");
    app.setApplicationVersion("1.0.0");

    // 3. Create and show primary application window
    MainWindow mainWindow;
    mainWindow.show();

    return app.exec();
}
