// SPDX-FileCopyrightText: 2026 EmuCoreX
// SPDX-License-Identifier: GPL-3.0+

#pragma once

/// A texture shuffle the game draws in strips is replaced by one quad. Its two rectangles, where it
/// draws and what it reads, are rounded to whole pixels one by one, and a half pixel in only one of
/// them makes them differ in height: 895 rows drawn from 895 rows read (0.5 to 895.5) become 895
/// from 896. The copy is then stretched. At 1x that stays under a pixel; upscaled, the lower part of
/// the picture reads the row below its own, and Kya: Dark Lineage shows a line where its fog ends.
namespace GSShuffleRect
{
	/// True when the game reads exactly one row for each row it draws. Coordinates given as ST are
	/// not exact, so a 32nd of a pixel of difference is still the same height.
	inline constexpr bool ReadsRowForRow(float pos_top, float pos_bottom, float tex_top, float tex_bottom)
	{
		const float difference = (tex_bottom - tex_top) - (pos_bottom - pos_top);
		return difference < (1.0f / 32.0f) && difference > (-1.0f / 32.0f);
	}

	/// Where the rounded source has to end. `same_folding` says both rectangles had their height
	/// halved, or neither: otherwise their heights differ on purpose.
	inline constexpr int SourceBottom(bool row_for_row, bool same_folding, int pos_top, int pos_bottom,
		int tex_top, int tex_bottom)
	{
		return (row_for_row && same_folding) ? (tex_top + (pos_bottom - pos_top)) : tex_bottom;
	}

	/// How far into its pixel a copy of the same size reads, in pixels of the game. On the edge between
	/// two of them, where the whole coordinates are, the rounding of the GPU picks one, and at scales
	/// like 1.25x it is often the wrong one. A stretched copy is left as it was.
	inline constexpr float SampleOffset(int pos_size, int tex_size, float scale)
	{
		return (pos_size == tex_size) ? (0.5f / scale) : 0.0f;
	}
} // namespace GSShuffleRect
