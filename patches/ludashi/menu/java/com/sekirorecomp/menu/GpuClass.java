package com.sekirorecomp.menu;

import android.os.Build;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Sekiro port (Menu): this device's GPU class, which picks the Auto preset (our notes 02 §5.2):
 *   1. the kgsl node's model (/sys/class/kgsl/kgsl-3d0/gpu_model, e.g. "Adreno740v2");
 *   2. else Build.SOC_MODEL through a table (SM8150 -> 640, SM8550 -> 740, SM8750 -> 830, ...);
 *   3. Mali by /dev/mali0, PowerVR by /dev/pvrsrvkm or a MediaTek MT* SoC;
 *   else unknown ("Safe").
 * Read once (a sysfs read: not on the UI thread the first time) and kept.
 */
final class GpuClass {
    enum Family { ADRENO, MALI, POWERVR, UNKNOWN }

    final Family family;
    final int adreno;      // e.g. 640, 740, 830; 0 when not an Adreno or not known
    final String name;     // "Adreno 740", "Mali", "this GPU"
    final String source;   // how it was found, for the log: "kgsl gpu_model Adreno740v2", "SoC SM8550", ...

    private GpuClass(Family family, int adreno, String name, String source) {
        this.family = family; this.adreno = adreno; this.name = name; this.source = source;
    }

    /** The Adreno series (6, 7, 8), 0 when not an Adreno. */
    int series() { return adreno / 100; }

    /** One line for the log and the Menu: "Adreno 7xx: kgsl gpu_model Adreno740v2". */
    String why() {
        String cls = family == Family.ADRENO ? (adreno > 0 ? "Adreno " + series() + "xx" : "Adreno")
            : family == Family.MALI ? "Mali" : family == Family.POWERVR ? "PowerVR" : "unknown GPU";
        return cls + ": " + source;
    }

    private static volatile GpuClass cached;

    static GpuClass get() {
        GpuClass g = cached;
        if (g != null) return g;
        g = detect();
        cached = g;
        return g;
    }

    /** For tests and test scripts: SEKMENU_GPU=Adreno640 in the app's environment stands in for the kgsl model. */
    private static GpuClass detect() {
        String model = System.getenv("SEKMENU_GPU");
        String from = "SEKMENU_GPU " + model;
        if (model == null || model.isEmpty()) {
            model = "";
            from = "kgsl gpu_model ";
            try (BufferedReader r = new BufferedReader(new FileReader("/sys/class/kgsl/kgsl-3d0/gpu_model"))) {
                String l = r.readLine();
                if (l != null) model = l.trim();
            } catch (Exception ignored) {}
            from += model;
        }
        Matcher m = Pattern.compile("(?i)Adreno\\s*(\\d)(\\d\\d)").matcher(model);
        if (m.find()) {
            int a = Integer.parseInt(m.group(1) + m.group(2));
            return new GpuClass(Family.ADRENO, a, "Adreno " + a, from);
        }
        String soc = Build.VERSION.SDK_INT >= 31 && Build.SOC_MODEL != null ? Build.SOC_MODEL.toUpperCase(Locale.ROOT) : "";
        int a = socAdreno(soc);
        if (a > 0) return new GpuClass(Family.ADRENO, a, "Adreno " + a, "SoC " + soc);
        if (new File("/dev/mali0").exists()) return new GpuClass(Family.MALI, 0, "Mali", "/dev/mali0");
        if (new File("/dev/pvrsrvkm").exists()) return new GpuClass(Family.POWERVR, 0, "PowerVR", "/dev/pvrsrvkm");
        if (soc.startsWith("MT")) return new GpuClass(Family.POWERVR, 0, "PowerVR", "SoC " + soc);
        if (new File("/dev/kgsl-3d0").exists()) return new GpuClass(Family.ADRENO, 0, "Adreno", "/dev/kgsl-3d0, model not readable");
        return new GpuClass(Family.UNKNOWN, 0, "this GPU", soc.isEmpty() ? "no GPU model found" : "SoC " + soc);
    }

    /** Qualcomm SoC -> its Adreno (the common gaming SoCs; others fall through to the device nodes). */
    static int socAdreno(String soc) {
        if (soc.isEmpty()) return 0;
        String[][] table = {
            {"SM8850", "840"}, {"SM8750", "830"}, {"SM8735", "825"}, {"SM8650", "750"}, {"SM8635", "735"},
            {"SM8550", "740"}, {"SM8475", "730"}, {"SM8450", "730"}, {"SM7675", "732"}, {"SM7550", "720"},
            {"SM7475", "725"}, {"SM8350", "660"}, {"SM8250", "650"}, {"SM8150", "640"}, {"SM7325", "642"},
            {"SM7250", "620"}, {"SM7150", "618"}, {"SM6375", "619"}, {"QCS8550", "740"}, {"SDM845", "630"},
        };
        for (String[] e : table) if (soc.startsWith(e[0])) return Integer.parseInt(e[1]);
        return 0;
    }
}
