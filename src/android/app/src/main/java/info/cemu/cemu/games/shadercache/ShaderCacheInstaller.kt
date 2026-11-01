package info.cemu.cemu.games.shadercache

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeShaderCache
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.zip.ZipInputStream

/** Problema que o usuario consegue entender; a mensagem ja esta traduzida. */
class ShaderCacheInstallException(message: String) : IOException(message)

/**
 * Instala o shader cache de um jogo a partir de um .zip (ou dos arquivos .bin soltos). Bloqueante: chamar de
 * Dispatchers.IO. Arquivos aceitos, com o ID do titulo em 16 digitos hexadecimais:
 *  - <id>_shaders.bin    (cache transferivel de shaders, padrao do Cemu)
 *  - <id>_vkpipeline.bin (cache de pipelines Vulkan; so serve se foi feito por este mesmo build)
 * As entradas sao somadas ao cache que o jogo ja tem.
 */
object ShaderCacheInstaller {
    private val CacheFileName = Regex("^([0-9a-fA-F]{16})_(shaders|vkpipeline)\\.bin$")

    private data class Candidate(val entryName: String, val kind: Int)

    private fun kindOf(suffix: String) =
        if (suffix == "shaders") NativeShaderCache.KIND_SHADERS else NativeShaderCache.KIND_VULKAN_PIPELINES

    private fun displayName(context: Context, uri: Uri): String? =
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        }

    private fun open(context: Context, uri: Uri): InputStream =
        context.contentResolver.openInputStream(uri)
            ?: throw ShaderCacheInstallException(tr("Could not open the chosen file"))

    private fun isZip(context: Context, uri: Uri): Boolean = open(context, uri).use { input ->
        val header = ByteArray(4)
        input.read(header) == 4 && header[0] == 'P'.code.toByte() && header[1] == 'K'.code.toByte()
    }

    /** Mensagem para mostrar ao usuario quando termina. */
    fun install(context: Context, source: Uri, titleId: Long): String {
        val wanted = "%016x".format(titleId)
        val otherTitles = sortedSetOf<String>()
        val results = mutableListOf<Pair<Int, LongArray>>()
        val tempDir = File(context.cacheDir, "shader-cache-install").apply {
            deleteRecursively()
            mkdirs()
        }
        try {
            if (isZip(context, source)) {
                ZipInputStream(open(context, source).buffered()).use { zip ->
                    while (true) {
                        val entry = try {
                            zip.nextEntry
                        } catch (e: Exception) {
                            throw ShaderCacheInstallException(tr("The file is not a valid zip"))
                        } ?: break
                        if (entry.isDirectory) continue
                        val fileName = entry.name.replace('\\', '/').substringAfterLast('/')
                        val match = CacheFileName.matchEntire(fileName) ?: continue
                        if (!match.groupValues[1].equals(wanted, ignoreCase = true)) {
                            otherTitles += match.groupValues[1].uppercase()
                            continue
                        }
                        val kind = kindOf(match.groupValues[2])
                        results += kind to installStream(zip, tempDir, kind, titleId)
                    }
                }
            } else {
                val name = displayName(context, source).orEmpty()
                val match = CacheFileName.matchEntire(name)
                    ?: throw ShaderCacheInstallException(tr("Choose a .zip, or a file named like {0}_shaders.bin", wanted.uppercase()))
                if (!match.groupValues[1].equals(wanted, ignoreCase = true))
                    throw ShaderCacheInstallException(tr("This shader cache is for another game ({0})", match.groupValues[1].uppercase()))
                val kind = kindOf(match.groupValues[2])
                results += kind to open(context, source).use { installStream(it, tempDir, kind, titleId) }
            }
        } finally {
            tempDir.deleteRecursively()
        }

        if (results.isEmpty()) {
            if (otherTitles.isNotEmpty())
                throw ShaderCacheInstallException(tr("This shader cache is for another game ({0})", otherTitles.joinToString(", ")))
            throw ShaderCacheInstallException(tr("No shader cache files for this game in the file"))
        }
        return summarize(results)
    }

    private fun installStream(input: InputStream, tempDir: File, kind: Int, titleId: Long): LongArray {
        val temp = File(tempDir, "cache-$kind.bin")
        try {
            temp.outputStream().use { input.copyTo(it) }
            return NativeShaderCache.install(temp.absolutePath, titleId, kind)
        } finally {
            temp.delete()
        }
    }

    private fun errorText(code: Long): String = when (code) {
        NativeShaderCache.ERROR_INVALID_FILE -> tr("not a valid shader cache file")
        NativeShaderCache.ERROR_WRONG_GAME_OR_VERSION -> tr("made for another game or by another build")
        NativeShaderCache.ERROR_OTHER_VERSION_INSTALLED -> tr("the game already has a cache of another version, remove the shader caches first")
        else -> tr("could not write the cache")
    }

    private fun summarize(results: List<Pair<Int, LongArray>>): String {
        val lines = mutableListOf<String>()
        var installedAny = false
        for ((kind, result) in results.sortedBy { it.first }) {
            val name = if (kind == NativeShaderCache.KIND_SHADERS) tr("Shaders") else tr("Vulkan pipelines")
            if (result[0] >= 0) {
                installedAny = true
                lines += tr("{0}: {1} new entries ({2} in total)", name, result[0], result[1])
            } else {
                lines += tr("{0} skipped: {1}", name, errorText(result[0]))
            }
        }
        if (!installedAny)
            throw ShaderCacheInstallException(lines.joinToString("\n"))
        return lines.joinToString("\n")
    }
}
