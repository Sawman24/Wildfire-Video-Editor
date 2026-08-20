#include "VideoViewport.h"
#include <QPainter>
#include <QPainterPath>
#include <QFontDatabase>
#include <algorithm>
#include <cmath>

VideoViewport::VideoViewport(QWidget *parent)
    : QOpenGLWidget(parent)
{
    setMinimumSize(480, 270);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

VideoViewport::~VideoViewport() {
    makeCurrent();
    if (m_textureId) {
        glDeleteTextures(1, &m_textureId);
        m_textureId = 0;
    }
    if (m_vbo) {
        glDeleteBuffers(1, &m_vbo);
        m_vbo = 0;
    }
    if (m_vao) {
        glDeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }
    doneCurrent();
}

void VideoViewport::setClipRenderParams(double posX, double posY, double scale, double rotation, double opacity,
                                       double exposure, double contrast, double saturation, double temp, double tint) {
    m_posX = static_cast<float>(posX);
    m_posY = static_cast<float>(posY);
    m_scale = static_cast<float>(scale);
    m_rotation = static_cast<float>(rotation);
    m_opacity = static_cast<float>(opacity);
    m_exposure = static_cast<float>(exposure);
    m_contrast = static_cast<float>(contrast);
    m_saturation = static_cast<float>(saturation);
    m_temperature = static_cast<float>(temp);
    m_tint = static_cast<float>(tint);
    update();
}

void VideoViewport::resetRenderParams() {
    m_posX = 0.0f;
    m_posY = 0.0f;
    m_scale = 1.0f;
    m_rotation = 0.0f;
    m_opacity = 1.0f;
    m_exposure = 0.0f;
    m_contrast = 1.0f;
    m_saturation = 1.0f;
    m_temperature = 0.0f;
    m_tint = 0.0f;
    update();
}

void VideoViewport::updateFrame(const QImage &frame, double ptsSeconds) {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    m_currentFrame = frame;
    m_hasNewFrame = true;
    m_currentPts = ptsSeconds;
    m_frameWidth = frame.width();
    m_frameHeight = frame.height();
    update();
}

void VideoViewport::clearViewport() {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    m_currentFrame = QImage();
    m_hasNewFrame = false;
    m_frameWidth = 0;
    m_frameHeight = 0;
    update();
}

void VideoViewport::initializeGL() {
    initializeOpenGLFunctions();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.06f, 0.065f, 0.075f, 1.0f);

    setupShaders();
    setupGeometry();
}

void VideoViewport::resizeGL(int w, int h) {
    glViewport(0, 0, w, h);
}

void VideoViewport::setupShaders() {
    const char *vertexShaderSource = R"(
        #version 330 core
        layout (location = 0) in vec2 aPos;
        layout (location = 1) in vec2 aTexCoord;

        out vec2 TexCoord;
        uniform mat4 u_transform;

        void main() {
            gl_Position = u_transform * vec4(aPos, 0.0, 1.0);
            TexCoord = aTexCoord;
        }
    )";

    const char *fragmentShaderSource = R"(
        #version 330 core
        out vec4 FragColor;
        in vec2 TexCoord;

        uniform sampler2D u_texture;
        uniform float u_opacity;
        uniform float u_exposure;
        uniform float u_contrast;
        uniform float u_saturation;
        uniform float u_temperature;
        uniform float u_tint;

        void main() {
            vec4 color = texture(u_texture, TexCoord);

            // 1. Exposure Adjustment
            color.rgb *= pow(2.0, u_exposure);

            // 2. Contrast Adjustment
            color.rgb = (color.rgb - 0.5) * u_contrast + 0.5;

            // 3. Saturation (Rec.709 Luma Weighting)
            float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
            color.rgb = mix(vec3(luma), color.rgb, u_saturation);

            // 4. Color Temperature & Tint Shift
            color.r += u_temperature * 0.12;
            color.b -= u_temperature * 0.12;
            color.g += u_tint * 0.12;

            // 5. Clip Opacity
            color.a *= u_opacity;

            FragColor = clamp(color, 0.0, 1.0);
        }
    )";

    m_shaderProgram = std::make_unique<QOpenGLShaderProgram>();
    m_shaderProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShaderSource);
    m_shaderProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentShaderSource);
    m_shaderProgram->link();
}

void VideoViewport::setupGeometry() {
    float vertices[] = {
        // Positions   // TexCoords
        -1.0f,  1.0f,  0.0f, 0.0f,
        -1.0f, -1.0f,  0.0f, 1.0f,
         1.0f, -1.0f,  1.0f, 1.0f,

        -1.0f,  1.0f,  0.0f, 0.0f,
         1.0f, -1.0f,  1.0f, 1.0f,
         1.0f,  1.0f,  1.0f, 0.0f
    };

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    // Position attribute
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(0);

    // TexCoord attribute
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void VideoViewport::updateTexture() {
    if (m_currentFrame.isNull()) return;

    if (m_textureId == 0) {
        glGenTextures(1, &m_textureId);
        glBindTexture(GL_TEXTURE_2D, m_textureId);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
        glBindTexture(GL_TEXTURE_2D, m_textureId);
    }

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_frameWidth, m_frameHeight, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, m_currentFrame.constBits());
    m_hasNewFrame = false;
}

void VideoViewport::paintGL() {
    glClear(GL_COLOR_BUFFER_BIT);

    std::unique_lock<std::mutex> lock(m_frameMutex);
    bool hasFrame = !m_currentFrame.isNull();

    if (!hasFrame) {
        lock.unlock();
        QPainter painter(this);
        drawEmptyMonitorGuides(painter);
        return;
    }

    if (m_hasNewFrame) {
        updateTexture();
    }
    lock.unlock();

    if (!m_shaderProgram || m_textureId == 0) return;

    // Aspect ratio letterbox scaling
    float viewportAspect = static_cast<float>(width()) / static_cast<float>(height());
    float videoAspect = (m_frameHeight > 0) ? (static_cast<float>(m_frameWidth) / static_cast<float>(m_frameHeight)) : 1.7778f;

    float scaleX = 1.0f;
    float scaleY = 1.0f;

    if (viewportAspect > videoAspect) {
        scaleX = videoAspect / viewportAspect;
    } else {
        scaleY = viewportAspect / videoAspect;
    }

    // Affine Transformation Matrix (Scale, Rotation, Position)
    QMatrix4x4 transform;
    transform.translate(m_posX / static_cast<float>(width()), -m_posY / static_cast<float>(height()), 0.0f);
    transform.rotate(m_rotation, 0.0f, 0.0f, 1.0f);
    transform.scale(scaleX * m_scale, scaleY * m_scale, 1.0f);

    m_shaderProgram->bind();
    m_shaderProgram->setUniformValue("u_transform", transform);
    m_shaderProgram->setUniformValue("u_texture", 0);
    m_shaderProgram->setUniformValue("u_opacity", m_opacity);
    m_shaderProgram->setUniformValue("u_exposure", m_exposure);
    m_shaderProgram->setUniformValue("u_contrast", m_contrast);
    m_shaderProgram->setUniformValue("u_saturation", m_saturation);
    m_shaderProgram->setUniformValue("u_temperature", m_temperature);
    m_shaderProgram->setUniformValue("u_tint", m_tint);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_textureId);

    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    m_shaderProgram->release();
}

void VideoViewport::drawEmptyMonitorGuides(QPainter &painter) {
    painter.setRenderHint(QPainter::Antialiasing);

    double w = width();
    double h = height();
    double targetAspect = 16.0 / 9.0;
    double vpAspect = w / h;

    double frameW = (vpAspect > targetAspect) ? (h * targetAspect * 0.82) : (w * 0.82);
    double frameH = frameW / targetAspect;
    double frameX = (w - frameW) / 2.0;
    double frameY = (h - frameH) / 2.0;

    QRectF monitorFrame(frameX, frameY, frameW, frameH);

    // Broadcast Safe Area Guides
    painter.setPen(QPen(QColor(42, 45, 54), 1.0, Qt::DashLine));
    QRectF actionSafe = monitorFrame.adjusted(frameW * 0.05, frameH * 0.05, -frameW * 0.05, -frameH * 0.05);
    painter.drawRect(actionSafe);

    painter.setPen(QPen(QColor(55, 59, 72), 1.5, Qt::SolidLine));
    painter.drawRect(monitorFrame);

    painter.setPen(QColor(107, 114, 128));
    painter.setFont(QFont("Inter", 10, QFont::Medium));
    painter.drawText(monitorFrame, Qt::AlignCenter, "No Media at Playhead");
}
