package info.cemu.cemu.games.shadercache

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Button
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import info.cemu.cemu.common.ui.theme.SteamDeckColors
import info.cemu.cemu.nativeinterface.NativeGameTitles
import info.cemu.cemu.nativeinterface.NativeShaderCache
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/** Jogos ja carregados pela biblioteca (titleId -> nome). */
object ShaderCacheGames {
    val games = mutableStateMapOf<Long, String>()
}

/** Aba "Cache de shaders" do menu lateral: importar e exportar o cache de cada jogo. */
@Composable
fun ShaderCacheDialog(onDismiss: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var selectedTitle by rememberSaveable { mutableStateOf(0L) }
    var busy by remember { mutableStateOf(false) }
    var message by rememberSaveable { mutableStateOf("") }
    var refresh by remember { mutableIntStateOf(0) }

    fun runTask(task: () -> String) {
        busy = true
        message = "Aguarde..."
        scope.launch {
            message = withContext(Dispatchers.IO) {
                try {
                    task()
                } catch (e: Exception) {
                    e.message ?: "Nao foi possivel concluir"
                }
            }
            busy = false
            refresh++
        }
    }

    val importPicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        val titleId = selectedTitle
        if (uri != null && titleId != 0L && !busy)
            runTask { ShaderCacheInstaller.install(context, uri, titleId) }
    }

    val exportPicker = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        val titleId = selectedTitle
        if (uri != null && titleId != 0L && !busy)
            runTask {
                val files = NativeShaderCache.getCacheFiles(titleId).map { File(it) }.filter { it.isFile }
                check(files.isNotEmpty()) { "Este jogo ainda nao tem cache de shaders" }
                val output = context.contentResolver.openOutputStream(uri, "wt")
                    ?: error("Nao foi possivel criar o arquivo")
                ZipOutputStream(output.buffered()).use { zip ->
                    for (file in files) {
                        zip.putNextEntry(ZipEntry(file.name))
                        file.inputStream().use { it.copyTo(zip) }
                        zip.closeEntry()
                    }
                }
                "Exportado: ${files.joinToString { it.name }}"
            }
    }

    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(SteamDeckColors.SidebarBackground)
                .systemBarsPadding()
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Cache de shaders", color = SteamDeckColors.TextPrimary, fontSize = 20.sp, modifier = Modifier.weight(1f))
                TextButton(onClick = onDismiss) { Text("Fechar") }
            }
            if (message.isNotEmpty())
                Text(message, color = SteamDeckColors.TextPrimary, fontSize = 14.sp)
            val games = ShaderCacheGames.games.entries.map { it.key to it.value }.sortedBy { it.second.lowercase() }
            if (games.isEmpty())
                Text("Abra a Biblioteca para carregar a lista de jogos.", color = SteamDeckColors.TextSecondary)
            LazyColumn(modifier = Modifier.fillMaxWidth()) {
                items(games, key = { it.first }) { (titleId, name) ->
                    val hasCache = remember(titleId, refresh) { NativeGameTitles.titleHasShaderCacheFiles(titleId) }
                    Column(modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                        Text(name, color = SteamDeckColors.TextPrimary, fontSize = 16.sp)
                        Text(
                            "%016X".format(titleId) + if (hasCache) " - com cache" else " - sem cache",
                            color = SteamDeckColors.TextSecondary,
                            fontSize = 12.sp,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                            Button(enabled = !busy, onClick = {
                                selectedTitle = titleId
                                importPicker.launch(arrayOf("*/*"))
                            }) { Text("Importar") }
                            Button(enabled = !busy && hasCache, onClick = {
                                selectedTitle = titleId
                                exportPicker.launch("shaders_%016x.zip".format(titleId))
                            }) { Text("Exportar") }
                        }
                    }
                }
            }
        }
    }
}
