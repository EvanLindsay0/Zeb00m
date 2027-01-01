#include "Mp3Writer.h"
#include <lame.h>

using namespace juce;

namespace
{
    struct Mp3Writer : AudioFormatWriter
    {
        Mp3Writer (OutputStream* out, double rate, lame_t l) : AudioFormatWriter (out, "MP3", rate, 2, 32), lame (l)
        {
            usesFloatingPointData = true;
        }

        ~Mp3Writer() override
        {
            flush();
            lame_close (lame);
        }

        bool write (const int** samples, int count) override
        {
            if (finished || samples[0] == nullptr)
                return false;
            auto left = reinterpret_cast<const float*> (samples[0]);
            auto right = samples[1] != nullptr ? reinterpret_cast<const float*> (samples[1]) : left;
            packed.ensureSize ((size_t) count * 5 / 4 + 7200); // LAME's own worst case
            return put (lame_encode_buffer_ieee_float (lame, left, right, count, bytes(), (int) packed.getSize()));
        }

        bool flush() override
        {
            if (std::exchange (finished, true))
                return ok;
            packed.ensureSize (7200);
            put (lame_encode_flush (lame, bytes(), (int) packed.getSize()));

            // The first frame was left empty for the exact length, which lets players show the right time and skip the padding.
            auto size = lame_get_lametag_frame (lame, bytes(), packed.getSize());
            if (ok && size > 0 && size <= packed.getSize())
            {
                const auto end = output->getPosition();
                ok = output->setPosition (0) && put ((int) size) && output->setPosition (end);
            }
            output->flush();
            return ok;
        }

        bool put (int size)     { return ok = ok && size >= 0 && (size == 0 || output->write (packed.getData(), (size_t) size)); }
        unsigned char* bytes()  { return static_cast<unsigned char*> (packed.getData()); }

        lame_t lame;
        MemoryBlock packed;
        bool finished = false, ok = true;
    };
}

std::unique_ptr<AudioFormatWriter> createMp3Writer (std::unique_ptr<OutputStream>& out, double sampleRate)
{
    auto lame = lame_init();
    if (lame == nullptr)
        return {};
    lame_set_num_channels (lame, 2);
    lame_set_in_samplerate (lame, roundToInt (sampleRate));
    lame_set_out_samplerate (lame, roundToInt (sampleRate));
    lame_set_mode (lame, JOINT_STEREO);
    lame_set_brate (lame, 320);
    lame_set_quality (lame, 2);
    lame_set_bWriteVbrTag (lame, 1);
    if (lame_init_params (lame) < 0)
    {
        lame_close (lame);
        return {};
    }
    return std::make_unique<Mp3Writer> (out.release(), sampleRate, lame);
}
