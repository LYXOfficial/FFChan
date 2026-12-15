package com.ffchan.mobile;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

import androidx.core.content.FileProvider;

import java.io.File;

/** Opens the Android share sheet for a file in the app's private cache. */
public final class ShareHelper {
    private ShareHelper() {}

    public static void share(final Activity activity, final String path, final String mimeType) {
        if (activity == null || path == null || path.isEmpty())
            return;
        activity.runOnUiThread(() -> {
            try {
                final File file = new File(path);
                if (!file.exists())
                    return;
                final Uri uri = FileProvider.getUriForFile(
                        activity, activity.getPackageName() + ".qtprovider", file);
                final Intent send = new Intent(Intent.ACTION_SEND);
                send.setType(mimeType == null || mimeType.isEmpty()
                        ? "application/octet-stream" : mimeType);
                send.putExtra(Intent.EXTRA_STREAM, uri);
                send.setClipData(ClipData.newRawUri("FFChan output", uri));
                send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                final Intent chooser = Intent.createChooser(send, null);
                chooser.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                activity.startActivity(chooser);
            } catch (RuntimeException e) {
                Log.e("FFChanShare", "cannot share " + path, e);
            }
        });
    }
}
