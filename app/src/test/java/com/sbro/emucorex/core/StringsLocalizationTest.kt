package com.sbro.emucorex.core

import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class StringsLocalizationTest {
    private val requiredKeys = listOf(
        "settings_color_presets",
        "settings_help_color_presets",
        "color_preset_original",
        "color_preset_vivid",
        "color_preset_soft",
        "color_preset_cinema",
        "color_preset_bright",
        "hardware_warning_title",
        "hardware_warning_body",
        "hardware_warning_gpu",
        "hardware_warning_recommended",
        "hardware_warning_continue",
        "settings_iop_thread",
        "settings_iop_thread_desc",
        "settings_help_iop_thread",
        "settings_vu_aot",
        "settings_vu_aot_desc",
        "settings_help_vu_aot",
        "settings_keyboard_mouse_section",
        "settings_keyboard_input",
        "settings_keyboard_input_desc",
        "settings_keyboard_target_player",
        "settings_keyboard_mapping_title",
        "settings_keyboard_mapping_desc",
        "settings_mouse_input",
        "settings_mouse_input_desc",
        "settings_mouse_target_player",
        "settings_mouse_mapping_title",
        "settings_mouse_mapping_desc",
        "settings_keyboard_mapping_listening_title",
        "settings_keyboard_mapping_listening_desc",
        "settings_mouse_mapping_listening_title",
        "settings_mouse_mapping_listening_desc",
        "settings_keyboard_connected",
        "settings_mouse_connected",
        "settings_mouse_aim_mode",
        "settings_mouse_aim_off",
        "settings_mouse_aim_right_stick",
        "settings_mouse_aim_left_stick",
        "settings_mouse_aim_mode_desc",
        "settings_mouse_sensitivity",
        "settings_mouse_vertical_sensitivity",
        "settings_mouse_smoothing",
        "settings_mouse_deadzone",
        "settings_mouse_wheel_pulse",
        "settings_mouse_invert_x",
        "settings_mouse_invert_x_desc",
        "settings_mouse_invert_y",
        "settings_mouse_invert_y_desc",
        "settings_mouse_capture",
        "settings_mouse_capture_desc",
        "settings_fps_metric_iop",
        "settings_mouse_left_handed",
        "settings_mouse_left_handed_desc",
        "settings_mouse_wheel",
        "settings_mouse_wheel_off",
        "settings_mouse_wheel_dpad",
        "settings_mouse_wheel_triggers",
        "settings_mouse_wheel_left_stick",
        "settings_mouse_wheel_right_stick",
        "settings_mouse_wheel_shoulders",
        "settings_keyboard_mouse_mapping_reset_title",
        "settings_keyboard_mouse_mapping_reset_desc",
        "settings_keyboard_mouse_global_note",
        "settings_keyboard_mouse_game_desc",
        "settings_keyboard_mouse_use_global",
        "settings_keyboard_mouse_use_global_desc",
        "settings_keyboard_mouse_source_keyboard",
        "settings_keyboard_mouse_source_mouse",
        "bios_formats_label",
        "bios_archives_label",
        "onboarding_drive_title",
        "onboarding_drive_subtitle",
        "onboarding_drive_included",
        "onboarding_drive_excluded",
        "onboarding_drive_schedule",
        "onboarding_drive_note",
        "onboarding_account_title",
        "onboarding_account_subtitle",
        "onboarding_account_cloud",
        "onboarding_account_community",
        "onboarding_account_privacy",
        "onboarding_account_note",
        "emulation_shaders_tab",
        "emulation_shaders_title",
        "emulation_shaders_pack_title",
        "emulation_shaders_pack_hint",
        "emulation_shaders_pack_ready",
        "emulation_shaders_source_global",
        "emulation_shaders_source_game",
        "emulation_shaders_global_value",
        "emulation_shaders_help_scope",
        "emulation_shaders_picker_title",
        "emulation_shaders_search",
        "emulation_shaders_empty",
        "emulation_shaders_enable",
        "emulation_shaders_help_enable",
        "settings_game_menu_section_shaders",
        "nav_play_time",
        "play_time_title",
        "play_time_open_for_game",
        "play_time_duration_hours_minutes",
        "play_time_duration_minutes_seconds",
        "play_time_duration_seconds",
        "play_time_filter_game",
        "play_time_all_games",
        "play_time_total_time",
        "play_time_sessions",
        "play_time_games_played",
        "play_time_daily_chart",
        "play_time_games_chart",
        "play_time_recent_sessions",
        "play_time_no_sessions_title",
        "play_time_no_sessions_body",
        "play_time_no_game_sessions_body",
        "play_time_today",
        "play_time_source_profile",
        "play_time_source_device",
        "play_time_source_fallback",
        "play_time_device_sessions_note",
        "play_time_no_device_sessions"
    )

    @Test
    fun `required strings exist in every locale`() {
        val resDir = resolveResDir()
        val localeDirs = resDir
            .listFiles { file -> file.isDirectory && file.name.startsWith("values") }
            .orEmpty()
            .filter { dir -> File(dir, "strings.xml").isFile }
        assertTrue("Expected at least 18 locale string files", localeDirs.size >= 18)
        localeDirs.forEach { dir ->
            val content = File(dir, "strings.xml").readText()
            requiredKeys.forEach { key ->
                assertTrue("Missing $key in ${dir.name}/strings.xml", content.contains("name=\"$key\""))
            }
        }
    }

    @Test
    fun `shader format placeholders are preserved in every locale`() {
        val resDir = resolveResDir()
        val localeDirs = resDir
            .listFiles { file -> file.isDirectory && file.name.startsWith("values") }
            .orEmpty()
            .filter { dir -> File(dir, "strings.xml").isFile }
        val expectedPlaceholders = mapOf(
            "emulation_shaders_pack_ready" to "%1\$d",
            "emulation_shaders_global_value" to "%1\$s"
        )
        assertTrue("Expected at least 18 locale string files", localeDirs.size >= 18)
        localeDirs.forEach { dir ->
            val content = File(dir, "strings.xml").readText()
            expectedPlaceholders.forEach { (key, placeholder) ->
                val value = Regex(
                    "<string name=\"$key\">(.*?)</string>",
                    setOf(RegexOption.DOT_MATCHES_ALL)
                ).find(content)?.groupValues?.getOrNull(1)
                assertTrue("Missing $key in ${dir.name}/strings.xml", value != null)
                assertTrue(
                    "$key in ${dir.name}/strings.xml must keep the $placeholder placeholder",
                    value.orEmpty().contains(placeholder)
                )
            }
        }
    }

    private fun resolveResDir(): File {
        val candidates = listOf(
            File("src/main/res"),
            File("app/src/main/res"),
            File(System.getProperty("user.dir").orEmpty(), "src/main/res"),
            File(System.getProperty("user.dir").orEmpty(), "app/src/main/res")
        )
        return candidates.firstOrNull { it.isDirectory }
            ?: error("Could not locate the Android res directory")
    }
}
