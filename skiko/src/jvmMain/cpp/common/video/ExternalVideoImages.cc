#include <jni.h>
#include <string>
#include <vector>
#include <atomic>

#include "ganesh/GrBackendSurface.h"
#include "ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "ganesh/GrDirectContext.h"
#include "ganesh/gl/GrGLDirectContext.h"
#include "include/core/SkColorSpace.h"

#if defined(SK_GL) && defined(__linux__)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <unistd.h>
#include <cstdio>
#endif

namespace {
constexpr jint kOpenGlTexture2dBackend = 0;
constexpr jint kLinuxDmaBufBackend = 1;
constexpr jint kWindowsD3d11Backend = 2;

constexpr jint kRgba8888Format = 0;
constexpr jint kBgra8888Format = 1;
constexpr jint kNv12Format = 2;

std::atomic<int> gExternalTextureReleaseCount { 0 };

const char* backendName(jint backendOrdinal) {
    switch (backendOrdinal) {
        case kOpenGlTexture2dBackend:
            return "OPENGL_TEXTURE_2D";
        case kLinuxDmaBufBackend:
            return "LINUX_DMABUF";
        case kWindowsD3d11Backend:
            return "WINDOWS_D3D11_TEXTURE";
        default:
            return "UNKNOWN_BACKEND";
    }
}

const char* formatName(jint formatOrdinal) {
    switch (formatOrdinal) {
        case kRgba8888Format:
            return "RGBA8888";
        case kBgra8888Format:
            return "BGRA8888";
        case kNv12Format:
            return "NV12";
        default:
            return "UNKNOWN_FORMAT";
    }
}

void throwException(JNIEnv* env, const char* className, const std::string& message) {
    jclass exceptionClass = env->FindClass(className);
    if (exceptionClass != nullptr) {
        env->ThrowNew(exceptionClass, message.c_str());
    }
}

void throwUnsupportedBackend(JNIEnv* env, jint backendOrdinal, jint formatOrdinal) {
    std::string message = "External texture backend is not implemented yet: backend=";
    message += backendName(backendOrdinal);
    message += ", format=";
    message += formatName(formatOrdinal);
    throwException(env, "java/lang/UnsupportedOperationException", message);
}

#if defined(SK_GL) && defined(__linux__)
constexpr GrGLenum kGlRgba8 = 0x8058;
constexpr std::uint32_t kDrmFormatNv12 =
    static_cast<std::uint32_t>('N') |
    (static_cast<std::uint32_t>('V') << 8) |
    (static_cast<std::uint32_t>('1') << 16) |
    (static_cast<std::uint32_t>('2') << 24);

struct ExternalGlFrame {
    ExternalGlFrame(GrDirectContext* context, const GrBackendTexture& texture, GrGLuint id)
        : directContext(context), backendTexture(texture), textureId(id), refCount(1) {}

    GrDirectContext* directContext;
    GrBackendTexture backendTexture;
    GrGLuint textureId;
    std::atomic<int> refCount;
};

thread_local sk_sp<GrDirectContext> gCurrentGlDirectContext;

struct ImportedDmaBufTexture {
    EGLDisplay eglDisplay = EGL_NO_DISPLAY;
    EGLImageKHR eglImage = EGL_NO_IMAGE_KHR;
    GrGLuint textureId = 0;
    int plane0Fd = -1;
    int plane1Fd = -1;
};

SkColorType toColorType(jint formatOrdinal) {
    switch (formatOrdinal) {
        case kRgba8888Format:
            return kRGBA_8888_SkColorType;
        case kBgra8888Format:
            return kBGRA_8888_SkColorType;
        default:
            return kUnknown_SkColorType;
    }
}

void deleteTextureAndFrame(ExternalGlFrame* frame) {
    if (frame->textureId != 0) {
        GrGLuint id = frame->textureId;
        frame->textureId = 0;
        glDeleteTextures(1, &id);
    }
    delete frame;
}

void releaseFrameRef(ExternalGlFrame* frame) {
    if (frame == nullptr) {
        return;
    }

    if (frame->refCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        deleteTextureAndFrame(frame);
    }
}

void borrowedTextureReleaseProc(void* releaseContext) {
    auto* frame = reinterpret_cast<ExternalGlFrame*>(releaseContext);
    gExternalTextureReleaseCount.fetch_add(1, std::memory_order_relaxed);
    releaseFrameRef(frame);
}

void deleteExternalTextureId(void* releaseContext) {
    auto* textureIdPtr = reinterpret_cast<GrGLuint*>(releaseContext);
    if (textureIdPtr == nullptr) {
        return;
    }
    if (*textureIdPtr != 0) {
        glDeleteTextures(1, textureIdPtr);
    }
    delete textureIdPtr;
}

void deleteImportedDmaBufTexture(void* releaseContext) {
    auto* texture = reinterpret_cast<ImportedDmaBufTexture*>(releaseContext);
    if (texture == nullptr) {
        return;
    }

    if (texture->textureId != 0) {
        glDeleteTextures(1, &texture->textureId);
        texture->textureId = 0;
    }

    if (texture->eglDisplay != EGL_NO_DISPLAY && texture->eglImage != EGL_NO_IMAGE_KHR) {
        auto* eglDestroyImageKHR = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(
            eglGetProcAddress("eglDestroyImageKHR")
        );
        if (eglDestroyImageKHR != nullptr) {
            eglDestroyImageKHR(texture->eglDisplay, texture->eglImage);
        }
        texture->eglImage = EGL_NO_IMAGE_KHR;
    }

    if (texture->plane0Fd >= 0) {
        close(texture->plane0Fd);
        texture->plane0Fd = -1;
    }
    if (texture->plane1Fd >= 0) {
        close(texture->plane1Fd);
        texture->plane1Fd = -1;
    }

    delete texture;
}

GrDirectContext* ensureCurrentGlDirectContext() {
    if (!gCurrentGlDirectContext) {
        gCurrentGlDirectContext = GrDirectContexts::MakeGL();
    }
    return gCurrentGlDirectContext.get();
}

std::vector<uint8_t> makeCheckerboardPixels(int width, int height, jint formatOrdinal) {
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4U);
    constexpr int tileSize = 8;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool dark = ((x / tileSize) + (y / tileSize)) % 2 == 0;
            const uint8_t first = dark ? 40 : 220;
            const uint8_t second = dark ? 220 : 40;

            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4U;
            if (formatOrdinal == kBgra8888Format) {
                pixels[index + 0] = second; // B
                pixels[index + 1] = first;  // G
                pixels[index + 2] = first;  // R
                pixels[index + 3] = 255;    // A
            } else {
                pixels[index + 0] = first;  // R
                pixels[index + 1] = second; // G
                pixels[index + 2] = first;  // B
                pixels[index + 3] = 255;    // A
            }
        }
    }

    return pixels;
}
#endif
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skia_video_ExternalVideoImagesKt__1nMakeFromExternalFrame(
    JNIEnv* env,
    jclass,
    jint width,
    jint height,
    jint formatOrdinal,
    jint backendOrdinal,
    jlong nativeHandle,
    jlong releaseHandle
) {
    (void) releaseHandle;

    if (backendOrdinal != kOpenGlTexture2dBackend) {
        throwUnsupportedBackend(env, backendOrdinal, formatOrdinal);
        return 0;
    }

#if defined(SK_GL) && defined(__linux__)
    if (nativeHandle == 0) {
        throwException(env, "java/lang/IllegalStateException", "External frame handle is null");
        return 0;
    }

    auto* frame = reinterpret_cast<ExternalGlFrame*>(static_cast<uintptr_t>(nativeHandle));
    if (frame->directContext == nullptr) {
        throwException(env, "java/lang/IllegalStateException", "External frame has null DirectContext");
        return 0;
    }

    if (frame->backendTexture.width() != width || frame->backendTexture.height() != height) {
        throwException(env, "java/lang/IllegalStateException", "Frame dimensions mismatch");
        return 0;
    }

    const SkColorType colorType = toColorType(formatOrdinal);
    if (colorType == kUnknown_SkColorType) {
        throwException(env, "java/lang/UnsupportedOperationException", "Unsupported external texture format");
        return 0;
    }

    frame->refCount.fetch_add(1, std::memory_order_relaxed);

    sk_sp<SkImage> image = SkImages::BorrowTextureFrom(
        static_cast<GrRecordingContext*>(frame->directContext),
        frame->backendTexture,
        kTopLeft_GrSurfaceOrigin,
        colorType,
        kPremul_SkAlphaType,
        nullptr,
        borrowedTextureReleaseProc,
        frame
    );

    if (!image) {
        releaseFrameRef(frame);
        throwException(env, "java/lang/RuntimeException", "Failed to wrap external GL texture as SkImage");
        return 0;
    }

    return reinterpret_cast<jlong>(image.release());
#else
    (void) width;
    (void) height;
    (void) nativeHandle;
    throwUnsupportedBackend(env, backendOrdinal, formatOrdinal);
    return 0;
#endif
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skia_video_ExternalVideoFrameKt__1nClose(
    JNIEnv*,
    jclass,
    jlong nativeHandle,
    jlong releaseHandle
) {
#if defined(SK_GL) && defined(__linux__)
    if (nativeHandle != 0) {
        auto* frame = reinterpret_cast<ExternalGlFrame*>(static_cast<uintptr_t>(nativeHandle));
        releaseFrameRef(frame);
    }
#else
    (void) nativeHandle;
#endif
    (void) releaseHandle;
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skia_video_ExternalVideoImagesKt__1nMakeFromGlTexture(
    JNIEnv* env,
    jclass,
    jint width,
    jint height,
    jint formatOrdinal,
    jint textureId
) {
#if defined(SK_GL) && defined(__linux__)
    if (width <= 0 || height <= 0) {
        throwException(env, "java/lang/IllegalArgumentException", "Texture dimensions must be positive");
        return 0;
    }
    if (textureId == 0) {
        throwException(env, "java/lang/IllegalArgumentException", "textureId must be non-zero");
        return 0;
    }

    GrDirectContext* directContext = ensureCurrentGlDirectContext();
    if (directContext == nullptr) {
        throwException(env, "java/lang/IllegalStateException", "Failed to resolve current OpenGL direct context");
        return 0;
    }

    const SkColorType colorType = toColorType(formatOrdinal);
    if (colorType == kUnknown_SkColorType) {
        throwException(env, "java/lang/UnsupportedOperationException", "Unsupported external texture format");
        return 0;
    }

    GrGLTextureInfo textureInfo;
    textureInfo.fID = static_cast<GrGLuint>(textureId);
    textureInfo.fTarget = GL_TEXTURE_2D;
    textureInfo.fFormat = kGlRgba8;
    GrBackendTexture backendTexture = GrBackendTextures::MakeGL(
        width,
        height,
        skgpu::Mipmapped::kNo,
        textureInfo
    );

    auto* releaseToken = new GrGLuint(static_cast<GrGLuint>(textureId));
    sk_sp<SkImage> image = SkImages::BorrowTextureFrom(
        static_cast<GrRecordingContext*>(directContext),
        backendTexture,
        kTopLeft_GrSurfaceOrigin,
        colorType,
        kPremul_SkAlphaType,
        nullptr,
        deleteExternalTextureId,
        releaseToken
    );
    if (!image) {
        delete releaseToken;
        throwException(env, "java/lang/RuntimeException", "Failed to wrap imported GL texture as SkImage");
        return 0;
    }

    return reinterpret_cast<jlong>(image.release());
#else
    (void) width;
    (void) height;
    (void) formatOrdinal;
    (void) textureId;
    throwException(env, "java/lang/UnsupportedOperationException", "External GL texture wrapping is supported only on Linux OpenGL build");
    return 0;
#endif
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skia_video_ExternalVideoImagesKt__1nMakeFromLinuxDmaBufNv12(
    JNIEnv* env,
    jclass,
    jint width,
    jint height,
    jint plane0Fd,
    jint plane0Offset,
    jint plane0Pitch,
    jint plane1Fd,
    jint plane1Offset,
    jint plane1Pitch
) {
#if defined(SK_GL) && defined(__linux__)
    if (width <= 0 || height <= 0) {
        throwException(env, "java/lang/IllegalArgumentException", "DMABuf dimensions must be positive");
        return 0;
    }
    if (plane0Fd < 0 || plane1Fd < 0) {
        std::fprintf(stderr, "[skiko][dmabuf] invalid fds: p0=%d p1=%d\n", plane0Fd, plane1Fd);
        throwException(env, "java/lang/IllegalArgumentException", "DMABuf plane fd must be >= 0");
        return 0;
    }

    // Берем владение fd: драйвер может читать буфер позже текущего вызова.
    const int ownedPlane0Fd = dup(plane0Fd);
    const int ownedPlane1Fd = dup(plane1Fd);
    if (ownedPlane0Fd < 0 || ownedPlane1Fd < 0) {
        std::fprintf(stderr, "[skiko][dmabuf] dup failed: p0=%d->%d p1=%d->%d\n",
            plane0Fd, ownedPlane0Fd, plane1Fd, ownedPlane1Fd);
        if (ownedPlane0Fd >= 0) close(ownedPlane0Fd);
        if (ownedPlane1Fd >= 0) close(ownedPlane1Fd);
        throwException(env, "java/lang/RuntimeException", "Failed to dup DMABuf plane fd");
        return 0;
    }

    EGLDisplay eglDisplay = eglGetCurrentDisplay();
    if (eglDisplay == EGL_NO_DISPLAY) {
        std::fprintf(stderr, "[skiko][dmabuf] no current EGL display (likely GLX context); DMABuf import is unavailable in this context\n");
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/IllegalStateException", "No current EGL display for DMABuf import");
        return 0;
    }

    auto* eglCreateImageKHR = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    auto* eglDestroyImageKHR = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    auto* glEglImageTargetTexture2DOes = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
        eglGetProcAddress("glEGLImageTargetTexture2DOES")
    );
    if (eglCreateImageKHR == nullptr || eglDestroyImageKHR == nullptr || glEglImageTargetTexture2DOes == nullptr) {
        std::fprintf(stderr, "[skiko][dmabuf] missing procs: create=%p destroy=%p target=%p\n",
            reinterpret_cast<void*>(eglCreateImageKHR),
            reinterpret_cast<void*>(eglDestroyImageKHR),
            reinterpret_cast<void*>(glEglImageTargetTexture2DOes));
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/IllegalStateException", "Required EGL DMABuf import procedures are unavailable");
        return 0;
    }

    if (glGetString(GL_VERSION) == nullptr) {
        std::fprintf(stderr, "[skiko][dmabuf] no GL context: glError=0x%x\n", glGetError());
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/IllegalStateException", "No current OpenGL context for DMABuf import");
        return 0;
    }

    const EGLint attrs[] = {
        EGL_WIDTH, width,
        EGL_HEIGHT, height,
        EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint>(kDrmFormatNv12),
        EGL_DMA_BUF_PLANE0_FD_EXT, ownedPlane0Fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, plane0Offset,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, plane0Pitch,
        EGL_DMA_BUF_PLANE1_FD_EXT, ownedPlane1Fd,
        EGL_DMA_BUF_PLANE1_OFFSET_EXT, plane1Offset,
        EGL_DMA_BUF_PLANE1_PITCH_EXT, plane1Pitch,
        EGL_NONE
    };

    EGLImageKHR image = eglCreateImageKHR(
        eglDisplay,
        EGL_NO_CONTEXT,
        EGL_LINUX_DMA_BUF_EXT,
        nullptr,
        attrs
    );
    if (image == EGL_NO_IMAGE_KHR) {
        std::fprintf(stderr, "[skiko][dmabuf] eglCreateImageKHR failed: eglError=0x%x; size=%dx%d p0(fd=%d,off=%d,pitch=%d) p1(fd=%d,off=%d,pitch=%d)\n",
            eglGetError(), width, height,
            ownedPlane0Fd, plane0Offset, plane0Pitch,
            ownedPlane1Fd, plane1Offset, plane1Pitch);
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/RuntimeException", "eglCreateImageKHR failed for NV12 DMABuf frame");
        return 0;
    }

    GrGLuint textureId = 0;
    glGenTextures(1, &textureId);
    if (textureId == 0) {
        std::fprintf(stderr, "[skiko][dmabuf] glGenTextures returned 0: glError=0x%x\n", glGetError());
        eglDestroyImageKHR(eglDisplay, image);
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/RuntimeException", "glGenTextures returned 0 for NV12 import");
        return 0;
    }

    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glEglImageTargetTexture2DOes(GL_TEXTURE_2D, image);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (glGetError() != GL_NO_ERROR) {
        const GLenum glError = glGetError();
        std::fprintf(stderr, "[skiko][dmabuf] glEGLImageTargetTexture2DOES failed: glError=0x%x\n", glError);
        glDeleteTextures(1, &textureId);
        eglDestroyImageKHR(eglDisplay, image);
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/RuntimeException", "glEGLImageTargetTexture2DOES failed for NV12 DMABuf frame");
        return 0;
    }

    GrDirectContext* directContext = ensureCurrentGlDirectContext();
    if (directContext == nullptr) {
        std::fprintf(stderr, "[skiko][dmabuf] ensureCurrentGlDirectContext failed\n");
        glDeleteTextures(1, &textureId);
        eglDestroyImageKHR(eglDisplay, image);
        close(ownedPlane0Fd);
        close(ownedPlane1Fd);
        throwException(env, "java/lang/IllegalStateException", "Failed to resolve current OpenGL direct context");
        return 0;
    }

    GrGLTextureInfo textureInfo;
    textureInfo.fID = textureId;
    textureInfo.fTarget = GL_TEXTURE_2D;
    textureInfo.fFormat = kGlRgba8;
    GrBackendTexture backendTexture = GrBackendTextures::MakeGL(
        width,
        height,
        skgpu::Mipmapped::kNo,
        textureInfo
    );

    auto* token = new ImportedDmaBufTexture();
    token->eglDisplay = eglDisplay;
    token->eglImage = image;
    token->textureId = textureId;
    token->plane0Fd = ownedPlane0Fd;
    token->plane1Fd = ownedPlane1Fd;

    sk_sp<SkImage> skImage = SkImages::BorrowTextureFrom(
        static_cast<GrRecordingContext*>(directContext),
        backendTexture,
        kTopLeft_GrSurfaceOrigin,
        kRGBA_8888_SkColorType,
        kPremul_SkAlphaType,
        nullptr,
        deleteImportedDmaBufTexture,
        token
    );
    if (!skImage) {
        std::fprintf(stderr, "[skiko][dmabuf] SkImages::BorrowTextureFrom failed for imported textureId=%u\n", textureId);
        deleteImportedDmaBufTexture(token);
        throwException(env, "java/lang/RuntimeException", "Failed to wrap imported NV12 DMABuf texture as SkImage");
        return 0;
    }

    return reinterpret_cast<jlong>(skImage.release());
#else
    (void) width;
    (void) height;
    (void) plane0Fd;
    (void) plane0Offset;
    (void) plane0Pitch;
    (void) plane1Fd;
    (void) plane1Offset;
    (void) plane1Pitch;
    throwException(env, "java/lang/UnsupportedOperationException", "Linux DMABuf import is supported only on Linux OpenGL build");
    return 0;
#endif
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skia_video_ExternalVideoDebugKt__1nCreateGlCheckerboardFrame(
    JNIEnv* env,
    jclass,
    jlong contextPtr,
    jint width,
    jint height,
    jint formatOrdinal
) {
#if defined(SK_GL) && defined(__linux__)
    if (contextPtr == 0) {
        throwException(env, "java/lang/IllegalArgumentException", "DirectContext pointer is null");
        return 0;
    }
    if (width <= 0 || height <= 0) {
        throwException(env, "java/lang/IllegalArgumentException", "Frame dimensions must be positive");
        return 0;
    }
    if (formatOrdinal != kRgba8888Format && formatOrdinal != kBgra8888Format) {
        throwException(env, "java/lang/UnsupportedOperationException", "Unsupported checkerboard texture format");
        return 0;
    }

    auto* directContext = reinterpret_cast<GrDirectContext*>(static_cast<uintptr_t>(contextPtr));

    GrGLuint textureId = 0;
    glGenTextures(1, &textureId);
    if (textureId == 0) {
        throwException(env, "java/lang/RuntimeException", "Failed to create OpenGL texture");
        return 0;
    }

    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    std::vector<uint8_t> pixels = makeCheckerboardPixels(width, height, formatOrdinal);
    const GLenum uploadFormat = formatOrdinal == kBgra8888Format ? GL_BGRA : GL_RGBA;
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        static_cast<GLint>(kGlRgba8),
        width,
        height,
        0,
        uploadFormat,
        GL_UNSIGNED_BYTE,
        pixels.data()
    );
    glBindTexture(GL_TEXTURE_2D, 0);

    GrGLTextureInfo textureInfo;
    textureInfo.fID = textureId;
    textureInfo.fTarget = GL_TEXTURE_2D;
    textureInfo.fFormat = kGlRgba8;

    GrBackendTexture backendTexture = GrBackendTextures::MakeGL(
        width,
        height,
        skgpu::Mipmapped::kNo,
        textureInfo
    );

    if (!backendTexture.isValid()) {
        glDeleteTextures(1, &textureId);
        throwException(env, "java/lang/RuntimeException", "Failed to create GrBackendTexture from GL texture");
        return 0;
    }

    auto* frame = new ExternalGlFrame(directContext, backendTexture, textureId);
    return reinterpret_cast<jlong>(frame);
#else
    (void) contextPtr;
    (void) width;
    (void) height;
    (void) formatOrdinal;
    throwException(env, "java/lang/UnsupportedOperationException", "Checkerboard external GL frame is supported only on Linux OpenGL build");
    return 0;
#endif
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skia_video_ExternalVideoDebugKt__1nResetReleaseCounter(
    JNIEnv*,
    jclass
) {
    gExternalTextureReleaseCount.store(0, std::memory_order_relaxed);
}

extern "C" JNIEXPORT jint JNICALL Java_org_jetbrains_skia_video_ExternalVideoDebugKt__1nGetReleaseCounter(
    JNIEnv*,
    jclass
) {
    return gExternalTextureReleaseCount.load(std::memory_order_relaxed);
}
