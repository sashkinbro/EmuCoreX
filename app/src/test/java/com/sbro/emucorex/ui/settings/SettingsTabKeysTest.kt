package com.sbro.emucorex.ui.settings

import android.app.Application
import androidx.test.core.app.ApplicationProvider
import com.sbro.emucorex.core.AppUpdateRelease
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.network.InternetLinkState
import com.sbro.emucorex.network.InternetLinkStatus
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * Every settings tab is a lazy list keyed per row (plan step 10). Two items with one key crash
 * the list, and only when that tab opens with the options that put both rows on screen. Each
 * tab is built here with every switch of the settings state flipped in turn, plus the network
 * and update states that add rows, and every key must be unique.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class SettingsTabKeysTest {
    private val app: Application = ApplicationProvider.getApplicationContext()
    private val viewModel by lazy { SettingsViewModel(app) }

    /** The keys one tab puts in the list. */
    private fun keys(tab: SettingsTab, ui: SettingsUiState, link: InternetLinkState = InternetLinkState()): List<Any> {
        val env = settingsTestEnv(app, viewModel, ui, link)
        val scope = RecordingScope()
        SettingsListBuilder(scope, env).tab(tab)
        return scope.keys
    }

    private fun assertUnique(what: String, keys: List<Any>) {
        val repeated = keys.groupingBy { it }.eachCount().filterValues { it > 1 }.keys
        assertTrue("$what: keys used twice: $repeated", repeated.isEmpty())
    }

    /**
     * Every switch of the state: its own Boolean fields and those of the groups it holds
     * (dev9, gyro, ...). Each is flipped in place on a state only this test uses, then back.
     */
    private fun switches(state: SettingsUiState): List<Pair<String, () -> Unit>> {
        fun flipsOf(owner: Any, prefix: String) = owner.javaClass.declaredFields
            .filter { it.type == java.lang.Boolean.TYPE && !java.lang.reflect.Modifier.isStatic(it.modifiers) }
            .map { field ->
                field.isAccessible = true
                "$prefix${field.name}" to { field.setBoolean(owner, !field.getBoolean(owner)) }
            }
        val groups = SettingsUiState::class.java.declaredFields
            .filter { !java.lang.reflect.Modifier.isStatic(it.modifiers) && it.type.name.startsWith("com.sbro.") && !it.type.isEnum }
            .mapNotNull { field -> field.isAccessible = true; field.get(state)?.let { field.name to it } }
        return flipsOf(state, "") + groups.flatMap { (name, group) -> flipsOf(group, "$name.") }
    }

    @Test
    fun everyTabHasUniqueKeysWhateverSwitchIsOn() {
        val state = SettingsUiState(isLoaded = true)
        val switches = switches(state)
        assertTrue("found the settings switches (${switches.size})", switches.size > 80)
        assertTrue("the network group is covered", switches.any { it.first == "dev9.ethernetEnabled" })
        for (tab in SettingsTab.entries) {
            assertUnique("$tab default", keys(tab, state))
            for ((name, flip) in switches) {
                flip()
                try {
                    assertUnique("$tab with $name flipped", keys(tab, state))
                } finally {
                    flip()
                }
            }
        }
    }

    @Test
    fun networkTabHasUniqueKeysInEveryMode() {
        val base = SettingsUiState(isLoaded = true)
        val modes = listOf(
            AppPreferences.DEV9_LOCAL_LINK_OFF,
            AppPreferences.DEV9_LOCAL_LINK_HOST,
            AppPreferences.DEV9_LOCAL_LINK_JOIN
        )
        val links = InternetLinkStatus.entries.flatMap { status ->
            listOf(InternetLinkState(status = status), InternetLinkState(status = status, roomCode = "ABCD1234"))
        }
        for (mode in modes) for (dns in listOf(AppPreferences.DEV9_DNS_MODE_AUTO, AppPreferences.DEV9_DNS_MODE_MANUAL)) {
            val ui = base.copy(dev9 = base.dev9.copy(localLinkMode = mode, dns1Mode = dns, dns2Mode = dns))
            for (link in links) assertUnique("network $mode $dns $link", keys(SettingsTab.Network, ui, link))
        }
    }

    @Test
    fun networkTabShowsTheRowsOfTheChosenMode() {
        val base = SettingsUiState(isLoaded = true)
        val off = keys(SettingsTab.Network, base.copy(dev9 = base.dev9.copy(localLinkMode = AppPreferences.DEV9_LOCAL_LINK_OFF)))
        val join = keys(SettingsTab.Network, base.copy(dev9 = base.dev9.copy(localLinkMode = AppPreferences.DEV9_LOCAL_LINK_JOIN)))
        assertTrue(off.none { it.toString().endsWith("local-port") })
        assertTrue(join.any { it.toString().endsWith("local-host-address") })
        assertTrue(join.any { it.toString().endsWith("local-port") })
        val busy = keys(SettingsTab.Network, base, InternetLinkState(status = InternetLinkStatus.Connected))
        assertTrue(busy.any { it.toString().endsWith("internet-end") })
        assertTrue(busy.none { it.toString().endsWith("internet-create") })
    }

    @Test
    fun updatesTabListsEveryReleaseEvenWithRepeatedTags() {
        val release = AppUpdateRelease(
            tagName = "v1", name = "v1", body = "", publishedAt = "", htmlUrl = "",
            apkAssetName = null, apkDownloadUrl = null, apkSizeBytes = null
        )
        val ui = SettingsUiState(isLoaded = true).let {
            it.copy(appUpdate = it.appUpdate.copy(releaseHistory = listOf(release, release, release.copy(tagName = "v2"))))
        }
        val keys = keys(SettingsTab.Updates, ui)
        assertUnique("updates", keys)
        assertEquals(3, keys.count { it.toString().contains(":release:") })
    }
}
