package com.sbro.emucorex.core

import org.junit.Assert.assertEquals
import org.junit.Test

class LeftStickDpadMapperTest {
    @Test
    fun returnsNoneInsideDeadzone() {
        assertEquals(LeftStickDpadMapper.DpadDirections.NONE, LeftStickDpadMapper.map(0f, 0f))
        assertEquals(LeftStickDpadMapper.DpadDirections.NONE, LeftStickDpadMapper.map(0.25f, -0.34f))
        assertEquals(LeftStickDpadMapper.DpadDirections.NONE, LeftStickDpadMapper.map(-0.34f, 0.34f))
    }

    @Test
    fun mapsFourCardinalDirections() {
        assertEquals(LeftStickDpadMapper.DpadDirections(up = true), LeftStickDpadMapper.map(0f, -0.8f))
        assertEquals(LeftStickDpadMapper.DpadDirections(right = true), LeftStickDpadMapper.map(0.8f, 0f))
        assertEquals(LeftStickDpadMapper.DpadDirections(down = true), LeftStickDpadMapper.map(0f, 0.8f))
        assertEquals(LeftStickDpadMapper.DpadDirections(left = true), LeftStickDpadMapper.map(-0.8f, 0f))
    }

    @Test
    fun mapsFourDiagonalDirectionsForRollingMotions() {
        assertEquals(
            LeftStickDpadMapper.DpadDirections(up = true, right = true),
            LeftStickDpadMapper.map(0.7f, -0.7f)
        )
        assertEquals(
            LeftStickDpadMapper.DpadDirections(right = true, down = true),
            LeftStickDpadMapper.map(0.7f, 0.7f)
        )
        assertEquals(
            LeftStickDpadMapper.DpadDirections(down = true, left = true),
            LeftStickDpadMapper.map(-0.7f, 0.7f)
        )
        assertEquals(
            LeftStickDpadMapper.DpadDirections(up = true, left = true),
            LeftStickDpadMapper.map(-0.7f, -0.7f)
        )
    }

    @Test
    fun clampsOutOfRangeAxesAndRespectsExactThreshold() {
        assertEquals(
            LeftStickDpadMapper.DpadDirections(right = true, up = true),
            LeftStickDpadMapper.map(2.5f, -0.35f)
        )
    }
}
