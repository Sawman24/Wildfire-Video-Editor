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
    if (!m_textureIds.empty()) {
        glDeleteTextures(static_cast<GLsizei>(m_textureIds.size()), m_textureIds.data());
        m_textureIds.clear();
    }
    if (m_vbo.isCreated()) {
        m_vbo.destroy();
    }
    if (m_vao.isCreated()) {
        m_vao.destroy();
    }
    doneCurrent();
}

void VideoViewport::setLayers(const QVector<ViewportLayer> &layers) {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    m_layers = layers;
    update();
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

    std::lock_guard<std::mutex> lock(m_frameMutex);
    if (!m_layers.isEmpty()) {
        m_layers.back().posX = m_posX;
        m_layers.back().posY = m_posY;
        m_layers.back().scale = m_scale;
        m_layers.back().rotation = m_rotation;
        m_layers.back().opacity = m_opacity;
        m_layers.back().exposure = m_exposure;
        m_layers.back().contrast = m_contrast;
        m_layers.back().saturation = m_saturation;
        m_layers.back().temperature = m_temperature;
        m_layers.back().tint = m_tint;
    }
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
    Q_UNUSED(ptsSeconds);
    std::lock_guard<std::mutex> lock(m_frameMutex);
    ViewportLayer l;
    l.frame = frame;
    l.posX = m_posX;
    l.posY = m_posY;
    l.scale = m_scale;
    l.rotation = m_rotation;
    l.opacity = m_opacity;
    l.exposure = m_exposure;
    l.contrast = m_contrast;
    l.saturation = m_saturation;
    l.temperature = m_temperature;
    l.tint = m_tint;
    m_layers = {l};
    update();
}

void VideoViewport::clearViewport() {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    m_layers.clear();
    m_currentFrame = QImage();
    update();
}

void VideoViewport::initializeGL() {
    initializeOpenGLFunctions();

    glDisable(GL_DEPTH_TEST);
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
            color.rgb = clamp(color.rgb, 0.0, 1.0); // clamp before contrast to prevent amplification

            // 2. Contrast Adjustment (pivot at 0.5)
            color.rgb = (color.rgb - 0.5) * u_contrast + 0.5;

            // 3. Saturation (Rec.709 Luma Weighting)
            float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
            color.rgb = mix(vec3(luma), color.rgb, u_saturation);

            // 4. Color Temperature (warm = more red/less blue)
            color.r += u_temperature * 0.12;
            color.b -= u_temperature * 0.12;

            // 5. Tint (positive = magenta: more red+blue, less green; negative = green)
            color.r += u_tint * 0.06;
            color.g -= u_tint * 0.12;
            color.b += u_tint * 0.06;

            // 6. Layer Alpha & Opacity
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

    m_vao.create();
    m_vao.bind();

    m_vbo.create();
    m_vbo.bind();
    m_vbo.allocate(vertices, sizeof(vertices));

    // Position attribute
    m_shaderProgram->enableAttributeArray(0);
    m_shaderProgram->setAttributeBuffer(0, GL_FLOAT, 0, 2, 4 * sizeof(float));

    // TexCoord attribute
    m_shaderProgram->enableAttributeArray(1);
    m_shaderProgram->setAttributeBuffer(1, GL_FLOAT, 2 * sizeof(float), 2, 4 * sizeof(float));

    m_vbo.release();
    m_vao.release();
}

void VideoViewport::paintGL() {
    glClearColor(0.06f, 0.065f, 0.075f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    std::unique_lock<std::mutex> lock(m_frameMutex);
    if (m_layers.isEmpty()) {
        lock.unlock();
        QPainter painter(this);
        drawEmptyMonitorGuides(painter);
        return;
    }

    auto layersCopy = m_layers;
    lock.unlock();

    if (!m_shaderProgram) return;

    // Explicitly disable depth test to eliminate Z-fighting
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Ensure we have enough dedicated OpenGL texture objects for all layers
    while (m_textureIds.size() < static_cast<size_t>(layersCopy.size())) {
        GLuint texId = 0;
        glGenTextures(1, &texId);
        glBindTexture(GL_TEXTURE_2D, texId);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        m_textureIds.push_back(texId);
    }

    // Render layers in strict order (Layer 0 at bottom, Layer N on top)
    for (int i = 0; i < layersCopy.size(); ++i) {
        const auto &layer = layersCopy[i];
        if (layer.frame.isNull() || layer.opacity <= 0.001f) continue;

        GLuint texId = m_textureIds[i];
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texId);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, layer.frame.width(), layer.frame.height(), 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, layer.frame.constBits());

        // Aspect ratio letterbox scaling
        float viewportAspect = static_cast<float>(width()) / static_cast<float>(height());
        float videoAspect = (layer.frame.height() > 0) ? (static_cast<float>(layer.frame.width()) / static_cast<float>(layer.frame.height())) : 1.7778f;

        float scaleX = 1.0f;
        float scaleY = 1.0f;

        if (viewportAspect > videoAspect) {
            scaleX = videoAspect / viewportAspect;
        } else {
            scaleY = viewportAspect / videoAspect;
        }

        // Affine Transformation Matrix (Scale, Rotation, Position)
        QMatrix4x4 transform;
        transform.translate(layer.posX / static_cast<float>(width()), -layer.posY / static_cast<float>(height()), 0.0f);
        transform.rotate(layer.rotation, 0.0f, 0.0f, 1.0f);
        transform.scale(scaleX * layer.scale, scaleY * layer.scale, 1.0f);

        m_shaderProgram->bind();
        m_shaderProgram->setUniformValue("u_transform", transform);
        m_shaderProgram->setUniformValue("u_texture", 0);
        m_shaderProgram->setUniformValue("u_opacity", layer.opacity);
        m_shaderProgram->setUniformValue("u_exposure", layer.exposure);
        m_shaderProgram->setUniformValue("u_contrast", layer.contrast);
        m_shaderProgram->setUniformValue("u_saturation", layer.saturation);
        m_shaderProgram->setUniformValue("u_temperature", layer.temperature);
        m_shaderProgram->setUniformValue("u_tint", layer.tint);

        m_vao.bind();
        glDrawArrays(GL_TRIANGLES, 0, 6);
        m_vao.release();

        m_shaderProgram->release();
    }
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
