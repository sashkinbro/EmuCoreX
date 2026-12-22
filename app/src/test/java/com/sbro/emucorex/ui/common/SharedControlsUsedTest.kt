package com.sbro.emucorex.ui.common

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Material's own controls know nothing of the gamepad focus and the theme's look, so screens use the
 * shared ones from ui/theme/style. A fully qualified call is as easy to miss as a wrong import.
 */
class SharedControlsUsedTest {
    private val shared = "IconButton|TextButton|Button|OutlinedButton|FilledTonalButton|FilterChip|Switch|DropdownMenuItem"
    private val stock = Regex("""androidx\.compose\.material3\.($shared)(\(|\s+as\b|\s*$)""")
    private val call = Regex("""(?<![\w.])($shared)\(""")

    @Test
    fun screensUseTheSharedControls() {
        val ui = listOf("src/main/java", "app/src/main/java").map { File(it, "com/sbro/emucorex/ui") }.first(File::isDirectory)
        val files = ui.walk().filter { it.extension == "kt" && it.parentFile?.name != "style" }.toList()
        assertTrue("${files.size}", files.size > 100)
        val found = files.flatMap { file -> stockControls(file.readLines()).map { "${file.name}:$it" } }
        assertEquals("", found.joinToString("\n"))
    }

    @Test
    fun everyWayAroundThemIsSeen() {
        assertEquals(1, stockControls(listOf("import androidx.compose.material3.Button")).size)
        assertEquals(1, stockControls(listOf("import androidx.compose.material3.Switch as M3Switch")).size)
        assertEquals(1, stockControls(listOf("    androidx.compose.material3.IconButton(")).size)
        assertEquals(1, stockControls(listOf("import androidx.compose.material3.*", "    Button(onClick = {}) {")).size)
        val allowed = listOf("import androidx.compose.material3.*", "import com.sbro.emucorex.ui.theme.style.Button", "Button(", "ButtonDefaults.x(")
        assertEquals(emptyList<String>(), stockControls(allowed))
    }

    private fun stockControls(lines: List<String>): List<String> {
        val star = lines.any { it.trim() == "import androidx.compose.material3.*" }
        val own = lines.filter { it.startsWith("import com.sbro.emucorex.ui.theme.style.") }.map { it.trim().substringAfterLast('.') }
        return lines.mapIndexedNotNull { i, line ->
            val name = call.find(line)?.groupValues?.get(1)
            "${i + 1} ${line.trim()}".takeIf { stock.containsMatchIn(line) || (star && name != null && name !in own) }
        }
    }
}
