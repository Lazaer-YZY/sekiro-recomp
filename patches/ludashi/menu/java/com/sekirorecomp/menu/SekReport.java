package com.sekirorecomp.menu;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.os.Build;
import android.util.Log;

import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.Date;
import java.util.Locale;

/**
 * Sekiro port (Menu): Advanced > "Save report" (2026-12-22, for player reports from the phone). Writes one
 * text file, <game folder>/reports/sek_report_<date>_<time>.txt, with what a problem report needs: the app's version and
 * build, the phone's model, Android version and GPU, the Menu's settings and what they resolve to, the game's graphics file,
 * the recompiled code's state, and the tails of the app's own logs (files/sek/app.log, app.prev.log) and of this app's own
 * logcat (an app sees only its own lines). Nothing is sent: the player shares the file themself. No account, serial number,
 * phone number or location is read; paths are the game folder's.
 */
public final class SekReport {
    private SekReport() {}

    static final int LOG_LINES = 600, LOGCAT_LINES = 2500;
    /** At most this much of the end of any file is read (a large or growing log never slows or bloats the report). */
    static final long READ_MAX = 1 << 20;

    /** Writes the report; returns its file. Runs off the UI thread (logcat can take a second). */
    public static File write(Context c, String menuSummary) throws Exception {
        File dir = new File(gameFolder(c), "reports");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new java.io.IOException("cannot create " + dir);
        String stamp = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.ROOT).format(new Date());
        File f = new File(dir, "sek_report_" + stamp + ".txt");
        final String game = gameFolder(c).getAbsolutePath();
        try (Writer w = new ReportMask.Masked(new OutputStreamWriter(new FileOutputStream(f), StandardCharsets.UTF_8), game)) {
            w.write("Sekiro Recomp report " + stamp + "\n(Steam IDs, save folder numbers, e-mail, network and MAC addresses and paths outside the "
                + "game folder are masked; no account, serial number or location is read. Check the file before you send it.)\n\n");
            w.write("== app\n" + app(c) + "\n");
            w.write("== phone\n" + Build.MANUFACTURER + " " + Build.MODEL + " (" + Build.DEVICE + "), Android " + Build.VERSION.RELEASE
                + " (SDK " + Build.VERSION.SDK_INT + "), SoC " + soc() + "\n");
            GpuClass g = GpuClass.get();
            w.write("GPU " + g.name + " (" + g.source + "), memory " + MenuPresets.ramMiB() + " MiB, cores "
                + Runtime.getRuntime().availableProcessors() + "\n\n");
            w.write("== Menu\n" + menuSummary + "\n");
            w.write(CoreLayout.layout().text() + "\n");
            section(w, "cores_test.txt", new File(c.getFilesDir(), "sek/cores_test.txt"), 60);
            section(w, "menu.ini", MenuSettings.file(c), LOG_LINES);
            File driveC = driveC(c);
            section(w, "GraphicsConfig.xml", SekMenuLaunch.graphicsFile(driveC), 200);
            section(w, "aot_status.txt", new File(driveC, "sek/aot_status.txt"), 200);
            // the last three runs' status files (app patch 0060 keeps them instead of deleting): an "AOT: exception" or
            // "FRAME CLOBBERED" line there is the recompiled code ending the game itself
            for (int i = 1; i <= 3; i++) {
                File old = new File(driveC, "sek/aot_status." + i + ".txt");
                if (old.isFile()) section(w, "aot_status." + i + ".txt (" + when(old) + ")", old, 200);
            }
            // the stub's exit records (our sek_exit.c, [stub] exit_log=1): "exit:" lines in steam_stub.log, or with the
            // stub's log off (a release) steam_stub_exit.log beside it, the last end only
            File launch = new File(driveC, "sek/game");
            matching(w, "steam_stub.log, exit records", new File(launch, "steam_stub.log"), "exit:", 200);
            File exitLog = new File(launch, "steam_stub_exit.log");
            if (exitLog.isFile()) section(w, "steam_stub_exit.log (" + when(exitLog) + ")", exitLog, 200);
            // a crash's record, set aside by the stub (after-0.2.3/stub ed3fc52, 3ff51ca5) before the next clean quit writes over steam_stub_exit.log
            File crashLog = new File(launch, "steam_stub_exit_crash.log");
            if (crashLog.isFile()) section(w, "steam_stub_exit_crash.log (" + when(crashLog) + ")", crashLog, 200);
            // the exit waiter's records (app patch 0061, SEK_EXITWAIT=1): sekiro.exe's full exit code, the last 40 lines
            File waitLog = new File(driveC, "sek/sek_exitwait.log");
            if (waitLog.isFile()) section(w, "sek_exitwait.log (" + when(waitLog) + ")", waitLog, 40);
            section(w, "aot_build.ini", new File(new File(c.getFilesDir(), "sek"), "aot_build.ini"), 100);
            section(w, "app.log (last " + LOG_LINES + " lines)", new File(new File(c.getFilesDir(), "sek"), "app.log"), LOG_LINES);
            section(w, "app.prev.log (last " + LOG_LINES + " lines)", new File(new File(c.getFilesDir(), "sek"), "app.prev.log"), LOG_LINES);
            keyLines(w, c, launch);
            w.write("== logcat, this app (last " + LOGCAT_LINES + " lines)\n");
            logcat(w, "main", LOGCAT_LINES);
            w.write("\n== logcat, crash buffer\n");
            logcat(w, "crash", 400);
        }
        Log.i(SekMenu.TAG, "report saved: " + f);
        return f;
    }

    /** The folder of the player's sekiro.exe (settings.json "exePath"), else the phone's Download folder. */
    static File gameFolder(Context c) {
        try {
            File s = new File(new File(c.getFilesDir(), "sek"), "settings.json");
            String exe = new JSONObject(new String(Files.readAllBytes(s.toPath()), StandardCharsets.UTF_8)).optString("exePath", "");
            File d = new File(exe).getParentFile();
            if (!exe.isEmpty() && d != null && d.isDirectory()) return d;
        } catch (Exception e) {
            Log.w(SekMenu.TAG, "report: game folder unknown (" + e + "), using Download");
        }
        return new File(android.os.Environment.getExternalStorageDirectory(), "Download");
    }

    private static File driveC(Context c) { return new File(c.getFilesDir(), "imagefs/home/xuser/.wine/drive_c"); }

    private static String app(Context c) {
        StringBuilder b = new StringBuilder();
        try {
            PackageInfo p = c.getPackageManager().getPackageInfo(c.getPackageName(), 0);
            b.append(c.getPackageName()).append(' ').append(p.versionName).append(" (").append(p.versionCode).append(")");
        } catch (Exception e) { b.append(c.getPackageName()).append(" version unknown"); }
        try (InputStream in = c.getAssets().open("sek/release.txt")) {
            b.append("; ").append(new String(readAll(in), StandardCharsets.UTF_8).trim().replace('\n', ' '));
        } catch (Exception e) { b.append("; not a release build"); }
        return b.toString();
    }

    private static String soc() {
        if (Build.VERSION.SDK_INT >= 31) return Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL;
        return Build.HARDWARE;
    }

    /** The file from READ_MAX before its end (the first, partial line is then skipped by the caller's line filter or shown cut). */
    private static InputStream tailStream(File f) throws java.io.IOException {
        InputStream in = new java.io.FileInputStream(f);
        long skip = f.length() - READ_MAX;
        while (skip > 0) { long n = in.skip(skip); if (n <= 0) break; skip -= n; }
        return in;
    }

    private static String when(File f) {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date(f.lastModified()));
    }

    /** The last {@code lines} lines of {@code f} that start with {@code prefix} (after spaces). */
    private static void matching(Writer w, String name, File f, String prefix, int lines) throws java.io.IOException {
        w.write("== " + name + "\n");
        if (!f.isFile()) { w.write("(none)\n\n"); return; }
        ArrayDeque<String> tail = new ArrayDeque<>();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(tailStream(f), StandardCharsets.UTF_8))) {
            for (String l; (l = r.readLine()) != null; ) { if (!l.trim().startsWith(prefix)) continue; tail.add(l); if (tail.size() > lines) tail.poll(); }
        }
        if (tail.isEmpty()) w.write("(no " + prefix + " lines)\n");
        for (String l : tail) w.write(l + "\n");
        w.write("\n");
    }

    private static void section(Writer w, String name, File f, int lines) throws java.io.IOException {
        w.write("== " + name + "\n");
        if (!f.isFile()) { w.write("(none)\n\n"); return; }
        ArrayDeque<String> tail = new ArrayDeque<>();
        // the game's GraphicsConfig.xml is UTF-16 with a byte-order mark: read it as such (it came out garbled as UTF-8)
        java.nio.charset.Charset cs = StandardCharsets.UTF_8;
        try (InputStream in = new java.io.FileInputStream(f)) {
            int b0 = in.read(), b1 = in.read();
            if ((b0 == 0xFF && b1 == 0xFE) || (b0 == 0xFE && b1 == 0xFF)) cs = StandardCharsets.UTF_16;
        }
        if (f.length() > READ_MAX) w.write("(the last " + (READ_MAX >> 10) + " KiB of " + (f.length() >> 10) + " KiB)\n");
        try (BufferedReader r = new BufferedReader(new InputStreamReader(tailStream(f), cs))) {
            for (String l; (l = r.readLine()) != null; ) { if (l.trim().isEmpty()) continue; tail.add(l); if (tail.size() > lines) tail.poll(); }
        }
        for (String l : tail) w.write(l + "\n");
        w.write("\n");
    }

    /** ReportKeys.KEY_LINES in the whole of this app's logcat (Wine's output there with SEK_WINELOG=1, tag SekWine), the app's logs and DXVK's
     *  own log files in the launch folder (*_d3d11.log, *_dxgi.log): the first 5 and the last 5 of each phrase per source. */
    private static void keyLines(Writer w, Context c, File launch) throws java.io.IOException {
        w.write("== key lines (whole logs)\n");
        java.util.List<String> found = new java.util.ArrayList<>();
        try {
            Process p = new ProcessBuilder("logcat", "-d", "-v", "time", "-b", "main").redirectErrorStream(true).start();
            try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) { ReportKeys.keys(r, "logcat", found); }
            p.waitFor();
        } catch (Exception e) { found.add("(logcat not readable: " + e + ")"); }
        java.util.List<File> files = new java.util.ArrayList<>();
        files.add(new File(new File(c.getFilesDir(), "sek"), "app.log"));
        files.add(new File(new File(c.getFilesDir(), "sek"), "app.prev.log"));
        // sekiro_d3d11.log / sekiro_dxgi.log (DXVK_LOG_PATH, set at launch) and the previous start's prev_* pair
        File[] dx = launch.listFiles((d, n) -> n.toLowerCase(Locale.ROOT).endsWith("_d3d11.log") || n.toLowerCase(Locale.ROOT).endsWith("_dxgi.log"));
        if (dx != null) java.util.Arrays.sort(dx);
        if (dx != null) files.addAll(java.util.Arrays.asList(dx));
        for (File f : files) {
            if (!f.isFile()) continue;
            try (BufferedReader r = new BufferedReader(new InputStreamReader(new java.io.FileInputStream(f), StandardCharsets.UTF_8))) { ReportKeys.keys(r, f.getName(), found); }
            catch (Exception e) { found.add("(" + f.getName() + " not readable: " + e + ")"); }
        }
        if (found.isEmpty()) w.write("(none of: " + String.join(", ", ReportKeys.KEY_LINES) + ")\n");
        for (String l : found) w.write(l + "\n");
        w.write("\n");
    }

    private static void logcat(Writer w, String buffer, int lines) throws java.io.IOException {
        try {
            Process p = new ProcessBuilder("logcat", "-d", "-v", "time", "-b", buffer, "-t", String.valueOf(lines))
                .redirectErrorStream(true).start();
            try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) {
                for (String l; (l = r.readLine()) != null; ) w.write(l + "\n");
            }
            p.waitFor();
        } catch (Exception e) {
            w.write("(logcat not readable: " + e + ")\n");
        }
    }

    private static byte[] readAll(InputStream in) throws java.io.IOException {
        java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
        byte[] b = new byte[4096];
        for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
        return o.toByteArray();
    }
}
