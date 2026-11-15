package com.zerocached.thumbnail

import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import io.flutter.embedding.engine.plugins.FlutterPlugin
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import io.flutter.plugin.common.MethodChannel.MethodCallHandler
import io.flutter.plugin.common.MethodChannel.Result
import java.io.File
import java.io.FileOutputStream
import java.util.concurrent.Executors

class ZeroCachedThumbnailPlugin : FlutterPlugin, MethodCallHandler {
    private lateinit var channel: MethodChannel
    private val executor = Executors.newSingleThreadExecutor()

    override fun onAttachedToEngine(binding: FlutterPlugin.FlutterPluginBinding) {
        channel = MethodChannel(binding.binaryMessenger, "zero_cached_thumbnail")
        channel.setMethodCallHandler(this)
    }

    override fun onDetachedFromEngine(binding: FlutterPlugin.FlutterPluginBinding) {
        channel.setMethodCallHandler(null)
        executor.shutdown()
    }

    override fun onMethodCall(call: MethodCall, result: Result) {
        when (call.method) {
            "extractThumbnail" -> {
                val videoPath = call.argument<String>("videoPath")!!
                val destPath = call.argument<String>("destPath")!!
                val timeMs = call.argument<Int>("timeMs") ?: 0
                val maxWidth = call.argument<Int>("maxWidth") ?: 256
                val maxHeight = call.argument<Int>("maxHeight") ?: 256
                val quality = call.argument<Int>("quality") ?: 80

                executor.execute {
                    try {
                        extract(videoPath, destPath, timeMs, maxWidth, maxHeight, quality)
                        result.success(null)
                    } catch (e: Throwable) {
                        result.error(
                            "EXTRACT_FAILED",
                            e.message ?: e.javaClass.simpleName,
                            e.stackTraceToString()
                        )
                    }
                }
            }
            else -> result.notImplemented()
        }
    }

    private fun extract(
        videoPath: String,
        destPath: String,
        timeMs: Int,
        maxWidth: Int,
        maxHeight: Int,
        quality: Int,
    ) {
        val retriever = MediaMetadataRetriever()
        try {
            retriever.setDataSource(videoPath)

            val timeUs = timeMs.toLong() * 1000L
            val raw = retriever.getFrameAtTime(timeUs, MediaMetadataRetriever.OPTION_CLOSEST_SYNC)
                ?: retriever.getFrameAtTime(0, MediaMetadataRetriever.OPTION_CLOSEST_SYNC)
                ?: throw IllegalStateException("MediaMetadataRetriever returned no frame")

            val scaled = scaleWithin(raw, maxWidth, maxHeight)
            if (scaled !== raw) raw.recycle()

            FileOutputStream(File(destPath)).use { out ->
                scaled.compress(Bitmap.CompressFormat.JPEG, quality.coerceIn(1, 100), out)
            }
            scaled.recycle()
        } finally {
            try {
                retriever.release()
            } catch (_: Throwable) {
            }
        }
    }

    /** Scale [src] to fit inside [maxWidth] × [maxHeight] preserving aspect ratio.
     *  Returns the original bitmap if it already fits. */
    private fun scaleWithin(src: Bitmap, maxWidth: Int, maxHeight: Int): Bitmap {
        if (maxWidth <= 0 && maxHeight <= 0) return src
        val w = src.width
        val h = src.height
        val wBound = if (maxWidth > 0) maxWidth else Int.MAX_VALUE
        val hBound = if (maxHeight > 0) maxHeight else Int.MAX_VALUE
        if (w <= wBound && h <= hBound) return src

        val ratio = minOf(wBound.toFloat() / w, hBound.toFloat() / h)
        val outW = (w * ratio).toInt().coerceAtLeast(1)
        val outH = (h * ratio).toInt().coerceAtLeast(1)
        return Bitmap.createScaledBitmap(src, outW, outH, true)
    }
}
