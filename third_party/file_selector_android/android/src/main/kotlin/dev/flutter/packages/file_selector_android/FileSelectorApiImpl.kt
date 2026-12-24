// Copyright 2013 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
package dev.flutter.packages.file_selector_android

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.DocumentsContract
import android.util.Log
import android.webkit.MimeTypeMap
import androidx.core.net.toUri
import io.flutter.embedding.engine.plugins.activity.ActivityPluginBinding
import io.flutter.plugin.common.PluginRegistry.ActivityResultListener
import java.io.IOException

internal class FileSelectorApiImpl(
    var activityPluginBinding: ActivityPluginBinding?,
    private val objectFactory: NativeObjectFactory = NativeObjectFactory()
) : FileSelectorApi {
  // Handles instantiating class objects that are needed by this class. This is provided to be
  // overridden for tests.
  internal class NativeObjectFactory {
    fun newIntent(action: String): Intent {
      return Intent(action)
    }
  }

  override fun openFile(
      initialDirectory: String?,
      allowedTypes: FileTypes,
      callback: (Result<FileResponse?>) -> Unit
  ) {
    val intent = objectFactory.newIntent(Intent.ACTION_OPEN_DOCUMENT)
    intent.addCategory(Intent.CATEGORY_OPENABLE)

    setMimeTypes(intent, allowedTypes)
    trySetInitialDirectory(intent, initialDirectory)

    try {
      startActivityForResult(intent, OPEN_FILE) listener@{ resultCode, data ->
        if (resultCode == Activity.RESULT_OK && data != null) {
          val uri =
              data.data
                  ?: run {
                    // No data retrieved from opening file.
                    callback(
                        Result.failure(Exception("Failed to retrieve data from opening file.")))
                    return@listener
                  }

          // Read the provider once, away from the Activity result callback.
          val context = activityPluginBinding?.activity?.applicationContext
          if (context == null) {
            callback(Result.failure(IOException("Activity unavailable")))
            return@listener
          }
          val main = android.os.Handler(android.os.Looper.getMainLooper())
          kotlin.concurrent.thread(name = "Ocha document import") {
            val result = runCatching {
              if ("zip" in allowedTypes.extensions && "so" !in allowedTypes.extensions) {
                openArchive(context, uri) ?: toFileResponse(uri, context)
              } else {
                toFileResponse(uri, context)
              }
            }
            main.post { callback(result) }
          }
        } else {
          callback(Result.success(null))
        }
      }
    } catch (exception: Exception) {
      callback(Result.failure(exception))
    }
  }

  override fun openFiles(
      initialDirectory: String?,
      allowedTypes: FileTypes,
      callback: (Result<List<FileResponse>>) -> Unit
  ) {
    val intent = objectFactory.newIntent(Intent.ACTION_OPEN_DOCUMENT)
    intent.addCategory(Intent.CATEGORY_OPENABLE)
    intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)

    setMimeTypes(intent, allowedTypes)
    trySetInitialDirectory(intent, initialDirectory)

    try {
      startActivityForResult(intent, OPEN_FILES) listener@{ resultCode, data ->
        if (resultCode == Activity.RESULT_OK && data != null) {
          // Only one file was returned.
          data.data?.let { uri ->
            val file = toFileResponse(uri)
            if (file != null) {
              callback(Result.success(listOf(file)))
            } else {
              callback(Result.failure(Exception("Failed to read file: $uri")))
            }
            return@listener
          }

          // Multiple files were returned.
          data.clipData?.let { clipData ->
            val files: MutableList<FileResponse> = ArrayList(clipData.itemCount)
            for (i in 0 ..< clipData.itemCount) {
              val clipItem = clipData.getItemAt(i)
              val file = toFileResponse(clipItem.uri)
              if (file != null) {
                files.add(file)
              } else {
                callback(Result.failure(Exception("Failed to read file: ${clipItem.uri}")))
                return@listener
              }
            }
            callback(Result.success(files))
            return@listener
          }
          callback(Result.success(emptyList()))
        } else {
          callback(Result.success(emptyList()))
        }
      }
    } catch (exception: Exception) {
      callback(Result.failure(exception))
    }
  }

  override fun getDirectoryPath(initialDirectory: String?, callback: (Result<String?>) -> Unit) {
    val intent = objectFactory.newIntent(Intent.ACTION_OPEN_DOCUMENT_TREE)
    trySetInitialDirectory(intent, initialDirectory)

    try {
      startActivityForResult(intent, OPEN_DIR) listener@{ resultCode, data ->
        if (resultCode == Activity.RESULT_OK && data != null) {
          val uri =
              data.data
                  ?: run {
                    // No data retrieved from opening directory.
                    callback(
                        Result.failure(
                            Exception("Failed to retrieve data from opening directory.")))
                    return@listener
                  }

          val docUri =
              DocumentsContract.buildDocumentUriUsingTree(
                  uri, DocumentsContract.getTreeDocumentId(uri))
          try {
            val activity =
                activityPluginBinding?.activity
                    ?: run {
                      callback(Result.failure(Exception("No activity is available.")))
                      return@listener
                    }
            val path = FileUtils.getPathFromUri(activity, docUri)
            callback(Result.success(path))
          } catch (exception: UnsupportedOperationException) {
            callback(Result.failure(exception))
          }
        } else {
          callback(Result.success(null))
        }
      }
    } catch (exception: Exception) {
      callback(Result.failure(exception))
    }
  }

  // Setting the mimeType with `setType` is required when opening files. This handles setting the
  // mimeType based on the `mimeTypes` list and converts extensions to mimeTypes.
  // See https://developer.android.com/guide/components/intents-common#OpenFile
  private fun setMimeTypes(intent: Intent, allowedTypes: FileTypes) {
    if ("*/*" in allowedTypes.mimeTypes) {
      intent.type = "*/*"
      return
    }
    val allMimetypes = buildSet {
      addAll(allowedTypes.mimeTypes)
      addAll(tryConvertExtensionsToMimetypes(allowedTypes.extensions))
    }

    when (allMimetypes.size) {
      0 -> intent.type = "*/*"
      1 -> intent.type = allMimetypes.first()
      else -> {
        intent.type = "*/*"
        intent.putExtra(Intent.EXTRA_MIME_TYPES, allMimetypes.toTypedArray())
      }
    }
  }

  // Attempts to convert each extension to Android compatible mimeType. Logs a warning if an
  // extension could not be converted.
  private fun tryConvertExtensionsToMimetypes(extensions: List<String>): List<String> {
    if (extensions.isEmpty()) {
      return emptyList()
    }

    val mimeTypeMap = MimeTypeMap.getSingleton()
    return extensions.mapNotNull {
      val mimetype = mimeTypeMap.getMimeTypeFromExtension(it)
      if (mimetype == null) {
        Log.w(TAG, "Extension not supported: $it")
      }
      mimetype
    }
  }

  private fun trySetInitialDirectory(intent: Intent, initialDirectory: String?) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && initialDirectory != null) {
      intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, initialDirectory.toUri())
    }
  }

  private fun startActivityForResult(
      intent: Intent,
      attemptRequestCode: Int,
      resultListener: (resultCode: Int, data: Intent?) -> Unit
  ) {
    val binding = activityPluginBinding ?: throw Exception("No activity is available.")
    binding.addActivityResultListener(
        object : ActivityResultListener {
          override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?): Boolean {
            if (requestCode == attemptRequestCode) {
              resultListener(resultCode, data)
              binding.removeActivityResultListener(this)
              return true
            }

            return false
          }
        })
    binding.activity.startActivityForResult(intent, attemptRequestCode)
  }

  // A seekable system document stays open until the import sheet releases it.
  // Pipes and cloud providers without a length use the bounded streaming fallback.
  private fun openArchive(context: android.content.Context, uri: Uri): FileResponse? {
    val resolver = context.contentResolver
    val document = try {
      resolver.openFileDescriptor(uri, "r")
    } catch (_: IOException) { null } ?: return null
    document.use {
      val size = it.statSize
      if (size <= 0) return null
      try {
        android.system.Os.lseek(it.fileDescriptor, 0L, android.system.OsConstants.SEEK_CUR)
      } catch (_: android.system.ErrnoException) { return null }
      val name = FileUtils.getFileName(context, uri) ?: "game.zip"
      val display = Uri.encode(name)
      val fd = it.detachFd()
      return FileResponse("ocha-doc://$fd/$size/$display", "application/zip", name, size, ByteArray(0), null)
    }
  }

  private fun toFileResponse(uri: Uri, context: android.content.Context? =
      activityPluginBinding?.activity?.applicationContext): FileResponse? {
    context ?: return null
    val type = context.contentResolver.getType(uri)
    val path = FileUtils.getPathFromCopyOfFileFromUri(context, uri)
    val file = java.io.File(path)
    // Return a path-backed XFile. File.length() is 64-bit, including ZIP64 archives.
    return FileResponse(path, type, file.name, file.length(), ByteArray(0), null)
  }

  private companion object {
    const val TAG = "FileSelectorApiImpl"

    // Request code for selecting a file.
    const val OPEN_FILE = 221

    // Request code for selecting files.
    const val OPEN_FILES = 222

    // Request code for selecting a directory.
    const val OPEN_DIR = 223
  }
}
