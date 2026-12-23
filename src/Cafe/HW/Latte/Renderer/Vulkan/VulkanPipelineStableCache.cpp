#if defined(__ANDROID__)
#include "Common/AndroidCpuAffinity.h"
#endif
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanPipelineCompiler.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanPipelineStableCache.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LattePerformanceMonitor.h"
#include "Cafe/HW/Latte/Core/LatteCachedFBO.h"
#include "Cafe/OS/libs/gx2/GX2.h"
#include "config/ActiveSettings.h"
#include "config/CemuConfig.h"
#include "util/helpers/Serializer.h"
#include "Cafe/HW/Latte/Common/RegisterSerializer.h"
#include "Cemu/FileCache/FileCache.h"
#include "Cafe/HW/Latte/Core/LatteShaderCache.h"
#include "util/helpers/helpers.h"
#if defined(__ANDROID__)
#include <unistd.h>
#endif
#include <openssl/sha.h>

struct
{
	uint32 pipelineLoadIndex;
	uint32 pipelineMaxFileIndex;
	
	std::atomic_uint32_t pipelinesQueued;
	std::atomic_uint32_t pipelinesLoaded;
}g_vkCacheState;

VulkanPipelineStableCache g_vkPipelineStableCacheInstance;

VulkanPipelineStableCache& VulkanPipelineStableCache::GetInstance()
{
	return g_vkPipelineStableCacheInstance;
}

#if defined(__ANDROID__)
// ---- Mandacaru: PIPELINES LENTOS ----
// No Turnip alguns pipelines levam 12 a 19 s para compilar (visto no log: tempo=18742ms). Como o projeto serializa a criacao de pipelines
// (mutex global), a tela "Loading cached pipelines" fica parada em ~97% esperando esse unico pipeline. Aqui o emulador APRENDE quais sao:
// todo pipeline que leva >= 4 s e gravado em <titulo>_vkslowpipelines.txt (VS PS GS, hexadecimal) e, nas proximas aberturas, a pre-carga
// PULA esses pipelines (eles so serao compilados quando o jogo realmente precisar deles, em segundo plano).
#include <set>
#include <tuple>
#include <fstream>
#include <atomic>
#include <unordered_set>
#include <unordered_map>
static std::mutex s_slowPipelinesMutex;
static std::set<std::tuple<uint64, uint64, uint64>> s_slowPipelines;
// Mandacaru: nos logs do S20 FE o tempo de compilacao depende do VERTEX SHADER (VS dfb3201f7bd94850 = 11-14 s com qualquer PS; VS
// f32b2ace64b1e965 = 16-22 s com qualquer PS). Por isso tambem se guarda o conjunto de VS lentos: todo pipeline com um desses VS e tratado como lento.
static std::unordered_set<uint64> s_slowVs;
// Mandacaru (diagnostico): tamanho do SPIR-V (palavras de 32 bits) e do GLSL (bytes) por hash de shader, para o log de pipelines lentos.
static std::mutex s_shaderSizesMutex;
static std::unordered_map<uint64, std::pair<uint32, uint32>> s_shaderSizes;
void VkShaderSizes_Record(uint64 hash, uint32 spirvWords, uint32 glslBytes)
{
	std::lock_guard<std::mutex> lk(s_shaderSizesMutex);
	if (s_shaderSizes.size() < 20000)
		s_shaderSizes[hash] = { spirvWords, glslBytes };
}
static std::string VkShaderSizes_Describe(uint64 hash)
{
	std::lock_guard<std::mutex> lk(s_shaderSizesMutex);
	auto it = s_shaderSizes.find(hash);
	if (it == s_shaderSizes.end())
		return "tamanho?";
	return fmt::format("spirv={} palavras glsl={} bytes", it->second.first, it->second.second);
}
static fs::path s_slowPipelinesPath;
static std::atomic<uint32> s_slowPipelinesSkipped{0};

static void VkSlowPipelines_Load(const fs::path& path)
{
	std::lock_guard<std::mutex> lk(s_slowPipelinesMutex);
	s_slowPipelinesPath = path;
	s_slowPipelines.clear();
	s_slowVs.clear();
	std::ifstream f(path);
	std::string vs, ps, gs;
	while (f >> vs >> ps >> gs)
	{
		try
		{
			s_slowPipelines.emplace(std::stoull(vs, nullptr, 16), std::stoull(ps, nullptr, 16), std::stoull(gs, nullptr, 16));
			if (std::stoull(vs, nullptr, 16) != 0)
				s_slowVs.insert(std::stoull(vs, nullptr, 16));
		}
		catch (...)
		{
		}
	}
	cemuLog_log(LogType::Force, "[Pipeline] lista de pipelines lentos: {} conhecido(s), {} vertex shader(s) lento(s) (pipelines com esses VS serao pulados na pre-carga e compilados por ultimo)", s_slowPipelines.size(), s_slowVs.size());
}

// Mandacaru: VS conhecido como lento? (usado pela pre-carga e pela fila de compilacao assincrona em VulkanPipelineCompiler.cpp)
bool VkSlowPipelines_IsSlowVS(uint64 vs)
{
	if (vs == 0)
		return false;
	std::lock_guard<std::mutex> lk(s_slowPipelinesMutex);
	return s_slowVs.find(vs) != s_slowVs.end();
}

static bool VkSlowPipelines_IsSlow(uint64 vs, uint64 ps, uint64 gs)
{
	std::lock_guard<std::mutex> lk(s_slowPipelinesMutex);
	return s_slowPipelines.find(std::make_tuple(vs, ps, gs)) != s_slowPipelines.end();
}

// chamado por PipelineCompiler::Compile (VulkanPipelineCompiler.cpp)
void VkSlowPipelines_Record(uint64 vs, uint64 ps, uint64 gs, long long ms)
{
	std::lock_guard<std::mutex> lk(s_slowPipelinesMutex);
	if (vs != 0)
		s_slowVs.insert(vs);
	if (!s_slowPipelines.emplace(vs, ps, gs).second)
		return;
	cemuLog_log(LogType::Force, "[Pipeline] LENTO: VS={:016x} PS={:016x} GS={:016x} levou {} ms; sera pulado na pre-carga da proxima vez | VS: {} | PS: {}", vs, ps, gs, ms, VkShaderSizes_Describe(vs), VkShaderSizes_Describe(ps));
	if (s_slowPipelinesPath.empty())
		return;
	std::ofstream f(s_slowPipelinesPath, std::ios::app);
	f << fmt::format("{:016x} {:016x} {:016x}\n", vs, ps, gs);
}
#endif

uint32 VulkanPipelineStableCache::BeginLoading(uint64 cacheTitleId)
{
	std::error_code ec;
	fs::create_directories(ActiveSettings::GetCachePath("shaderCache/transferable"), ec);
	const auto pathCacheFile = ActiveSettings::GetCachePath("shaderCache/transferable/{:016x}_vkpipeline.bin", cacheTitleId);
#if defined(__ANDROID__)
	VkSlowPipelines_Load(ActiveSettings::GetCachePath("shaderCache/transferable/{:016x}_vkslowpipelines.txt", cacheTitleId));
	s_slowPipelinesSkipped = 0;
#endif
	
	// init cache loader state
	g_vkCacheState.pipelineLoadIndex = 0;
	g_vkCacheState.pipelineMaxFileIndex = 0;
	g_vkCacheState.pipelinesLoaded = 0;
	g_vkCacheState.pipelinesQueued = 0;
	
	// start async compilation threads
	m_compilationCount.store(0);	
	m_compilationQueue.clear();

	// get core count
	uint32 cpuCoreCount = GetPhysicalCoreCount();
	m_numCompilationThreads = std::clamp(cpuCoreCount, 1u, 8u);

	// Limitar threads do compilador de shaders: this pool is the more RAM-hungry of the two
	// shader/pipeline compiler pools - it fires all of its threads at once, in a burst, right
	// at game boot, to precompile the entire transferable pipeline cache. See the identical
	// check in VulkanPipelineCompiler.cpp for why this matters. Applied before the Nvidia
	// driver workaround below on purpose: that workaround exists to avoid a driver bug, so it
	// must always have the final say (1 thread) regardless of what this option requests.
	if (GetConfig().limit_shader_compiler_threads)
		m_numCompilationThreads = std::min<uint32>(m_numCompilationThreads.load(), 2u);

#if defined(__ANDROID__)
	// Mandacaru: cada thread compilando um pipeline segura muita RAM no driver e a criacao no driver ja e serializada no
	// Android, entao mais threads gastam memoria sem ganhar quase nada
	if (GetConfig().mandacaru_preload_ram_limit.GetValue())
	{
		const uint64 ramBytes = (uint64)sysconf(_SC_PHYS_PAGES) * (uint64)sysconf(_SC_PAGE_SIZE);
		m_numCompilationThreads = std::min<uint32>(m_numCompilationThreads.load(), ramBytes < 6ull * 1024 * 1024 * 1024 ? 1u : 2u);
	}
#endif

	if (VulkanRenderer::GetInstance()->GetDisableMultithreadedCompilation())
		m_numCompilationThreads = 1;

	cemuLog_log(LogType::Force, "[Pipeline] threads da pre-carga: {}", m_numCompilationThreads.load());

	for (uint32 i = 0; i < m_numCompilationThreads; i++)
	{
		std::thread compileThread(&VulkanPipelineStableCache::CompilerThread, this);
		compileThread.detach();
	}

	// open cache file or create it
	cemu_assert_debug(s_cache == nullptr);
	s_cache = FileCache::Open(pathCacheFile, true, LatteShaderCache_getPipelineCacheExtraVersion(cacheTitleId));
	if (!s_cache)
	{
		cemuLog_log(LogType::Force, "Failed to open or create Vulkan pipeline cache file: {}", _pathToUtf8(pathCacheFile));
		return 0;
	}
	else
	{
		s_cache->UseCompression(false);
		g_vkCacheState.pipelineMaxFileIndex = s_cache->GetMaximumFileIndex();
	}
	return s_cache->GetFileCount();
}

bool VulkanPipelineStableCache::UpdateLoading(uint32& pipelinesLoadedTotal, uint32& pipelinesMissingShaders)
{
	pipelinesLoadedTotal = g_vkCacheState.pipelinesLoaded;
	pipelinesMissingShaders = 0;
	if (GetConfig().mandacaru_precompile_all.GetValue())
	{
		// Mandacaru: progresso da pre-compilacao completa a cada ~15 s (o log fica visivel mesmo se a espera for longa)
		static auto s_lastProgressLog = std::chrono::steady_clock::now();
		const auto now = std::chrono::steady_clock::now();
		if (now - s_lastProgressLog >= std::chrono::seconds(15))
		{
			s_lastProgressLog = now;
			cemuLog_log(LogType::Force, "[Pipeline] pre-compilacao completa: {} compilados / {} na fila / ate o indice {} de {} (nada e pulado)", (uint32)g_vkCacheState.pipelinesLoaded, (uint32)g_vkCacheState.pipelinesQueued, (uint32)g_vkCacheState.pipelineLoadIndex, (uint32)g_vkCacheState.pipelineMaxFileIndex);
		}
	}
	// s_cache can be null if the cache file failed to open/create (e.g. corrupted file that
	// could not be recreated, or no write permission). Without this check, pipelineLoadIndex(0)
	// <= pipelineMaxFileIndex(0) is still true and we'd dereference a null s_cache below -> SIGSEGV.
	if (!s_cache)
		return false;
	while (g_vkCacheState.pipelineLoadIndex <= g_vkCacheState.pipelineMaxFileIndex)
	{
		if (m_compilationQueue.size() >= 50)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			return true; // queue up to 50 entries at a time
		}

		uint64 fileNameA, fileNameB;
		std::vector<uint8> fileData;
		if (s_cache->GetFileByIndex(g_vkCacheState.pipelineLoadIndex, &fileNameA, &fileNameB, fileData))
		{
			// queue for async compilation
			g_vkCacheState.pipelinesQueued++;
			m_compilationQueue.push(std::move(fileData));
			g_vkCacheState.pipelineLoadIndex++;
			return true;
		}
		g_vkCacheState.pipelineLoadIndex++;
	}
	if (g_vkCacheState.pipelinesLoaded != g_vkCacheState.pipelinesQueued)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return true; // pipelines still compiling
	}
	return false; // done
}

void VulkanPipelineStableCache::EndLoading()
{
	// shut down compilation threads
	uint32 threadCount = m_numCompilationThreads;
	m_numCompilationThreads = 0; // signal thread shutdown
	for (uint32 i = 0; i < threadCount; i++)
	{
		m_compilationQueue.push({}); // push empty workload for every thread. Threads then will shutdown after checking for m_numCompilationThreads == 0
	}
	// keep cache file open for writing of new pipelines
}

void VulkanPipelineStableCache::Close()
{
    if(s_cache)
    {
        delete s_cache;
        s_cache = nullptr;
    }
}

struct CachedPipeline
{
	struct ShaderHash
	{
		uint64 baseHash;
		uint64 auxHash;
		bool isPresent{};

		void set(uint64 baseHash, uint64 auxHash)
		{
			this->baseHash = baseHash;
			this->auxHash = auxHash;
			this->isPresent = true;
		}
	};

	ShaderHash vsHash; // includes fetch shader
	ShaderHash gsHash;
	ShaderHash psHash;

	Latte::GPUCompactedRegisterState gpuState;
};

VkFormat __getColorBufferVkFormat(const uint32 index, const LatteContextRegister& lcr)
{
	Latte::E_GX2SURFFMT colorBufferFormat = LatteMRT::GetColorBufferFormat(index, lcr);
	VulkanRenderer::FormatInfoVK texFormatInfo;
	VulkanRenderer::GetInstance()->GetTextureFormatInfoVK(colorBufferFormat, false, Latte::E_DIM::DIM_2D, 1280, 720, &texFormatInfo);
	return texFormatInfo.vkImageFormat;
}

void __getDepthBufferVkFormat(const LatteContextRegister& lcr, VkFormat& dbFormat, bool& hasStencil)
{
	Latte::E_GX2SURFFMT format = LatteMRT::GetDepthBufferFormat(lcr);
	VulkanRenderer::FormatInfoVK texFormatInfo;
	VulkanRenderer::GetInstance()->GetTextureFormatInfoVK(format, true, Latte::E_DIM::DIM_2D, 1280, 720, &texFormatInfo);
	dbFormat = texFormatInfo.vkImageFormat;
	hasStencil = (texFormatInfo.vkImageAspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
}

// create placeholder renderpass for cached pipeline
VKRObjectRenderPass* __CreateTemporaryRenderPass(const LatteDecompilerShader* pixelShader, const LatteContextRegister& lcr)
{
	VKRObjectRenderPass::AttachmentInfo_t attachmentInfo;

	uint8 cbMask = LatteMRT::GetActiveColorBufferMask(pixelShader, lcr);
	bool dbMask = LatteMRT::GetActiveDepthBufferMask(lcr);

	for (int i = 0; i < 8; ++i)
	{
		if ((cbMask & (1 << i)) == 0)
		{
			attachmentInfo.colorAttachment[i].viewObj = nullptr;
			continue;
		}
		// setup color attachment
		attachmentInfo.colorAttachment[i].viewObj = nullptr;
		attachmentInfo.colorAttachment[i].isPresent = true;
		attachmentInfo.colorAttachment[i].format = __getColorBufferVkFormat(i, lcr);
	}

	// setup depth attachment
	if (dbMask)
	{
		attachmentInfo.depthAttachment.viewObj = nullptr;
		attachmentInfo.depthAttachment.isPresent = true;
		VkFormat dbFormat;
		bool hasStencil;
		__getDepthBufferVkFormat(lcr, dbFormat, hasStencil);
		attachmentInfo.depthAttachment.format = dbFormat;
		attachmentInfo.depthAttachment.hasStencil = hasStencil;
	}
	else
	{
		// no depth attachment
		attachmentInfo.depthAttachment.viewObj = nullptr;
		attachmentInfo.depthAttachment.isPresent = false;
	}

	return new VKRObjectRenderPass(attachmentInfo);
}

void VulkanPipelineStableCache::LoadPipelineFromCache(std::span<uint8> fileData)
{
	static FSpinlock s_spinlockSharedInternal;

	// deserialize file
	LatteContextRegister* lcr = new LatteContextRegister();
	s_spinlockSharedInternal.lock();
	CachedPipeline* cachedPipeline = new CachedPipeline();
	s_spinlockSharedInternal.unlock();

	MemStreamReader streamReader(fileData.data(), fileData.size());
	if (!DeserializePipeline(streamReader, *cachedPipeline))
	{
		// failed to deserialize
		s_spinlockSharedInternal.lock();
		delete lcr;
		delete cachedPipeline;
		s_spinlockSharedInternal.unlock();
		return;
	}
#if defined(__ANDROID__)
	// Mandacaru: pipeline conhecido como LENTO (>= 4 s no Turnip): nao compila na pre-carga. Fica sem marcar como "em cache", entao o jogo o
	// compila sob demanda (em segundo plano) se algum dia precisar dele.
	// Modo "Pre-compilar tudo antes de entrar" (mandacaru_precompile_all): nao pula nenhum pipeline lento.
	if (!GetConfig().mandacaru_precompile_all.GetValue() &&
		((GetConfig().mandacaru_pipeline_slow_last.GetValue() && VkSlowPipelines_IsSlowVS(cachedPipeline->vsHash.isPresent ? (uint64)cachedPipeline->vsHash.baseHash : 0ull)) ||
		VkSlowPipelines_IsSlow(cachedPipeline->vsHash.isPresent ? (uint64)cachedPipeline->vsHash.baseHash : 0ull,
							   cachedPipeline->psHash.isPresent ? (uint64)cachedPipeline->psHash.baseHash : 0ull,
							   cachedPipeline->gsHash.isPresent ? (uint64)cachedPipeline->gsHash.baseHash : 0ull)))
	{
		const uint32 n = ++s_slowPipelinesSkipped;
		if (n <= 20)
			cemuLog_log(LogType::Force, "[Pipeline] pre-carga PULOU o pipeline lento #{} (VS={:016x} PS={:016x})", n, (uint64)cachedPipeline->vsHash.baseHash, (uint64)cachedPipeline->psHash.baseHash);
		s_spinlockSharedInternal.lock();
		delete lcr;
		delete cachedPipeline;
		s_spinlockSharedInternal.unlock();
		return;
	}
#endif
	// restored register view from compacted state
	Latte::LoadGPURegisterState(*lcr, cachedPipeline->gpuState);

	LatteDecompilerShader* vertexShader = nullptr;
	LatteDecompilerShader* geometryShader = nullptr;
	LatteDecompilerShader* pixelShader = nullptr;
	// find vertex shader
	if (cachedPipeline->vsHash.isPresent)
	{
		vertexShader = LatteSHRC_FindVertexShader(cachedPipeline->vsHash.baseHash, cachedPipeline->vsHash.auxHash);
		if (!vertexShader)
		{
			cemuLog_logDebug(LogType::Force, "Vertex shader not found in cache");
			return;
		}
	}
	// find geometry shader
	if (cachedPipeline->gsHash.isPresent)
	{
		geometryShader = LatteSHRC_FindGeometryShader(cachedPipeline->gsHash.baseHash, cachedPipeline->gsHash.auxHash);
		if (!geometryShader)
		{
			cemuLog_logDebug(LogType::Force, "Geometry shader not found in cache");
			return;
		}
	}
	// find pixel shader
	if (cachedPipeline->psHash.isPresent)
	{
		pixelShader = LatteSHRC_FindPixelShader(cachedPipeline->psHash.baseHash, cachedPipeline->psHash.auxHash);
		if (!pixelShader)
		{
			cemuLog_logDebug(LogType::Force, "Pixel shader not found in cache");
			return;
		}
	}
	// create temporary renderpass
	if (!pixelShader)
	{
		cemu_assert_debug(false);
		return;
	}
	auto renderPass = __CreateTemporaryRenderPass(pixelShader, *lcr);
	// create pipeline info
	m_pipelineIsCachedLock.lock();
	PipelineInfo* pipelineInfo = new PipelineInfo(0, 0, vertexShader->compatibleFetchShader, vertexShader, pixelShader, geometryShader);
	m_pipelineIsCachedLock.unlock();
	// compile
	{
		PipelineCompiler pipelineCompiler;
		bool requiresRobustBufferAccess = PipelineCompiler::CalcRobustBufferAccessRequirement(vertexShader, pixelShader, geometryShader);
		if (!pipelineCompiler.InitFromCurrentGPUState(pipelineInfo, *lcr, renderPass, requiresRobustBufferAccess))
		{
			s_spinlockSharedInternal.lock();
			delete lcr;
			delete cachedPipeline;
			s_spinlockSharedInternal.unlock();
			return;
		}
		pipelineCompiler.Compile(true, true, false);
	}
	// on success, calculate pipeline hash and flag as present in cache
	uint64 pipelineBaseHash = vertexShader->baseHash;
	uint64 pipelineStateHash = VulkanRenderer::draw_calculateGraphicsPipelineHash(vertexShader->compatibleFetchShader, vertexShader, geometryShader, pixelShader, renderPass, *lcr);
	m_pipelineIsCachedLock.lock();
	m_pipelineIsCached.emplace(pipelineBaseHash, pipelineStateHash);
	m_pipelineIsCachedLock.unlock();
	// clean up
	s_spinlockSharedInternal.lock();
	delete pipelineInfo;
	delete lcr;
	delete cachedPipeline;
	VulkanRenderer::GetInstance()->ReleaseDestructibleObject(renderPass);
	s_spinlockSharedInternal.unlock();
}

bool VulkanPipelineStableCache::HasPipelineCached(uint64 baseHash, uint64 pipelineStateHash)
{
	PipelineHash ph(baseHash, pipelineStateHash);
	return m_pipelineIsCached.find(ph) != m_pipelineIsCached.end();
}

ConcurrentQueue<CachedPipeline*> g_pipelineCachingQueue;

void VulkanPipelineStableCache::AddCurrentStateToCache(uint64 baseHash, uint64 pipelineStateHash)
{
	m_pipelineIsCached.emplace(baseHash, pipelineStateHash);
	if (!m_pipelineCacheStoreThread)
	{
		m_pipelineCacheStoreThread = new std::thread(&VulkanPipelineStableCache::WorkerThread, this);
		m_pipelineCacheStoreThread->detach();
	}
	// fill job structure with cached GPU state
	// for each cached pipeline we store:
	// - Active shaders (referenced by hash)
	// - An almost-complete register state of the GPU (minus some ALU uniform constants which aren't relevant)
	CachedPipeline* job = new CachedPipeline();
	auto vs = LatteSHRC_GetActiveVertexShader();
	auto gs = LatteSHRC_GetActiveGeometryShader();
	auto ps = LatteSHRC_GetActivePixelShader();
	if (vs)
		job->vsHash.set(vs->baseHash, vs->auxHash);
	if (gs)
		job->gsHash.set(gs->baseHash, gs->auxHash);
	if (ps)
		job->psHash.set(ps->baseHash, ps->auxHash);
	Latte::StoreGPURegisterState(LatteGPUState.contextNew, job->gpuState);
	// queue job
	g_pipelineCachingQueue.push(job);
}

bool VulkanPipelineStableCache::SerializePipeline(MemStreamWriter& memWriter, CachedPipeline& cachedPipeline)
{
	memWriter.writeBE<uint8>(0x01); // version
	uint8 presentMask = 0;
	if (cachedPipeline.vsHash.isPresent)
		presentMask |= 1;
	if (cachedPipeline.gsHash.isPresent)
		presentMask |= 2;
	if (cachedPipeline.psHash.isPresent)
		presentMask |= 4;
	memWriter.writeBE<uint8>(presentMask);
	if (cachedPipeline.vsHash.isPresent)
	{
		memWriter.writeBE<uint64>(cachedPipeline.vsHash.baseHash);
		memWriter.writeBE<uint64>(cachedPipeline.vsHash.auxHash);
	}
	if (cachedPipeline.gsHash.isPresent)
	{
		memWriter.writeBE<uint64>(cachedPipeline.gsHash.baseHash);
		memWriter.writeBE<uint64>(cachedPipeline.gsHash.auxHash);
	}
	if (cachedPipeline.psHash.isPresent)
	{
		memWriter.writeBE<uint64>(cachedPipeline.psHash.baseHash);
		memWriter.writeBE<uint64>(cachedPipeline.psHash.auxHash);
	}
	Latte::SerializeRegisterState(cachedPipeline.gpuState, memWriter);
	return true;
}

bool VulkanPipelineStableCache::DeserializePipeline(MemStreamReader& memReader, CachedPipeline& cachedPipeline)
{
	// version
	if (memReader.readBE<uint8>() != 1)
	{
		cemuLog_log(LogType::Force, "Cached Vulkan pipeline corrupted or has unknown version");
		return false;
	}
	// shader hashes
	uint8 presentMask = memReader.readBE<uint8>();
	if (presentMask & 1)
	{
		uint64 baseHash = memReader.readBE<uint64>();
		uint64 auxHash = memReader.readBE<uint64>();
		cachedPipeline.vsHash.set(baseHash, auxHash);
	}
	if (presentMask & 2)
	{
		uint64 baseHash = memReader.readBE<uint64>();
		uint64 auxHash = memReader.readBE<uint64>();
		cachedPipeline.gsHash.set(baseHash, auxHash);
	}
	if (presentMask & 4)
	{
		uint64 baseHash = memReader.readBE<uint64>();
		uint64 auxHash = memReader.readBE<uint64>();
		cachedPipeline.psHash.set(baseHash, auxHash);
	}
	// deserialize GPU state
	if (!Latte::DeserializeRegisterState(cachedPipeline.gpuState, memReader))
	{
		return false;
	}
	cemu_assert_debug(!memReader.hasError());
	return true;
}

int VulkanPipelineStableCache::CompilerThread()
{
	SetThreadName("plCacheCompiler");
#if defined(__ANDROID__)
	AndroidCpu::AllowAllCores(); // thread auxiliar: pode usar todos os nucleos
#endif
	while (m_numCompilationThreads != 0)
	{
		std::vector<uint8> pipelineData = m_compilationQueue.pop();
		if(pipelineData.empty())
			continue;
		LoadPipelineFromCache(pipelineData);
		++g_vkCacheState.pipelinesLoaded;
	}
	return 0;
}

void VulkanPipelineStableCache::WorkerThread()
{
	SetThreadName("plCacheWriter");
	while (true)
	{
		CachedPipeline* job;
		g_pipelineCachingQueue.pop(job);
		if (!s_cache)
		{
			delete job;
			continue;
		}
		// serialize
		MemStreamWriter memWriter(1024 * 4);
		SerializePipeline(memWriter, *job);
		auto blob = memWriter.getResult();
		// file name is derived from data hash
		uint8 hash[SHA256_DIGEST_LENGTH];
		SHA256(blob.data(), blob.size(), hash);
		uint64 nameA = *(uint64be*)(hash + 0);
		uint64 nameB = *(uint64be*)(hash + 8);
		s_cache->AddFileAsync({ nameA, nameB }, blob.data(), blob.size());
		delete job;
	}
}
