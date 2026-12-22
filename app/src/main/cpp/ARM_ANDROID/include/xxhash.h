// SPDX-License-Identifier: GPL-3.0+

#pragma once

// ECX GS code requires the bundled xxhash with XXH3 support. The Android
// LZ4 dependency also exports an older xxhash.h through its public include
// directory, so keep ECX's expected header first without changing upstream.
#include "../../ECX/3rdparty/include/xxhash.h"
