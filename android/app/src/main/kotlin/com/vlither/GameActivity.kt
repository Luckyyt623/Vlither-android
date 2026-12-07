package com.vlither

import android.animation.Animator
import android.animation.AnimatorListenerAdapter
import android.animation.ObjectAnimator
import android.animation.ValueAnimator
import android.Manifest
import android.app.Activity
import android.app.AlarmManager
import android.app.NativeActivity
import android.app.NotificationManager
import android.app.NotificationChannel
import android.app.Notification
import android.app.PendingIntent
import android.content.ClipData
import android.content.ClipboardManager
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.ActivityInfo
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.BitmapFactory
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Movie
import android.graphics.Typeface
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.os.Process
import android.os.SystemClock
import android.provider.MediaStore
import android.util.Log
import android.util.TypedValue
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager
import android.text.InputType
import android.view.Display
import android.view.animation.AccelerateDecelerateInterpolator
import android.view.animation.LinearInterpolator
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import java.io.BufferedOutputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.HashMap
import java.util.Date
import java.util.Locale
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

class GameActivity : NativeActivity() {

    companion object {
        private const val TAG = "VlitherGame"

        private const val EVENT_NOTIFICATION_PERMISSION_REQUEST = 4402
        private const val CUSTOM_ARROW_REQUEST = 4403
        private const val SETTINGS_BACKUP_CREATE_REQUEST = 4404
        private const val SETTINGS_BACKUP_OPEN_REQUEST = 4405
        private const val CUSTOM_BACKGROUND_REQUEST = 4406
        private const val PROFILE_IMAGE_REQUEST = 4407
        private const val LOCAL_TAG_REQUEST = 4408
        private const val LOCAL_TAGS_DIR_NAME = "local_tags"
        private const val PROFILE_IMAGE_FILE_NAME = "profile_image"
        private const val PROFILE_IMAGE_SIZE = 256
        private const val SETTINGS_FILE_NAME = "user.dat"
        private const val CUSTOM_ARROW_FILE_NAME = "custom_arrow_image"
        private const val CUSTOM_BACKGROUND_FILE_NAME = "custom_background_image"
        private const val CUSTOM_BACKGROUND_GIF_DIR_NAME = "custom_background_gif"
        private const val CUSTOM_BACKGROUND_GIF_MANIFEST_NAME = "manifest.txt"
        private const val CUSTOM_BACKGROUND_GIF_MAX_FRAMES = 24
        private const val CUSTOM_BACKGROUND_GIF_MIN_FRAME_MS = 80
        private const val CUSTOM_BACKGROUND_GIF_MAX_DIMENSION = 480
        private const val BACKUP_MANIFEST_ENTRY = "manifest.txt"
        private const val BACKUP_SETTINGS_ENTRY = "user.dat"
        private const val BACKUP_ARROW_ENTRY = "custom_arrow_image"
        private const val BACKUP_MANIFEST = "VLITHER_BACKUP_V1\n"
        private const val MIN_BACKUP_BYTES = 64
        private const val MAX_SETTINGS_BACKUP_BYTES = 1024 * 1024
        private const val MAX_ARROW_BACKUP_BYTES = 12 * 1024 * 1024
        private const val EVENT_ALARM_ACTION = "com.vlither.EVENT_START"
        private val eventNotificationPermissionRequestPending = AtomicBoolean(false)

        private data class PendingEventNotification(
            val id: String,
            val name: String,
            val serverIp: String,
            val startAtMs: Long
        )

        private val pendingEventNotifications =
            ConcurrentHashMap<String, PendingEventNotification>()

        private var overlayRef: FrameLayout? = null
        private var scanAnimator: ObjectAnimator? = null

        private const val IME_EVENT_TEXT: Byte = 1
        private const val IME_EVENT_KEY: Byte = 2
        private const val IME_EVENT_COMPOSITION: Byte = 3
        private const val MAX_IME_EVENTS = 512
        private const val MAX_IME_TEXT_BYTES = 65536
        private val imeEvents = ConcurrentLinkedQueue<ByteArray>()
        private val imeEventCount = AtomicInteger(0)

        private fun enqueueImePacket(packet: ByteArray) {
            synchronized(imeEvents) {
                while (imeEventCount.get() >= MAX_IME_EVENTS) {
                    if (imeEvents.poll() == null) break
                    imeEventCount.decrementAndGet()
                }
                imeEvents.offer(packet)
                imeEventCount.incrementAndGet()
            }
        }

        private fun safeUtf8Length(utf8: ByteArray): Int {
            if (utf8.size <= MAX_IME_TEXT_BYTES) return utf8.size
            var length = MAX_IME_TEXT_BYTES
            while (length > 0 && (utf8[length].toInt() and 0xC0) == 0x80) {
                length--
            }
            return length
        }

        private fun enqueueImeText(text: String) {
            if (text.isEmpty()) return
            val utf8 = text.toByteArray(Charsets.UTF_8)
            val length = safeUtf8Length(utf8)
            val packet = ByteArray(length + 1)
            packet[0] = IME_EVENT_TEXT
            utf8.copyInto(packet, destinationOffset = 1, endIndex = length)
            enqueueImePacket(packet)
        }

        private fun putIntLe(packet: ByteArray, offset: Int, value: Int) {
            packet[offset] = value.toByte()
            packet[offset + 1] = (value ushr 8).toByte()
            packet[offset + 2] = (value ushr 16).toByte()
            packet[offset + 3] = (value ushr 24).toByte()
        }

        private fun bitmapToRgbaPacket(srcBitmap: android.graphics.Bitmap): ByteArray? {
            var bitmap = srcBitmap
            var width = bitmap.width
            var height = bitmap.height
            if (width <= 0 || height <= 0) {
                bitmap.recycle()
                return null
            }
            val maxDim = 8192
            if (width > maxDim || height > maxDim) {
                val scale = minOf(maxDim.toFloat() / width.toFloat(),
                    maxDim.toFloat() / height.toFloat())
                val nw = maxOf(1, (width * scale).toInt())
                val nh = maxOf(1, (height * scale).toInt())
                val scaled = android.graphics.Bitmap.createScaledBitmap(bitmap, nw, nh, true)
                if (scaled !== bitmap) bitmap.recycle()
                bitmap = scaled
                width = bitmap.width
                height = bitmap.height
            }
            val count = width * height
            val argb = IntArray(count)
            bitmap.getPixels(argb, 0, width, 0, 0, width, height)
            bitmap.recycle()

            val packet = ByteArray(8 + count * 4)
            putIntLe(packet, 0, width)
            putIntLe(packet, 4, height)
            var out = 8
            for (pixel in argb) {
                packet[out++] = (pixel ushr 16).toByte()
                packet[out++] = (pixel ushr 8).toByte()
                packet[out++] = pixel.toByte()
                packet[out++] = (pixel ushr 24).toByte()
            }
            return packet
        }

        @JvmStatic
        fun decodeAssetRgba(activity: Activity, pathUtf8: ByteArray): ByteArray? {
            val path = pathUtf8.toString(Charsets.UTF_8).removePrefix("app/res/")
            return try {
                activity.assets.open(path).use { input ->
                    val bitmap = BitmapFactory.decodeStream(input) ?: return null
                    bitmapToRgbaPacket(bitmap)
                }
            } catch (e: Exception) {
                Log.e(TAG, "Could not decode asset $path", e)
                null
            }
        }

        @JvmStatic
        fun decodeImageRgba(activity: Activity, encoded: ByteArray): ByteArray? {
            return try {
                val bitmap = try {
                    BitmapFactory.decodeByteArray(encoded, 0, encoded.size)
                } catch (_: OutOfMemoryError) {
                    val opts = BitmapFactory.Options().apply { inSampleSize = 2 }
                    BitmapFactory.decodeByteArray(encoded, 0, encoded.size, opts)
                } ?: return null
                bitmapToRgbaPacket(bitmap)
            } catch (e: Throwable) {
                Log.e(TAG, "Could not decode image", e)
                null
            }
        }

        private const val DISPLAY_PREFS_NAME = "vlither_display_prefs"
        private const val PREF_ORIENTATION_MODE = "orientation_mode"

        private fun requestedOrientationFor(mode: Int): Int = when (mode) {
            2 -> ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
            else -> ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        }

        @JvmStatic
        fun readOrientationMode(context: Context): Int {
            val mode = context.getSharedPreferences(DISPLAY_PREFS_NAME, Context.MODE_PRIVATE)
                .getInt(PREF_ORIENTATION_MODE, 1)
            return if (mode == 2) 2 else 1
        }

        @JvmStatic
        fun applySavedOrientation(activity: Activity) {
            try {
                activity.requestedOrientation =
                    requestedOrientationFor(readOrientationMode(activity))
            } catch (e: Exception) {
                Log.e(TAG, "applySavedOrientation failed", e)
            }
        }

        @JvmStatic
        fun getScreenOrientationMode(activity: Activity): Int =
            readOrientationMode(activity)

        @JvmStatic
        fun setScreenOrientationMode(activity: Activity, mode: Int): Boolean {
            val safeMode = if (mode == 2) 2 else 1
            return try {
                activity.getSharedPreferences(DISPLAY_PREFS_NAME, Context.MODE_PRIVATE)
                    .edit().putInt(PREF_ORIENTATION_MODE, safeMode).apply()
                activity.runOnUiThread {
                    activity.requestedOrientation = requestedOrientationFor(safeMode)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not change screen orientation", e)
                false
            }
        }

        @JvmStatic
        fun requestCustomArrow(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "image/*"
                    }
                    activity.startActivityForResult(intent, CUSTOM_ARROW_REQUEST)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open custom-arrow picker", e)
                false
            }
        }

        @JvmStatic
        fun openTagsStore(activity: Activity, url: String): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(activity, TagsStoreActivity::class.java).apply {
                        putExtra(TagsStoreActivity.EXTRA_URL, url)
                    }
                    activity.startActivity(intent)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open Tags Store", e)
                false
            }
        }

        @JvmStatic
        fun requestProfileImage(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "image/*"
                    }
                    activity.startActivityForResult(intent, PROFILE_IMAGE_REQUEST)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open profile-image picker", e)
                false
            }
        }

        @JvmStatic
        fun requestCustomBackground(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "image/*"
                    }
                    activity.startActivityForResult(intent, CUSTOM_BACKGROUND_REQUEST)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open custom-background picker", e)
                false
            }
        }

        @JvmStatic
        fun requestLocalTagImage(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "image/*"
                    }
                    activity.startActivityForResult(intent, LOCAL_TAG_REQUEST)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open local-tag picker", e)
                false
            }
        }

        @JvmStatic
        fun requestSettingsBackup(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q &&
                        activity is GameActivity) {
                        activity.exportSettingsBackupToDownloads()
                    } else {
                        val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US)
                            .format(Date())
                        val intent = Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
                            addCategory(Intent.CATEGORY_OPENABLE)
                            type = "application/octet-stream"
                            putExtra(Intent.EXTRA_TITLE,
                                "Vlither-backup-$stamp.vlitherbackup")
                        }
                        activity.startActivityForResult(
                            intent, SETTINGS_BACKUP_CREATE_REQUEST)
                    }
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open settings-backup destination", e)
                false
            }
        }

        @JvmStatic
        fun saveLogUtf8(activity: Activity, utf8: ByteArray): Boolean {
            return try {
                Thread({
                    var destination: android.net.Uri? = null
                    try {
                        val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US)
                            .format(Date())
                        val fileName = "Vlither-server-join-logs-$stamp.txt"
                        val where: String
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                            val values = ContentValues().apply {
                                put(MediaStore.MediaColumns.DISPLAY_NAME, fileName)
                                put(MediaStore.MediaColumns.MIME_TYPE, "text/plain")
                                put(MediaStore.MediaColumns.RELATIVE_PATH,
                                    "${Environment.DIRECTORY_DOWNLOADS}/Vlither")
                                put(MediaStore.MediaColumns.IS_PENDING, 1)
                            }
                            val uri = activity.contentResolver.insert(
                                MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
                                ?: throw IllegalStateException("Could not create Downloads file")
                            destination = uri
                            activity.contentResolver.openOutputStream(uri, "wt")?.use {
                                it.write(utf8)
                            } ?: throw IllegalStateException("Could not open Downloads file")
                            values.clear()
                            values.put(MediaStore.MediaColumns.IS_PENDING, 0)
                            activity.contentResolver.update(uri, values, null, null)
                            where = "Downloads/Vlither"
                        } else {
                            val dir = File(activity.getExternalFilesDir(null), "Vlither")
                            if (!dir.exists()) dir.mkdirs()
                            File(dir, fileName).writeBytes(utf8)
                            where = dir.absolutePath
                        }
                        activity.runOnUiThread {
                            Toast.makeText(activity,
                                "Logs saved in $where\n$fileName",
                                Toast.LENGTH_LONG).show()
                        }
                    } catch (e: Exception) {
                        destination?.let {
                            try { activity.contentResolver.delete(it, null, null) }
                            catch (_: Exception) { }
                        }
                        Log.e(TAG, "Could not save server-join logs", e)
                        activity.runOnUiThread {
                            Toast.makeText(activity,
                                "Saving logs failed: ${e.message ?: "storage error"}",
                                Toast.LENGTH_LONG).show()
                        }
                    }
                }, "VlitherSaveLogs").start()
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not start log save", e)
                false
            }
        }

        @JvmStatic
        fun requestSettingsRestore(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "application/octet-stream"
                    }
                    activity.startActivityForResult(
                        intent, SETTINGS_BACKUP_OPEN_REQUEST)
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open settings-backup picker", e)
                false
            }
        }

        private fun enqueueImeKey(keyCode: Int, action: Int, metaState: Int) {
            val packet = ByteArray(13)
            packet[0] = IME_EVENT_KEY
            putIntLe(packet, 1, keyCode)
            putIntLe(packet, 5, action)
            putIntLe(packet, 9, metaState)
            enqueueImePacket(packet)
        }

        private fun enqueueImeComposition(replaceCodePoints: Int, text: String) {
            val utf8 = text.toByteArray(Charsets.UTF_8)
            val length = safeUtf8Length(utf8)
            val packet = ByteArray(length + 5)
            packet[0] = IME_EVENT_COMPOSITION
            putIntLe(packet, 1, replaceCodePoints.coerceIn(0, 4096))
            utf8.copyInto(packet, destinationOffset = 5, endIndex = length)
            enqueueImePacket(packet)
        }

        @JvmStatic
        fun pollImeEvent(activity: Activity): ByteArray? {
            if (activity !is GameActivity) return null
            synchronized(imeEvents) {
                val packet = imeEvents.poll() ?: return null
                imeEventCount.decrementAndGet()
                return packet
            }
        }

        @JvmStatic
        fun clearImeEvents(activity: Activity) {
            if (activity !is GameActivity) return
            synchronized(imeEvents) {
                imeEvents.clear()
                imeEventCount.set(0)
            }
        }

        @JvmStatic
        fun enqueueClipboardPaste(activity: Activity): Boolean {
            if (activity !is GameActivity) return false
            activity.runOnUiThread {
                val text = getClipboardText(activity)
                if (text.isNotEmpty()) enqueueImeText(text)
            }
            return true
        }

        @JvmStatic
        fun getClipboardText(activity: Activity): String {
            return try {
                val clipboard = activity.getSystemService(Context.CLIPBOARD_SERVICE)
                    as? ClipboardManager ?: return ""
                val clip = clipboard.primaryClip ?: return ""
                if (clip.itemCount <= 0) return ""
                clip.getItemAt(0).coerceToText(activity)?.toString() ?: ""
            } catch (e: Exception) {
                Log.e(TAG, "getClipboardText error: ${e.message}")
                ""
            }
        }

        @JvmStatic
        fun setClipboardText(activity: Activity, text: String) {
            try {
                val clipboard = activity.getSystemService(Context.CLIPBOARD_SERVICE)
                    as? ClipboardManager ?: return
                clipboard.setPrimaryClip(ClipData.newPlainText("Vlither text", text))
            } catch (e: Exception) {
                Log.e(TAG, "setClipboardText error: ${e.message}")
            }
        }

        @JvmStatic
        fun getClipboardUtf8(activity: Activity): ByteArray =
            getClipboardText(activity).toByteArray(Charsets.UTF_8)

        @JvmStatic
        fun setClipboardUtf8(activity: Activity, utf8: ByteArray) {
            setClipboardText(activity, utf8.toString(Charsets.UTF_8))
        }

        @JvmStatic
        fun setTextInputActive(activity: Activity, active: Boolean) {
            (activity as? GameActivity)?.setTextInputActiveOnUi(active)
        }

        @JvmStatic
        fun syncGameplayCapture(
            activity: Activity,
            recordingEnabled: Boolean,
            screenshotsEnabled: Boolean,
            sessionActive: Boolean
        ) {
            val game = activity as? GameActivity ?: return
            game.runOnUiThread {
                GameplayCaptureController.sync(
                    game, recordingEnabled, screenshotsEnabled, sessionActive
                )
            }
        }

        @JvmStatic
        fun openAudioSettings(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    activity.startActivity(Intent(activity, AudioSettingsActivity::class.java))
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open Sound/Song management", e)
                false
            }
        }

        @JvmStatic
        fun openScreenshots(activity: Activity): Boolean {
            return try {
                activity.runOnUiThread {
                    activity.startActivity(Intent(activity, ScreenshotsActivity::class.java))
                }
                true
            } catch (e: Exception) {
                Log.e(TAG, "Could not open Screenshots", e)
                false
            }
        }

        @JvmStatic
        fun onAudioEvent(activity: Activity, event: Int, arg: Int) {
            GameAudio.event(activity.applicationContext, event, arg)
        }

        @JvmStatic
        fun onConfirmedKill(activity: Activity, deathAgoMs: Int): Int {
            val game = activity as? GameActivity ?: return 0
            return GameplayCaptureController.onConfirmedKill(game, deathAgoMs)
        }

        /** Same switch as "Take screenshot on kill" on the Screenshots page. */
        @JvmStatic
        fun isKillScreenshotEnabled(activity: Activity): Boolean =
            ScreenshotSettings.enabled(activity)

        @JvmStatic
        fun setKillScreenshotEnabled(activity: Activity, enabled: Boolean) {
            ScreenshotSettings.setEnabled(activity, enabled)
        }

        private fun eventRequestCode(eventId: String): Int =
            eventId.hashCode() and 0x7fffffff

        private fun eventAlarmIntent(
            activity: Activity,
            event: PendingEventNotification
        ): PendingIntent {
            val intent = Intent(activity, EventNotificationReceiver::class.java).apply {
                action = EVENT_ALARM_ACTION
                putExtra(EventNotificationReceiver.EXTRA_EVENT_ID, event.id)
                putExtra(EventNotificationReceiver.EXTRA_EVENT_NAME, event.name)
                putExtra(EventNotificationReceiver.EXTRA_SERVER_IP, event.serverIp)
            }
            return PendingIntent.getBroadcast(
                activity,
                eventRequestCode(event.id),
                intent,
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
            )
        }

        private fun scheduleEventAlarm(
            activity: Activity,
            event: PendingEventNotification
        ): Boolean {
            if (event.startAtMs <= System.currentTimeMillis()) return false
            return try {
                val manager = activity.getSystemService(Context.ALARM_SERVICE)
                    as? AlarmManager ?: return false
                val pendingIntent = eventAlarmIntent(activity, event)
                when {
                    Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
                        manager.canScheduleExactAlarms() ->
                        manager.setExactAndAllowWhileIdle(
                            AlarmManager.RTC_WAKEUP, event.startAtMs, pendingIntent
                        )
                    Build.VERSION.SDK_INT >= Build.VERSION_CODES.M ->
                        manager.setAndAllowWhileIdle(
                            AlarmManager.RTC_WAKEUP, event.startAtMs, pendingIntent
                        )
                    else -> manager.setExact(
                        AlarmManager.RTC_WAKEUP, event.startAtMs, pendingIntent
                    )
                }
                Log.i(TAG, "Event reminder scheduled: ${event.id} at ${event.startAtMs}")
                true
            } catch (e: Exception) {
                Log.w(TAG, "Could not schedule event reminder: ${e.message}")
                false
            }
        }

        @JvmStatic
        fun scheduleEventNotification(
            activity: Activity,
            eventIdUtf8: ByteArray,
            eventNameUtf8: ByteArray,
            serverIpUtf8: ByteArray,
            startAtMs: Long
        ): Int {
            val game = activity as? GameActivity ?: return 0
            val event = PendingEventNotification(
                eventIdUtf8.toString(Charsets.UTF_8),
                eventNameUtf8.toString(Charsets.UTF_8),
                serverIpUtf8.toString(Charsets.UTF_8),
                startAtMs
            )
            if (event.id.isBlank() || event.startAtMs <= System.currentTimeMillis()) return 0
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                game.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) !=
                PackageManager.PERMISSION_GRANTED) {
                pendingEventNotifications[event.id] = event
                if (eventNotificationPermissionRequestPending.compareAndSet(false, true)) {
                    game.runOnUiThread {
                        try {
                            game.requestPermissions(
                                arrayOf(Manifest.permission.POST_NOTIFICATIONS),
                                EVENT_NOTIFICATION_PERMISSION_REQUEST
                            )
                        } catch (e: Exception) {
                            eventNotificationPermissionRequestPending.set(false)
                            Log.w(TAG, "Could not request notification permission: ${e.message}")
                        }
                    }
                }
                return 0
            }
            pendingEventNotifications.remove(event.id)
            return if (scheduleEventAlarm(game, event)) 1 else 0
        }

        @JvmStatic
        fun cancelEventNotification(activity: Activity, eventIdUtf8: ByteArray) {
            val eventId = eventIdUtf8.toString(Charsets.UTF_8)
            if (eventId.isBlank()) return
            pendingEventNotifications.remove(eventId)
            try {
                val placeholder = PendingEventNotification(eventId, "", "", Long.MAX_VALUE)
                val manager = activity.getSystemService(Context.ALARM_SERVICE) as? AlarmManager
                manager?.cancel(eventAlarmIntent(activity, placeholder))
                val notifications = activity.getSystemService(Context.NOTIFICATION_SERVICE)
                    as? android.app.NotificationManager
                notifications?.cancel(eventRequestCode(eventId))
            } catch (e: Exception) {
                Log.w(TAG, "Could not cancel event reminder: ${e.message}")
            }
        }

        @JvmStatic
        fun showLocalNotification(activity: Activity, titleUtf8: ByteArray, bodyUtf8: ByteArray) {
            val title = String(titleUtf8, Charsets.UTF_8)
            val body = String(bodyUtf8, Charsets.UTF_8)
            val nm = activity.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
            val channelId = "vlither_reviews"
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                nm.createNotificationChannel(
                    NotificationChannel(
                        channelId,
                        "Vlither reviews",
                        NotificationManager.IMPORTANCE_DEFAULT
                    ).apply {
                        description = "Replies from the developer on your review"
                    }
                )
            }
            val notification = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                Notification.Builder(activity, channelId)
            } else {
                @Suppress("DEPRECATION")
                Notification.Builder(activity)
            }
                .setSmallIcon(android.R.drawable.ic_dialog_info)
                .setContentTitle(title)
                .setContentText(body)
                .setStyle(Notification.BigTextStyle().bigText(body))
                .setAutoCancel(true)
                .build()
            nm.notify(("review-" + title).hashCode() and 0x7fffffff, notification)
        }

        @JvmStatic
        fun notifyGameReady(activity: Activity) {
            activity.runOnUiThread {
                val overlay = overlayRef ?: return@runOnUiThread
                scanAnimator?.cancel()
                overlay.animate()
                    .alpha(0f)
                    .setDuration(600)
                    .setStartDelay(120)
                    .setInterpolator(AccelerateDecelerateInterpolator())
                    .setListener(object : AnimatorListenerAdapter() {
                        override fun onAnimationEnd(animation: Animator) {
                            (overlay.parent as? ViewGroup)?.removeView(overlay)
                            overlayRef  = null
                            scanAnimator = null
                        }
                    })
                    .start()
            }
        }

    }


    private var imeBridgeView: ImeBridgeView? = null
    private var textInputActive = false

    private inner class ImeBridgeView(context: Context) : View(context) {
        private var composingCodePoints = 0

        init {
            // Only focusable while a text field is active. A focusable editor
            // grabs focus when a hardware keyboard takes the window out of
            // touch mode, and then the IME eats letters/space before the game
            // sees them.
            isFocusable = false
            isFocusableInTouchMode = false
            isClickable = false
            alpha = 0.01f
            importantForAutofill = View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS
        }

        override fun onCheckIsTextEditor(): Boolean = textInputActive

        private fun codePointCount(text: CharSequence): Int =
            Character.codePointCount(text, 0, text.length)

        private fun sendText(text: String) {
            enqueueImeText(text)
        }

        private fun sendKey(keyCode: Int, metaState: Int = 0) {
            enqueueImeKey(keyCode, KeyEvent.ACTION_DOWN, metaState)
            enqueueImeKey(keyCode, KeyEvent.ACTION_UP, metaState)
        }

        private fun sendShortcut(keyCode: Int) {
            enqueueImeKey(KeyEvent.KEYCODE_CTRL_LEFT, KeyEvent.ACTION_DOWN, 0)
            enqueueImeKey(keyCode, KeyEvent.ACTION_DOWN, KeyEvent.META_CTRL_ON)
            enqueueImeKey(keyCode, KeyEvent.ACTION_UP, KeyEvent.META_CTRL_ON)
            enqueueImeKey(KeyEvent.KEYCODE_CTRL_LEFT, KeyEvent.ACTION_UP, 0)
        }

        private fun forwardKeyEvent(event: KeyEvent): Boolean {
            if (event.action == KeyEvent.ACTION_MULTIPLE) {
                val chars = event.characters.orEmpty()
                if (chars.isNotEmpty()) sendText(chars)
                return true
            }

            if (event.action == KeyEvent.ACTION_DOWN &&
                !event.isCtrlPressed && !event.isAltPressed && event.isPrintingKey) {
                val codePoint = event.unicodeChar
                if (codePoint > 0) {
                    sendText(String(Character.toChars(codePoint)))
                    return true
                }
            }

            enqueueImeKey(event.keyCode, event.action, event.metaState)
            return true
        }

        fun resetComposition() {
            composingCodePoints = 0
        }

        override fun onCreateInputConnection(outAttrs: EditorInfo): InputConnection {
            outAttrs.inputType = InputType.TYPE_CLASS_TEXT or
                InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI or
                EditorInfo.IME_FLAG_NO_FULLSCREEN
            outAttrs.initialSelStart = 0
            outAttrs.initialSelEnd = 0

            return object : BaseInputConnection(this@ImeBridgeView, false) {
                override fun commitText(text: CharSequence?, newCursorPosition: Int): Boolean {
                    val committed = text?.toString().orEmpty()
                    enqueueImeComposition(composingCodePoints, committed)
                    composingCodePoints = 0
                    return true
                }

                override fun setComposingText(text: CharSequence?, newCursorPosition: Int): Boolean {
                    val composing = text?.toString().orEmpty()
                    enqueueImeComposition(composingCodePoints, composing)
                    composingCodePoints = codePointCount(composing)
                    return true
                }

                override fun finishComposingText(): Boolean {
                    composingCodePoints = 0
                    return true
                }

                override fun deleteSurroundingText(beforeLength: Int, afterLength: Int): Boolean {
                    composingCodePoints = 0
                    repeat(beforeLength.coerceIn(0, 4096)) { sendKey(KeyEvent.KEYCODE_DEL) }
                    repeat(afterLength.coerceIn(0, 4096)) { sendKey(KeyEvent.KEYCODE_FORWARD_DEL) }
                    return true
                }

                override fun deleteSurroundingTextInCodePoints(
                    beforeLength: Int,
                    afterLength: Int
                ): Boolean = deleteSurroundingText(beforeLength, afterLength)

                override fun sendKeyEvent(event: KeyEvent): Boolean =
                    forwardKeyEvent(event)

                override fun performEditorAction(actionCode: Int): Boolean {
                    sendKey(KeyEvent.KEYCODE_ENTER)
                    return true
                }

                override fun performContextMenuAction(id: Int): Boolean {
                    return when (id) {
                        android.R.id.paste, android.R.id.pasteAsPlainText -> {
                            val text = getClipboardText(this@GameActivity)
                            sendText(text)
                            true
                        }
                        android.R.id.selectAll -> {
                            sendShortcut(KeyEvent.KEYCODE_A)
                            true
                        }
                        android.R.id.copy -> {
                            sendShortcut(KeyEvent.KEYCODE_C)
                            true
                        }
                        android.R.id.cut -> {
                            sendShortcut(KeyEvent.KEYCODE_X)
                            true
                        }
                        else -> super.performContextMenuAction(id)
                    }
                }
            }
        }

        override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean =
            forwardKeyEvent(event)

        override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean =
            forwardKeyEvent(event)

        override fun onKeyMultiple(
            keyCode: Int,
            repeatCount: Int,
            event: KeyEvent
        ): Boolean = forwardKeyEvent(event)
    }

    private fun installImeBridge() {
        val decor = window.decorView as? ViewGroup ?: return
        val bridge = ImeBridgeView(this)
        val params = FrameLayout.LayoutParams(1, 1, Gravity.TOP or Gravity.START)
        decor.addView(bridge, params)
        imeBridgeView = bridge
    }

    private fun setTextInputActiveOnUi(active: Boolean) {
        runOnUiThread {
            val bridge = imeBridgeView ?: return@runOnUiThread
            if (textInputActive == active) return@runOnUiThread
            textInputActive = active

            val imm = getSystemService(Context.INPUT_METHOD_SERVICE) as? InputMethodManager
                ?: return@runOnUiThread

            if (active) {
                clearImeEvents(this@GameActivity)
                bridge.resetComposition()
                bridge.isFocusable = true
                bridge.isFocusableInTouchMode = true
                bridge.requestFocus()
                imm.restartInput(bridge)
                bridge.post {
                    bridge.requestFocus()
                    imm.showSoftInput(bridge, InputMethodManager.SHOW_IMPLICIT)
                }
            } else {
                clearImeEvents(this@GameActivity)
                bridge.resetComposition()
                imm.hideSoftInputFromWindow(bridge.windowToken, 0)
                bridge.clearFocus()
                bridge.isFocusable = false
                bridge.isFocusableInTouchMode = false
                window.decorView.requestFocus()
            }
        }
    }

    private fun dp(value: Float): Int =
        TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics
        ).toInt()

    private fun sp(value: Float): Float =
        TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_SP, value, resources.displayMetrics
        )

    private fun buildLoadingOverlay(): FrameLayout {

        val root = FrameLayout(this).apply {
            layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            )
            setBackgroundColor(Color.parseColor("#0D0E14"))
            alpha = 0f
        }

        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity     = Gravity.CENTER
            layoutParams = FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER
            )
        }

        val line1 = TextView(this).apply {
            text    = "Official Vlither by Ignite"
            setTextColor(Color.parseColor("#5DCFCF"))
            setTextSize(TypedValue.COMPLEX_UNIT_PX, sp(15f))
            typeface = Typeface.create("monospace", Typeface.NORMAL)
            gravity  = Gravity.CENTER
            letterSpacing = 0.12f
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).also { it.bottomMargin = dp(6f) }
        }

        val line2 = TextView(this).apply {
            text    = "Mobile Vlither by Lucky"
            setTextColor(Color.parseColor("#2BFF88"))
            setTextSize(TypedValue.COMPLEX_UNIT_PX, sp(22f))
            typeface = Typeface.create("monospace", Typeface.BOLD)
            gravity  = Gravity.CENTER
            letterSpacing = 0.10f
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).also { it.bottomMargin = dp(36f) }
        }

        val trackWidth = dp(260f)
        val track = FrameLayout(this).apply {
            layoutParams = LinearLayout.LayoutParams(trackWidth, dp(4f))
            setBackgroundColor(Color.parseColor("#1C2030"))
            clipChildren = true
            clipToPadding = true
        }

        val scanBar = View(this).apply {
            layoutParams = FrameLayout.LayoutParams(dp(90f), dp(4f))
            setBackgroundColor(Color.parseColor("#00E5FF"))
        }
        track.addView(scanBar)

        val scanAnim = ObjectAnimator.ofFloat(
            scanBar, "translationX",
            -dp(90f).toFloat(),
            trackWidth.toFloat()
        ).apply {
            duration       = 1100L
            repeatCount    = ValueAnimator.INFINITE
            repeatMode     = ValueAnimator.RESTART
            interpolator   = LinearInterpolator()
        }
        scanAnimator = scanAnim

        col.addView(line1)
        col.addView(line2)
        col.addView(track)
        root.addView(col)

        root.animate()
            .alpha(1f)
            .setDuration(700)
            .setInterpolator(AccelerateDecelerateInterpolator())
            .withEndAction { scanAnim.start() }
            .start()

        return root
    }

    private fun hideSystemBars() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false)
            window.insetsController?.let { c ->
                c.hide(android.view.WindowInsets.Type.systemBars())
                c.systemBarsBehavior =
                    android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            @Suppress("DEPRECATION")
            window.decorView.systemUiVisibility = (
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_FULLSCREEN
                or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            )
        }
    }

    private fun copyFileIntoBackup(
        zip: ZipOutputStream,
        entryName: String,
        file: File,
        maximumBytes: Int
    ) {
        if (!file.isFile) return
        if (file.length() <= 0L || file.length() > maximumBytes.toLong())
            throw IllegalArgumentException("$entryName has an invalid size")
        zip.putNextEntry(ZipEntry(entryName))
        file.inputStream().use { input ->
            val buffer = ByteArray(64 * 1024)
            var total = 0
            while (true) {
                val read = input.read(buffer)
                if (read <= 0) break
                total += read
                if (total > maximumBytes)
                    throw IllegalArgumentException("$entryName is too large")
                zip.write(buffer, 0, read)
            }
        }
        zip.closeEntry()
    }

    private fun readBackupEntry(zip: ZipInputStream, maximumBytes: Int): ByteArray {
        val output = ByteArrayOutputStream(minOf(maximumBytes, 64 * 1024))
        val buffer = ByteArray(64 * 1024)
        var total = 0
        while (true) {
            val read = zip.read(buffer)
            if (read <= 0) break
            total += read
            if (total > maximumBytes)
                throw IllegalArgumentException("Backup entry is too large")
            output.write(buffer, 0, read)
        }
        return output.toByteArray()
    }

    private fun buildSettingsBackup(): ByteArray {
        val settings = filesDir.resolve(SETTINGS_FILE_NAME)
        if (!settings.isFile)
            throw IllegalStateException("Settings file is not ready")
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(BufferedOutputStream(bytes)).use { zip ->
            zip.putNextEntry(ZipEntry(BACKUP_MANIFEST_ENTRY))
            zip.write(BACKUP_MANIFEST.toByteArray(Charsets.UTF_8))
            zip.closeEntry()
            copyFileIntoBackup(zip, BACKUP_SETTINGS_ENTRY, settings,
                MAX_SETTINGS_BACKUP_BYTES)
            copyFileIntoBackup(zip, BACKUP_ARROW_ENTRY,
                filesDir.resolve(CUSTOM_ARROW_FILE_NAME),
                MAX_ARROW_BACKUP_BYTES)
        }
        val backup = bytes.toByteArray()
        if (backup.size < MIN_BACKUP_BYTES)
            throw IllegalStateException("Backup data was not created")
        return backup
    }

    private fun writeSettingsBackup(uri: android.net.Uri, backup: ByteArray) {
        val output = try {
            contentResolver.openOutputStream(uri, "rwt")
        } catch (_: Exception) {
            contentResolver.openOutputStream(uri, "wt")
        } ?: throw IllegalStateException("Could not open destination")
        BufferedOutputStream(output).use { stream ->
            stream.write(backup)
            stream.flush()
        }
        val savedSize = try {
            contentResolver.openAssetFileDescriptor(uri, "r")?.use {
                it.length
            } ?: -1L
        } catch (_: Exception) {
            -1L
        }
        if (savedSize >= 0L && savedSize != backup.size.toLong())
            throw IllegalStateException("Only $savedSize of ${backup.size} bytes were saved")
    }

    private fun exportSettingsBackup(uri: android.net.Uri) {
        Thread({
            try {
                val backup = buildSettingsBackup()
                writeSettingsBackup(uri, backup)
                runOnUiThread {
                    Toast.makeText(this,
                        "Backup saved (${backup.size / 1024 + 1} KB).",
                        Toast.LENGTH_LONG).show()
                }
            } catch (e: Exception) {
                Log.e(TAG, "Could not export Vlither backup", e)
                runOnUiThread {
                    Toast.makeText(this,
                        "Backup failed: ${e.message ?: "invalid destination"}",
                        Toast.LENGTH_LONG).show()
                }
            }
        }, "VlitherBackupExport").start()
    }

    private fun exportSettingsBackupToDownloads() {
        Thread({
            var destination: android.net.Uri? = null
            try {
                val backup = buildSettingsBackup()
                val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US)
                    .format(Date())
                val fileName = "Vlither-backup-$stamp.vlitherbackup"
                val values = ContentValues().apply {
                    put(MediaStore.MediaColumns.DISPLAY_NAME, fileName)
                    put(MediaStore.MediaColumns.MIME_TYPE, "application/octet-stream")
                    put(MediaStore.MediaColumns.RELATIVE_PATH,
                        "${Environment.DIRECTORY_DOWNLOADS}/Vlither")
                    put(MediaStore.MediaColumns.IS_PENDING, 1)
                }
                val uri = contentResolver.insert(
                    MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
                    ?: throw IllegalStateException("Could not create Downloads file")
                destination = uri
                writeSettingsBackup(uri, backup)
                values.clear()
                values.put(MediaStore.MediaColumns.IS_PENDING, 0)
                if (contentResolver.update(uri, values, null, null) <= 0)
                    throw IllegalStateException("Could not finish Downloads file")
                runOnUiThread {
                    Toast.makeText(this,
                        "Backup saved in Downloads/Vlither\n$fileName (${backup.size} bytes)",
                        Toast.LENGTH_LONG).show()
                }
            } catch (e: Exception) {
                destination?.let {
                    try { contentResolver.delete(it, null, null) }
                    catch (_: Exception) { }
                }
                Log.e(TAG, "Could not save Vlither backup to Downloads", e)
                runOnUiThread {
                    Toast.makeText(this,
                        "Backup failed: ${e.message ?: "storage error"}",
                        Toast.LENGTH_LONG).show()
                }
            }
        }, "VlitherBackupDownloads").start()
    }

    private fun validSettingsPayload(bytes: ByteArray): Boolean {
        return bytes.size in 128..MAX_SETTINGS_BACKUP_BYTES &&
            bytes[0] == '2'.code.toByte() &&
            bytes[1] == '.'.code.toByte() &&
            bytes[2] == '0'.code.toByte() &&
            bytes[3] == 0.toByte()
    }

    private fun replaceFromTemp(temp: File, target: File) {
        if (target.exists() && !target.delete())
            throw IllegalStateException("Could not replace ${target.name}")
        if (!temp.renameTo(target)) {
            temp.copyTo(target, overwrite = true)
            if (!temp.delete()) temp.deleteOnExit()
        }
    }

    private fun installRestoredFiles(settingsBytes: ByteArray, arrowBytes: ByteArray?) {
        val settings = filesDir.resolve(SETTINGS_FILE_NAME)
        val arrow = filesDir.resolve(CUSTOM_ARROW_FILE_NAME)
        val settingsTemp = filesDir.resolve("$SETTINGS_FILE_NAME.restore")
        val arrowTemp = filesDir.resolve("$CUSTOM_ARROW_FILE_NAME.restore")
        val settingsBefore = filesDir.resolve("$SETTINGS_FILE_NAME.before_restore")
        val arrowBefore = filesDir.resolve("$CUSTOM_ARROW_FILE_NAME.before_restore")
        val hadSettings = settings.isFile
        val hadArrow = arrow.isFile

        settingsTemp.delete()
        arrowTemp.delete()
        settingsBefore.delete()
        arrowBefore.delete()
        if (hadSettings) settings.copyTo(settingsBefore, overwrite = true)
        if (hadArrow) arrow.copyTo(arrowBefore, overwrite = true)
        try {
            FileOutputStream(settingsTemp).use { output ->
                output.write(settingsBytes)
                output.fd.sync()
            }
            if (arrowBytes != null) {
                FileOutputStream(arrowTemp).use { output ->
                    output.write(arrowBytes)
                    output.fd.sync()
                }
            }
            replaceFromTemp(settingsTemp, settings)
            if (arrowBytes != null) replaceFromTemp(arrowTemp, arrow)
            else if (arrow.exists() && !arrow.delete())
                throw IllegalStateException("Could not replace custom arrow")
            settingsBefore.delete()
            arrowBefore.delete()
        } catch (e: Exception) {
            settingsTemp.delete()
            arrowTemp.delete()
            if (hadSettings && settingsBefore.isFile) {
                settings.delete()
                settingsBefore.copyTo(settings, overwrite = true)
            } else if (!hadSettings) settings.delete()
            if (hadArrow && arrowBefore.isFile) {
                arrow.delete()
                arrowBefore.copyTo(arrow, overwrite = true)
            } else if (!hadArrow) arrow.delete()
            settingsBefore.delete()
            arrowBefore.delete()
            throw e
        }
    }

    private fun restoreSettingsBackup(uri: android.net.Uri) {
        Thread({
            try {
                var manifest: ByteArray? = null
                var settings: ByteArray? = null
                var arrow: ByteArray? = null
                val input = contentResolver.openInputStream(uri)
                    ?: throw IllegalStateException("Could not open backup")
                ZipInputStream(input).use { zip ->
                    while (true) {
                        val entry = zip.nextEntry ?: break
                        if (entry.isDirectory)
                            throw IllegalArgumentException("Invalid backup folder")
                        when (entry.name) {
                            BACKUP_MANIFEST_ENTRY -> {
                                if (manifest != null)
                                    throw IllegalArgumentException("Duplicate manifest")
                                manifest = readBackupEntry(zip, 128)
                            }
                            BACKUP_SETTINGS_ENTRY -> {
                                if (settings != null)
                                    throw IllegalArgumentException("Duplicate settings")
                                settings = readBackupEntry(zip,
                                    MAX_SETTINGS_BACKUP_BYTES)
                            }
                            BACKUP_ARROW_ENTRY -> {
                                if (arrow != null)
                                    throw IllegalArgumentException("Duplicate custom arrow")
                                arrow = readBackupEntry(zip,
                                    MAX_ARROW_BACKUP_BYTES)
                            }
                            else -> throw IllegalArgumentException(
                                "Unknown backup entry")
                        }
                        zip.closeEntry()
                    }
                }
                if (manifest?.toString(Charsets.UTF_8) != BACKUP_MANIFEST)
                    throw IllegalArgumentException("Not a Vlither backup")
                val settingsPayload = settings
                    ?: throw IllegalArgumentException("Settings are missing")
                if (!validSettingsPayload(settingsPayload))
                    throw IllegalArgumentException("Settings backup is incompatible")
                if (arrow?.isEmpty() == true)
                    throw IllegalArgumentException("Custom arrow is invalid")
                installRestoredFiles(settingsPayload, arrow)
                runOnUiThread {
                    Toast.makeText(this,
                        "Backup loaded. Reopen Vlither to use restored settings.",
                        Toast.LENGTH_LONG).show()
                    window.decorView.postDelayed({
                        Process.killProcess(Process.myPid())
                    }, 1200L)
                }
            } catch (e: Exception) {
                Log.e(TAG, "Could not restore Vlither backup", e)
                runOnUiThread {
                    Toast.makeText(this,
                        "Load failed: ${e.message ?: "invalid backup"}",
                        Toast.LENGTH_LONG).show()
                }
            }
        }, "VlitherBackupRestore").start()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        applySavedOrientation(this)
        super.onCreate(savedInstanceState)
        ScreenshotStore.purgeExpired(applicationContext)
        @Suppress("DEPRECATION")
        window.setFlags(
            WindowManager.LayoutParams.FLAG_FULLSCREEN or
                WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED or
                WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON,
            WindowManager.LayoutParams.FLAG_FULLSCREEN or
                WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED or
                WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
        )
        enableHighPerformanceDisplay()
        hideSystemBars()
        installImeBridge()
        val overlay = buildLoadingOverlay()
        overlayRef  = overlay
        window.decorView.let {
            if (it is ViewGroup) it.addView(overlay)
        }
        Log.d(TAG, "GameActivity created – loading overlay shown")
    }

    private fun saveCustomBackground(bytes: ByteArray) {
        val gifDir = filesDir.resolve(CUSTOM_BACKGROUND_GIF_DIR_NAME)
        val staticFile = filesDir.resolve(CUSTOM_BACKGROUND_FILE_NAME)

        val movie = try {
            Movie.decodeByteArray(bytes, 0, bytes.size)
        } catch (e: Exception) {
            null
        }

        if (movie != null && movie.duration() > 0 && movie.width() > 0 && movie.height() > 0) {
            gifDir.deleteRecursively()
            gifDir.mkdirs()
            try {
                val duration = movie.duration()
                val frameMs = maxOf(
                    CUSTOM_BACKGROUND_GIF_MIN_FRAME_MS,
                    (duration + CUSTOM_BACKGROUND_GIF_MAX_FRAMES - 1) / CUSTOM_BACKGROUND_GIF_MAX_FRAMES
                )
                val frameCount = maxOf(2, minOf(CUSTOM_BACKGROUND_GIF_MAX_FRAMES, duration / frameMs))

                val longSide = maxOf(movie.width(), movie.height())
                val scale = if (longSide > CUSTOM_BACKGROUND_GIF_MAX_DIMENSION)
                    CUSTOM_BACKGROUND_GIF_MAX_DIMENSION.toFloat() / longSide else 1f
                val outW = maxOf(1, (movie.width() * scale).toInt())
                val outH = maxOf(1, (movie.height() * scale).toInt())

                for (i in 0 until frameCount) {
                    val t = (i * frameMs).coerceAtMost(duration - 1)
                    movie.setTime(t)
                    val bitmap = Bitmap.createBitmap(outW, outH, Bitmap.Config.ARGB_8888)
                    val canvas = Canvas(bitmap)
                    canvas.scale(scale, scale)
                    movie.draw(canvas, 0f, 0f)
                    val framePath = gifDir.resolve("frame_%03d.png".format(i))
                    FileOutputStream(framePath).use { out ->
                        bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)
                    }
                    bitmap.recycle()
                }

                FileOutputStream(gifDir.resolve(CUSTOM_BACKGROUND_GIF_MANIFEST_NAME)).use { out ->
                    out.write("$frameCount $frameMs\n".toByteArray())
                }

                staticFile.delete()
                Log.d(TAG, "Saved animated custom background: $frameCount frames @ ${frameMs}ms")
                return
            } catch (e: Exception) {
                gifDir.deleteRecursively()
                Log.e(TAG, "Could not decode animated background, falling back to static", e)
            }
        }

        gifDir.deleteRecursively()
        FileOutputStream(staticFile).use { output -> output.write(bytes) }
    }

    /** Decode the picked image, fix EXIF rotation, centre-crop to a square and
     *  store a small PNG in app storage so the avatar loads fast and persists. */
    private fun saveProfileImage(uri: android.net.Uri) {
        try {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0)
                throw IllegalArgumentException("Not a readable image")
            var sample = 1
            while (bounds.outWidth / (sample * 2) >= PROFILE_IMAGE_SIZE * 2 &&
                   bounds.outHeight / (sample * 2) >= PROFILE_IMAGE_SIZE * 2) sample *= 2
            val opts = BitmapFactory.Options().apply { inSampleSize = sample }
            var bmp = contentResolver.openInputStream(uri)?.use {
                BitmapFactory.decodeStream(it, null, opts)
            } ?: throw IllegalArgumentException("Could not decode image")

            val rotation = try {
                contentResolver.openInputStream(uri)?.use { input ->
                    when (android.media.ExifInterface(input).getAttributeInt(
                        android.media.ExifInterface.TAG_ORIENTATION,
                        android.media.ExifInterface.ORIENTATION_NORMAL)) {
                        android.media.ExifInterface.ORIENTATION_ROTATE_90 -> 90f
                        android.media.ExifInterface.ORIENTATION_ROTATE_180 -> 180f
                        android.media.ExifInterface.ORIENTATION_ROTATE_270 -> 270f
                        else -> 0f
                    }
                } ?: 0f
            } catch (e: Exception) { 0f }
            if (rotation != 0f) {
                val m = android.graphics.Matrix().apply { postRotate(rotation) }
                bmp = Bitmap.createBitmap(bmp, 0, 0, bmp.width, bmp.height, m, true)
            }

            val side = minOf(bmp.width, bmp.height)
            val square = Bitmap.createBitmap(
                bmp, (bmp.width - side) / 2, (bmp.height - side) / 2, side, side)
            val scaled = Bitmap.createScaledBitmap(
                square, PROFILE_IMAGE_SIZE, PROFILE_IMAGE_SIZE, true)

            val tmp = filesDir.resolve("$PROFILE_IMAGE_FILE_NAME.tmp")
            FileOutputStream(tmp).use { out ->
                scaled.compress(Bitmap.CompressFormat.PNG, 100, out)
                out.flush()
            }
            val dest = filesDir.resolve(PROFILE_IMAGE_FILE_NAME)
            if (!tmp.renameTo(dest)) {
                tmp.copyTo(dest, overwrite = true)
                tmp.delete()
            }
        } catch (e: Exception) {
            Log.e(TAG, "Could not save profile image", e)
            runOnUiThread {
                Toast.makeText(this, "Couldn't use that image", Toast.LENGTH_SHORT).show()
            }
        }
    }

    @Deprecated("Activity result compatibility for NativeActivity")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == GameplayCaptureController.CAPTURE_REQUEST_CODE) {
            GameplayCaptureController.handleActivityResult(this, resultCode, data)
            return
        }
        if (requestCode == SETTINGS_BACKUP_CREATE_REQUEST) {
            if (resultCode == Activity.RESULT_OK)
                data?.data?.let { exportSettingsBackup(it) }
            return
        }
        if (requestCode == SETTINGS_BACKUP_OPEN_REQUEST) {
            if (resultCode == Activity.RESULT_OK)
                data?.data?.let { restoreSettingsBackup(it) }
            return
        }
        if (requestCode == PROFILE_IMAGE_REQUEST) {
            if (resultCode == Activity.RESULT_OK)
                data?.data?.let { saveProfileImage(it) }
            return
        }
        if (requestCode == CUSTOM_BACKGROUND_REQUEST && resultCode == Activity.RESULT_OK) {
            val bgUri = data?.data ?: return
            try {
                val bytes = contentResolver.openInputStream(bgUri)?.use { input ->
                    val buffer = ByteArrayOutputStream()
                    val chunk = ByteArray(64 * 1024)
                    var total = 0
                    while (true) {
                        val read = input.read(chunk)
                        if (read <= 0) break
                        total += read
                        if (total > 12 * 1024 * 1024)
                            throw IllegalArgumentException("Image exceeds 12 MB")
                        buffer.write(chunk, 0, read)
                    }
                    buffer.toByteArray()
                } ?: return
                saveCustomBackground(bytes)
            } catch (e: Exception) {
                filesDir.resolve(CUSTOM_BACKGROUND_FILE_NAME).delete()
                filesDir.resolve(CUSTOM_BACKGROUND_GIF_DIR_NAME).deleteRecursively()
                Log.e(TAG, "Could not save custom background", e)
            }
            return
        }
        if (requestCode == LOCAL_TAG_REQUEST) {
            if (resultCode != Activity.RESULT_OK) return
            val uri = data?.data ?: return
            try {
                val dir = filesDir.resolve(LOCAL_TAGS_DIR_NAME)
                if (!dir.exists()) dir.mkdirs()
                val outFile = dir.resolve("tag_${System.currentTimeMillis()}.img")
                contentResolver.openInputStream(uri)?.use { input ->
                    FileOutputStream(outFile).use { output ->
                        val buffer = ByteArray(64 * 1024)
                        var total = 0
                        while (true) {
                            val read = input.read(buffer)
                            if (read <= 0) break
                            total += read
                            if (total > 64 * 1024 * 1024)
                                throw IllegalArgumentException("Image exceeds 64 MB")
                            output.write(buffer, 0, read)
                        }
                        output.flush()
                    }
                }
            } catch (e: Exception) {
                Log.e(TAG, "Could not save local tag image", e)
            }
            return
        }
        if (requestCode != CUSTOM_ARROW_REQUEST || resultCode != Activity.RESULT_OK)
            return
        val uri = data?.data ?: return
        try {
            contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(filesDir.resolve("custom_arrow_image")).use { output ->
                    val buffer = ByteArray(64 * 1024)
                    var total = 0
                    while (true) {
                        val read = input.read(buffer)
                        if (read <= 0) break
                        total += read
                        if (total > 12 * 1024 * 1024)
                            throw IllegalArgumentException("Image exceeds 12 MB")
                        output.write(buffer, 0, read)
                    }
                    output.flush()
                }
            }
        } catch (e: Exception) {
            filesDir.resolve("custom_arrow_image").delete()
            Log.e(TAG, "Could not save custom arrow", e)
        }
    }

    private fun enableHighPerformanceDisplay() {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                window.setSustainedPerformanceMode(true)
            }

            val display = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                display
            } else {
                @Suppress("DEPRECATION")
                windowManager.defaultDisplay
            }

            val bestMode = display?.supportedModes?.maxByOrNull { it.refreshRate }
            if (bestMode != null) {
                val attrs = window.attributes
                attrs.preferredDisplayModeId = bestMode.modeId
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                    attrs.preferredRefreshRate = bestMode.refreshRate
                }
                window.attributes = attrs

                Log.i(TAG, "Requested display mode ${bestMode.physicalWidth}x${bestMode.physicalHeight} @ ${bestMode.refreshRate}Hz")
            }
        } catch (e: Exception) {
            Log.w(TAG, "High-performance display request failed: ${e.message}")
        }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == EVENT_NOTIFICATION_PERMISSION_REQUEST) {
            eventNotificationPermissionRequestPending.set(false)
            val granted = grantResults.isNotEmpty() &&
                grantResults[0] == PackageManager.PERMISSION_GRANTED
            val queued = pendingEventNotifications.values.toList()
            pendingEventNotifications.clear()
            if (granted) {
                for (event in queued) scheduleEventAlarm(this, event)
            }
        }
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        GameAudio.resume()
    }

    override fun onPause() {
        super.onPause()
        GameAudio.pause()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            hideSystemBars()
        }
    }

    override fun onDestroy() {
        GameAudio.release()
        GameplayCaptureController.onActivityDestroyed(this)
        setTextInputActiveOnUi(false)
        clearImeEvents(this)
        imeBridgeView = null
        scanAnimator?.cancel()
        overlayRef  = null
        scanAnimator = null
        super.onDestroy()
        Log.d(TAG, "GameActivity destroyed")
    }
}
