package com.sbro.emucorex.ui.settings

import android.app.Application
import androidx.test.core.app.ApplicationProvider
import com.sbro.emucorex.R
import com.sbro.emucorex.data.AppPreferences
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** The settings search finds every option, and a result leads to the option's own row. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class SettingsSearchTest {
    private val app: Application = ApplicationProvider.getApplicationContext()
    private val viewModel by lazy { SettingsViewModel(app) }
    private val defaults = SettingsUiState(isLoaded = true)

    private fun env(ui: SettingsUiState = defaults) = settingsTestEnv(app, viewModel, ui)
    private fun index(env: SettingsTabEnv = env()) = SettingsSearchIndex.build(app, env, SettingsTab.entries)
    private fun List<SettingsSearchHit>.titles() = map { it.entry.title }

    /**
     * An option added to a tab without search words would be on screen and missing from the search
     * (which is how the old hand-kept list went stale). Reads the sources: each name a row shows
     * must be among the words the row is found by.
     */
    @Test
    fun everyRowIsFoundByTheNamesItShows() {
        val named = Regex("""\b(?:title|label)\s*=\s*stringResource\(\s*R\.string\.(\w+)\s*\)""")
        val resource = Regex("""R\.string\.(\w+)""")
        var rows = 0
        for (file in listOf("SettingsTabs.kt", "MultiplayerSettings.kt")) {
            for ((header, body) in rowsOf(File("src/main/java/com/sbro/emucorex/ui/settings/$file").readText())) {
                rows++
                val declared = resource.findAll(header).map { it.groupValues[1] }.toSet()
                for (name in named.findAll(body).map { it.groupValues[1] }) {
                    assertTrue("$file: row(${header.trim().take(60)}) shows R.string.$name; add it to searchAs(...)", name in declared)
                }
            }
        }
        assertTrue("read the rows ($rows)", rows > 200)
    }

    /** The same for the panels a tab shows as one item; their words are at the panel's block. */
    @Test
    fun everyPanelIsFoundByTheNamesItShows() {
        val folder = "src/main/java/com/sbro/emucorex/ui"
        val declared = Regex("""R\.string\.(\w+)""")
            .findAll(Regex("""searchAs\([^)]*\)""").findAll(File("$folder/settings/SettingsTabs.kt").readText()).joinToString { it.value })
            .map { it.groupValues[1] }.toSet()
        val named = Regex("""(?<!Section\()\b(?:title|label)\s*=\s*stringResource\(\s*R\.string\.(\w+)\s*\)""")
        for ((file, function) in listOf(
            "settings/SettingsScreen.kt" to "CustomizationSettingsTab",
            "settings/SettingsScreen.kt" to "UiSoundSettingsSection",
            "settings/SettingsScreen.kt" to "GameMenuSettingsTab",
            "settings/SettingsScreen.kt" to "ProSettingsTab",
            "settings/InputRemapSettings.kt" to "ControlsRemapSettingsSection",
            "settings/InputRemapSettings.kt" to "ControlFeelEditor",
            "settings/GameMenuHandleSettings.kt" to "GameMenuEdgeHandleToggle",
            "settings/KeyboardMouseSettings.kt" to "KeyboardMouseSettingsContent",
            "emulation/SecondDisplay.kt" to "SecondaryDisplaySettingsRows"
        )) {
            val source = File("$folder/$file").readText()
            val params = source.indexOf('(', source.indexOf("fun $function("))
            val open = source.indexOf('{', closing(source, params))
            val names = named.findAll(source.substring(open, closing(source, open))).map { it.groupValues[1] }.toList()
            assertTrue("$function shows names", names.isNotEmpty())
            assertEquals("$function shows names the search does not know", emptyList<String>(), names.filter { it !in declared && it !in PANEL_ONLY })
        }
    }

    /** The arguments and the content of each `row(...) { ... }` call. */
    private fun rowsOf(source: String): List<Pair<String, String>> =
        Regex("""(?<![\w.])row\(""").findAll(source).map { call ->
            val args = closing(source, call.range.last)
            val open = source.indexOf('{', args)
            source.substring(call.range.last + 1, args) to source.substring(open + 1, closing(source, open))
        }.toList()

    private fun closing(source: String, open: Int): Int {
        val (up, down) = if (source[open] == '(') '(' to ')' else '{' to '}'
        var depth = 0
        for (i in open until source.length) {
            if (source[i] == up) depth++
            if (source[i] == down && --depth == 0) return i
        }
        error("unclosed $up")
    }

    @Test
    fun findsEverythingTheOldListDid() {
        val index = index()
        val missed = OLD_ENTRIES.filter { (tab, title) ->
            val name = app.getString(title)
            index.find(name).take(4).none { it.entry.tab == tab && (it.entry.title == name || it.snippet == name) }
        }
        assertEquals(emptyList<String>(), missed.map { (tab, title) -> "$tab: ${app.resources.getResourceEntryName(title)}" })
    }

    @Test
    fun everyOptionComesFirstForItsOwnName() {
        val index = index()
        for (entry in index.entries) {
            val first = index.find(entry.title).first().entry.title
            assertEquals(foldSearchText(entry.title), foldSearchText(first))
        }
    }

    @Test
    fun findsAnOptionByWhatItCanBeSetTo() {
        val hit = index().find("vulkan").first()
        assertEquals(app.getString(R.string.settings_renderer), hit.entry.title)
        assertEquals(app.getString(R.string.settings_renderer_vulkan), hit.snippet)
    }

    @Test
    fun findsAllDnsOptions() {
        val titles = index().find("DNS").titles()
        for (title in listOf(
            R.string.settings_network_dns1_mode, R.string.settings_network_dns2_mode, R.string.settings_network_log_dns
        )) assertTrue(app.getString(title), app.getString(title) in titles)
    }

    @Test
    fun forgivesSpacesAndOneTypingMistake() {
        val index = index()
        assertTrue(app.getString(R.string.settings_enable_fastmem) in index.find("fast mem").titles())
        assertTrue(app.getString(R.string.settings_vsync) in index.find("v sync").titles())
        assertTrue(app.getString(R.string.settings_widescreen_patches) in index.find("widescren").titles())
        assertTrue(index.find("qqqqxxxx").isEmpty())
        assertTrue(index.find("  .").isEmpty())
    }

    @Test
    fun eachWayToFindAnEntryWorksByItself() {
        fun entry(title: String, english: String = title, words: List<String> = emptyList()) =
            SettingsSearchEntry(1, SettingsTab.entries.first(), "key", title, "Path", english, words)
        fun SettingsSearchEntry.finds(text: String) = match(SettingsSearchQuery(text))

        val byEnglish = entry("Широкий екран", "Widescreen").finds("widescreen")
        assertEquals("Widescreen", byEnglish?.snippet)
        assertEquals(emptyList<IntRange>(), byEnglish?.marks)

        for (query in listOf("fast mem", "v sync", "vsync", "widescreen")) {
            assertTrue(query, listOf("Fastmem", "V-Sync", "Wide-Screen").any { entry(it).finds(query) != null })
        }
        assertEquals("two letters are not enough to join", null, entry("V-Sync").finds("vs"))

        // One letter wrong, missing, too many, or two that changed places; not two mistakes.
        for (query in listOf("widwscreen", "widscreen", "widdescreen", "wiedscreen")) {
            assertTrue(query, entry("Widescreen").matchLoosely(SettingsSearchQuery(query)) != null)
        }
        assertEquals(null, entry("Widescreen").matchLoosely(SettingsSearchQuery("wwdwscreen")))
    }

    @Test
    fun ukrainianSearchTakesUkrainianAndEnglish() {
        RuntimeEnvironment.setQualifiers("uk")
        val index = index()
        val renderer = app.getString(R.string.settings_renderer)
        assertTrue(renderer.any { it in 'а'..'я' })
        assertEquals(renderer, index.find(renderer.uppercase()).first().entry.title)
        assertTrue(app.getString(R.string.settings_widescreen_patches) in index.find("widescreen").titles())
    }

    @Test
    fun marksExactlyWhatMatched() {
        val hit = index().find("dns mode").first { it.entry.title == app.getString(R.string.settings_network_dns1_mode) }
        assertEquals(listOf("DNS", "mode"), hit.marks.map { hit.entry.title.substring(it) })
        for (query in listOf("a", "е", "гра", "vu", "10")) for (found in index().find(query)) {
            for (mark in found.marks) assertTrue(mark.first >= 0 && mark.last < found.entry.title.length)
        }
        for (text in listOf("Їжак ґ é ß İ", "मोड बदलें", "وضع PS2", "ＰＳ２モード")) {
            assertEquals(text, text.length, foldSearchText(text).length)
        }
    }

    /** The outline counts the same items the list gets, so the scroll lands on the row itself. */
    @Test
    fun aResultScrollsToItsOwnRow() {
        val modes = listOf(defaults, defaults.copy(gyro = defaults.gyro.copy(mode = AppPreferences.GYRO_MODE_AIM)))
        for (ui in modes) for (tab in SettingsTab.entries) {
            val env = env(ui)
            val list = RecordingScope().also { SettingsListBuilder(it, env).tab(tab) }.keys
            val outline = outlineSettings(env, tab)
            assertEquals("$tab", list, outline.filter { it.shown }.map { it.key })
            for (item in outline.filter { it.shown }) {
                val target = settingsJumpTarget(outline, item.key)!!
                assertEquals(item.key, target.value)
                assertEquals(item.key, list[target.index])
            }
        }
    }

    @Test
    fun anOptionThatIsOffLeadsToTheOneThatTurnsItOn() {
        val name = app.getString(R.string.settings_gyro_sensitivity)
        val env = env()
        val hit = index(env).find(name).first()
        assertEquals(name, hit.entry.title)
        val outline = outlineSettings(env, hit.entry.tab)
        assertFalse(outline.first { it.key == hit.entry.key }.shown)
        val target = settingsJumpTarget(outline, hit.entry.key!!)
        assertNotNull(target)
        assertEquals("touch-controls:gyro-mode", target!!.value)
    }

    private companion object {
        /** Not options of the settings: one is on a game's own screen, one labels a preview. */
        val PANEL_ONLY = setOf("settings_keyboard_mouse_use_global", "game_menu_store_item")

        /**
         * What the hand-kept list offered before the search read the tabs, without the five
         * names no tab ever showed.
         */
        val OLD_ENTRIES = listOf(
            SettingsTab.General to R.string.settings_language,
            SettingsTab.General to R.string.settings_tv_interface,
            SettingsTab.General to R.string.settings_theme,
            SettingsTab.General to R.string.settings_theme_manager,
            SettingsTab.Customization to R.string.settings_customization_background,
            SettingsTab.Customization to R.string.settings_customization_grid_size,
            SettingsTab.Customization to R.string.settings_customization_font,
            SettingsTab.Customization to R.string.settings_customization_font_size,
            SettingsTab.Customization to R.string.settings_customization_music_section,
            SettingsTab.Customization to R.string.settings_customization_click_sound_section,
            SettingsTab.Customization to R.string.settings_customization_menu_sound_section,
            SettingsTab.Customization to R.string.settings_customization_touch_controls_style,
            SettingsTab.Customization to R.string.settings_customization_drawer_style,
            SettingsTab.Customization to R.string.settings_customization_touch_press_effect,
            SettingsTab.GameMenu to R.string.game_menu_edge_handle,
            SettingsTab.GameMenu to R.string.settings_game_menu_tabs_section,
            SettingsTab.GameMenu to R.string.settings_game_menu_layout_section,
            SettingsTab.Pro to R.string.settings_pro_title,
            SettingsTab.General to R.string.settings_keep_screen_on,
            SettingsTab.General to R.string.settings_emulation_both_orientations,
            SettingsTab.General to R.string.settings_respect_display_cutout,
            SettingsTab.General to R.string.settings_orientation_lock,
            SettingsTab.General to R.string.settings_back_button_exits_game,
            SettingsTab.General to R.string.settings_floating_quick_actions,
            SettingsTab.General to R.string.settings_confirm_save_load_actions,
            SettingsTab.General to R.string.settings_show_recent_games,
            SettingsTab.General to R.string.settings_show_home_search,
            SettingsTab.General to R.string.settings_prefer_english_game_titles,
            SettingsTab.General to R.string.settings_game_serial_editing,
            SettingsTab.Graphics to R.string.settings_renderer,
            SettingsTab.Graphics to R.string.settings_gpu_driver_manager_title,
            SettingsTab.Graphics to R.string.settings_upscale,
            SettingsTab.Graphics to R.string.settings_display_resolution,
            SettingsTab.Graphics to R.string.settings_aspect_ratio,
            SettingsTab.Graphics to R.string.settings_bilinear_filtering,
            SettingsTab.Graphics to R.string.settings_trilinear_filtering,
            SettingsTab.Graphics to R.string.settings_hw_download_mode,
            SettingsTab.Graphics to R.string.settings_blending_accuracy,
            SettingsTab.Graphics to R.string.settings_texture_preloading,
            SettingsTab.Graphics to R.string.settings_anisotropic_filtering,
            SettingsTab.Graphics to R.string.settings_retroarch_shaders,
            SettingsTab.Graphics to R.string.settings_shader_preset,
            SettingsTab.Graphics to R.string.settings_fxaa,
            SettingsTab.Graphics to R.string.settings_cas,
            SettingsTab.Graphics to R.string.settings_tv_shader,
            SettingsTab.Graphics to R.string.settings_hw_mipmapping,
            SettingsTab.Graphics to R.string.settings_hw_rov,
            SettingsTab.Audio to R.string.settings_audio_volume,
            SettingsTab.Audio to R.string.settings_audio_fast_forward_volume,
            SettingsTab.Audio to R.string.settings_audio_mute,
            SettingsTab.Audio to R.string.settings_audio_interpolation,
            SettingsTab.Audio to R.string.settings_audio_sync_mode,
            SettingsTab.Audio to R.string.settings_audio_buffer_size,
            SettingsTab.Audio to R.string.settings_audio_minimal_latency,
            SettingsTab.Audio to R.string.settings_audio_output_latency,
            SettingsTab.Fixes to R.string.settings_widescreen_patches,
            SettingsTab.Fixes to R.string.settings_no_interlacing_patches,
            SettingsTab.Fixes to R.string.settings_deinterlacing,
            SettingsTab.Fixes to R.string.settings_dithering,
            SettingsTab.Fixes to R.string.settings_anti_blur,
            SettingsTab.Controls to R.string.settings_overlay_scale,
            SettingsTab.Controls to R.string.settings_overlay_opacity,
            SettingsTab.Controls to R.string.settings_touchscreen_right_stick,
            SettingsTab.Controls to R.string.settings_touchscreen_right_stick_sensitivity,
            SettingsTab.Controls to R.string.settings_racing_mode,
            SettingsTab.Controls to R.string.settings_left_stick_sensitivity,
            SettingsTab.Controls to R.string.settings_right_stick_sensitivity,
            SettingsTab.Controls to R.string.settings_invert_left_stick,
            SettingsTab.Controls to R.string.settings_invert_left_stick_horizontal,
            SettingsTab.Controls to R.string.settings_invert_right_stick,
            SettingsTab.Controls to R.string.settings_invert_right_stick_horizontal,
            SettingsTab.Controls to R.string.settings_gamepad_mode,
            SettingsTab.Controls to R.string.settings_gamepad_external_player_one,
            SettingsTab.Controls to R.string.settings_gamepad_assignment_title,
            SettingsTab.Controls to R.string.settings_gamepad_hide_overlay,
            SettingsTab.Controls to R.string.settings_fast_control_response,
            SettingsTab.Controls to R.string.settings_auto_progressive_scan,
            SettingsTab.Controls to R.string.settings_touch_haptics,
            SettingsTab.Controls to R.string.settings_touch_haptics_preset,
            SettingsTab.Controls to R.string.settings_touch_haptics_strength,
            SettingsTab.Controls to R.string.settings_touch_haptics_test,
            SettingsTab.Controls to R.string.settings_gyro_mode,
            SettingsTab.Controls to R.string.settings_gyro_sensitivity,
            SettingsTab.Controls to R.string.settings_gyro_smoothing,
            SettingsTab.Controls to R.string.settings_gamepad_stick_deadzone,
            SettingsTab.Controls to R.string.settings_gamepad_left_stick_sensitivity,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_sensitivity,
            SettingsTab.Controls to R.string.settings_gamepad_left_stick_negative_deadzone,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_negative_deadzone,
            SettingsTab.Controls to R.string.settings_gamepad_left_stick_anti_deadzone,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_anti_deadzone,
            SettingsTab.Controls to R.string.settings_gamepad_left_stick_curve,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_curve,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_up_to_r2,
            SettingsTab.Controls to R.string.settings_gamepad_right_stick_down_to_l2,
            SettingsTab.Controls to R.string.settings_pad_vibration,
            SettingsTab.Controls to R.string.settings_pad_vibration_strength,
            SettingsTab.Controls to R.string.settings_pad_vibration_test,
            SettingsTab.Controls to R.string.settings_pad_vibration_fallback,
            SettingsTab.Controls to R.string.controls_remap_title,
            SettingsTab.Controls to R.string.controls_floating_left_stick,
            SettingsTab.Controls to R.string.controls_floating_right_stick,
            SettingsTab.Controls to R.string.controls_touch_stick_deadzone,
            SettingsTab.Controls to R.string.controls_touch_stick_response,
            SettingsTab.Controls to R.string.controls_touch_stick_snap8,
            SettingsTab.Controls to R.string.controls_overlay_auto_dim,
            SettingsTab.Controls to R.string.controls_hotkeys,
            SettingsTab.Controls to R.string.settings_keyboard_input,
            SettingsTab.Controls to R.string.settings_mouse_input,
            SettingsTab.Controls to R.string.settings_keyboard_mapping_title,
            SettingsTab.Controls to R.string.settings_mouse_mapping_title,
            SettingsTab.Controls to R.string.settings_mouse_aim_mode,
            SettingsTab.Controls to R.string.settings_mouse_sensitivity,
            SettingsTab.Controls to R.string.settings_mouse_capture,
            SettingsTab.Library to R.string.settings_bios_path,
            SettingsTab.Library to R.string.settings_bios_image,
            SettingsTab.Library to R.string.settings_game_path,
            SettingsTab.Library to R.string.emulator_data_location_title,
            SettingsTab.Library to R.string.settings_memory_cards_tab,
            SettingsTab.Library to R.string.settings_cover_art_style,
            SettingsTab.Library to R.string.settings_cover_download_url,
            SettingsTab.Library to R.string.settings_clear_cover_cache,
            SettingsTab.Library to R.string.settings_reset_custom_covers,
            SettingsTab.Arcade to R.string.namco_guide_title,
            SettingsTab.Arcade to R.string.settings_arcade_cover_download_url,
            SettingsTab.Library to R.string.settings_backup_export_title,
            SettingsTab.Library to R.string.settings_backup_restore_title,
            SettingsTab.Library to R.string.drive_title,
            SettingsTab.Emulation to R.string.settings_show_fps,
            SettingsTab.Emulation to R.string.settings_fps_overlay_mode,
            SettingsTab.Emulation to R.string.settings_fps_overlay_position,
            SettingsTab.Emulation to R.string.settings_fps_overlay_scale,
            SettingsTab.Emulation to R.string.settings_fps_overlay_metrics,
            SettingsTab.Emulation to R.string.settings_enable_ee_recompiler,
            SettingsTab.Emulation to R.string.settings_enable_iop_recompiler,
            SettingsTab.Emulation to R.string.settings_enable_vu0_recompiler,
            SettingsTab.Emulation to R.string.settings_enable_vu1_recompiler,
            SettingsTab.Emulation to R.string.settings_enable_fastmem,
            SettingsTab.Emulation to R.string.settings_game_fixes,
            SettingsTab.Emulation to R.string.settings_auto_gs_hw_fixes,
            SettingsTab.Emulation to R.string.settings_ee_timing_hack,
            SettingsTab.Emulation to R.string.settings_ee_fpu_round_mode,
            SettingsTab.Emulation to R.string.settings_vu0_round_mode,
            SettingsTab.Emulation to R.string.settings_vu1_round_mode,
            SettingsTab.Emulation to R.string.settings_ee_fpu_clamping,
            SettingsTab.Emulation to R.string.settings_vu0_clamping,
            SettingsTab.Emulation to R.string.settings_vu1_clamping,
            SettingsTab.Emulation to R.string.settings_frame_limiter,
            SettingsTab.Emulation to R.string.settings_vsync,
            SettingsTab.Emulation to R.string.settings_fast_forward_speed,
            SettingsTab.Emulation to R.string.settings_target_fps,
            SettingsTab.Emulation to R.string.settings_ntsc_framerate,
            SettingsTab.Emulation to R.string.settings_pal_framerate,
            SettingsTab.Emulation to R.string.settings_ee_cycle_rate,
            SettingsTab.Emulation to R.string.settings_ee_cycle_skip,
            SettingsTab.Emulation to R.string.settings_mtvu,
            SettingsTab.Emulation to R.string.settings_iop_thread,
            SettingsTab.Emulation to R.string.settings_vu_aot,
            SettingsTab.Emulation to R.string.settings_gs_back_thread,
            SettingsTab.Emulation to R.string.settings_fast_cdvd,
            SettingsTab.Emulation to R.string.settings_frame_skip,
            SettingsTab.Fixes to R.string.settings_cpu_sprite_render_size,
            SettingsTab.Fixes to R.string.settings_gpu_target_clut,
            SettingsTab.Fixes to R.string.settings_half_pixel_offset,
            SettingsTab.Fixes to R.string.settings_bilinear_upscale,
            SettingsTab.Network to R.string.settings_network_enable,
            SettingsTab.Network to R.string.settings_network_mode,
            SettingsTab.Network to R.string.settings_network_mode_local_host,
            SettingsTab.Network to R.string.settings_network_mode_local_join,
            SettingsTab.Network to R.string.settings_network_adapter,
            SettingsTab.Network to R.string.settings_network_dns1_mode,
            SettingsTab.Network to R.string.settings_network_dns2_mode,
            SettingsTab.Network to R.string.settings_network_intercept_dhcp,
            SettingsTab.Pro to R.string.settings_theme_pro,
            SettingsTab.DualScreen to R.string.settings_dual_screen_tab,
            SettingsTab.DualScreen to R.string.settings_companion_display_mode,
            SettingsTab.DualScreen to R.string.settings_companion_show_performance,
            SettingsTab.Updates to R.string.settings_updates_tab
        )
    }
}
