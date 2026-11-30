package com.vlither

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.ContentValues
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import android.util.LruCache
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.BaseAdapter
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.TextView
import android.widget.Toast
import java.io.File
import java.io.FileOutputStream
import java.util.concurrent.Executors

/**
 * Kill screenshots live ONLY in the app's private storage (never in the phone gallery
 * unless the player taps Download). Every picture expires 48 hours after it was taken.
 */
object ScreenshotStore {
    const val EXPIRY_MS = 48L * 60L * 60L * 1000L
    private const val PREFIX = "kill-"
    private const val SUFFIX = ".png"

    class Entry(val file: File, val takenAtMs: Long) {
        val expiresAtMs: Long get() = takenAtMs + EXPIRY_MS
        fun remainingMs(now: Long = System.currentTimeMillis()): Long = expiresAtMs - now
    }

    private fun dir(context: Context): File =
        File(context.filesDir, "kill_screenshots").apply { mkdirs() }

    fun newFile(context: Context): File {
        val now = System.currentTimeMillis()
        var f = File(dir(context), "$PREFIX$now$SUFFIX")
        var n = 1
        while (f.exists()) {
            f = File(dir(context), "$PREFIX$now-$n$SUFFIX")
            n++
        }
        return f
    }

    fun saveBitmap(context: Context, bitmap: Bitmap): Boolean {
        val file = newFile(context)
        return try {
            FileOutputStream(file).use {
                if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, it)) {
                    file.delete()
                    return false
                }
            }
            purgeExpired(context)
            true
        } catch (e: Exception) {
            file.delete()
            false
        }
    }

    private fun takenAt(file: File): Long? {
        val name = file.name
        if (!name.startsWith(PREFIX) || !name.endsWith(SUFFIX)) return null
        val core = name.removePrefix(PREFIX).removeSuffix(SUFFIX).substringBefore('-')
        return core.toLongOrNull()
    }

    /** Deletes every expired picture and returns the ones still valid, newest first. */
    fun purgeExpired(context: Context): List<Entry> {
        val now = System.currentTimeMillis()
        val keep = ArrayList<Entry>()
        dir(context).listFiles()?.forEach { f ->
            val t = takenAt(f)
            if (t == null) return@forEach
            // A clock set back in time must not make a picture live forever.
            val taken = if (t > now) now else t
            val entry = Entry(f, taken)
            if (entry.remainingMs(now) <= 0L) f.delete() else keep.add(entry)
        }
        keep.sortByDescending { it.takenAtMs }
        return keep
    }

    fun delete(entry: Entry) {
        entry.file.delete()
    }

    /**
     * Copies the picture into the phone gallery (Pictures/Vlither/Kills).
     * Returns true when it was saved.
     */
    fun exportToGallery(context: Context, entry: Entry): Boolean {
        val name = "Vlither-Kill-${entry.takenAtMs}.png"
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val values = ContentValues().apply {
                    put(MediaStore.Images.Media.DISPLAY_NAME, name)
                    put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                    put(
                        MediaStore.Images.Media.RELATIVE_PATH,
                        "${Environment.DIRECTORY_PICTURES}/Vlither/Kills"
                    )
                    put(MediaStore.Images.Media.IS_PENDING, 1)
                }
                val resolver = context.contentResolver
                val uri = resolver.insert(
                    MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values
                ) ?: return false
                try {
                    resolver.openOutputStream(uri, "w")?.use { out ->
                        entry.file.inputStream().use { it.copyTo(out) }
                    } ?: run {
                        resolver.delete(uri, null, null)
                        return false
                    }
                    values.clear()
                    values.put(MediaStore.Images.Media.IS_PENDING, 0)
                    resolver.update(uri, values, null, null)
                    true
                } catch (e: Exception) {
                    resolver.delete(uri, null, null)
                    false
                }
            } else {
                @Suppress("DEPRECATION")
                val root = Environment.getExternalStoragePublicDirectory(
                    Environment.DIRECTORY_PICTURES
                )
                val target = File(root, "Vlither/Kills").apply { mkdirs() }
                val out = File(target, name)
                entry.file.inputStream().use { input ->
                    FileOutputStream(out).use { input.copyTo(it) }
                }
                android.media.MediaScannerConnection.scanFile(
                    context, arrayOf(out.absolutePath), arrayOf("image/png"), null
                )
                true
            }
        } catch (e: Exception) {
            false
        }
    }
}

/** Kill-screenshot options, chosen on the Screenshots page. */
object ScreenshotSettings {
    const val STYLE_NORMAL = 1
    const val STYLE_HUD = 2
    private const val PREFS = "vlither_screenshots"

    private fun prefs(context: Context) =
        context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun enabled(context: Context): Boolean = prefs(context).getBoolean("enabled", false)

    fun style(context: Context): Int =
        prefs(context).getInt("style", STYLE_NORMAL).let {
            if (it == STYLE_HUD) it else STYLE_NORMAL
        }

    /** true = "Freeze the snake", false = "Fast screenshot" (victim fades out as usual). */
    fun freeze(context: Context): Boolean = prefs(context).getBoolean("freeze", false)

    fun setFreeze(context: Context, value: Boolean) {
        prefs(context).edit().putBoolean("freeze", value).apply()
    }

    /** 0 = off, 1 = take normal, 2 = take with HUD. */
    fun mode(context: Context): Int = if (enabled(context)) style(context) else 0

    fun setEnabled(context: Context, value: Boolean) {
        prefs(context).edit().putBoolean("enabled", value).apply()
    }

    fun setStyle(context: Context, value: Int) {
        prefs(context).edit().putInt("style", value).apply()
    }

    /** Players who had the old Settings checkbox on keep screenshots on (with HUD, as before). */
    fun migrateLegacy(context: Context, legacyEnabled: Boolean) {
        val p = prefs(context)
        if (p.getBoolean("migrated", false)) return
        val e = p.edit().putBoolean("migrated", true)
        if (legacyEnabled) e.putBoolean("enabled", true).putInt("style", STYLE_HUD)
        e.apply()
    }
}

class ScreenshotsActivity : Activity() {

    private companion object {
        const val REQ_STORAGE = 4411
    }

    private val ui = Handler(Looper.getMainLooper())
    private val decoder = Executors.newFixedThreadPool(2)
    private val thumbs = object : LruCache<String, Bitmap>(
        (Runtime.getRuntime().maxMemory() / 8L).toInt().coerceAtLeast(4 * 1024 * 1024)
    ) {
        override fun sizeOf(key: String, value: Bitmap): Int = value.byteCount
    }

    private var entries: List<ScreenshotStore.Entry> = emptyList()
    private lateinit var list: ListView
    private lateinit var empty: TextView
    private lateinit var notice: TextView
    private lateinit var optionsCard: View
    private lateinit var killButton: Button
    private var killSwitch: android.widget.Switch? = null
    private var pendingDownload: ScreenshotStore.Entry? = null
    private var destroyed = false

    private val adapter = object : BaseAdapter() {
        override fun getCount(): Int = entries.size
        override fun getItem(position: Int): Any = entries[position]
        override fun getItemId(position: Int): Long = entries[position].takenAtMs

        override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
            val row = (convertView as? Row) ?: Row(this@ScreenshotsActivity)
            row.bind(entries[position])
            return row
        }
    }

    private inner class Row(context: Context) : LinearLayout(context) {
        private val image = ImageView(context)
        private val timer = TextView(context)
        private val taken = TextView(context)
        private val download = Button(context)
        private val delete = Button(context)
        var boundPath: String = ""

        init {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(8), dp(8), dp(8), dp(8))
            background = GradientDrawable().apply {
                setColor(0xFF161821.toInt())
                cornerRadius = dp(12).toFloat()
            }
            layoutParams = AbsListViewParams()

            image.scaleType = ImageView.ScaleType.FIT_CENTER
            image.setBackgroundColor(0xFF0D0E14.toInt())
            addView(image, LayoutParams(LayoutParams.MATCH_PARENT, pictureHeight()))

            timer.textSize = 15f
            timer.setTypeface(null, Typeface.BOLD)
            timer.setPadding(0, dp(10), 0, 0)
            addView(timer)

            taken.textSize = 12f
            taken.setTextColor(0xFF9AA0B4.toInt())
            addView(taken)

            val buttons = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                setPadding(0, dp(8), 0, 0)
            }
            download.text = "Download"
            download.textSize = 13f
            delete.text = "Delete"
            delete.textSize = 13f
            buttons.addView(
                download, LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f)
                    .apply { rightMargin = dp(6) }
            )
            buttons.addView(
                delete, LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f)
                    .apply { leftMargin = dp(6) }
            )
            addView(buttons)
        }

        fun bind(entry: ScreenshotStore.Entry) {
            boundPath = entry.file.absolutePath
            timer.text = "Deletes in " + formatRemaining(entry.remainingMs())
            timer.setTextColor(
                if (entry.remainingMs() < 6L * 60L * 60L * 1000L) 0xFFF1948A.toInt()
                else 0xFF58D68D.toInt()
            )
            taken.text = "Taken " + java.text.DateFormat.getDateTimeInstance(
                java.text.DateFormat.MEDIUM, java.text.DateFormat.SHORT
            ).format(java.util.Date(entry.takenAtMs))

            download.setOnClickListener { downloadToPhone(entry) }
            delete.setOnClickListener { confirmDelete(entry) }
            image.setOnClickListener { showFull(entry) }

            val cached = thumbs.get(boundPath)
            if (cached != null) {
                image.setImageBitmap(cached)
            } else {
                image.setImageDrawable(null)
                val path = boundPath
                decoder.execute {
                    val bmp = decodeSampled(File(path), 720) ?: return@execute
                    thumbs.put(path, bmp)
                    ui.post {
                        if (!destroyed && boundPath == path) image.setImageBitmap(bmp)
                    }
                }
            }
        }
    }

    /** Tall enough to show the whole picture (landscape shape) without cropping, but never taller than the screen. */
    private fun pictureHeight(): Int {
        val m = resources.displayMetrics
        val long = maxOf(m.widthPixels, m.heightPixels)
        val short = minOf(m.widthPixels, m.heightPixels)
        val byWidth = ((m.widthPixels - dp(48)) * short.toFloat() / long.toFloat()).toInt()
        val byScreen = (m.heightPixels * 0.62f).toInt()
        return minOf(byWidth, byScreen).coerceAtLeast(dp(140))
    }

    private fun AbsListViewParams(): android.widget.AbsListView.LayoutParams =
        android.widget.AbsListView.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
        )

    private val ticker = object : Runnable {
        override fun run() {
            if (destroyed) return
            refresh(true)
            ui.postDelayed(this, 1000L)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(0xFF0D0E14.toInt())
        }

        val top = FrameLayout(this).apply {
            setBackgroundColor(0xFF161821.toInt())
            setPadding(dp(16), dp(8), dp(8), dp(8))
        }
        val title = TextView(this).apply {
            text = "Screenshots"
            setTextColor(Color.WHITE)
            textSize = 18f
            setTypeface(null, Typeface.BOLD)
        }
        top.addView(
            title,
            FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT
            ).apply { gravity = Gravity.CENTER_VERTICAL or Gravity.START }
        )
        val close = TextView(this).apply {
            text = "\u2715"
            setTextColor(Color.WHITE)
            textSize = 20f
            gravity = Gravity.CENTER
            setOnClickListener { finish() }
        }
        top.addView(
            close, FrameLayout.LayoutParams(dp(40), dp(40)).apply {
                gravity = Gravity.CENTER_VERTICAL or Gravity.END
            }
        )
        // Small "Options" button: the kill-screenshot options stay hidden until tapped.
        val optionsBtn = TextView(this).apply {
            text = "\u2699 Options"
            setTextColor(0xFFB8BED4.toInt())
            textSize = 13f
            gravity = Gravity.CENTER
            setPadding(dp(10), 0, dp(10), 0)
            setOnClickListener {
                optionsCard.visibility =
                    if (optionsCard.visibility == View.VISIBLE) View.GONE else View.VISIBLE
            }
        }
        top.addView(
            optionsBtn, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, dp(40)
            ).apply {
                gravity = Gravity.CENTER_VERTICAL or Gravity.END
                rightMargin = dp(44)
            }
        )
        root.addView(top)

        notice = TextView(this).apply {
            setTextColor(0xFFF7DC6F.toInt())
            textSize = 11f
            setBackgroundColor(0xFF2B2A1A.toInt())
            setPadding(dp(16), dp(4), dp(16), dp(4))
            maxLines = 1
            ellipsize = android.text.TextUtils.TruncateAt.END
        }
        root.addView(notice)

        // Big ON/OFF button for "screenshot on kill" (same setting as the Options switch).
        killButton = Button(this).apply {
            isAllCaps = false
            textSize = 15f
            setTextColor(Color.WHITE)
            setTypeface(null, Typeface.BOLD)
            setOnClickListener {
                val turnOn = !ScreenshotSettings.enabled(this@ScreenshotsActivity)
                val sw = killSwitch
                if (sw != null) sw.isChecked = turnOn  // its listener saves the setting
                else {
                    ScreenshotSettings.setEnabled(this@ScreenshotsActivity, turnOn)
                    styleKillButton()
                }
            }
        }
        root.addView(
            killButton,
            LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).apply { setMargins(dp(12), dp(8), dp(12), dp(4)) }
        )
        styleKillButton()

        optionsCard = buildOptionsCard().apply { visibility = View.GONE }
        root.addView(optionsCard)

        val body = FrameLayout(this)
        list = ListView(this).apply {
            divider = null
            dividerHeight = dp(10)
            setPadding(dp(12), dp(4), dp(12), dp(12))
            clipToPadding = false
            selector = android.graphics.drawable.ColorDrawable(Color.TRANSPARENT)
            adapter = this@ScreenshotsActivity.adapter
        }
        body.addView(
            list,
            FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            )
        )
        empty = TextView(this).apply {
            text = "No screenshots yet.\nTurn on \"Screenshot on kill\" with the button at the top " +
                "and get a kill - the picture will appear here."
            setTextColor(0xFF9AA0B4.toInt())
            textSize = 15f
            gravity = Gravity.CENTER
            setPadding(dp(32), dp(32), dp(32), dp(32))
        }
        body.addView(
            empty,
            FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            )
        )
        root.addView(
            body, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f
            )
        )
        setContentView(root)
    }

    private fun styleKillButton() {
        val on = ScreenshotSettings.enabled(this)
        killButton.text = if (on) "Screenshot on kill: ON  (tap to turn off)"
        else "Screenshot on kill: OFF  (tap to turn on)"
        killButton.background = GradientDrawable().apply {
            setColor(if (on) 0xFF1F8F55.toInt() else 0xFF8C3A3A.toInt())
            cornerRadius = dp(12).toFloat()
        }
    }

    override fun onResume() {
        super.onResume()
        styleKillButton()
        refresh(true)
        ui.removeCallbacks(ticker)
        ui.postDelayed(ticker, 1000L)
    }

    override fun onPause() {
        ui.removeCallbacks(ticker)
        super.onPause()
    }

    override fun onDestroy() {
        destroyed = true
        ui.removeCallbacksAndMessages(null)
        decoder.shutdownNow()
        super.onDestroy()
    }

    private fun refresh(notify: Boolean) {
        entries = ScreenshotStore.purgeExpired(this)
        notice.text = "Each screenshot is deleted 48 hours after it is taken" +
            (if (entries.isEmpty()) "" else "  \u2022  ${entries.size} stored")
        empty.visibility = if (entries.isEmpty()) View.VISIBLE else View.GONE
        if (notify) adapter.notifyDataSetChanged()
    }


    private fun buildOptionsCard(): View {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(0xFF161821.toInt())
            setPadding(dp(16), dp(10), dp(16), dp(10))
        }

        val toggle = android.widget.Switch(this).apply {
            text = "Take screenshot on kill"
            setTextColor(Color.WHITE)
            textSize = 15f
            isChecked = ScreenshotSettings.enabled(this@ScreenshotsActivity)
        }
        card.addView(toggle)
        killSwitch = toggle

        val group = android.widget.RadioGroup(this).apply {
            orientation = LinearLayout.VERTICAL
        }
        fun option(label: String) = android.widget.RadioButton(this).apply {
            id = View.generateViewId()
            text = label
            setTextColor(Color.WHITE)
            textSize = 14f
        }
        val fastNormal = option("Fast screenshot: take normal  (HUD hidden)")
        val fastHud = option("Fast screenshot: take with HUD  (stats, leaderboard, minimap)")
        val freezeNormal = option("Freeze the snake: take normal  (HUD hidden)")
        val freezeHud = option("Freeze the snake: take with HUD  (stats, leaderboard, minimap)")
        val options = listOf(fastNormal, fastHud, freezeNormal, freezeHud)
        options.forEach { group.addView(it) }
        card.addView(group)

        val hint = TextView(this).apply {
            text = "The on-screen buttons (joystick, boost, zoom bar, key buttons) are always " +
                "hidden in the picture; the arrow stays. The HUD is hidden or shown just for " +
                "the shot, so the screen may blink for a moment after a kill. Fast screenshot " +
                "is taken right away and the victim fades out as usual. Freeze the snake " +
                "keeps the victim on screen until the picture is taken. Kills in the " +
                "first 5 seconds after joining are ignored."
            setTextColor(0xFF9AA0B4.toInt())
            textSize = 11f
        }
        card.addView(hint)

        fun applyEnabledState(on: Boolean) {
            options.forEach {
                it.isEnabled = on
                it.alpha = if (on) 1f else 0.45f
            }
        }

        val hudStyle = ScreenshotSettings.style(this) == ScreenshotSettings.STYLE_HUD
        when {
            ScreenshotSettings.freeze(this) && hudStyle -> freezeHud.isChecked = true
            ScreenshotSettings.freeze(this) -> freezeNormal.isChecked = true
            hudStyle -> fastHud.isChecked = true
            else -> fastNormal.isChecked = true
        }
        applyEnabledState(toggle.isChecked)

        toggle.setOnCheckedChangeListener { _, checked ->
            ScreenshotSettings.setEnabled(this, checked)
            applyEnabledState(checked)
            styleKillButton()
        }
        group.setOnCheckedChangeListener { _, checkedId ->
            val hudPicked = checkedId == fastHud.id || checkedId == freezeHud.id
            val freezePicked = checkedId == freezeNormal.id || checkedId == freezeHud.id
            ScreenshotSettings.setStyle(
                this,
                if (hudPicked) ScreenshotSettings.STYLE_HUD else ScreenshotSettings.STYLE_NORMAL
            )
            ScreenshotSettings.setFreeze(this, freezePicked)
        }
        return card
    }

    private fun downloadToPhone(entry: ScreenshotStore.Entry) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q &&
            checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) !=
            PackageManager.PERMISSION_GRANTED
        ) {
            pendingDownload = entry
            requestPermissions(arrayOf(Manifest.permission.WRITE_EXTERNAL_STORAGE), REQ_STORAGE)
            return
        }
        val ok = ScreenshotStore.exportToGallery(this, entry)
        Toast.makeText(
            this,
            if (ok) "Saved to your phone: Pictures/Vlither/Kills" else "Could not save the picture",
            Toast.LENGTH_SHORT
        ).show()
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode != REQ_STORAGE) return
        val entry = pendingDownload
        pendingDownload = null
        if (entry != null && grantResults.isNotEmpty() &&
            grantResults[0] == PackageManager.PERMISSION_GRANTED
        ) {
            downloadToPhone(entry)
        } else {
            Toast.makeText(this, "Storage permission is needed to download", Toast.LENGTH_SHORT)
                .show()
        }
    }

    private fun confirmDelete(entry: ScreenshotStore.Entry) {
        AlertDialog.Builder(this)
            .setTitle("Delete screenshot?")
            .setMessage("This picture will be removed from the store.")
            .setPositiveButton("Delete") { _, _ ->
                ScreenshotStore.delete(entry)
                thumbs.remove(entry.file.absolutePath)
                refresh(true)
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun showFull(entry: ScreenshotStore.Entry) {
        val view = ImageView(this).apply {
            setBackgroundColor(Color.BLACK)
            scaleType = ImageView.ScaleType.FIT_CENTER
        }
        val dialog = AlertDialog.Builder(this, android.R.style.Theme_Black_NoTitleBar_Fullscreen)
            .setView(view)
            .create()
        view.setOnClickListener { dialog.dismiss() }
        dialog.show()
        decoder.execute {
            val bmp = decodeSampled(entry.file, 2048)
            ui.post { if (!destroyed && bmp != null) view.setImageBitmap(bmp) }
        }
    }

    private fun decodeSampled(file: File, maxEdge: Int): Bitmap? {
        return try {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(file.absolutePath, bounds)
            var sample = 1
            while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= maxEdge) sample *= 2
            BitmapFactory.decodeFile(
                file.absolutePath, BitmapFactory.Options().apply { inSampleSize = sample }
            )
        } catch (e: Exception) {
            null
        }
    }

    private fun formatRemaining(ms: Long): String {
        val total = (ms / 1000L).coerceAtLeast(0L)
        val h = total / 3600L
        val m = (total % 3600L) / 60L
        val s = total % 60L
        return String.format("%dh %02dm %02ds", h, m, s)
    }

    private fun dp(value: Int): Int = TypedValue.applyDimension(
        TypedValue.COMPLEX_UNIT_DIP, value.toFloat(), resources.displayMetrics
    ).toInt()
}
