package org.openoutwars.app;

import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.RelativeLayout;
import android.widget.Toast;

import org.json.JSONObject;
import org.libsdl.app.SDLActivity;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.net.ssl.HttpsURLConnection;

/**
 * OpenOutwars Android Activity extending SDL3's SDLActivity.
 *
 * Strictly zero bundled retail game assets: players supply their own retail
 * Outwars files via Android Storage Access Framework (SAF):
 *   - Installed Outwars folder (ACTION_OPEN_DOCUMENT_TREE)
 *   - Retail CD .iso / .bin image or .zip archive (ACTION_OPEN_DOCUMENT)
 *
 * Also attaches a toggleable virtual touch HUD overlay alongside full native
 * SDL3 Bluetooth/USB controller support.
 */
public class OutwarsActivity extends SDLActivity {

    private static final String TAG = "OpenOutwars";
    private static final String PREFS_NAME = "openoutwars_prefs";
    private static final String PREF_NO_UPDATE_CHECK = "ow_no_update_check";
    private static final String GITHUB_LATEST_API_URL =
            "https://api.github.com/repos/CodaLilitari/OpenOutwars/releases/latest";
    private static final int MAX_UPDATE_REDIRECTS = 5;
    private static final int MAX_JSON_BYTES = 512 * 1024;
    private static final int MAX_SUMS_BYTES = 256 * 1024;
    private static final int MAX_SIG_BYTES = 4096;
    private static final long MAX_APK_BYTES = 256L * 1024L * 1024L;
    private static final Set<String> ALLOWED_UPDATE_HOSTS = new HashSet<String>(Arrays.asList(
            "api.github.com",
            "github.com",
            "objects.githubusercontent.com",
            "release-assets.githubusercontent.com",
            "github-releases.githubusercontent.com"
    ));

    private static final int REQ_PICK_FOLDER  = 4101;
    private static final int REQ_PICK_ARCHIVE = 4102;

    private final ExecutorService ioExecutor = Executors.newSingleThreadExecutor();
    private final ExecutorService updateExecutor = Executors.newSingleThreadExecutor();
    private final AtomicBoolean updateInFlight = new AtomicBoolean(false);
    private TouchOverlayView touchOverlay;
    private int currentVisualMode = 1; /* 0=Classic SW, 1=Classic D3D, 2=Enhanced */

    public static native void nativeSetDataDir(String internalFilesDir);
    public static native void nativeOnAssetPathSelected(String localPath);
    public static native void nativeSetTouchInput(int actionsMask, float lookDx, float lookDy);
    /** Whether a menu is open, which a finger points at. */
    public static native boolean nativeInMenu();
    public static native void nativeSelectVisualMode(int mode);
    public static native String nativeUpdaterGetVersion();
    public static native String nativeUpdaterEvaluateReleaseJson(String releaseJson, boolean prerelease);
    /** Returns "" if SHA256SUMS.txt is signed by a trusted release key and the APK matches it, else the reason. */
    public static native String nativeUpdaterVerifyApkSignedSums(String apkPath, byte[] sums, byte[] signature,
                                                                 String assetName);

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "main"
        };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        /* Pass app-private filesDir to native ow_asset_setup before SDL_main runs. */
        try {
            File filesDir = getFilesDir();
            if (filesDir != null) {
                nativeSetDataDir(filesDir.getAbsolutePath());
            }
        } catch (UnsatisfiedLinkError err) {
            Log.w(TAG, "nativeSetDataDir deferred: " + err.getMessage());
        }

        attachHudAndToolbar();

        /* Non-blocking startup GitHub Release check unless user opted out. */
        if (!isUpdateCheckDisabled()) {
            checkForUpdatesAsync(false);
        }
    }

    @Override
    protected void onDestroy() {
        ioExecutor.shutdownNow();
        updateExecutor.shutdownNow();
        super.onDestroy();
    }

    private Button makeToolbarButton(String text) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextSize(12f);
        b.setTextColor(Color.rgb(210, 255, 224));
        b.setBackgroundColor(Color.argb(150, 14, 34, 24));
        b.setPadding(18, 8, 18, 8);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.setMargins(6, 0, 0, 0);
        b.setLayoutParams(lp);
        return b;
    }

    private void attachHudAndToolbar() {
        if (mLayout == null) {
            return;
        }

        /* 1. Fullscreen virtual touch D-pad & action overlay */
        touchOverlay = new TouchOverlayView(this, new TouchOverlayView.Listener() {
            @Override
            public void onTouchInput(int actionsMask, float lookDx, float lookDy) {
                try {
                    nativeSetTouchInput(actionsMask, lookDx, lookDy);
                } catch (UnsatisfiedLinkError ignored) {
                    /* Native library still initializing */
                }
            }

            @Override
            public boolean inMenu() {
                try {
                    return nativeInMenu();
                } catch (UnsatisfiedLinkError ignored) {
                    return false;
                }
            }
        });
        RelativeLayout.LayoutParams overlayLp = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
        mLayout.addView(touchOverlay, overlayLp);

        /* 2. Compact top-right SAF Asset Picker & Visual Mode toolbar */
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);

        Button btnFolder = makeToolbarButton(getString(R.string.btn_pick_folder));
        btnFolder.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openFolderPicker();
            }
        });

        Button btnArchive = makeToolbarButton(getString(R.string.btn_pick_archive));
        btnArchive.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openArchivePicker();
            }
        });

        Button btnMode = makeToolbarButton(getString(R.string.btn_visual_mode));
        btnMode.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                currentVisualMode = (currentVisualMode + 1) % 3;
                try {
                    nativeSelectVisualMode(currentVisualMode);
                } catch (UnsatisfiedLinkError ignored) {
                }
                String label = (currentVisualMode == 0) ? "Classic SW"
                        : (currentVisualMode == 2 ? "Enhanced" : "Classic D3D");
                showToast("Visual mode: " + label);
            }
        });

        Button btnTouch = makeToolbarButton(getString(R.string.btn_toggle_touch));
        btnTouch.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (touchOverlay != null) {
                    touchOverlay.setOverlayVisible(!touchOverlay.isOverlayVisible());
                }
            }
        });

        Button btnUpdate = makeToolbarButton(getString(R.string.btn_check_update));
        btnUpdate.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                checkForUpdatesAsync(true);
            }
        });

        bar.addView(btnFolder);
        bar.addView(btnArchive);
        bar.addView(btnMode);
        bar.addView(btnTouch);
        bar.addView(btnUpdate);

        RelativeLayout.LayoutParams barLp = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        barLp.addRule(RelativeLayout.ALIGN_PARENT_TOP);
        barLp.addRule(RelativeLayout.ALIGN_PARENT_END);
        barLp.setMargins(12, 12, 12, 12);
        mLayout.addView(bar, barLp);
    }

    public void openFolderPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQ_PICK_FOLDER);
    }

    public void openArchivePicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(intent, REQ_PICK_ARCHIVE);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQ_PICK_FOLDER && resultCode == RESULT_OK && data != null) {
            final Uri treeUri = data.getData();
            if (treeUri != null) {
                try {
                    getContentResolver().takePersistableUriPermission(
                            treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) {
                }
                importFolderTreeAsync(treeUri);
            }
            return;
        }
        if (requestCode == REQ_PICK_ARCHIVE && resultCode == RESULT_OK && data != null) {
            final Uri docUri = data.getData();
            if (docUri != null) {
                importSingleArchiveAsync(docUri);
            }
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    private void showToast(final String message) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                Toast.makeText(OutwarsActivity.this, message, Toast.LENGTH_SHORT).show();
            }
        });
    }

    private static boolean isWantedGameFile(String lowerName) {
        return lowerName.endsWith(".mis")
                || lowerName.endsWith(".dpc")
                || lowerName.endsWith(".tpc")
                || lowerName.endsWith(".gpc")
                || lowerName.endsWith(".rpc")
                || lowerName.endsWith(".mml")
                || lowerName.endsWith(".ff")
                || lowerName.endsWith(".spt")
                || lowerName.endsWith(".fnt")
                || lowerName.endsWith(".txt")
                || lowerName.endsWith(".gry")
                || lowerName.endsWith(".cmp")
                || lowerName.endsWith(".pcx")
                || lowerName.endsWith(".ogg")
                || lowerName.endsWith(".wav");
    }

    private static boolean isSafeSegment(String seg) {
        if (seg == null || seg.isEmpty()) return false;
        if (".".equals(seg) || "..".equals(seg)) return false;
        return seg.indexOf('/') < 0 && seg.indexOf('\\') < 0 && seg.indexOf(':') < 0;
    }

    private int copyDocumentTreeRecursive(ContentResolver cr, Uri treeUri,
                                          String docId, File destDir, int depth) throws IOException {
        if (depth > 16) return 0;
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("Cannot create directory: " + destDir);
        }

        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, docId);
        String[] projection = new String[] {
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE
        };

        int copied = 0;
        Cursor cursor = cr.query(childrenUri, projection, null, null, null);
        if (cursor == null) {
            return 0;
        }
        try {
            while (cursor.moveToNext()) {
                String childDocId = cursor.getString(0);
                String name = cursor.getString(1);
                String mime = cursor.getString(2);
                if (!isSafeSegment(name)) {
                    continue;
                }
                String lower = name.toLowerCase(Locale.US);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    if ("__redist".equals(lower) || "__support".equals(lower) || "movies".equals(lower)) {
                        continue;
                    }
                    copied += copyDocumentTreeRecursive(cr, treeUri, childDocId,
                            new File(destDir, name), depth + 1);
                } else if (isWantedGameFile(lower)) {
                    Uri fileUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, childDocId);
                    copyStreamToFile(cr, fileUri, new File(destDir, name));
                    copied++;
                }
            }
        } finally {
            cursor.close();
        }
        return copied;
    }

    private void copyStreamToFile(ContentResolver cr, Uri uri, File destFile) throws IOException {
        File parent = destFile.getParentFile();
        if (parent != null && !parent.exists()) {
            parent.mkdirs();
        }
        byte[] buf = new byte[65536];
        InputStream in = cr.openInputStream(uri);
        if (in == null) {
            throw new IOException("Cannot open input stream for " + uri);
        }
        try {
            OutputStream out = new FileOutputStream(destFile);
            try {
                int n;
                while ((n = in.read(buf)) != -1) {
                    if (n > 0) {
                        out.write(buf, 0, n);
                    }
                }
                out.flush();
            } finally {
                out.close();
            }
        } finally {
            in.close();
        }
    }

    private String queryDisplayName(ContentResolver cr, Uri uri) {
        String name = "outwars_assets.iso";
        Cursor c = cr.query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null);
        if (c != null) {
            try {
                if (c.moveToFirst()) {
                    String candidate = c.getString(0);
                    if (isSafeSegment(candidate)) {
                        name = candidate;
                    }
                }
            } finally {
                c.close();
            }
        }
        return name;
    }

    private void importFolderTreeAsync(final Uri treeUri) {
        showToast("Importing Outwars folder into app storage…");
        ioExecutor.execute(new Runnable() {
            @Override
            public void run() {
                try {
                    File destDir = new File(getFilesDir(), "game");
                    String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
                    int count = copyDocumentTreeRecursive(getContentResolver(), treeUri,
                            rootDocId, destDir, 0);
                    Log.i(TAG, "Copied " + count + " Outwars files into " + destDir);
                    nativeOnAssetPathSelected(destDir.getAbsolutePath());
                    showToast("Loaded " + count + " Outwars files.");
                } catch (Exception e) {
                    Log.e(TAG, "SAF folder import failed", e);
                    showToast("Folder import failed: " + e.getMessage());
                }
            }
        });
    }

    private void importSingleArchiveAsync(final Uri docUri) {
        showToast("Staging selected ISO / ZIP archive…");
        ioExecutor.execute(new Runnable() {
            @Override
            public void run() {
                try {
                    ContentResolver cr = getContentResolver();
                    String displayName = queryDisplayName(cr, docUri);
                    File importsDir = new File(getFilesDir(), "imports");
                    File outFile = new File(importsDir, displayName);
                    copyStreamToFile(cr, docUri, outFile);
                    Log.i(TAG, "Staged archive at " + outFile);
                    nativeOnAssetPathSelected(outFile.getAbsolutePath());
                    showToast("Mounting " + displayName + "…");
                } catch (Exception e) {
                    Log.e(TAG, "SAF archive import failed", e);
                    showToast("Archive import failed: " + e.getMessage());
                }
            }
        });
    }

    private boolean isUpdateCheckDisabled() {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        return prefs.getBoolean(PREF_NO_UPDATE_CHECK, false);
    }

    private void setUpdateCheckDisabled(boolean disabled) {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        prefs.edit().putBoolean(PREF_NO_UPDATE_CHECK, disabled).apply();
    }

    private String getUpdaterUserAgent() {
        String ver = "0.1.0";
        try {
            String nv = nativeUpdaterGetVersion();
            if (nv != null && !nv.isEmpty() && nv.length() <= 32) {
                ver = nv;
            }
        } catch (UnsatisfiedLinkError ignored) {
            /* Native library may still be loading */
        }
        return "OpenOutwars/" + ver;
    }

    private static boolean isAllowlistedHttpsUrl(String rawUrl) {
        if (rawUrl == null || rawUrl.length() < 12 || rawUrl.length() >= 1024) {
            return false;
        }
        for (int i = 0; i < rawUrl.length(); i++) {
            char c = rawUrl.charAt(i);
            if (c <= 0x20 || c >= 0x7F || c == '\\' || c == '#') {
                return false;
            }
        }
        try {
            URI uri = URI.create(rawUrl);
            String scheme = uri.getScheme();
            if (scheme == null || !"https".equalsIgnoreCase(scheme)) {
                return false;
            }
            if (uri.getRawUserInfo() != null) {
                return false;
            }
            String rawAuth = uri.getRawAuthority();
            if (rawAuth == null || rawAuth.indexOf('@') >= 0 || rawAuth.indexOf('%') >= 0
                    || rawAuth.indexOf('[') >= 0 || rawAuth.indexOf(']') >= 0) {
                return false;
            }
            int port = uri.getPort();
            if (port != -1 && port != 443) {
                return false;
            }
            String host = uri.getHost();
            if (host == null) {
                return false;
            }
            return ALLOWED_UPDATE_HOSTS.contains(host.toLowerCase(Locale.US));
        } catch (IllegalArgumentException e) {
            return false;
        }
    }

    private static String extractSingleLocationHeader(HttpURLConnection conn) {
        String found = null;
        int count = 0;
        Map<String, List<String>> headers = conn.getHeaderFields();
        if (headers != null) {
            for (Map.Entry<String, List<String>> entry : headers.entrySet()) {
                if (entry.getKey() != null && "location".equalsIgnoreCase(entry.getKey())) {
                    List<String> vals = entry.getValue();
                    if (vals != null) {
                        for (String v : vals) {
                            count++;
                            found = v;
                        }
                    }
                }
            }
        }
        return (count == 1 && found != null && !found.trim().isEmpty()) ? found.trim() : null;
    }

    private byte[] fetchAllowlistedHttps(String startUrl, boolean isApiJson,
                                         int connectMs, int readMs,
                                         long maxBytes, File destFileOpt) throws IOException {
        String curUrl = startUrl;
        for (int hop = 0; hop <= MAX_UPDATE_REDIRECTS; hop++) {
            if (!isAllowlistedHttpsUrl(curUrl)) {
                throw new IOException("Blocked non-allowlisted update URL");
            }
            URI curUri = URI.create(curUrl);
            String curHost = curUri.getHost().toLowerCase(Locale.US);
            URL urlObj = new URL(curUrl);
            HttpURLConnection rawConn = (HttpURLConnection) urlObj.openConnection();
            if (!(rawConn instanceof HttpsURLConnection)) {
                rawConn.disconnect();
                throw new IOException("HTTPS required for update fetch");
            }
            HttpsURLConnection conn = (HttpsURLConnection) rawConn;
            try {
                conn.setInstanceFollowRedirects(false);
                conn.setUseCaches(false);
                conn.setRequestMethod("GET");
                conn.setConnectTimeout(connectMs);
                conn.setReadTimeout(readMs);
                conn.setRequestProperty("User-Agent", getUpdaterUserAgent());
                if (isApiJson && "api.github.com".equals(curHost)) {
                    conn.setRequestProperty("Accept", "application/vnd.github+json");
                    conn.setRequestProperty("X-GitHub-Api-Version", "2022-11-28");
                } else {
                    conn.setRequestProperty("Accept", "application/octet-stream");
                }

                int status = conn.getResponseCode();
                if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                    if (hop >= MAX_UPDATE_REDIRECTS) {
                        throw new IOException("Too many update redirects");
                    }
                    String loc = extractSingleLocationHeader(conn);
                    if (loc == null || loc.startsWith("//")) {
                        throw new IOException("Invalid update redirect header");
                    }
                    String nextUrl = loc.startsWith("/") ? ("https://" + curHost + loc) : loc;
                    if (!isAllowlistedHttpsUrl(nextUrl)) {
                        throw new IOException("Blocked non-allowlisted update redirect target");
                    }
                    curUrl = nextUrl;
                    continue;
                }
                if (status != 200) {
                    throw new IOException("HTTP " + status);
                }

                long clen = conn.getContentLengthLong();
                if (clen > maxBytes) {
                    throw new IOException("Update response exceeds size limit");
                }

                InputStream in = conn.getInputStream();
                try {
                    byte[] buf = new byte[16384];
                    long total = 0L;
                    if (destFileOpt != null) {
                        File parent = destFileOpt.getParentFile();
                        if (parent != null && !parent.exists()) {
                            parent.mkdirs();
                        }
                        boolean ok = false;
                        OutputStream out = new FileOutputStream(destFileOpt);
                        try {
                            int n;
                            while ((n = in.read(buf)) != -1) {
                                total += n;
                                if (total > maxBytes) {
                                    throw new IOException("Update download exceeded size limit");
                                }
                                out.write(buf, 0, n);
                            }
                            out.flush();
                            ok = true;
                        } finally {
                            out.close();
                            if (!ok && destFileOpt.exists()) {
                                //noinspection ResultOfMethodCallIgnored
                                destFileOpt.delete();
                            }
                        }
                        return null;
                    } else {
                        ByteArrayOutputStream mem = new ByteArrayOutputStream();
                        int n;
                        while ((n = in.read(buf)) != -1) {
                            total += n;
                            if (total > maxBytes) {
                                throw new IOException("Update metadata exceeded size limit");
                            }
                            mem.write(buf, 0, n);
                        }
                        return mem.toByteArray();
                    }
                } finally {
                    in.close();
                }
            } finally {
                conn.disconnect();
            }
        }
        throw new IOException("Redirect limit exceeded");
    }

    private void checkForUpdatesAsync(final boolean userInitiated) {
        if (!updateInFlight.compareAndSet(false, true)) {
            if (userInitiated) {
                showToast("Update check already in progress…");
            }
            return;
        }
        if (userInitiated) {
            showToast("Checking GitHub Releases for updates…");
        }
        updateExecutor.execute(new Runnable() {
            @Override
            public void run() {
                try {
                    byte[] rawJson = fetchAllowlistedHttps(
                            GITHUB_LATEST_API_URL, true, 5000, 15000, MAX_JSON_BYTES, null);
                    String body = new String(rawJson, StandardCharsets.UTF_8);
                    String evalRaw = nativeUpdaterEvaluateReleaseJson(body, false);
                    JSONObject info = new JSONObject(evalRaw);
                    boolean ok = info.optBoolean("ok", false);
                    boolean available = info.optBoolean("available", false);
                    String current = info.optString("current", "0.1.0");
                    String tag = info.optString("tag", "");
                    String htmlUrl = info.optString("html_url", "");
                    String assetName = info.optString("asset_name", "");
                    String assetUrl = info.optString("asset_url", "");
                    String checksumsUrl = info.optString("checksums_url", "");
                    String signatureUrl = info.optString("signature_url", "");
                    boolean installable = info.optBoolean("installable", false);

                    if (ok && available && isAllowlistedHttpsUrl(htmlUrl)
                            && htmlUrl.startsWith("https://github.com/")) {
                        showUpdateOfferDialog(current, tag, htmlUrl, assetName, assetUrl, checksumsUrl,
                                signatureUrl, installable);
                    } else if (userInitiated) {
                        if (ok) {
                            showToast("OpenOutwars v" + current + " is up to date.");
                        } else {
                            showToast("Update check rejected: " + info.optString("error", "invalid metadata"));
                        }
                    }
                } catch (UnsatisfiedLinkError e) {
                    Log.w(TAG, "Updater JNI unavailable: " + e.getMessage());
                    if (userInitiated) {
                        showToast("Updater library not ready yet.");
                    }
                } catch (Exception e) {
                    Log.i(TAG, "Update check skipped/failed: " + e.getMessage());
                    if (userInitiated) {
                        showToast("Update check failed: " + e.getMessage());
                    }
                } finally {
                    updateInFlight.set(false);
                }
            }
        });
    }

    private void openValidatedReleaseUrl(final String htmlUrl) {
        if (!isAllowlistedHttpsUrl(htmlUrl) || !htmlUrl.startsWith("https://github.com/")) {
            showToast("Blocked invalid release URL.");
            return;
        }
        try {
            Intent view = new Intent(Intent.ACTION_VIEW, Uri.parse(htmlUrl));
            startActivity(view);
        } catch (Exception e) {
            showToast("Unable to open browser: " + e.getMessage());
        }
    }

    private void showUpdateOfferDialog(final String current, final String tag,
                                       final String htmlUrl, final String assetName,
                                       final String assetUrl, final String checksumsUrl,
                                       final String signatureUrl, final boolean installable) {
        // Without a release key built in, the app only links the release page.
        final boolean canDownloadApk = installable
                && isSafeSegment(tag)
                && isSafeSegment(assetName)
                && assetName.toLowerCase(Locale.US).endsWith(".apk")
                && isAllowlistedHttpsUrl(assetUrl)
                && isAllowlistedHttpsUrl(checksumsUrl)
                && isAllowlistedHttpsUrl(signatureUrl);

        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (isFinishing() || isDestroyed()) {
                    return;
                }
                AlertDialog.Builder builder = new AlertDialog.Builder(OutwarsActivity.this);
                builder.setTitle("OpenOutwars " + tag + " Available");
                builder.setMessage("Current version: v" + current + "\n\n"
                        + (canDownloadApk
                        ? ("Download " + assetName + " and check its signature and SHA-256 before staging?")
                        : "Open the verified GitHub Releases page to download the update?"));
                builder.setPositiveButton(
                        canDownloadApk ? "Download & Verify APK" : "View Release",
                        new DialogInterface.OnClickListener() {
                            @Override
                            public void onClick(DialogInterface dialog, int which) {
                                if (canDownloadApk) {
                                    downloadAndVerifyApkAsync(tag, htmlUrl, assetName, assetUrl, checksumsUrl,
                                            signatureUrl);
                                } else {
                                    openValidatedReleaseUrl(htmlUrl);
                                }
                            }
                        });
                builder.setNeutralButton("Later", null);
                builder.setNegativeButton("Disable Checks", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        setUpdateCheckDisabled(true);
                        showToast("Startup update checks disabled.");
                    }
                });
                builder.show();
            }
        });
    }

    private void downloadAndVerifyApkAsync(final String tag, final String htmlUrl,
                                           final String assetName, final String assetUrl,
                                           final String checksumsUrl, final String signatureUrl) {
        if (!updateInFlight.compareAndSet(false, true)) {
            showToast("Update operation already running…");
            return;
        }
        showToast("Downloading SHA256SUMS.txt and " + assetName + "…");
        updateExecutor.execute(new Runnable() {
            @Override
            public void run() {
                File apkFile = null;
                try {
                    byte[] sumsBytes = fetchAllowlistedHttps(
                            checksumsUrl, false, 5000, 15000, MAX_SUMS_BYTES, null);
                    byte[] sigBytes = fetchAllowlistedHttps(
                            signatureUrl, false, 5000, 15000, MAX_SIG_BYTES, null);

                    File updatesDir = new File(new File(getCacheDir(), "updates"), tag);
                    apkFile = new File(updatesDir, assetName);
                    if (apkFile.exists()) {
                        //noinspection ResultOfMethodCallIgnored
                        apkFile.delete();
                    }

                    fetchAllowlistedHttps(assetUrl, false, 15000, 120000, MAX_APK_BYTES, apkFile);

                    String problem = nativeUpdaterVerifyApkSignedSums(
                            apkFile.getAbsolutePath(), sumsBytes, sigBytes, assetName);
                    if (problem == null || !problem.isEmpty()) {
                        //noinspection ResultOfMethodCallIgnored
                        apkFile.delete();
                        showToast((problem == null ? "Update check failed." : problem)
                                + " Deleted the download.");
                        return;
                    }

                    final File stagedApk = apkFile;
                    runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            if (isFinishing() || isDestroyed()) {
                                return;
                            }
                            new AlertDialog.Builder(OutwarsActivity.this)
                                    .setTitle("Verified Update Ready")
                                    .setMessage("Verified " + assetName + " (signature and SHA-256 OK).\n\n"
                                            + "Staged in app cache:\n" + stagedApk.getAbsolutePath())
                                    .setPositiveButton("Open GitHub Release",
                                            new DialogInterface.OnClickListener() {
                                                @Override
                                                public void onClick(DialogInterface dialog, int which) {
                                                    openValidatedReleaseUrl(htmlUrl);
                                                }
                                            })
                                    .setNegativeButton("Close", null)
                                    .show();
                        }
                    });
                } catch (Exception e) {
                    if (apkFile != null && apkFile.exists()) {
                        //noinspection ResultOfMethodCallIgnored
                        apkFile.delete();
                    }
                    Log.e(TAG, "APK update download/verify failed", e);
                    showToast("Update download failed: " + e.getMessage());
                } finally {
                    updateInFlight.set(false);
                }
            }
        });
    }
}
