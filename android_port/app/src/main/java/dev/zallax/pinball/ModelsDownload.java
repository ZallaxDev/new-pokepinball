package dev.zallax.pinball;

import android.util.Log;

import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * One request of the 3D models' file, with Android's own HTTPS and
 * certificates, for switch_port/include/nx_http.h (android_platform.c calls
 * it, on the download's thread). The connection is on another thread, because
 * a wait for the network cannot be broken off: here nothing waits for more
 * than a moment, and "Stop" answers at once.
 */
public final class ModelsDownload implements Runnable {
    private static final int REDIRECTIONS = 8;
    private static final long MOMENT_MS = 200;
    private static final byte[] END = new byte[0];
    private static final byte[] LOST = new byte[0];

    private final String address;
    private final boolean test;
    private final long wanted;
    private final ArrayBlockingQueue<byte[]> blocks = new ArrayBlockingQueue<>(4);
    private volatile boolean closed;

    /** The answer, after the first block (empty): its status, the place of its
     *  first byte, the whole file's size (-1: not said). */
    public int status;
    public long from;
    public long size = -1;

    ModelsDownload(String address, long from, boolean test) {
        this.address = address;
        this.wanted = from;
        this.test = test;
        Thread thread = new Thread(this, "models-http");
        thread.setDaemon(true);
        thread.start();
    }

    /** What has come, at most 64 KiB. Null: nothing yet, ask again. */
    public byte[] next() {
        try {
            return blocks.poll(MOMENT_MS, TimeUnit.MILLISECONDS);
        } catch (InterruptedException e) {
            return null;
        }
    }

    /** Of an empty block: 0 the answer is here, 1 no more to come, 2 the connection was lost. */
    public int meaning(byte[] block) {
        return block == END ? 1 : block == LOST ? 2 : 0;
    }

    public void close() {
        closed = true;
        blocks.clear(); // (its thread may be waiting for room)
    }

    private void give(byte[] block) throws IOException {
        try {
            while (!closed) {
                if (blocks.offer(block, MOMENT_MS, TimeUnit.MILLISECONDS)) {
                    return;
                }
            }
        } catch (InterruptedException e) {
            // As if closed.
        }
        throw new IOException("stopped");
    }

    @Override
    public void run() {
        HttpURLConnection connection = null;
        byte[] last = LOST;
        try {
            connection = connect();
            boolean file = status == 200 || status == 206;
            give(new byte[0]);
            if (file) {
                InputStream stream = connection.getInputStream();
                byte[] buffer = new byte[64 * 1024];
                int n;
                while ((n = stream.read(buffer)) >= 0) {
                    if (n > 0) {
                        give(java.util.Arrays.copyOf(buffer, n));
                    }
                }
            }
            last = END;
        } catch (IOException | RuntimeException e) {
            if (!closed) {
                Log.i("new-pokepinball", "download: " + e);
            }
        } finally {
            if (connection != null) {
                connection.disconnect();
            }
        }
        try {
            give(last);
        } catch (IOException e) {
            // Nobody is waiting for it.
        }
    }

    private HttpURLConnection connect() throws IOException {
        URL url = new URL(address);
        for (int i = 0; i < REDIRECTIONS && !closed; i++) {
            if (!url.getProtocol().equals("https") && !(test && url.getProtocol().equals("http"))) {
                throw new IOException("not https");
            }
            HttpURLConnection connection = (HttpURLConnection) url.openConnection();
            connection.setInstanceFollowRedirects(false);
            connection.setConnectTimeout(20000);
            connection.setReadTimeout(30000);
            connection.setRequestProperty("User-Agent", "models-download/1");
            // As it is, not compressed on the way: its size and its places are the file's.
            connection.setRequestProperty("Accept-Encoding", "identity");
            if (wanted > 0) {
                connection.setRequestProperty("Range", "bytes=" + wanted + "-");
            }
            status = connection.getResponseCode();
            String next = connection.getHeaderField("Location");
            if (status < 300 || status >= 400 || next == null) {
                size = connection.getContentLengthLong();
                String range = connection.getHeaderField("Content-Range");
                if (status == 206 && range != null && range.startsWith("bytes ")) {
                    from = Long.parseLong(range.substring(6, range.indexOf('-')));
                    String whole = range.substring(range.indexOf('/') + 1);
                    size = whole.equals("*") ? -1 : Long.parseLong(whole);
                }
                return connection;
            }
            connection.disconnect();
            url = new URL(url, next);
        }
        throw new IOException("too many redirections");
    }
}
