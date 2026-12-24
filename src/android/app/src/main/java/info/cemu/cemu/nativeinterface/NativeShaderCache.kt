package info.cemu.cemu.nativeinterface

/**
 * Instalacao de shader cache de um jogo: o arquivo de cache de outra pessoa tem suas entradas ADICIONADAS ao cache do
 * jogo (nada do que o jogo ja tem e apagado). O jogo nao pode estar rodando.
 */
object NativeShaderCache {
    const val KIND_SHADERS = 0
    const val KIND_VULKAN_PIPELINES = 1

    const val ERROR_INVALID_FILE = -1L
    const val ERROR_WRONG_GAME_OR_VERSION = -2L
    const val ERROR_CANNOT_WRITE = -3L
    const val ERROR_OTHER_VERSION_INSTALLED = -4L

    /**
     * Retorna {entradas adicionadas, entradas no cache do jogo depois}. Entradas adicionadas negativo = um dos ERROR_*.
     */
    @JvmStatic
    external fun install(sourcePath: String, titleId: Long, kind: Int): LongArray

    /** Caminhos dos arquivos de cache do jogo (podem nao existir). */
    @JvmStatic
    external fun getCacheFiles(titleId: Long): Array<String>
}
