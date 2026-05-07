package org.jetbrains.skia.video

import org.jetbrains.skia.Image
import org.jetbrains.skia.impl.Library.Companion.staticLoad
import org.jetbrains.skia.impl.Native.Companion.NullPointer
import org.jetbrains.skia.impl.Stats
import org.jetbrains.skia.impl.reachabilityBarrier

/**
 * Entry point for creating [Image] from external video frame descriptors.
 */
object ExternalVideoImages {
    init {
        staticLoad()
    }

    fun makeFromExternalFrame(frame: ExternalVideoFrame): Image {
        frame.checkOpen()
        return try {
            Stats.onNativeCall()
            val ptr = _nMakeFromExternalFrame(
                frame.width,
                frame.height,
                frame.format.ordinal,
                frame.backend.ordinal,
                frame.nativeHandle,
                frame.releaseHandle
            )

            if (ptr == NullPointer) {
                throw UnsupportedOperationException(
                    "External texture backend is not implemented for ${frame.backend}"
                )
            }

            Image(ptr)
        } finally {
            reachabilityBarrier(frame)
        }
    }

    /**
     * Создаёт [Image] из уже импортированной внешней GL texture.
     * Текстура должна быть валидна в текущем GL context на момент вызова.
     */
    fun makeFromGlTexture(
        width: Int,
        height: Int,
        format: ExternalTextureFormat,
        textureId: Int
    ): Image {
        require(width > 0) { "width must be > 0, got $width" }
        require(height > 0) { "height must be > 0, got $height" }
        require(textureId != 0) { "textureId must be non-zero" }

        Stats.onNativeCall()
        val ptr = _nMakeFromGlTexture(
            width = width,
            height = height,
            formatOrdinal = format.ordinal,
            textureId = textureId
        )

        if (ptr == NullPointer) {
            throw UnsupportedOperationException("Failed to wrap external GL texture into SkImage")
        }
        return Image(ptr)
    }

    /**
     * Импортирует Linux DMABuf кадр NV12 в текущий GL-контекст Skiko и возвращает [Image].
     */
    fun makeFromLinuxDmaBufNv12(
        width: Int,
        height: Int,
        plane0Fd: Int,
        plane0Offset: Int,
        plane0Pitch: Int,
        plane1Fd: Int,
        plane1Offset: Int,
        plane1Pitch: Int,
    ): Image {
        require(width > 0) { "width must be > 0, got $width" }
        require(height > 0) { "height must be > 0, got $height" }
        require(plane0Fd >= 0) { "plane0Fd must be >= 0, got $plane0Fd" }
        require(plane1Fd >= 0) { "plane1Fd must be >= 0, got $plane1Fd" }

        Stats.onNativeCall()
        val ptr =
            _nMakeFromLinuxDmaBufNv12(
                width = width,
                height = height,
                plane0Fd = plane0Fd,
                plane0Offset = plane0Offset,
                plane0Pitch = plane0Pitch,
                plane1Fd = plane1Fd,
                plane1Offset = plane1Offset,
                plane1Pitch = plane1Pitch,
            )

        if (ptr == NullPointer) {
            throw UnsupportedOperationException("Failed to import Linux DMABuf NV12 frame into SkImage")
        }
        return Image(ptr)
    }
}

private external fun _nMakeFromExternalFrame(
    width: Int,
    height: Int,
    formatOrdinal: Int,
    backendOrdinal: Int,
    nativeHandle: Long,
    releaseHandle: Long
): Long

private external fun _nMakeFromGlTexture(
    width: Int,
    height: Int,
    formatOrdinal: Int,
    textureId: Int
): Long

private external fun _nMakeFromLinuxDmaBufNv12(
    width: Int,
    height: Int,
    plane0Fd: Int,
    plane0Offset: Int,
    plane0Pitch: Int,
    plane1Fd: Int,
    plane1Offset: Int,
    plane1Pitch: Int,
): Long
