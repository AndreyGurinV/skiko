package org.jetbrains.skia.video

/**
 * Declares the source backend for external video textures passed to Skiko.
 */
enum class ExternalTextureBackend {
    OPENGL_TEXTURE_2D,
    LINUX_DMABUF,
    WINDOWS_D3D11_TEXTURE
}
