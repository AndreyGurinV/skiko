package org.jetbrains.skia.video

import org.jetbrains.skia.Bitmap
import org.jetbrains.skia.Color
import org.jetbrains.skia.DirectContext
import org.jetbrains.skia.ImageInfo
import org.jetbrains.skia.Surface
import org.jetbrains.skia.impl.use
import org.jetbrains.skia.useContext
import org.jetbrains.skiko.tests.TestGlContext
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotEquals

class ExternalVideoImagesTest {
    @Test
    fun makeFromExternalFrameThrowsForUnsupportedBackend() {
        val frame = ExternalVideoFrame(
            width = 64,
            height = 64,
            format = ExternalTextureFormat.RGBA8888,
            backend = ExternalTextureBackend.LINUX_DMABUF,
            nativeHandle = 0L,
            releaseHandle = 0L
        )

        try {
            assertFailsWith<UnsupportedOperationException> {
                ExternalVideoImages.makeFromExternalFrame(frame)
            }
        } finally {
            frame.close()
        }
    }

    @Test
    fun makeFromExternalGlCheckerboardFrame() {
        if (!TestGlContext.isAvailable()) return

        TestGlContext.run {
            DirectContext.makeGL().useContext { context ->
                ExternalVideoDebug.resetReleaseCounter()

                val frame = ExternalVideoDebug.createGlCheckerboardFrame(
                    context = context,
                    width = 64,
                    height = 64,
                    format = ExternalTextureFormat.RGBA8888
                )

                try {
                    ExternalVideoImages.makeFromExternalFrame(frame).use { image ->
                        Surface.makeRenderTarget(
                            context = context,
                            budgeted = false,
                            imageInfo = ImageInfo.makeN32Premul(64, 64)
                        ).use { surface ->
                            surface.canvas.drawImage(image, 0f, 0f)
                            context.flushAndSubmit(surface, syncCpu = true)

                            Bitmap.makeFromImage(surface.makeImageSnapshot(), context).use { bitmap ->
                                val sampleA = bitmap.getColor(8, 8)
                                val sampleB = bitmap.getColor(24, 8)
                                assertNotEquals(sampleA, sampleB, "Checkerboard pattern is not visible in rendered image")
                                assertEquals(255, Color.getA(sampleA))
                                assertEquals(255, Color.getA(sampleB))
                            }
                        }
                    }
                } finally {
                    frame.close()
                }

                assertEquals(1, ExternalVideoDebug.releaseCounter())
            }
        }
    }
}
