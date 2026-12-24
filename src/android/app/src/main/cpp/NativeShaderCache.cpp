// Instalacao de shader cache de um jogo (cache transferivel e cache de pipelines Vulkan).
// As entradas de um arquivo de cache de outra pessoa sao ADICIONADAS ao cache do jogo; nada que o jogo ja tem e apagado.
// O jogo nao pode estar rodando (o processo mantem o cache aberto).
// Metodo baseado no NativeShaderCache do Fractal (MPL-2.0), adaptado ao Mandacaru.

#include "Cemu/FileCache/FileCache.h"
#include "Cafe/HW/Latte/Core/LatteShaderCache.h"
#include "config/ActiveSettings.h"
#include "JNIUtils.h"

#include <jni.h>
#include <memory>

namespace
{
	enum CacheKind : jint
	{
		KIND_SHADERS = 0,
		KIND_VULKAN_PIPELINES = 1,
	};

	// mesmo valor de SHADER_CACHE_GENERIC_EXTRA_VERSION em LatteShaderCache.cpp (versao legada, ainda aceita ao carregar)
	constexpr uint32 kLegacyShaderCacheExtraVersion = 2;

	bool IsAcceptedExtraVersion(jint kind, uint64 titleId, uint32 version)
	{
		if (kind == KIND_SHADERS)
			return version == LatteShaderCache_getShaderCacheExtraVersion(titleId) || version == kLegacyShaderCacheExtraVersion;
		return version == LatteShaderCache_getPipelineCacheExtraVersion(titleId);
	}

	fs::path TargetPath(jint kind, uint64 titleId)
	{
		if (kind == KIND_SHADERS)
			return ActiveSettings::GetCachePath("shaderCache/transferable/{:016x}_shaders.bin", titleId);
		return ActiveSettings::GetCachePath("shaderCache/transferable/{:016x}_vkpipeline.bin", titleId);
	}

	jlongArray Reply(JNIEnv* env, jlong first, jlong second)
	{
		jlong out[2] = {first, second};
		jlongArray result = env->NewLongArray(2);
		env->SetLongArrayRegion(result, 0, 2, out);
		return result;
	}
} // namespace

// Adiciona ao cache do jogo as entradas de `sourcePath` que ele ainda nao tem (cria o arquivo se nao existir).
// Retorna {adicionadas, total depois}; adicionadas = -1 arquivo que nao e um cache valido, -2 cache de outro jogo ou de
// outra versao, -3 nao foi possivel gravar, -4 o jogo ja tem um cache de outra versao (precisa remover antes).
extern "C" [[maybe_unused]] JNIEXPORT jlongArray JNICALL
Java_info_cemu_cemu_nativeinterface_NativeShaderCache_install(JNIEnv* env, [[maybe_unused]] jclass clazz, jstring sourcePath, jlong titleId, jint kind)
{
	try
	{
		if (kind != KIND_SHADERS && kind != KIND_VULKAN_PIPELINES)
			return Reply(env, -1, 0);
		std::unique_ptr<FileCache> source(FileCache::Open(fs::path(JNIUtils::FromJString(env, sourcePath))));
		if (!source)
			return Reply(env, -1, 0);
		if (!IsAcceptedExtraVersion(kind, static_cast<uint64>(titleId), source->GetExtraVersion()))
			return Reply(env, -2, 0);

		const fs::path target = TargetPath(kind, static_cast<uint64>(titleId));
		std::error_code ec;
		fs::create_directories(target.parent_path(), ec);

		std::unique_ptr<FileCache> dest(FileCache::Open(target));
		if (dest)
		{
			if (dest->GetExtraVersion() != source->GetExtraVersion())
				return Reply(env, -4, 0);
		}
		else
		{
			if (fs::exists(target, ec))
				return Reply(env, -3, 0); // existe mas nao abre: nao sobrescrever
			dest.reset(FileCache::Create(target, source->GetExtraVersion()));
		}
		if (!dest)
			return Reply(env, -3, 0);

		// as entradas ja chegam no formato final; o Cemu tambem grava sem compressao
		dest->UseCompression(false);
		jlong added = 0;
		std::vector<uint8> data;
		for (sint32 i = 0; i <= source->GetMaximumFileIndex(); i++)
		{
			uint64 name1, name2;
			if (!source->GetFileByIndex(i, &name1, &name2, data))
				continue;
			if (dest->HasFile({name1, name2}))
				continue;
			dest->AddFile({name1, name2}, data.data(), static_cast<sint32>(data.size()));
			added++;
		}
		return Reply(env, added, dest->GetFileCount());
	}
	catch (...)
	{
		return Reply(env, -3, 0);
	}
}

extern "C" [[maybe_unused]] JNIEXPORT jobjectArray JNICALL
Java_info_cemu_cemu_nativeinterface_NativeShaderCache_getCacheFiles(JNIEnv* env, [[maybe_unused]] jclass clazz, jlong titleId)
{
	jobjectArray result = env->NewObjectArray(2, env->FindClass("java/lang/String"), nullptr);
	for (jint kind : {KIND_SHADERS, KIND_VULKAN_PIPELINES})
	{
		jstring path = env->NewStringUTF(_pathToUtf8(TargetPath(kind, static_cast<uint64>(titleId))).c_str());
		env->SetObjectArrayElement(result, kind, path);
		env->DeleteLocalRef(path);
	}
	return result;
}
