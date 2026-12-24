package dev.ocha;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.provider.Settings;

import androidx.core.content.FileProvider;

import java.io.File;
import java.util.Arrays;

import io.flutter.plugin.common.MethodCall;
import io.flutter.plugin.common.MethodChannel;

/** Only the already downloaded Ocha APK may be sent to the system installer. */
final class AppUpdate implements MethodChannel.MethodCallHandler {
    private final Activity activity;

    AppUpdate(Activity activity) { this.activity = activity; }

    @Override public void onMethodCall(MethodCall call, MethodChannel.Result result) {
        if (!"install".equals(call.method) || !(call.arguments instanceof Number build)) {
            result.notImplemented();
            return;
        }
        try {
            String id = activity.getPackageName();
            File apk = new File(activity.getCacheDir(), "ocha-updates/Ocha.apk");
            PackageManager pm = activity.getPackageManager();
            var flags = PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES);
            PackageInfo installed = pm.getPackageInfo(id, flags);
            PackageInfo update = pm.getPackageArchiveInfo(apk.getAbsolutePath(), flags);
            if (update == null || !id.equals(update.packageName)
                    || update.getLongVersionCode() != build.longValue()
                    || update.getLongVersionCode() <= installed.getLongVersionCode()
                    || update.signingInfo == null || installed.signingInfo == null
                    || !Arrays.equals(installed.signingInfo.getApkContentsSigners(),
                                      update.signingInfo.getApkContentsSigners())) {
                result.error("identity", "安装包版本、包名或签名证书不匹配", null);
                return;
            }
            if (!pm.canRequestPackageInstalls()) {
                activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + id)));
                result.success(false);
                return;
            }
            Uri uri = FileProvider.getUriForFile(activity, id + ".updates", apk);
            activity.startActivity(new Intent(Intent.ACTION_VIEW)
                .setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
            result.success(true);
        } catch (Exception e) {
            result.error("installer", "无法打开系统安装器", null);
        }
    }
}
