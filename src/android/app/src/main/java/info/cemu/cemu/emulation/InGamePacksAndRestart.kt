package info.cemu.cemu.emulation

import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeGraphicPacks
import info.cemu.cemu.nativeinterface.NativeSettings

/** Itens do menu do jogo: escolher graphic packs e reiniciar o jogo para aplicar. */
@Composable
fun GraphicPacksAndRestartItems(item: @Composable (label: String, onClick: () -> Unit) -> Unit) {
    val context = LocalContext.current
    var showPacks by remember { mutableStateOf(false) }
    var confirmRestart by remember { mutableStateOf(false) }

    item("Graphic packs") { showPacks = true }
    item("Reiniciar jogo") { confirmRestart = true }

    if (showPacks)
        InGamePacksDialog(
            onDismiss = { showPacks = false },
            onRestart = {
                showPacks = false
                confirmRestart = true
            },
        )

    if (confirmRestart)
        AlertDialog(
            onDismissRequest = { confirmRestart = false },
            title = { Text("Reiniciar jogo") },
            text = { Text("O progresso que nao foi salvo dentro do jogo sera perdido. Reiniciar agora?") },
            confirmButton = { TextButton(onClick = { GameRestartActivity.restart(context) }) { Text(tr("Yes")) } },
            dismissButton = { TextButton(onClick = { confirmRestart = false }) { Text(tr("No")) } },
        )
}

@Composable
private fun InGamePacksDialog(onDismiss: () -> Unit, onRestart: () -> Unit) {
    val packs = remember {
        val titleId = NativeGraphicPacks.getRunningTitleId()
        NativeGraphicPacks.getGraphicPackBasicInfos()
            .filter { titleId in it.titleIds }
            .sortedBy { it.virtualPath.lowercase() }
    }
    val enabled = remember { mutableStateMapOf<Long, Boolean>().apply { packs.forEach { put(it.id, it.enabled) } } }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Graphic packs") },
        text = {
            if (packs.isEmpty()) {
                Text("Nenhum graphic pack para este jogo.")
            } else {
                LazyColumn {
                    items(packs, key = { it.id }) { pack ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(pack.virtualPath, modifier = Modifier.weight(1f))
                            Switch(
                                checked = enabled[pack.id] == true,
                                onCheckedChange = {
                                    enabled[pack.id] = it
                                    NativeGraphicPacks.setGraphicPackActive(pack.id, it)
                                    // grava na hora: o reinicio encerra o processo sem passar pelas telas que salvam
                                    NativeSettings.saveSettings()
                                },
                            )
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onRestart) { Text("Reiniciar para aplicar") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Fechar") } },
    )
}
