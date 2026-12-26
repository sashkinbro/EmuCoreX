// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import android.util.Log
import com.sbro.emucorex.core.DisplayResolution
import com.sbro.emucorex.core.EmulatorBridge
import com.sbro.emucorex.core.EmulatorStorage
import com.sbro.emucorex.core.GsHackDefaults
import com.sbro.emucorex.core.RendererDefaults
import com.sbro.emucorex.core.normalizeUpscale
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

data class PerGameSettings(
    val gameKey: String,
    val gameTitle: String,
    val gameSerial: String? = null,
    /** Null inherits the global Hardcore request, including future global changes. */
    val achievementsHardcore: Boolean? = null,
    val renderer: Int = EmulatorBridge.AUTO_RENDERER,
    val gpuDriverType: Int = 0,
    val customDriverPath: String? = null,
    val memoryCardSlot1: String? = null,
    val memoryCardSlot2: String? = null,
    val dedicatedMemoryCards: List<String> = emptyList(),
    val frameGenerationEnabled: Boolean = false,
    val frameGenerationMultiplier: Int = 2,
    val frameGenerationPerformance: Boolean = true,
    val frameGenerationFlowScale: Int = 100,
    val frameGenerationTargetRate: Int = 0,
    val mediatekAngleOpenGl: Boolean = false,
    val upscaleMultiplier: Float = 1f,
    val aspectRatio: Int = 1,
    val localMultiplayerMode: Int = AppPreferences.LOCAL_MULTIPLAYER_OFF,
    val displayCrop: DisplayCrop = DisplayCrop.None,
    val showFps: Boolean = false,
    val fpsOverlayMode: Int = AppPreferences.FPS_OVERLAY_MODE_DETAILED,
    val racingMode: Boolean = false,
    val stickyButtons: Set<String> = emptySet(),
    val touchscreenRightStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK,
    val touchscreenRightStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY,
    val touchscreenLeftStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK,
    val touchscreenLeftStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY,
    val touchHaptics: Boolean = false,
    val stickToggleTarget: Int = AppPreferences.DEFAULT_STICK_TOGGLE_TARGET,
    val touchHapticsPreset: Int = AppPreferences.DEFAULT_TOUCH_HAPTICS_PRESET,
    val gyroMode: Int = AppPreferences.GYRO_MODE_OFF,
    val gyroSensitivity: Int = AppPreferences.DEFAULT_GYRO_SENSITIVITY,
    val gyroSmoothing: Int = AppPreferences.DEFAULT_GYRO_SMOOTHING,
    val gyroInvertX: Boolean = false,
    val gyroInvertY: Boolean = false,
    val gyroStickTarget: Int? = null,
    val lightGunAim: Int? = null,
    val lightGunCursorEnabled: Boolean? = null,
    val gamepadRightStickUpToR2: Boolean = false,
    val gamepadRightStickDownToL2: Boolean = false,
    val gamepadButtonHaptics: Boolean = false,
    val gamepadStickDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_DEADZONE,
    val gamepadLeftStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadRightStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadLeftStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadRightStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadLeftStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadRightStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadLeftStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadRightStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadBindingsByPad: Map<Int, Map<String, Int>> = emptyMap(),
    /** Null means this game inherits the global keyboard/mouse configuration. */
    val keyboardMouse: KeyboardMouseSettings? = null,
    val pressureModifierAmount: Int = AppPreferences.DEFAULT_PRESSURE_MODIFIER_AMOUNT,
    val autoSaveOnExit: Boolean = false,
    val autoLoadOnStart: Boolean = false,
    val enableFastBoot: Boolean = true,
    val enableInstantVu1: Boolean = true,
    val enableMtvu: Boolean = true,
    val enableIopThread: Boolean = true,
    val enableVUAot: Boolean = true,
    val enableGsBackThread: Boolean = false,
    val enableThreadPinning: Boolean = AppPreferences.DEFAULT_THREAD_PINNING,
    val enableFastCdvd: Boolean = false,
    val enableCheats: Boolean = false,
    val enableGameFixes: Boolean = true,
    val autoGsHardwareFixes: Boolean = AppPreferences.DEFAULT_AUTO_GS_HARDWARE_FIXES,
    val enableEeTimingHack: Boolean = false,
    val eeFpuRoundMode: Int = AppPreferences.DEFAULT_EE_FPU_ROUND_MODE,
    val vu0RoundMode: Int = AppPreferences.DEFAULT_VU_ROUND_MODE,
    val vu1RoundMode: Int = AppPreferences.DEFAULT_VU_ROUND_MODE,
    val eeFpuClampingMode: Int = AppPreferences.DEFAULT_EE_FPU_CLAMPING_MODE,
    val vu0ClampingMode: Int = AppPreferences.DEFAULT_VU0_CLAMPING_MODE,
    val vu1ClampingMode: Int = AppPreferences.DEFAULT_VU1_CLAMPING_MODE,
    val hwDownloadMode: Int = GsHackDefaults.HW_DOWNLOAD_MODE_DEFAULT,
    val eeCycleRate: Int = 0,
    val eeCycleSkip: Int = 0,
    val frameSkip: Int = 0,
    val skipDuplicateFrames: Boolean = true,
    val lowLatencyMode: Boolean = false,
    val displayResolution: Int = DisplayResolution.SCREEN,
    val frameLimitEnabled: Boolean = true,
    val targetFps: Int = 0,
    val ntscFramerate: Float = AppPreferences.DEFAULT_NTSC_FRAMERATE,
    val palFramerate: Float = AppPreferences.DEFAULT_PAL_FRAMERATE,
    val textureFiltering: Int = GsHackDefaults.BILINEAR_FILTERING_DEFAULT,
    val trilinearFiltering: Int = GsHackDefaults.TRILINEAR_FILTERING_DEFAULT,
    val blendingAccuracy: Int = GsHackDefaults.BLENDING_ACCURACY_DEFAULT,
    val texturePreloading: Int = GsHackDefaults.TEXTURE_PRELOADING_DEFAULT,
    val shaderChainOverrideEnabled: Boolean? = null,
    val shaderChainPreset: String = "",
    val enableFxaa: Boolean = false,
    val casMode: Int = 0,
    val sgsrMode: Int = 0,
    val casSharpness: Int = 50,
    val tvShader: Int = GsHackDefaults.TV_SHADER_DEFAULT,
    val shadeBoostEnabled: Boolean = false,
    val shadeBoostBrightness: Int = 50,
    val shadeBoostContrast: Int = 50,
    val shadeBoostSaturation: Int = 50,
    val shadeBoostGamma: Int = 50,
    val anisotropicFiltering: Int = 0,
    val enableHwMipmapping: Boolean = GsHackDefaults.HW_MIPMAPPING_DEFAULT,
    val antiBlur: Boolean = GsHackDefaults.ANTI_BLUR_DEFAULT,
    val deinterlaceMode: Int = GsHackDefaults.DEINTERLACE_MODE_DEFAULT,
    val dithering: Int = GsHackDefaults.DITHERING_DEFAULT,
    val enableWidescreenPatches: Boolean = false,
    val enableNoInterlacingPatches: Boolean = false,
    val cpuSpriteRenderSize: Int = GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT,
    val cpuSpriteRenderLevel: Int = GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT,
    val softwareClutRender: Int = GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT,
    val gpuTargetClutMode: Int = GsHackDefaults.GPU_TARGET_CLUT_DEFAULT,
    val skipDrawStart: Int = 0,
    val skipDrawEnd: Int = 0,
    val autoFlushHardware: Int = GsHackDefaults.AUTO_FLUSH_DEFAULT,
    val cpuFramebufferConversion: Boolean = false,
    val disableDepthConversion: Boolean = false,
    val disableSafeFeatures: Boolean = false,
    val disableRenderFixes: Boolean = false,
    val preloadFrameData: Boolean = false,
    val disablePartialInvalidation: Boolean = false,
    val textureInsideRt: Int = GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT,
    val readTargetsOnClose: Boolean = false,
    val estimateTextureRegion: Boolean = false,
    val gpuPaletteConversion: Boolean = false,
    val halfPixelOffset: Int = GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT,
    val nativeScaling: Int = GsHackDefaults.NATIVE_SCALING_DEFAULT,
    val roundSprite: Int = GsHackDefaults.ROUND_SPRITE_DEFAULT,
    val bilinearUpscale: Int = GsHackDefaults.BILINEAR_UPSCALE_DEFAULT,
    val textureOffsetX: Int = 0,
    val textureOffsetY: Int = 0,
    val alignSprite: Boolean = false,
    val mergeSprite: Boolean = false,
    val forceEvenSpritePosition: Boolean = false,
    val nativePaletteDraw: Boolean = false,
    val touchControlVisualStyle: TouchControlVisualStyle? = null,
    val touchControlPressEffect: TouchControlPressEffect? = null,
    val touchControlsLayout: TouchControlsLayoutProfile? = null,
    val customTouchControls: CustomTouchControlLibrary? = null,
    val interfaceSettings: PerGameInterfaceSettings? = null,
    val providedKeys: Set<String>? = null,
    val updatedAt: Long = System.currentTimeMillis()
)

internal data class ResolvedShaderChain(
    val enabled: Boolean,
    val preset: String
)

internal fun PerGameSettings.resolveShaderChain(
    globalEnabled: Boolean,
    globalPreset: String
): ResolvedShaderChain {
    val preset = when (shaderChainOverrideEnabled) {
        null -> globalPreset
        false -> ""
        true -> shaderChainPreset
    }.trim()
    val requestedEnabled = shaderChainOverrideEnabled ?: globalEnabled
    return ResolvedShaderChain(
        enabled = requestedEnabled && preset.isNotEmpty(),
        preset = preset.takeIf { requestedEnabled }.orEmpty()
    )
}

data class TouchControlsLayoutProfile(
    val dpadOffset: Pair<Float, Float> = AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y,
    val lstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y,
    val rstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y,
    val actionOffset: Pair<Float, Float> = AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y,
    val lbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y,
    val rbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y,
    val centerOffset: Pair<Float, Float> = AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y,
    val stickScale: Int = 100,
    val controlLayouts: Map<String, OverlayControlLayout> = AppPreferences.defaultOverlayControlLayouts()
)

class PerGameSettingsRepository(context: Context) {
    private val file = File(EmulatorStorage.appStateDir(context), "per-game-settings.json")

    /**
     * Runs [block] on [Dispatchers.IO] with exclusive access to the settings file.
     *
     * Every mutation rewrites the whole profile list, so a read-modify-write pair that
     * overlaps another one drops the other's update. The lock lives in the companion
     * because screens, workers and the emulation view model each create their own
     * repository instance for the same file.
     *
     * [get] and [save] are blocking by design; call them inside this block for anything
     * that runs on the main thread.
     */
    suspend fun <T> transaction(block: suspend () -> T): T =
        withContext(Dispatchers.IO) { fileMutex.withLock { block() } }

    /** Blocking read: call off the main thread, or inside [transaction]. */
    fun get(gameKey: String): PerGameSettings? = loadAll().firstOrNull { it.gameKey == gameKey }

    /** Blocking read: call off the main thread, or inside [transaction]. */
    fun getAll(): List<PerGameSettings> = loadAll()

    /** Blocking rewrite: call off the main thread, or inside [transaction]. */
    fun save(settings: PerGameSettings) {
        commit { items -> items.withSaved(settings) }
        writePending(throwOnError = true)
    }

    /**
     * Write-behind save for the game menu (plan A3): every instance sees [settings] at once,
     * and the file is written [DEFERRED_WRITE_DELAY_MS] after the last such save, so a burst of
     * clicks costs one disk write. Call [flushPendingWrites] where the last change must not be
     * lost (menu closed, app in the background, game stopped). Any other write in between
     * writes the pending profiles too.
     */
    fun saveDeferred(settings: PerGameSettings) {
        commit { items -> items.withSaved(settings) }
        scheduleDeferredWrite()
    }

    fun setGpuDriverOverride(gameKey: String, customDriverPath: String?): Boolean {
        var found = false
        commit { items ->
            val profile = items.firstOrNull { it.gameKey == gameKey } ?: return@commit null
            found = true
            val overrideKeys = setOf("gpuDriverType", "customDriverPath")
            items.withSaved(
                profile.copy(
                    gpuDriverType = if (customDriverPath.isNullOrBlank()) 0 else 1,
                    customDriverPath = customDriverPath?.takeIf { it.isNotBlank() },
                    providedKeys = profile.providedKeys?.plus(overrideKeys)
                )
            )
        }
        if (found) writePending(throwOnError = true)
        return found
    }

    fun delete(gameKey: String) {
        commit { items -> items.filterNot { it.gameKey == gameKey } }
        writePending(throwOnError = true)
    }

    fun deleteAll() {
        replaceAll(emptyList())
    }

    fun exportJson(): JSONObject {
        return JSONObject().put(
            "profiles",
            JSONArray().apply {
                loadAll().forEach { put(it.toJson()) }
            }
        )
    }

    fun importJson(json: JSONObject) {
        val profiles = json.optJSONArray("profiles") ?: JSONArray()
        val items = buildList {
            for (index in 0 until profiles.length()) {
                val item = profiles.optJSONObject(index) ?: continue
                add(item.toPerGameSettings())
            }
        }
        replaceAll(items.sortedBy { it.gameTitle.lowercase() })
    }

    private fun loadAll(): List<PerGameSettings> = synchronized(fileIoLock) {
        runCatching { readProfiles() }.getOrDefault(emptyList())
    }

    /** The profiles as every instance sees them: pending changes first, else the parsed file. */
    private fun readProfiles(): List<PerGameSettings> {
        synchronized(fileIoLock) {
            val current = cached?.takeIf { it.file == file }
            // Profiles committed but not yet written are newer than the file.
            if (current != null && !current.onDisk) return current.items
            // The stamp check only catches a file replaced behind our back (restored backup,
            // another storage root); our own writes refresh the cache.
            val stamp = FileStamp.of(file)
            if (stamp == null) {
                // Keep pending profiles of another storage root (see below).
                if (cached?.onDisk != false) cached = null
                return emptyList()
            }
            current?.takeIf { it.stamp == stamp }?.let { return it.items }
            var hadLegacyClampingKeys = false
            val items = parseProfiles { hadLegacyClampingKeys = true }
                .let { parsed -> if (hadLegacyClampingKeys) parsed.sortedBy { it.gameTitle.lowercase() } else parsed }
            // Pending profiles of another storage root must not be dropped: serve this file
            // without caching it until they are written.
            if (cached?.onDisk == false) return items
            cached = CachedProfiles(file, stamp, items, revision = ++revision, onDisk = !hadLegacyClampingKeys)
            // Rewrites the file without the legacy keys, off this thread.
            if (hadLegacyClampingKeys) scheduleDeferredWrite()
            return items
        }
    }

    private fun parseProfiles(onLegacyKeys: () -> Unit): List<PerGameSettings> {
        val profiles = JSONObject(file.readText()).getJSONArray("profiles")
        return buildList {
            for (index in 0 until profiles.length()) {
                val item = profiles.optJSONObject(index) ?: continue
                if (item.hasLegacyClampingKeys()) onLegacyKeys()
                add(item.toPerGameSettings())
            }
        }
    }

    /**
     * Replaces the profiles in memory (all instances see it at once) and marks them for writing.
     * [change] returns null to change nothing. An unreadable file throws here, so it is never
     * overwritten with a partial list. Only memory is touched here: the file is written
     * by [writePending], never under [fileIoLock], so readers on the main thread never wait
     * for the disk.
     */
    private fun commit(change: (List<PerGameSettings>) -> List<PerGameSettings>?) {
        // Pending profiles of another storage root go to their own file before this one's.
        if (synchronized(fileIoLock) { cached?.let { !it.onDisk && it.file != file } } == true) {
            writePending(throwOnError = false)
        }
        synchronized(fileIoLock) {
            val next = change(readProfiles()) ?: return
            cached = CachedProfiles(file, null, next, revision = ++revision, onDisk = false)
        }
    }

    /** Replaces every profile without reading the old ones (they may be unreadable). */
    private fun replaceAll(items: List<PerGameSettings>) {
        synchronized(fileIoLock) {
            cached = CachedProfiles(file, null, items, revision = ++revision, onDisk = false)
        }
        writePending(throwOnError = true)
    }

    private fun List<PerGameSettings>.withSaved(settings: PerGameSettings): List<PerGameSettings> =
        (filterNot { it.gameKey == settings.gameKey } + settings.copy(updatedAt = System.currentTimeMillis()))
            .sortedBy { it.gameTitle.lowercase() }

    private data class FileStamp(val modifiedMs: Long, val length: Long) {
        companion object {
            fun of(file: File): FileStamp? =
                if (file.exists()) FileStamp(file.lastModified(), file.length()) else null
        }
    }

    /**
     * The profiles of [file] at [revision]. [onDisk] false: committed, not written yet
     * ([stamp] is then meaningless).
     */
    private class CachedProfiles(
        val file: File,
        val stamp: FileStamp?,
        val items: List<PerGameSettings>,
        val revision: Long,
        val onDisk: Boolean
    )

    companion object {
        /** How long the game menu's changes wait before they are written together. */
        internal const val DEFERRED_WRITE_DELAY_MS = 400L

        private const val TAG = "PerGameSettings"

        /** Serialises read-modify-write sequences for the single profiles file. */
        private val fileMutex = Mutex()

        /**
         * Guards [cached] and [revision] only; held for memory work, never for disk I/O.
         * Lock order: [diskLock] may take [fileIoLock], never the other way round.
         */
        private val fileIoLock = Any()

        /** Serialises file writes. */
        private val diskLock = Any()

        /**
         * The profiles, shared by every instance like the locks (plan A4): reading a profile
         * no longer parses the whole JSON on each call. Guarded by [fileIoLock].
         */
        private var cached: CachedProfiles? = null
        private var revision = 0L

        /** The newest revision on disk. Guarded by [diskLock]. */
        private var writtenRevision = 0L

        /** Process scope: the deferred write must outlive the screen that made the change. */
        private val deferredScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        private var deferredWrite: Job? = null

        private fun scheduleDeferredWrite() {
            synchronized(fileIoLock) {
                deferredWrite?.cancel()
                deferredWrite = deferredScope.launch {
                    delay(DEFERRED_WRITE_DELAY_MS)
                    flushPendingWrites()
                }
            }
        }

        /** Writes profiles saved with [saveDeferred] now. Blocking: call off the main thread. */
        fun flushPendingWrites() = writePending(throwOnError = false)

        /** True while committed profiles are not on disk yet. Tests only. */
        internal val hasPendingWrites: Boolean
            get() = synchronized(fileIoLock) { cached?.onDisk == false }

        /**
         * Writes the newest committed profiles, if they are not on disk yet. Two callers racing
         * here write once: the second finds its revision already written. A failed write leaves
         * the profiles pending, so the next write retries them.
         */
        private fun writePending(throwOnError: Boolean) {
            synchronized(diskLock) {
                val pending = synchronized(fileIoLock) { cached?.takeIf { !it.onDisk } } ?: return
                if (pending.revision <= writtenRevision) return
                try {
                    com.sbro.emucorex.core.UiTrace.profileWrite()
                    val json = JSONObject().put(
                        "profiles",
                        JSONArray().apply { pending.items.forEach { put(it.toJson()) } }
                    ).toString(2)
                    pending.file.parentFile?.mkdirs()
                    pending.file.replaceAtomically { it.write(json.toByteArray(Charsets.UTF_8)) }
                } catch (error: Exception) {
                    if (throwOnError) throw error
                    Log.w(TAG, "Profile write failed; it stays pending", error)
                    return
                }
                writtenRevision = pending.revision
                synchronized(fileIoLock) {
                    // A newer commit made while writing stays pending for its own write.
                    if (cached?.revision == pending.revision) {
                        cached = CachedProfiles(
                            pending.file, FileStamp.of(pending.file), pending.items, pending.revision, onDisk = true
                        )
                    }
                }
            }
        }
    }
}

private val legacyClampingProfileKeys = setOf(
    "enableEeClamping",
    "enableVu0Clamping",
    "enableVu1Clamping"
)
private val perGameProfileMetadataKeys = setOf(
    "gameKey",
    "gameTitle",
    "gameSerial",
    "updatedAt"
)

private fun JSONObject.hasLegacyClampingKeys(): Boolean {
    return legacyClampingProfileKeys.any(::has)
}

private fun JSONObject.toPerGameSettings(): PerGameSettings {
    val providedKeys = keys().asSequence().toSet() -
        legacyClampingProfileKeys -
        perGameProfileMetadataKeys
    return PerGameSettings(
        gameKey = optString("gameKey"),
        gameTitle = optString("gameTitle"),
        gameSerial = optString("gameSerial").takeIf { it.isNotBlank() },
        achievementsHardcore = opt("achievementsHardcore") as? Boolean,
        renderer = optInt("renderer", RendererDefaults.AUTO).let(::sanitizeRendererValue),
        gpuDriverType = optInt("gpuDriverType", 0).let { if (it == 1) 1 else 0 },
        customDriverPath = optString("customDriverPath").takeIf { it.isNotBlank() },
        memoryCardSlot1 = optionalCardOverride("memoryCardSlot1"),
        memoryCardSlot2 = optionalCardOverride("memoryCardSlot2"),
        dedicatedMemoryCards = optJSONArray("dedicatedMemoryCards")?.let { array ->
            buildList {
                for (index in 0 until array.length()) {
                    val name = array.optString(index)
                    if (name.isNotBlank()) add(name)
                }
            }
        }.orEmpty(),
        frameGenerationEnabled = optBoolean("frameGenerationEnabled", false),
        frameGenerationMultiplier = optInt("frameGenerationMultiplier", 2).coerceIn(2, 4),
        frameGenerationPerformance = optBoolean("frameGenerationPerformance", true),
        frameGenerationFlowScale = ((optInt("frameGenerationFlowScale", 100).coerceIn(25, 100) + 12) / 25) * 25,
        frameGenerationTargetRate = optInt("frameGenerationTargetRate", 0).coerceIn(0, 240),
        mediatekAngleOpenGl = optBoolean("mediatekAngleOpenGl", false),
        upscaleMultiplier = readUpscaleMultiplier(),
        aspectRatio = optInt("aspectRatio", 1).let(::sanitizeAspectRatioValue),
        localMultiplayerMode = optInt(
            "localMultiplayerMode",
            AppPreferences.LOCAL_MULTIPLAYER_OFF
        ).let(::sanitizeLocalMultiplayerMode),
        displayCrop = optJSONObject("displayCrop")?.let { crop ->
            DisplayCrop(
                left = crop.optInt("left", 0),
                top = crop.optInt("top", 0),
                right = crop.optInt("right", 0),
                bottom = crop.optInt("bottom", 0)
            ).sanitized()
        } ?: DisplayCrop.None,
        showFps = optBoolean("showFps", false),
        fpsOverlayMode = optInt("fpsOverlayMode", AppPreferences.FPS_OVERLAY_MODE_DETAILED),
        racingMode = optBoolean("racingMode", false),
        stickyButtons = optJSONArray("stickyButtons")?.let { array ->
            (0 until array.length()).mapNotNull { index ->
                (array.opt(index) as? String)?.takeIf { it.isNotBlank() }
            }.toSet()
        } ?: emptySet(),
        touchscreenRightStick = optBoolean(
            "touchscreenRightStick",
            AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK
        ),
        touchscreenRightStickSensitivity = optInt(
            "touchscreenRightStickSensitivity",
            AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY
        ).coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        ),
        touchscreenLeftStick = optBoolean(
            "touchscreenLeftStick",
            AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK
        ),
        touchscreenLeftStickSensitivity = optInt(
            "touchscreenLeftStickSensitivity",
            AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY
        ).coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        ),
        touchHaptics = optBoolean("touchHaptics", false),
        stickToggleTarget = AppPreferences.normalizeStickToggleTarget(
            optInt("stickToggleTarget", AppPreferences.DEFAULT_STICK_TOGGLE_TARGET)
        ),
        touchHapticsPreset = optInt("touchHapticsPreset", AppPreferences.DEFAULT_TOUCH_HAPTICS_PRESET)
            .coerceIn(AppPreferences.TOUCH_HAPTICS_PRESET_SOFT, AppPreferences.TOUCH_HAPTICS_PRESET_STRONG),
        gyroMode = optInt("gyroMode", AppPreferences.GYRO_MODE_OFF)
            .coerceIn(AppPreferences.GYRO_MODE_OFF, AppPreferences.GYRO_MODE_LIGHT_GUN),
        gyroSensitivity = optInt("gyroSensitivity", AppPreferences.DEFAULT_GYRO_SENSITIVITY).coerceIn(25, 300),
        gyroSmoothing = optInt("gyroSmoothing", AppPreferences.DEFAULT_GYRO_SMOOTHING).coerceIn(0, 90),
        gyroInvertX = optBoolean("gyroInvertX", false),
        gyroInvertY = optBoolean("gyroInvertY", false),
        gyroStickTarget = if (has("gyroStickTarget")) {
            optInt("gyroStickTarget", AppPreferences.DEFAULT_GYRO_STICK_TARGET)
                .coerceIn(AppPreferences.GYRO_STICK_RIGHT, AppPreferences.GYRO_STICK_LEFT)
        } else {
            null
        },
        lightGunAim = if (has("lightGunAim")) {
            optInt("lightGunAim", AppPreferences.DEFAULT_LIGHT_GUN_AIM)
                .coerceIn(
                    AppPreferences.LIGHT_GUN_AIM_GYRO,
                    AppPreferences.LIGHT_GUN_AIM_RIGHT_STICK
                )
        } else {
            null
        },
        lightGunCursorEnabled = if (has("lightGunCursorEnabled")) {
            optBoolean("lightGunCursorEnabled", true)
        } else {
            null
        },
        gamepadRightStickUpToR2 = optBoolean("gamepadRightStickUpToR2", false),
        gamepadRightStickDownToL2 = optBoolean("gamepadRightStickDownToL2", false),
        gamepadButtonHaptics = optBoolean("gamepadButtonHaptics", false),
        gamepadStickDeadzone = optInt("gamepadStickDeadzone", AppPreferences.DEFAULT_GAMEPAD_STICK_DEADZONE)
            .coerceIn(0, 35),
        gamepadLeftStickSensitivity = optInt("gamepadLeftStickSensitivity", AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            .coerceIn(50, 200),
        gamepadRightStickSensitivity = optInt("gamepadRightStickSensitivity", AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            .coerceIn(50, 200),
        gamepadLeftStickNegativeDeadzone = optInt(
            "gamepadLeftStickNegativeDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
        gamepadRightStickNegativeDeadzone = optInt(
            "gamepadRightStickNegativeDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
        gamepadLeftStickAntiDeadzone = optInt(
            "gamepadLeftStickAntiDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX),
        gamepadRightStickAntiDeadzone = optInt(
            "gamepadRightStickAntiDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX),
        gamepadLeftStickCurve = optInt(
            "gamepadLeftStickCurve",
            AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE
        ).coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX),
        gamepadRightStickCurve = optInt(
            "gamepadRightStickCurve",
            AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE
        ).coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX),
        gamepadBindingsByPad = decodeGamepadBindingsByPerGameJson(optJSONObject("gamepadBindingsByPad")),
        keyboardMouse = KeyboardMouseSettingsCodec.decode(optJSONObject("keyboardMouse")),
        pressureModifierAmount = optInt("pressureModifierAmount", AppPreferences.DEFAULT_PRESSURE_MODIFIER_AMOUNT).coerceIn(1, 100),
        autoSaveOnExit = optBoolean("autoSaveOnExit", false),
        autoLoadOnStart = optBoolean("autoLoadOnStart", false),
        enableFastBoot = optBoolean("enableFastBoot", true),
        enableInstantVu1 = optBoolean("enableInstantVu1", true),
        enableMtvu = optBoolean("enableMtvu", true),
        enableIopThread = optBoolean("enableIopThread", true),
        enableVUAot = optBoolean("enableVUAot", true),
        enableGsBackThread = optBoolean("enableGsBackThread", false),
        enableThreadPinning = optBoolean("enableThreadPinning", AppPreferences.DEFAULT_THREAD_PINNING),
        enableFastCdvd = optBoolean("enableFastCdvd", false),
        enableCheats = optBoolean("enableCheats", false),
        enableGameFixes = optBoolean("enableGameFixes", true),
        autoGsHardwareFixes = optBoolean("autoGsHardwareFixes", AppPreferences.DEFAULT_AUTO_GS_HARDWARE_FIXES),
        enableEeTimingHack = optBoolean("enableEeTimingHack", false),
        eeFpuRoundMode = sanitizeFloatRoundMode(optInt("eeFpuRoundMode", AppPreferences.DEFAULT_EE_FPU_ROUND_MODE), AppPreferences.DEFAULT_EE_FPU_ROUND_MODE),
        vu0RoundMode = sanitizeFloatRoundMode(optInt("vu0RoundMode", AppPreferences.DEFAULT_VU_ROUND_MODE), AppPreferences.DEFAULT_VU_ROUND_MODE),
        vu1RoundMode = sanitizeFloatRoundMode(optInt("vu1RoundMode", AppPreferences.DEFAULT_VU_ROUND_MODE), AppPreferences.DEFAULT_VU_ROUND_MODE),
        eeFpuClampingMode = sanitizeClampingMode(optInt("eeFpuClampingMode", AppPreferences.DEFAULT_EE_FPU_CLAMPING_MODE), AppPreferences.DEFAULT_EE_FPU_CLAMPING_MODE),
        vu0ClampingMode = sanitizeClampingMode(optInt("vu0ClampingMode", AppPreferences.DEFAULT_VU0_CLAMPING_MODE), AppPreferences.DEFAULT_VU0_CLAMPING_MODE),
        vu1ClampingMode = sanitizeClampingMode(optInt("vu1ClampingMode", AppPreferences.DEFAULT_VU1_CLAMPING_MODE), AppPreferences.DEFAULT_VU1_CLAMPING_MODE),
        hwDownloadMode = GsHackDefaults.coerceHardwareDownloadMode(
            optInt("hwDownloadMode", GsHackDefaults.HW_DOWNLOAD_MODE_DEFAULT)
        ),
        eeCycleRate = optInt("eeCycleRate", 0),
        eeCycleSkip = optInt("eeCycleSkip", 0),
        frameSkip = GsHackDefaults.coerceFrameSkip(
            optInt("frameSkip", GsHackDefaults.FRAME_SKIP_DEFAULT)
        ),
        skipDuplicateFrames = optBoolean("skipDuplicateFrames", true),
        lowLatencyMode = optBoolean("lowLatencyMode", false),
        displayResolution = DisplayResolution.coerce(optInt("displayResolution", DisplayResolution.SCREEN)),
        frameLimitEnabled = optBoolean("frameLimitEnabled", true),
        targetFps = optInt("targetFps", 0).let { if (it <= 0) 0 else it.coerceIn(20, 120) },
        ntscFramerate = sanitizeRegionFramerate(
            optDouble("ntscFramerate", AppPreferences.DEFAULT_NTSC_FRAMERATE.toDouble()).toFloat(),
            AppPreferences.DEFAULT_NTSC_FRAMERATE
        ),
        palFramerate = sanitizeRegionFramerate(
            optDouble("palFramerate", AppPreferences.DEFAULT_PAL_FRAMERATE.toDouble()).toFloat(),
            AppPreferences.DEFAULT_PAL_FRAMERATE
        ),
        textureFiltering = GsHackDefaults.coerceBilinearFiltering(
            optInt("textureFiltering", GsHackDefaults.BILINEAR_FILTERING_DEFAULT)
        ),
        trilinearFiltering = readTrilinearFiltering(),
        blendingAccuracy = GsHackDefaults.coerceBlendingAccuracy(
            optInt("blendingAccuracy", GsHackDefaults.BLENDING_ACCURACY_DEFAULT)
        ),
        texturePreloading = GsHackDefaults.coerceTexturePreloading(
            optInt("texturePreloading", GsHackDefaults.TEXTURE_PRELOADING_DEFAULT)
        ),
        shaderChainOverrideEnabled = if (has("shaderChainOverrideEnabled")) {
            optBoolean("shaderChainOverrideEnabled", false)
        } else {
            null
        },
        shaderChainPreset = optString("shaderChainPreset").trim(),
        enableFxaa = optBoolean("enableFxaa", false),
        casMode = optInt("casMode", 0),
        sgsrMode = optInt("sgsrMode", 0).coerceIn(0, 3),
        casSharpness = optInt("casSharpness", 50),
        tvShader = optInt("tvShader", GsHackDefaults.TV_SHADER_DEFAULT).let(GsHackDefaults::coerceTvShader),
        shadeBoostEnabled = optBoolean("shadeBoostEnabled", false) || isShadeBoostActive(
            brightness = optInt("shadeBoostBrightness", 50).coerceIn(1, 100),
            contrast = optInt("shadeBoostContrast", 50).coerceIn(1, 100),
            saturation = optInt("shadeBoostSaturation", 50).coerceIn(1, 100),
            gamma = optInt("shadeBoostGamma", 50).coerceIn(1, 100)
        ),
        shadeBoostBrightness = optInt("shadeBoostBrightness", 50).coerceIn(1, 100),
        shadeBoostContrast = optInt("shadeBoostContrast", 50).coerceIn(1, 100),
        shadeBoostSaturation = optInt("shadeBoostSaturation", 50).coerceIn(1, 100),
        shadeBoostGamma = optInt("shadeBoostGamma", 50).coerceIn(1, 100),
        anisotropicFiltering = GsHackDefaults.coerceAnisotropicFiltering(
            optInt("anisotropicFiltering", GsHackDefaults.ANISOTROPIC_FILTERING_DEFAULT)
        ),
        enableHwMipmapping = optBoolean("enableHwMipmapping", GsHackDefaults.HW_MIPMAPPING_DEFAULT),
        antiBlur = optBoolean("antiBlur", GsHackDefaults.ANTI_BLUR_DEFAULT),
        deinterlaceMode = GsHackDefaults.coerceDeinterlaceMode(
            optInt("deinterlaceMode", GsHackDefaults.DEINTERLACE_MODE_DEFAULT)
        ),
        dithering = GsHackDefaults.coerceDithering(
            optInt("dithering", GsHackDefaults.DITHERING_DEFAULT)
        ),
        enableWidescreenPatches = optBoolean("enableWidescreenPatches", false),
        enableNoInterlacingPatches = optBoolean("enableNoInterlacingPatches", false),
        cpuSpriteRenderSize = optInt("cpuSpriteRenderSize", GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT),
        cpuSpriteRenderLevel = optInt("cpuSpriteRenderLevel", GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT),
        softwareClutRender = optInt("softwareClutRender", GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT),
        gpuTargetClutMode = optInt("gpuTargetClutMode", GsHackDefaults.GPU_TARGET_CLUT_DEFAULT),
        skipDrawStart = optInt("skipDrawStart", 0),
        skipDrawEnd = optInt("skipDrawEnd", 0),
        autoFlushHardware = optInt("autoFlushHardware", GsHackDefaults.AUTO_FLUSH_DEFAULT),
        cpuFramebufferConversion = optBoolean("cpuFramebufferConversion", false),
        disableDepthConversion = optBoolean("disableDepthConversion", false),
        disableSafeFeatures = optBoolean("disableSafeFeatures", false),
        disableRenderFixes = optBoolean("disableRenderFixes", false),
        preloadFrameData = optBoolean("preloadFrameData", false),
        disablePartialInvalidation = optBoolean("disablePartialInvalidation", false),
        textureInsideRt = optInt("textureInsideRt", GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT),
        readTargetsOnClose = optBoolean("readTargetsOnClose", false),
        estimateTextureRegion = optBoolean("estimateTextureRegion", false),
        gpuPaletteConversion = optBoolean("gpuPaletteConversion", false),
        halfPixelOffset = optInt("halfPixelOffset", GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT),
        nativeScaling = GsHackDefaults.coerceNativeScaling(
            optInt("nativeScaling", GsHackDefaults.NATIVE_SCALING_DEFAULT)
        ),
        roundSprite = optInt("roundSprite", GsHackDefaults.ROUND_SPRITE_DEFAULT),
        bilinearUpscale = optInt("bilinearUpscale", GsHackDefaults.BILINEAR_UPSCALE_DEFAULT),
        textureOffsetX = optInt("textureOffsetX", 0),
        textureOffsetY = optInt("textureOffsetY", 0),
        alignSprite = optBoolean("alignSprite", false),
        mergeSprite = optBoolean("mergeSprite", false),
        forceEvenSpritePosition = optBoolean("forceEvenSpritePosition", false),
        nativePaletteDraw = optBoolean("nativePaletteDraw", false),
        touchControlVisualStyle = if (has("touchControlVisualStyle")) {
            TouchControlVisualStyle.fromPreference(optInt("touchControlVisualStyle"))
        } else {
            null
        },
        touchControlPressEffect = if (has("touchControlPressEffect")) {
            TouchControlPressEffect.fromPreference(optInt("touchControlPressEffect"))
        } else {
            null
        },
        touchControlsLayout = optJSONObject("touchControlsLayout")?.toTouchControlsLayoutProfile(),
        customTouchControls = CustomTouchControlLibrary.decodeOrNull(
            optString("customTouchControls")
        ),
        interfaceSettings = optJSONObject("interfaceSettings")?.let {
            runCatching { PerGameInterfaceSettings.decode(it.toString()) }.getOrNull()
        },
        providedKeys = providedKeys,
        updatedAt = optLong("updatedAt", System.currentTimeMillis())
    )
}

private fun PerGameSettings.toJson(): JSONObject {
    return JSONObject().apply {
        put("gameKey", gameKey)
        put("gameTitle", gameTitle)
        put("gameSerial", gameSerial)
        interfaceSettings?.let { put("interfaceSettings", JSONObject(it.encode())) }
        val keys = providedKeys
        fun shouldWrite(key: String): Boolean = keys == null || key in keys
        if (shouldWrite("achievementsHardcore")) achievementsHardcore?.let { put("achievementsHardcore", it) }
        if (shouldWrite("renderer")) put("renderer", sanitizeRendererValue(renderer))
        if (shouldWrite("gpuDriverType")) put("gpuDriverType", if (gpuDriverType == 1) 1 else 0)
        if (shouldWrite("customDriverPath")) put("customDriverPath", customDriverPath)
        if (shouldWrite("memoryCardSlot1")) memoryCardSlot1?.let { put("memoryCardSlot1", it) }
        if (shouldWrite("memoryCardSlot2")) memoryCardSlot2?.let { put("memoryCardSlot2", it) }
        if (shouldWrite("dedicatedMemoryCards") && dedicatedMemoryCards.isNotEmpty()) {
            put("dedicatedMemoryCards", JSONArray().apply { dedicatedMemoryCards.forEach { put(it) } })
        }
        if (shouldWrite("frameGenerationEnabled")) put("frameGenerationEnabled", frameGenerationEnabled)
        if (shouldWrite("frameGenerationMultiplier")) put("frameGenerationMultiplier", frameGenerationMultiplier.coerceIn(2, 4))
        if (shouldWrite("frameGenerationPerformance")) put("frameGenerationPerformance", frameGenerationPerformance)
        if (shouldWrite("frameGenerationFlowScale")) put("frameGenerationFlowScale", ((frameGenerationFlowScale.coerceIn(25, 100) + 12) / 25) * 25)
        if (shouldWrite("frameGenerationTargetRate")) put("frameGenerationTargetRate", frameGenerationTargetRate.coerceIn(0, 240))
        if (shouldWrite("mediatekAngleOpenGl")) put("mediatekAngleOpenGl", mediatekAngleOpenGl)
        if (shouldWrite("upscaleMultiplier")) put("upscaleMultiplier", upscaleMultiplier.toDouble())
        if (shouldWrite("aspectRatio")) put("aspectRatio", sanitizeAspectRatioValue(aspectRatio))
        if (shouldWrite("localMultiplayerMode")) {
            put("localMultiplayerMode", sanitizeLocalMultiplayerMode(localMultiplayerMode))
        }
        if (shouldWrite("displayCrop")) put("displayCrop", JSONObject().apply {
            val crop = displayCrop.sanitized()
            put("left", crop.left)
            put("top", crop.top)
            put("right", crop.right)
            put("bottom", crop.bottom)
        })
        if (shouldWrite("showFps")) put("showFps", showFps)
        if (shouldWrite("fpsOverlayMode")) put("fpsOverlayMode", fpsOverlayMode)
        if (shouldWrite("racingMode")) put("racingMode", racingMode)
        if (shouldWrite("stickyButtons")) put("stickyButtons", JSONArray(stickyButtons.sorted()))
        if (shouldWrite("touchscreenRightStick")) put("touchscreenRightStick", touchscreenRightStick)
        if (shouldWrite("touchscreenRightStickSensitivity")) {
            put("touchscreenRightStickSensitivity", touchscreenRightStickSensitivity)
        }
        if (shouldWrite("touchscreenLeftStick")) put("touchscreenLeftStick", touchscreenLeftStick)
        if (shouldWrite("touchscreenLeftStickSensitivity")) {
            put("touchscreenLeftStickSensitivity", touchscreenLeftStickSensitivity)
        }
        if (shouldWrite("touchHaptics")) put("touchHaptics", touchHaptics)
        if (shouldWrite("stickToggleTarget")) {
            put("stickToggleTarget", AppPreferences.normalizeStickToggleTarget(stickToggleTarget))
        }
        if (shouldWrite("touchHapticsPreset")) put("touchHapticsPreset", touchHapticsPreset)
        if (shouldWrite("gyroMode")) put("gyroMode", gyroMode)
        if (shouldWrite("gyroSensitivity")) put("gyroSensitivity", gyroSensitivity)
        if (shouldWrite("gyroSmoothing")) put("gyroSmoothing", gyroSmoothing)
        if (shouldWrite("gyroInvertX")) put("gyroInvertX", gyroInvertX)
        if (shouldWrite("gyroInvertY")) put("gyroInvertY", gyroInvertY)
        if (shouldWrite("gyroStickTarget")) gyroStickTarget?.let { put("gyroStickTarget", it) }
        if (shouldWrite("lightGunAim")) lightGunAim?.let { put("lightGunAim", it) }
        if (shouldWrite("lightGunCursorEnabled")) {
            lightGunCursorEnabled?.let { put("lightGunCursorEnabled", it) }
        }
        if (shouldWrite("gamepadRightStickUpToR2")) put("gamepadRightStickUpToR2", gamepadRightStickUpToR2)
        if (shouldWrite("gamepadRightStickDownToL2")) put("gamepadRightStickDownToL2", gamepadRightStickDownToL2)
        if (shouldWrite("gamepadButtonHaptics")) put("gamepadButtonHaptics", gamepadButtonHaptics)
        if (shouldWrite("gamepadStickDeadzone")) put("gamepadStickDeadzone", gamepadStickDeadzone.coerceIn(0, 35))
        if (shouldWrite("gamepadLeftStickSensitivity")) put("gamepadLeftStickSensitivity", gamepadLeftStickSensitivity.coerceIn(50, 200))
        if (shouldWrite("gamepadRightStickSensitivity")) put("gamepadRightStickSensitivity", gamepadRightStickSensitivity.coerceIn(50, 200))
        if (shouldWrite("gamepadLeftStickNegativeDeadzone")) put(
            "gamepadLeftStickNegativeDeadzone",
            gamepadLeftStickNegativeDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadRightStickNegativeDeadzone")) put(
            "gamepadRightStickNegativeDeadzone",
            gamepadRightStickNegativeDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadLeftStickAntiDeadzone")) put(
            "gamepadLeftStickAntiDeadzone",
            gamepadLeftStickAntiDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadRightStickAntiDeadzone")) put(
            "gamepadRightStickAntiDeadzone",
            gamepadRightStickAntiDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadLeftStickCurve")) put(
            "gamepadLeftStickCurve",
            gamepadLeftStickCurve.coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX)
        )
        if (shouldWrite("gamepadRightStickCurve")) put(
            "gamepadRightStickCurve",
            gamepadRightStickCurve.coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX)
        )
        if (shouldWrite("gamepadBindingsByPad") && gamepadBindingsByPad.isNotEmpty()) {
            put("gamepadBindingsByPad", encodeGamepadBindingsPerGameJson(gamepadBindingsByPad))
        }
        if (shouldWrite("keyboardMouse") && keyboardMouse != null) {
            put("keyboardMouse", KeyboardMouseSettingsCodec.encode(keyboardMouse))
        }
        if (shouldWrite("pressureModifierAmount")) put("pressureModifierAmount", pressureModifierAmount.coerceIn(1, 100))
        if (shouldWrite("autoSaveOnExit")) put("autoSaveOnExit", autoSaveOnExit)
        if (shouldWrite("autoLoadOnStart")) put("autoLoadOnStart", autoLoadOnStart)
        if (shouldWrite("enableFastBoot")) put("enableFastBoot", enableFastBoot)
        if (shouldWrite("enableInstantVu1")) put("enableInstantVu1", enableInstantVu1)
        if (shouldWrite("enableMtvu")) put("enableMtvu", enableMtvu)
        if (shouldWrite("enableIopThread")) put("enableIopThread", enableIopThread)
        if (shouldWrite("enableVUAot")) put("enableVUAot", enableVUAot)
        if (shouldWrite("enableGsBackThread")) put("enableGsBackThread", enableGsBackThread)
        if (shouldWrite("enableThreadPinning")) put("enableThreadPinning", enableThreadPinning)
        if (shouldWrite("enableFastCdvd")) put("enableFastCdvd", enableFastCdvd)
        if (shouldWrite("enableCheats")) put("enableCheats", enableCheats)
        if (shouldWrite("enableGameFixes")) put("enableGameFixes", enableGameFixes)
        if (shouldWrite("autoGsHardwareFixes")) put("autoGsHardwareFixes", autoGsHardwareFixes)
        if (shouldWrite("enableEeTimingHack")) put("enableEeTimingHack", enableEeTimingHack)
        if (shouldWrite("eeFpuRoundMode")) put("eeFpuRoundMode", sanitizeFloatRoundMode(eeFpuRoundMode, AppPreferences.DEFAULT_EE_FPU_ROUND_MODE))
        if (shouldWrite("vu0RoundMode")) put("vu0RoundMode", sanitizeFloatRoundMode(vu0RoundMode, AppPreferences.DEFAULT_VU_ROUND_MODE))
        if (shouldWrite("vu1RoundMode")) put("vu1RoundMode", sanitizeFloatRoundMode(vu1RoundMode, AppPreferences.DEFAULT_VU_ROUND_MODE))
        if (shouldWrite("eeFpuClampingMode")) put("eeFpuClampingMode", sanitizeClampingMode(eeFpuClampingMode, AppPreferences.DEFAULT_EE_FPU_CLAMPING_MODE))
        if (shouldWrite("vu0ClampingMode")) put("vu0ClampingMode", sanitizeClampingMode(vu0ClampingMode, AppPreferences.DEFAULT_VU0_CLAMPING_MODE))
        if (shouldWrite("vu1ClampingMode")) put("vu1ClampingMode", sanitizeClampingMode(vu1ClampingMode, AppPreferences.DEFAULT_VU1_CLAMPING_MODE))
        if (shouldWrite("hwDownloadMode")) put("hwDownloadMode", GsHackDefaults.coerceHardwareDownloadMode(hwDownloadMode))
        if (shouldWrite("eeCycleRate")) put("eeCycleRate", eeCycleRate)
        if (shouldWrite("eeCycleSkip")) put("eeCycleSkip", eeCycleSkip)
        if (shouldWrite("frameSkip")) put("frameSkip", GsHackDefaults.coerceFrameSkip(frameSkip))
        if (shouldWrite("skipDuplicateFrames")) put("skipDuplicateFrames", skipDuplicateFrames)
        if (shouldWrite("lowLatencyMode")) put("lowLatencyMode", lowLatencyMode)
        if (shouldWrite("displayResolution")) put("displayResolution", displayResolution)
        if (shouldWrite("frameLimitEnabled")) put("frameLimitEnabled", frameLimitEnabled)
        if (shouldWrite("targetFps")) put("targetFps", targetFps)
        if (shouldWrite("ntscFramerate")) put("ntscFramerate", ntscFramerate.toDouble())
        if (shouldWrite("palFramerate")) put("palFramerate", palFramerate.toDouble())
        if (shouldWrite("textureFiltering")) put("textureFiltering", GsHackDefaults.coerceBilinearFiltering(textureFiltering))
        if (shouldWrite("trilinearFiltering")) put("trilinearFiltering", GsHackDefaults.coerceTrilinearFiltering(trilinearFiltering))
        if (shouldWrite("blendingAccuracy")) put("blendingAccuracy", GsHackDefaults.coerceBlendingAccuracy(blendingAccuracy))
        if (shouldWrite("texturePreloading")) put("texturePreloading", GsHackDefaults.coerceTexturePreloading(texturePreloading))
        shaderChainOverrideEnabled?.let { overrideEnabled ->
            put("shaderChainOverrideEnabled", overrideEnabled)
            put("shaderChainPreset", shaderChainPreset.trim())
        }
        if (shouldWrite("enableFxaa")) put("enableFxaa", enableFxaa)
        if (shouldWrite("casMode")) put("casMode", casMode)
        if (shouldWrite("sgsrMode")) put("sgsrMode", sgsrMode.coerceIn(0, 3))
        if (shouldWrite("casSharpness")) put("casSharpness", casSharpness)
        if (shouldWrite("tvShader")) put("tvShader", GsHackDefaults.coerceTvShader(tvShader))
        if (shouldWrite("shadeBoostEnabled")) put("shadeBoostEnabled", shadeBoostEnabled)
        if (shouldWrite("shadeBoostBrightness")) put("shadeBoostBrightness", shadeBoostBrightness)
        if (shouldWrite("shadeBoostContrast")) put("shadeBoostContrast", shadeBoostContrast)
        if (shouldWrite("shadeBoostSaturation")) put("shadeBoostSaturation", shadeBoostSaturation)
        if (shouldWrite("shadeBoostGamma")) put("shadeBoostGamma", shadeBoostGamma)
        if (shouldWrite("anisotropicFiltering")) put("anisotropicFiltering", GsHackDefaults.coerceAnisotropicFiltering(anisotropicFiltering))
        if (shouldWrite("enableHwMipmapping")) put("enableHwMipmapping", enableHwMipmapping)
        if (shouldWrite("antiBlur")) put("antiBlur", antiBlur)
        if (shouldWrite("deinterlaceMode")) put("deinterlaceMode", GsHackDefaults.coerceDeinterlaceMode(deinterlaceMode))
        if (shouldWrite("dithering")) put("dithering", GsHackDefaults.coerceDithering(dithering))
        if (shouldWrite("enableWidescreenPatches")) put("enableWidescreenPatches", enableWidescreenPatches)
        if (shouldWrite("enableNoInterlacingPatches")) put("enableNoInterlacingPatches", enableNoInterlacingPatches)
        if (shouldWrite("cpuSpriteRenderSize")) put("cpuSpriteRenderSize", cpuSpriteRenderSize)
        if (shouldWrite("cpuSpriteRenderLevel")) put("cpuSpriteRenderLevel", cpuSpriteRenderLevel)
        if (shouldWrite("softwareClutRender")) put("softwareClutRender", softwareClutRender)
        if (shouldWrite("gpuTargetClutMode")) put("gpuTargetClutMode", gpuTargetClutMode)
        if (shouldWrite("skipDrawStart")) put("skipDrawStart", skipDrawStart)
        if (shouldWrite("skipDrawEnd")) put("skipDrawEnd", skipDrawEnd)
        if (shouldWrite("autoFlushHardware")) put("autoFlushHardware", autoFlushHardware)
        if (shouldWrite("cpuFramebufferConversion")) put("cpuFramebufferConversion", cpuFramebufferConversion)
        if (shouldWrite("disableDepthConversion")) put("disableDepthConversion", disableDepthConversion)
        if (shouldWrite("disableSafeFeatures")) put("disableSafeFeatures", disableSafeFeatures)
        if (shouldWrite("disableRenderFixes")) put("disableRenderFixes", disableRenderFixes)
        if (shouldWrite("preloadFrameData")) put("preloadFrameData", preloadFrameData)
        if (shouldWrite("disablePartialInvalidation")) put("disablePartialInvalidation", disablePartialInvalidation)
        if (shouldWrite("textureInsideRt")) put("textureInsideRt", textureInsideRt)
        if (shouldWrite("readTargetsOnClose")) put("readTargetsOnClose", readTargetsOnClose)
        if (shouldWrite("estimateTextureRegion")) put("estimateTextureRegion", estimateTextureRegion)
        if (shouldWrite("gpuPaletteConversion")) put("gpuPaletteConversion", gpuPaletteConversion)
        if (shouldWrite("halfPixelOffset")) put("halfPixelOffset", halfPixelOffset)
        if (shouldWrite("nativeScaling")) put("nativeScaling", GsHackDefaults.coerceNativeScaling(nativeScaling))
        if (shouldWrite("roundSprite")) put("roundSprite", roundSprite)
        if (shouldWrite("bilinearUpscale")) put("bilinearUpscale", bilinearUpscale)
        if (shouldWrite("textureOffsetX")) put("textureOffsetX", textureOffsetX)
        if (shouldWrite("textureOffsetY")) put("textureOffsetY", textureOffsetY)
        if (shouldWrite("alignSprite")) put("alignSprite", alignSprite)
        if (shouldWrite("mergeSprite")) put("mergeSprite", mergeSprite)
        if (shouldWrite("forceEvenSpritePosition")) put("forceEvenSpritePosition", forceEvenSpritePosition)
        if (shouldWrite("nativePaletteDraw")) put("nativePaletteDraw", nativePaletteDraw)
        if (shouldWrite("touchControlVisualStyle")) {
            touchControlVisualStyle?.let { put("touchControlVisualStyle", it.preferenceValue) }
        }
        if (shouldWrite("touchControlPressEffect")) {
            touchControlPressEffect?.let { put("touchControlPressEffect", it.preferenceValue) }
        }
        if (shouldWrite("touchControlsLayout")) touchControlsLayout?.let { put("touchControlsLayout", it.toJson()) }
        if (shouldWrite("customTouchControls")) {
            customTouchControls?.sanitized()?.let { put("customTouchControls", it.encode()) }
        }
        put("updatedAt", updatedAt)
    }
}

private fun TouchControlsLayoutProfile.toJson(): JSONObject {
    return JSONObject().apply {
        put("dpadOffset", dpadOffset.toJson())
        put("lstickOffset", lstickOffset.toJson())
        put("rstickOffset", rstickOffset.toJson())
        put("actionOffset", actionOffset.toJson())
        put("lbtnOffset", lbtnOffset.toJson())
        put("rbtnOffset", rbtnOffset.toJson())
        put("centerOffset", centerOffset.toJson())
        put(
            "stickScale",
            stickScale.coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
        )
        put("controlLayouts", controlLayouts.toJson())
    }
}

private fun JSONObject.toTouchControlsLayoutProfile(): TouchControlsLayoutProfile {
    val stickScale = optInt("stickScale", AppPreferences.OVERLAY_CONTROL_SCALE_DEFAULT)
        .coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
    val layouts = optJSONObject("controlLayouts")
        ?.toOverlayControlLayouts()
        ?.takeIf { it.isNotEmpty() }
        ?: AppPreferences.defaultOverlayControlLayouts(stickScale)
    return TouchControlsLayoutProfile(
        dpadOffset = readOffset("dpadOffset", AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y),
        lstickOffset = readOffset("lstickOffset", AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y),
        rstickOffset = readOffset("rstickOffset", AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y),
        actionOffset = readOffset("actionOffset", AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y),
        lbtnOffset = readOffset("lbtnOffset", AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y),
        rbtnOffset = readOffset("rbtnOffset", AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y),
        centerOffset = readOffset("centerOffset", AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y),
        stickScale = stickScale,
        controlLayouts = layouts
    )
}

private fun Pair<Float, Float>.toJson(): JSONObject {
    return JSONObject()
        .put("x", first.toDouble())
        .put("y", second.toDouble())
}

private fun JSONObject.readOffset(key: String, fallback: Pair<Float, Float>): Pair<Float, Float> {
    val json = optJSONObject(key) ?: return fallback
    return json.optDouble("x", fallback.first.toDouble()).toFloat() to
        json.optDouble("y", fallback.second.toDouble()).toFloat()
}

private fun Map<String, OverlayControlLayout>.toJson(): JSONObject {
    return JSONObject().apply {
        forEach { (id, layout) ->
            put(id, layout.toJson())
        }
    }
}

private fun JSONObject.toOverlayControlLayouts(): Map<String, OverlayControlLayout> {
    return keys().asSequence().associateWith { id ->
        optJSONObject(id)?.toOverlayControlLayout() ?: OverlayControlLayout()
    }
}

private fun OverlayControlLayout.toJson(): JSONObject {
    return JSONObject()
        .put("offset", offset.toJson())
        .put(
            "scale",
            scale.coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
        )
        .put("widthScale", widthScale.coerceIn(100, 240))
        .put(
            "opacity",
            opacity.coerceIn(
                AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
            )
        )
        .put("visible", visible)
        .put("surfaceOnly", surfaceOnly)
        .apply { secondaryActionId?.let { put("secondaryActionId", it) } }
}

private fun JSONObject.toOverlayControlLayout(): OverlayControlLayout {
    return OverlayControlLayout(
        offset = readOffset("offset", 0f to 0f),
        scale = optInt("scale", AppPreferences.OVERLAY_CONTROL_SCALE_DEFAULT)
            .coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX),
        widthScale = optInt("widthScale", 100).coerceIn(100, 240),
        opacity = optInt("opacity", AppPreferences.OVERLAY_CONTROL_OPACITY_DEFAULT)
            .coerceIn(
                AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
            ),
        visible = optBoolean("visible", true),
        surfaceOnly = optBoolean("surfaceOnly", false),
        secondaryActionId = optString("secondaryActionId")
            .takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
    )
}

private fun sanitizeRendererValue(value: Int): Int {
    return RendererDefaults.normalizeAndroidRenderer(value)
}

private fun sanitizeAspectRatioValue(value: Int): Int {
    return com.sbro.emucorex.core.GSAspectRatioSettings.normalize(value)
}

private fun sanitizeLocalMultiplayerMode(value: Int): Int {
    return value.coerceIn(
        AppPreferences.LOCAL_MULTIPLAYER_OFF,
        AppPreferences.LOCAL_MULTIPLAYER_HORIZONTAL_CROP_SWAPPED
    )
}

private fun sanitizeFloatRoundMode(value: Int, fallback: Int): Int {
    return if (value in AppPreferences.FLOAT_ROUND_NEAREST..AppPreferences.FLOAT_ROUND_CHOP) {
        value
    } else {
        fallback
    }
}

private fun sanitizeClampingMode(value: Int, fallback: Int): Int {
    return if (value in AppPreferences.CLAMPING_NONE..AppPreferences.CLAMPING_FULL) {
        value
    } else {
        fallback
    }
}

private fun sanitizeRegionFramerate(value: Float, fallback: Float): Float {
    return if (value.isFinite()) value.coerceIn(20f, 120f) else fallback
}

private fun JSONObject.readUpscaleMultiplier(): Float {
    val doubleValue = optDouble("upscaleMultiplier", Double.NaN)
    return when {
        !doubleValue.isNaN() -> doubleValue.toFloat()
        has("upscaleMultiplier") -> optInt("upscaleMultiplier", 1).toFloat()
        else -> 1f
    }.let(::normalizeUpscale)
}

private fun JSONObject.readTrilinearFiltering(): Int {
    return GsHackDefaults.coerceTrilinearFiltering(
        optInt("trilinearFiltering", GsHackDefaults.TRILINEAR_FILTERING_DEFAULT)
    )
}

private fun isShadeBoostActive(
    brightness: Int,
    contrast: Int,
    saturation: Int,
    gamma: Int
): Boolean {
    return brightness != 50 || contrast != 50 || saturation != 50 || gamma != 50
}

private fun decodeGamepadBindingsByPerGameJson(json: JSONObject?): Map<Int, Map<String, Int>> {
    if (json == null) return emptyMap()
    return runCatching {
        val result = mutableMapOf<Int, Map<String, Int>>()
        json.keys().forEach { key ->
            val padIndex = key.toIntOrNull() ?: return@forEach
            val bindingsObj = json.optJSONObject(key) ?: return@forEach
            val bindings = mutableMapOf<String, Int>()
            bindingsObj.keys().forEach { actionId ->
                val keyCode = bindingsObj.optInt(actionId, Int.MIN_VALUE)
                if (keyCode != Int.MIN_VALUE) bindings[actionId] = keyCode
            }
            if (bindings.isNotEmpty()) result[padIndex.coerceIn(0, 1)] = bindings
        }
        result
    }.getOrDefault(emptyMap())
}

private fun encodeGamepadBindingsPerGameJson(bindingsByPad: Map<Int, Map<String, Int>>): JSONObject {
    return JSONObject().apply {
        bindingsByPad.toSortedMap().forEach { (padIndex, bindings) ->
            if (bindings.isEmpty()) return@forEach
            put(
                padIndex.toString(),
                JSONObject().apply {
                    bindings.toSortedMap().forEach { (actionId, keyCode) ->
                        put(actionId, keyCode)
                    }
                }
            )
        }
    }
}

private fun JSONObject.optionalCardOverride(key: String): String? =
    if (has(key) && !isNull(key)) optString(key) else null

/**
 * Resolves a per-game memory card override.
 *
 * `null` means "follow the global assignment", an empty string means "no card in this slot",
 * and any other value is a memory card file name.
 */
internal fun resolvePerGameMemoryCardOverride(
    providedKeys: Set<String>?,
    key: String,
    globalCard: String?,
    override: String?
): String? {
    if (providedKeys != null && key !in providedKeys) return globalCard
    return when {
        override == null -> globalCard
        override.isEmpty() -> null
        else -> override
    }
}

/** Keeps a selected card while its file still exists; stale names fall back to the global card. */
internal fun validatePerGameMemoryCardName(
    selected: String?,
    fallback: String?,
    availableCards: Set<String>
): String? = when {
    selected == null -> null
    selected in availableCards -> selected
    else -> fallback
}
