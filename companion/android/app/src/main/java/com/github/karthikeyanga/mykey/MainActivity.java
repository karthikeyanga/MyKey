package com.github.karthikeyanga.mykey;

import android.app.Activity;
import android.os.Build;
import android.os.Bundle;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

public final class MainActivity extends Activity {
    private static final String PAGE_URL = "https://mykey.local/";
    private WebView webView;
    private MyKeyBluetooth bluetooth;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        webView = new WebView(this);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xFFFFFFFF);
        root.addView(webView, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
        if (Build.VERSION.SDK_INT >= 30) {
            int lightBars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS |
                    WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            var controller = getWindow().getInsetsController();
            if (controller != null) controller.setSystemBarsAppearance(lightBars, lightBars);
            root.setOnApplyWindowInsetsListener((view, insets) -> {
                int types = WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime();
                var bars = insets.getInsets(types);
                view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                return insets;
            });
            root.requestApplyInsets();
        }
        webView.getSettings().setJavaScriptEnabled(true);
        webView.getSettings().setDomStorageEnabled(true);
        webView.getSettings().setAllowFileAccess(false);
        webView.getSettings().setAllowContentAccess(false);
        webView.getSettings().setBlockNetworkLoads(true);
        webView.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                return true;
            }
        });
        bluetooth = new MyKeyBluetooth(this, webView);
        webView.addJavascriptInterface(bluetooth, "MyKeyAndroid");
        try {
            String bridge = "<script>" + readAsset("android-bluetooth.js") + "</script>";
            String page = readAsset("MyKey.html").replace("<head>", "<head>\n" + bridge);
            webView.loadDataWithBaseURL(PAGE_URL, page, "text/html", "UTF-8", null);
        } catch (IOException error) {
            Toast.makeText(this, "The MyKey page could not be loaded.", Toast.LENGTH_LONG).show();
            finish();
        }
    }

    private String readAsset(String name) throws IOException {
        try (InputStream input = getAssets().open(name)) {
            ByteArrayOutputStream output = new ByteArrayOutputStream();
            byte[] buffer = new byte[4096];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
            return new String(output.toByteArray(), StandardCharsets.UTF_8);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        bluetooth.onPermissionResult(requestCode);
    }

    @Override
    protected void onDestroy() {
        if (bluetooth != null) bluetooth.destroy();
        if (webView != null) {
            webView.removeJavascriptInterface("MyKeyAndroid");
            setContentView(new FrameLayout(this));
            webView.destroy();
        }
        super.onDestroy();
    }
}
