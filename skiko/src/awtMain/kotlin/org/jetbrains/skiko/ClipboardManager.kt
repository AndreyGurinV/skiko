package org.jetbrains.skiko

import java.awt.Toolkit
import java.awt.datatransfer.DataFlavor
import java.awt.datatransfer.StringSelection

/**
 * ABI-совместимый менеджер буфера обмена для Compose Desktop.
 */
class ClipboardManager {
    fun getText(): String? {
        return runCatching {
            val clipboard = Toolkit.getDefaultToolkit().systemClipboard
            val transferData = clipboard.getData(DataFlavor.stringFlavor)
            transferData as? String
        }.getOrNull()
    }

    fun setText(text: String) {
        runCatching {
            val clipboard = Toolkit.getDefaultToolkit().systemClipboard
            clipboard.setContents(StringSelection(text), null)
        }
    }

    fun hasText(): Boolean = !getText().isNullOrEmpty()
}
