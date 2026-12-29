// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.memcard

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/** The solid, moving icon of a save, as the console shows it in its browser. */
class SaveIcon private constructor(
    private val shapes: Array<FloatArray>,
    private val normals: FloatArray,
    private val uv: FloatArray,
    private val colours: FloatArray,
    /** 128 x 128, 0xAARRGGBB; null when the icon has only the colours of its corners. */
    private val texture: IntArray?,
    private val length: Int,
    private val speed: Float,
    private val keys: List<ShapeKeys>
) {
    private class ShapeKeys(val shape: Int, val times: FloatArray, val values: FloatArray) {
        fun at(time: Float): Float {
            if (time <= times[0]) return values[0]
            for (i in 1 until times.size) {
                if (time <= times[i]) {
                    val span = times[i] - times[i - 1]
                    return if (span <= 0f) values[i] else values[i - 1] + (values[i] - values[i - 1]) * (time - times[i - 1]) / span
                }
            }
            return values.last()
        }
    }

    private val corners = normals.size / 3
    val moves get() = shapes.size > 1 && length > 1

    /** The middle of the icon, and how far its farthest corner is from the axis it turns about and from the middle. */
    private val middle = FloatArray(3)
    private val reach: Float

    /** The same from the middle in every direction, for an icon that is turned over. */
    private val reachAround: Float

    init {
        val low = FloatArray(3) { Float.MAX_VALUE }
        val high = FloatArray(3) { -Float.MAX_VALUE }
        for (shape in shapes) for (i in shape.indices) {
            low[i % 3] = min(low[i % 3], shape[i])
            high[i % 3] = max(high[i % 3], shape[i])
        }
        for (i in 0 until 3) middle[i] = (low[i] + high[i]) / 2
        var far = 0f
        var around = 0f
        for (shape in shapes) for (i in 0 until corners) {
            val x = shape[i * 3] - middle[0]
            val y = shape[i * 3 + 1] - middle[1]
            val z = shape[i * 3 + 2] - middle[2]
            far = max(far, max(sqrt(x * x + z * z), abs(y) + 0.2f * sqrt(x * x + z * z)))
            around = max(around, sqrt(x * x + y * y + z * z))
        }
        reach = max(far, 0.001f)
        reachAround = max(around, reach)
    }

    /** What drawing one icon over and over needs, so that it asks for no memory. Of one thread at a time. */
    inner class Painter(val size: Int) {
        val pixels = IntArray(size * size)
        private val depth = FloatArray(size * size)
        private val points = FloatArray(corners * 3)
        private val lit = FloatArray(corners * 3)
        private val weights = FloatArray(shapes.size)

        /**
         * Draws the icon [seconds] after its movement began, turned by [turn] radians and tipped
         * towards the one who looks by [tilt], over nothing.
         * The colours are multiplied with the opacity already.
         */
        fun draw(seconds: Float, turn: Float, light: SaveTitle?, tilt: Float = 0f) {
            pixels.fill(0)
            depth.fill(-Float.MAX_VALUE)
            place(seconds, turn, tilt, light)
            for (i in 0 until corners - 2 step 3) triangle(i)
        }

        private fun place(seconds: Float, turn: Float, tilt: Float, light: SaveTitle?) {
            var sum = 0f
            weights.fill(0f)
            if (moves) {
                val time = (seconds * FRAMES_A_SECOND * speed) % length
                if (keys.isEmpty()) {
                    val at = time / length * shapes.size
                    val first = at.toInt() % shapes.size
                    weights[first] = 1 - (at - floor(at))
                    weights[(first + 1) % shapes.size] += at - floor(at)
                } else {
                    for (key in keys) weights[key.shape] = max(0f, key.at(time))
                }
                for (weight in weights) sum += weight
            }
            if (sum <= 0f) {
                weights.fill(0f)
                weights[0] = 1f
                sum = 1f
            }
            val c = cos(turn)
            val s = sin(turn)
            val tiltCos = cos(tilt)
            val tiltSin = sin(tilt)
            // Seen from a little above, whatever else.
            val viewCos = cos(tilt + VIEW_TILT)
            val viewSin = sin(tilt + VIEW_TILT)
            val scale = size * 0.47f / (reach + (reachAround - reach) * abs(tiltSin))
            for (i in 0 until corners) {
                var x = 0f
                var y = 0f
                var z = 0f
                for (j in shapes.indices) {
                    val weight = weights[j] / sum
                    if (weight == 0f) continue
                    x += shapes[j][i * 3] * weight
                    y += shapes[j][i * 3 + 1] * weight
                    z += shapes[j][i * 3 + 2] * weight
                }
                x -= middle[0]
                y -= middle[1]
                z -= middle[2]
                val across = x * c + z * s
                val away = z * c - x * s
                // The console's own y grows downwards, and so does the screen's.
                points[i * 3] = size / 2f + across * scale
                points[i * 3 + 1] = size / 2f + (y * viewCos - away * viewSin) * scale
                points[i * 3 + 2] = -(away * viewCos + y * viewSin)
                val nx = normals[i * 3] * c + normals[i * 3 + 2] * s
                val nz = normals[i * 3 + 2] * c - normals[i * 3] * s
                val ny = normals[i * 3 + 1]
                shade(i, nx, ny * tiltCos - nz * tiltSin, nz * tiltCos + ny * tiltSin, light)
            }
        }

        private fun shade(i: Int, nx: Float, ny: Float, nz: Float, light: SaveTitle?) {
            for (part in 0 until 3) {
                var strength: Float
                if (light == null) {
                    strength = 0.55f + 0.6f * max(0f, -(nx * 0.4f + ny * 0.5f + nz * 0.77f))
                } else {
                    strength = light.ambient[part]
                    for (j in 0 until 3) {
                        val dx = light.lightDirections[j * 3]
                        val dy = light.lightDirections[j * 3 + 1]
                        val dz = light.lightDirections[j * 3 + 2]
                        val far = sqrt(dx * dx + dy * dy + dz * dz)
                        if (far > 0f) strength += max(0f, -(nx * dx + ny * dy + nz * dz) / far) * light.lightColours[j * 3 + part]
                    }
                }
                lit[i * 3 + part] = colours[i * 3 + part] * max(0f, strength)
            }
        }

        private fun triangle(first: Int) {
            val x0 = points[first * 3]
            val y0 = points[first * 3 + 1]
            val x1 = points[first * 3 + 3]
            val y1 = points[first * 3 + 4]
            val x2 = points[first * 3 + 6]
            val y2 = points[first * 3 + 7]
            val area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if (area == 0f || !area.isFinite()) return
            val left = max(0, ceil(min(x0, min(x1, x2)) - 0.5f).toInt())
            val right = min(size - 1, floor(max(x0, max(x1, x2)) - 0.5f).toInt())
            val top = max(0, ceil(min(y0, min(y1, y2)) - 0.5f).toInt())
            val bottom = min(size - 1, floor(max(y0, max(y1, y2)) - 0.5f).toInt())
            for (row in top..bottom) for (column in left..right) {
                val px = column + 0.5f
                val py = row + 0.5f
                val a = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                val b = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                val c = 1 - a - b
                if (a < 0f || b < 0f || c < 0f) continue
                val near = a * points[first * 3 + 2] + b * points[first * 3 + 5] + c * points[first * 3 + 8]
                val place = row * size + column
                if (near <= depth[place]) continue
                depth[place] = near
                val texel = if (texture == null) 0xFFFFFF else {
                    val u = a * uv[first * 2] + b * uv[first * 2 + 2] + c * uv[first * 2 + 4]
                    val v = a * uv[first * 2 + 1] + b * uv[first * 2 + 3] + c * uv[first * 2 + 5]
                    texture[(floor(v * TEXTURE).toInt() and TEXTURE - 1) * TEXTURE + (floor(u * TEXTURE).toInt() and TEXTURE - 1)]
                }
                var colour = 0xFF
                for (part in 0 until 3) {
                    val strength = a * lit[first * 3 + part] + b * lit[first * 3 + 3 + part] + c * lit[first * 3 + 6 + part]
                    colour = (colour shl 8) or min(255, (strength * (texel shr (16 - part * 8) and 0xFF)).toInt())
                }
                pixels[place] = colour
            }
        }
    }

    companion object {
        private const val TEXTURE = 128
        private const val FRAMES_A_SECOND = 60f
        private const val MOST_CORNERS = 12000
        private const val MOST_KEYS = 4096
        private const val VIEW_TILT = 0.17f

        /** Null for anything that is not a whole icon. */
        fun of(bytes: ByteArray?): SaveIcon? = if (bytes == null) null else runCatching { read(bytes) }.getOrNull()

        private fun read(bytes: ByteArray): SaveIcon? {
            val data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            if (data.getInt(0) != 0x10000) return null
            val shapeCount = data.getInt(4)
            val kind = data.getInt(8)
            val corners = data.getInt(16)
            if (shapeCount !in 1..64 || corners !in 3..MOST_CORNERS) return null
            val stride = shapeCount * 8 + 16
            val head = 20 + corners * stride
            if (head + 20 > bytes.size) return null
            fun short(at: Int) = data.getShort(at) / 4096f
            val shapes = Array(shapeCount) { shape -> FloatArray(corners * 3) { short(20 + it / 3 * stride + shape * 8 + it % 3 * 2) } }
            val rest = 20 + shapeCount * 8
            val normals = FloatArray(corners * 3) { short(rest + it / 3 * stride + it % 3 * 2) }
            for (i in 0 until corners) {
                val x = normals[i * 3]
                val y = normals[i * 3 + 1]
                val z = normals[i * 3 + 2]
                val far = sqrt(x * x + y * y + z * z)
                if (far > 0f) for (j in 0 until 3) normals[i * 3 + j] /= far
            }
            val uv = FloatArray(corners * 2) { short(rest + 8 + it / 2 * stride + it % 2 * 2) }
            // 128 is the colour as it is, more makes it brighter.
            val colours = FloatArray(corners * 3) { (bytes[rest + 12 + it / 3 * stride + it % 3].toInt() and 0xFF) / 128f }

            val length = data.getInt(head + 4).coerceIn(1, 1 shl 16)
            val speed = data.getFloat(head + 8).let { if (it.isFinite() && it > 0f) it.coerceIn(0.05f, 20f) else 1f }
            val count = data.getInt(head + 16)
            // The number of keys counts the first one, which stands in the head of its shape; some tools wrote it without.
            val (keys, end) = keys(data, head + 20, count, 1).takeIf { it != null && textureFits(data, it.second, kind) }
                ?: keys(data, head + 20, count, 0).takeIf { it != null && textureFits(data, it.second, kind) }
                ?: (emptyList<ShapeKeys>() to -1)
            val texture = when {
                kind and HAS_TEXTURE == 0 -> null
                end >= 0 && kind and PACKED != 0 -> unpack(data, end + 4, data.getInt(end))
                end >= 0 -> pixels(data, end)
                kind and PACKED == 0 && bytes.size >= head + TEXTURE_BYTES -> pixels(data, bytes.size - TEXTURE_BYTES)
                else -> null
            }
            return SaveIcon(shapes, normals, uv, colours, texture, length, speed, keys.filter { it.shape in 0 until shapeCount })
        }

        private fun keys(data: ByteBuffer, from: Int, count: Int, inHead: Int): Pair<List<ShapeKeys>, Int>? {
            if (count !in 0..MOST_KEYS) return null
            var at = from
            val out = ArrayList<ShapeKeys>()
            repeat(count) {
                if (at + 16 > data.limit()) return null
                val shape = data.getInt(at)
                val more = data.getInt(at + 4) - inHead
                if (more !in 0..MOST_KEYS || at + 16 + more * 8 > data.limit()) return null
                val times = FloatArray(more + 1) { data.getFloat(at + 8 + it * 8) }
                val values = FloatArray(more + 1) { data.getFloat(at + 12 + it * 8) }
                if ((times + values).all { it.isFinite() }) out += ShapeKeys(shape, times, values)
                at += 16 + more * 8
            }
            return out to at
        }

        private fun textureFits(data: ByteBuffer, at: Int, kind: Int) = when {
            kind and HAS_TEXTURE == 0 -> true
            kind and PACKED == 0 -> data.limit() - at in TEXTURE_BYTES until TEXTURE_BYTES + 16
            else -> data.limit() - at > 4 && data.getInt(at) in 1..data.limit() - at - 4
        }

        private fun pixels(data: ByteBuffer, at: Int) = IntArray(TEXTURE * TEXTURE) { colour(data.getShort(at + it * 2).toInt()) }

        private fun unpack(data: ByteBuffer, from: Int, length: Int): IntArray {
            val out = IntArray(TEXTURE * TEXTURE)
            var at = from
            var filled = 0
            val end = from + length
            while (at + 4 <= end && filled < out.size) {
                val code = data.getShort(at).toInt() and 0xFFFF
                at += 2
                if (code < 0xFF00) {
                    val colour = colour(data.getShort(at).toInt())
                    at += 2
                    repeat(min(code, out.size - filled)) { out[filled++] = colour }
                } else {
                    repeat(min(0x10000 - code, min(out.size - filled, (end - at) / 2))) {
                        out[filled++] = colour(data.getShort(at).toInt())
                        at += 2
                    }
                }
            }
            return out
        }

        private fun colour(value: Int): Int {
            fun part(shift: Int) = (value shr shift and 0x1F) * 255 / 31
            return part(0) shl 16 or (part(5) shl 8) or part(10)
        }

        private const val HAS_TEXTURE = 4
        private const val PACKED = 8
        private const val TEXTURE_BYTES = TEXTURE * TEXTURE * 2
    }
}
