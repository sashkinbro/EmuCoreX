// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.store

import android.content.Context
import android.graphics.Color
import com.sbro.emucorex.BuildConfig
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.core.utils.RetroAchievementsStateManager
import com.sbro.emucorex.data.CustomFontRepository
import com.sbro.emucorex.data.CustomTouchControlLibrary
import com.sbro.emucorex.data.GameMenuMotions
import com.sbro.emucorex.data.HomeBackgroundRepository
import com.sbro.emucorex.data.HomeBackgroundType
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.UiSoundKind
import com.sbro.emucorex.data.theme.ThemePackageRepository
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.math.roundToInt

enum class StoreApplyResult { APPLIED, NEEDS_PRO, NOT_INSTALLED, UNSUPPORTED, FAILED }

/** An installed Store controls skin, resolved to files. Rendering is up to the touch-overlay UI. */
data class ControlSkin(
    val dir: File,
    /** control id -> image. */
    val images: Map<String, File>,
    /** control id -> image shown while pressed (from the "<id>_pressed" entries). */
    val pressed: Map<String, File>,
    /** ARGB tint, or null for none. */
    val tint: Int?,
    /** 0..1. */
    val opacity: Float,
    /** Null = keep the user's press-effect preference. */
    val pressEffect: TouchControlPressEffect?
)

object StoreControlSkins {
    /** Loads the skin of installed controls package [packId]; null if missing, layout-only or unreadable. */
    fun load(context: Context, packId: String?): ControlSkin? {
        if (packId.isNullOrBlank() || !StoreInstalls.ID_PATTERN.matches(packId)) return null
        val dir = File(StoreInstalls.kindDirectory(context, StoreKind.CONTROLS), packId)
        return runCatching {
            val manifest = StoreInstalls.JSON.decodeFromString<ControlsManifest>(
                File(dir, StoreInstalls.CONTROLS_JSON).readText()
            )
            val skin = manifest.skin?.takeIf { it.images.isNotEmpty() } ?: return null
            val images = LinkedHashMap<String, File>()
            val pressed = LinkedHashMap<String, File>()
            skin.images.forEach { (controlId, name) ->
                val file = File(dir, name).takeIf { it.isFile && it.parentFile == dir } ?: return@forEach
                if (controlId.endsWith(PRESSED_SUFFIX)) {
                    pressed[controlId.removeSuffix(PRESSED_SUFFIX)] = file
                } else {
                    images[controlId] = file
                }
            }
            if (images.isEmpty()) return null
            ControlSkin(
                dir = dir,
                images = images,
                pressed = pressed,
                tint = skin.tint?.let { runCatching { Color.parseColor(it) }.getOrNull() },
                opacity = skin.opacity.coerceIn(0f, 1f),
                pressEffect = skin.pressEffect?.let { name ->
                    TouchControlPressEffect.entries.firstOrNull { it.name.equals(name, ignoreCase = true) }
                }
            )
        }.getOrNull()
    }

    private const val PRESSED_SUFFIX = "_pressed"
}

/**
 * Applies installed Store items through the existing preference/repository paths, and removes them.
 * No UI. Pro items are refused without Pro, like the built-in Pro themes.
 */
class StoreApplier(context: Context) {
    private val appContext = context.applicationContext
    private val preferences = AppPreferences(appContext)
    private val installs = StoreInstalls.getInstance(appContext)

    suspend fun apply(item: StoreItem): StoreApplyResult = withContext(Dispatchers.IO) {
        try {
            val installed = installs.find(item.id)?.takeIf { it.kind == item.kind }
                ?: return@withContext StoreApplyResult.NOT_INSTALLED
            if (item.minAppVersionCode > BuildConfig.VERSION_CODE) return@withContext StoreApplyResult.UNSUPPORTED
            if (item.requiresPro && !preferences.proUnlocked.first()) return@withContext StoreApplyResult.NEEDS_PRO
            when (item.kind) {
                StoreKind.THEME -> applyTheme(item, installed)
                StoreKind.WALLPAPER -> applyWallpaper(installed)
                StoreKind.SOUNDS -> applySounds(item, installed)
                StoreKind.CONTROLS -> applyControls(installed)
                StoreKind.FONT -> applyFont(installed)
                StoreKind.HANDLE -> applyHandle(installed)
                StoreKind.MOTION -> applyMotion(installed)
            }
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (error: Exception) {
            StoreApplyResult.FAILED
        }
    }

    /** Whether this device may use [item]: APPLIED when it may, otherwise why not. Null = no longer in the catalog. */
    suspend fun allows(item: StoreItem?): StoreApplyResult = when {
        item == null -> StoreApplyResult.APPLIED
        item.minAppVersionCode > BuildConfig.VERSION_CODE -> StoreApplyResult.UNSUPPORTED
        item.requiresPro && !preferences.proUnlocked.first() -> StoreApplyResult.NEEDS_PRO
        else -> StoreApplyResult.APPLIED
    }

    /**
     * Applies an installed item picked in its settings row. Unlike [apply], a controls package changes only
     * the look: the player's own layout and buttons stay. Themes and sounds have their own ways to be picked.
     */
    suspend fun applyChoice(id: String, item: StoreItem?): StoreApplyResult = withContext(Dispatchers.IO) {
        try {
            val installed = installs.find(id) ?: return@withContext StoreApplyResult.NOT_INSTALLED
            allows(item).takeIf { it != StoreApplyResult.APPLIED }?.let { return@withContext it }
            when (installed.kind) {
                StoreKind.CONTROLS -> {
                    StoreControlSkins.load(appContext, id) ?: return@withContext StoreApplyResult.NOT_INSTALLED
                    preferences.setTouchControlSkinPack(id)
                    StoreApplyResult.APPLIED
                }
                StoreKind.WALLPAPER -> applyWallpaper(installed)
                StoreKind.FONT -> applyFont(installed)
                StoreKind.HANDLE -> applyHandle(installed)
                StoreKind.MOTION -> applyMotion(installed)
                StoreKind.THEME, StoreKind.SOUNDS -> StoreApplyResult.FAILED
            }
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (error: Exception) {
            StoreApplyResult.FAILED
        }
    }

    /** Deletes the installed files and resets anything that pointed at them (applied theme, controls skin). */
    suspend fun remove(id: String): Boolean {
        val installed = installs.find(id) ?: return false
        when (installed.kind) {
            StoreKind.THEME -> preferences.clearThemePackage(id)
            StoreKind.CONTROLS -> if (preferences.touchControlSkinPack.first() == id) preferences.setTouchControlSkinPack(null)
            StoreKind.HANDLE -> if (preferences.gameMenuHandleSkin.first() == id) preferences.setGameMenuHandleSkin(null)
            // The applied animation is a saved copy, but removing its package should not leave it silently in use.
            StoreKind.MOTION -> if (GameMenuMotions.storeId(preferences.gameMenuMotionChoice.first()) == id) {
                preferences.setGameMenuMotionBuiltIn(GameMenuMotions.DEFAULT)
            }
            // Sound packs fall back to the default preset by themselves; the wallpaper, an applied font and an
            // applied achievement sound are independent copies.
            StoreKind.SOUNDS, StoreKind.WALLPAPER, StoreKind.FONT -> Unit
        }
        return installs.remove(id)
    }

    private suspend fun applyTheme(item: StoreItem, installed: InstalledStoreItem): StoreApplyResult {
        val pack = ThemePackageRepository.getInstance(appContext).find(installed.id)
            ?: return StoreApplyResult.NOT_INSTALLED
        if (!pack.isSupported) return StoreApplyResult.UNSUPPORTED
        val requiresPro = item.requiresPro || pack.spec.requiresPro
        return if (preferences.applyThemePackage(pack.id, requiresPro)) StoreApplyResult.APPLIED else StoreApplyResult.NEEDS_PRO
    }

    private suspend fun applyWallpaper(installed: InstalledStoreItem): StoreApplyResult {
        val manifest = StoreInstalls.JSON.decodeFromString<WallpaperManifest>(
            File(installed.directory, StoreInstalls.WALLPAPER_JSON).readText()
        )
        val image = StorePackageInstaller.WALLPAPER_IMAGES.map { File(installed.directory, it) }.firstOrNull(File::isFile)
            ?: return StoreApplyResult.NOT_INSTALLED
        val _ = HomeBackgroundRepository(appContext).install(image, HomeBackgroundType.IMAGE).getOrElse { return StoreApplyResult.FAILED }
        preferences.applyStoreWallpaper((manifest.dim * 100f).roundToInt().coerceIn(0, 85))
        return StoreApplyResult.APPLIED
    }

    /** Switches only the sound kinds the pack actually contains; a pack without a kind leaves that kind alone. */
    private suspend fun applySounds(item: StoreItem, installed: InstalledStoreItem): StoreApplyResult {
        val contents = StoreSoundPacks.contents(appContext, installed.id)
        if (contents.isEmpty()) return StoreApplyResult.NOT_INSTALLED
        val kinds = buildSet {
            if ("click" in contents) add(UiSoundKind.BUTTON_CLICK)
            if ("menu" in contents) add(UiSoundKind.GAME_MENU)
            if ("music" in contents) add(UiSoundKind.BACKGROUND_MUSIC)
        }
        if (kinds.isNotEmpty()) preferences.applyUiSoundPack(installed.id, kinds)
        if ("achievement" in contents) return applyAchievementSound(installed.id, item.displayName("en"))
        return StoreApplyResult.APPLIED
    }

    /** Takes only the achievement sound of an installed pack; [name] is shown as the sound's name. */
    suspend fun applyAchievementSound(id: String, name: String): StoreApplyResult = withContext(Dispatchers.IO) {
        val source = StoreSoundPacks.file(appContext, id, "achievement")
            ?: return@withContext StoreApplyResult.NOT_INSTALLED
        // A private copy next to the user-imported unlock sound, so it survives removing the pack.
        val directory = File(appContext.filesDir, "achievements").apply { mkdirs() }
        val target = File(directory, "unlock_sound.${source.extension}")
        File(directory, "unlock_sound.wav").takeIf { it != target }?.delete()
        File(directory, "unlock_sound.ogg").takeIf { it != target }?.delete()
        source.copyTo(target, overwrite = true)
        RetroAchievementsStateManager.setUnlockSound(target.absolutePath, name)
        StoreApplyResult.APPLIED
    }

    private suspend fun applyFont(installed: InstalledStoreItem): StoreApplyResult {
        val manifest = StoreInstalls.JSON.decodeFromString<FontManifest>(
            File(installed.directory, StoreInstalls.FONT_JSON).readText()
        )
        val font = StoreFontPacks.file(appContext, installed.id) ?: return StoreApplyResult.NOT_INSTALLED
        val result = CustomFontRepository(appContext).installFromFile(font, manifest.family)
        val custom = result.getOrElse { return StoreApplyResult.FAILED }
        preferences.setCustomFontInstalled(custom.displayName, storeFontId = installed.id)
        return StoreApplyResult.APPLIED
    }

    private suspend fun applyHandle(installed: InstalledStoreItem): StoreApplyResult {
        StoreHandleSkins.load(appContext, installed.id) ?: return StoreApplyResult.NOT_INSTALLED
        preferences.setGameMenuHandleSkin(installed.id)
        return StoreApplyResult.APPLIED
    }

    private suspend fun applyMotion(installed: InstalledStoreItem): StoreApplyResult {
        val spec = StoreMotions.load(appContext, installed.id) ?: return StoreApplyResult.NOT_INSTALLED
        preferences.setGameMenuMotionFromStore(installed.id, spec)
        return StoreApplyResult.APPLIED
    }

    private suspend fun applyControls(installed: InstalledStoreItem): StoreApplyResult {
        val manifest = StoreInstalls.JSON.decodeFromString<ControlsManifest>(
            File(installed.directory, StoreInstalls.CONTROLS_JSON).readText()
        )
        val hasSkin = manifest.skin?.images?.isNotEmpty() == true
        val custom = manifest.layout?.custom?.let { CustomTouchControlLibrary.decodeOrNull(it.toString()) }
        preferences.applyStoreControls(
            // A layout-only package leaves the current skin alone.
            skinPackId = if (hasSkin) installed.id else null,
            overlayLayoutJson = manifest.layout?.overlay?.toString(),
            custom = custom
        )
        return StoreApplyResult.APPLIED
    }
}
