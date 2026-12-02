//hxcpp include should be first
#include <hxcpp.h>
#include "./linc_soloud.h"
#include "soloud_thread.h"

#include <mutex>
#include <string.h>
#include <unordered_map>

namespace linc {

    namespace soloud {

        FunctionFilterInstance::FunctionFilterInstance(int filterId, int instanceId, SoloudFilterFunction filterFunc, SoloudDestroyFilterInstanceFunction destroyFunc, bool attachHaxeThread) {
            mFilterId = filterId;
            mInstanceId = instanceId;
            mFilterFunc = filterFunc;
            mDestroyFunc = destroyFunc;
            mAttachHaxeThread = attachHaxeThread;
        }

        FunctionFilterInstance::~FunctionFilterInstance() {
            if (mAttachHaxeThread) {
                int haxe_stack_ = 99;
                hx::SetTopOfStack(&haxe_stack_, true);
                mDestroyFunc(mFilterId, mInstanceId);
                hx::SetTopOfStack((int *)0, true);
            }
            else {
                mDestroyFunc(mFilterId, mInstanceId);
            }
        }

        void FunctionFilterInstance::filter(float *aBuffer, unsigned int aSamples, unsigned int aChannels, float aSamplerate, double aTime) {
            if (mAttachHaxeThread) {
                int haxe_stack_ = 99;
                hx::SetTopOfStack(&haxe_stack_, true);
                mFilterFunc(mFilterId, mInstanceId, aBuffer, aSamples, aChannels, aSamplerate, aTime);
                hx::SetTopOfStack((int *)0, true);
            }
            else {
                mFilterFunc(mFilterId, mInstanceId, aBuffer, aSamples, aChannels, aSamplerate, aTime);
            }
        }

        SoLoud::FilterInstance* FunctionFilter::createInstance() {
            int instanceId = mNextInstanceId.fetch_add(1);
            if (mAttachHaxeThread) {
                int haxe_stack_ = 99;
                hx::SetTopOfStack(&haxe_stack_, true);
                mCreateFunc(mId, instanceId);
                hx::SetTopOfStack((int *)0, true);
            }
            else {
                mCreateFunc(mId, instanceId);
            }
            return new FunctionFilterInstance(mId, instanceId, mFilterFunc, mDestroyFunc, mAttachHaxeThread);
        }

        FunctionFilter::FunctionFilter(int id, SoloudCreateFilterInstanceFunction createFunc, SoloudDestroyFilterInstanceFunction destroyFunc, SoloudFilterFunction filterFunc, bool attachHaxeThread) : mNextInstanceId(1) {
            mId = id;
            mCreateFunc = createFunc;
            mDestroyFunc = destroyFunc;
            mFilterFunc = filterFunc;
            mAttachHaxeThread = attachHaxeThread;
        }

        std::unordered_map<int, FunctionFilter*> functionFilters;
        std::mutex functionFiltersMutex;

        SoLoud::Filter* createFilterFunction(int id, SoloudCreateFilterInstanceFunction createFunc, SoloudDestroyFilterInstanceFunction destroyFunc, SoloudFilterFunction filterFunc, bool attachHaxeThread) {
            std::lock_guard<std::mutex> lock(functionFiltersMutex);
            FunctionFilter* filter = new FunctionFilter(id, createFunc, destroyFunc, filterFunc, attachHaxeThread);
            functionFilters[id] = filter;
            return filter;
        }

        void destroyFilterFunction(int id) {
            std::lock_guard<std::mutex> lock(functionFiltersMutex);
            auto it = functionFilters.find(id);
            if (it != functionFilters.end()) {
                delete it->second;
                functionFilters.erase(it);
            }
        }


        // ------------------------------------------------------------
        // A sound that loops on a part of its samples

        RegionWavInstance::RegionWavInstance(RegionWav *aParent) {
            mParent = aParent;
            mOffset = 0;
            mLoop = false;
            mLoopStart = 0;
            mLoopEnd = 0;
            mWraps = 0;
            mEnd = 0;
            mEnded = false;
            mDrained = false;
        }

        unsigned int RegionWavInstance::getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int aBufferSize) {
            SoLoud::Wav *wav = mParent->mWav;
            if (wav == NULL || wav->mData == NULL) return 0;

            const unsigned int count = wav->mSampleCount;
            const unsigned int channels = mChannels;

            unsigned int loopEnd = (mLoopEnd == 0 || mLoopEnd > count) ? count : mLoopEnd;
            const bool loop = mLoop && mLoopStart < loopEnd;

            // The mixer reads ahead of what is heard: a voice that reports
            // its end with its last samples is stopped before they are played.
            // It only asks again once it played them all.
            if (mEnded || (!loop && mOffset >= count)) mDrained = true;

            unsigned int written = 0;
            while (written < aSamplesToRead && !mEnded) {
                if (mOffset >= count) {
                    // At the end of the sound
                    if (!loop) break;
                    mOffset = mLoopStart;
                    mWraps++;
                    continue;
                }
                // Where the voice stops for good, unless its loop takes it back before
                unsigned int end = (mEnd > 0 && mEnd < count && mOffset < mEnd) ? mEnd : count;
                // A voice that is past the end of its loop (the loop was moved
                // behind it) plays to the end of the sound before it goes back
                bool wraps = loop && mOffset < loopEnd && loopEnd <= end;
                unsigned int limit = wraps ? loopEnd : end;

                unsigned int n = aSamplesToRead - written;
                if (n > limit - mOffset) n = limit - mOffset;
                for (unsigned int c = 0; c < channels; c++) {
                    memcpy(aBuffer + c * aBufferSize + written, wav->mData + mOffset + c * count, sizeof(float) * n);
                }
                mOffset += n;
                written += n;

                if (mOffset >= limit) {
                    if (wraps) {
                        mOffset = mLoopStart;
                        mWraps++;
                    }
                    else if (limit < count) {
                        // The end position
                        mEnded = true;
                    }
                }
            }

            return written;
        }

        SoLoud::result RegionWavInstance::rewind() {
            mOffset = 0;
            mDrained = false;
            mStreamPosition = 0.0f;
            return 0;
        }

        SoLoud::result RegionWavInstance::seek(SoLoud::time aSeconds, float *mScratch, unsigned int mScratchSize) {
            SoLoud::Wav *wav = mParent->mWav;
            double frames = aSeconds * mBaseSamplerate;
            if (frames < 0) frames = 0;
            unsigned int offset = (unsigned int)frames;
            if (wav != NULL && offset > wav->mSampleCount) offset = wav->mSampleCount;
            mOffset = offset;
            mDrained = false;
            mStreamPosition = aSeconds;
            return 0;
        }

        bool RegionWavInstance::hasEnded() {
            SoLoud::Wav *wav = mParent->mWav;
            if (wav == NULL) return true;
            unsigned int count = wav->mSampleCount;
            unsigned int loopEnd = (mLoopEnd == 0 || mLoopEnd > count) ? count : mLoopEnd;
            if (mLoop && !mEnded && mLoopStart < loopEnd) return false;
            if (!mEnded && mOffset < count) return false;
            // At its end, once what was read ahead was played too
            return mDrained;
        }

        RegionWav::RegionWav(SoLoud::Wav *aWav) {
            mWav = aWav;
            mBaseSamplerate = aWav->mBaseSamplerate;
            mChannels = aWav->mChannels;
        }

        RegionWav::~RegionWav() {
            stop();
        }

        SoLoud::AudioSourceInstance* RegionWav::createInstance() {
            return new RegionWavInstance(this);
        }

        RegionWav* createRegionWav(SoLoud::Wav *aWav) {
            return new RegionWav(aWav);
        }

        void destroyRegionWav(RegionWav *aSource) {
            delete aSource;
        }

        void batchBegin(SoLoud::Soloud *aSoloud) {
            // Not lockAudioMutex_internal(): the engine checks there that the
            // mutex is not held already, and the calls made during the batch
            // take it again
            if (aSoloud->mAudioThreadMutex) SoLoud::Thread::lockMutex(aSoloud->mAudioThreadMutex);
        }

        void batchEnd(SoLoud::Soloud *aSoloud) {
            if (aSoloud->mAudioThreadMutex) SoLoud::Thread::unlockMutex(aSoloud->mAudioThreadMutex);
        }

        // What follows takes the audio mutex the way the engine does, which
        // also tells its internal functions that the mutex is held: they
        // check it. Inside a batch the same thread simply takes it again.

        // The voice of a RegionWav behind a handle, or NULL. To call while the audio mutex is held.
        static RegionWavInstance* regionVoice(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle) {
            int ch = aSoloud->getVoiceFromHandle_internal(aVoiceHandle);
            if (ch < 0) return NULL;
            return static_cast<RegionWavInstance*>(aSoloud->mVoice[ch]);
        }

        void regionSetLoop(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, bool aLoop, double aStart, double aEnd) {
            aSoloud->lockAudioMutex_internal();
            RegionWavInstance *voice = regionVoice(aSoloud, aVoiceHandle);
            if (voice != NULL) {
                double start = aStart * voice->mBaseSamplerate;
                double end = aEnd * voice->mBaseSamplerate;
                voice->mLoop = aLoop;
                voice->mLoopStart = start > 0 ? (unsigned int)(start + 0.5) : 0;
                voice->mLoopEnd = end > 0 ? (unsigned int)(end + 0.5) : 0;
            }
            aSoloud->unlockAudioMutex_internal();
        }

        void regionSetEnd(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, double aEnd) {
            aSoloud->lockAudioMutex_internal();
            RegionWavInstance *voice = regionVoice(aSoloud, aVoiceHandle);
            if (voice != NULL) {
                double end = aEnd * voice->mBaseSamplerate;
                voice->mEnd = end > 0 ? (unsigned int)(end + 0.5) : 0;
            }
            aSoloud->unlockAudioMutex_internal();
        }

        double regionPosition(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle) {
            double result = -1;
            aSoloud->lockAudioMutex_internal();
            RegionWavInstance *voice = regionVoice(aSoloud, aVoiceHandle);
            if (voice != NULL && voice->mBaseSamplerate > 0) {
                result = (double)voice->mOffset / voice->mBaseSamplerate;
            }
            aSoloud->unlockAudioMutex_internal();
            return result;
        }

        int regionWraps(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle) {
            int result = -1;
            aSoloud->lockAudioMutex_internal();
            RegionWavInstance *voice = regionVoice(aSoloud, aVoiceHandle);
            if (voice != NULL) result = (int)voice->mWraps;
            aSoloud->unlockAudioMutex_internal();
            return result;
        }

        double engineTime(SoLoud::Soloud *aSoloud) {
            aSoloud->lockAudioMutex_internal();
            double result = aSoloud->mStreamTime;
            aSoloud->unlockAudioMutex_internal();
            return result;
        }

        // How far ahead of the engine clock (mStreamTime) the buses a voice
        // plays on have mixed, in seconds. A bus is a voice of the bus it
        // plays on: it mixes its own voices when it is asked for a block of
        // SAMPLE_GRANULARITY frames, ahead of what is output. The delay of a
        // voice on a bus counts from there, not from mStreamTime. What a bus
        // mixed and did not hand out yet is what is left of its last block.
        static double mixedAhead(SoLoud::Soloud *aSoloud, unsigned int aBusHandle) {
            double ahead = 0;
            int depth = 0;
            // (0: the voice plays on the engine itself, ~0: on nothing yet)
            while (aBusHandle != 0 && aBusHandle != ~0u && depth < 16) {
                depth++;
                int ch = aSoloud->getVoiceFromHandle_internal(aBusHandle);
                if (ch < 0) break;
                SoLoud::AudioSourceInstance *bus = aSoloud->mVoice[ch];
                if (bus == NULL) break;
                if (bus->mLeftoverSamples > 0 && bus->mResampleData[0] != NULL && bus->mSamplerate > 0) {
                    double handed = (double)bus->mSrcOffset / (double)(1 << 20);
                    double left = SAMPLE_GRANULARITY - handed;
                    if (left > 0) ahead += left / bus->mSamplerate;
                }
                aBusHandle = bus->mBusHandle;
            }
            return ahead;
        }

        void startVoiceAt(SoLoud::Soloud *aSoloud, unsigned int aVoiceHandle, double aTime) {
            aSoloud->lockAudioMutex_internal();
            int ch = aSoloud->getVoiceFromHandle_internal(aVoiceHandle);
            if (ch >= 0) {
                // The delay counts from where the buses of the voice mixed to
                double now = aSoloud->mStreamTime + mixedAhead(aSoloud, aSoloud->mVoice[ch]->mBusHandle);
                double delay = (aTime - now) * aSoloud->mSamplerate;
                aSoloud->mVoice[ch]->mDelaySamples = delay > 0 ? (unsigned int)(delay + 0.5) : 0;
                aSoloud->setVoicePause_internal(ch, false);
            }
            aSoloud->unlockAudioMutex_internal();
        }

    }
}
