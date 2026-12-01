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
 * The rest is SoLoud's own file, compiled as is: its `lockMutex` and its
 * `createMutex` are given another name, and the ones the rest of SoLoud
 * links against are defined below.
 */

#define lockMutex lockMutexPlain
#define createMutex createMutexPlain
#include "../lib/soloud/src/core/soloud_thread.cpp"
#undef lockMutex
#undef createMutex

namespace SoLoud
{
	namespace Thread
	{
		void lockMutex(void *aHandle);

		void * createMutex();

		/*
		 * A mutex the thread that holds it can take again: a batch of audio
		 * calls holds the audio mutex from its first call to its last one
		 * (see `linc::soloud::batchBegin`), and each of these calls takes
		 * it as it always does. A critical section of Windows already
		 * allows it, a pthread mutex has to be asked to.
		 */
		void * createMutex()
		{
#ifdef WINDOWS_VERSION
			return createMutexPlain();
#else
			pthread_mutex_t *mutex = new pthread_mutex_t;

			pthread_mutexattr_t attr;
			pthread_mutexattr_init(&attr);
			pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);

			pthread_mutex_init(mutex, &attr);
			pthread_mutexattr_destroy(&attr);

			return (void*)mutex;
#endif
		}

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
