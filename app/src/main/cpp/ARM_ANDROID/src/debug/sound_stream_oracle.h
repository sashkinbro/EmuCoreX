// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// A stream without a device whose queue and thread the suite sound-thread can look at.

#pragma once

#include "Host/AudioStream.h"

struct AudioStreamOracle
{
    struct Stream : AudioStream
    {
        Stream(const AudioStreamParameters& p, bool inline_, SampleReader reader) : AudioStream(48000, p)
        {
            m_stretch_inline = inline_;
            BaseInitialize(reader, true);
        }
        ~Stream() override = default;
        static SampleReader Reader(bool wide)
        {
            return wide ? &SampleReaderImpl<AudioExpansionMode::Surround51, READ_CHANNEL_FRONT_LEFT, READ_CHANNEL_FRONT_RIGHT,
                              READ_CHANNEL_FRONT_CENTER, READ_CHANNEL_LFE, READ_CHANNEL_REAR_LEFT, READ_CHANNEL_REAR_RIGHT> : &StereoSampleReaderImpl;
        }
        using AudioStream::ReadFrames;
    };
    static uint32_t Queued(Stream& s) { return s.m_stretch_added.load() - s.m_stretch_taken.load(); }
    static bool Threaded(Stream& s) { return s.m_stretch_thread.Joinable(); }
    static bool Asleep(Stream& s) { return s.m_stretch_sleeping.load(); }
    static constexpr uint32_t kWake = AudioStream::STRETCH_WAKE_CHUNKS, kQueue = AudioStream::STRETCH_QUEUE_CHUNKS;
    // The rest that does not ask for the thread is worked off here, as the next chunks would.
    static void Finish(Stream& s)
    {
        const std::lock_guard lock(s.m_stretch_lock);
        s.ProcessQueuedChunks();
    }
    // The thread has to be asleep. Until Wake() it gets no work, as if the processors had no time for it.
    static bool Hold(Stream& s) { return s.m_stretch_sleeping.exchange(false); }
    static void Wake(Stream& s) { s.m_stretch_sema.Post(); }
};
