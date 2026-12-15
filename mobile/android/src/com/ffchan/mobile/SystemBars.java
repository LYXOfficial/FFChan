package com.ffchan.mobile;

import android.app.Activity;
import android.graphics.drawable.ColorDrawable;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsetsController;

/**
 * Keeps the Android status/navigation bars in step with the app's QML theme.
 * Qt changes its palette at runtime, but the native window background and the
 * system bar icon appearance do not follow automatically on every device.
 */
public final class SystemBars {
    private SystemBars() {}

    public static void apply(final Activity activity, final int color, final boolean dark) {
        if (activity == null)
            return;
        activity.runOnUiThread(() -> {
            final Window window = activity.getWindow();
            if (window == null)
                return;
            window.setStatusBarColor(color);
            window.setNavigationBarColor(color);
            window.setBackgroundDrawable(new ColorDrawable(color));
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
                window.setNavigationBarContrastEnforced(false);

            final int lightBars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                    | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                final WindowInsetsController controller = window.getInsetsController();
                if (controller != null)
                    controller.setSystemBarsAppearance(dark ? 0 : lightBars, lightBars);
            } else {
                int flags = window.getDecorView().getSystemUiVisibility();
                if (dark) {
                    flags &= ~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O)
                        flags &= ~View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
                } else {
                    flags |= View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O)
                        flags |= View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
                }
                window.getDecorView().setSystemUiVisibility(flags);
            }
        });
    }
}
