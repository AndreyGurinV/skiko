package org.jetbrains.skiko

import java.awt.Desktop
import java.net.URI

/**
 * ABI-совместимый менеджер открытия URI для Compose Desktop.
 */
open class URIManager {
    open fun openUri(uri: String) {
        runCatching {
            if (Desktop.isDesktopSupported()) {
                Desktop.getDesktop().browse(URI(uri))
            }
        }
    }
}
