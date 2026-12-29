package info.cemu.cemu.settings.experimental

import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import android.widget.Toast
import info.cemu.cemu.common.cemufiles.tryShareVkTraceFile
import info.cemu.cemu.common.cemufiles.vkTraceFileExists
import info.cemu.cemu.common.ui.components.Button
import info.cemu.cemu.common.ui.components.ScreenContent
import info.cemu.cemu.common.ui.components.ScrollableDialog
import info.cemu.cemu.common.ui.components.SingleSelection
import info.cemu.cemu.common.ui.components.Slider
import info.cemu.cemu.common.ui.components.Toggle
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeSettings

private fun memoryCeilingToString(ceilingMB: Int) = when (ceilingMB) {
    NativeSettings.MemoryCeiling.GB_2 -> tr("2 GB")
    NativeSettings.MemoryCeiling.GB_4 -> tr("4 GB")
    NativeSettings.MemoryCeiling.GB_6 -> tr("6 GB")
    NativeSettings.MemoryCeiling.GB_8 -> tr("8 GB")
    NativeSettings.MemoryCeiling.GB_12 -> tr("12 GB")
    else -> throw IllegalArgumentException("Invalid memory ceiling: $ceilingMB")
}

private fun rendererModeToString(mode: Int) = when (mode) {
    NativeSettings.RendererMode.AUTOMATIC -> tr("Auto")
    NativeSettings.RendererMode.VULKAN -> tr("Vulkan")
    NativeSettings.RendererMode.OPENGL -> tr("OpenGL")
    else -> throw IllegalArgumentException("Invalid renderer mode: $mode")
}

/**
 * "What does this do?" button that opens a scrollable dialog with a longer explanation -
 * built from this app's existing Button + ScrollableDialog components.
 */
@Composable
private fun InfoDialogButton(title: String, explanation: String) {
    var showDialog by remember { mutableStateOf(false) }
    Button(label = title, description = tr("Tap for details"), onClick = { showDialog = true })
    if (showDialog) {
        ScrollableDialog(title = title, onDismissRequest = { showDialog = false }) {
            Text(text = explanation)
        }
    }
}

/**
 * "Experimental / Hackers" tab: new/in-testing features that don't belong in the main
 * settings screens yet. Currently holds the per-format BC1-BC5 -> ETC2/EAC texture
 * recompression options.
 */
/** Interruptor de uma correcao Mandacaru (grava direto na configuracao nativa; todos LIGADOS por padrao). */
@Composable
private fun MandacaruToggle(flag: Int, label: String, description: String, onChanged: (Boolean) -> Unit = {}) {
    Toggle(
        label = tr(label),
        description = tr(description),
        initialCheckedState = { NativeSettings.getMandacaruFlag(flag) },
        onCheckedChanged = {
            NativeSettings.setMandacaruFlag(flag, it)
            onChanged(it)
        },
    )
}

@Composable
fun ExperimentalSettingsScreen(navigateBack: () -> Unit, goToQualityOfLifeSettings: () -> Unit, goToLogsSettings: () -> Unit, goToAudioSettings: () -> Unit) {
    val context = LocalContext.current
    var memoryBrakeEnabled by rememberSaveable { mutableStateOf(NativeSettings.isMemoryUsageBrakeEnabled()) }
    var jitBrakeEnabled by rememberSaveable { mutableStateOf(NativeSettings.getMandacaruFlag(NativeSettings.MandacaruFlag.JIT_MEMORY_BRAKE)) }
    ScreenContent(
        appBarText = tr("Experimental/Hackers"),
        navigateBack = navigateBack,
    ) {
        InfoDialogButton(
            title = tr("Experimental/Hackers"),
            explanation = tr(
                "This tab holds new features that are still being finished, meant for advanced " +
                        "users. Defaults elsewhere in the app are chosen to be safe; anything you change " +
                        "here is opt-in and may be unstable. If something here misbehaves, it's always " +
                        "safe to switch it back off."
            ),
        )
        Button(
            label = tr("Logs e Diagnostico"),
            description = tr("Todas as opcoes de log, exportar log e apagar arquivos de quarentena, num so lugar."),
            onClick = goToLogsSettings,
        )
        // ------------------------------------------------------------------------------------------------------
        // Correcoes Mandacaru: cada correcao/funcao nova tem um interruptor aqui (nao precisa criar arquivo nenhum).
        // ------------------------------------------------------------------------------------------------------
        InfoDialogButton(
            title = tr("Correcoes Mandacaru"),
            explanation = tr(
                "Cada correcao nova do emulador tem um interruptor aqui. TODAS vem LIGADAS por padrao, menos as marcadas como desligadas. " +
                        "Se um jogo se comportar pior, desligue a correcao suspeita e teste de novo; nenhuma " +
                        "exige criar arquivos na pasta do app.\n\n" +
                        "Assert suave: quando o emulador detecta uma condicao interna impossivel, registra no log " +
                        "[Assert] arquivo:linha e continua, em vez de fechar o app. Desligado = o app fecha no ponto exato " +
                        "(util so para diagnostico: o relatorio de crash mostra qual assert foi).\n\n" +
                        "Guarda do cache de buffers da GPU: limita pedidos de tamanho invalido e, se faltar memoria, " +
                        "libera espaco e segue (pode haver um defeito visual pontual) em vez de dar SIGTRAP.\n\n" +
                        "Pagina nula absorvente (Watch Dogs): leituras de ponteiro nulo devolvem 0 e gravacoes sao descartadas, " +
                        "em vez de fechar o app. Precisa reiniciar o jogo.\n\n" +
                        "Absorvedor de acessos invalidos (Watch Dogs): enderecos lixo ALTOS que o jogo base usa por engano " +
                        "(0x50000000-0x9FFFFFFF e 0xBC000000-0xDFFFFFFF) viram memoria zerada, em vez de fechar o app. " +
                        "Precisa reiniciar o jogo; os dados lixo continuam existindo, entao pode haver defeito visual.\n\n" +
                        "Pipeline sem bloqueio: um desenho 'essencial' nao deixa a GPU parada esperando outro pipeline compilar " +
                        "(evita o congelamento); o desenho some por instantes ate o pipeline ficar pronto.\n\n" +
                        "Pre-compilar tudo antes de entrar (DESLIGADO por padrao): a tela de carregamento compila todos os pipelines " +
                        "do cache, inclusive os lentos, em vez de pula-los. A 1a vez demora bem mais (varios minutos), mas o jogo " +
                        "tende a ter menos desenhos faltando depois de entrar. Use com o aparelho carregando e frio.\n\n" +
                        "Pipelines lentos por ultimo: shaders conhecidos por levar 10-26 s para compilar ficam no fim da fila " +
                        "e sao pulados na pre-carga, para HUD e telas aparecerem antes.\n\n" +
                        "Compilacao com prioridade menor: as threads que compilam shaders/pipelines usam menos CPU que o jogo. " +
                        "Precisa reiniciar o jogo.\n\n" +
                        "Freio de memoria do recompilador: quando a RAM livre do aparelho fica abaixo do limite escolhido, " +
                        "o recompilador PPC para de gerar codigo novo (funcoes novas rodam no interpretador, mais devagar) para o " +
                        "Android nao fechar o app por falta de memoria.\n\n" +
                        "Quarentena inteligente: so grava um pipeline na quarentena quando o crash foi mesmo no driver Vulkan, " +
                        "nao em codigo do emulador.\n\n" +
                        "Logs de diagnostico extras: linhas [GP], [Readback], [Perf] pipelines e tamanho dos shaders lentos. " +
                        "Ajudam a analisar problemas; custam quase nada.\n\n" +
                        "Turnip: manter extensoes opcionais (DESLIGADO por padrao): no driver Turnip o emulador desliga " +
                        "attachment_feedback_loop e synchronization2 (um teste antigo contra um crash em vkQueueSubmit). Ligado, " +
                        "ele as mantem. Precisa FECHAR e abrir o app; se o app passar a fechar sozinho, desligue de novo.\n\n" +
                        "Depuracao - mostrar alvo bruto: SO PARA DIAGNOSTICO. Em vez da imagem final, mostra na tela o alvo de cor " +
                        "bruto da cena 3D (1152x656) ou de pos-processamento. Se o mundo aparecer, o problema esta na composicao final; " +
                        "se continuar preto, esta no render da cena. Deixe em Desligado para jogar."
            ),
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.SOFT_ASSERT,
            label = "Assert suave",
            description = "Ligado: registra [Assert] no log e continua. Desligado: o app fecha no assert (diagnostico).",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.BUFFER_CACHE_GUARD,
            label = "Guarda do cache de buffers da GPU",
            description = "Evita o crash por falta de memoria / pedido invalido no cache de buffers (Watch Dogs).",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.NULL_PAGE_ABSORBER,
            label = "Pagina nula absorvente (Watch Dogs)",
            description = "Ponteiro nulo do jogo nao fecha o app. Precisa reiniciar o jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.INVALID_ACCESS_ABSORBER,
            label = "Absorvedor de acessos invalidos (Watch Dogs)",
            description = "Ponteiros lixo altos nao fecham o app (leem 0). Precisa reiniciar o jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PIPELINE_NONBLOCKING,
            label = "Pipeline sem bloqueio da GPU",
            description = "A GPU nao congela esperando a compilacao de pipelines lentos.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PRECOMPILE_ALL,
            label = "Pre-compilar tudo antes de entrar",
            description = "Desligado por padrao. Ligado: compila todos os pipelines do cache (inclusive os lentos) na tela de carregamento. A 1a vez demora.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PIPELINE_SLOW_LAST,
            label = "Pipelines lentos por ultimo",
            description = "Shaders pesados compilam depois dos leves (HUD e telas aparecem antes).",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.COMPILE_LOW_PRIORITY,
            label = "Compilacao com prioridade menor",
            description = "Threads de compilacao usam menos CPU que o jogo. Precisa reiniciar o jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_MEMORY_BRAKE,
            label = "Freio de memoria do recompilador",
            description = "Para de gerar codigo PPC novo quando a RAM livre fica abaixo do limite abaixo.",
            onChanged = { jitBrakeEnabled = it },
        )
        SingleSelection(
            label = tr("Limite de RAM livre do freio"),
            initialChoice = NativeSettings::getMandacaruJitBrakeMB,
            onChoiceChanged = NativeSettings::setMandacaruJitBrakeMB,
            choiceToString = { "$it MB" },
            enabled = jitBrakeEnabled,
            choices = listOf(800, 1100, 1400, 1800),
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.SMART_QUARANTINE,
            label = "Quarentena inteligente",
            description = "So poe pipeline na quarentena quando o crash foi no driver Vulkan.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.TURNIP_FULL_EXT,
            label = "Turnip: manter extensoes opcionais",
            description = "Desligado por padrao. Mantem synchronization2/attachment_feedback_loop no Turnip. Precisa reiniciar o app.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.EXTRA_DIAGNOSTICS,
            label = "Logs de diagnostico extras",
            description = "Linhas [GP], [Readback], [Perf] pipelines e tamanho dos shaders lentos.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.MUTEX_INHERIT,
            label = "Heranca de prioridade de mutex",
            description = "Uma thread que espera um mutex empresta a sua prioridade a quem o segura (Smash Bros. travava ao carregar fase). Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.CP_RECHECK_WAIT,
            label = "GPU: reconferir a espera de memoria",
            description = "O processador de comandos da GPU confere de novo a ultima espera antes do proximo comando (Watch Dogs congelava apos ~1000 s). Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_PSQ_INDEXED,
            label = "Recompilador: psq indexado",
            description = "psq_lx/psq_stx/psq_lux/psq_stux recompilados em vez de interpretados (menos CPU no Spider-Man 2). O cache AOT do jogo e refeito ao mudar.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_FSEL_PS1,
            label = "Recompilador: fsel copia o ps1",
            description = "fsel copia o registrador inteiro, como o interpretador (corrige a selva preta do Assassins Creed IV). O cache AOT do jogo e refeito ao mudar.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.TITLE_FIXES,
            label = "Patches de codigo por jogo",
            description = "Corrige corridas dentro do proprio jogo (Ninja Gaiden 3, Monster Hunter 3 Ultimate, New Super Mario Bros. U e Luigi U, Hot Wheels, Fast and Furious Showdown). So age no jogo certo. Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.QUERY_IDLE_POLL,
            label = "Occlusion queries com a GPU ociosa",
            description = "Entrega o resultado das queries na hora, nao so no proximo vsync (Splinter Cell Blacklist ficava preso em 20 fps). Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.SWAP_KEEP_IMAGE,
            label = "Swap sem desenho mantem a imagem",
            description = "Um swap sem nada desenhado mantem a imagem anterior em vez de piscar preto (LEGO Batman 2). So no Vulkan. Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.GHS_GUEST_MUTEX,
            label = "Mutex do runtime do jogo (GHS) no guest",
            description = "__ghsLock usa um mutex do guest e nao trava as threads de outros nucleos (Spider-Man). Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.DROP_BROKEN_UPDATE,
            label = "Ignorar atualizacoes que quebram jogos",
            description = "ZombiU (USA) inicia sem a atualizacao v32, que da tela preta. Vale a partir do proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.STREAMOUT_READBACK,
            label = "Streamout: resultado visivel para a CPU",
            description = "Ligado por padrao. Copia o que a GPU calculou por streamout para a memoria do jogo; sem isso o mundo do Watch Dogs nao aparece. So no Vulkan.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PRELOAD_RAM_LIMIT,
            label = "Pre-carga de pipelines com pouca RAM",
            description = "Usa 1 thread em aparelhos com menos de 6 GiB (a maioria dos de 6 GB entra aqui) e 2 nos demais. Menos memoria, carregamento mais demorado. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.FIX_NAN_CLAMP,
            label = "Adreno: regras de NaN nos shaders",
            description = "So age em GPU Qualcomm (Adreno). Corrige areas que ficam brancas, como o estadio do Watch Dogs. Os shaders sao recompilados. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.FIX_RELWRITE_SWITCH,
            label = "Adreno: escrita indexada em shaders",
            description = "So age em GPU Qualcomm (Adreno) no Vulkan. Evita que o driver feche o jogo em alguns shaders (Tekken Tag Tournament 2). Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.FIX_VS_SEMANTIC_HASH,
            label = "Shaders: separar por entradas do vertice",
            description = "Evita reaproveitar um vertex shader compilado para outra ordem de entradas (graficos deformados). Alguns shaders sao compilados de novo uma vez. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.MALI_NO_SEM_CHAIN,
            label = "Mali/Turnip: envio sem cadeia de semaforos",
            description = "So age em GPU Mali ou driver Turnip. Reduz a espera no envio de comandos para a GPU. Desligue se aparecer imagem piscando ou travamento. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.COPY_DISCARD_LOAD,
            label = "Copias de superficie sem recarregar o destino",
            description = "Economiza banda de memoria nas copias que sobrescrevem o destino inteiro. Desligue se aparecer lixo em sombras ou efeitos.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PROLOGUE_UPLOAD,
            label = "Experimental: envio de dados sem parar o desenho",
            description = "Desligado por padrao. Pode aumentar o fps em GPUs Mali e Adreno. Se aparecer geometria piscando, deformada ou faltando, desligue. So no Vulkan. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PROLOGUE_COPY,
            label = "Experimental: copia de textura sem parar o desenho",
            description = "Desligado por padrao. Se aparecer textura, sombra ou reflexo errado ou atrasado, desligue. So no Vulkan. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.LOOP_LIMIT,
            label = "Teste: limite de repeticoes nos shaders",
            description = "Ligado por padrao; desligar volta ao comportamento antigo. Usa o numero de repeticoes que o jogo envia para a GPU. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.STREAMOUT_NEW,
            label = "Teste: streamout novo",
            description = "Ligado por padrao; desligar volta ao comportamento antigo. Posicoes, ordem dos indices e reuso de shaders do streamout. Usado por personagens e visibilidade no Watch Dogs. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.RECTS_NO_CULL,
            label = "Teste: nao descartar retangulos de tela",
            description = "Ligado por padrao; desligar volta ao comportamento antigo. Efeitos de tela inteira deixam de ser descartados pelo culling. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.OCCLUSION_CPU,
            label = "Teste: visibilidade pendente conta como visivel",
            description = "Ligado por padrao; desligar volta ao comportamento antigo. Enquanto a GPU nao responde, o jogo considera o objeto visivel. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.PRECOMPILE_FIX,
            label = "Teste: pre-carga de pipelines pelo cache",
            description = "Ligado por padrao; desligar volta ao comportamento antigo. Monta os pipelines da pre-carga com o estado salvo no cache. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.TURNIP_SYSMEM,
            label = "Turnip: renderizar sem blocos (sysmem)",
            description = "So com driver Turnip. Pode corrigir cores aleatorias e partes faltando. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.TURNIP_PASS_BARRIER,
            label = "Turnip: barreira no fim de cada passe",
            description = "So com driver Turnip. Garante que o que foi desenhado esteja pronto antes de ser lido. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.DRIVER_GUARD,
            label = "Protecao de driver customizado",
            description = "Se o jogo fechar 3 vezes antes de desenhar com o driver customizado, a proxima abertura usa o driver do sistema. Depois volta ao customizado.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_BIT_IMM,
            label = "Processador: operacoes com constante",
            description = "Desligado por padrao. Gera menos instrucoes no processador. Se o jogo travar ou se comportar errado, desligue. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_CMP_REUSE,
            label = "Processador: reaproveitar comparacoes",
            description = "Desligado por padrao. Gera menos instrucoes no processador. Se o jogo travar ou se comportar errado, desligue. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_FUNCTION_LIMIT,
            label = "Processador: dividir funcoes gigantes",
            description = "Desligado por padrao. Pode reduzir travadas ao traduzir funcoes muito grandes. Se o jogo travar ou fechar, desligue. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.JIT_ROTATE_SHIFT,
            label = "Processador: operacoes de bits",
            description = "Desligado por padrao. Gera menos instrucoes no processador. Se o jogo travar ou se comportar errado, desligue. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.STREAMOUT_KEEP_UNWRITTEN,
            label = "Streamout: nao gravar bytes vazios na memoria",
            description = "Ligado por padrao. So age com o resultado visivel para a CPU ligado. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.TURNIP_LOG,
            label = "Log: mensagens do driver Turnip",
            description = "Copia para o log.txt o que o driver Turnip escreve. Vale depois de fechar o app por completo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.LOWRAM_TEXTURE_CLEANUP,
            label = "Liberar texturas quando a RAM fica baixa",
            description = "Ligado por padrao. Desligue para testar texturas com defeito: usa mais memoria e o Android pode fechar o app. Em situacao critica a limpeza acontece mesmo assim.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.BUFFER_HASH_CRC,
            label = "Menos CPU no controle de memoria",
            description = "Desligado por padrao. Usa uma instrucao do processador para perceber mudancas na memoria. Se aparecer geometria errada, desligue. Vale ao abrir o proximo jogo.",
        )
        MandacaruToggle(
            flag = NativeSettings.MandacaruFlag.FRAG_ONLY_BARRIERS,
            label = "Mali/Turnip: barreiras so de fragmento",
            description = "Desligado por padrao. Menos espera na GPU. Se aparecer textura atrasada ou piscando, desligue. Vale ao abrir o proximo jogo.",
        )
        SingleSelection(
            label = tr("Depuracao: mostrar alvo bruto (deixe Desligado)"),
            initialChoice = NativeSettings::getMandacaruDebugView,
            onChoiceChanged = NativeSettings::setMandacaruDebugView,
            choiceToString = {
                when (it) {
                    1 -> "Cena 3D 1152x656 - cor 0"
                    2 -> "Cena 3D 1152x656 - cor 1"
                    3 -> "Cena 3D 1152x656 - cor 2"
                    4 -> "Pos-processamento 576x336"
                    5 -> "Pos-processamento 864x480"
                    else -> "Desligado (normal)"
                }
            },
            choices = listOf(0, 1, 2, 3, 4, 5),
        )
        InfoDialogButton(
            title = tr("Render API"),
            explanation = tr(
                "This picks which graphics API the emulator uses to talk to your GPU driver.\n\n" +
                        "Auto: the emulator chooses between Vulkan and OpenGL for each game when you " +
                        "start it. It uses the game's own profile or the built-in preference list if " +
                        "the game has one, otherwise Vulkan (the most tested backend), and OpenGL if " +
                        "Vulkan isn't available on your device. If the chosen API fails to start, it " +
                        "automatically tries the other one.\n\n" +
                        "Vulkan: only ever uses Vulkan. If Vulkan can't start, the game won't start " +
                        "(it will not fall back to OpenGL).\n\n" +
                        "OpenGL: only ever uses OpenGL ES, talking directly to your GPU's own GLES " +
                        "driver (libEGL/libGLESv3). If it can't start, the game won't start (it will " +
                        "not fall back to Vulkan).\n\n" +
                        "Honest limitations: the OpenGL path is newer and less tested than Vulkan. " +
                        "Some older Mali GPUs (Midgard-generation) don't expose geometry/tessellation " +
                        "shaders in GLES at all, so games that depend on those stages won't render " +
                        "correctly there - that's a hardware gap, not a bug. A few texture-view and " +
                        "readback edge cases use best-effort approximations on GLES. If a game looks " +
                        "wrong or crashes on OpenGL, switch to Vulkan or Auto. Takes effect the next " +
                        "time you launch a game."
            ),
        )
        SingleSelection(
            label = tr("Render API"),
            initialChoice = NativeSettings::getRendererMode,
            onChoiceChanged = NativeSettings::setRendererMode,
            choiceToString = { rendererModeToString(it) },
            choices = listOf(
                NativeSettings.RendererMode.AUTOMATIC,
                NativeSettings.RendererMode.VULKAN,
                NativeSettings.RendererMode.OPENGL,
            ),
        )
        // As opcoes de FSR/Frame Gen ficam recolhidas: so aparecem ao tocar em "FSR3 Frame Gen" (a tela nao fica poluida).
        var fsr3SectionExpanded by rememberSaveable { mutableStateOf(false) }
        Button(
            label = tr("FSR3 Frame Gen") + if (fsr3SectionExpanded) "  \u25B2" else "  \u25BC",
            description = tr("FSR upscale, frame generation e overlay do Frame Gen. Toque para mostrar ou esconder as opcoes."),
            onClick = { fsr3SectionExpanded = !fsr3SectionExpanded },
        )
        if (fsr3SectionExpanded) {
            InfoDialogButton(
                title = tr("FSR Upscale"),
                explanation = tr(
                    "Usa o filtro AMD FSR 1.0 (EASU + RCAS) do Cemu para ampliar a imagem do jogo " +
                            "(renderizada na resolucao nativa do Wii U) ate a resolucao da sua tela, " +
                            "com bordas mais nitidas que o bilinear/bicubic.\n\n" +
                            "Honestidade tecnica: o FSR3 'de verdade' (temporal) precisa de depth e " +
                            "motion vectors do jogo, que o Cemu nao tem. Por isso este botao liga o FSR 1.0 " +
                            "(espacial), que e um upscale real e ja funciona. Pode ser definido por jogo no " +
                            "perfil do jogo. Equivale a escolher \"FSR\" em Graficos > Filtro de upscale, " +
                            "sem alterar aquela escolha."
                ),
            )
            var fsr3Upscale by rememberSaveable { mutableStateOf(NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.UPSCALE) != 0) }
            Toggle(
                label = tr("FSR Upscale"),
                description = tr("Liga o filtro FSR 1.0 (EASU+RCAS) no lugar do filtro de upscale normal. Vale na hora."),
                initialCheckedState = { fsr3Upscale },
                onCheckedChanged = {
                    fsr3Upscale = it
                    NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.UPSCALE, if (it) 1 else 0)
                },
            )
            InfoDialogButton(
                title = tr("FSR3 Frame Gen"),
                explanation = tr(
                    "AMD FSR3 Frame Generation inserts an extra, AI-generated frame between two frames " +
                            "the game actually rendered, estimating motion between them (Optical Flow) to " +
                            "synthesize what the in-between frame should look like. This raises the number of " +
                            "frames shown per second without the GPU having to fully render each one, making " +
                            "motion look smoother.\n\n" +
                            "Status: EXPERIMENTAL (Vulkan; OpenGL ES em teste). Uses AMD's real Optical Flow plus a custom " +
                            "interpolation shader (the game's depth/motion vectors are not available in " +
                            "Cemu). Can be toggled while a game is running; costs extra GPU time and may " +
                            "show artifacts."
                ),
            )
            Toggle(
                label = tr("FSR3 Frame Gen"),
                description = tr(
                    "Experimental (Vulkan; OpenGL ES em teste). Liga/desliga na hora, ate com o jogo rodando.\n" +
                            "Resumo: gera um frame extra entre dois frames reais, estimando o movimento " +
                            "entre eles, pra deixar o movimento na tela mais suave sem a GPU ter que " +
                            "renderizar cada frame por completo."
                ),
                initialCheckedState = NativeSettings::getFsr3FrameGen,
                onCheckedChanged = NativeSettings::setFsr3FrameGen,
            )
            SingleSelection(
                label = tr("Frame multiplier"),
                initialChoice = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.MULTIPLIER) },
                onChoiceChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.MULTIPLIER, it) },
                choiceToString = { "${it}x" },
                choices = listOf(2, 3, 4),
            )
            SingleSelection(
                label = tr("Flow scale"),
                initialChoice = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.FLOW_SCALE) },
                onChoiceChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.FLOW_SCALE, it) },
                choiceToString = { "$it%" },
                choices = listOf(25, 50, 75, 100),
            )
            Toggle(
                label = tr("Frame Gen Optical Flow pyramid"),
                description = tr("Optical Flow multi-nivel (ate 7 niveis, como o FSR3 original): movimento grande mais preciso, custa mais GPU. Se o shader do downsample faltar, volta sozinho ao modo simples."),
                initialCheckedState = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.PYRAMID) != 0 },
                onCheckedChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.PYRAMID, if (it) 1 else 0) },
            )
            Toggle(
                label = tr("Frame Gen performance mode"),
                description = tr("Optical Flow mais leve (forca Flow scale ate 50%). Menos custo de GPU, movimento menos preciso."),
                initialCheckedState = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.PERFORMANCE_MODE) != 0 },
                onCheckedChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.PERFORMANCE_MODE, if (it) 1 else 0) },
            )
            SingleSelection(
                label = tr("Frame Gen base FPS limit"),
                initialChoice = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.BASE_FPS_LIMIT) },
                onChoiceChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.BASE_FPS_LIMIT, it) },
                choiceToString = { if (it == 0) tr("Off") else "$it FPS" },
                choices = listOf(0, 30, 40, 60),
            )
            Toggle(
                label = tr("Frame Gen overlay"),
                description = tr("Mostra a linha 'FrameGen: real + gerado = total' no overlay de stats (precisa do FPS ligado). A posicao, cor e tamanho seguem o overlay normal."),
                initialCheckedState = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.OVERLAY_SHOW) != 0 },
                onCheckedChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.OVERLAY_SHOW, if (it) 1 else 0) },
            )
            SingleSelection(
                label = tr("Frame Gen overlay decimals"),
                initialChoice = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.OVERLAY_DECIMALS) },
                onChoiceChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.OVERLAY_DECIMALS, it) },
                choiceToString = { it.toString() },
                choices = listOf(0, 1, 2),
            )
            SingleSelection(
                label = tr("Frame Gen overlay style"),
                initialChoice = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.OVERLAY_STYLE) },
                onChoiceChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.OVERLAY_STYLE, it) },
                choiceToString = { if (it == 0) tr("Detailed") else tr("Compact") },
                choices = listOf(0, 1),
            )
            Toggle(
                label = tr("Frame Gen overlay: GPU cost"),
                description = tr("Mostra o custo de GPU (ms) do frame gerado (Optical Flow + interpolacao)."),
                initialCheckedState = { NativeSettings.getFsr3Option(NativeSettings.Fsr3Option.OVERLAY_GPU_MS) != 0 },
                onCheckedChanged = { NativeSettings.setFsr3Option(NativeSettings.Fsr3Option.OVERLAY_GPU_MS, if (it) 1 else 0) },
            )
        }
        Button(
            label = tr("Quality of Life"),
            description = tr("Convenience features ported from an older branch, kept separate from everything else here. Off by default."),
            onClick = goToQualityOfLifeSettings,
        )
        InfoDialogButton(
            title = tr("Texture compression (BC1-BC5)"),
            explanation = tr(
                "Wii U games guardam muitas texturas nos formatos comprimidos BC1 a BC5 (cor, " +
                        "transparencia, mascaras e mapas de normal). A maioria das GPUs de celular nao " +
                        "le esses formatos direto. Esta chave liga ou desliga os cinco de uma vez " +
                        "(BC1, BC2, BC3, BC4 e BC5).\n\n" +
                        "LIGADA: Transcode BC1-BC5 para ETC2/EAC. O emulador converte as texturas BC " +
                        "para o formato que a sua GPU aceita (ETC2/EAC). Usa de 4 a 8 vezes menos " +
                        "memoria de textura, mas e experimental: o BC1 perde a transparencia de 1 bit " +
                        "(cabelo, grades e folhagem podem ficar pretos), BC4/BC5 podem demorar varios " +
                        "segundos para carregar e a conversao e fraca em bordas duras e cores saturadas " +
                        "(pode aparecer granulado).\n\n" +
                        "DESLIGADA (padrao): BC1-BC5 viram RGBA8/R8/RG8 com alfa preservado. Textura e " +
                        "decodificador usam a mesma regra, entao nao divergem. E o modo mais seguro e o " +
                        "que carrega mais rapido, mas usa mais memoria.\n\n" +
                        "Se com a chave ligada as texturas ficarem pretas, borradas ou quadriculadas, " +
                        "desligue de novo: o problema e o transcode, nao o jogo. Vale para OpenGL ES e " +
                        "Vulkan; so texturas 2D e 2D array sao transcodificadas (as demais continuam " +
                        "decodificadas)."
            ),
        )
        Toggle(
            label = tr("Texture compression (BC1-BC5)"),
            description = tr("LIGADA: transcode para ETC2/EAC (menos memoria, experimental; o BC1 perde a transparencia). DESLIGADA: RGBA8/R8/RG8 com alfa preservado (padrao, mais seguro). Veja a nota acima."),
            initialCheckedState = {
                NativeSettings.getTextureCompressionBC1() || NativeSettings.getTextureCompressionBC2() ||
                    NativeSettings.getTextureCompressionBC3() || NativeSettings.getTextureCompressionBC4() ||
                    NativeSettings.getTextureCompressionBC5()
            },
            onCheckedChanged = {
                NativeSettings.setTextureCompressionBC1(it)
                NativeSettings.setTextureCompressionBC2(it)
                NativeSettings.setTextureCompressionBC3(it)
                NativeSettings.setTextureCompressionBC4(it)
                NativeSettings.setTextureCompressionBC5(it)
            },
        )
        InfoDialogButton(
            title = tr("Recompiler AOT cache"),
            explanation = tr(
                "What this does: Cemu translates each Wii U game's PowerPC code into native " +
                        "machine code on the fly the first time it runs (\"recompiling\"). That happens " +
                        "again from scratch every single time you (re)launch a game, which is one of the " +
                        "bigger causes of stutter and slow boot times, especially on a phone's CPU. This " +
                        "option saves already-translated code to a per-game cache file on disk (the same " +
                        "idea as the shader cache Cemu already uses for graphics shaders), so a later " +
                        "launch of the same game can reuse it instead of translating everything again.\n\n" +
                        "Honest limitations: this is new and more delicate than the shader cache - the " +
                        "cached data is raw machine code, not a shader, and a bug in it means running " +
                        "miscompiled code instead of just a visual glitch. Every cache entry is checksummed " +
                        "against the game's own code and safely ignored (falls back to a normal recompile) " +
                        "if anything doesn't match, but this hasn't been tested nearly as widely as the " +
                        "rest of the emulator. Off by default for that reason - if a game becomes unstable " +
                        "after turning this on, turn it back off."
            ),
        )
        Toggle(
            label = tr("Recompiler AOT cache"),
            description = tr("Caches translated game code to disk for faster reloads. See \"What does this do?\" above."),
            initialCheckedState = NativeSettings::getRecompilerAOTCache,
            onCheckedChanged = NativeSettings::setRecompilerAOTCache,
        )
        InfoDialogButton(
            title = tr("Limit Shader Compiler Threads"),
            explanation = tr(
                "What this does: while a game runs, Cemu compiles new shaders/pipelines in the " +
                        "background as it encounters them, using several threads at once - and, on " +
                        "boot, it also reloads the entire previously-seen pipeline cache for that game " +
                        "in one burst, using just as many threads all at the same time. Each thread " +
                        "uses a meaningful amount of temporary RAM while it compiles something.\n\n" +
                        "Why this matters more on Android specifically: many phones have several CPU " +
                        "cores but comparatively little RAM actually available to the app, so \"one " +
                        "thread per core\" can be too aggressive there even though it would be fine on " +
                        "a PC with the same core count.\n\n" +
                        "What this option actually does: caps both of those thread pools at 2 threads " +
                        "each instead of up to 8. It only ever reduces the thread count the app would " +
                        "already use - it never increases it.\n\n" +
                        "Honest tradeoff: compilation gets slower, so new-shader stutter lasts longer, " +
                        "and the loading screen that reloads the pipeline cache also takes longer. " +
                        "Turn this on if the app is actually being killed (closing itself, not just " +
                        "stuttering) during gameplay or on that loading screen; leave it off otherwise, " +
                        "since it would just make things slower with no benefit if that isn't your " +
                        "problem. Off by default - takes effect on the next time you (re)launch the " +
                        "game, since both thread pools are only created then."
            ),
        )
        Toggle(
            label = tr("Limit Shader Compiler Threads"),
            description = tr("Caps shader/pipeline compilation at 2 threads to avoid RAM-spike crashes. See \"What does this do?\" above."),
            initialCheckedState = NativeSettings::getLimitShaderCompilerThreads,
            onCheckedChanged = NativeSettings::setLimitShaderCompilerThreads,
        )
        InfoDialogButton(
            title = tr("Deep IR Optimizations"),
            explanation = tr(
                "What this does: after translating a game's PowerPC code, the recompiler runs a " +
                        "couple of cleanup passes on it before turning it into native machine code. This " +
                        "option makes two of those passes more thorough: dead code elimination (removing " +
                        "values that are calculated but never actually used) now keeps re-checking until " +
                        "nothing more can be removed, instead of a single pass, and a new pass merges short " +
                        "internal code blocks that only ever flow into each other into one, removing the " +
                        "jump between them. Both only ever remove work that is provably useless - neither " +
                        "changes what a game actually computes, and this is not the same thing as inlining " +
                        "a game's own function calls (not safely possible here, since PowerPC calls jump to " +
                        "an address only known at runtime).\n\n" +
                        "Honest limitations: this is new, and while both passes were written conservatively " +
                        "(only merging blocks that are provably safe to merge), any bug in the recompiler's " +
                        "cleanup logic can affect any game. Off by default for that reason, matching the " +
                        "other recompiler-related options on this screen - if you turn it on and a game " +
                        "develops a crash, black screen, or graphical glitch that didn't happen before, " +
                        "turning this back off is a quick way to check whether these passes are the cause."
            ),
        )
        Toggle(
            label = tr("Deep IR Optimizations"),
            description = tr("More thorough recompiler cleanup passes. See \"What does this do?\" above."),
            initialCheckedState = NativeSettings::isAdvancedIMLOptimizationsEnabled,
            onCheckedChanged = NativeSettings::setAdvancedIMLOptimizationsEnabled,
        )
        InfoDialogButton(
            title = tr("Performance"),
            explanation = tr(
                "Sobre \"overclock\": o Android nao permite que um aplicativo aumente o clock da CPU ou da GPU alem do " +
                        "limite do fabricante - isso so e possivel com root, e nao existe como o app fazer. No Eden, a opcao " +
                        "de \"overclock\" mexe no clock EMULADO do console, nao no do celular.\n\n" +
                        "O que da para fazer legitimamente e o modo de desempenho sustentado: o app pede ao sistema um " +
                        "nivel estavel de CPU/GPU que ele consegue manter, evitando a oscilacao de frequencia (throttling) " +
                        "quando o aparelho esquenta. Em muitos aparelhos isso da FPS mais constante, nao mais FPS maximo. " +
                        "So funciona se o aparelho declarar suporte; vale na proxima vez que voce abrir um jogo."
            ),
        )
        Toggle(
            label = tr("Sustained performance mode"),
            description = tr("Pede ao Android um nivel estavel de CPU/GPU (nao e overclock). Vale ao abrir o proximo jogo."),
            initialCheckedState = { NativeSettings.getDiagFlag(NativeSettings.DiagFlag.SUSTAINED_PERFORMANCE) },
            onCheckedChanged = { NativeSettings.setDiagFlag(NativeSettings.DiagFlag.SUSTAINED_PERFORMANCE, it) },
        )
        Button(
            label = tr("Audio"),
            description = tr("Audio/video sync, fast resampling, force downmix and audio buffer sync."),
            onClick = goToAudioSettings,
        )
        InfoDialogButton(
            title = tr("Memory Usage Brake"),
            explanation = tr(
                "What this actually does, honestly: this is NOT a way to pause loading a " +
                        "texture or shader the game is asking for right now - this is an emulator, " +
                        "not a game engine with adjustable quality, so every texture the Wii U " +
                        "requests is the one needed to draw that frame correctly; skipping it would " +
                        "just show a broken/missing texture, which is worse than the problem this is " +
                        "meant to solve. What it does instead: the app already discards textures it " +
                        "hasn't used in a while, gradually, a few at a time every frame, to avoid " +
                        "stutter. When your chosen ceiling is crossed, this option just makes that " +
                        "same cleanup happen all at once, right away, instead of trickling in over " +
                        "several seconds - speeding up housekeeping the app was already going to do, " +
                        "rather than pausing anything the game needs this instant.\n\n" +
                        "The ceiling is compared against this app's own memory usage (not the whole " +
                        "device's), checked roughly every 2 seconds in the background - not every " +
                        "frame, since memory usage doesn't change fast enough for that to be worth " +
                        "checking 60 times a second.\n\n" +
                        "Honest limitations: this only frees textures that were already safe to " +
                        "discard (unused for a little while) - it doesn't shrink the emulated Wii U's " +
                        "own memory, and in a scene where almost everything is actively in use it may " +
                        "not free much. This helps most in long sessions with a lot of scene/texture " +
                        "turnover, not necessarily at the single heaviest moment of one scene. Off by " +
                        "default."
            ),
        )
        Toggle(
            label = tr("Memory Usage Brake"),
            description = tr("Aggressively frees already-discardable textures once the app crosses the memory ceiling below. See \"What does this do?\" above."),
            initialCheckedState = NativeSettings::isMemoryUsageBrakeEnabled,
            onCheckedChanged = {
                memoryBrakeEnabled = it
                NativeSettings.setMemoryUsageBrakeEnabled(it)
            },
        )
        SingleSelection(
            label = tr("Memory Ceiling"),
            initialChoice = NativeSettings::getMemoryCeilingMB,
            onChoiceChanged = NativeSettings::setMemoryCeilingMB,
            choiceToString = { memoryCeilingToString(it) },
            enabled = memoryBrakeEnabled,
            choices = listOf(
                NativeSettings.MemoryCeiling.GB_2,
                NativeSettings.MemoryCeiling.GB_4,
                NativeSettings.MemoryCeiling.GB_6,
                NativeSettings.MemoryCeiling.GB_8,
                NativeSettings.MemoryCeiling.GB_12,
            ),
        )
        InfoDialogButton(
            title = tr("Limit to 30 FPS / Emulation speed"),
            explanation = tr(
                "What this actually does, honestly: this is the global default for two settings " +
                        "that genuinely change how fast the emulated console's own clock advances (CPU " +
                        "timer + vsync period), not just how the frames are displayed. \"Limit to 30 " +
                        "FPS\" locks games that target 60 FPS to a stable 30 FPS instead - useful on " +
                        "slower devices where a game can't consistently reach 60 FPS, trading peak " +
                        "framerate for a smoother, more consistent one. \"Emulation speed\" runs the " +
                        "whole game genuinely faster, from 100% (normal) up to 200% (2x) - while it's " +
                        "on, \"Limit to 30 FPS\" is disabled, since the two are mutually exclusive. " +
                        "Neither has any effect on a title where a graphic pack already defines its " +
                        "own custom vsync timing - that always takes priority, to avoid conflicting " +
                        "with a fix the pack's author already built for that specific game. Every game " +
                        "can also override either setting for itself only, in that game's own profile " +
                        "screen - leaving both there untouched means it just follows whatever is " +
                        "chosen here.\n\n" +
                        "Honest limitations: this changes real emulated timing, not a display trick - " +
                        "audio, animations and in-game logic all speed up or slow down together with " +
                        "it, so a game's music/sound effects will sound pitched up or down at anything " +
                        "other than 100%, exactly like physically speeding up a video would. Some " +
                        "games may not behave correctly, or may become unstable, at framerates or " +
                        "speeds far from what they were built for. Requires restarting the game to " +
                        "take effect. Off by default (30 FPS off, speed 100%)."
            ),
        )
        var limitToHalfFps by rememberSaveable { mutableStateOf(NativeSettings.getLimitToHalfFps()) }
        Toggle(
            label = tr("Limit to 30 FPS"),
            description = tr("Locks games that target 60 FPS to a stable 30 FPS instead. See \"What does this do?\" above."),
            initialCheckedState = { limitToHalfFps },
            onCheckedChanged = {
                limitToHalfFps = it
                NativeSettings.setLimitToHalfFps(it)
            },
        )
        Slider(
            label = tr("Emulation speed"),
            initialValue = NativeSettings::getEmulationSpeedPercent,
            valueFrom = 100,
            valueTo = 200,
            steps = 3,
            enabled = !limitToHalfFps,
            labelFormatter = {
                if (limitToHalfFps)
                    tr("Disabled while \"Limit to 30 FPS\" is on")
                else
                    tr("{0}% - the game genuinely plays at {1}x speed, not just the display", it, "%.2f".format(it / 100f))
            },
            onValueChange = NativeSettings::setEmulationSpeedPercent,
        )
        InfoDialogButton(
            title = tr("Full sync at GX2DrawDone"),
            explanation = tr(
                "O que faz: quando o jogo pede para esperar a GPU terminar o desenho (GX2DrawDone), o " +
                        "emulador faz a CPU parar ate a GPU acabar tudo. E mais seguro, mas a CPU e a GPU " +
                        "deixam de trabalhar ao mesmo tempo: o tempo de cada quadro vira CPU + GPU em vez do " +
                        "maior dos dois. Em celulares onde a GPU e o gargalo (ex.: Moto G54) isso custa fps.\n\n" +
                        "Desligado: CPU e GPU trabalham em paralelo, o que pode aumentar o fps. Risco: alguns " +
                        "jogos que leem de volta a imagem ou usam consultas de oclusao podem ter pequenos " +
                        "defeitos visuais. Ligado por padrao. Precisa reiniciar o jogo."
            ),
        )
        Toggle(
            label = tr("Full sync at GX2DrawDone"),
            description = tr("Desligue para tentar mais fps quando a GPU for o gargalo. Veja \"O que faz\" acima."),
            initialCheckedState = NativeSettings::getGX2DrawDoneSync,
            onCheckedChanged = NativeSettings::setGX2DrawDoneSync,
        )
        InfoDialogButton(
            title = tr("Pular sombras"),
            explanation = tr(
                "O que faz: pula os desenhos que so escrevem profundidade, sem cor. Na pratica sao os mapas " +
                        "de sombra (e alguns pre-passes de profundidade). Eles custam bastante da GPU em " +
                        "celulares fracos; pulando, o fps sobe e o jogo pode chegar mais perto de 60 fps.\n\n" +
                        "Custo: as sombras dinamicas somem ou ficam erradas. Alguns jogos podem ter defeitos " +
                        "visuais. Desligado por padrao. Precisa reiniciar o jogo. " +
                        "O log mostra [PuladoDepth] com quantos desenhos foram pulados."
            ),
        )
        Toggle(
            label = tr("Pular sombras"),
            description = tr("Mais fps, sem sombras dinamicas. Veja \"O que faz\" acima."),
            initialCheckedState = NativeSettings::getSkipDepthOnlyDraws,
            onCheckedChanged = NativeSettings::setSkipDepthOnlyDraws,
        )
    }
}
