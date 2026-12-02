/*
SoLoud audio engine
Copyright (c) 2013-2020 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
claim that you wrote the original software. If you use this software
in a product, an acknowledgment in the product documentation would be
appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software.

3. This notice may not be removed or altered from any source
distribution.
*/
#include <stdlib.h>

#include "soloud.h"
#include "soloud_thread.h"

#if !defined(WITH_MINIAUDIO)

namespace SoLoud
{
    result miniaudio_init(SoLoud::Soloud *aSoloud, unsigned int aFlags, unsigned int aSamplerate, unsigned int aBuffer)
    {
        return NOT_IMPLEMENTED;
    }
}

#else

#define MINIAUDIO_IMPLEMENTATION
// The null backend of miniaudio stays compiled in: it is what
// miniaudio_use_null_device() selects to run muted (see below).
#define MA_NO_DECODING
#define MA_NO_ENCODING
#ifdef __ANDROID__
    #define MA_NO_RUNTIME_LINKING
#endif
#include "miniaudio.h"
#include <math.h>

namespace SoLoud
{
    ma_device gDevice;

    // Muted mode: when requested before init, the device is opened on the null
    // backend of miniaudio instead of the audio backend of the system. The null
    // device has its own thread that calls the mixer at the pace of a real
    // device, so voices advance and filters run as usual, but no system audio
    // device is opened and nothing can reach the speakers.
    static bool gUseNullDevice = false;
    static bool gContextOwned = false;
    static ma_context gContext;

    void miniaudio_use_null_device(bool aUseNullDevice)
    {
        gUseNullDevice = aUseNullDevice;
    }

    bool miniaudio_is_null_device()
    {
        return gContextOwned && gDevice.pContext != NULL && gDevice.pContext->backend == ma_backend_null;
    }

    // Stops or starts the device: stopped, it no longer calls the mixer and
    // its thread waits without waking up. Voices keep their state and the
    // clock of the engine (mStreamTime) does not move until it starts again.
    // Call it from another thread than the audio thread. Returns whether the
    // device is in the state asked for (false before init or after deinit).
    bool miniaudio_set_device_started(bool aStarted)
    {
        if (gDevice.pContext == NULL)
        {
            return false;
        }
        return (aStarted ? ma_device_start(&gDevice) : ma_device_stop(&gDevice)) == MA_SUCCESS;
    }

    // The clock of the engine (mStreamTime) moves forward in mix_internal
    // before it takes the audio mutex, and the block is mixed once it holds
    // it. A thread that reads the clock or schedules a voice in between
    // (linc::soloud::engineTime, startVoiceAt) counts a block that is not
    // mixed yet: the voice starts one block early. Holding the mutex across
    // the whole mix makes the two one step (it is recursive here, see
    // linc_soloud_thread.cpp, so mix_internal takes it again).
    void soloud_miniaudio_audiomixer(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount)
    {
        SoLoud::Soloud *soloud = (SoLoud::Soloud *)pDevice->pUserData;
        if (soloud->mAudioThreadMutex) SoLoud::Thread::lockMutex(soloud->mAudioThreadMutex);
        soloud->mix((float *)pOutput, frameCount);
        if (soloud->mAudioThreadMutex) SoLoud::Thread::unlockMutex(soloud->mAudioThreadMutex);
    }

    static void soloud_miniaudio_deinit(SoLoud::Soloud *aSoloud)
    {
        ma_device_uninit(&gDevice);
        if (gContextOwned)
        {
            ma_context_uninit(&gContext);
            gContextOwned = false;
        }
    }

    result miniaudio_init(SoLoud::Soloud *aSoloud, unsigned int aFlags, unsigned int aSamplerate, unsigned int aBuffer, unsigned int aChannels)
    {
        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format    = ma_format_f32;
        config.playback.channels  = aChannels;
        config.sampleRate         = aSamplerate;
        config.dataCallback       = soloud_miniaudio_audiomixer;
        config.pUserData          = (void *)aSoloud;

        if (gUseNullDevice)
        {
            // Only the null backend is given to the context, so there is no
            // fallback to a real device if it fails: init fails instead.
            ma_backend backends[] = { ma_backend_null };
            if (ma_context_init(backends, 1, NULL, &gContext) != MA_SUCCESS)
            {
                return UNKNOWN_ERROR;
            }
            gContextOwned = true;
            if (ma_device_init(&gContext, &config, &gDevice) != MA_SUCCESS)
            {
                ma_context_uninit(&gContext);
                gContextOwned = false;
                return UNKNOWN_ERROR;
            }
        }
        else if (ma_device_init(NULL, &config, &gDevice) != MA_SUCCESS)
        {
            return UNKNOWN_ERROR;
        }

        aSoloud->postinit_internal(gDevice.sampleRate, gDevice.playback.internalPeriodSizeInFrames, aFlags, gDevice.playback.channels);

        aSoloud->mBackendCleanupFunc = soloud_miniaudio_deinit;

        ma_device_start(&gDevice);
        aSoloud->mBackendString = miniaudio_is_null_device() ? "MiniAudio (null device, muted)" : "MiniAudio";
        return 0;
    }
};
#endif