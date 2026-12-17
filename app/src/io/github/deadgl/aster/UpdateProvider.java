// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.List;

/** Read-only, one URI grant per verified update. No paths or partial downloads are shared. */
public final class UpdateProvider extends ContentProvider {
    private static final String AUTHORITY = UpdatePackage.PACKAGE + ".updates";
    private static final String MIME = "application/vnd.android.package-archive";

    static File directory(Context context) {
        return new File(context.getCacheDir(), "updates");
    }

    static File apk(Context context, String hash) {
        return new File(directory(context), hash + ".apk");
    }

    private static Uri uri(String hash) {
        return new Uri.Builder().scheme("content").authority(AUTHORITY)
                .appendPath(hash).appendPath(UpdatePackage.NAME).build();
    }

    @SuppressWarnings("deprecation")
    static Intent installer(UpdatePackage update) {
        return new Intent(Intent.ACTION_INSTALL_PACKAGE).setDataAndType(uri(update.hash), MIME)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                .putExtra(Intent.EXTRA_RETURN_RESULT, true);
    }

    private File resolve(Uri uri) throws FileNotFoundException {
        List<String> parts = uri.getPathSegments();
        if (parts.size() != 2 || !parts.get(0).matches("[0-9a-f]{64}") || !uri.equals(uri(parts.get(0))))
            throw new FileNotFoundException();
        File f = apk(getContext(), parts.get(0));
        if (!f.isFile() || java.nio.file.Files.isSymbolicLink(f.toPath())) throw new FileNotFoundException();
        return f;
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return MIME; }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new SecurityException("Read only");
        return ParcelFileDescriptor.open(resolve(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] args, String order) {
        File file;
        try {
            file = resolve(uri);
        } catch (FileNotFoundException gone) {
            return null;
        }
        if (projection == null) projection = new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        List<String> names = new ArrayList<>();
        List<Object> values = new ArrayList<>();
        for (String column : projection) {
            if (OpenableColumns.DISPLAY_NAME.equals(column)) values.add(UpdatePackage.NAME);
            else if (OpenableColumns.SIZE.equals(column)) values.add(file.length());
            else continue;
            names.add(column);
        }
        MatrixCursor result = new MatrixCursor(names.toArray(new String[0]));
        result.addRow(values.toArray());
        return result;
    }

    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String where, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues values, String where, String[] args) {
        throw new UnsupportedOperationException();
    }
}
