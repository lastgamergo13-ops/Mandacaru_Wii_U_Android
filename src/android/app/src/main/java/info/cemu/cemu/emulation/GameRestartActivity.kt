package info.cemu.cemu.emulation

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.Process
import info.cemu.cemu.nativeinterface.NativeSettings
import kotlin.system.exitProcess

/**
 * Reinicia o jogo: roda num processo separado (":restart", ver AndroidManifest), encerra o processo do emulador e abre o
 * mesmo jogo num processo novo, com o codigo nativo zerado.
 */
class GameRestartActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val oldPid = intent.getIntExtra(EXTRA_PID, 0)
        @Suppress("DEPRECATION")
        val gameIntent = intent.getParcelableExtra<Intent>(EXTRA_INTENT)
        if (oldPid != 0)
            Process.killProcess(oldPid)
        if (gameIntent != null) {
            gameIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TASK)
            startActivity(gameIntent)
        }
        finish()
        exitProcess(0)
    }

    companion object {
        private const val EXTRA_PID = "pid"
        private const val EXTRA_INTENT = "gameIntent"

        fun restart(context: Context) {
            val activity = context as? Activity ?: return
            NativeSettings.saveSettings()
            activity.startActivity(
                Intent(activity, GameRestartActivity::class.java)
                    .putExtra(EXTRA_PID, Process.myPid())
                    .putExtra(EXTRA_INTENT, Intent(activity.intent)),
            )
        }
    }
}
