package org.jetbrains.skia.video

import org.jetbrains.skia.Bitmap
import org.jetbrains.skia.Color
import org.jetbrains.skia.DirectContext
import org.jetbrains.skia.ImageInfo
import org.jetbrains.skia.Surface
import org.jetbrains.skia.impl.use
import org.jetbrains.skia.useContext
import org.jetbrains.skiko.Arch
import org.jetbrains.skiko.OS
import org.jetbrains.skiko.hostArch
import org.jetbrains.skiko.hostOs
import org.jetbrains.skiko.tests.TestGlContext
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals

class ExternalVideoLinuxArm64SmokeTest {
    @Test
    fun checkerboardExternalTextureOnLinuxArm64() {
        if (hostOs != OS.Linux || hostArch != Arch.Arm64) return
        if (System.getenv("DISPLAY").isNullOrBlank()) return

        TestGlContext().use { testGlContext ->
            testGlContext.makeCurrent()
            DirectContext.makeGL().useContext { context ->
                ExternalVideoDebug.resetReleaseCounter()
                println(
                    "video_smoke backend=OPENGL_TEXTURE_2D path=external_texture " +
                        "renderApi=${SkikoVideoDiagnostics.currentRenderApi()} " +
                        "context=${SkikoVideoDiagnostics.currentGpuContextKind()} " +
                        "host=${SkikoVideoDiagnostics.hostId()}"
                )
                check(
                    ExternalTextureBackend.OPENGL_TEXTURE_2D in SkikoVideoDiagnostics.externalTextureSupport()
                ) { "OPENGL_TEXTURE_2D must be reported as supported on Linux arm64 smoke path" }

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
                                assertNotEquals(sampleA, sampleB, "Checkerboard pattern must be visible")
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
            testGlContext.swapBuffers()
        }
    }
}
