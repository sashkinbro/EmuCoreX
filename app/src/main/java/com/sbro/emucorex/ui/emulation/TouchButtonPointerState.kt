// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

internal data class TouchButtonPointerTransition(
    val enteredTargets: Set<String> = emptySet(),
    val exitedTargets: Set<String> = emptySet(),
    val activatedTargets: Set<String> = emptySet(),
    val deactivatedTargets: Set<String> = emptySet(),
    val pressedActionOwners: Set<String> = emptySet(),
    val releasedActionOwners: Set<String> = emptySet(),
    val activeTargets: Set<String> = emptySet()
)

/** Tracks pointer ownership separately from the logical gamepad actions those targets drive. */
internal class TouchButtonPointerState(
    private val actionOwnersByTarget: Map<String, Set<String>>,
    private val pointerActionTargets: Set<String> = actionOwnersByTarget.keys
) {
    private val targetsByPointer = mutableMapOf<Long, Set<String>>()
    private val latchedTargets = mutableSetOf<String>()
    private val transientOwnersBySource = mutableMapOf<String, Set<String>>()

    fun update(pointerId: Long, targets: Collection<String>): TouchButtonPointerTransition {
        val oldTargets = targetsByPointer[pointerId].orEmpty()
        val newTargets = targets.toCollection(LinkedHashSet())
        val previouslyActiveTargets = targetsByPointer.values.flatten().toSet()
        val previouslyActiveOwners = activeActionOwners()

        if (newTargets.isEmpty()) {
            targetsByPointer.remove(pointerId)
        } else {
            targetsByPointer[pointerId] = newTargets
        }

        val activeTargets = targetsByPointer.values.flatten().toCollection(LinkedHashSet())
        val activeOwners = activeActionOwners()
        return TouchButtonPointerTransition(
            enteredTargets = newTargets - oldTargets,
            exitedTargets = oldTargets - newTargets,
            activatedTargets = activeTargets - previouslyActiveTargets,
            deactivatedTargets = previouslyActiveTargets - activeTargets,
            pressedActionOwners = activeOwners - previouslyActiveOwners,
            releasedActionOwners = previouslyActiveOwners - activeOwners,
            activeTargets = activeTargets
        )
    }

    fun completePointer(
        pointerId: Long,
        latchedUpdates: Map<String, Boolean> = emptyMap(),
        transientActionOwners: Map<String, Set<String>> = emptyMap()
    ): TouchButtonPointerTransition {
        val oldTargets = targetsByPointer[pointerId].orEmpty()
        val previouslyActiveTargets = targetsByPointer.values.flatten().toSet()
        val previouslyActiveOwners = activeActionOwners()
        targetsByPointer.remove(pointerId)
        latchedUpdates.forEach { (targetId, latched) ->
            if (latched) latchedTargets.add(targetId) else latchedTargets.remove(targetId)
        }
        transientActionOwners.forEach { (sourceId, owners) ->
            if (owners.isEmpty()) transientOwnersBySource.remove(sourceId) else {
                transientOwnersBySource[sourceId] = owners.toSet()
            }
        }
        val activeTargets = targetsByPointer.values.flatten().toCollection(LinkedHashSet())
        val activeOwners = activeActionOwners()
        return TouchButtonPointerTransition(
            exitedTargets = oldTargets,
            deactivatedTargets = previouslyActiveTargets - activeTargets,
            pressedActionOwners = activeOwners - previouslyActiveOwners,
            releasedActionOwners = previouslyActiveOwners - activeOwners,
            activeTargets = activeTargets
        )
    }

    fun activeTargets(): Set<String> =
        targetsByPointer.values.flatten().toCollection(LinkedHashSet())

    fun setLatched(targetId: String, latched: Boolean): TouchButtonPointerTransition {
        val previouslyActiveOwners = activeActionOwners()
        if (latched) latchedTargets.add(targetId) else latchedTargets.remove(targetId)
        val activeOwners = activeActionOwners()
        return TouchButtonPointerTransition(
            pressedActionOwners = activeOwners - previouslyActiveOwners,
            releasedActionOwners = previouslyActiveOwners - activeOwners,
            activeTargets = activeTargets()
        )
    }

    fun setTransientActionOwners(
        sourceId: String,
        owners: Set<String>
    ): TouchButtonPointerTransition {
        val previouslyActiveOwners = activeActionOwners()
        if (owners.isEmpty()) transientOwnersBySource.remove(sourceId) else {
            transientOwnersBySource[sourceId] = owners.toSet()
        }
        val activeOwners = activeActionOwners()
        return TouchButtonPointerTransition(
            pressedActionOwners = activeOwners - previouslyActiveOwners,
            releasedActionOwners = previouslyActiveOwners - activeOwners,
            activeTargets = activeTargets()
        )
    }

    private fun actionOwners(targets: Set<String>): Set<String> =
        targets.flatMapTo(LinkedHashSet()) { actionOwnersByTarget[it].orEmpty() }

    private fun activeActionOwners(): Set<String> = actionOwners(
        targetsByPointer.values.flatten().filterTo(LinkedHashSet(), pointerActionTargets::contains)
    ) + actionOwners(latchedTargets) + transientOwnersBySource.values.flatten().toSet()
}

/**
 * Hit test for one button group. It runs on every finger move, so it allocates nothing: [hitsAt]
 * writes the buttons under a point into a reused array, [sameAs] compares them with what the finger
 * already holds, and only [hitList] (called when something changed) builds a list.
 *
 * Rule: a click-only utility on top takes the touch alone; otherwise every gameplay button under the
 * finger is hit, in draw order, and utilities underneath are skipped. Main thread only.
 */
internal class TouchButtonHitIndex(
    ids: List<String>,
    rects: List<androidx.compose.ui.geometry.Rect>,
    clickOnly: List<Boolean>
) {
    private val ids = ids.toTypedArray()
    private val left = FloatArray(ids.size) { rects[it].left }
    private val top = FloatArray(ids.size) { rects[it].top }
    private val right = FloatArray(ids.size) { rects[it].right }
    private val bottom = FloatArray(ids.size) { rects[it].bottom }
    private val clickOnly = BooleanArray(ids.size) { clickOnly[it] }
    private val hits = IntArray(ids.size)
    private var count = 0

    init {
        require(rects.size == ids.size && clickOnly.size == ids.size)
    }

    /** Finds the buttons under ([x], [y]) and returns how many there are. */
    fun hitsAt(x: Float, y: Float): Int {
        var n = 0
        for (i in ids.indices) {
            // Same edges as Rect.contains: left and top inside, right and bottom outside.
            if (x >= left[i] && x < right[i] && y >= top[i] && y < bottom[i]) hits[n++] = i
        }
        if (n > 0 && clickOnly[hits[n - 1]]) {
            hits[0] = hits[n - 1]
            n = 1
        } else {
            var kept = 0
            for (k in 0 until n) if (!clickOnly[hits[k]]) hits[kept++] = hits[k]
            n = kept
        }
        count = n
        return n
    }

    /** True when the last [hitsAt] found exactly the buttons in [held] (null = none). */
    fun sameAs(held: Set<String>?): Boolean {
        if (held == null) return count == 0
        if (held.size != count) return false
        for (k in 0 until count) if (ids[hits[k]] !in held) return false
        return true
    }

    /** The buttons the last [hitsAt] found, in draw order. */
    fun hitList(): List<String> = if (count == 0) emptyList() else List(count) { ids[hits[it]] }
}

internal fun matchingTouchButtonReleaseTargets(
    downTargets: Set<String>,
    upTargets: Set<String>
): Set<String> = downTargets intersect upTargets
