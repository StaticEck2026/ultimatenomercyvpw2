// The editor's activity: the Rust editor runs in the NativeActivity (libmove_editor.so, android_main); this adds what
// it needs of Android's own: the system file picker (pick: the file chosen is copied into the app's folder, picked/<what>/,
// and a note left beside it, picked/<what>.done, which the editor looks for) and the Downloads folder (saveToDownloads: a
// file or a folder copied into Downloads/UNM Move Editor, then a note, saved.done).
package com.unm.moveeditor;

import android.app.NativeActivity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.MediaStore;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

public class MainActivity extends NativeActivity {
    private static final String FOLDER = "UNM Move Editor";

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (Build.VERSION.SDK_INT >= 23 && Build.VERSION.SDK_INT < 29
                && checkSelfPermission("android.permission.WRITE_EXTERNAL_STORAGE") != 0) {
            requestPermissions(new String[] { "android.permission.WRITE_EXTERNAL_STORAGE" }, 1);
        }
    }

    /** called from the editor (any thread): the system's picker, for a ROM (1) or a move file (2) */
    public void pick(final int what) {
        runOnUiThread(new Runnable() {
            public void run() {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                try {
                    startActivityForResult(i, what);
                } catch (Exception e) {
                    note(new File(getFilesDir(), "saved.done"), "No file picker on this device: " + e);
                }
            }
        });
    }

    @Override
    protected void onActivityResult(final int what, int result, final Intent data) {
        super.onActivityResult(what, result, data);
        if ((what != 1 && what != 2) || result != RESULT_OK || data == null || data.getData() == null) return;
        final Uri uri = data.getData();
        new Thread(new Runnable() {
            public void run() {
                File dir = new File(new File(getFilesDir(), "picked"), Integer.toString(what));
                deleteTree(dir);
                dir.mkdirs();
                String name = safeName(displayName(uri), what == 1 ? "rom.z64" : "move.nmmove");
                try (InputStream in = getContentResolver().openInputStream(uri);
                     OutputStream out = new FileOutputStream(new File(dir, name))) {
                    copy(in, out);
                    note(new File(new File(getFilesDir(), "picked"), what + ".done"), name);
                } catch (Exception e) {
                    note(new File(getFilesDir(), "saved.done"), "Couldn't read the file: " + e.getMessage());
                }
            }
        }).start();
    }

    /** called from the editor: a file or folder copied into Downloads/UNM Move Editor, in the background */
    public void saveToDownloads(final String path) {
        new Thread(new Runnable() {
            public void run() {
                File src = new File(path);
                int[] n = new int[] { 0 };
                try {
                    String base = src.isDirectory() ? src.getName() : "";
                    save(src, base, n);
                    note(new File(getFilesDir(), "saved.done"), "Saved " + n[0] + " file(s) to Downloads/" + FOLDER
                            + (base.isEmpty() ? "" : "/" + base));
                } catch (Exception e) {
                    note(new File(getFilesDir(), "saved.done"), "Saved " + n[0] + " file(s), then: " + e.getMessage());
                }
            }
        }).start();
    }

    private void save(File f, String rel, int[] n) throws Exception {
        if (f.isDirectory()) {
            File[] kids = f.listFiles();
            if (kids == null) return;
            for (File k : kids) save(k, k.isDirectory() ? (rel.isEmpty() ? k.getName() : rel + "/" + k.getName()) : rel, n);
            return;
        }
        String sub = FOLDER + (rel.isEmpty() ? "" : "/" + rel);
        if (Build.VERSION.SDK_INT >= 29) {
            ContentResolver cr = getContentResolver();
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, f.getName());
            v.put(MediaStore.MediaColumns.MIME_TYPE, "application/octet-stream");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/" + sub);
            Uri u = cr.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            if (u == null) throw new Exception("Downloads refused " + f.getName());
            try (InputStream in = new FileInputStream(f); OutputStream out = cr.openOutputStream(u)) {
                copy(in, out);
            }
        } else {
            File dir = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS), sub);
            dir.mkdirs();
            try (InputStream in = new FileInputStream(f); OutputStream out = new FileOutputStream(new File(dir, f.getName()))) {
                copy(in, out);
            }
        }
        n[0]++;
    }

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) return c.getString(0);
        } catch (Exception e) {
            // (no name: one is made)
        }
        return null;
    }

    private static String safeName(String s, String otherwise) {
        if (s == null || s.isEmpty()) return otherwise;
        return s.replaceAll("[^A-Za-z0-9._() -]", "_");
    }

    private static void copy(InputStream in, OutputStream out) throws Exception {
        byte[] b = new byte[1 << 16];
        for (int r; (r = in.read(b)) > 0; ) out.write(b, 0, r);
    }

    private static void note(File f, String text) {
        try {
            f.getParentFile().mkdirs();
            File tmp = new File(f.getPath() + ".tmp");
            try (OutputStream out = new FileOutputStream(tmp)) {
                out.write(text.getBytes("UTF-8"));
            }
            tmp.renameTo(f);
        } catch (Exception e) {
            // (nothing more to do)
        }
    }

    private static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }
}
