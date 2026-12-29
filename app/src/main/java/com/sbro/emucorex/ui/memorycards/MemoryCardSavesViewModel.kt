// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.memorycards

import android.app.Application
import android.net.Uri
import androidx.annotation.StringRes
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.sbro.emucorex.R
import com.sbro.emucorex.core.EmulatorBridge
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.ContentLibraryRepository
import com.sbro.emucorex.data.GameItem
import com.sbro.emucorex.data.MemoryCardInfo
import com.sbro.emucorex.data.MemoryCardRepository
import com.sbro.emucorex.data.memcard.CardFullException
import com.sbro.emucorex.data.memcard.CardSave
import com.sbro.emucorex.data.memcard.Ps2Card
import com.sbro.emucorex.data.memcard.SaveIcon
import com.sbro.emucorex.data.memcard.SaveTitle
import com.sbro.emucorex.data.memcard.serialOfSave
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** A save as the screen shows it. */
internal class SaveRow(
    /** The folder on the card. */
    val name: String,
    val title: SaveTitle?,
    val bytes: Long,
    val files: Int,
    /** In milliseconds, 0 when the card does not say. */
    val changed: Long,
    val game: GameItem?,
    val icon: SaveIcon? = null
) {
    val label: String get() = title?.text?.ifBlank { null } ?: name
    fun with(icon: SaveIcon?) = SaveRow(name, title, bytes, files, changed, game, icon)
}

internal enum class SaveSort { DATE, NAME, SIZE }

internal enum class CardProblem { NEW, UNREADABLE }

internal data class CardSavesState(
    val card: MemoryCardInfo? = null,
    val loading: Boolean = true,
    val problem: CardProblem? = null,
    val saves: List<SaveRow> = emptyList(),
    val sort: SaveSort = SaveSort.DATE,
    val freeBytes: Long? = null,
    val totalBytes: Long? = null,
    /** Names marked by the user; null while nothing is being marked. */
    val marked: Set<String>? = null,
    val working: Boolean = false,
    val otherCards: List<MemoryCardInfo> = emptyList(),
    /** Titles of saves that are already where others should go, and what to do when they may be replaced. */
    val question: SaveQuestion? = null
)

internal class SaveQuestion(val taken: List<String>, val replace: () -> Unit)

internal class MemoryCardSavesViewModel(app: Application) : AndroidViewModel(app) {
    private val repository = MemoryCardRepository(app, AppPreferences(app))
    private val library = ContentLibraryRepository(app)
    private val _state = MutableStateFlow(CardSavesState())
    val state: StateFlow<CardSavesState> = _state.asStateFlow()
    private val _messages = Channel<Int>(Channel.BUFFERED)
    val messages = _messages.receiveAsFlow()
    private var loading: Job? = null
    private var cardName: String? = null

    fun open(name: String) {
        if (cardName == name) return
        cardName = name
        load()
    }

    private fun load() {
        loading?.cancel()
        loading = viewModelScope.launch {
            val cards = withContext(Dispatchers.IO) { repository.listCards() }
            val card = cards.firstOrNull { it.name == cardName }
            _state.update { it.copy(card = card, otherCards = cards.filter { other -> other.name != cardName }) }
            if (card == null) {
                _state.update { it.copy(loading = false, problem = CardProblem.UNREADABLE) }
                return@launch
            }
            val path = File(card.path)
            val games = runCatching { library.loadGames() }.getOrDefault(emptyList()).associateBy { it.serial.orEmpty().uppercase() }
            val old = _state.value.saves.associateBy { it.name }
            val read = withContext(Dispatchers.IO) {
                runCatching {
                    val opened = Ps2Card.open(path)
                    val rows = opened.folders().mapNotNull { folder ->
                        ensureActive()
                        // One damaged save does not hide the others.
                        runCatching {
                            var bytes = 0L
                            var files = 0
                            val head = opened.readFiles(folder.name) {
                                bytes += it.length
                                files++
                                it.name.equals(SaveTitle.FILE, ignoreCase = true) && it.length in 1..MOST_TITLE_BYTES
                            }
                            SaveRow(
                                name = folder.name,
                                title = SaveTitle.of(head.file(SaveTitle.FILE)),
                                bytes = bytes,
                                files = files,
                                changed = folder.modified.moment,
                                game = serialOfSave(folder.name)?.let(games::get)
                            ).let { row -> old[row.name]?.takeIf { it.changed == row.changed && it.bytes == row.bytes }?.let { row.with(it.icon) } ?: row }
                        }.getOrNull()
                    }
                    Triple(rows, opened.freeBytes, opened.totalBytes)
                }
            }
            val (rows, free, total) = read.getOrElse { error ->
                if (error is CancellationException) throw error
                val problem = withContext(Dispatchers.IO) { runCatching { if (Ps2Card.isNew(path)) CardProblem.NEW else CardProblem.UNREADABLE } }
                    .getOrDefault(CardProblem.UNREADABLE)
                _state.update { it.copy(loading = false, saves = emptyList(), marked = null, problem = problem) }
                return@launch
            }
            // A folder without the core's own file is a new card too, however it got its folders.
            val fresh = rows.isEmpty() && withContext(Dispatchers.IO) { runCatching { Ps2Card.isNew(path) }.getOrDefault(false) }
            _state.update {
                it.copy(
                    loading = false, problem = if (fresh) CardProblem.NEW else null, saves = rows.sorted(it.sort),
                    freeBytes = free, totalBytes = total,
                    marked = it.marked?.intersect(rows.map(SaveRow::name).toSet())?.ifEmpty { null }
                )
            }
            loadIcons(path, rows)
        }
    }

    private suspend fun loadIcons(path: File, rows: List<SaveRow>) {
        for (row in _state.value.saves.ifEmpty { rows }) {
            if (row.icon != null) continue
            val icon = icon(path, row, SaveTitle::iconFile) ?: continue
            _state.update { state -> state.copy(saves = state.saves.map { if (it.name == row.name) it.with(icon) else it }) }
        }
    }

    private suspend fun icon(path: File, row: SaveRow, which: (SaveTitle) -> String): SaveIcon? = withContext(Dispatchers.IO) {
        val file = row.title?.let(which) ?: return@withContext null
        runCatching {
            SaveIcon.of(Ps2Card.open(path).readFiles(row.name) { it.name.equals(file, ignoreCase = true) && it.length in 1..MOST_ICON_BYTES }.file(file))
        }.getOrNull()
    }

    /** The console shows this one, often a sad one, before a save is deleted. */
    suspend fun deleteIcon(row: SaveRow): SaveIcon? {
        val path = _state.value.card?.path?.let(::File) ?: return row.icon
        val title = row.title ?: return row.icon
        return if (title.deleteIconFile.equals(title.iconFile, ignoreCase = true)) row.icon else icon(path, row, SaveTitle::deleteIconFile) ?: row.icon
    }

    fun sort(sort: SaveSort) = _state.update { it.copy(sort = sort, saves = it.saves.sorted(sort)) }

    private fun List<SaveRow>.sorted(sort: SaveSort) = when (sort) {
        SaveSort.DATE -> sortedByDescending { it.changed }
        SaveSort.NAME -> sortedBy { it.label.lowercase() }
        SaveSort.SIZE -> sortedByDescending { it.bytes }
    }

    fun startMarking(name: String? = null) = _state.update { it.copy(marked = setOfNotNull(name)) }
    fun stopMarking() = _state.update { it.copy(marked = null) }
    fun markAll() = _state.update { it.copy(marked = it.saves.map(SaveRow::name).toSet()) }
    fun toggle(name: String) = _state.update { it.copy(marked = it.marked?.let { marked -> if (name in marked) marked - name else marked + name }) }
    fun dropQuestion() = _state.update { it.copy(question = null) }

    fun format() = work(R.string.card_saves_formatted) { card ->
        if (!Ps2Card.isNew(card)) throw IOException("Not a new card")
        Ps2Card.format(card)
    }

    fun delete(names: Collection<String>) = work(R.string.card_saves_deleted) { Ps2Card.open(it).delete(names) }

    fun copy(names: Collection<String>, to: MemoryCardInfo, replace: Boolean = false) {
        val from = _state.value.card?.path?.let(::File) ?: return
        work(R.string.card_saves_copied) {
            val source = Ps2Card.open(from)
            put(File(to.path), names, replace, { copy(names, to, replace = true) }) { names.asSequence().map(source::read) }
        }
    }

    fun import(uris: List<Uri>, replace: Boolean = false) {
        if (uris.isEmpty()) return
        work(R.string.card_saves_imported) { card ->
            val saves = uris.flatMap(::readSaves)
            if (saves.isEmpty()) throw NotSavesException()
            put(card, saves.map { it.name }, replace, { import(uris, replace = true) }) { saves.asSequence() }
        }
    }

    private class NotSavesException : IOException()
    private class AskedException : IOException()

    private fun put(card: File, names: Collection<String>, replace: Boolean, again: () -> Unit, saves: () -> Sequence<CardSave>) {
        if (Ps2Card.isNew(card)) Ps2Card.format(card)
        val target = Ps2Card.open(card)
        val taken = target.folders().map { it.name }.filter { it in names }
        if (taken.isNotEmpty() && !replace) {
            val labels = _state.value.saves.associate { it.name to it.label }
            _state.update { it.copy(question = SaveQuestion(taken.map { name -> labels[name] ?: name }) { dropQuestion(); again() }) }
            throw AskedException()
        }
        target.write(saves(), replace)
    }

    private fun readSaves(uri: Uri): List<CardSave> {
        val resolver = getApplication<Application>().contentResolver
        val bytes = resolver.openInputStream(uri)?.use { it.readAtMost(MOST_FILE_BYTES) } ?: throw IOException("Nothing to read")
        val isZip = bytes.size > 4 && bytes[0] == 'P'.code.toByte() && bytes[1] == 'K'.code.toByte()
        if (!isZip) return listOf(parse(bytes))
        val out = ArrayList<CardSave>()
        ZipInputStream(bytes.inputStream()).use { zip ->
            while (true) {
                val entry = zip.nextEntry ?: break
                if (!entry.isDirectory && entry.name.endsWith(".psu", ignoreCase = true)) out += parse(zip.readAtMost(MOST_FILE_BYTES))
            }
        }
        return out
    }

    private fun parse(bytes: ByteArray) = runCatching { CardSave.fromPsu(bytes) }.getOrElse { throw NotSavesException() }

    private fun InputStream.readAtMost(most: Int): ByteArray {
        val out = ByteArrayOutputStream()
        val part = ByteArray(1 shl 16)
        while (true) {
            val count = read(part)
            if (count < 0) return out.toByteArray()
            if (out.size() + count > most) throw NotSavesException()
            out.write(part, 0, count)
        }
    }

    /** One save becomes a .psu file, more of them a .zip with such files. */
    fun export(names: List<String>, uri: Uri) = work(R.string.card_saves_exported, changes = false) { card ->
        val opened = Ps2Card.open(card)
        val output = getApplication<Application>().contentResolver.openOutputStream(uri, "wt") ?: throw IOException("Nowhere to write")
        output.use { out ->
            val single = names.singleOrNull()
            if (single != null) {
                out.write(opened.read(single).toPsu())
            } else {
                ZipOutputStream(out).use { zip ->
                    for (name in names) {
                        zip.putNextEntry(ZipEntry("${fileName(name)}.psu"))
                        zip.write(opened.read(name).toPsu())
                        zip.closeEntry()
                    }
                }
            }
        }
    }

    private fun work(@StringRes done: Int, changes: Boolean = true, action: suspend (File) -> Unit) {
        val card = _state.value.card?.path?.let(::File) ?: return
        viewModelScope.launch {
            // Not stopped halfway when the screen closes: a card is changed whole or not at all, a file is not left cut.
            val result = withContext(Dispatchers.IO + kotlinx.coroutines.NonCancellable) {
                lock.withLock {
                    // The core keeps the cards of a running game to itself and would write its own copy over ours.
                    if (changes && EmulatorBridge.isVmActive()) return@withLock R.string.files_game_running
                    _state.update { it.copy(working = true) }
                    try {
                        action(card)
                        done
                    } catch (_: AskedException) {
                        null
                    } catch (_: CardFullException) {
                        R.string.card_saves_full
                    } catch (_: NotSavesException) {
                        R.string.card_saves_not_a_save
                    } catch (_: Exception) {
                        R.string.files_failed
                    } catch (_: OutOfMemoryError) {
                        R.string.files_failed
                    } finally {
                        _state.update { it.copy(working = false) }
                    }
                }
            }
            if (result != null) _messages.trySend(result)
            if (result == done) _state.update { it.copy(marked = null) }
            if (changes) load()
        }
    }

    internal companion object {
        /** One card is changed at a time, whichever screen asks. */
        private val lock = Mutex()
        private const val MOST_TITLE_BYTES = 64 * 1024
        private const val MOST_ICON_BYTES = 2 * 1024 * 1024
        private const val MOST_FILE_BYTES = 64 * 1024 * 1024

        fun fileName(name: String) = name.replace(Regex("[^A-Za-z0-9._ -]"), "_")
    }
}
