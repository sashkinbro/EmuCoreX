// SPDX-License-Identifier: GPL-3.0+
// The part of a depth target that is brought over to the temporary Z, against a check of every pixel.
static void GSTempZTests()
{
    std::mt19937 rng(0x7e3);
    u32 wrong = 0, copied = 0;
    for (u32 round = 0; round < 4000; ++round)
    {
        const auto size = [&] { return GSVector2i(1 + rng() % 96, 1 + rng() % 96); };
        const auto position = [&] { return static_cast<int>(rng() % 160) - 32; };
        const GSVector2i ds = size(), temp = size();
        const GSVector4i shift = GSVector4i(static_cast<int>(rng() % 129) - 64, static_cast<int>(rng() % 129) - 64).xyxy();
        GSVector4i rect(position(), position(), 0, 0);
        rect.z = rect.x + rng() % 100;
        rect.w = rect.y + rng() % 100;
        const GSVector4i got = GSTextureCache::ClipToTemporaryZ(rect, shift, ds, temp);
        for (int y = -40; y < 240; ++y)
        {
            for (int x = -40; x < 240; ++x)
            {
                const int tx = x + shift.x, ty = y + shift.y;
                const bool want = x >= rect.x && x < rect.z && y >= rect.y && y < rect.w && x >= 0 && x < ds.x && y >= 0 &&
                    y < ds.y && tx >= 0 && tx < temp.x && ty >= 0 && ty < temp.y;
                const bool have = !got.rempty() && x >= got.x && x < got.z && y >= got.y && y < got.w;
                wrong += want != have;
                copied += want;
            }
        }
    }
    Check(copied > 100000, "GS temporary Z copy: enough pixels were checked");
    Check(wrong == 0, "GS temporary Z copy takes exactly the pixels both textures hold");
}
