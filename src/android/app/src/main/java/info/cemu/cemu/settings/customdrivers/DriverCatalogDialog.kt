package info.cemu.cemu.settings.customdrivers

import android.content.Context
import android.net.Uri
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/** Repositorios do GitHub que publicam drivers no formato adrenotools (terceiros). */
private data class Source(val label: String, val repo: String)

private val SOURCES = listOf(
    Source("Adreno - Turnip (K11MCH1)", "K11MCH1/AdrenoToolsDrivers"),
    Source("Adreno - Turnip (StevenMXZ)", "StevenMXZ/Adreno-Tools-Drivers"),
    Source("Adreno - Turnip para emulacao (MrPurple666)", "MrPurple666/purple-turnip"),
    Source("Adreno - Turnip (faux123)", "faux123/turnip-faux123-driver"),
    Source("Mali - PanVK (zenithblue-oss)", "zenithblue-oss/panvk-kbase-android"),
    Source("Mali - PanVK (JimVulkan)", "JimVulkan/mali-panvk"),
)

private data class Asset(val release: String, val name: String, val url: String)

private fun open(url: String): HttpURLConnection {
    val connection = URL(url).openConnection() as HttpURLConnection
    connection.connectTimeout = 15_000
    connection.readTimeout = 30_000
    connection.setRequestProperty("User-Agent", "Mandacaru")
    if (connection.responseCode != HttpURLConnection.HTTP_OK) {
        val code = connection.responseCode
        connection.disconnect()
        error("O GitHub respondeu com erro $code")
    }
    return connection
}

private fun listAssets(repo: String): List<Asset> {
    val connection = open("https://api.github.com/repos/$repo/releases?per_page=10")
    val releases = JSONArray(connection.inputStream.bufferedReader().use { it.readText() })
    val result = mutableListOf<Asset>()
    for (i in 0 until releases.length()) {
        val release = releases.getJSONObject(i)
        val assets = release.getJSONArray("assets")
        for (j in 0 until assets.length()) {
            val asset = assets.getJSONObject(j)
            val name = asset.getString("name")
            if (name.endsWith(".zip", ignoreCase = true))
                result += Asset(release.optString("tag_name"), name, asset.getString("browser_download_url"))
        }
    }
    return result
}

private fun download(context: Context, asset: Asset): File {
    val file = File.createTempFile("driver", ".zip", context.cacheDir)
    try {
        open(asset.url).inputStream.use { input -> file.outputStream().use { input.copyTo(it) } }
    } catch (e: Exception) {
        file.delete()
        throw e
    }
    return file
}

/** Lista os drivers publicados e baixa o escolhido; [install] faz a instalacao normal do .zip. */
@Composable
fun DriverCatalogDialog(onDismiss: () -> Unit, install: (Uri, File) -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var assets by remember { mutableStateOf<List<Asset>?>(null) }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf("") }

    fun <T> runTask(task: () -> T, onDone: (T) -> Unit) {
        busy = true
        error = ""
        scope.launch {
            val result = withContext(Dispatchers.IO) { runCatching(task) }
            busy = false
            result.onSuccess(onDone).onFailure { error = it.message ?: "Sem conexao" }
        }
    }

    AlertDialog(
        onDismissRequest = { if (!busy) onDismiss() },
        title = { Text("Baixar driver") },
        text = {
            LazyColumn {
                item {
                    Text("Drivers de terceiros. Escolha um que sirva para a sua GPU.", fontSize = 13.sp)
                    if (busy)
                        LinearProgressIndicator(modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp))
                    if (error.isNotEmpty())
                        Text(error, modifier = Modifier.padding(vertical = 8.dp))
                }
                val current = assets
                if (current == null) {
                    items(SOURCES) { source ->
                        Text(
                            source.label,
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable(enabled = !busy) { runTask({ listAssets(source.repo) }) { assets = it } }
                                .padding(vertical = 12.dp),
                        )
                    }
                } else {
                    if (current.isEmpty())
                        item { Text("Nenhum arquivo .zip encontrado nessa fonte.") }
                    items(current) { asset ->
                        Text(
                            "${asset.name}\n${asset.release}",
                            fontSize = 14.sp,
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable(enabled = !busy) {
                                    runTask({ download(context, asset) }) { file ->
                                        install(Uri.fromFile(file), file)
                                        onDismiss()
                                    }
                                }
                                .padding(vertical = 10.dp),
                        )
                    }
                }
            }
        },
        confirmButton = { TextButton(enabled = !busy, onClick = onDismiss) { Text("Fechar") } },
        dismissButton = {
            if (assets != null)
                TextButton(enabled = !busy, onClick = { assets = null }) { Text("Voltar") }
        },
    )
}
