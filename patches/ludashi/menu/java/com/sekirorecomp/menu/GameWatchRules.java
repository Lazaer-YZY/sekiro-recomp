package com.sekirorecomp.menu;

/** GameWatch's pure decisions (tested on the PC: tools/menu_test/GameWatchTest.java). */
final class GameWatchRules {
    private GameWatchRules() {}

    /** argv[0] of a Linux process: Wine sets it to the Windows path (C:\sek\game\sekiro.exe); true when its file name is {@code exe}. */
    static boolean isExe(String argv0, String exe) {
        if (argv0 == null) return false;
        int cut = Math.max(argv0.lastIndexOf('\\'), argv0.lastIndexOf('/'));
        return argv0.substring(cut + 1).equalsIgnoreCase(exe);
    }

    /** A line of the stub's exit records (our sek_exit.c) that says how the process ended. */
    static boolean isEndRecord(String line) {
        String t = line.trim();
        return t.startsWith("exit:") && (t.contains("ExitProcess, code") || t.contains("TerminateProcess on ourselves") || t.contains("unhandled exception"));
    }

    /** A line of the exit waiter (tools/exitwait): "... exitwait: sekiro.exe pid N ended: exit code 0x... (...)". */
    static boolean isWaiterEnd(String line) {
        return line.contains("exitwait: ") && line.contains(" ended: exit code ");
    }

    /** A clean quit: the game's own ExitProcess with code 0 (stub), or exit code 0 (waiter, when the stub has no record).
     *  Anything else, or no record (null), is unexpected. */
    static boolean clean(String record) {
        return record != null && (record.contains("ExitProcess, code 0,") || record.contains(" ended: exit code 0x00000000 "));
    }

    /** Free memory (MemAvailable, MiB) below which a game that ended without any record was most likely ended by Android for memory. */
    static final long OUT_OF_MEMORY_MIB = 450;

    /** True when nothing says how the game ended and memory was nearly gone in the last looks before it ({@code lowestMiB}; <= 0: unknown). */
    static boolean outOfMemory(String record, long lowestMiB) { return record == null && lowestMiB > 0 && lowestMiB < OUT_OF_MEMORY_MIB; }

    /** MemAvailable of /proc/meminfo in MiB, or 0. */
    static long availableMiB(String meminfo) {
        for (String l : meminfo.split("\n")) if (l.startsWith("MemAvailable:")) try { return Long.parseLong(l.replaceAll("[^0-9]", "")) / 1024; } catch (Exception e) { return 0; }
        return 0;
    }

    /** Could the game have written a file modified at {@code mtime} (ms)? Only while it ran: from {@code start} (a little
     *  before: the clocks of the look) to {@code end} (0 = still running or its end not seen, a little after: the game writes
     *  its options as it closes). No run known (start 0): yes, as before. 2026-12-24: a bench start's GraphicsConfig.xml was
     *  taken as the player's change (textures, depth of field and motion blur at Low on a test phone). */
    static boolean writtenWhileGameRan(long mtime, long start, long end) {
        if (start <= 0) return true;
        if (mtime < start - 10_000) return false;
        return end <= 0 || mtime <= end + 30_000;
    }

    /** Why a changed GraphicsConfig.xml is not taken, or null to take it. In doubt (the phone's clock moved, an odd file
     *  time, a broken run record) it is not taken: the launch then writes the Menu's values. */
    static String notTaken(long mtime, long start, long end, long now) {
        if (start <= 0) return null;                                       // no run known (GameWatch off): as before
        if (mtime <= 0) return "the file's time is unknown";
        if (mtime > now + 60_000) return "the file's time is in the future (the clock moved?)";
        if (start > now + 60_000) return "the last run starts in the future (the clock moved back?)";
        if (end > 0 && end < start) return "the run record ends before it starts";
        return writtenWhileGameRan(mtime, start, end) ? null : "written while the game was not running";
    }

    /** A sekiro.exe is this launch's game only if it started after the launch (2 s of clock slack). Seen on the S10: a frozen
     *  game left by a swipe was taken for the running one and the app closed itself at every start. Unknown start time (<= 0):
     *  not this launch's. */
    static boolean startedThisLaunch(long procStartMs, long launchMs) {
        return procStartMs > 0 && procStartMs >= launchMs - 2000;
    }

    /** A process's start in ms since the phone's boot from /proc/<pid>/stat field 22 (ticks since boot, sleep included; USER_HZ is 100 on
     *  Android's arm64 kernels). 0 when unknown. */
    static long startMs(long startTicks) { return startTicks > 0 ? startTicks * 10 : 0; }

    /** Field 22 of a /proc/<pid>/stat line (after the ')' of the name, which may hold spaces), or -1. */
    static long statStartTicks(String stat) {
        try { return Long.parseLong(stat.substring(stat.lastIndexOf(')') + 2).trim().split("\\s+")[19]); } catch (Exception e) { return -1; }
    }
}
