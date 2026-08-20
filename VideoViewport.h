#pragma once

#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLBuffer>
#include <QImage>
#include <QMatrix4x4>
#include <memory>
#include <mutex>
#include <cstdint>

/**
 * @brief High-performance cross-platform hardware-accelerated OpenGL video viewport.
 * 
 * Features real-time GLSL primary color grading (exposure, contrast, saturation,
 * temperature, tint) and 2D/3D affine transformation rendering (scale, position, rotation, opacity).
 */
class VideoViewport : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT

public:
    explicit VideoViewport(QWidget *parent = nullptr);
    ~VideoViewport() override;

    // Real-Time Clip Transform & Color Grade Parameters
    void setClipRenderParams(double posX, double posY, double scale, double rotation, double opacity,
                             double exposure, double contrast, double saturation, double temp, double tint);
    void resetRenderParams();

public slots:
    void updateFrame(const QImage &frame, double ptsSeconds);
    void clearViewport();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

private:
    void setupShaders();
    void setupGeometry();
    void updateTexture();
    void drawEmptyMonitorGuides(QPainter &painter);

    std::unique_ptr<QOpenGLShaderProgram> m_shaderProgram;
    QOpenGLVertexArrayObject              m_vao;
    QOpenGLBuffer                         m_vbo{QOpenGLBuffer::VertexBuffer};
    GLuint                                m_textureId = 0;

    QImage m_currentFrame;
    bool   m_hasNewFrame = false;
    double m_currentPts = 0.0;
    int    m_frameWidth = 0;
    int    m_frameHeight = 0;

    // Transform parameters
    float m_posX = 0.0f;
    float m_posY = 0.0f;
    float m_scale = 1.0f;
    float m_rotation = 0.0f;
    float m_opacity = 1.0f;

    // Color Grading parameters
    float m_exposure = 0.0f;
    float m_contrast = 1.0f;
    float m_saturation = 1.0f;
    float m_temperature = 0.0f;
    float m_tint = 0.0f;

    std::mutex m_frameMutex;
};
