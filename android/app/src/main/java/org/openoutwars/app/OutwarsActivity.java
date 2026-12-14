package org.openoutwars.app;

import android.content.ContentResolver;
import android.content.Intent;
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

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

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
    private static final int REQ_PICK_FOLDER  = 4101;
    private static final int REQ_PICK_ARCHIVE = 4102;

    private final ExecutorService ioExecutor = Executors.newSingleThreadExecutor();
    private TouchOverlayView touchOverlay;
    private int currentVisualMode = 1; /* 0=Classic SW, 1=Classic D3D, 2=Enhanced */

    public static native void nativeSetDataDir(String internalFilesDir);
    public static native void nativeOnAssetPathSelected(String localPath);
    public static native void nativeSetTouchInput(int actionsMask, float lookDx, float lookDy);
    public static native void nativeSelectVisualMode(int mode);
    public static native String nativeUpdaterGetVersion();
    public static native String nativeUpdaterEvaluateReleaseJson(String releaseJson, boolean prerelease);
    public static native boolean nativeUpdaterVerifyApkSha256Sums(String apkPath, String sumsText, String assetName);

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
    }

    @Override
    protected void onDestroy() {
        ioExecutor.shutdownNow();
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

        bar.addView(btnFolder);
        bar.addView(btnArchive);
        bar.addView(btnMode);
        bar.addView(btnTouch);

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
}
