#pragma once

#ifndef HXCPP_H
#include <hxcpp.h>
#endif

#include "soloud.h"
#include "soloud_wav.h"
#include "soloud_wavstream.h"

#include <atomic>

namespace linc {

    namespace soloud {

        typedef ::cpp::Function < void(int filterId, int instanceId) > SoloudCreateFilterInstanceFunction;

        typedef ::cpp::Function < void(int filterId, int instanceId) > SoloudDestroyFilterInstanceFunction;

        typedef ::cpp::Function < void(int filterId, int instanceId, float *aBuffer, unsigned int aSamples, unsigned int aChannels, float aSamplerate, SoLoud::time aTime) > SoloudFilterFunction;

        class FunctionFilter;

        class FunctionFilterInstance : public SoLoud::FilterInstance
        {
            int mFilterId;
            int mInstanceId;
            SoloudFilterFunction mFilterFunc;
            SoloudDestroyFilterInstanceFunction mDestroyFunc;
            bool mAttachHaxeThread;
        public:
            virtual void filter(float *aBuffer, unsigned int aSamples, unsigned int aChannels, float aSamplerate, SoLoud::time aTime);
            virtual ~FunctionFilterInstance();
            FunctionFilterInstance(int filterId, int instanceId, SoloudFilterFunction filterFunc, SoloudDestroyFilterInstanceFunction destroyFunc, bool attachHaxeThread);
        };

        class FunctionFilter : public SoLoud::Filter
        {
            std::atomic<int> mNextInstanceId;
            int mId;
            SoloudCreateFilterInstanceFunction mCreateFunc;
            SoloudDestroyFilterInstanceFunction mDestroyFunc;
            SoloudFilterFunction mFilterFunc;
            bool mAttachHaxeThread;
        public:
            virtual SoLoud::FilterInstance *createInstance();
            FunctionFilter(int id, SoloudCreateFilterInstanceFunction createFunc, SoloudDestroyFilterInstanceFunction destroyFunc, SoloudFilterFunction filterFunc, bool attachHaxeThread);
        };

        /* When `attachHaxeThread` is false, the calling thread (usually the
         * audio thread) is NOT attached to the haxe runtime around the
         * createFunc/destroyFunc/filterFunc calls: only pass raw native
         * function pointers in that case, never haxe functions. */
        SoLoud::Filter* createFilterFunction(int id, SoloudCreateFilterInstanceFunction createFunc, SoloudDestroyFilterInstanceFunction destroyFunc, SoloudFilterFunction filterFunc, bool attachHaxeThread = true);

        void destroyFilterFunction(int id);

        /* A sound that plays the samples of a `SoLoud::Wav` and can loop on a
         * part of them, to the sample.
         *
         * The engine only knows how to start a sound over from a point when
         * it reaches the end of its data, and it does so between two reads.
         * Here the voice itself goes back to the start of its loop when it
         * reaches the end of it, in the middle of a block if that is where
         * the end falls. So the engine is never told that the voice loops.
         *
         * The wav must outlive the source. Loop settings are per voice and
         * are changed with `regionSetLoop()`, which holds the audio mutex. */
        class RegionWav;

        class RegionWavInstance : public SoLoud::AudioSourceInstance
        {
            RegionWav *mParent;
        public:
            // Where the voice is in the sound, in frames
            unsigned int mOffset;
            // Whether the voice goes back to mLoopStart when it reaches mLoopEnd
            bool mLoop;
            unsigned int mLoopStart;
            // 0: the end of the sound
            unsigned int mLoopEnd;
            // How many times the voice went back to the start of its loop
            unsigned int mWraps;
            // Where the voice ends, in frames. 0: the end of the sound
            unsigned int mEnd;
            // The voice reached mEnd
            bool mEnded;
            // The mixer asked for samples after the last ones: what it had
            // read ahead was played to the end
            bool mDrained;

            RegionWavInstance(RegionWav *aParent);
            virtual unsigned int getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int aBufferSize);
            virtual SoLoud::result rewind();
            virtual SoLoud::result seek(SoLoud::time aSeconds, float *mScratch, unsigned int mScratchSize);
            virtual bool hasEnded();
        };

        class RegionWav : public SoLoud::AudioSource
        {
        public:
            SoLoud::Wav *mWav;
            RegionWav(SoLoud::Wav *aWav);
            virtual ~RegionWav();
            virtual SoLoud::AudioSourceInstance *createInstance();
        };

        RegionWav* createRegionWav(SoLoud::Wav *aWav);

        void destroyRegionWav(RegionWav *aSource);

        /* Sets how a voice of a `RegionWav` loops. Positions are in seconds
         * of the sound, `aEnd` <= 0 is the end of the sound. */
        void regionSetLoop(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, bool aLoop, double aStart, double aEnd);

        /* Makes a voice of a `RegionWav` end when it reaches a position of
         * its sound, in seconds, to the sample. `aEnd` <= 0 is the end of
         * the sound. A voice that loops on a part that ends before that
         * position keeps looping. */
        void regionSetEnd(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, double aEnd);

        /* Where a voice of a `RegionWav` is in its sound, in seconds: what
         * the engine read so far, which is ahead of what is heard by what
         * the engine and the audio device buffer. -1 for a voice that is over. */
        double regionPosition(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle);

        /* How many times a voice of a `RegionWav` went back to the start of
         * its loop. -1 for a voice that is over. */
        int regionWraps(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle);

        /* Holds the audio mutex of the engine: until `batchEnd()`, nothing is
         * mixed, so everything that is asked in between is heard from the
         * same block on. The mutex can be taken again by the same thread,
         * which is what the calls made in between do. Keep it short. */
        void batchBegin(SoLoud::Soloud *aSoloud);

        void batchEnd(SoLoud::Soloud *aSoloud);

        /* The time of the engine, in seconds: the time the next block that
         * is mixed starts at. Only steady between `batchBegin()` and
         * `batchEnd()`. */
        double engineTime(SoLoud::Soloud *aSoloud);

        /* Makes a paused voice start at the given time of the engine (see
         * `engineTime()`), to the sample, or as soon as possible when that
         * time is past. To call between `batchBegin()` and `batchEnd()`. */
        void startVoiceAt(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, double aTime);

    }
}
