package org.jetbrains.skia.video

import org.jetbrains.skiko.GraphicsApi
import org.jetbrains.skiko.OS
import org.jetbrains.skiko.SkikoProperties
import org.jetbrains.skiko.hostArch
import org.jetbrains.skiko.hostOs

object SkikoVideoDiagnostics {
    fun currentRenderApi(): String = SkikoProperties.renderApi.name

    fun currentGpuContextKind(): String = when (SkikoProperties.renderApi) {
        GraphicsApi.OPENGL, GraphicsApi.ANGLE -> "GANESH_GL"
        GraphicsApi.DIRECT3D -> "GANESH_D3D"
        GraphicsApi.METAL -> "GANESH_METAL"
        GraphicsApi.SOFTWARE_COMPAT, GraphicsApi.SOFTWARE_FAST -> "SOFTWARE"
        else -> "UNKNOWN"
    }

    fun externalTextureSupport(): Set<ExternalTextureBackend> {
        if (hostOs == OS.Linux && SkikoProperties.renderApi == GraphicsApi.OPENGL) {
            return setOf(
                ExternalTextureBackend.OPENGL_TEXTURE_2D,
                ExternalTextureBackend.LINUX_DMABUF
            )
        }
        return emptySet()
    }

    fun hostId(): String = "${hostOs.id}-${hostArch.id}"
}
