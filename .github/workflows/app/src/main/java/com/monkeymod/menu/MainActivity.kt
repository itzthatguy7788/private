package com.monkeymod.menu

import android.app.Activity
import android.os.Bundle
import android.widget.Button
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView
import kotlin.concurrent.thread

private fun su(cmd: String): Pair<Int, String> {
    val p = ProcessBuilder("su", "-c", cmd).redirectErrorStream(true).start()
    val out = p.inputStream.bufferedReader().readText().trim()
    return p.waitFor() to out
}

class MainActivity : Activity() {
    private val flags = linkedMapOf("ult" to false, "domain" to false, "cooldowns" to false)
    private val ready get() = GAME_PACKAGE.isNotEmpty()
    private lateinit var status: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 48, 48, 48) }
        status = TextView(this).apply { text = if (ready) "ready" else "GAME_PACKAGE is unset in Config.kt" }
        col.addView(status)
        col.addView(Button(this).apply {
            text = "Inject"; isEnabled = ready
            setOnClickListener { thread { post(inject()) } }
        })
        for ((key, label) in listOf("ult" to "Infinite ultimate", "domain" to "Infinite domain", "cooldowns" to "No ability cooldowns")) {
            col.addView(Switch(this).apply {
                text = label; isEnabled = ready
                setOnCheckedChangeListener { _, on -> flags[key] = on; thread { post(writeCfg()) } }
            })
        }
        setContentView(col)
    }

    private fun post(msg: String) = runOnUiThread { status.text = msg }

    private fun writeCfg(): String {
        val dir = "/data/data/$GAME_PACKAGE/files"
        val lines = flags.entries.joinToString(" ") { "'${it.key}=${if (it.value) 1 else 0}'" }
        val (rc, out) = su("mkdir -p $dir && printf '%s\\n' $lines > $dir/monkeymod.cfg && chmod 644 $dir/monkeymod.cfg")
        return if (rc == 0) "config written" else "config write failed ($rc): $out"
    }

    private fun inject(): String {
        val (_, pid) = su("pidof $GAME_PACKAGE")
        if (pid.isEmpty() || !pid.all { it.isDigit() }) return "game is not running (pidof said: '$pid')"
        val nat = applicationInfo.nativeLibraryDir
        val (rc, out) = su("CLASSPATH=${applicationInfo.sourceDir} app_process /system/bin com.monkeymod.menu.RootMain $nat/libinjector.so $pid $nat/libmonkeymod.so")
        return "inject exit $rc: $out"
    }
}
