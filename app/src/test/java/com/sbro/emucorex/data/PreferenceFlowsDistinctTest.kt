package com.sbro.emucorex.data

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeoutOrNull
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.lang.reflect.Modifier
import java.util.Collections

/**
 * Plan A5: every write to the settings store re-reads every setting; a setting whose value did not
 * change must not reach its collectors again. Without that, one click in global settings woke
 * every collector in the game (each forwarding its value to the core or re-reading a profile).
 *
 * Collects every Flow the preferences expose, makes several writes to unrelated keys and checks
 * that no flow ever emits the same value twice in a row.
 */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [29])
class PreferenceFlowsDistinctTest {
    @Test
    fun noSettingReachesItsCollectorsAgainWhenAnotherSettingChanges() = runBlocking {
        val preferences = AppPreferences(RuntimeEnvironment.getApplication())
        val flows = AppPreferences::class.java.methods
            .filter { it.parameterCount == 0 && Flow::class.java.isAssignableFrom(it.returnType) }
            .filterNot { Modifier.isStatic(it.modifiers) }
            .associate { it.name.removePrefix("get") to (it.invoke(preferences) as Flow<*>) }
        assertTrue("expected the settings flows, found ${flows.size}", flows.size > 250)

        val seen = flows.keys.associateWith { Collections.synchronizedList(mutableListOf<Any?>()) }
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        try {
            flows.forEach { (name, flow) -> scope.launch { flow.collect { seen.getValue(name).add(it) } } }
            val started = withTimeoutOrNull(20_000) {
                while (seen.values.any { it.isEmpty() }) delay(20)
                true
            }
            val silent = seen.filterValues { it.isEmpty() }.keys
            assertTrue("these flows never emitted a first value: $silent", started == true)

            // Writes to keys the flows above mostly do not read.
            preferences.setLiveThemeBackgrounds(false)
            preferences.setEnableIopThread(false)
            preferences.setLiveThemeBackgrounds(true)
            preferences.setEnableIopThread(true)
            delay(1_500)

            val repeated = seen.mapNotNull { (name, values) ->
                val list = synchronized(values) { values.toList() }
                val twice = list.zipWithNext().count { (a, b) -> a == b }
                if (twice > 0) "$name (${list.size} emissions, $twice repeated)" else null
            }
            assertEquals("these flows re-emit an unchanged value on unrelated writes", emptyList<String>(), repeated)
        } finally {
            scope.cancel()
        }
    }
}
