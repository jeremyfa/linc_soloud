//hxcpp include should be first
#include <hxcpp.h>

/*
 * The threading layer of SoLoud, with a `lockMutex` that suits a thread of
 * the haxe runtime.
 *
 * SoLoud holds its audio mutex while it mixes, so while it calls the
 * filters of a bus. A filter function written in haxe may allocate, and an
 * allocation may start a garbage collection, which waits for every other
 * haxe thread to stop at an allocation or inside a GC free zone. The main
 * thread calling any function of SoLoud at that time waits for the audio
 * mutex, which is neither: the collection waits for the main thread, which
 * waits for the mutex held by the thread that collects, forever.
 *
 * So, when the mutex is not free at once, a thread attached to the haxe
 * runtime waits for it inside a GC free zone (it touches nothing of the
 * haxe heap while it waits), and leaves the zone once it holds the mutex,
 * which waits for the end of a collection in progress. A thread that is not
 * attached to the haxe runtime, or that is already inside a GC free zone
 * (the audio thread when it starts mixing), locks as SoLoud does.
 *
 * The rest is SoLoud's own file, compiled as is: its `lockMutex` is given
 * another name, and the one the rest of SoLoud links against is defined
 * below.
 */

#define lockMutex lockMutexPlain
#include "../lib/soloud/src/core/soloud_thread.cpp"
#undef lockMutex

namespace SoLoud
{
	namespace Thread
	{
		void lockMutex(void *aHandle);

		static inline bool tryLockMutex(void *aHandle)
		{
#ifdef WINDOWS_VERSION
			return TryEnterCriticalSection((CRITICAL_SECTION*)aHandle) != 0;
#else
			return pthread_mutex_trylock((pthread_mutex_t*)aHandle) == 0;
#endif
		}

		void lockMutex(void *aHandle)
		{
			if (!aHandle)
				return;

			// Free: nothing to wait for
			if (tryLockMutex(aHandle))
				return;

#ifdef HXCPP_SINGLE_THREADED_APP
			lockMutexPlain(aHandle);
#else
			// TryGCFreeZone returns false when the thread is already inside a
			// zone. TryExitGCFreeZone is its counterpart: it only leaves a zone
			// the thread is in.
			bool zone = ((::hx::StackContext *)::hx::tlsStackContext) != 0 && ::hx::TryGCFreeZone();
			lockMutexPlain(aHandle);
			if (zone)
				::hx::TryExitGCFreeZone();
#endif
		}
	}
}
