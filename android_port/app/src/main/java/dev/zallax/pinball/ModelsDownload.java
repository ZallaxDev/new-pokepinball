package dev.zallax.pinball;

import android.util.Log;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.cert.CertPathValidatorException;
import java.security.cert.CertificateException;
import java.security.cert.CertificateExpiredException;
import java.security.cert.CertificateNotYetValidException;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Locale;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.SSLException;
import javax.net.ssl.SSLPeerUnverifiedException;

/**
 * One request of a file (the 3D models, an update), with Android's own HTTPS and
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
    private static final byte[] DATE = new byte[0];
    private static final long CLOCK_OFF_MS = 12 * 3600 * 1000L;
    private static final long SINCE_MS = 1796083200L * 1000; // 2026-12-01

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

    /** Of an empty block: 0 the answer is here, 1 no more to come, 2 the connection was lost,
     *  3 the certificate is not valid at this device's date. */
    public int meaning(byte[] block) {
        return block == END ? 1 : block == LOST ? 2 : block == DATE ? 3 : 0;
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
            if (!closed && blameClock(e)) {
                Log.i("new-pokepinball", "download: this device's date or time is wrong");
                last = DATE;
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

    /** A certificate refused: is it this device's clock? As NxHttp_BlameClock
     *  (nx_http.h): the host's own time is believed first. */
    private boolean blameClock(Throwable e) {
        boolean refused = false;
        boolean dates = false;
        for (Throwable t = e; t != null; t = t.getCause()) {
            refused |= t instanceof CertificateException || t instanceof CertPathValidatorException
                    || t instanceof SSLPeerUnverifiedException;
            dates |= t instanceof CertificateExpiredException || t instanceof CertificateNotYetValidException;
        }
        // (A name that is not the certificate's comes as an IOException of its own words.)
        refused |= e instanceof SSLException && String.valueOf(e.getMessage()).contains("Hostname");
        if (!refused) {
            return false;
        }
        long server = serverTime();
        long now = System.currentTimeMillis();
        if (server > 0) {
            return Math.abs(server - now) > CLOCK_OFF_MS;
        }
        return dates || now < SINCE_MS;
    }

    /** The Date of the host's answer over plain HTTP, -1 if there is none. By a
     *  socket: Android's HttpURLConnection refuses cleartext, and nothing but
     *  the time is asked nor taken. */
    private long serverTime() {
        try (Socket socket = new Socket()) {
            URL url = new URL(address);
            // (A test's port is kept: its server answers both on one.)
            int port = test && url.getPort() > 0 ? url.getPort() : 80;
            socket.connect(new InetSocketAddress(url.getHost(), port), 5000);
            socket.setSoTimeout(5000);
            socket.getOutputStream().write(("HEAD / HTTP/1.1\r\nHost: " + url.getHost()
                    + "\r\nUser-Agent: models-download/1\r\nConnection: close\r\n\r\n")
                    .getBytes(StandardCharsets.US_ASCII));
            BufferedReader answer = new BufferedReader(
                    new InputStreamReader(socket.getInputStream(), StandardCharsets.US_ASCII));
            for (int i = 0; i < 64 && !closed; i++) {
                String line = answer.readLine();
                if (line == null || line.isEmpty()) {
                    break;
                }
                if (line.regionMatches(true, 0, "Date:", 0, 5)) {
                    SimpleDateFormat format = new SimpleDateFormat("EEE, dd MMM yyyy HH:mm:ss zzz", Locale.US);
                    return format.parse(line.substring(5).trim()).getTime();
                }
            }
        } catch (IOException | ParseException | RuntimeException e) {
            Log.i("new-pokepinball", "download: no time from the server: " + e);
        }
        return -1;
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
