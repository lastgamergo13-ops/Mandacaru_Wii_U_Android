#include <thread>
#include "Common/Tuning.h"
#include <chrono>
#include "Cafe/OS/common/OSCommon.h"
#include "Cafe/HW/Espresso/PPCCallback.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/RPL/rpl_symbol_storage.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Common/DiagnosticsFlags.h"
#if defined(__ANDROID__)
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>
#include <thread>
#include <chrono>
#include <mutex>
#include <vector>
#include "Common/AndroidCpuAffinity.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"
// contadores de audio definidos em audio/CubebAPI.cpp (escopo global, fora do namespace coreinit)
extern std::atomic<uint32> g_diagAudioPeak, g_diagAudioCallbacks, g_diagAudioSilentCallbacks;
void AndroidRequestFrameProbe(); // definido em Cafe/HW/Latte/Renderer/Renderer.cpp
std::string LCDiag_GetRecentOps(uint32 maxEntries, uint32& lastStoreDst, uint32& lastStoreSrc, uint32& lastStoreBlocks); // coreinit_LockedCache.cpp
std::string LCDiag_AnalyzeClobber(uint32 crashThread); // coreinit_LockedCache.cpp
#endif
#include "Cafe/OS/libs/coreinit/coreinit_Time.h"
#include "Cafe/OS/libs/coreinit/coreinit_Alarm.h"
#include "Cafe/OS/libs/coreinit/coreinit_GHS.h"
#include "Cafe/OS/libs/snd_core/ax.h"
#include "Cafe/HW/Espresso/Debugger/GDBStub.h"
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"

#include "util/helpers/Semaphore.h"
#include "util/helpers/ConcurrentQueue.h"
#include "util/Fiber/Fiber.h"

#include "util/helpers/helpers.h"

#if defined(__ANDROID__)
#include "Common/ExceptionHandler/ExceptionHandler.h"
#endif

#ifdef __arm64__
#if defined(__clang__)
#include <arm_acle.h>
#elif defined(_MSC_VER)
#include <intrin.h>
#endif
#endif

static void ConfigureHostFloatingPointEnvironment()
{
#if defined(ARCH_X86_64)
	_mm_setcsr(_mm_getcsr() | 0x8000);
#elif defined(__arm64__)
	// enable flush-to-zero and preserve NaN signs and payloads (FZ=1, DN=0)
#if defined(__clang__)
	__arm_wsr64("fpcr", (__arm_rsr64("fpcr") | (1 << 24)) & ~(1 << 25));
#elif defined(__GNUC__)
	__builtin_aarch64_set_fpcr((__builtin_aarch64_get_fpcr() | (1 << 24)) & ~(1 << 25));
#elif defined(_MSC_VER)
	_WriteStatusReg(ARM64_FPCR, (_ReadStatusReg(ARM64_FPCR) | (1 << 24)) & ~(1 << 25));
#endif
#endif
}

SlimRWLock srwlock_activeThreadList;

// public list of active threads
MPTR activeThread[256];
sint32 activeThreadCount = 0;

void nnNfp_update();

namespace coreinit
{
#ifdef __arm64__
	void __OSFiberThreadEntry(uint32, uint32);
#else
	void __OSFiberThreadEntry(void* thread);
#endif
	void __OSAddReadyThreadToRunQueue(OSThread_t* thread);
	void __OSRemoveThreadFromRunQueues(OSThread_t* thread);
};

namespace coreinit
{
	// scheduler state
	std::atomic<bool> sSchedulerActive;
	std::vector<std::thread> sSchedulerThreads;
	std::mutex sSchedulerStateMtx;

	CafeStaticVar<OSThreadQueue> g_activeThreadQueue{coreinit::g_coreinitStaticData}; // list of all threads (can include non-detached inactive threads)

	CafeStaticVar<OSThreadQueue, 3> g_coreRunQueue{coreinit::g_coreinitStaticData};
	CounterSemaphore g_coreRunQueueThreadCount[3];

	bool g_isMulticoreMode;

	thread_local uint32 t_assignedCoreIndex;
	thread_local Fiber* t_schedulerFiber;
#if defined(__ANDROID__)
	// V11.56: no Android cada fiber e uma pthread propria, entao um thread_local preenchido so na thread ORIGINAL de cada core
	// (OSSchedulerCoreEmulationThread) fica nulo dentro dos fibers (idle e threads PPC). O caminho de desligamento chama
	// Fiber::Switch(*t_schedulerFiber) de dentro desses fibers -> desreferencia nula (crash/trava ao parar o jogo; o app morre ou
	// fica preso e a proxima abertura falha). Guardamos o fiber do scheduler por core em um array global e escolhemos pelo core
	// atual (t_assignedCoreIndex e mantido corretamente em cada fiber). No modo de 1 core so existe o indice 0.
	Fiber* g_schedulerFiberPerCore[3]{};
	inline Fiber* GetSchedulerFiber()
	{
		Fiber* f = g_schedulerFiberPerCore[g_isMulticoreMode ? (t_assignedCoreIndex % 3) : 0];
		if (!f)
			f = t_schedulerFiber; // thread original do core: o TLS e valido
		return f;
	}
#else
	inline Fiber* GetSchedulerFiber() { return t_schedulerFiber; }
#endif

#if defined(__ANDROID__)
	// CORRECAO (crash do Watch Dogs, modo 1 core): no modo de 1 core existe UMA so thread de scheduler e UM so fiber idle (indice 0).
	// A thread PPC pode ter selectedCore 1 ou 2 (o rodizio _coreCounter), mas g_idleLoopFiber[1]/[2] e g_schedulerFiberPerCore[1]/[2]
	// sao nulos -> Fiber::Switch(*nullptr) -> SIGSEGV no endereco 0. Por isso o indice "de host" usado pelo scheduler e sempre 0 em 1 core.
	inline uint32 AndroidHostCoreIndex(uint32 selectedCore)
	{
		return g_isMulticoreMode ? selectedCore : 0;
	}
#endif

	struct OSHostThread
	{
		OSHostThread(OSThread_t* thread) : m_thread(thread), m_fiber((void(*)(void*))__OSFiberThreadEntry, this, this)
		{
			// Mandacaru: marca a instancia PPC com a thread dona (ver PPCState.h / OSGetCurrentThread)
			ppcInstance.ownerOSThread = thread;
			ppcInstance.ownerOSThreadMagic = PPCInterpreter_t::kOwnerOSThreadMagic;
		}

		~OSHostThread() = default;

		OSThread_t* m_thread;
		Fiber m_fiber;
		// padding (used as stack memory in recompiler)
		uint8  padding[1024 * 128];
		PPCInterpreter_t ppcInstance;
		uint32 selectedCore;
	};

	std::unordered_map<OSThread_t*, OSHostThread*> s_threadToFiber;

	bool __CemuIsMulticoreMode()
	{
		return g_isMulticoreMode;
	}

	// create host thread (fiber) that will be used to run the PPC instance
	// note that host threads are fibers and not actual threads
	void __OSCreateHostThread(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		cemu_assert_debug(s_threadToFiber.find(thread) == s_threadToFiber.end());

		OSHostThread* hostThread = new OSHostThread(thread);
		s_threadToFiber.emplace(thread, hostThread);
	}

	// delete host thread
	void __OSDeleteHostThread(OSThread_t* thread)
	{
		static OSHostThread* _deleteQueue = nullptr;
		cemu_assert_debug(__OSHasSchedulerLock());

		if (_deleteQueue)
		{
			delete _deleteQueue;
			_deleteQueue = nullptr;
		}

		// delete with a delay (using queue of length 1)
		// since the fiber might still be in use right now we have to delay the deletion

		auto hostThread = s_threadToFiber[thread];
		s_threadToFiber.erase(thread);
		_deleteQueue = hostThread;
	}


	// add thread to active queue
	void __OSActivateThread(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());

		g_activeThreadQueue->addThread(thread, &thread->activeThreadChain); // todo - check if thread already in queue

		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);

		srwlock_activeThreadList.LockWrite();
		bool alreadyActive = false;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == threadMPTR)
			{
				cemu_assert_debug(false); // should not happen
				alreadyActive = true;
			}
		}
		if (alreadyActive == false)
		{
			activeThread[activeThreadCount] = threadMPTR;
			activeThreadCount++;
		}

		__OSCreateHostThread(thread);

		srwlock_activeThreadList.UnlockWrite();
	}

	// remove thread from active queue. Reset id and state
	void __OSDeactivateThread(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());

		// remove thread from active thread list
		MPTR t = memory_getVirtualOffsetFromPointer(thread);
		srwlock_activeThreadList.LockWrite();
		bool noHit = true;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == t)
			{
				activeThread[i] = activeThread[activeThreadCount - 1];
				activeThreadCount--;
				noHit = false;
				break;
			}
		}
		cemu_assert_debug(noHit == false);
		srwlock_activeThreadList.UnlockWrite();
		
		g_activeThreadQueue->removeThread(thread, &thread->activeThreadChain); // todo - check if thread in queue
		
		cemu_assert_debug(thread->state == OSThread_t::THREAD_STATE::STATE_NONE);
		thread->id = 0x8000;

		__OSTLSFreeForThread(thread);
		__OSDeleteHostThread(thread);
	}

	bool __OSIsThreadActive(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);
		srwlock_activeThreadList.LockWrite();
		bool isRunable = false;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == threadMPTR)
			{
				srwlock_activeThreadList.UnlockWrite();
				return true;
			}
		}
		srwlock_activeThreadList.UnlockWrite();
		return false;
	}

	// thread
	OSThread_t* __currentCoreThread[3] = {};

#if defined(__ANDROID__)
	// ---- Mandacaru (diagnostico + correcao): thread atual por nucleo ----
	// Anel com as ultimas alteracoes do slot __currentCoreThread[nucleo] (quem trocou, de qual thread para qual, em que pthread).
	// Impresso no log de crash por AndroidCrashDumpScheduler(). As funcoes sao definidas mais abaixo (usam helpers do vigia).
	struct AndroidSchedEvent
	{
		uint64 ns = 0;          // relogio monotonico (ns)
		uint32 core = 0;        // nucleo cujo slot mudou
		uint32 oldThread = 0;   // MPTR da thread que estava no slot
		uint32 newThread = 0;   // MPTR da thread que passou a ocupar o slot (0 = slot limpo)
		uint32 callerOwner = 0; // MPTR da thread dona da instancia PPC que executou a troca (0 = sem instancia)
		uint32 callerUPIR = 99; // UPIR da instancia PPC de quem executou a troca (99 = sem instancia)
		sint32 tid = 0;          // tid do host que executou a troca
		uint32 flags = 0;       // 1 = slot ja estava ocupado por OUTRA thread, 2 = limpou o slot de OUTRA thread
	};
	static constexpr uint32 kAndroidSchedRingSize = 512;
	static AndroidSchedEvent s_androidSchedRing[kAndroidSchedRingSize];
	static std::atomic<uint32> s_androidSchedRingPos{0};
	static std::atomic<uint32> s_androidThreadMismatchCount{0};
	static std::atomic<uint32> s_androidSlotConflictCount{0};
	static void AndroidRecordSchedEvent(uint32 coreIndex, OSThread_t* oldThread, OSThread_t* newThread);
	static void AndroidReportThreadMismatch(PPCInterpreter_t* inst, OSThread_t* slotThread, OSThread_t* ownThread);
#endif

	void OSSetCurrentThread(uint32 coreIndex, OSThread_t* thread)
	{
		if (coreIndex < 3)
		{
#if defined(__ANDROID__)
			AndroidRecordSchedEvent(coreIndex, __currentCoreThread[coreIndex], thread);
#endif
			__currentCoreThread[coreIndex] = thread;
		}
	}

	OSThread_t* OSGetCurrentThread()
	{
		PPCInterpreter_t* currentInstance = PPCInterpreter_getCurrentInstance();
		if (currentInstance == nullptr)
			return nullptr;
		OSThread_t* slotThread = __currentCoreThread[currentInstance->spr.UPIR];
#if defined(__ANDROID__)
		// CORRECAO (crashes do Watch Dogs): no Android cada thread do jogo e uma pthread propria e o "thread atual" do nucleo vive num slot
		// global. Se o slot estiver nulo/errado enquanto a thread RODA (visto nos logs: nucleos 0/2 nulos com codigo do jogo executando),
		// OSLockMutex gravava owner=nullptr (ou o dono errado): dois threads entravam juntos no alocador do jogo (pool corrompido) e
		// o jogo recebia OSGetCurrentThread()==NULL (ponteiro nulo + 0x494 = area crt do OSThread). A instancia PPC corrente pertence
		// a UMA unica thread do jogo, entao ela e a fonte de verdade.
		if (currentInstance->ownerOSThreadMagic == PPCInterpreter_t::kOwnerOSThreadMagic)
		{
			OSThread_t* ownThread = static_cast<OSThread_t*>(currentInstance->ownerOSThread);
			if (ownThread != nullptr && ownThread != slotThread)
			{
				AndroidReportThreadMismatch(currentInstance, slotThread, ownThread);
				return ownThread;
			}
		}
#endif
		return slotThread;
	}

	void threadEntry(PPCInterpreter_t* hCPU)
	{
		OSThread_t* currentThread = coreinit::OSGetCurrentThread();
		uint32 r3 = hCPU->gpr[3];
		uint32 r4 = hCPU->gpr[4];
		uint32 lr = hCPU->spr.LR;

		// cpp exception init callback
		//const uint32 im = OSDisableInterrupts(); -> on an actual Wii U interrupts are disabled for this callback, but there are games that yield the thread in the callback (see Angry Birds Star Wars)
		if (gCoreinitData->__cpp_exception_init_ptr != MPTR_NULL)
		{
			PPCCoreCallback(_swapEndianU32(gCoreinitData->__cpp_exception_init_ptr), &currentThread->crt.eh_globals);
		}
		//OSRestoreInterrupts(im);
		// forward to thread entrypoint
		hCPU->spr.LR = lr;
		hCPU->gpr[3] = r3;
		hCPU->gpr[4] = r4;
		hCPU->instructionPointer = currentThread->entrypoint.GetMPTR();
	}

	void coreinitExport_OSExitThreadDepr(PPCInterpreter_t* hCPU);

	void __OSInitContext(OSContext_t* ctx, MEMPTR<void> initialIP, MEMPTR<void> initialStackPointer)
	{
		ctx->SetContextMagic();
		ctx->gpr[0] = 0; // r0 is left uninitialized on console?
		for(auto& it : ctx->gpr)
			it = 0;
		ctx->gpr[1] = _swapEndianU32(initialStackPointer.GetMPTR());
		ctx->gpr[2] = _swapEndianU32(RPLLoader_GetSDA2Base());
		ctx->gpr[13] = _swapEndianU32(RPLLoader_GetSDA1Base());
		ctx->srr0 = initialIP.GetMPTR();
		ctx->cr = 0;
		ctx->ukn0A8 = 0;
		ctx->ukn0AC = 0;
		ctx->gqr[0] = 0;
		ctx->gqr[1] = 0;
		ctx->gqr[2] = 0;
		ctx->gqr[3] = 0;
		ctx->gqr[4] = 0;
		ctx->gqr[5] = 0;
		ctx->gqr[6] = 0;
		ctx->gqr[7] = 0;
		ctx->dsi_dar = 0;
		ctx->srr1 = 0x9032;
		ctx->xer = 0;
		ctx->dsi_dsisr = 0;
		ctx->upir = 0;
		ctx->boostCount = 0;
		ctx->state = 0;
		for(auto& it : ctx->coretime)
			it = 0;
		ctx->starttime = 0;
		ctx->ghs_errno = 0;
		ctx->upmc1 = 0;
		ctx->upmc2 = 0;
		ctx->upmc3 = 0;
		ctx->upmc4 = 0;
		ctx->ummcr0 = 0;
		ctx->ummcr1 = 0;
	}

	void __OSThreadInit(OSThread_t* thread, MEMPTR<void> entrypoint, uint32 argInt, MEMPTR<void> argPtr, MEMPTR<void> stackTop, uint32 stackSize, sint32 priority, uint32 upirCoreIndex, OSThread_t::THREAD_TYPE threadType)
	{
		thread->effectivePriority = priority;
		thread->type = threadType;
		thread->basePriority = priority;
		thread->SetThreadMagic();
		thread->id = 0x8000;
		thread->waitAlarm = nullptr;
		thread->entrypoint = entrypoint;
		thread->quantumTicks = 0;
		if(entrypoint)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_READY;
			thread->suspendCounter = 1;
		}
		else
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			thread->suspendCounter = 0;
		}
		thread->exitValue = (uint32)-1;
		thread->requestFlags = OSThread_t::REQUEST_FLAG_BIT::REQUEST_FLAG_NONE;
		thread->pendingSuspend = 0;
		thread->suspendResult = 0xFFFFFFFF;
		thread->coretimeSumQuantumStart = 0;
		thread->deallocatorFunc = nullptr;
		thread->cleanupCallback = nullptr;
		thread->waitingForFastMutex = nullptr;
		thread->stateFlags = 0;
		thread->waitingForMutex = nullptr;
		memset(&thread->crt, 0, sizeof(thread->crt));
		static_assert(sizeof(thread->crt) == 0x1D8);
		thread->tlsBlocks = nullptr;
		thread->numAllocatedTLSBlocks = 0;
		thread->tlsStatus = 0;
		OSInitThreadQueueEx(&thread->joinQueue, thread);
		OSInitThreadQueueEx(&thread->suspendQueue, thread);
		thread->mutexQueue.ukn08 = thread;
		thread->mutexQueue.ukn0C = 0;
		thread->mutexQueue.tail = nullptr;
		thread->mutexQueue.head = nullptr;
		thread->ownedFastMutex.next = nullptr;
		thread->ownedFastMutex.prev = nullptr;
		thread->contendedFastMutex.next = nullptr;
		thread->contendedFastMutex.prev = nullptr;

		MEMPTR<void> alignedStackTop{MEMPTR<void>(stackTop).GetMPTR() & 0xFFFFFFF8};
		MEMPTR<uint32be> alignedStackTop32{alignedStackTop};
		alignedStackTop32[-1] = 0;
		alignedStackTop32[-2] = 0;

		__OSInitContext(&thread->context, MEMPTR<void>(PPCInterpreter_makeCallableExportDepr(threadEntry)), (void*)(alignedStackTop32.GetPtr() - 2));
		thread->stackBase = stackTop; // without alignment
		thread->stackEnd = ((uint8*)stackTop.GetPtr() - stackSize);
		thread->context.upir = upirCoreIndex;
		thread->context.lr = _swapEndianU32(PPCInterpreter_makeCallableExportDepr(coreinitExport_OSExitThreadDepr));
		thread->context.gpr[3] = _swapEndianU32(argInt);
		thread->context.gpr[4] = _swapEndianU32(argPtr.GetMPTR());

		*(uint32be*)((uint8*)stackTop.GetPtr() - stackSize) = 0xDEADBABE;
		thread->alarmRelatedUkn = 0;
		for(auto& it : thread->specificArray)
			it = nullptr;
		thread->context.fpscr.fpscr = 4;
		for(sint32 i=0; i<32; i++)
		{
			thread->context.fp_ps0[i] = 0.0;
			thread->context.fp_ps1[i] = 0.0;
		}
		thread->context.gqr[2] = 0x40004;
		thread->context.gqr[3] = 0x50005;
		thread->context.gqr[4] = 0x60006;
		thread->context.gqr[5] = 0x70007;

		for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			thread->context.coretime[i] = 0;

		// currentRunQueue and waitQueueLink is not initialized by COS and instead overwritten without validation
		// since we already have integrity checks in other functions, lets initialize it here
		for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			thread->currentRunQueue[i] = nullptr;
		thread->waitQueueLink.prev = nullptr;
		thread->waitQueueLink.next = nullptr;

		thread->wakeTimeRelatedUkn2 = 0;
		thread->wakeUpCount = 0;
		thread->wakeUpTime = 0;
		thread->wakeTimeRelatedUkn1 = 0x7FFFFFFFFFFFFFFF;
		thread->quantumTicks = 0;
		thread->coretimeSumQuantumStart = 0;
		thread->totalCycles = 0;

		for(auto& it : thread->padding68C)
			it = 0;
	}

	void SetThreadAffinityToCore(OSThread_t* thread, uint32 coreIndex)
	{
		cemu_assert_debug(coreIndex < 3);
		thread->attr &= ~(OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE0 | OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE1 | OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE2 | OSThread_t::ATTR_BIT::ATTR_UKN_010);
		thread->context.affinity &= 0xFFFFFFF8;
		if (coreIndex == 0)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE0;
			thread->context.affinity |= (1<<0);
		}
		else if (coreIndex == 1)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE1;
			thread->context.affinity |= (1<<1);
		}
		else // if (coreIndex == 2)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE2;
			thread->context.affinity |= (1<<2);
		}
	}

	void __OSCreateThreadOnActiveThreadWorkaround(OSThread_t* thread)
	{
		__OSLockScheduler();
		bool isThreadStillActive = __OSIsThreadActive(thread);
		if (isThreadStillActive)
		{
			// workaround for games that restart threads before they correctly entered stopped/moribund state
			// seen in Fast Racing Neo at boot (0x020617BC OSCreateThread)
			cemuLog_log(LogType::Force, "Game attempting to re-initialize existing thread");
			while ((thread->state == OSThread_t::THREAD_STATE::STATE_READY || thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING) && thread->suspendCounter == 0)
			{
				// wait for thread to finish
				__OSUnlockScheduler();
				OSSleepTicks(ESPRESSO_TIMER_CLOCK / 2000); // sleep 0.5ms
				__OSLockScheduler();
			}
			if (__OSIsThreadActive(thread) && thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
			{
				cemuLog_log(LogType::Force, "Calling OSCreateThread() on thread which is still active (Thread exited without detached flag). Forcing OSDetachThread()...");
				__OSUnlockScheduler();
				OSDetachThread(thread);
				__OSLockScheduler();
			}

		}
		cemu_assert_debug(__OSIsThreadActive(thread) == false);
		__OSUnlockScheduler();
	}

	bool __OSCreateThreadInternal2(OSThread_t* thread, MEMPTR<void> entrypoint, uint32 argInt, MEMPTR<void> argPtr, MEMPTR<void> stackBase, uint32 stackSize, sint32 priority, uint32 attrBits, OSThread_t::THREAD_TYPE threadType)
	{
		__OSCreateThreadOnActiveThreadWorkaround(thread);
		OSThread_t* currentThread = OSGetCurrentThread();
		if (priority < 0 || priority >= 32)
		{
			cemuLog_log(LogType::APIErrors, "OSCreateThreadInternal: Thread priority must be in range 0-31");
			return false;
		}
		if (threadType == OSThread_t::THREAD_TYPE::TYPE_IO)
		{
			priority = priority + 0x20;
		}
		else if (threadType == OSThread_t::THREAD_TYPE::TYPE_APP)
		{
			priority = priority + 0x40;
		}
		if(attrBits >= 0x20 || stackBase == nullptr || stackSize == 0)
		{
			cemuLog_logDebug(LogType::APIErrors, "OSCreateThreadInternal: Invalid attributes, stack base or size");
			return false;
		}
		uint32 im = OSDisableInterrupts();
		__OSLockScheduler(thread);

		uint32 coreIndex = PPCInterpreter_getCurrentInstance() ? OSGetCoreId() : 1;
		__OSThreadInit(thread, entrypoint, argInt, argPtr, stackBase, stackSize, priority, coreIndex, threadType);
		thread->threadName = nullptr;
		thread->context.affinity = attrBits & 7;
		thread->attr = attrBits;
		if ((attrBits & 7) == 0) // if no explicit affinity is given, use the current core
			SetThreadAffinityToCore(thread, OSGetCoreId());
		if(currentThread)
		{
			for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			{
				thread->dsiCallback[i] = currentThread->dsiCallback[i];
				thread->isiCallback[i] = currentThread->isiCallback[i];
				thread->programCallback[i] = currentThread->programCallback[i];
				thread->perfMonCallback[i] = currentThread->perfMonCallback[i];
				thread->alignmentExceptionCallback[i] = currentThread->alignmentExceptionCallback[i];
			}
			thread->context.srr1 = thread->context.srr1 | (currentThread->context.srr1 & 0x900);
			thread->context.fpscr.fpscr = thread->context.fpscr.fpscr | (currentThread->context.fpscr.fpscr & 0xF8);
		}
		else
		{
			for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			{
				thread->dsiCallback[i] = 0;
				thread->isiCallback[i] = 0;
				thread->programCallback[i] = 0;
				thread->perfMonCallback[i] = 0;
				thread->alignmentExceptionCallback[i] = nullptr;
			}
		}
		if (entrypoint)
		{
			thread->id = 0x8000;
			__OSActivateThread(thread); // also handles adding the thread to g_activeThreadQueue
		}
		__OSUnlockScheduler(thread);
		OSRestoreInterrupts(im);
		// recompile entry point function
		if (entrypoint)
			PPCRecompiler_recompileIfUnvisited(entrypoint.GetMPTR());
		return true;
	}

#if defined(__ANDROID__)
	// DIAGNOSTICO: vigia (thread do host) que consulta enderecos da memoria do Wii U a cada ~300us e registra quando o valor MUDA,
	// junto com os nomes das threads PPC que estavam rodando em cada nucleo nesse instante. Serve para descobrir QUANDO (e por quem)
	// um ponteiro global do jogo e preenchido - ou se ele nunca chega a ser preenchido antes do crash.
	static bool AndroidWatchReadU32(uint32 ppcAddr, uint32& out)
	{
		if (!memory_base)
			return false;
		uint32 raw = 0;
		struct iovec local = { &raw, sizeof(raw) };
		struct iovec remote = { (void*)((uintptr_t)memory_base + ppcAddr), sizeof(raw) };
		long n = syscall(SYS_process_vm_readv, (long)getpid(), &local, 1L, &remote, 1L, 0L);
		if (n != (long)sizeof(raw))
			return false;
		out = _swapEndianU32(raw);
		return true;
	}

	// le um bloco de memoria do Wii U (bytes crus, big-endian) sem derrubar o processo se a pagina nao estiver acessivel
	static bool AndroidWatchReadBlock(uint32 ppcAddr, void* out, size_t bytes)
	{
		if (!memory_base)
			return false;
		struct iovec local = { out, bytes };
		struct iovec remote = { (void*)((uintptr_t)memory_base + ppcAddr), bytes };
		long n = syscall(SYS_process_vm_readv, (long)getpid(), &local, 1L, &remote, 1L, 0L);
		return n == (long)bytes;
	}

	static const char* AndroidWatchThreadName(OSThread_t* t)
	{
		if (!t)
			return "-";
		return t->threadName.GetMPTR() != 0 ? t->threadName.GetPtr() : "?";
	}

	static OSThread_t* AndroidInstanceOwner(PPCInterpreter_t* inst)
	{
		if (!inst || inst->ownerOSThreadMagic != PPCInterpreter_t::kOwnerOSThreadMagic)
			return nullptr;
		return static_cast<OSThread_t*>(inst->ownerOSThread);
	}

	// Registra no anel cada alteracao do slot "thread atual do nucleo" e alerta (ate 40x) quando ela e anormal:
	//  - uma thread e carregada num nucleo cujo slot AINDA aponta para outra thread (dois fibers ativos no mesmo nucleo);
	//  - uma thread limpa o slot que pertence a outra thread.
	static void AndroidRecordSchedEvent(uint32 coreIndex, OSThread_t* oldThread, OSThread_t* newThread)
	{
		PPCInterpreter_t* inst = PPCInterpreter_getCurrentInstance();
		OSThread_t* callerOwner = AndroidInstanceOwner(inst);
		const uint32 pos = s_androidSchedRingPos.fetch_add(1, std::memory_order_relaxed);
		AndroidSchedEvent& e = s_androidSchedRing[pos % kAndroidSchedRingSize];
		e.ns = (uint64)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		e.core = coreIndex;
		e.oldThread = oldThread ? memory_getVirtualOffsetFromPointer(oldThread) : 0u;
		e.newThread = newThread ? memory_getVirtualOffsetFromPointer(newThread) : 0u;
		e.callerOwner = callerOwner ? memory_getVirtualOffsetFromPointer(callerOwner) : 0u;
		e.callerUPIR = inst ? (uint32)inst->spr.UPIR : 99u;
		e.tid = (sint32)syscall(SYS_gettid);
		e.flags = 0;
		if (newThread && oldThread && newThread != oldThread)
			e.flags = 1;
		else if (!newThread && oldThread && callerOwner && callerOwner != oldThread)
			e.flags = 2;
		if (e.flags != 0)
		{
			const uint32 n = s_androidSlotConflictCount.fetch_add(1, std::memory_order_relaxed);
			if (n < 40)
			{
				cemuLog_log(LogType::Force, "[Escalonador] ALERTA #{}: {} | nucleo={} slot_antes=\"{}\"({:08x}) slot_depois=\"{}\"({:08x}) | quem fez: dona_da_instancia=\"{}\"({:08x}) UPIR={} tid={}",
					n + 1,
					e.flags == 1 ? "thread carregada em nucleo cujo slot ainda aponta para OUTRA thread (dois fibers ativos no mesmo nucleo)" : "slot do nucleo limpo por uma thread que NAO era a dona dele",
					coreIndex, AndroidWatchThreadName(oldThread), e.oldThread, AndroidWatchThreadName(newThread), e.newThread,
					AndroidWatchThreadName(callerOwner), e.callerOwner, e.callerUPIR, e.tid);
			}
		}
	}

	// OSGetCurrentThread() achou o slot do nucleo diferente da thread dona da instancia PPC corrente: devolvemos a dona (correcao)
	// e registramos com todos os detalhes (ate 30 vezes, depois 1 a cada 1024).
	static void AndroidReportThreadMismatch(PPCInterpreter_t* inst, OSThread_t* slotThread, OSThread_t* ownThread)
	{
		const uint32 n = s_androidThreadMismatchCount.fetch_add(1, std::memory_order_relaxed);
		if (n >= 30 && (n & 1023) != 0)
			return;
		cemuLog_log(LogType::Force, "[Escalonador] OSGetCurrentThread CORRIGIDO #{}: slot do nucleo UPIR={} dizia \"{}\"({:08x}) mas a instancia PPC pertence a \"{}\"({:08x}) | tid={} IP={:08x} LR={:08x} | slots: n0=\"{}\" n1=\"{}\" n2=\"{}\"",
			n + 1, (uint32)inst->spr.UPIR, AndroidWatchThreadName(slotThread), slotThread ? memory_getVirtualOffsetFromPointer(slotThread) : 0u,
			AndroidWatchThreadName(ownThread), memory_getVirtualOffsetFromPointer(ownThread), (sint32)syscall(SYS_gettid), inst->instructionPointer, inst->spr.LR,
			AndroidWatchThreadName(__currentCoreThread[0]), AndroidWatchThreadName(__currentCoreThread[1]), AndroidWatchThreadName(__currentCoreThread[2]));
	}

	static std::string AndroidWatchGuestState(OSThread_t* thread); // definida mais abaixo

	// Nome seguro (copia limitada, confere o mapeamento) de uma thread a partir do endereco do Wii U; "-" se 0, "?" se invalido.
	static std::string AndroidNameFromMptr(uint32 mptr)
	{
		if (mptr == 0)
			return "-";
		if (mptr < 0x01000000u || mptr >= 0x50000000u || !memory_isAddressRangeAccessible(mptr, sizeof(OSThread_t)))
			return "?";
		return __OSSafeThreadName(MEMPTR<OSThread_t>(mptr).GetPtr());
	}

	// Chamado pelo handler de crash (ExceptionHandler_posix.cpp). Usa so leituras - nunca bloqueia nem aloca alem do fmt.
	void AndroidCrashDumpScheduler(PPCInterpreter_t* hCPU)
	{
		CrashLog_WriteLine("[Escalonador] --- thread atual por nucleo no instante do crash ---");
		for (uint32 i = 0; i < 3; i++)
		{
			OSThread_t* t = __currentCoreThread[i];
			CrashLog_WriteLine(fmt::format("[Escalonador]   slot do nucleo {}: \"{}\" ({:08x})", i, AndroidWatchThreadName(t), t ? memory_getVirtualOffsetFromPointer(t) : 0u));
		}
		if (hCPU)
		{
			OSThread_t* owner = AndroidInstanceOwner(hCPU);
			const uint32 upir = (uint32)hCPU->spr.UPIR;
			OSThread_t* slot = upir < 3 ? __currentCoreThread[upir] : nullptr;
			CrashLog_WriteLine(fmt::format("[Escalonador]   thread que crashou: dona da instancia PPC=\"{}\" ({:08x}) | UPIR={} | slot desse nucleo=\"{}\" -> {}",
				AndroidWatchThreadName(owner), owner ? memory_getVirtualOffsetFromPointer(owner) : 0u, upir, AndroidWatchThreadName(slot),
				owner == nullptr ? "dona desconhecida" : (owner == slot ? "slot CORRETO" : "slot ERRADO/NULO (esta e a causa provavel: OSGetCurrentThread devolveria outra thread)")));
		}
		if (hCPU)
		{
			OSThread_t* ownerForLc = AndroidInstanceOwner(hCPU);
			CrashLog_WriteLine(fmt::format("[LockedCache] analise de sobreposicao: {}", LCDiag_AnalyzeClobber(ownerForLc ? memory_getVirtualOffsetFromPointer(ownerForLc) : 0)));
		}
		CrashLog_WriteLine(fmt::format("[Escalonador]   OSGetCurrentThread corrigidos: {} | conflitos de slot detectados: {}",
			s_androidThreadMismatchCount.load(), s_androidSlotConflictCount.load()));
		const uint32 total = s_androidSchedRingPos.load();
		const uint32 count = std::min<uint32>(total, 64);
		if (count == 0)
			return;
		const uint64 lastNs = s_androidSchedRing[(total - 1) % kAndroidSchedRingSize].ns;
		CrashLog_WriteLine(fmt::format("[Escalonador]   ultimas {} trocas do slot de nucleo (de {}; a mais recente por ultimo; tempo = ms antes da ultima):", count, total));
		for (uint32 k = total - count; k < total; k++)
		{
			const AndroidSchedEvent& e = s_androidSchedRing[k % kAndroidSchedRingSize];
			CrashLog_WriteLine(fmt::format("[Escalonador]     #{} -{:.3f}ms nucleo={} {:08x}\"{}\" -> {:08x}\"{}\" | quem: dona={:08x}\"{}\" UPIR={} tid={}{}",
				k, (double)(lastNs - e.ns) / 1.0e6, e.core, e.oldThread, AndroidNameFromMptr(e.oldThread), e.newThread, AndroidNameFromMptr(e.newThread),
				e.callerOwner, AndroidNameFromMptr(e.callerOwner), e.callerUPIR, e.tid,
				e.flags == 1 ? "  <-- SLOT JA OCUPADO POR OUTRA THREAD" : (e.flags == 2 ? "  <-- LIMPOU SLOT DE OUTRA THREAD" : "")));
		}
	}

	// Mandacaru: foto de TODAS as threads do jogo no instante do crash (nome, estado, prioridade, afinidade, em que nucleo rodava, PC/LR com
	// nome de funcao e pilha de chamadas). Mostra o que as OUTRAS threads faziam (ex.: quem fechava o video enquanto outra terminava o quadro).
	void AndroidCrashDumpAllThreads()
	{
		CrashLog_WriteLine(fmt::format("[Threads] --- todas as threads do jogo no instante do crash ({} ativas) ---", activeThreadCount));
		const sint32 n = std::min<sint32>(activeThreadCount, 128);
		for (sint32 i = 0; i < n; i++)
		{
			const uint32 mptr = activeThread[i];
			if (mptr < 0x01000000u || mptr >= 0x50000000u || !memory_isAddressRangeAccessible(mptr, sizeof(OSThread_t)))
				continue;
			OSThread_t* t = MEMPTR<OSThread_t>(mptr).GetPtr();
			const uint32 state = (uint32)(uint8)t->state.value();
			const char* stateName = state == 1 ? "pronta" : (state == 2 ? "RODANDO" : (state == 4 ? "esperando" : (state == 8 ? "encerrada" : "?")));
			sint32 slotCore = -1;
			for (sint32 c = 0; c < 3; c++)
				if (__currentCoreThread[c] == t)
					slotCore = c;
			CrashLog_WriteLine(fmt::format("[Threads]   #{} {:08x} estado={} suspensa={} prio={}/{} afinidade={:03b} no_nucleo={} | {}", i, mptr, stateName,
				(sint32)t->suspendCounter, (sint32)t->effectivePriority, (sint32)t->basePriority, (uint32)t->context.affinity & 7, slotCore, AndroidWatchGuestState(t)));
		}
	}

	// Estado PPC (IP, LR e cadeia de retornos da pilha) da thread que roda num nucleo. Usado pelo vigia no instante em que um ponteiro
	// do alocador do jogo vira lixo: mostra QUEM (que funcao do jogo) estava rodando, p.ex. o chamador do free()/malloc().
	// "<funcao+offset>" do codigo do jogo/bibliotecas para um endereco PPC (vazio se nao ha simbolo)
	static std::string AndroidWatchSym(uint32 addr)
	{
		RPLStoredSymbol* sym = rplSymbolStorage_getByClosestAddress(addr);
		if (!sym || !sym->symbolName || addr < sym->address || addr - sym->address > 0x4000)
			return std::string();
		return fmt::format("<{}+0x{:x}>", (const char*)sym->symbolName, addr - sym->address);
	}

	static std::string AndroidWatchGuestState(OSThread_t* thread)
	{
		if (!thread)
			return "-";
		auto it = s_threadToFiber.find(thread);
		if (it == s_threadToFiber.end() || !it->second)
			return "?";
		PPCInterpreter_t* h = &it->second->ppcInstance;
		std::string s = fmt::format("\"{}\" IP={:08x}{} LR={:08x}{} pilha:", AndroidWatchThreadName(thread), h->instructionPointer, AndroidWatchSym(h->instructionPointer), h->spr.LR, AndroidWatchSym(h->spr.LR));
		uint32 sp = h->gpr[1];
		for (int depth = 0; depth < 8; depth++)
		{
			uint32 back = 0, lr = 0;
			if (sp < 0x0E000000u || sp >= 0x50000000u || (sp & 3) != 0)
				break;
			if (!AndroidWatchReadU32(sp, back) || back <= sp || back >= 0x50000000u || !AndroidWatchReadU32(back + 4, lr))
				break;
			s += fmt::format(" {:08x}{}", lr, AndroidWatchSym(lr));
			sp = back;
		}
		return s;
	}

	// "palavras" (big-endian ja convertido) de um trecho da memoria do Wii U, para o log
	static std::string AndroidWatchDumpWords(uint32 ppcAddr, uint32 bytes)
	{
		std::vector<uint8> buf(bytes);
		if (!AndroidWatchReadBlock(ppcAddr, buf.data(), bytes))
			return "(nao legivel)";
		std::string s;
		for (uint32 i = 0; i + 4 <= bytes; i += 4)
		{
			uint32 raw;
			memcpy(&raw, &buf[i], 4);
			s += fmt::format("{:08x} ", _swapEndianU32(raw));
		}
		return s;
	}

	// Mesmo bloco em ASCII (nao imprimivel = '.'): mostra qual STRING vazou para dentro de uma estrutura corrompida.
	static std::string AndroidWatchDumpAscii(uint32 ppcAddr, uint32 bytes)
	{
		std::vector<uint8> buf(bytes);
		if (!AndroidWatchReadBlock(ppcAddr, buf.data(), bytes))
			return "(nao legivel)";
		std::string s;
		for (uint32 i = 0; i < bytes; i++)
			s += (buf[i] >= 0x20 && buf[i] < 0x7F) ? (char)buf[i] : '.';
		return s;
	}

	// Registradores (r3..r12 e r28..r31) da thread PPC de um nucleo e o conteudo (16 palavras a partir de endereco-16) dos que apontam para a
	// memoria do jogo: mostra o objeto que esta sendo liberado e seu "vtable"/campos vizinhos no instante da corrupcao.
	static std::string AndroidWatchGuestObjects(OSThread_t* thread)
	{
		if (!thread)
			return "-";
		auto it = s_threadToFiber.find(thread);
		if (it == s_threadToFiber.end() || !it->second)
			return "?";
		PPCInterpreter_t* h = &it->second->ppcInstance;
		std::string regs, dumps;
		uint32 seen[16];
		int seenCount = 0;
		const int order[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 28, 29, 30, 31 };
		for (int r : order)
		{
			const uint32 v = h->gpr[r];
			regs += fmt::format("r{}={:08x} ", r, v);
			if (v < 0x10000000u || v >= 0x50000000u || seenCount >= 8)
				continue;
			const uint32 start = (v & ~0xFu) - 0x10;
			bool dup = false;
			for (int i = 0; i < seenCount; i++)
				if (seen[i] == start)
					dup = true;
			if (dup)
				continue;
			seen[seenCount++] = start;
			dumps += fmt::format(" [r{} -> {:08x}]: {}", r, start, AndroidWatchDumpWords(start, 64));
		}
		return regs + "|" + dumps;
	}

	static void AndroidStartGuestWatch()
	{
		static std::once_flag s_once;
		std::call_once(s_once, []()
		{
			std::thread([]()
			{
				// 0x10875D04 = r13 - 0x7DBC (ponteiro global lido pela CDelayedArchivesOpenThread logo antes do crash no Watch Dogs)
				const uint32 watchAddrs[] = { 0x10875D04 };
				const int count = (int)(sizeof(watchAddrs) / sizeof(watchAddrs[0]));
				uint32 lastValue[1] = {};
				bool haveLast[1] = {};
				uint32 logged = 0;

				// REGIAO vigiada (so com Diag::Flag::GuestWatch): tabelas de pares (ponteiro, contador) do alocador do Watch Dogs. Nos crashes
				// da Main Thread UMA palavra de ponteiro aparece trocada por lixo (ex.: 0x72794172 "ryAr", 0x919429da). Aqui registramos o
				// instante em que um ponteiro valido vira lixo, quem estava rodando em cada nucleo e as ultimas chamadas HLE.
				constexpr uint32 kRegionBase = 0x10760000;
				constexpr uint32 kRegionWords = 2048; // 8 KB
				std::vector<uint32> regionPrev(kRegionWords), regionCur(kRegionWords);
				bool regionInit = false;
				uint32 regionLogged = 0;
				auto lastReport = std::chrono::steady_clock::now();

				auto looksAscii = [](uint32 v)
				{
					for (int i = 0; i < 4; i++)
					{
						const uint32 c = (v >> (i * 8)) & 0xFF;
						if (c < 0x20 || c > 0x7E)
							return false;
					}
					return true;
				};

				for (;;)
				{
					for (int i = 0; i < count; i++)
					{
						uint32 v;
						if (!AndroidWatchReadU32(watchAddrs[i], v))
							continue;
						if (!haveLast[i] || v != lastValue[i])
						{
							if (logged < 200)
							{
								logged++;
								cemuLog_log(LogType::Force, "[Vigia] mem[{:08x}]: {} -> {:08x} | rodando: nucleo0=\"{}\" nucleo1=\"{}\" nucleo2=\"{}\"", watchAddrs[i],
									haveLast[i] ? fmt::format("{:08x}", lastValue[i]) : std::string("(inicio)"), v,
									AndroidWatchThreadName(__currentCoreThread[0]), AndroidWatchThreadName(__currentCoreThread[1]), AndroidWatchThreadName(__currentCoreThread[2]));
							}
							lastValue[i] = v;
							haveLast[i] = true;
						}
					}

					if (Diag::IsEnabled(Diag::Flag::GuestWatch))
					{
						// ---- vigia de regiao
						if (AndroidWatchReadBlock(kRegionBase, regionCur.data(), kRegionWords * 4))
						{
							if (!regionInit)
							{
								regionPrev = regionCur;
								regionInit = true;
							}
							else
							{
								for (uint32 w = 0; w < kRegionWords; w++)
								{
									if (regionCur[w] == regionPrev[w])
										continue;
									const uint32 oldV = _swapEndianU32(regionPrev[w]);
									const uint32 newV = _swapEndianU32(regionCur[w]);
									regionPrev[w] = regionCur[w];
									// ruido conhecido: 0x10760270 muda sem parar (gerador de numeros aleatorios do jogo) e as "tags" de mutex/objeto
									// (0x5874556d, 0x54614049) sao texto legitimo gravado por OSInitMutex
									if (kRegionBase + w * 4 == 0x10760270 || newV == 0x5874556d || newV == 0x54614049)
										continue;
									const bool oldWasPointer = oldV >= 0x10000000 && oldV < 0x50000000;
									const bool newIsPointer = newV >= 0x10000000 && newV < 0x50000000;
									// pools do alocador de objetos pequenos do Watch Dogs: pilhas de pares (ponteiro livre, contador) em 0x107605d0 + n*0xA8.
									// Um "ponteiro" >= 0x50000000 ali (ex.: 0x919429da) e o free() de um valor corrompido: o crash vem depois, no malloc.
									const uint32 slotAddr = kRegionBase + w * 4;
									const bool badPoolPtr = slotAddr >= 0x107605d0 && slotAddr < 0x10760a00 && newV >= 0x50000000 && newV != 0xFFFFFFFF;
									const bool suspicious = badPoolPtr || (oldWasPointer && !newIsPointer && newV != 0) || (looksAscii(newV) && newV != 0x20202020);
									if (!suspicious || regionLogged >= 150)
										continue;
									regionLogged++;
									std::string ctx;
									for (uint32 k = (w >= 4 ? w - 4 : 0); k < w + 5 && k < kRegionWords; k++)
										ctx += fmt::format(" {:08x}", _swapEndianU32(regionCur[k]));
									cemuLog_log(LogType::Force, "[Vigia] CORRUPCAO? mem[{:08x}]: {:08x} -> {:08x}{} | vizinhanca (a partir de {:08x}):{} | rodando: nucleo0=\"{}\" nucleo1=\"{}\" nucleo2=\"{}\" | ultimas chamadas HLE: {}",
										kRegionBase + w * 4, oldV, newV, looksAscii(newV) ? fmt::format(" (texto \"{}{}{}{}\")", (char)(newV >> 24), (char)(newV >> 16), (char)(newV >> 8), (char)newV) : std::string(), kRegionBase + (w >= 4 ? w - 4 : 0) * 4, ctx,
										AndroidWatchThreadName(__currentCoreThread[0]), AndroidWatchThreadName(__currentCoreThread[1]), AndroidWatchThreadName(__currentCoreThread[2]),
										PPCRecompiler_getRecentHleCallsString(6) + fmt::format(" | estado dos nucleos: n0=[{}] n1=[{}] n2=[{}]",
											AndroidWatchGuestState(__currentCoreThread[0]), AndroidWatchGuestState(__currentCoreThread[1]), AndroidWatchGuestState(__currentCoreThread[2]))
										+ fmt::format(" | registradores e objetos apontados: n0=[{}] n1=[{}] n2=[{}]", AndroidWatchGuestObjects(__currentCoreThread[0]), AndroidWatchGuestObjects(__currentCoreThread[1]), AndroidWatchGuestObjects(__currentCoreThread[2]))
										+ [&]() -> std::string
										{
											uint32 sDst = 0, sSrc = 0, sBlocks = 0;
											const std::string ops = LCDiag_GetRecentOps(6, sDst, sSrc, sBlocks);
											std::string r = fmt::format(" | DMA do Locked Cache (mais recente por ultimo): {}", ops);
											if (sBlocks > 0 && sBlocks <= 8)
												r += fmt::format("| ultima Store: copia no LC [{:08x}] = {} | memoria principal [{:08x}] = {}", sSrc, AndroidWatchDumpWords(sSrc, sBlocks * 32), sDst, AndroidWatchDumpWords(sDst, sBlocks * 32));
											return r;
										}()
						// O Pop do alocador copia o 1o campo do bloco livre (proximo) para a cabeca da lista: se a cabeca virou texto, o TEXTO ESTA NO INICIO DO BLOCO LIVRE antigo
						// (estouro de buffer do bloco vizinho ou uso apos liberar). Mostra 0x60 bytes antes e 0x20 depois.
						+ [&]() -> std::string
						{
							if (!oldWasPointer || oldV < 0x100 || oldV >= 0x4fffffe0)
								return std::string();
							const uint32 from = oldV - 0x60;
							return fmt::format(" | BLOCO LIVRE ANTIGO {:08x}: [{:08x}..{:08x}) palavras: {}| ascii: \"{}\"", oldV, from, from + 0x80, AndroidWatchDumpWords(from, 0x80), AndroidWatchDumpAscii(from, 0x80));
						}());
								}
							}
						}
						else
							regionInit = false;

						// ---- relatorio de audio a cada 2 s
						const auto now = std::chrono::steady_clock::now();
						if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastReport).count() >= 2000)
						{
							lastReport = now;
							AndroidRequestFrameProbe(); // [Imagem do jogo]: cor media da saida do jogo (Vulkan e OpenGL)
							cemuLog_log(LogType::Force, "[Audio] ultimos 2 s: callbacks={} sem_dados_do_jogo(silencio)={} pico={}/32768", (uint32)g_diagAudioCallbacks.exchange(0), (uint32)g_diagAudioSilentCallbacks.exchange(0), (uint32)g_diagAudioPeak.exchange(0));
						}
					}
					// CORRECAO: a versao anterior lia a memoria SEM pausa (yield) quando o Vigia estava ligado e ocupava ~100% de um nucleo grande o
					// tempo todo (thread "DefaultDispatch" nos logs), esquentando o aparelho e atrasando o jogo. Volta a dormir entre as leituras.
					std::this_thread::sleep_for(std::chrono::microseconds(Diag::IsEnabled(Diag::Flag::GuestWatch) ? 150 : 300));
				}
			}).detach();
		});
	}
#endif

#if defined(__ANDROID__)
	// DIAGNOSTICO/TESTE: atraso na partida das threads secundarias do jogo (ver Diag::Flag::ThreadStartDelay). Chamado pelo proprio fiber da
	// thread, DEPOIS de soltar o lock do scheduler (nunca dormir com o lock) e ANTES da primeira instrucao PPC da thread.
	static void AndroidThreadStartDelay(OSThread_t* thread)
	{
		// CORRECAO (Watch Dogs): LIGADO POR PADRAO. Nos testes, com este atraso o jogo entrou 7 de 7 vezes; sem ele crashou sempre (ponteiro nulo
		// em CRequestManager: a thread de arquivos usava o objeto antes de a Main Thread cria-lo). Aba Logs e Diagnostico desliga (ThreadStartDelayOff).
		if (!thread || Diag::IsEnabled(Diag::Flag::ThreadStartDelayOff))
			return;
		const char* name = AndroidWatchThreadName(thread);
		// ALVO ESTREITO: so a thread que comprovadamente corre com a Main Thread (usa um objeto global que a Main ainda esta criando).
		// A versao anterior atrasava TODAS as threads do jogo (DecompressionThread, StreamingThread, LoadingThread, GX2 event callback...) e
		// isso provavelmente causou crashes novos na Main Thread (dados ainda nao descomprimidos/carregados). Para voltar ao comportamento
		// amplo, troque kAtrasarSomenteThreadComprovada para false.
		static constexpr bool kAtrasarSomenteThreadComprovada = true;
		if (kAtrasarSomenteThreadComprovada)
		{
			if (strcmp(name, "CDelayedArchivesOpenThread") != 0)
				return;
		}
		else if (name[0] == '{' || name[0] == '?' || name[0] == '-' || strcmp(name, "Main Thread") == 0 || strncmp(name, "Default Core", 12) == 0 ||
			strcmp(name, "Alarm Thread") == 0 || strcmp(name, "Callback Thread") == 0)
			return;
		static std::atomic<uint32> s_delayLog{0};
		if (s_delayLog.fetch_add(1) < 100)
			cemuLog_log(LogType::Force, "[Thread] atraso de partida: \"{}\" espera 100 ms antes de comecar (corrige a corrida de inicializacao do Watch Dogs)", name);
		// Multi-core: cada nucleo tem sua propria thread do host, entao dormir a thread do host atrasa SO esta thread do jogo.
		// Single-core: os 3 nucleos do Wii U rodam na MESMA thread do host; sleep_for trava todos (a Main Thread tambem) e o atraso nao tem
		// efeito (nos logs o crash de ponteiro nulo voltou em 3 de 4 rodadas). Ali dormimos em TEMPO DO JOGO: so esta thread bloqueia
		// (OSSleepTicks) e as outras continuam rodando.
		if (__CemuIsMulticoreMode())
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		else
			OSSleepTicks(ESPRESSO_TIMER_CLOCK / 10); // 100 ms
	}
#endif

#if defined(__ANDROID__)
	// DIAGNOSTICO: registra cada thread PPC criada pelo jogo (entrada, argumentos, nucleo). Serve para descobrir threads iniciadas
	// com argumento nulo (r3/r4) e para ligar o endereco de uma thread (0x........) ao nome que o jogo deu a ela.
	static void AndroidLogThreadCreate(const char* api, OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, sint32 priority, uint32 attr)
	{
		AndroidStartGuestWatch();
		static std::atomic<uint32> s_count{0};
		if (s_count.fetch_add(1) >= 400)
			return;
		cemuLog_log(LogType::Force, "[Thread] {}: thread={:08x} entrada={:08x} r3(numParam)={} r4(ptrParam)={:08x} prioridade={} afinidade={:03b}",
			api, memory_getVirtualOffsetFromPointer(thread), entryPoint, numParam, ptrParam ? memory_getVirtualOffsetFromPointer(ptrParam) : 0u, priority, attr & 7);
	}
#endif

	bool OSCreateThreadType(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr, OSThread_t::THREAD_TYPE threadType)
	{
		if(threadType != OSThread_t::THREAD_TYPE::TYPE_APP && threadType != OSThread_t::THREAD_TYPE::TYPE_IO)
		{
			cemuLog_logDebug(LogType::APIErrors, "OSCreateThreadType: Invalid thread type");
			cemu_assert_suspicious();
			return false;
		}
#if defined(__ANDROID__)
		AndroidLogThreadCreate("OSCreateThreadType", thread, entryPoint, numParam, ptrParam, priority, attr);
#endif
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, threadType);
	}

	bool OSCreateThread(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr)
	{
#if defined(__ANDROID__)
		AndroidLogThreadCreate("OSCreateThread", thread, entryPoint, numParam, ptrParam, priority, attr);
#endif
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, OSThread_t::THREAD_TYPE::TYPE_APP);
	}

	// similar to OSCreateThreadType, but can be used to create any type of thread
	bool __OSCreateThreadType(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr, OSThread_t::THREAD_TYPE threadType)
	{
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, threadType);
	}

	bool OSRunThread(OSThread_t* thread, MPTR funcAddress, sint32 numParam, void* ptrParam)
	{
		__OSLockScheduler();

		cemu_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr || OSGetCurrentThread() != thread); // called on self, what should this function do?

		if (thread->state != OSThread_t::THREAD_STATE::STATE_NONE && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// unsure about this case
			cemuLog_logDebug(LogType::Force, "OSRunThread called on thread which cannot be ran");
			__OSUnlockScheduler();
			return false;
		}

		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			coreinit::__OSDeactivateThread(thread);
			coreinit::__OSRemoveThreadFromRunQueues(thread);
		}

		// set thread state
		// todo - this should fully reinitialize the thread?

		thread->entrypoint = funcAddress;
		thread->context.srr0 = PPCInterpreter_makeCallableExportDepr(threadEntry);
		thread->context.lr = _swapEndianU32(PPCInterpreter_makeCallableExportDepr(coreinitExport_OSExitThreadDepr));
		thread->context.gpr[3] = _swapEndianU32(numParam);
		thread->context.gpr[4] = _swapEndianU32(memory_getVirtualOffsetFromPointer(ptrParam));
		thread->suspendCounter = 0;	// verify

		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);

		coreinit::__OSActivateThread(thread);
		thread->state = OSThread_t::THREAD_STATE::STATE_READY;

		__OSAddReadyThreadToRunQueue(thread);

		__OSUnlockScheduler();

		return true;
	}

	void OSExitThread(sint32 exitValue)
	{
		PPCInterpreter_t* hCPU = PPCInterpreter_getCurrentInstance();
		hCPU->gpr[3] = exitValue;
		OSThread_t* currentThread = coreinit::OSGetCurrentThread();
#if defined(__ANDROID__)
		// rare event (once per thread lifetime) - safe to always log. If the game's boot
		// thread exits before ever calling GX2Init(), this is how we'll know it was a
		// deliberate exit rather than a hang.
		{
			const std::string threadNameSafe = __OSSafeThreadName(currentThread);
			const char* threadNamePtr = threadNameSafe.c_str();
			Watchdog_SetThreadStatus(fmt::format("exited: PPC thread \"{}\" (0x{:08x}) called OSExitThread({})",
				threadNamePtr ? threadNamePtr : "(unnamed)", MEMPTR<OSThread_t>(currentThread).GetMPTR(), exitValue));
			static std::atomic<uint32> s_exitLogCount{0};
			if (s_exitLogCount.fetch_add(1) < 400)
				cemuLog_log(LogType::Force, "[Thread] saiu: thread={:08x} \"{}\" valor_de_saida={}", MEMPTR<OSThread_t>(currentThread).GetMPTR(), threadNamePtr ? threadNamePtr : "(unnamed)", exitValue);
		}
#endif

		// thread cleanup callback
		if (currentThread->cleanupCallback)
		{
			currentThread->stateFlags = _swapEndianU32(_swapEndianU32(currentThread->stateFlags) | 0x00000001);
			PPCCoreCallback(currentThread->cleanupCallback.GetMPTR(), currentThread, currentThread->stackEnd);
		}
		// cpp exception cleanup
		if (gCoreinitData->__cpp_exception_cleanup_ptr != 0 && currentThread->crt.eh_globals != nullptr)
		{
			PPCCoreCallback(_swapEndianU32(gCoreinitData->__cpp_exception_cleanup_ptr), &currentThread->crt.eh_globals);
			currentThread->crt.eh_globals = nullptr;
		}
		// set exit code
		currentThread->exitValue = exitValue;

		__OSLockScheduler();

		// release held synchronization primitives
		if (!currentThread->mutexQueue.isEmpty())
		{
			cemuLog_log(LogType::Force, "OSExitThread: Thread is holding mutexes");
			while (true)
			{
				OSMutex* mutex = currentThread->mutexQueue.getFirst();
				if (!mutex)
					break;
				if (mutex->owner != currentThread)
				{
					cemuLog_log(LogType::Force, "OSExitThread: Thread is holding mutex which it doesn't own");
					currentThread->mutexQueue.removeMutex(mutex);
					continue;
				}
				coreinit::OSUnlockMutexInternal(mutex);
			}
		}
		// todo - release all fast mutexes

		// handle join queue
		if (!currentThread->joinQueue.isEmpty())
			currentThread->joinQueue.wakeupEntireWaitQueue(false);
	
		if ((currentThread->attr & 8) != 0)
		{
			// deactivate thread since it is detached
			currentThread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			coreinit::__OSDeactivateThread(currentThread);
			// queue call to thread deallocator if set
			if (!currentThread->deallocatorFunc.IsNull())
				__OSQueueThreadDeallocation(currentThread);
		}
		else
		{
			// non-detached threads remain active
			currentThread->state = OSThread_t::THREAD_STATE::STATE_MORIBUND;
		}
		PPCCore_switchToSchedulerWithLock();
	}

	void OSSetThreadSpecific(uint32 index, void* value)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
#if defined(__ANDROID__)
		{
			// DIAGNOSTICO: "dados privados da thread" (TLS do jogo). Se uma thread grava aqui e depois le NULO, o jogo usa ponteiro nulo.
			static std::atomic<uint32> s_setCount{0};
			if (s_setCount.fetch_add(1) < 300)
			{
				PPCInterpreter_t* inst = PPCInterpreter_getCurrentInstance();
				cemuLog_log(LogType::Force, "[TLS] Set: thread={:08x} \"{}\" nucleo={} indice={} valor={:08x}{}", memory_getVirtualOffsetFromPointer(currentThread),
					(currentThread && currentThread->threadName.GetMPTR() != 0) ? currentThread->threadName.GetPtr() : "?", inst ? inst->spr.UPIR : 99, index,
					value ? memory_getVirtualOffsetFromPointer(value) : 0u, (currentThread && index >= (uint32)currentThread->specificArray.size()) ? "  <-- INDICE FORA DO LIMITE (ignorado)" : "");
			}
		}
#endif
		if (index >= (uint32)currentThread->specificArray.size())
			return;
		currentThread->specificArray[index] = value;
	}

	void* OSGetThreadSpecific(uint32 index)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
#if defined(__ANDROID__)
		{
			const bool outOfRange = index >= (uint32)currentThread->specificArray.size();
			const bool isNull = outOfRange || currentThread->specificArray[index].GetPtr() == nullptr;
			// registra so as 3 primeiras leituras nulas de cada (thread, indice): o jogo repete a mesma leitura milhares de vezes
			bool logIt = false;
			if (isNull)
			{
				static std::mutex s_nullMutex;
				static std::vector<std::pair<uint64, uint32>> s_seen;
				std::lock_guard<std::mutex> lk(s_nullMutex);
				const uint64 key = ((uint64)memory_getVirtualOffsetFromPointer(currentThread) << 8) | (index & 0xFF);
				bool found = false;
				for (auto& e : s_seen)
				{
					if (e.first == key)
					{
						found = true;
						logIt = (++e.second) <= 3;
						break;
					}
				}
				if (!found && s_seen.size() < 200)
				{
					s_seen.emplace_back(key, 1);
					logIt = true;
				}
			}
			if (logIt)
			{
				PPCInterpreter_t* inst = PPCInterpreter_getCurrentInstance();
				cemuLog_log(LogType::Force, "[TLS] Get NULO: thread={:08x} \"{}\" nucleo={} indice={}{}", memory_getVirtualOffsetFromPointer(currentThread),
					(currentThread->threadName.GetMPTR() != 0) ? currentThread->threadName.GetPtr() : "?", inst ? inst->spr.UPIR : 99, index, outOfRange ? "  <-- INDICE FORA DO LIMITE" : "");
			}
		}
#endif
		if (index >= (uint32)currentThread->specificArray.size())
			return nullptr;
		return currentThread->specificArray[index].GetPtr();
	}

	void OSSetThreadName(OSThread_t* thread, const char* name)
	{
#if defined(__ANDROID__)
		{
			static std::atomic<uint32> s_nameCount{0};
			if (name && s_nameCount.fetch_add(1) < 400)
				cemuLog_log(LogType::Force, "[Thread] nome: thread={:08x} nome=\"{}\"", memory_getVirtualOffsetFromPointer(thread), name);
		}
#endif
		thread->threadName = name;
	}

	const char* OSGetThreadName(OSThread_t* thread)
	{
		return thread->threadName.GetPtr();
	}

	void coreinitExport_OSExitThreadDepr(PPCInterpreter_t* hCPU)
	{
		ppcDefineParamU32(exitCode, 0);
		OSExitThread(exitCode);
	}

	void OSYieldThread()
	{
		PPCCore_switchToScheduler();
	}

	void _OSSleepTicks_alarmHandler(uint64 currentTick, void* context)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		OSThreadQueue* threadQueue = (OSThreadQueue*)context;
		threadQueue->wakeupEntireWaitQueue(false);
	}

	void OSSleepTicks(uint64 ticks)
	{
		cemu_assert_debug(__OSHasSchedulerLock() == false);
#if defined(__ANDROID__)
		// Mandacaru: piso de ~100 us. Nos logs, a thread de video (Bink/RAD) girava num laco OSWaitEventWithTimeout -> OSGetSystemInfo ->
		// OSSleepTicks(poucos ticks) a ~1 MILHAO de chamadas por segundo (117 milhoes em 2 min), queimando CPU e esquentando o aparelho
		// (79 C, throttling). Dormir pelo menos 100 us nao muda o comportamento do jogo (ele so esta esperando) e corta esse gasto.
		// Aba Logs e Diagnostico > "Desligar o piso do OSSleepTicks" desfaz.
		{
			const uint64 minTicks = ESPRESSO_TIMER_CLOCK / 10000; // 100 us
			if (ticks < minTicks && !Diag::IsEnabled(Diag::Flag::SleepFloorOff))
				ticks = minTicks;
		}
#endif
		StackAllocator<OSThreadQueue> _threadQueue;
		OSInitThreadQueue(_threadQueue.GetPointer());
		__OSLockScheduler();
		OSHostAlarm* hostAlarm = OSHostAlarmCreate(OSGetTime() + ticks, 0, _OSSleepTicks_alarmHandler, _threadQueue.GetPointer());
		_threadQueue.GetPointer()->queueAndWait(OSGetCurrentThread());
		OSHostAlarmDestroy(hostAlarm);
		__OSUnlockScheduler();
	}

	void OSDetachThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		thread->attr |= OSThread_t::ATTR_BIT::ATTR_DETACHED;
		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// exit thread
			// ?

			// todo -> call deallocator
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			thread->id = 0x8000;
			coreinit::__OSDeactivateThread(thread);
			if (!thread->joinQueue.isEmpty())
			{
				// handle join queue
				thread->joinQueue.wakeupEntireWaitQueue(true);
			}
		}
		__OSUnlockScheduler();
	}

	bool OSJoinThread(OSThread_t* thread, uint32be* exitValue)
	{
		__OSLockScheduler();

		if ((thread->attr & OSThread_t::ATTR_DETACHED) == 0 && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			cemu_assert_debug(thread->joinQueue.isEmpty());
			// thread still running, wait in join queue
			thread->joinQueue.queueAndWait(OSGetCurrentThread());
		}
		else if (thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// cannot join detached and active threads
			cemuLog_logDebug(LogType::Force, "Cannot join detached active thread");
			__OSUnlockScheduler();
			return false;
		}

		// thread already ended and is still attached, get return value
		cemu_assert_debug(thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND);
		cemu_assert_debug((thread->attr & OSThread_t::ATTR_DETACHED) == 0);
		if (exitValue)
			*exitValue = thread->exitValue;
		// end thread
		thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
		__OSDeactivateThread(thread);
		coreinit::__OSRemoveThreadFromRunQueues(thread);
		thread->id = 0x8000;

		if (!thread->deallocatorFunc.IsNull())
		{
			__OSQueueThreadDeallocation(thread);
			PPCCore_switchToSchedulerWithLock(); // make sure the deallocation function runs before we return
		}

		__OSUnlockScheduler();

		return true;
	}

	// adds the thread to each core's run queue if in runable state
	void __OSAddReadyThreadToRunQueue(OSThread_t* thread)
	{
        cemu_assert_debug(MMU_IsInPPCMemorySpace(thread));
        cemu_assert_debug(thread->IsValidMagic());
		cemu_assert_debug(__OSHasSchedulerLock());

		if (thread->state != OSThread_t::THREAD_STATE::STATE_READY)
			return;
		if (thread->suspendCounter != 0)
			return;
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			if (thread->currentRunQueue[i] != nullptr)
				continue; // already on the queue
			// check affinity
			if(!thread->context.hasCoreAffinitySet(i))
				continue;
			g_coreRunQueue.GetPtr()[i].addThread(thread, thread->linkRun + i);
			thread->currentRunQueue[i] = (g_coreRunQueue.GetPtr() + i);
			g_coreRunQueueThreadCount[i].increment();
		}
	}

	void __OSRemoveThreadFromRunQueues(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			if(thread->currentRunQueue[i] == nullptr)
				continue;
			g_coreRunQueue.GetPtr()[i].removeThread(thread, thread->linkRun + i);
			thread->currentRunQueue[i] = nullptr;
			g_coreRunQueueThreadCount[i].decrement();
		}
	}

	// returns true if thread runs on same core and has higher priority
	bool __OSCoreShouldSwitchToThread(OSThread_t* currentThread, OSThread_t* newThread, bool sharedPriorityAndAffinityWorkaround)
	{
		uint32 coreIndex = OSGetCoreId();
		if (!newThread->context.hasCoreAffinitySet(coreIndex))
			return false;
		// special case: if current and new thread are running only on the same core then reschedule even if priority is equal
		// this resolves a deadlock in Just Dance 2019 where one thread would always reacquire the same mutex within it's timeslice, blocking another thread on the same core from acquiring it
		if (sharedPriorityAndAffinityWorkaround && (1<<coreIndex) == newThread->context.affinity && currentThread->context.affinity == newThread->context.affinity && currentThread->effectivePriority == newThread->effectivePriority)
			return true;
		// otherwise reschedule if new thread has higher priority
		return newThread->effectivePriority < currentThread->effectivePriority;
	}

	sint32 __OSResumeThreadInternal(OSThread_t* thread, sint32 resumeCount)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		sint32 previousSuspendCount = thread->suspendCounter;
		cemu_assert_debug(previousSuspendCount >= 0);
		if (previousSuspendCount == 0)
		{
			cemuLog_log(LogType::APIErrors, "OSResumeThread: Resuming thread 0x{:08x} which isn't suspended", MEMPTR<OSThread_t>(thread).GetMPTR());
			return 0;
		}
		thread->suspendCounter = previousSuspendCount - resumeCount;
		if (thread->suspendCounter < 0)
			thread->suspendCounter = 0;
		if (thread->suspendCounter == 0)
		{
			// __OSSuspendThreadInternal(), when called for a thread other than the caller
			// (see its own comment - "todo: if thread is still running find a way to cancel
			// it's timeslice immediately"), only marks the thread as suspended; it does NOT
			// actually stop it if the thread happens to be the one CURRENTLY, ACTIVELY
			// running right now on its own real pthread - that thread keeps running
			// completely normally until it naturally reaches its own next reschedule point.
			// This is used from the Android UI thread when the render surface is
			// destroyed/recreated (see SuspendActiveThreads/ResumeActiveThreads in
			// CafeSystem.cpp, triggered by opening/leaving a title), so a fast enough
			// suspend+resume pair (a quick surface destroy immediately followed by a
			// recreate) can land here for a thread that was suspended while running and
			// has STILL not had a chance to naturally yield since - i.e. it's still
			// STATE_RUNNING, was never actually removed from execution, and was never
			// added to any run queue in the first place (__OSRemoveThreadFromRunQueues is a
			// no-op for a thread that isn't currently queued).
			// Calling __OSAddReadyThreadToRunQueue() on it here anyway would double-book
			// it: it would still be genuinely, physically running on its own real pthread
			// while SIMULTANEOUSLY sitting in the run queue as "ready to be scheduled" -
			// and __OSGetNextRunableThread() picking it later would then try to
			// Fiber::Switch() into a fiber that's already active, desynchronizing the
			// per-fiber semaphore handoff (see FiberUnix.cpp) and permanently orphaning
			// whichever real thread loses that race - the exact class of "some thread never
			// gets scheduled again while holding the scheduler lock" freeze this whole
			// investigation has been chasing. If the thread never actually stopped, there
			// is nothing to add back to the run queue - it just keeps running.
			if (thread->state != OSThread_t::THREAD_STATE::STATE_RUNNING)
			{
				__OSAddReadyThreadToRunQueue(thread);
				// set awakened time if thread is ready
				// todo - only set this once?
				thread->wakeUpTime = PPCInterpreter_getMainCoreCycleCounter();
			}
			// reschedule if thread has higher priority
			if (PPCInterpreter_getCurrentInstance() && __OSCoreShouldSwitchToThread(coreinit::OSGetCurrentThread(), thread, false))
				PPCCore_switchToSchedulerWithLock();
		}
		return previousSuspendCount;
	}

	sint32 OSResumeThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		sint32 previousSuspendCount = __OSResumeThreadInternal(thread, 1);
		__OSUnlockScheduler();
#if defined(__ANDROID__)
		{
			// DIAGNOSTICO: quem acordou qual thread (so retomadas que realmente tinham contador de suspensao > 0)
			static std::atomic<uint32> s_resumeCount{0};
			if (previousSuspendCount > 0 && s_resumeCount.fetch_add(1) < 400)
			{
				OSThread_t* caller = OSGetCurrentThread();
				cemuLog_log(LogType::Force, "[Thread] OSResumeThread: alvo={:08x} \"{}\" contador_anterior={} chamada_por=\"{}\"", memory_getVirtualOffsetFromPointer(thread),
					AndroidWatchThreadName(thread), previousSuspendCount, AndroidWatchThreadName(caller));
			}
		}
#endif
		return previousSuspendCount;
	}

	void OSContinueThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		__OSResumeThreadInternal(thread, thread->suspendCounter);
		__OSUnlockScheduler();
	}

	void __OSSuspendThreadInternal(OSThread_t* thread)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		cemu_assert_debug(thread->state != OSThread_t::THREAD_STATE::STATE_NONE && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND); // how to handle these?

		sint32 previousSuspendCount = thread->suspendCounter;

		if (OSGetCurrentThread() == thread)
		{
			thread->suspendCounter = thread->suspendCounter + 1;
			PPCCore_switchToSchedulerWithLock();
		}
		else
		{
			thread->suspendCounter = thread->suspendCounter + 1;
			if (previousSuspendCount == 0)
			{
				__OSRemoveThreadFromRunQueues(thread);
				// todo - if thread is still running find a way to cancel it's timeslice immediately
			}
		}
	}

	void OSSuspendThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		__OSSuspendThreadInternal(thread);
		__OSUnlockScheduler();
	}

    void __OSSuspendThreadNolock(OSThread_t* thread)
    {
        __OSSuspendThreadInternal(thread);
    }

	void OSSleepThread(OSThreadQueue* threadQueue)
	{
		__OSLockScheduler();
		threadQueue->queueAndWait(OSGetCurrentThread());
		__OSUnlockScheduler();
	}

	void OSWakeupThread(OSThreadQueue* threadQueue)
	{
		__OSLockScheduler();
		threadQueue->wakeupEntireWaitQueue(true);
		__OSUnlockScheduler();
	}

	bool OSSetThreadAffinity(OSThread_t* thread, uint32 affinityMask)
	{
		cemu_assert_debug((affinityMask & ~7) == 0);
		__OSLockScheduler();
		uint32 prevAffinityMask = thread->context.getAffinity();
		if (thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING)
		{
			thread->attr = (thread->attr & ~7) | (affinityMask & 7);
			thread->context.setAffinity(affinityMask);
			// should this reschedule the thread?
		}
		else if (prevAffinityMask != affinityMask)
		{
            if(thread->state != OSThread_t::THREAD_STATE::STATE_NONE)
            {
                __OSRemoveThreadFromRunQueues(thread);
                thread->attr = (thread->attr & ~7) | (affinityMask & 7);
                thread->context.setAffinity(affinityMask);
                __OSAddReadyThreadToRunQueue(thread);
            }
            else
            {
                thread->attr = (thread->attr & ~7) | (affinityMask & 7);
                thread->context.setAffinity(affinityMask);
            }
		}
		__OSUnlockScheduler();
		return true;
	}

	uint32 OSGetThreadAffinity(OSThread_t* thread)
	{
		auto affinityMask = thread->context.getAffinity();
		cemu_assert_debug((affinityMask & ~7) == 0);
		return affinityMask;
	}

	void* OSSetThreadDeallocator(OSThread_t* thread, void* newDeallocatorFunc)
	{
		__OSLockScheduler();
		void* previousFunc = thread->deallocatorFunc.GetPtr();
		thread->deallocatorFunc = newDeallocatorFunc;
		__OSUnlockScheduler();
		return previousFunc;
	}

	void* OSSetThreadCleanupCallback(OSThread_t* thread, void* cleanupCallback)
	{
		__OSLockScheduler();
		void* previousFunc = thread->cleanupCallback.GetPtr();
		thread->cleanupCallback = cleanupCallback;
		__OSUnlockScheduler();
		return previousFunc;
	}

	void __OSSetThreadBasePriority(OSThread_t* thread, sint32 newPriority)
	{
		cemu_assert_debug(newPriority >= 0 && newPriority < 32);
		newPriority += OSThread_t::GetTypePriorityBase(thread->type);
		thread->basePriority = newPriority;
	}

	// Priority inheritance for OSMutex, as Cafe OS does: a thread waiting for a mutex lends its priority to the
	// owner (and down the chain when that owner waits for another mutex) until the owner unlocks it. Without it a low
	// priority owner on a core kept busy by a middle priority thread never runs again (seen in Super Smash Bros. for
	// Wii U: loading a stage froze). Ported from Fractal (commit 5568a685).
	// "mutex_inherit" in tuning.txt (1 = on, the default): turns the priority inheritance of OSMutex off without a new build
	static bool OSMutexPriorityInheritanceEnabled()
	{
		static const bool s_enabled = Tuning::IsOn("mutex_inherit");
		return s_enabled;
	}

	void __OSUpdateThreadEffectivePriority(OSThread_t* thread)
	{
		if (thread->context.boostCount != 0)
		{
			// temporarily boosted threads have their priority set to 0 (maximum)
			thread->effectivePriority = 0;
			return;
		}
		sint32 priority = thread->basePriority;
		if (OSMutexPriorityInheritanceEnabled())
		{
			// the most urgent thread waiting for a mutex this thread holds
			uint32 guard = 0;
			for (OSMutex* mutex = thread->mutexQueue.head.GetPtr(); mutex && guard < 4096; mutex = mutex->next.GetPtr(), guard++)
				for (OSThread_t* waiter = mutex->threadQueue.head.GetPtr(); waiter && guard < 4096; waiter = waiter->waitQueueLink.next.GetPtr(), guard++)
					priority = std::min<sint32>(priority, waiter->effectivePriority);
		}
		thread->effectivePriority = priority;
	}

	void __OSMutexLendPriority(OSMutex* mutex, OSThread_t* waiter)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		if (!OSMutexPriorityInheritanceEnabled())
			return;
		const sint32 priority = waiter->effectivePriority;
		for (int depth = 0; mutex && depth < 16; depth++)
		{
			OSThread_t* owner = mutex->owner.GetPtr();
			if (!owner || owner == waiter || owner->effectivePriority <= priority)
				break;
			owner->effectivePriority = priority;
			mutex = owner->waitingForMutex.GetPtr();
		}
	}

	bool OSSetThreadPriority(OSThread_t* thread, sint32 newPriority)
	{
		if (newPriority < 0 || newPriority >= 0x20)
		{
			cemu_assert_debug(false);
			return false; // invalid priority value
		}
		__OSLockScheduler();
		__OSSetThreadBasePriority(thread, newPriority);
		__OSUpdateThreadEffectivePriority(thread);
		// reschedule if needed
		OSThread_t* currentThread = OSGetCurrentThread();
		if (currentThread && currentThread != thread)
		{
			if (__OSCoreShouldSwitchToThread(currentThread, thread, false))
				PPCCore_switchToSchedulerWithLock();
		}
		__OSUnlockScheduler();
		return true;
	}

	sint32 OSGetThreadPriority(OSThread_t* thread)
	{
		sint32 threadPriority = thread->basePriority;
		OSThread_t::THREAD_TYPE threadType = thread->type;
		threadPriority -= OSThread_t::GetTypePriorityBase(threadType);
		cemu_assert_debug(threadPriority >= 0 && threadPriority < 32);
		return threadPriority;
	}

	bool OSIsThreadTerminated(OSThread_t* thread)
	{
		__OSLockScheduler();
		bool isTerminated = false;
		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND || thread->state == OSThread_t::THREAD_STATE::STATE_NONE)
			isTerminated = true;
		__OSUnlockScheduler();
		return isTerminated;
	}

	bool OSIsThreadSuspended(OSThread_t* thread)
	{
		__OSLockScheduler();
		sint32 suspendCounter = thread->suspendCounter;
		__OSUnlockScheduler();
		return suspendCounter > 0;
	}

    bool OSIsThreadRunningNoLock(OSThread_t* thread)
    {
        cemu_assert_debug(__OSHasSchedulerLock());
        return thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING;
    }

    bool OSIsThreadRunning(OSThread_t* thread)
    {
        bool isRunning = false;
        __OSLockScheduler();
        isRunning = OSIsThreadRunningNoLock(thread);
        __OSUnlockScheduler();
        return isRunning;
    }

    void OSCancelThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		cemu_assert_debug(thread->requestFlags == 0 || thread->requestFlags == OSThread_t::REQUEST_FLAG_CANCEL); // todo - how to handle cases where other flags are already set?
		thread->requestFlags = OSThread_t::REQUEST_FLAG_CANCEL;
		__OSUnlockScheduler();
		// if the canceled thread is self, then exit immediately
		if (thread == OSGetCurrentThread())
			OSExitThread(-1);
	}

	void OSTestThreadCancelInternal()
	{
		// also handles suspend request ?
		cemu_assert_debug(__OSHasSchedulerLock());
		OSThread_t* thread = OSGetCurrentThread();
		if (thread->requestFlags == OSThread_t::REQUEST_FLAG_CANCEL)
		{
			__OSUnlockScheduler();
			OSExitThread(-1);
		}
	}

	void OSTestThreadCancel()
	{
		__OSLockScheduler();
		OSTestThreadCancelInternal();
		__OSUnlockScheduler();
	}

	void __OSSwitchToThreadFiber(OSThread_t* thread, uint32 coreIndex)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		cemu_assert_debug(s_threadToFiber.find(thread) != s_threadToFiber.end());

		OSHostThread* hostThread = s_threadToFiber.find(thread)->second;
		hostThread->selectedCore = coreIndex;
		Fiber::Switch(hostThread->m_fiber);
	}

	void __OSThreadLoadContext(PPCInterpreter_t* hCPU, OSThread_t* thread)
	{
		// load GPR
		for (uint32 i = 0; i < 32; i++)
			hCPU->gpr[i] = _swapEndianU32(thread->context.gpr[i]);

		// load SPR cr, lr, ctr, xer
		ppc_setCR(hCPU, thread->context.cr);
		hCPU->spr.LR = _swapEndianU32(thread->context.lr);
		hCPU->spr.CTR = thread->context.ctr;
		PPCInterpreter_setXER(hCPU, thread->context.xer);

		hCPU->fpscr = thread->context.fpscr.fpscr;

		// store floating point and Gekko registers
		for (uint32 i = 0; i < 32; i++)
		{
			hCPU->fpr[i].fp0int = thread->context.fp_ps0[i];
			hCPU->fpr[i].fp1int = thread->context.fp_ps1[i];
		}

		for (uint32 i = 0; i < 8; i++)
		{
			hCPU->spr.UGQR[0 + i] = thread->context.gqr[i];
		}

		hCPU->instructionPointer = thread->context.srr0;
	}

	void __OSThreadStoreContext(PPCInterpreter_t* hCPU, OSThread_t* thread)
	{
		// store GPR
		for (uint32 i = 0; i < 32; i++)
			thread->context.gpr[i] = _swapEndianU32(hCPU->gpr[i]);
		// store SPRs
		thread->context.cr = ppc_getCR(hCPU);
		thread->context.lr = _swapEndianU32(hCPU->spr.LR);
		thread->context.ctr = hCPU->spr.CTR;
		thread->context.xer = PPCInterpreter_getXER(hCPU);

		thread->context.fpscr.fpscr = hCPU->fpscr;
		thread->context.fpscr.padding = 0;

		// store floating point and Gekko registers
		for (uint32 i = 0; i < 32; i++)
		{
			thread->context.fp_ps0[i] = hCPU->fpr[i].fp0int;
			thread->context.fp_ps1[i] = hCPU->fpr[i].fp1int;
		}

		for (uint32 i = 0; i < 8; i++)
		{
			thread->context.gqr[i] = hCPU->spr.UGQR[0 + i];
		}

		thread->context.srr0 = hCPU->instructionPointer;
	}

	void __OSStoreThread(OSThread_t* thread, PPCInterpreter_t* hCPU)
	{
		if (thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_READY;
			__OSAddReadyThreadToRunQueue(thread);
		}
		else if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND || thread->state == OSThread_t::THREAD_STATE::STATE_NONE || thread->state == OSThread_t::THREAD_STATE::STATE_WAITING)
		{
			// thread exited or suspending/waiting
		}
		else
		{
			cemu_assert_debug(false);
		}

		thread->requestFlags = (OSThread_t::REQUEST_FLAG_BIT)(thread->requestFlags & OSThread_t::REQUEST_FLAG_CANCEL); // remove all flags except cancel flag

		// update total cycles
		sint64 executedCycles = (sint64)thread->quantumTicks - (sint64)hCPU->remainingCycles;
		executedCycles = std::max<sint64>(executedCycles, 0);
		if (executedCycles < (sint64)hCPU->skippedCycles)
			executedCycles = 0;
		else
			executedCycles -= hCPU->skippedCycles;
		thread->totalCycles += (uint64)executedCycles;
		// store context and set current thread to null
		__OSThreadStoreContext(hCPU, thread);
		OSSetCurrentThread(OSGetCoreId(), nullptr);
		PPCInterpreter_setCurrentInstance(nullptr);
	}

	void __OSLoadThread(OSThread_t* thread, PPCInterpreter_t* hCPU, uint32 coreIndex)
	{
		hCPU->LSQE = 1;
		hCPU->PSE = 1;
		hCPU->reservedMemAddr = MPTR_NULL;
		hCPU->reservedMemValue = 0;
		hCPU->spr.UPIR = coreIndex;
		hCPU->coreInterruptMask = 1;
		PPCInterpreter_setCurrentInstance(hCPU);
		OSSetCurrentThread(OSGetCoreId(), thread);
		__OSThreadLoadContext(hCPU, thread);
		thread->context.upir = coreIndex;
		thread->quantumTicks = ppcThreadQuantum;
		// statistics
		thread->wakeUpTime = PPCInterpreter_getMainCoreCycleCounter();
		thread->wakeUpCount = thread->wakeUpCount + 1;
	}

	uint32 s_lehmer_lcg[PPC_CORE_COUNT] = { 0 };

	void __OSThreadStartTimeslice(OSThread_t* thread, PPCInterpreter_t* hCPU)
	{
		uint32 coreIndex = PPCInterpreter_getCoreIndex(hCPU);
		// run one timeslice
		hCPU->remainingCycles = ppcThreadQuantum;
		hCPU->skippedCycles = 0;
		// we add a slight randomized variance to the thread quantum to avoid getting stuck in repeated code sequences where one or multiple threads always unload inside a lock
		// this was seen in Mario Party 10 during early boot where several OSLockMutex operations would align in such a way that one thread would never successfully acquire the lock
		if (s_lehmer_lcg[coreIndex] == 0)
			s_lehmer_lcg[coreIndex] = 12345;
		hCPU->remainingCycles += (s_lehmer_lcg[coreIndex] & 0x7F);
		s_lehmer_lcg[coreIndex] = (uint32)((uint64)s_lehmer_lcg[coreIndex] * 279470273ull % 0xfffffffbull);
	}

	OSThread_t* __OSGetNextRunableThread(uint32 coreIndex)
	{
		cemu_assert_debug(__OSHasSchedulerLock());
		// pick thread, then remove from run queue
		OSThreadQueue* runQueue = g_coreRunQueue.GetPtr() + coreIndex;

		OSThread_t* threadItr = runQueue->head.GetPtr();
		OSThread_t* selectedThread = nullptr;
		if (!threadItr)
			return nullptr;
		selectedThread = threadItr;

		while (threadItr)
		{
			if (threadItr->effectivePriority < selectedThread->effectivePriority)
				selectedThread = threadItr;
			threadItr = threadItr->linkRun[coreIndex].next.GetPtr();
		}

		cemu_assert_debug(selectedThread->state == OSThread_t::THREAD_STATE::STATE_READY);

		__OSRemoveThreadFromRunQueues(selectedThread);
		selectedThread->state = OSThread_t::THREAD_STATE::STATE_RUNNING;

		return selectedThread;
	}

    void __OSDeleteAllActivePPCThreads()
    {
        __OSLockScheduler();
        while(activeThreadCount > 0)
        {
            MEMPTR<OSThread_t> t{activeThread[0]};
            t->state = OSThread_t::THREAD_STATE::STATE_NONE;
            __OSDeactivateThread(t.GetPtr());
        }
        __OSUnlockScheduler();
    }

	// suspends every currently active PPC thread without affecting their suspend counter semantics for callers
	// (used to pause emulation, e.g. on Android when the app is backgrounded)
	void SuspendActiveThreads()
	{
		__OSLockScheduler();
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			MEMPTR<OSThread_t> t{activeThread[i]};
			if (t->state == OSThread_t::THREAD_STATE::STATE_NONE || t->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
				continue;
			__OSSuspendThreadInternal(t.GetPtr());
		}
		__OSUnlockScheduler();
	}

	void ResumeActiveThreads()
	{
		__OSLockScheduler();
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			MEMPTR<OSThread_t> t{activeThread[i]};
			if (t->state == OSThread_t::THREAD_STATE::STATE_NONE || t->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
				continue;
			__OSResumeThreadInternal(t.GetPtr(), 1);
		}
		__OSUnlockScheduler();
	}

	void __OSCheckSystemEvents()
	{
		// AX update
		snd_core::AXOut_update();
		// alarm update
		coreinit::alarm_update();
		// nfp update
		nnNfp_update();
	}

	Fiber* g_idleLoopFiber[3]{};

	// idle fiber per core if no thread is runnable
	// this is necessary since we can't block in __OSThreadSwitchToNext() (__OSStoreThread + thread switch must happen inside same scheduler lock)
	void __OSThreadCoreIdle(void* assignedCoreIndexParam)
	{
#if defined(__ANDROID__)
		ExceptionHandler_InstallAltStackForCurrentThread(); // V11.63: este fiber e uma pthread propria (sigaltstack e por thread)
		// This fiber's entry point runs on its own brand new real pthread (see
		// FiberUnix.cpp), which does NOT inherit t_assignedCoreIndex from the
		// OSSched[core=X] thread that created it - that thread_local starts at
		// its default (0) here regardless of which core we actually are.
		// Recover it from the explicit param instead of trusting inherited TLS.
		t_assignedCoreIndex = (uint32)(uintptr_t)assignedCoreIndexParam;
#endif
		bool isMainCore = g_isMulticoreMode == false || t_assignedCoreIndex == 1;
		sint32 coreIndex = t_assignedCoreIndex;
		__OSUnlockScheduler();
		uint32 idleSpinCount = 0; // V11.28 (Android): evita queimar um nucleo inteiro quando nao ha thread PPC para rodar
		while (true)
		{
#if defined(__ANDROID__)
			if (isMainCore && g_coreRunQueueThreadCount[coreIndex].isZero())
			{
				if (++idleSpinCount > 200)
					std::this_thread::sleep_for(std::chrono::microseconds(60));
			}
			else
				idleSpinCount = 0;
#endif
			if (!g_coreRunQueueThreadCount[coreIndex].isZero()) // avoid hammering the lock on the main core if there is no runable thread
			{
				__OSLockScheduler();
				OSThread_t* nextThread = __OSGetNextRunableThread(coreIndex);
				if (nextThread)
				{
					cemu_assert_debug(nextThread->state == OSThread_t::THREAD_STATE::STATE_RUNNING);
					__OSSwitchToThreadFiber(nextThread, coreIndex);
				}
				__OSUnlockScheduler();
			}
			if (isMainCore)
			{
				__OSCheckSystemEvents();
				if(g_isMulticoreMode == false)
					coreIndex = (coreIndex + 1) % 3;
				// Unlike the secondary-core branch below, this loop has no blocking wait, so it
				// never naturally reaches a point to check for shutdown - it would otherwise spin
				// here forever. OSSchedulerEnd() sets sSchedulerActive to false and then blocks
				// (thread.join()) waiting for this core's real host thread to return; without this
				// check, if the main core happened to be idling when shutdown was requested (e.g.
				// right after a game calls coreinit.exit(), which suspends its own thread and lets
				// the core go idle), that join() would never complete and the whole shutdown -
				// including returning to the game list - would hang indefinitely.
				if (!sSchedulerActive.load(std::memory_order::relaxed))
					Fiber::Switch(*GetSchedulerFiber()); // switch back to original thread to exit
			}
			else
			{
				// wait for semaphore (only in multicore mode)
				g_coreRunQueueThreadCount[t_assignedCoreIndex].waitUntilNonZero();
				if (!sSchedulerActive.load(std::memory_order::relaxed))
					Fiber::Switch(*GetSchedulerFiber()); // switch back to original thread to exit
			}
		}
	}

	void __OSThreadSwitchToNext()
	{
		cemu_assert_debug(__OSHasSchedulerLock());

		OSHostThread* hostThread = (OSHostThread*)Fiber::GetFiberPrivateData();
        cemu_assert_debug(hostThread);

#if defined(__ANDROID__)
		// CORRECAO (freeze antes do GX2Init): no Android cada fiber e uma pthread propria, entao
		// t_assignedCoreIndex (thread_local) so era gravado UMA vez, no inicio do fiber
		// (__OSFiberThreadEntry). Se a thread do jogo depois e retomada por OUTRO core
		// (hostThread->selectedCore muda em __OSSwitchToThreadFiber), o valor ficava velho: o
		// codigo abaixo escolhia a run queue / o fiber idle do core ERRADO e fazia Fiber::Switch()
		// para um fiber idle que ja esta ativo em outra pthread, dessincronizando o handoff por
		// semaforo e deixando a thread presa segurando o scheduler lock para sempre. Em
		// ucontext/Windows isso nao ocorre porque a thread real do core e a mesma (TLS correto).
		t_assignedCoreIndex = AndroidHostCoreIndex(hostThread->selectedCore);
#endif

		//if (ppcInterpreterCurrentInstance)
		//	debug_printf("Core %d store thread %08x (t = %d)\n", hostThread->ppcInstance.sprNew.UPIR, memory_getVirtualOffsetFromPointer(hostThread->thread), t_assignedCoreIndex);

		// store context of current thread
		__OSStoreThread(OSGetCurrentThread(), &hostThread->ppcInstance);
		cemu_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr);

		if (!sSchedulerActive.load(std::memory_order::relaxed))
		{
			__OSUnlockScheduler();
			Fiber::Switch(*GetSchedulerFiber()); // switch back to original thread entry for it to exit
		}
		// choose core
		static uint32 _coreCounter = 0;

		sint32 coreIndex;
		if (g_isMulticoreMode)
			coreIndex = t_assignedCoreIndex;
		else
		{
			coreIndex = _coreCounter;
			_coreCounter = (_coreCounter + 1) % 3;
		}

		// if main thread then dont forget to do update checks
		bool isMainThread = g_isMulticoreMode == false || t_assignedCoreIndex == 1;

		// find next thread to run
		// for main thread we force switching to the idle loop since it calls __OSCheckSystemEvents()
		if(isMainThread)
			Fiber::Switch(*g_idleLoopFiber[t_assignedCoreIndex]);
		else if (OSThread_t* nextThread = __OSGetNextRunableThread(coreIndex))
		{
			cemu_assert_debug(nextThread->state == OSThread_t::THREAD_STATE::STATE_RUNNING);
			__OSSwitchToThreadFiber(nextThread, coreIndex);
		}
		else
		{
			Fiber::Switch(*g_idleLoopFiber[t_assignedCoreIndex]);
		}

		cemu_assert_debug(__OSHasSchedulerLock());	
#if defined(__ANDROID__)
		// fomos retomados possivelmente em outro core (ver comentario no inicio da funcao)
		t_assignedCoreIndex = AndroidHostCoreIndex(hostThread->selectedCore);
#endif
		cemu_assert_debug(g_isMulticoreMode == false || hostThread->selectedCore == t_assignedCoreIndex);

		// received next time slice, load self again
		__OSLoadThread(hostThread->m_thread, &hostThread->ppcInstance, hostThread->selectedCore);
		__OSThreadStartTimeslice(hostThread->m_thread, &hostThread->ppcInstance);
	}

#ifdef __arm64__
	void __OSFiberThreadEntry(uint32 _high, uint32 _low)
	{
		uint64 _thread = (uint64) _high << 32 | _low;
#else
	void __OSFiberThreadEntry(void* _thread)
	{
#endif
#if defined(__ANDROID__)
		ExceptionHandler_InstallAltStackForCurrentThread(); // V11.63: cada fiber e uma pthread propria (sigaltstack e por thread)
#endif
		OSHostThread* hostThread = (OSHostThread*)_thread;

#if defined(__ANDROID__)
		// See the matching comment in __OSThreadCoreIdle: this fiber's real
		// pthread starts with a fresh, zeroed t_assignedCoreIndex on Android.
		// __OSSwitchToThreadFiber() always sets hostThread->selectedCore right
		// before switching into us, so that's the correct value to adopt here -
		// everything downstream in this thread's own __OSThreadSwitchToNext()
		// calls (run queue lookups, idle fiber selection, etc.) depends on it.
		t_assignedCoreIndex = AndroidHostCoreIndex(hostThread->selectedCore);
#endif

		ConfigureHostFloatingPointEnvironment();

#if defined(__ANDROID__)
		// Not updated per-iteration (that loop can run many thousands of times per second --
		// too hot a path for a mutex+format call). The exact PPC instructionPointer/registers at
		// the moment of a crash are already captured separately by the crash handler itself via
		// PPCInterpreter_getCurrentInstance(), so this is just enough to know which emulated
		// thread's fiber was active if we hang/freeze without actually crashing.
		Watchdog_SetThreadStatus(fmt::format("core {} - running emulated OSThread (host ptr {})", (uintptr_t)t_assignedCoreIndex, (void*)hostThread->m_thread));
#endif

		PPCInterpreter_t* hCPU = &hostThread->ppcInstance;
		__OSLoadThread(hostThread->m_thread, hCPU, hostThread->selectedCore);
		__OSThreadStartTimeslice(hostThread->m_thread, &hostThread->ppcInstance);
		__OSUnlockScheduler(); // lock is always held when switching to a fiber, so we need to unlock it here
#if defined(__ANDROID__)
		AndroidThreadStartDelay(hostThread->m_thread);
#endif
		while (true)
		{
			if (hCPU->remainingCycles > 0)
			{
				// try to enter recompiler immediately
				PPCRecompiler_attemptEnterWithoutRecompile(hCPU, hCPU->instructionPointer);
				// keep executing as long as there are cycles left
				while ((--hCPU->remainingCycles) >= 0)
					PPCInterpreterSlim_executeInstruction(hCPU);
			}

			// reset reservation
			hCPU->reservedMemAddr = 0;
			hCPU->reservedMemValue = 0;

			// reschedule
			__OSLockScheduler();
			__OSThreadSwitchToNext();
			__OSUnlockScheduler();
		}
	}

#if BOOST_OS_LINUX
	#include <unistd.h>
	#include <sys/prctl.h>

	std::vector<pid_t> g_schedulerThreadIds;
	std::mutex g_schedulerThreadIdsLock;

	std::vector<pid_t>& OSGetSchedulerThreadIds()
	{
		std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
		return g_schedulerThreadIds;
	}
#endif

	void OSSchedulerCoreEmulationThread(void* _assignedCoreIndex)
	{
		SetThreadName(fmt::format("OSSched[core={}]", (uintptr_t)_assignedCoreIndex).c_str());
		t_assignedCoreIndex = (sint32)(uintptr_t)_assignedCoreIndex;

#if defined(__ANDROID__)
		// PPC core scheduler threads recurse deeply (recompiler/interpreter call chains) and are
		// where the emulated game code actually runs, so they're the most likely place for a
		// stack overflow or a crash inside a specific title's recompiled code. Without its own
		// alt-signal-stack, a stack-overflow crash on this thread would have no room left to run
		// our crash handler at all and die with nothing in log.txt.
		ExceptionHandler_InstallAltStackForCurrentThread();
		AndroidCpu::PreferFastCores("nucleo PPC");
		Watchdog_SetThreadStatus(fmt::format("core {} - starting up", (uintptr_t)_assignedCoreIndex));
#endif

		ConfigureHostFloatingPointEnvironment();

#if BOOST_OS_LINUX
		if (g_gdbstub)
		{
			// need to allow the GDBStub to attach to our thread
			prctl(PR_SET_DUMPABLE, (unsigned long)1);
			prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY);
		}

		pid_t tid = gettid();
		{
			std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
			g_schedulerThreadIds.emplace_back(tid);
		}
#endif

		t_schedulerFiber = Fiber::PrepareCurrentThread();
#if defined(__ANDROID__)
		g_schedulerFiberPerCore[g_isMulticoreMode ? (t_assignedCoreIndex % 3) : 0] = t_schedulerFiber;
#endif

		// create scheduler idle fiber and switch to it
#if defined(__ANDROID__)
		Watchdog_SetThreadStatus(fmt::format("core {} - creating idle fiber", (uintptr_t)_assignedCoreIndex));
#endif
		g_idleLoopFiber[t_assignedCoreIndex] = new Fiber(__OSThreadCoreIdle, (void*)(uintptr_t)t_assignedCoreIndex, nullptr);
		if (PPCInterpreter_getCurrentInstance() != nullptr)
			cemuLog_log(LogType::Force, "OSSchedulerCoreEmulationThread: PPCInterpreter_getCurrentInstance() unexpectedly non-null before scheduler start (core {})", (uintptr_t)_assignedCoreIndex);
		cemu_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr);
		__OSLockScheduler();
#if defined(__ANDROID__)
		Watchdog_SetThreadStatus(fmt::format("core {} - switching into idle fiber (first fiber switch on this thread)", (uintptr_t)_assignedCoreIndex));
#endif
		Fiber::Switch(*g_idleLoopFiber[t_assignedCoreIndex]);
		// returned from scheduler loop, exit thread
#if defined(__ANDROID__)
		Watchdog_SetThreadStatus(fmt::format("core {} - scheduler loop returned, thread exiting", (uintptr_t)_assignedCoreIndex));
#endif
		if (__OSHasSchedulerLock())
			cemuLog_log(LogType::Force, "OSSchedulerCoreEmulationThread: scheduler lock still held on thread exit (core {})", (uintptr_t)_assignedCoreIndex);
		cemu_assert_debug(!__OSHasSchedulerLock());
#if defined(__ANDROID__)
		Watchdog_ClearThreadStatus();
#endif
	}

	std::vector<std::thread::native_handle_type> g_schedulerThreadHandles;

	std::vector<std::thread::native_handle_type>& OSGetSchedulerThreads()
	{
		return g_schedulerThreadHandles;
	}

	// starts PPC core emulation
	void OSSchedulerBegin(sint32 numCPUEmulationThreads)
	{
		std::unique_lock _lock(sSchedulerStateMtx);
		if (sSchedulerActive.exchange(true))
			return;
		cemu_assert_debug(numCPUEmulationThreads == 1 || numCPUEmulationThreads == 3);
		g_isMulticoreMode = numCPUEmulationThreads > 1;
		if (numCPUEmulationThreads == 1)
			sSchedulerThreads.emplace_back(OSSchedulerCoreEmulationThread, (void*)0);
		else if (numCPUEmulationThreads == 3)
		{
			for (size_t i = 0; i < 3; i++)
				sSchedulerThreads.emplace_back(OSSchedulerCoreEmulationThread, (void*)i);
		}
		else
			cemu_assert_debug(false);
		for (auto& it : sSchedulerThreads)
			g_schedulerThreadHandles.emplace_back(it.native_handle());
	}

    // shuts down all scheduler host threads and deletes all fibers and ppc threads
	void OSSchedulerEnd()
	{
		std::unique_lock _lock(sSchedulerStateMtx);
		sSchedulerActive.store(false);
		for (size_t i = 0; i < Espresso::CORE_COUNT; i++)
			g_coreRunQueueThreadCount[i].increment(); // make sure to wake up cores if they are paused and waiting for runnable threads
		// wait for threads to stop execution
		for (auto& threadItr : sSchedulerThreads)
			threadItr.join();
		sSchedulerThreads.clear();
		g_schedulerThreadHandles.clear();
#if defined(__ANDROID__)
		for (auto& f : g_schedulerFiberPerCore)
			f = nullptr; // V11.56: as threads originais ja terminaram; evita ponteiro velho na proxima abertura
#endif
#if BOOST_OS_LINUX
		{
			std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
			g_schedulerThreadIds.clear();
		}
#endif
		// clean up all fibers
		for (auto& it : g_idleLoopFiber)
		{
			delete it;
			it = nullptr;
		}
		for (auto& it : s_threadToFiber)
		{
			OSHostThread* hostThread = it.second;
			delete hostThread;
		}
		s_threadToFiber.clear();
	}

	bool OSIsSchedulerActive()
	{
		return sSchedulerActive;
	}

	CafeStaticVar<OSThread_t, PPC_CORE_COUNT> s_defaultThreads{coreinit::g_coreinitStaticData};
	CafeStaticVar<uint8, PPC_CORE_COUNT * 1024 * 1024> s_stack{coreinit::g_coreinitStaticData};

	OSThread_t* OSGetDefaultThread(sint32 coreIndex)
	{
		if (coreIndex < 0 || coreIndex >= PPC_CORE_COUNT)
			return nullptr;
		return s_defaultThreads.GetPtr() + coreIndex;
	}

	void* OSGetDefaultThreadStack(sint32 coreIndex, uint32& size)
	{
		if (coreIndex < 0 || coreIndex >= PPC_CORE_COUNT)
			return nullptr;
		size = 1024 * 1024;
		return s_stack.GetPtr() + coreIndex * size;
	}

	void OSInitThreadQueue(OSThreadQueue* threadQueue)
	{
		threadQueue->head = nullptr;
		threadQueue->tail = nullptr;
		threadQueue->userData = nullptr;
		threadQueue->ukn0C = 0;
	}
	
	void OSInitThreadQueueEx(OSThreadQueue* threadQueue, void* userData)
	{
		threadQueue->head = nullptr;
		threadQueue->tail = nullptr;
		threadQueue->userData = userData;
		threadQueue->ukn0C = 0;
	}
	
	/* Thread terminator threads (for calling thread deallocators) */
	struct TerminatorThread 
	{
		struct DeallocatorQueueEntry
		{
			DeallocatorQueueEntry() = default;
			DeallocatorQueueEntry(OSThread_t* thread, MEMPTR<void> stack, MEMPTR<void> deallocatorFunc) : thread(thread), stack(stack), deallocatorFunc(deallocatorFunc) {};

			OSThread_t* thread{};
			MEMPTR<void> stack;
			MEMPTR<void> deallocatorFunc;
		};

		CafeStaticVar<OSThread_t> terminatorThread{coreinit::g_coreinitStaticData};
		CafeStaticVar<uint8, 16 * 1024> threadStack{coreinit::g_coreinitStaticData};
		CafeStaticVar<char, 64> threadName{coreinit::g_coreinitStaticData};
		CafeStaticVar<OSSemaphore> semaphoreQueuedDeallocators{coreinit::g_coreinitStaticData};
		ConcurrentQueue<DeallocatorQueueEntry> queueDeallocators;
	};

	TerminatorThread s_terminatorThreads[PPC_CORE_COUNT];

	void __OSTerminatorThreadFunc(PPCInterpreter_t* hCPU)
	{
		uint32 coreIndex = OSGetCoreId();
		while (OSWaitSemaphore(s_terminatorThreads[coreIndex].semaphoreQueuedDeallocators.GetPtr()))
		{
			TerminatorThread::DeallocatorQueueEntry queueEntry;
			s_terminatorThreads[coreIndex].queueDeallocators.pop(queueEntry);
			PPCCoreCallback(queueEntry.deallocatorFunc, queueEntry.thread, queueEntry.stack);
		}
		osLib_returnFromFunction(hCPU, 0);
	}

	// queue thread deallocation to run after current thread finishes
	// the termination threads run at a higher priority on the same core
	void __OSQueueThreadDeallocation(OSThread_t* thread)
	{
		uint32 coreIndex = OSGetCoreId();
		TerminatorThread::DeallocatorQueueEntry queueEntry(thread, thread->stackEnd, thread->deallocatorFunc);
		s_terminatorThreads[coreIndex].queueDeallocators.push(queueEntry);
		OSSignalSemaphoreInternal(s_terminatorThreads[coreIndex].semaphoreQueuedDeallocators.GetPtr(), false); // do not reschedule here! Current thread must not be interrupted otherwise deallocator will run too early
	}

	void __OSInitTerminatorThreads()
	{
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			s_terminatorThreads[i].queueDeallocators.clear();
			OSInitSemaphore(s_terminatorThreads[i].semaphoreQueuedDeallocators.GetPtr(), 0);
			sprintf(s_terminatorThreads[i].threadName.GetPtr(), "{SYS Thread Terminator Core %d}", i);
			OSCreateThreadType(s_terminatorThreads[i].terminatorThread.GetPtr(), PPCInterpreter_makeCallableExportDepr(__OSTerminatorThreadFunc), 0, nullptr, (uint8*)s_terminatorThreads[i].threadStack.GetPtr() + s_terminatorThreads[i].threadStack.GetByteSize(), (sint32)s_terminatorThreads[i].threadStack.GetByteSize(), 0, 1 << i, OSThread_t::THREAD_TYPE::TYPE_IO);
			OSSetThreadName(s_terminatorThreads[i].terminatorThread.GetPtr(), s_terminatorThreads[i].threadName.GetPtr());
			OSResumeThread(s_terminatorThreads[i].terminatorThread.GetPtr());
		}
	}

	CafeStaticVar<std::array<char, 64>, PPC_CORE_COUNT> _defaultThreadName{coreinit::g_coreinitStaticData};

	void __OSInitDefaultThreads()
	{
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			sprintf(_defaultThreadName[i].data(), "Default Core %d", i);
			OSThread_t* coreDefaultThread = coreinit::OSGetDefaultThread(i);
			uint32 stackSize;
			void* stackBase = coreinit::OSGetDefaultThreadStack(i, stackSize);
			coreinit::OSCreateThreadType(coreDefaultThread, MPTR_NULL, 0, nullptr, (uint8*)stackBase + stackSize, stackSize, 16, 1 << i, OSThread_t::THREAD_TYPE::TYPE_APP);
			coreinit::OSSetThreadName(coreDefaultThread, _defaultThreadName[i].data());
		}
	}

	void MapThreadExports()
	{
		cafeExportRegister("coreinit", OSCreateThreadType, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSCreateThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", __OSCreateThreadType, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSExitThread, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSGetCurrentThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadSpecific, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadSpecific, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadName, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadName, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSRunThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSDetachThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSJoinThread, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSResumeThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSContinueThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSuspendThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", __OSSuspendThreadNolock, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSleepThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSWakeupThread, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSYieldThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSleepTicks, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSSetThreadDeallocator, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadCleanupCallback, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadPriority, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadPriority, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadAffinity, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadAffinity, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSIsThreadTerminated, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSIsThreadSuspended, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSCancelThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSTestThreadCancel, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSGetDefaultThread, LogType::CoreinitThread);

		// OSThreadQueue
		cafeExportRegister("coreinit", OSInitThreadQueue, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSInitThreadQueueEx, LogType::CoreinitThread);
    }

	void InitializeThread()
	{
		OSInitThreadQueue(g_activeThreadQueue.GetPtr());
		for (sint32 i = 0; i < Espresso::CORE_COUNT; i++)
		{
			g_coreRunQueueThreadCount[i].reset();
			OSInitThreadQueue(g_coreRunQueue.GetPtr() + i);
		}
		for (sint32 i = 0; i < Espresso::CORE_COUNT; i++)
			__currentCoreThread[i] = nullptr;
		__OSInitDefaultThreads();
		__OSInitTerminatorThreads();
	}
}
