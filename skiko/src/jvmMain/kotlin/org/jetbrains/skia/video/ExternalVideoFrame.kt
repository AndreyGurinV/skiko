package org.jetbrains.skia.video

import org.jetbrains.skia.impl.Library.Companion.staticLoad
import org.jetbrains.skia.impl.Stats
import org.jetbrains.skia.impl.reachabilityBarrier

/**
 * Represents a single external video frame descriptor owned by native bridge.
 */
class ExternalVideoFrame internal constructor(
    val width: Int,
    val height: Int,
    val format: ExternalTextureFormat,
    val backend: ExternalTextureBackend,
    internal val nativeHandle: Long,
    internal val releaseHandle: Long
) : AutoCloseable {
    @Volatile
    private var closed = false

    init {
        require(width > 0) { "width must be > 0, got $width" }
        require(height > 0) { "height must be > 0, got $height" }
    }

    override fun close() {
        if (closed) return
        synchronized(this) {
            if (closed) return
            try {
                Stats.onNativeCall()
                _nClose(nativeHandle, releaseHandle)
            } finally {
                closed = true
                reachabilityBarrier(this)
            }
        }
    }

    internal fun checkOpen() {
        check(!closed) { "ExternalVideoFrame is already closed" }
    }

    companion object {
        init {
            staticLoad()
        }
    }
}

private external fun _nClose(nativeHandle: Long, releaseHandle: Long)
