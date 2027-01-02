package io.github.felixayram.feditor;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import java.nio.charset.StandardCharsets;

/** The files of the picked folder, for the native side (app/saf.cpp). Called from any thread. */
final class Saf {
    static volatile ContentResolver resolver;
    static volatile Uri tree;
    private Saf() {}

    private static Uri doc(String id) { return DocumentsContract.buildDocumentUriUsingTree(tree, id); }

    static int open(String id, String mode) throws Exception {
        // ("w" alone does not empty the file since Android 10)
        try (ParcelFileDescriptor f = resolver.openFileDescriptor(doc(id), mode.equals("w") ? "wt" : mode)) {
            return f == null ? -1 : f.detachFd();
        }
    }
    static byte[] create(String parent, String name, boolean dir) throws Exception {
        Uri u = DocumentsContract.createDocument(resolver, doc(parent), dir ? DocumentsContract.Document.MIME_TYPE_DIR : "application/octet-stream", name);
        return u == null ? null : DocumentsContract.getDocumentId(u).getBytes(StandardCharsets.UTF_8);
    }
    static boolean remove(String id) throws Exception { return DocumentsContract.deleteDocument(resolver, doc(id)); }
    static byte[] rename(String id, String name) throws Exception {
        Uri u = DocumentsContract.renameDocument(resolver, doc(id), name);
        return (u == null ? id : DocumentsContract.getDocumentId(u)).getBytes(StandardCharsets.UTF_8);
    }
}
