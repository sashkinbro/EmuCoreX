package com.sbro.emucorex.ui.common

import android.graphics.Bitmap
import android.view.KeyEvent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.focusable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.CutCornerShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshots.Snapshot
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.click
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.core.TvUiEnvironment
import com.sbro.emucorex.ui.theme.style.Button
import com.sbro.emucorex.ui.theme.style.DropdownMenuItem
import com.sbro.emucorex.ui.theme.style.FilterChip
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.Switch
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import kotlin.math.abs

/**
 * The gamepad focus is the control's own frame: it lies on the control's shape, inside what the
 * control draws, and never around it like a box put on top.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h640dp-mdpi")
class FocusFrameTest {
    @get:Rule val compose = createComposeRule()

    private val target = FocusRequester()
    private val elsewhere = FocusRequester()
    private lateinit var inputMode: InputModeManager
    private var compositions = 0
    private val page = Color(0xFF101010)

    @Suppress("UNCHECKED_CAST")
    private fun gamepads(count: Int) {
        val field = GamepadManager::class.java.getDeclaredField("_connectedGamepadCountState").apply { isAccessible = true }
        (field.get(GamepadManager) as MutableStateFlow<Int>).value = count
    }

    @After fun noGamepads() = gamepads(0)

    private fun show(tv: Boolean = false, control: @Composable (Modifier) -> Unit) {
        compose.setContent {
            inputMode = LocalInputModeManager.current
            MaterialTheme(darkColorScheme(primary = Color.Cyan, surface = page)) {
                CompositionLocalProvider(LocalTvUiEnvironment provides TvUiEnvironment(enabled = tv)) {
                    SideEffect { compositions++ }
                    Box(Modifier.focusRequester(elsewhere).focusable().size(1.dp))
                    Box(Modifier.testTag("area").background(page).padding(30.dp)) {
                        control(Modifier.focusRequester(target))
                    }
                }
            }
        }
    }

    private fun shot(): Bitmap {
        compose.mainClock.advanceTimeBy(1000)
        compose.waitForIdle()
        return compose.onNodeWithTag("area").captureToImage().asAndroidBitmap()
    }

    private fun focus() {
        compose.runOnIdle {
            inputMode.requestInputMode(InputMode.Keyboard)
            target.requestFocus()
        }
    }

    private fun near(a: Int, b: Int, by: Int = 6) =
        intArrayOf(0, 8, 16).all { abs(((a shr it) and 0xFF) - ((b shr it) and 0xFF)) <= by }

    /** Focuses [control] and checks that only its own pixels changed and its edge lit up. */
    private fun assertFrameOnShape(name: String, control: @Composable (Modifier) -> Unit) {
        gamepads(1)
        show(control = control)
        val idle = shot()
        focus()
        val focused = shot()
        val corner = idle.getPixel(1, 1)
        var lit = 0
        val shape = BooleanArray(idle.width * idle.height) { !near(idle.getPixel(it % idle.width, it / idle.width), corner, 0) }
        for (y in 0 until idle.height) for (x in 0 until idle.width) {
            if (near(idle.getPixel(x, y), focused.getPixel(x, y))) continue
            lit++
            // The edge's antialiased pixels may be too faint to count as part of the control.
            val own = (-1..1).any { dy -> (-1..1).any { dx -> shape.getOrElse((y + dy) * idle.width + x + dx) { false } } }
            assertTrue("$name: the focus drew outside the control at $x,$y", own)
        }
        assertTrue("$name: the focus shows ($lit px)", lit > 60)
    }

    @Test fun surfaceKeepsItsRoundedShape() = surface("rounded", RoundedCornerShape(16.dp))
    @Test fun surfaceKeepsItsCutShape() = surface("cut", CutCornerShape(14.dp))

    /** Lower than the 48 dp touch area: the frame must not grow to it. */
    private fun surface(name: String, shape: Shape) = assertFrameOnShape(name) {
        Surface(onClick = {}, modifier = it, shape = shape, color = Color(0xFF404040)) { Box(Modifier.size(90.dp, 34.dp)) }
    }

    @Test fun chip() = assertFrameOnShape("chip") {
        FilterChip(selected = true, onClick = {}, label = { Text("Chip") }, modifier = it)
    }

    @Test fun button() = assertFrameOnShape("button") { Button(onClick = {}, modifier = it) { Text("Button") } }

    @Test fun outlinedButton() = assertFrameOnShape("outlined") {
        OutlinedButton(onClick = {}, modifier = it.background(Color(0xFF303030), CircleShape)) { Text("Button") }
    }

    @Test fun switch() = assertFrameOnShape("switch") { Switch(checked = true, onCheckedChange = {}, modifier = it) }

    @Test fun handMadeCard() = assertFrameOnShape("card") {
        Box(
            it.focusFrame(CutCornerShape(12.dp)).background(Color(0xFF404040), CutCornerShape(12.dp))
                .clickable(interactionSource = null, indication = null) {}.size(90.dp, 40.dp)
        )
    }

    /** These have no body until focused: the frame is a 40 dp circle and a button-high pill. */
    @Test
    fun iconButtonIsACircleOfItsOwnSize() {
        gamepads(1)
        show { IconButton(onClick = {}, modifier = it) {} }
        val idle = shot()
        focus()
        val focused = shot()
        val xs = (0 until idle.width).filter { x -> (0 until idle.height).any { !near(idle.getPixel(x, it), focused.getPixel(x, it), 20) } }
        assertEquals(40, xs.last() - xs.first() + 1)
    }

    @Test
    fun textButtonIsAsHighAsAButton() {
        gamepads(1)
        show { TextButton(onClick = {}, modifier = it) { Text("OK") } }
        val idle = shot()
        focus()
        val focused = shot()
        val ys = (0 until idle.height).filter { y -> (0 until idle.width).any { !near(idle.getPixel(it, y), focused.getPixel(it, y), 20) } }
        assertEquals(40, ys.last() - ys.first() + 1)
    }

    /** A game box on a see-through picture: the frame hugs the box, not the picture's bounds. */
    @Test
    fun silhouetteFollowsThePicture() {
        gamepads(1)
        show {
            Box(it.focusSilhouette().clickable(interactionSource = null, indication = null) {}.size(80.dp)) {
                Box(Modifier.padding(20.dp).size(40.dp).background(Color.Red, CircleShape))
            }
        }
        val idle = shot()
        focus()
        val focused = shot()
        assertEquals("the picture's corner stays empty", idle.getPixel(31, 31), focused.getPixel(31, 31))
        assertEquals("the box itself is unchanged", idle.getPixel(70, 70), focused.getPixel(70, 70))
        val row = (0 until idle.width).filter { x -> !near(idle.getPixel(x, 70), focused.getPixel(x, 70), 40) }
        assertTrue("$row", row.first() in 47..49 && row.last() in 90..92)
    }

    @Test
    fun textLightsUpItself() {
        gamepads(1)
        show { Text("Title", it.focusText().clickable(interactionSource = null, indication = null) {}, color = Color.White) }
        val idle = shot()
        focus()
        val focused = shot()
        val changed = ArrayList<Int>()
        for (y in 0 until idle.height) for (x in 0 until idle.width) if (!near(idle.getPixel(x, y), focused.getPixel(x, y))) {
            assertTrue("only the letters change", !near(idle.getPixel(x, y), idle.getPixel(1, 1), 0))
            changed += focused.getPixel(x, y)
        }
        assertTrue(changed.any { near(it, 0x00FFFF, 10) })
    }

    /** The track gets the frame, and nothing is drawn beside the slider's own parts. */
    @Test
    fun sliderLightsItsTrackAndThumb() {
        gamepads(1)
        show { SyncedSlider(value = 0.2f, onValueChange = {}, modifier = it.size(200.dp, 48.dp)) }
        val idle = shot()
        focus()
        val focused = shot()
        val ys = (0 until idle.height).filter { !near(idle.getPixel(200, it), focused.getPixel(200, it), 20) }
        assertEquals("two lines, 2 dp each, over the 16 dp track", 4, ys.size)
        assertEquals(16, ys.last() - ys.first() + 1)
    }

    @Test
    fun menuItem() = assertFrameOnShape("menu item") {
        DropdownMenuItem(text = { Text("Item") }, onClick = {}, modifier = it.background(Color(0xFF303030)).size(120.dp, 48.dp))
    }

    /** A gamepad can't type, so its stick goes over a text field and never gets lost in it. */
    @Test
    fun gamepadStepsOverATextField() {
        gamepads(1)
        val below = FocusRequester()
        var focusedName = ""
        compose.setContent {
            inputMode = LocalInputModeManager.current
            ProvideGamepadUiNavigation()
            Column {
                Box(Modifier.focusRequester(target).onFocusChanged { if (it.isFocused) focusedName = "above" }.clickable {}.size(60.dp))
                BasicTextField("text", {}, Modifier.onFocusChanged { if (it.isFocused) focusedName = "field" })
                Box(Modifier.focusRequester(below).onFocusChanged { if (it.isFocused) focusedName = "below" }.clickable {}.size(60.dp))
            }
        }
        focus()
        compose.runOnIdle { assertEquals("above", focusedName); press(KeyEvent.KEYCODE_DPAD_DOWN) }
        compose.runOnIdle { assertEquals("below", focusedName); press(KeyEvent.KEYCODE_DPAD_UP) }
        compose.runOnIdle { assertEquals("above", focusedName) }
    }

    /** After a touch the first press shows where the gamepad is; it doesn't move on from there yet. */
    @Test
    fun firstPressAfterATouchStartsAtTheCurrentItem() {
        gamepads(1)
        var focusedName = ""
        var panelOpen by mutableStateOf(false)
        compose.setContent {
            inputMode = LocalInputModeManager.current
            ProvideGamepadUiNavigation()
            Column {
                for (name in listOf("page 1", "page 2")) {
                    Box(Modifier.onFocusChanged { if (it.isFocused) focusedName = name }.clickable {}.size(60.dp))
                }
                if (panelOpen) {
                    ProvideGamepadFirstFocus(target)
                    for (name in listOf("item 1", "current item", "item 3")) {
                        Box(
                            Modifier.then(if (name == "current item") Modifier.focusRequester(target) else Modifier)
                                .onFocusChanged { if (it.isFocused) focusedName = name }.clickable {}.size(60.dp)
                        )
                    }
                }
            }
        }
        compose.runOnIdle { panelOpen = true }
        compose.runOnIdle { inputMode.requestInputMode(InputMode.Touch) }
        assertEquals(InputMode.Touch, compose.runOnIdle { inputMode.inputMode })
        compose.runOnIdle { press(KeyEvent.KEYCODE_DPAD_DOWN) }
        compose.runOnIdle { assertEquals("current item", focusedName); press(KeyEvent.KEYCODE_DPAD_DOWN) }
        compose.runOnIdle { assertEquals("item 3", focusedName) }
    }

    /** Left and right belong to the slider while it has the focus, even with something beside it. */
    @Test
    fun gamepadChangesTheFocusedSlider() {
        gamepads(1)
        var value by mutableFloatStateOf(50f)
        val saved = ArrayList<Float>()
        var besideFocused = false
        compose.setContent {
            inputMode = LocalInputModeManager.current
            ProvideGamepadUiNavigation()
            Column {
                Row {
                    SyncedSlider(
                        value = value, onValueChange = { value = it }, onValueChangeFinished = { saved += value },
                        valueRange = 0f..100f, steps = 9, modifier = Modifier.focusRequester(target).size(200.dp, 48.dp)
                    )
                    Box(Modifier.onFocusChanged { besideFocused = it.isFocused }.focusRequester(elsewhere).clickable {}.size(60.dp))
                }
            }
        }
        focus()
        compose.runOnIdle { press(KeyEvent.KEYCODE_DPAD_RIGHT) }
        compose.runOnIdle { press(KeyEvent.KEYCODE_DPAD_RIGHT) }
        compose.runOnIdle { press(KeyEvent.KEYCODE_DPAD_LEFT) }
        compose.runOnIdle {
            assertEquals(listOf(60f, 70f, 60f), saved)
            assertFalse(besideFocused)
            repeat(9) { press(KeyEvent.KEYCODE_DPAD_RIGHT); Snapshot.sendApplyNotifications() }
        }
        compose.runOnIdle { assertTrue("$value", value <= 100f); elsewhere.requestFocus() }
        compose.runOnIdle { saved.clear(); press(KeyEvent.KEYCODE_DPAD_LEFT) }
        compose.runOnIdle { assertEquals("the slider is left alone without the focus", emptyList<Float>(), saved) }
    }

    /** A selected card is outlined in the accent color as it is; the focus on it must still be seen. */
    @Test
    fun theFrameStandsOutOnASelectedCard() {
        gamepads(1)
        val selected = BorderStroke(2.dp, Color.Cyan)
        var shared by mutableStateOf(true)
        show {
            if (shared) Surface(onClick = {}, modifier = it, border = selected) { Box(Modifier.size(90.dp, 60.dp)) }
            else Surface(modifier = it.focusFrame(RoundedCornerShape(0.dp), outlined = true).clickable {}, border = selected) { Box(Modifier.size(90.dp, 60.dp)) }
        }
        for (kind in listOf(true, false)) {
            compose.runOnIdle { shared = kind }
            val before = shot()
            focus()
            val after = shot()
            assertFalse("shared=$kind", near(before.getPixel(before.width / 2, 31), after.getPixel(after.width / 2, 31), by = 60))
            compose.runOnIdle { elsewhere.requestFocus() }
        }
    }

    /** The dimmed area around a menu shows nothing, so the gamepad never stops there; a tap still closes the menu. */
    @Test
    fun gamepadNeverStopsAtTheDimmedArea() {
        gamepads(1)
        var focusedName = ""
        var closed = 0
        compose.setContent {
            inputMode = LocalInputModeManager.current
            ProvideGamepadUiNavigation()
            Box(Modifier.size(300.dp)) {
                Box(Modifier.testTag("around").matchParentSize().onFocusChanged { if (it.isFocused) focusedName = "around" }.clickableBackdrop { closed++ })
                Column(Modifier.padding(100.dp)) {
                    for (name in listOf("item 1", "item 2")) {
                        Box(
                            Modifier.then(if (name == "item 1") Modifier.focusRequester(target) else Modifier)
                                .onFocusChanged { if (it.isFocused) focusedName = name }.clickable {}.size(40.dp)
                        )
                    }
                }
            }
            // A dialog's dimmed area holds its card instead of lying behind it.
            Box(Modifier.size(200.dp).clickableBackdrop {}.padding(50.dp)) {
                Box(Modifier.focusRequester(elsewhere).onFocusChanged { if (it.isFocused) focusedName = "card" }.clickable {}.size(40.dp))
            }
        }
        // Nothing has the focus yet: the first press gives it to the first thing one can see.
        compose.runOnIdle { inputMode.requestInputMode(InputMode.Keyboard); press(KeyEvent.KEYCODE_DPAD_DOWN) }
        compose.runOnIdle { assertEquals("item 1", focusedName) }
        for (key in listOf(KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_UP)) {
            compose.runOnIdle { press(key) }
            compose.runOnIdle { assertEquals("item 1", focusedName) }
        }
        compose.runOnIdle { press(KeyEvent.KEYCODE_DPAD_DOWN) }
        compose.runOnIdle { assertEquals("item 2", focusedName); elsewhere.requestFocus() }
        compose.runOnIdle { assertEquals("card", focusedName) }
        compose.onNodeWithTag("around").performTouchInput { click(Offset(250f, 250f)) }
        compose.runOnIdle { assertEquals(1, closed) }
    }

    private fun press(key: Int) = GamepadUiInputRouter.handleKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, key))

    /** A cyan frame on a cyan button would not be seen. */
    @Test
    fun theFrameStandsOutOnAnAccentColoredButton() {
        gamepads(1)
        show { Surface(onClick = {}, modifier = it, color = Color.Cyan, contentColor = Color.Black) { Box(Modifier.size(90.dp, 60.dp)) } }
        focus()
        val edge = shot().getPixel(31, 60)
        assertTrue(Integer.toHexString(edge), contrastRatio(Color(edge), Color.Cyan) > 5f)
    }

    @Test
    fun theFrameFollowsTheGamepad() {
        gamepads(1)
        show { Surface(onClick = {}, modifier = it, border = BorderStroke(1.dp, Color.Gray)) { Box(Modifier.size(90.dp, 60.dp)) } }
        val idle = shot().getPixel(30, 60)
        focus()
        val lit = shot().getPixel(30, 60)
        assertTrue(!near(idle, lit))
        gamepads(0)
        assertEquals(idle, shot().getPixel(30, 60))
        gamepads(1)
        assertEquals(lit, shot().getPixel(30, 60))
        compose.runOnIdle { elsewhere.requestFocus() }
        assertEquals(idle, shot().getPixel(30, 60))
    }

    @Test
    fun handMadeCardFollowsTheGamepadToo() {
        gamepads(1)
        show { Box(it.focusFrame(CircleShape).clickable(interactionSource = null, indication = null) {}.size(60.dp)) }
        val idle = shot()
        focus()
        val lit = shot()
        assertTrue(!idle.sameAs(lit))
        gamepads(0)
        assertTrue(idle.sameAs(shot()))
        gamepads(1)
        assertTrue(lit.sameAs(shot()))
        compose.runOnIdle { elsewhere.requestFocus() }
        assertTrue(idle.sameAs(shot()))
    }

    @Test
    fun theTvInterfaceShowsItWithNothingConnected() {
        show(tv = true) { Box(it.focusFrame(CircleShape).clickable(interactionSource = null, indication = null) {}.size(60.dp)) }
        val idle = shot()
        focus()
        assertTrue(!idle.sameAs(shot()))
    }

    @Test
    fun movingTheFocusDoesNotRecomposeTheScreen() {
        gamepads(1)
        show { Surface(onClick = {}, modifier = it) { Box(Modifier.size(90.dp, 60.dp)) } }
        shot()
        val before = compositions
        focus()
        shot()
        compose.runOnIdle { elsewhere.requestFocus() }
        shot()
        assertEquals(before, compositions)
    }
}
