package org.jetbrains.skia.video

import org.jetbrains.skia.DirectContext
import org.jetbrains.skia.impl.Library.Companion.staticLoad
import org.jetbrains.skia.impl.getPtr

internal object ExternalVideoDebug {
    init {
        staticLoad()
    }

    internal fun createGlCheckerboardFrame(
        context: DirectContext,
        width: Int,
        height: Int,
        format: ExternalTextureFormat = ExternalTextureFormat.RGBA8888
    ): ExternalVideoFrame {
        val nativeHandle = _nCreateGlCheckerboardFrame(
            contextPtr = getPtr(context),
            width = width,
            height = height,
            formatOrdinal = format.ordinal
        )

        if (nativeHandle == 0L) {
            throw UnsupportedOperationException("Failed to create external checkerboard GL frame")
        }

        return ExternalVideoFrame(
            width = width,
            height = height,
            format = format,
            backend = ExternalTextureBackend.OPENGL_TEXTURE_2D,
            nativeHandle = nativeHandle,
            releaseHandle = 0L
        )
    }

    internal fun resetReleaseCounter() {
        _nResetReleaseCounter()
    }

    internal fun releaseCounter(): Int = _nGetReleaseCounter()
}

private external fun _nCreateGlCheckerboardFrame(
    contextPtr: Long,
    width: Int,
    height: Int,
    formatOrdinal: Int
): Long

private external fun _nResetReleaseCounter()
private external fun _nGetReleaseCounter(): Int
