package com.sbro.emucorex.core

import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import android.view.InputDevice
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import androidx.test.runner.lifecycle.ActivityLifecycleMonitorRegistry
import androidx.test.runner.lifecycle.Stage
import com.sbro.emucorex.data.InputRemapProfile
import com.sbro.emucorex.data.PadKeys
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import java.io.FileOutputStream
import java.util.Collections

/**
 * Connects a pad made with Android's `uinput` command in each mode real pads can be switched to, works
 * all of its controls and compares what the game would get. Opt-in: pass -e virtualPads true, with no
 * game running and the default controller mapping.
 */
@RunWith(AndroidJUnit4::class)
class GamepadModesDeviceTest {
    /** [buttons] and the axes are the kernel's codes; [l2Key] is null if the triggers send no key. */
    private class Mode(
        val buttons: Map<Int, Int>, val rightX: Int, val rightY: Int, val l2: Int?, val r2: Int?, val l2Key: Int?, val r2Key: Int?
    )

    private data class Sent(val key: Int, val range: Int, val pressed: Boolean)

    private val sent = Collections.synchronizedList(ArrayList<Sent>())
    private var previousSink: InputRemapper.Sink? = null
    private var previousProfile = InputRemapProfile()
    private val instrumentation = InstrumentationRegistry.getInstrumentation()

    @Before
    fun openTheApp() {
        assumeTrue(InstrumentationRegistry.getArguments().getString("virtualPads") == "true" && Build.VERSION.SDK_INT >= 31)
        val context = ApplicationProvider.getApplicationContext<Context>()
        context.startActivity(Intent().setClassName(context.packageName, "com.sbro.emucorex.MainActivity").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        SystemClock.sleep(3_000)
        instrumentation.runOnMainSync {
            assertTrue("Run without a game", !NativeApp.hasValidVm())
            previousSink = InputRemapper.sink
            previousProfile = InputRemapper.activeProfile
            InputRemapper.sink = InputRemapper.Sink { _, key, range, pressed, _ -> sent += Sent(key, range, pressed) }
            // Any profile but the default one hands every input over to the sink.
            InputRemapper.setProfile(InputRemapProfile(walkPercent = 51))
            GamepadManager.setEmulationInputEnabled(true)
            // Android joins the moves of one frame, and these come quicker than a finger's.
            ActivityLifecycleMonitorRegistry.getInstance().getActivitiesInStage(Stage.RESUMED).single()
                .window.decorView.requestUnbufferedDispatch(InputDevice.SOURCE_CLASS_JOYSTICK)
        }
    }

    @After
    fun restore() = instrumentation.runOnMainSync {
        previousSink?.let {
            GamepadManager.setEmulationInputEnabled(false)
            InputRemapper.setProfile(previousProfile)
            InputRemapper.sink = it
        }
    }

    @Test
    fun xinput() = check(
        1, Mode(
            mapOf(304 to PadKeys.CROSS, 305 to PadKeys.CIRCLE, 307 to PadKeys.SQUARE, 308 to PadKeys.TRIANGLE, 310 to PadKeys.L1, 311 to PadKeys.R1,
                314 to PadKeys.SELECT, 315 to PadKeys.START, 317 to PadKeys.L3, 318 to PadKeys.R3),
            rightX = 3, rightY = 4, l2 = 2, r2 = 5, l2Key = null, r2Key = null
        )
    )

    @Test
    fun ps4() = check(2, Mode(playStation, rightX = 2, rightY = 5, l2 = 3, r2 = 4, l2Key = 310, r2Key = 311), spare = listOf(316, 317))

    @Test
    fun directInput() = check(3, Mode(playStation, rightX = 2, rightY = 5, l2 = null, r2 = null, l2Key = 310, r2Key = 311))

    @Test
    fun xboxOverPlainHid() = check(
        4, Mode(
            mapOf(304 to PadKeys.CROSS, 305 to PadKeys.CIRCLE, 306 to PadKeys.SQUARE, 307 to PadKeys.TRIANGLE, 308 to PadKeys.L1, 309 to PadKeys.R1,
                310 to PadKeys.SELECT, 311 to PadKeys.START, 312 to PadKeys.L3, 313 to PadKeys.R3),
            rightX = 3, rightY = 4, l2 = 2, r2 = 5, l2Key = null, r2Key = null
        )
    )

    @Test
    fun numbered() = check(
        5, Mode(
            mapOf(288 to PadKeys.CROSS, 289 to PadKeys.CIRCLE, 290 to PadKeys.SQUARE, 291 to PadKeys.TRIANGLE, 292 to PadKeys.L1, 293 to PadKeys.R1,
                296 to PadKeys.SELECT, 297 to PadKeys.START, 298 to PadKeys.L3, 299 to PadKeys.R3),
            rightX = 2, rightY = 5, l2 = null, r2 = null, l2Key = 294, r2Key = 295
        )
    )

    @Test
    fun android() = check(
        6, Mode(
            mapOf(304 to PadKeys.CROSS, 305 to PadKeys.CIRCLE, 307 to PadKeys.SQUARE, 308 to PadKeys.TRIANGLE, 310 to PadKeys.L1, 311 to PadKeys.R1,
                314 to PadKeys.SELECT, 315 to PadKeys.START, 317 to PadKeys.L3, 318 to PadKeys.R3),
            rightX = 2, rightY = 5, l2 = 10, r2 = 9, l2Key = 312, r2Key = 313
        ), spare = listOf(306, 309, 316)
    )

    /** Triggers and the d-pad that are only axes still work with Select, once a pull, and the game gets nothing of it. */
    @Test
    fun hotkeysOnAxes() {
        val fired = Collections.synchronizedList(ArrayList<String>())
        val scope = CoroutineScope(Dispatchers.Unconfined)
        scope.launch { GamepadManager.gamepadShortcutActions.collect { fired += it.actionId } }
        instrumentation.runOnMainSync { GamepadManager.setHotkeys(true, mapOf("test_l2" to PadKeys.L2, "test_up" to PadKeys.UP)) }
        Pad("EmuCoreX hotkeys", 7, listOf(304, 305, 307, 308, 310, 311, 314, 315, 317, 318), listOf(0, 1, 2, 3, 4, 5), setOf(0, 1, 3, 4)).use { pad ->
            pad.set(KEY to (314 to 1))
            repeat(2) {
                for (value in listOf(60, 150, 255, 120, 40, 0)) pad.set(ABS to (2 to value))
                pad.set(ABS to (17 to -1)); pad.set(ABS to (17 to 0))
            }
            assertEquals(listOf("test_l2", "test_up", "test_l2", "test_up"), fired.toList())
            pad.set(KEY to (314 to 0))
            assertEquals(setOf(PadKeys.SELECT), take().map { it.key }.toSet())
            // Without Select they are themselves again.
            pad.set(ABS to (2 to 255)); pad.set(ABS to (2 to 0)); pad.set(ABS to (17 to -1)); pad.set(ABS to (17 to 0))
            assertEquals(
                listOf(Sent(PadKeys.L2, 255, true), Sent(PadKeys.L2, 0, false), Sent(PadKeys.UP, 0, true), Sent(PadKeys.UP, 0, false)), take()
            )
            // Select pressed in the middle of a pull does not turn the pull into a hotkey.
            pad.set(ABS to (2 to 255)); pad.set(KEY to (314 to 1)); pad.set(ABS to (2 to 200)); pad.set(KEY to (314 to 0)); pad.set(ABS to (2 to 0))
            assertEquals(
                listOf(Sent(PadKeys.L2, 255, true), Sent(PadKeys.SELECT, 0, true), Sent(PadKeys.L2, 200, true), Sent(PadKeys.SELECT, 0, false),
                    Sent(PadKeys.L2, 0, false)), take()
            )
        }
        assertEquals(4, fired.size)
        instrumentation.runOnMainSync { GamepadManager.setHotkeys(false, emptyMap()) }
        scope.cancel()
    }

    private val playStation
        get() = mapOf(304 to PadKeys.SQUARE, 305 to PadKeys.CROSS, 306 to PadKeys.CIRCLE, 307 to PadKeys.TRIANGLE, 308 to PadKeys.L1,
            309 to PadKeys.R1, 312 to PadKeys.SELECT, 313 to PadKeys.START, 314 to PadKeys.L3, 315 to PadKeys.R3)

    private fun check(number: Int, mode: Mode, spare: List<Int> = emptyList()) {
        val name = "EmuCoreX mode $number"
        val keys = mode.buttons.keys + listOfNotNull(mode.l2Key, mode.r2Key) + spare
        val axes = listOfNotNull(0, 1, mode.rightX, mode.rightY, mode.l2, mode.r2)
        Pad(name, number, keys, axes, axes.filter { it != mode.l2 && it != mode.r2 }.toSet()).use { pad ->
            for ((code, key) in mode.buttons) {
                pad.set(KEY to (code to 1)); pad.set(KEY to (code to 0))
                // Start is told apart from a hold, so it reaches the game when it is let go.
                assertEquals("button $code", listOf(Sent(key, 0, true), Sent(key, 0, false)), take(if (key == PadKeys.START) 300 else 60))
            }
            for ((axis, value, key) in listOf(Triple(17, -1, PadKeys.UP), Triple(17, 1, PadKeys.DOWN), Triple(16, -1, PadKeys.LEFT), Triple(16, 1, PadKeys.RIGHT))) {
                pad.set(ABS to (axis to value)); pad.set(ABS to (axis to 0))
                assertEquals("d-pad $axis $value", listOf(Sent(key, 0, true), Sent(key, 0, false)), take())
            }
            for ((axis, key, trigger) in listOf(Triple(mode.l2, mode.l2Key, PadKeys.L2), Triple(mode.r2, mode.r2Key, PadKeys.R2))) {
                repeat(2) { time -> checkTrigger(pad, axis, key, trigger, "trigger $trigger, pull $time") }
            }
            checkStick(pad, 0, 1, PadKeys.LEFT_STICK)
            checkStick(pad, mode.rightX, mode.rightY, PadKeys.RIGHT_STICK)
            checkTogether(pad, mode)
        }
        assertEquals("nothing after the pad is gone", emptyList<Sent>(), take(400).filter { it.pressed })
    }

    /** Its key goes up well before the trigger does; that is still one press. */
    private fun checkTrigger(pad: Pad, axis: Int?, key: Int?, trigger: Int, name: String) {
        fun step(value: Int, down: Int? = null) {
            val events = listOfNotNull(if (down != null && key != null) KEY to (key to down) else null, axis?.let { ABS to (it to value) })
            if (events.isNotEmpty()) pad.set(*events.toTypedArray())
        }
        step(60); step(130, down = 1); step(255); step(140); step(90, down = 0); step(40); step(0)
        val got = take()
        assertEquals("$name: $got", setOf(trigger), got.map { it.key }.toSet())
        assertEquals("$name is one press: $got", 1, got.map { it.pressed }.zipWithNext().count { (a, b) -> a && !b })
        assertTrue("$name: $got", got.first().pressed && !got.last().pressed)
        if (axis != null) assertEquals("$name: $got", 255, got.maxOf { it.range })
    }

    private fun checkStick(pad: Pad, x: Int, y: Int, directions: List<Int>) {
        val (up, right, down, left) = directions
        for ((axis, value, key) in listOf(Triple(y, 0, up), Triple(x, 255, right), Triple(y, 255, down), Triple(x, 0, left))) {
            pad.set(ABS to (axis to value)); val pushed = take().filter { it.pressed }
            pad.set(ABS to (axis to 128)); val released = take()
            assertEquals("stick axis $axis to $value: $pushed", setOf(key), pushed.map { it.key }.toSet())
            assertTrue("stick axis $axis: $released", released.any { it.key == key && !it.pressed } && released.none { it.pressed })
        }
    }

    /** Everything held at once: each control changes only what is its own. */
    private fun checkTogether(pad: Pad, mode: Mode) {
        val cross = mode.buttons.entries.first { it.value == PadKeys.CROSS }.key
        pad.set(ABS to (0 to 255)); pad.set(KEY to (cross to 1))
        mode.l2?.let { pad.set(ABS to (it to 255)) } ?: pad.set(KEY to (mode.l2Key!! to 1))
        assertEquals(setOf(PadKeys.LEFT_STICK_RIGHT, PadKeys.CROSS, PadKeys.L2), take().filter { it.pressed }.map { it.key }.toSet())
        for (value in listOf(0, 60, 200, 255, 128)) pad.set(ABS to (mode.rightX to value))
        val got = take()
        assertTrue("only the right stick: $got", got.isNotEmpty() && got.all { it.key in PadKeys.RIGHT_STICK })
        pad.set(KEY to (cross to 0))
        assertEquals(listOf(Sent(PadKeys.CROSS, 0, false)), take())
        pad.set(ABS to (0 to 128))
        assertTrue(take().all { it.key in PadKeys.LEFT_STICK && !it.pressed })
        mode.l2?.let { pad.set(ABS to (it to 0)) } ?: pad.set(KEY to (mode.l2Key!! to 0))
        assertEquals(listOf(Sent(PadKeys.L2, 0, false)), take())
    }

    private fun take(waitMs: Long = 60): List<Sent> {
        SystemClock.sleep(waitMs)
        instrumentation.runOnMainSync { }
        return synchronized(sent) { sent.toList().also { sent.clear() } }
    }

    private inner class Pad(name: String, number: Int, keys: Collection<Int>, axes: List<Int>, sticks: Set<Int>) : AutoCloseable {
        private val pipes: Array<ParcelFileDescriptor> = instrumentation.uiAutomation.executeShellCommandRw("uinput -")
        private val input = FileOutputStream(pipes[1].fileDescriptor)

        init {
            fun axis(code: Int, value: Int, min: Int, max: Int) =
                """{"code":$code,"info":{"value":$value,"minimum":$min,"maximum":$max,"fuzz":0,"flat":0,"resolution":0}}"""
            val info = axes.map { axis(it, if (it in sticks) 128 else 0, 0, 255) } + listOf(16, 17).map { axis(it, 0, -1, 1) }
            write(
                """{"id":1,"command":"register","name":"$name","vid":7545,"pid":${256 + number},"bus":"usb","configuration":[""" +
                    """{"type":100,"data":[1,3]},{"type":101,"data":$keys},{"type":103,"data":${axes + listOf(16, 17)}}],"abs_info":$info}"""
            )
            val deadline = SystemClock.elapsedRealtime() + 5_000
            while (InputDevice.getDeviceIds().none { InputDevice.getDevice(it)?.name == name }) {
                assertTrue("$name did not connect", SystemClock.elapsedRealtime() < deadline)
                SystemClock.sleep(50)
            }
            take(500)
        }

        fun set(vararg events: Pair<Int, Pair<Int, Int>>) {
            write("""{"id":1,"command":"inject","events":${events.flatMap { (type, e) -> listOf(type, e.first, e.second) } + listOf(0, 0, 0)}}""")
            SystemClock.sleep(25)
        }

        private fun write(command: String) {
            input.write((command + "\n").toByteArray())
            input.flush()
        }

        override fun close() {
            input.close()
            pipes.forEach { runCatching { it.close() } }
        }
    }

    private companion object {
        const val KEY = 1
        const val ABS = 3
    }
}
