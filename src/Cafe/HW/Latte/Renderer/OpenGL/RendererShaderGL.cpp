#include <chrono>
#include "Cafe/HW/Latte/Renderer/Renderer.h"
#include "Cafe/HW/Latte/Renderer/OpenGL/RendererShaderGL.h"
#include "Cafe/HW/Latte/Renderer/OpenGL/OpenGLRenderer.h"

#include "Cemu/FileCache/FileCache.h"

#include "config/ActiveSettings.h"
#include "config/LaunchSettings.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/CrashCrumb.h"
#include <fstream>
#include <cstring>
#include <mutex>
#include <unordered_set>

extern std::atomic_int g_compiled_shaders_total;
extern std::atomic_int g_compiled_shaders_async;

bool s_isLoadingShaders{false};

// Quarentena de shader GLSL que derruba o compilador do driver (SIGSEGV em libllvm-glnext.so no Mario Kart 8 / Adreno).
// O tratador de sinais grava o shader em compilacao em gl_shader_quarantine.txt; nas aberturas seguintes ele nem e enviado ao driver
// (fica como um shader que falhou ao compilar, que o emulador ja tolera: o draw some, mas o app nao fecha). Apague o arquivo para desfazer.
namespace
{
	std::mutex s_glQuarantineMutex;
	std::unordered_set<std::string> s_glQuarantine;
	bool s_glQuarantineLoaded = false;

	std::string GLQuarantineKey(uint64 baseHash, uint64 auxHash, uint64 type)
	{
		return fmt::format("{:016x} {:016x} {:016x}", baseHash, auxHash, type);
	}

	bool IsGLShaderQuarantined(uint64 baseHash, uint64 auxHash, uint64 type)
	{
		std::lock_guard<std::mutex> lk(s_glQuarantineMutex);
		if (!s_glQuarantineLoaded)
		{
			s_glQuarantineLoaded = true;
			const std::string path = ActiveSettings::GetUserDataPath("gl_shader_quarantine.txt").string();
			std::strncpy(CrashCrumb::g_glQuarantinePath, path.c_str(), sizeof(CrashCrumb::g_glQuarantinePath) - 1);
			std::ifstream f(path);
			std::string line;
			while (f && std::getline(f, line))
			{
				unsigned long long b = 0, a = 0, t = 0;
				if (sscanf(line.c_str(), "%llx %llx %llx", &b, &a, &t) == 3)
					s_glQuarantine.insert(GLQuarantineKey(b, a, t));
			}
			if (!s_glQuarantine.empty())
				cemuLog_log(LogType::Force, "[Quarentena] {} shader(s) GLSL que derrubaram o driver serao PULADOS (gl_shader_quarantine.txt). Apague o arquivo para desativar.", (uint32)s_glQuarantine.size());
		}
		return s_glQuarantine.count(GLQuarantineKey(baseHash, auxHash, type)) != 0;
	}
}

// Prints the source lines referenced by the driver error log (GLSL ES drivers are much less forgiving than desktop ones,
// the log alone usually isn't enough to tell what the offending generated code looks like)
static void LogShaderCompileFailureContext(const std::string& glslSource, const char* infoLog, uint64 baseHash, GLenum glShaderType)
{
	static std::atomic_int s_dumpCount{0};
	if (s_dumpCount.fetch_add(1) >= 24)
		return; // don't flood the log
	const char* typeName = glShaderType == GL_VERTEX_SHADER ? "vertex" : (glShaderType == GL_FRAGMENT_SHADER ? "fragment" : "geometry");
	cemuLog_log(LogType::Force, "[GLSL] {} shader {:016x} failed to compile", typeName, baseHash);
	// split source into lines
	std::vector<std::string_view> lines;
	{
		size_t pos = 0;
		while (pos <= glslSource.size())
		{
			size_t e = glslSource.find('\n', pos);
			if (e == std::string::npos)
				e = glslSource.size();
			size_t len = e - pos;
			if (len > 0 && glslSource[pos + len - 1] == '\r')
				len--;
			lines.emplace_back(glslSource.data() + pos, len);
			pos = e + 1;
		}
	}
	// find "0:<line>" occurrences in the log (Adreno/Mali/Mesa all use this form: "ERROR: 0:123: ...", "0:123(5): error: ...")
	std::vector<int> errorLines;
	for (const char* c = infoLog; *c; c++)
	{
		if (c[0] == '0' && c[1] == ':' && c[2] >= '0' && c[2] <= '9' && (c == infoLog || c[-1] == ' ' || c[-1] == '\n'))
		{
			int ln = atoi(c + 2);
			if (ln > 0 && std::find(errorLines.begin(), errorLines.end(), ln) == errorLines.end())
				errorLines.push_back(ln);
			if (errorLines.size() >= 4)
				break;
		}
	}
	for (int ln : errorLines)
	{
		for (int l = ln - 1; l <= ln + 1; l++)
		{
			if (l < 1 || l > (int)lines.size())
				continue;
			std::string_view lineStr = lines[l - 1];
			if (lineStr.size() > 300)
				lineStr = lineStr.substr(0, 300);
			cemuLog_log(LogType::Force, "[GLSL]  {}{:5}: {}", l == ln ? ">" : " ", l, lineStr);
		}
	}
	// V11.47: nas 2 primeiras falhas mostra tambem o preambulo (#define/#extension/uniform) para achar macros ausentes
	// (ex.: GET_FRAGCOORD sem definicao no Zelda BOTW).
	{
		static std::atomic_int s_preambleDumps{0};
		if (s_preambleDumps.fetch_add(1) < 2)
		{
			int shown = 0;
			for (size_t l = 0; l < lines.size() && l < 140 && shown < 70; l++)
			{
				std::string_view s = lines[l];
				if (s.rfind("#", 0) == 0 || s.rfind("uniform", 0) == 0 || s.find("GET_FRAGCOORD") != std::string_view::npos)
				{
					if (s.size() > 200)
						s = s.substr(0, 200);
					cemuLog_log(LogType::Force, "[GLSL-preambulo] {:4}: {}", l + 1, s);
					shown++;
				}
			}
		}
	}
	if (errorLines.empty())
	{
		// no line numbers in the log, show the beginning of the shader
		for (size_t l = 0; l < lines.size() && l < 12; l++)
			cemuLog_log(LogType::Force, "[GLSL]   {:5}: {}", l + 1, lines[l]);
	}
}

bool RendererShaderGL::loadBinary()
{
	if (!s_programBinaryCache)
		return false;
	if (m_isGameShader == false || m_isGfxPackShader)
		return false; // only non-custom 
	if (!glProgramBinary)
		return false; // OpenGL program binaries not supported

	cemu_assert_debug(m_baseHash != 0);
	uint64 h1, h2;
	GenerateShaderPrecompiledCacheFilename(m_type, m_baseHash, m_auxHash, h1, h2);
	std::vector<uint8> cacheFileData;
	if (!s_programBinaryCache->GetFile({h1, h2 }, cacheFileData))
		return false;
	if (cacheFileData.size() <= sizeof(uint32))
		return false;

	uint32 shaderBinFormat = *(uint32*)(cacheFileData.data());

	m_program = glCreateProgram();
	glProgramBinary(m_program, shaderBinFormat, cacheFileData.data()+4, cacheFileData.size()-4);

	int status = -1;
	glGetProgramiv(m_program, GL_LINK_STATUS, &status);
	if (status != GL_TRUE)
	{
		glDeleteProgram(m_program);
		m_program = 0;
		return false;
	}
	// V11.51: alguns drivers (ex.: Adreno) nao restauram GL_PROGRAM_SEPARABLE ao carregar o binario. Sem esse flag o programa nao pode
	// entrar no program pipeline ("program N was linked without the GL_PROGRAM_SEPARABLE parameter set" / "unable to validate active
	// pipeline") e o draw nao desenha. Nesse caso descarta o binario: o shader e recompilado do codigo-fonte, com o flag ligado.
	{
		int separable = 0;
		glGetProgramiv(m_program, GL_PROGRAM_SEPARABLE, &separable);
		while (glGetError() != GL_NO_ERROR) {}
		if (separable != GL_TRUE)
		{
			static std::atomic<bool> s_logged{ false };
			if (!s_logged.exchange(true))
				cemuLog_log(LogType::Force, "[GL] binario de shader em cache voltou SEM GL_PROGRAM_SEPARABLE (driver nao restaura o flag): descartando binarios e recompilando do codigo-fonte");
			glDeleteProgram(m_program);
			m_program = 0;
			return false;
		}
	}
	m_isCompiled = true;
	return true;
}

void RendererShaderGL::storeBinary()
{
	if (!s_programBinaryCache)
		return;
	if (!glGetProgramBinary)
		return;
	if (m_program == 0)
		return;
	if (!m_isGameShader || m_isGfxPackShader)
		return;
	{
		// nunca grava no cache um programa que NAO linkou (shader com erro de compilacao): o binario invalido seria reutilizado
		GLint linkStatus = GL_FALSE;
		glGetProgramiv(m_program, GL_LINK_STATUS, &linkStatus);
		if (linkStatus != GL_TRUE)
			return;
	}

	GLint binaryLength = 0;
	glGetProgramiv(m_program, GL_PROGRAM_BINARY_LENGTH, &binaryLength);
	if (binaryLength > 0)
	{
		uint64 h1, h2;
		GenerateShaderPrecompiledCacheFilename(m_type, m_baseHash, m_auxHash, h1, h2);
		// build stored shader data (4 byte format + binary data)
		std::vector<uint8> storedBinary(binaryLength+sizeof(uint32), 0);
		GLenum binaryFormat = 0;
		glGetProgramBinary(m_program, binaryLength, NULL, &binaryFormat, storedBinary.data()+sizeof(uint32));		
		*(uint32*)(storedBinary.data() + 0) = binaryFormat;
		// store
		s_programBinaryCache->AddFileAsync({h1, h2 }, storedBinary.data(), storedBinary.size());
	}
}

RendererShaderGL::RendererShaderGL(ShaderType type, uint64 baseHash, uint64 auxHash, bool isGameShader, bool isGfxPackShader, const std::string& glslSource)
	: RendererShader(type, baseHash, auxHash, isGameShader, isGfxPackShader), m_glslSource(glslSource)
{
	GLenum glShaderType;
	switch (type)
	{
	case ShaderType::kVertex:
		glShaderType = GL_VERTEX_SHADER;
		break;
	case ShaderType::kFragment:
		glShaderType = GL_FRAGMENT_SHADER;
		break;
	case ShaderType::kGeometry:
		glShaderType = GL_GEOMETRY_SHADER;
		break;
	default:
		cemu_assert_debug(false);
	}

	if (s_isLoadingShaders)
	{
		if (loadBinary())
		{
			m_glslSource.clear();
			m_glslSource.shrink_to_fit();
			return;
		}
	}

	if (IsGLShaderQuarantined(m_baseHash, m_auxHash, (uint64)glShaderType))
	{
		cemuLog_log(LogType::Force, "[Quarentena] shader GLSL {:016x} aux={:016x} PULADO (derrubou o compilador do driver antes)", m_baseHash, m_auxHash);
		// programa vazio (nao linkado): igual a um shader que falhou ao compilar
		m_program = glCreateProgram();
		m_glslSource.clear();
		m_glslSource.shrink_to_fit();
		return;
	}

	const auto compileT0 = std::chrono::steady_clock::now(); // V11.47: mede compilacao lenta do driver (Adreno travava ~12 s)
	CrashCrumb::g_glBase = m_baseHash; CrashCrumb::g_glAux = m_auxHash; CrashCrumb::g_glType = (uint64)glShaderType;
	CrashCrumb::g_glShaderActive = true;
	CrashCrumb::g_glCompileBaseGlobal = m_baseHash; CrashCrumb::g_glCompileAuxGlobal = m_auxHash; CrashCrumb::g_glCompileTypeGlobal = (uint64)glShaderType;
	CrashCrumb::g_glCompileActiveGlobal = true;
	m_shader_object = glCreateShader(glShaderType);

	const char *c_str = m_glslSource.c_str();
	const GLint size = (GLint)m_glslSource.size();
	glShaderSource(m_shader_object, 1, &c_str, &size);
	glCompileShader(m_shader_object);

	GLint log_length;
	glGetShaderiv(m_shader_object, GL_INFO_LOG_LENGTH, &log_length);
	if (log_length > 0)
	{
		char log[4096]{};
		GLsizei log_size;
		glGetShaderInfoLog(m_shader_object, std::min<uint32>(log_length, sizeof(log) - 1), &log_size, log);
		cemuLog_log(LogType::Force, "Error/Warning in shader:");
		cemuLog_log(LogType::Force, log);
		GLint compileOk = GL_TRUE;
		glGetShaderiv(m_shader_object, GL_COMPILE_STATUS, &compileOk);
		if (compileOk == GL_FALSE)
			LogShaderCompileFailureContext(m_glslSource, log, m_baseHash, glShaderType);
	}

	// set debug name
	if (LaunchSettings::NSightModeEnabled()) 
	{
		auto objNameStr = fmt::format("shader_{:016x}_{:016x}", m_baseHash, m_auxHash);
		glObjectLabel(GL_SHADER, m_shader_object, objNameStr.size(), objNameStr.c_str());
	}

	m_program = glCreateProgram();
	glProgramParameteri(m_program, GL_PROGRAM_SEPARABLE, GL_TRUE);
	glProgramParameteri(m_program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
	glAttachShader(m_program, m_shader_object);
	m_shader_attached = true;
	glLinkProgram(m_program);
	CrashCrumb::g_glShaderActive = false; // compilador do driver terminou sem derrubar o app
	CrashCrumb::g_glCompileActiveGlobal = false;

	storeBinary();

	{
		const auto compileMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - compileT0).count();
		if (compileMs >= 500)
			cemuLog_log(LogType::Force, "[GLSL] compilacao LENTA: {} shader {:016x} aux={:016x} levou {} ms (fonte={} bytes)",
				glShaderType == GL_VERTEX_SHADER ? "vertex" : (glShaderType == GL_FRAGMENT_SHADER ? "fragment" : "geometry"),
				m_baseHash, m_auxHash, (long long)compileMs, (uint32)m_glslSource.size());
	}

	// count shader compilation
	if (!s_isLoadingShaders)
		++g_compiled_shaders_total;

	// we can throw away the GLSL code to conserve RAM
	m_glslSource.clear();
	m_glslSource.shrink_to_fit();
}

RendererShaderGL::~RendererShaderGL()
{
	CleanupShaderObj();

	if (m_program != 0)
		glDeleteProgram(m_program);
}

void RendererShaderGL::CleanupShaderObj()
{
	if (m_shader_object != 0 && m_shader_attached)
		glDetachShader(m_program, m_shader_object);

	if (m_shader_object != 0)
		glDeleteShader(m_shader_object);

	m_shader_object = 0;
}

void RendererShaderGL::PreponeCompilation(bool isRenderThread)
{
	// the logic for initiating compilation is currently in the constructor
	// here we only guarantee that it is finished before we return
	if (m_isCompiled)
		return;
	WaitForCompiled();
}

bool RendererShaderGL::IsCompiled()
{
	cemu_assert_debug(false);
	return true;
}

bool RendererShaderGL::WaitForCompiled()
{
	char infoLog[8 * 1024];
	if (m_isCompiled)
		return true;
	// check if compilation was successful
	GLint compileStatus = GL_FALSE;
	glGetShaderiv(m_shader_object, GL_COMPILE_STATUS, &compileStatus);
	if (compileStatus == 0)
	{
		uint32 infoLogLength, tempLength;
		glGetShaderiv(m_shader_object, GL_INFO_LOG_LENGTH, (GLint *)&infoLogLength);
		if (infoLogLength != 0)
		{
			tempLength = sizeof(infoLog) - 1;
			glGetShaderInfoLog(m_shader_object, std::min(infoLogLength, tempLength), (GLsizei*)&tempLength, (GLcharARB*)infoLog);
			infoLog[tempLength] = '\0';
			cemuLog_log(LogType::Force, "Compile error in shader. Log:");
			cemuLog_log(LogType::Force, infoLog);
		}
		m_isCompiled = true;
		CleanupShaderObj();
		return false;
	}
	// get shader binary
	GLint linkStatus = GL_FALSE;
	glGetProgramiv(m_program, GL_LINK_STATUS, &linkStatus);
	if (linkStatus == 0)
	{
		uint32 infoLogLength, tempLength;
		glGetProgramiv(m_program, GL_INFO_LOG_LENGTH, (GLint *)&infoLogLength);
		if (infoLogLength != 0)
		{
			tempLength = sizeof(infoLog) - 1;
			glGetProgramInfoLog(m_program, std::min(infoLogLength, tempLength), (GLsizei*)&tempLength, (GLcharARB*)infoLog);
			infoLog[tempLength] = '\0';
			cemuLog_log(LogType::Force, "Link error in shader. Log:");
			cemuLog_log(LogType::Force, infoLog);
		}
		m_isCompiled = true;
		CleanupShaderObj();
		return false;
	}

	m_isCompiled = true;
	CleanupShaderObj();
	return true;
}

sint32 RendererShaderGL::GetUniformLocation(const char* name)
{
	return glGetUniformLocation(m_program, name);
}

void RendererShaderGL::SetUniform1i(sint32 location, sint32 value)
{
	glProgramUniform1i(m_program, location, value);
}

void RendererShaderGL::SetUniform1f(sint32 location, float value)
{
	glProgramUniform1f(m_program, location, value);
}

void RendererShaderGL::SetUniform2fv(sint32 location, void* data, sint32 count)
{
	glProgramUniform2fv(m_program, location, count, (const GLfloat*)data);
}

void RendererShaderGL::SetUniform4iv(sint32 location, void* data, sint32 count)
{
	glProgramUniform4iv(m_program, location, count, (const GLint*)data);
}

void RendererShaderGL::ShaderCacheLoading_begin(uint64 cacheTitleId)
{
    cemu_assert_debug(!s_programBinaryCache); // should not be set, ShaderCacheLoading_Close() not called?
	// determine if cache is enabled
	bool usePrecompiled = false;
	switch (ActiveSettings::GetPrecompiledShadersOption())
	{
	case PrecompiledShaderOption::Auto:
		if (g_renderer->GetVendor() == GfxVendor::Nvidia)
			usePrecompiled = false;
		else
			usePrecompiled = true;
		break;
	case PrecompiledShaderOption::Enable:
		usePrecompiled = true;
		break;
	case PrecompiledShaderOption::Disable:
		usePrecompiled = false;
		break;
	default:
		UNREACHABLE;
	}

	cemuLog_log(LogType::Force, "Using precompiled shaders: {}", usePrecompiled ? "true" : "false");

	if (usePrecompiled)
	{
		// GLES: invalida binarios antigos (shaders ES mudaram na V11.19 e com clip control emulado o codigo do VS/GS e outro)
		// kGlslGenerationTag: AUMENTE este numero sempre que a geracao de GLSL mudar (preambulo, emulacoes, macros). O cache de binarios e
		// indexado so pelo hash do shader do Wii U, nao pelo texto GLSL: sem isso, binarios compilados por uma versao antiga do emulador
		// (inclusive versoes com bug, ex.: o helper de offset que quebrava todos os shaders) continuam sendo carregados na SEGUNDA
		// abertura do jogo e deixam tudo branco/preto, mesmo depois de corrigir o gerador. Historico: 3 = textureGrad/depth clamp/LOD/quads.
		constexpr uint32 kGlslGenerationTag = 0x5A1C0003u;
		const uint32 cacheMagic = GeneratePrecompiledCacheId() ^ (OpenGLRenderer::IsGLES() ? 0x11190000u : 0u) ^ (OpenGLRenderer::IsClipControlEmulated() ? 0xC11B0001u : 0u) ^ kGlslGenerationTag;
		const std::string cacheFilename = fmt::format("{:016x}_gl.bin", cacheTitleId);
        s_programBinaryCache = FileCache::Open(ActiveSettings::GetCachePath("shaderCache/precompiled/{}", cacheFilename), true, cacheMagic);
		if (s_programBinaryCache == nullptr)
			cemuLog_log(LogType::Force, "Unable to open OpenGL precompiled cache {}", cacheFilename);
	}
	s_isLoadingShaders = true;
}

void RendererShaderGL::ShaderCacheLoading_end()
{
	s_isLoadingShaders = false;
}

void RendererShaderGL::ShaderCacheLoading_Close()
{
    if(s_programBinaryCache)
    {
        delete s_programBinaryCache;
        s_programBinaryCache = nullptr;
    }
    g_compiled_shaders_total = 0;
    g_compiled_shaders_async = 0;
}

FileCache* RendererShaderGL::s_programBinaryCache{};
