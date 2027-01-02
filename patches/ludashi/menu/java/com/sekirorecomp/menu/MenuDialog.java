package com.sekirorecomp.menu;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.Point;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Sekiro port (Menu): the Menu's window (our notes 02 §3-§9), its frame taken from another port's
 * CtrlDialog (which goes back to Lost Odyssey Recomp by freefrank, GPL-3.0; changed in December 2026): tabs in the standard order,
 * rows in two columns, the focused row's help and the pad's keys at the bottom with Cancel and Apply.
 * Pad: X (bottom face button, by position) chooses a row (then left/right change it) or presses it, Circle leaves a
 * chosen row or closes, L1/R1 tabs, Start applies; the d-pad moves in four directions past greyed and hidden rows.
 * Sekiro's rows and their stores: our notes §2.
 */
final class MenuDialog {
    private static final int PAUSE_AMBER = 0xFFFFB300;
    private static final String KEYS = "✕ choose   ◯ close   Start apply   L1 R1 tabs";
    private static final String KEYS_EDITING = "◀ ▶ change   ✕ ◯ done   Start apply   L1 R1 tabs";

    private final SekMenu m;
    private final Activity activity;
    private MenuSettings start;
    private final PatchStatus patches;
    private final GpuClass gpu;
    private final Point panel;
    private final File driveC;
    private final boolean aotAvailable, uiAssist, gsr2Available, lowMistAvailable;
    private final String menuButtonStart;

    MenuDialog(SekMenu m) {
        this.m = m;
        this.activity = m.activity;
        this.start = MenuSettings.load(activity);
        this.patches = PatchStatus.load(activity);
        this.gpu = GpuClass.get();
        this.panel = SekMenuLaunch.panel(activity);
        File d = null;
        try { d = m.host.prefixDriveC(); } catch (Throwable ignored) {}
        this.driveC = d != null ? d : SekMenuLaunch.driveC(activity, null);
        this.aotAvailable = SekMenuLaunch.aotAvailable(activity, driveC);
        this.uiAssist = SekMenuLaunch.uiAssist(driveC);
        this.gsr2Available = SekMenuLaunch.gsr2(driveC);
        this.lowMistAvailable = SekMenuLaunch.lowMist(driveC);
        // the game's options changed in this session (GraphicsConfig.xml) show in the Menu as set
        try {
            if (SekMenuLaunch.takeGameChanges(start, SekMenuLaunch.graphicsFile(driveC),
                    t -> resolved(t), GameWatch.lastRun(activity))) start.save(activity);
        } catch (Throwable e) {
            android.util.Log.w(SekMenu.TAG, "the game's options not read: " + e);
        }
        this.upscalerValues = gsr2Available ? new String[] {"auto", "bilinear", "sgsr", "gsr2"} : new String[] {"auto", "bilinear", "sgsr"};
        this.menuButtonStart = m.prefs.getString(SekMenu.MENU_BUTTON, "slides");
        this.controls = ControlsBridge.load(activity);
        this.secondAvailable = SecondBridge.available(activity);
        this.secondStart = secondAvailable && SecondBridge.isOn(activity);
    }

    /** What these settings give on this device, as the launch resolves them. */
    private MenuPresets.Resolved resolved(MenuSettings s) {
        return MenuPresets.resolve(SekMenuLaunch.forExe(s, patches), gpu, panel.x, panel.y, aotAvailable, uiAssist, gsr2Available);
    }

    private int dp(float v) { return MenuRows.dp(activity, v); }

    // ---- tabs of rows in two columns (as in another port) ----

    /** Rows shown or hidden together (an upscaler's rows below a scene that needs one); inside {@code parent}. */
    private static final class Box {
        final Box parent;
        boolean shown = true;
        Box(Box parent) { this.parent = parent; }
        boolean visible() { return shown && (parent == null || parent.visible()); }
    }

    private static final class Page {
        final String name;
        final List<View> views = new ArrayList<>();
        final List<Box> boxes = new ArrayList<>();
        TextView tab;
        Page(String name) { this.name = name; }
    }

    private final List<Page> pages = new ArrayList<>();
    private Page at;
    private Box in;
    private int current = -1;
    private LinearLayout left, right;
    private ScrollView scroll;
    private TextView hintLine, keysLine, pause, quit, apply, cancel;
    private TextView signature;      // left of Cancel: the project's public page (as another port's Menu, its patch 0553)
    private static final String SIGNATURE = "Lazaer-YZY";
    private static final String PROJECT_PAGE = "https://github.com/Lazaer-YZY/sekiro-recomp";
    private MenuRows.Choice editing;
    private Dialog dialog;
    private final List<View> laidOut = new ArrayList<>();

    private void page(String name) { at = new Page(name); in = null; pages.add(at); }

    private Box box(Box parent) { return in = new Box(parent); }

    private <T extends View> T add(T view) { at.views.add(view); at.boxes.add(in); return view; }

    private <T extends MenuRows.Row> T row(T row, String help) {
        row.help = help == null ? "" : help;
        row.activated = v -> hintLine.setText(((MenuRows.Row) v).help);
        row.setId(View.generateViewId());
        return add(row);
    }

    private void heading(String text) {
        TextView t = MenuRows.text(activity, text, 12, 0xFF9A9A9A);
        t.setLetterSpacing(0.04f);
        t.setPadding(dp(10), dp(8), 0, dp(2));
        add(t);
    }

    /** A list row over {@code values} (stored strings) named {@code names}; a stored value the list lacks shows as
     *  "Custom" and is kept unless another is chosen. */
    private MenuRows.Choice choice(String label, String[] values, String[] names, String stored, String help) {
        int sel = indexOf(values, stored);
        String[] items = names.clone();
        if (sel < 0) {
            items = java.util.Arrays.copyOf(names, names.length + 1);
            items[names.length] = "Custom";
            sel = names.length;
        }
        MenuRows.Choice c = row(new MenuRows.Choice(activity, label, items, sel), help);
        c.setOnChanged(this::refresh);
        return c;
    }

    /** The stored value of a {@link #choice}: its entry, or {@code was} for "Custom". */
    private static String value(MenuRows.Choice c, String[] values, String was) {
        int p = c.getSelectedItemPosition();
        return p >= 0 && p < values.length ? values[p] : was;
    }

    private MenuRows.Toggle toggle(String label, boolean on, String help) {
        MenuRows.Toggle t = row(new MenuRows.Toggle(activity, label, on), help);
        t.setOnChanged(this::refresh);
        return t;
    }

    /** The APK holds this asset (build switches such as SEK_SECOND_HIDE=0 in tools/android/sek_app_build.sh). */
    private boolean assetExists(String path) {
        try (java.io.InputStream in = activity.getAssets().open(path)) { return true; } catch (Exception e) { return false; }
    }

    private MenuRows.Action action(String label, String value, String help) {
        return row(new MenuRows.Action(activity, label, value), help);
    }

    private static int indexOf(String[] values, String v) {
        for (int i = 0; i < values.length; ++i) if (values[i].equals(v)) return i;
        return -1;
    }

    private TextView barButton(String text, int color) {
        TextView b = MenuRows.text(activity, text, 15, color);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(14), dp(8), dp(14), dp(8));
        b.setFocusable(true);
        b.setClickable(true);
        b.setBackground(MenuRows.rowBackground(activity));
        b.setId(View.generateViewId());
        b.setOnFocusChangeListener((v, has) -> { if (has) hintLine.setText(v == apply && apply.getText().toString().endsWith("restart")
            ? "Restarts the game: progress since the last autosave is lost." : ""); });
        return b;
    }

    // ---- the rows ----

    private static final String[] AUTO_ON_OFF = {"auto", "1", "0"};
    private static final String[] DISPLAY_VALUES = {"auto", "direct", "displayx", "classic"};
    private static final String[] DXVK_VALUES = {"auto", "new", "old"};
    private static final String[] PROMPT_VALUES = {"auto", "controller", "keyboard"};
    private static final String[] FPS_VALUES = {"auto", "30", "40", "60"};
    private static final String[] AOT_VALUES = {"auto", "on", "off"};
    private static final String[] OUTPUT_VALUES = {"auto", "1280x720", "1920x1080"};
    private static final String[] SCENE_VALUES = {"auto", "native", "640x360", "960x540", "1280x720"};
    private final String[] upscalerValues;   // GSR 2 only with a DXVK that has it
    private static final String[] QUALITY_VALUES = {"auto", "LOW", "MEDIUM", "HIGH", "MAX"};
    private static final String[] PRESET_VALUES = {"auto", "low", "medium", "high"};

    private String[] coreValues;
    private MenuRows.Action coreTest;
    private MenuRows.Choice cores, preset, fps, fill, aot, output, scene, hud, upscaler, quality, uiSoft, display, dxvk, menuButton, driver, prompts, lowMist;
    private String driverStart;          // gpu.driver as stored (our launcher settings), null without them
    private String[] driverValues;
    private MenuRows.Toggle fpsCounter, buildNote, belowLow, secondHud, secondHide;
    private MenuRows.Action driverAdd, driverRemove;   // 0094
    private boolean hideStart, artsStart;
    private MenuRows.Toggle secondArts;
    private final boolean secondAvailable, secondStart;   // our module (SecondBridge); live
    private MenuRows.Slider sharpness;
    private static final String[] SHOW_VALUES = {"auto", "on", "off"};
    private static final String[] VIBRATION_VALUES = {"0", "25", "50", "75", "100"};
    private final ControlsBridge controls;
    private MenuRows.Choice ctlShow, ctlVibration, ctlStyle;
    private String styleStart = "";
    private static final String[] STYLE_VALUES = {"thumb", "classic"};
    private MenuRows.Slider ctlSize, ctlOpacity, ctlCamera;
    private final MenuRows.Choice[] items = new MenuRows.Choice[MenuPresets.ITEMS.length];
    private static final int TEX = 0, AA = 1;   // MenuPresets.ITEMS: TextureQuality, Antialiasing
    private String lastAa, lastUp;               // Antialiasing and Upscaler as last seen: the later change wins
    private final String[][] itemValues = new String[MenuPresets.ITEMS.length][];
    private Box sceneBox, hudBox, sharpBox;
    private String[] sceneValues, outputValues;
    private int sharpStart;

    private String[] itemValuesFor(String item, boolean below) {
        if (item.equals("Antialiasing")) return new String[] {"auto", "OFF", "ON"};
        return below || MenuPresets.offIsPlain(item)
            ? new String[] {"auto", "LOW", "MEDIUM", "HIGH", "MAX", "DISABLE"} : new String[] {"auto", "LOW", "MEDIUM", "HIGH", "MAX"};
    }

    private static String[] names(String[] values) {
        String[] n = new String[values.length];
        for (int i = 0; i < values.length; ++i) n[i] = values[i].equals("auto") ? "Auto" : MenuPresets.levelLabel(values[i]);
        return n;
    }

    private void buildRows() {
        boolean sixteenNine = MenuPresets.sixteenNine(panel.x, panel.y);

        page("Performance");
        preset = choice("Preset", PRESET_VALUES, new String[] {"Auto", "Low", "Medium", "High"}, start.get(MenuSettings.PRESET),
            "Low, Medium and High set the rows that trade quality for speed. Low runs at 30 FPS, Medium and High at 40. High renders 720p, upscaled to the screen.");
        action("Use recommended settings", "", "Every preset row back to Auto.").setOnClickListener(v -> recommended());
        fps = choice("Frame rate", FPS_VALUES, new String[] {"Auto", "30 FPS", "40 FPS", "60 FPS"}, start.get(MenuSettings.FPS), "");
        aot = choice("Recompiled code (AOT)", AOT_VALUES, new String[] {"Auto", "On", "Off"}, start.get(MenuSettings.AOT),
            "The game's code recompiled ahead of time: faster than translating it while playing.");
        if (!aotAvailable || patches.missing("aot")) {
            aot.setEnabled(false);
            aot.help = patches.missing("aot") ? PatchStatus.NOT_FOUND : AotBuild.load(activity).busy()
                ? "Being recompiled for this phone: Game > Recompiled code shows how far it is."
                : "Not recompiled for this phone yet: see Game > Recompiled code.";
        }
        fpsCounter = toggle("FPS counter", start.on(MenuSettings.FPS_COUNTER), "");

        page("Image");
        fill = choice("Fill screen", AUTO_ON_OFF, new String[] {"Auto", "On", "Off"}, start.get(MenuSettings.FILL),
            "The picture fills a screen wider than 16:9. The HUD stays 16:9.");
        if (sixteenNine) { fill.setEnabled(false); fill.help = "This screen is 16:9: nothing to fill."; }
        else if (patches.missing("fill")) { fill.setEnabled(false); fill.help = PatchStatus.NOT_FOUND; }
        boolean tall = panel.y >= 1080;
        outputValues = tall ? OUTPUT_VALUES : new String[] {"auto", "1280x720"};
        output = choice("Output", outputValues,
            tall ? new String[] {"Auto", "1280×720", "1920×1080"} : new String[] {"Auto", "1280×720"}, start.get(MenuSettings.OUTPUT),
            uiAssist ? "The size the game is shown at, before the screen's own scaling."
                : "The size the game is shown at. A smaller Scene sets the whole frame in this build.");
        List<String> sv = new ArrayList<>(java.util.Arrays.asList(SCENE_VALUES));
        sceneValues = sv.toArray(new String[0]);
        String[] sceneNames = new String[sceneValues.length];
        for (int i = 0; i < sceneValues.length; ++i)
            sceneNames[i] = sceneValues[i].equals("auto") ? "Auto" : sceneValues[i].equals("native") ? "Native" : sceneValues[i].replace('x', '×');
        scene = choice("Scene", sceneValues, sceneNames, start.get(MenuSettings.SCENE),
            "The size the 3D scene renders at. Below the output it is upscaled.");
        if (patches.missing("scene")) { scene.setEnabled(false); scene.help = PatchStatus.NOT_FOUND; }
        sceneBox = box(null);
        hud = choice("HUD at screen resolution", AUTO_ON_OFF, new String[] {"Auto", "On", "Off"}, start.get(MenuSettings.HUD_NATIVE),
            "The HUD and menus drawn at the output size, sharp over the upscaled scene.");
        if (patches.missing("scene_ui")) { hud.setEnabled(false); hud.help = PatchStatus.NOT_FOUND; }
        else if (!uiAssist) { hud.setEnabled(false); hud.help = "Not in this build: the HUD renders at the scene size."; }
        hudBox = box(sceneBox);
        String[] upNames = new String[upscalerValues.length];
        for (int i = 0; i < upscalerValues.length; ++i) upNames[i] = i == 0 ? "Auto" : MenuPresets.upscalerName(upscalerValues[i]);
        upscaler = choice("Upscaler", upscalerValues, upNames, start.get(MenuSettings.UPSCALER), gsr2Available
            ? "GSR 2 builds a sharp, steady image over several frames (it uses the game's antialiasing). SGSR is cheaper."
            : "");
        sharpBox = box(hudBox);
        int sh = 10;
        try { if (!start.isAuto(MenuSettings.SHARPNESS)) sh = Math.round(Float.parseFloat(start.get(MenuSettings.SHARPNESS)) / 5f); }
        catch (NumberFormatException ignored) {}
        sharpStart = Math.max(0, Math.min(20, sh));
        sharpness = row(new MenuRows.Slider(activity, "Sharpness", 20, sharpStart, p -> (p * 5) + "%"), "");
        sharpness.setOnChanged(this::refresh);
        in = null;

        page("Quality");
        quality = choice("Quality settings", QUALITY_VALUES, new String[] {"Auto", "Low", "Medium", "High", "Max"},
            start.get(MenuSettings.QUALITY), "The game's own quality settings. Also in its options.");
        boolean below = start.on(MenuSettings.BELOW_LOW);
        for (int i = 0; i < items.length; ++i) {
            String item = MenuPresets.ITEMS[i];
            itemValues[i] = itemValuesFor(item, below);
            items[i] = choice(MenuPresets.ITEM_NAMES[i], itemValues[i], names(itemValues[i]), start.get(MenuSettings.GFX + item), "");
        }
        lowMist = choice("Low mist", AUTO_ON_OFF, new String[] {"Auto", "On", "Off"}, start.get(MenuSettings.LOW_MIST),
            "Thin mist over water and buildings. Off saves graphics work. Applies at the next game start.");
        // Hidden, not greyed, without a DXVK that has the switch (0.2.1 ships without it: "coming later")
        if (!lowMistAvailable) lowMist.setVisibility(View.GONE);
        items[TEX].help = "Auto follows this phone's memory (" + MenuPresets.textureWhy() + "). Textures use memory, little speed.";

        page("Controls");
        // the on-screen controller and the pad belong to the Controls module (ControlsBridge); greyed without it
        boolean ctl = controls != null;
        heading("On-screen controller");
        ctlShow = choice("Show", SHOW_VALUES, new String[] {"Auto", "On", "Off"}, ctl ? controls.show : "auto",
            "The touch controller. Auto shows it while no pad is connected.");
        styleStart = ctl ? ControlsBridge.style(activity) : "";
        ctlStyle = choice("Layout", STYLE_VALUES, new String[] {"Thumb arc", "Classic"}, styleStart.isEmpty() ? "thumb" : styleStart,
            "Thumb arc: LB and RB side by side (a touch between them presses both; slide from one to the other to add it). "
            + "Changing it starts from that layout's default.");
        MenuRows.Action editLayout = action("Edit layout", "", "Move and size each button.");
        ctlSize = row(new MenuRows.Slider(activity, "Size", 16, ctl ? (controls.size - 60 + 2) / 5 : 8, p -> (60 + p * 5) + "%"),
            "The whole controller's size.");
        ctlOpacity = row(new MenuRows.Slider(activity, "Opacity", 15, ctl ? (controls.opacity - 25 + 2) / 5 : 15, p -> (25 + p * 5) + "%"), "");
        ctlCamera = row(new MenuRows.Slider(activity, "Camera speed", 11, ctl ? (controls.camera - 25 + 12) / 25 : 3, p -> (25 + p * 25) + "%"),
            "How far the camera turns for a swipe.");
        menuButton = choice("Menu button", new String[] {"slides", "hidden"}, new String[] {"Slides away", "Hidden"},
            menuButtonStart, "Back or Select+Start also open the menu.");
        heading("Controller");
        MenuRows.Action remap = action("Remap buttons", ctl ? ControlsBridge.remapSummary(activity) : "", "Which game input each pad button sends.");
        MenuRows.Action faces = action("Face buttons", FaceButtonCheck.summary(m), "Check the order again.");
        faces.setOnClickListener(v -> FaceButtonCheck.show(m, () -> faces.setValue(FaceButtonCheck.summary(m))));
        prompts = choice("Button prompts", PROMPT_VALUES, new String[] {"Auto", "Controller", "Keyboard"}, start.get(MenuSettings.PROMPTS),
            "The game's button icons (its own Controls Guide option). Auto: controller icons, unless a keyboard is the only input.");
        ctlVibration = choice("Vibration", VIBRATION_VALUES, new String[] {"Off", "25%", "50%", "75%", "100%"},
            ctl ? String.valueOf(Math.round(controls.vibration / 25f) * 25) : "100", "");
        if (!ctl) {
            for (MenuRows.Row r : new MenuRows.Row[] {ctlShow, ctlStyle, editLayout, ctlSize, ctlOpacity, ctlCamera, remap, ctlVibration}) {
                r.setEnabled(false);
                r.help = "Not in this build.";
            }
        } else {
            editLayout.setOnClickListener(v -> {
                final int here = current;
                dialog.dismiss();
                if (!ControlsBridge.editLayout(() -> { m.reopenTab = here; m.open(); })) Toast.makeText(activity, "The controller is not running.", Toast.LENGTH_SHORT).show();
            });
            remap.setOnClickListener(v -> {
                if (!ControlsBridge.remapButtons(activity, () -> remap.setValue(ControlsBridge.remapSummary(activity))))
                    Toast.makeText(activity, "The controller is not running.", Toast.LENGTH_SHORT).show();
            });
        }

        // Second screen (02 §4 tab 5): only while a second display is attached and our module is in the build
        if (secondAvailable) {
            page("Second screen");
            secondHud = toggle("HUD on second screen", secondStart,
                "Health, posture, prosthetic and items on the other screen. Changes at once.");
            if (SecondBridge.hasHide() && !assetExists("sek/no_second_hide")) {   // left out of a build whose stub cannot hide
                hideStart = SecondBridge.isHide(activity);
                secondHide = toggle("Hide HUD on main screen", hideStart,
                    "The game picture leaves out what the other screen shows. Only with HUD on second screen. Changes at once.");
                secondHide.setEnabled(secondStart);
            }
            if (SecondBridge.hasArts()) {   // our module with the two icons; an older stub reports neither, nothing breaks
                artsStart = SecondBridge.isArts(activity);
                secondArts = toggle("Combat art and ninjutsu", artsStart, "The combat art and the ninjutsu in use on the other "
                    + "screen as well. With Hide HUD on main screen, their two icons leave the game picture as well.");
                secondArts.setEnabled(secondStart);
            }
        }

        page("Game");
        File gameDir = null;
        try { gameDir = m.host.gameDir(); } catch (Throwable ignored) {}
        action("Game folder", gameDir != null ? gameDir.getName() + (onCard(gameDir) ? " (SD card)" : "") : "Not chosen",
            gameDir != null ? gameDir.getPath() : "");
        String[] savesPlace = savesPlace();   // the launcher's choice at this start (patch 0076): next to the exe, or the phone's storage
        if (savesPlace != null) action("Saves folder", savesPlace[0], savesPlace[1]);
        final SaveTransfer saves = new SaveTransfer(m, () -> dialog.dismiss());
        action("Import a save", "", "From your PC (S0000.sl2 in %APPDATA%\\Sekiro) or a copy made here. The save you have now is kept in saves/backup.").setOnClickListener(v -> saves.pickImport());
        action("Export the save", "", "A copy of your save, wherever you choose: to keep, or for this app on another device.").setOnClickListener(v -> saves.export());
        action("Export for the PC", "", "A copy for the PC game, with your own Steam number in it.").setOnClickListener(v -> saves.exportForPc());
        action("Game build", patches.summary(), "Which of the port's patches this exe has.").setOnClickListener(v -> buildPage());
        final AotBuild aotState = AotBuild.load(activity);
        action("Recompiled code", aotState.summary(), aotState.help());
        buildNote = toggle("Rebuild note on screen", start.buildNote(), "A small line at the top right of the game until its code is wholly rebuilt. Changes at once.");
        String[] why = {""};
        boolean canBuild = AotBuild.canBuild(activity, why);
        // "Try again" goes on from where a build stopped (no rebuild: the finished parts stay), so it comes first
        final boolean retry = aotState.retry();
        final boolean rebuild = !retry && (aotState.rebuild() || aotState.newerTool() || aotState.needsRebuild());
        final String buildName = retry ? "Try again" : aotState.needsRebuild() ? "Rebuild needed"
            : aotState.newerTool() ? "Rebuild (faster version available)"
            : rebuild ? "Rebuild" : "Build now";
        // a rebuild over a complete, working library keeps it in use until the new one is installed (app patch 0052)
        final String meanwhile = rebuild && !aotState.needsRebuild() && aotState.state().equals("built") ? " Until then the game uses the current version." : "";
        MenuRows.Action build = action(buildName, "", canBuild
            ? "Recompiles the game's code on this phone. It starts when you quit the game; the game runs as now until the build is done." : why[0]);
        if (!canBuild || aotState.busy()) build.setEnabled(false);
        build.setOnClickListener(v -> m.confirm(rebuild ? "Rebuild the recompiled code?" : "Build the recompiled code?",
            "It starts when you quit the game and takes a while, best on the charger. The game uses it from the next start after that." + meanwhile,
            rebuild ? "Rebuild" : retry ? "Try again" : "Build",
            () -> {
                String no = AotBuild.request(activity, rebuild);
                Toast.makeText(activity, no == null ? "Building in the background." : no, Toast.LENGTH_LONG).show();
            }));
        action("Restart game", "", "Any unsaved progress will be lost.").setOnClickListener(v ->
            m.confirm("Restart Sekiro?", "Any unsaved progress will be lost.", "Restart", () -> { dialog.dismiss(); m.host.restartGame(); }));

        page("Advanced");
        display = choice("Display method", DISPLAY_VALUES, new String[] {"Auto", "Direct", "DisplayX", "Classic"}, start.get(MenuSettings.DISPLAY),
            "Direct reacts fastest to your buttons. DisplayX shows frames evenly. Classic is the older way: choose it if the picture is wrong or missing. Takes effect at the next start.");
        final int coreKind = CoreLayout.kind();
        coreValues = coreKind == 2 ? new String[] {"auto", "one", "two", "off"} : new String[] {"auto", "one", "off"};
        cores = choice("Fastest core for the game", coreValues, coreKind == 2 ? new String[] {"Auto", "One core", "Two cores", "Off"} : new String[] {"Auto", "On", "Off"},
            start.get(MenuSettings.CORES), coreKind == 0 ? "Not for this phone: its cores do not suit this."
            : "Keeps the phone's fastest core free for the game's main work, for steadier frames. Takes effect at the next start.");
        coreTest = action("Core test", CoreLayout.testText(activity), "Finds out whether that helps on this phone: close the Menu and play for about "
            + (coreKind == 2 ? "4" : "3") + " minutes, without menus or loading. Auto then follows the result.");
        coreTest.setOnClickListener(v -> {
            boolean ok = CoreLayout.askTest(activity);
            Toast.makeText(activity, ok ? "Close the Menu and play: the test starts by itself." : "The test needs the game running, and only one at a time.", Toast.LENGTH_LONG).show();
        });
        if (coreKind == 0) { cores.setEnabled(false); coreTest.setEnabled(false); }
        dxvk = choice("DXVK", DXVK_VALUES, new String[] {"Auto", "New", "Old (" + DxvkChoice.OLD_VERSION + ")"}, start.get(MenuSettings.DXVK),
            "Turns the game's graphics into Vulkan. Old asks less of the phone's driver, but looks coarser and stutters more: for phones where New shows nothing. Takes effect at the next start.");
        uiSoft = choice("CPU-drawn menus", AUTO_ON_OFF, new String[] {"Auto", "On", "Off"}, start.get(MenuSettings.UI_SOFTWARE),
            "Menus drawn by the CPU. Try it if they look scrambled.");
        driverStart = DriverBridge.load(activity);
        driverValues = DriverBridge.values(gpu, GpuDrivers.added(activity));
        String[] driverNames = driverNames(driverValues);
        driver = choice("GPU driver", driverValues, driverNames, driverStart == null ? "auto" : driverStart,
            driverStart == null ? "Not in this build." : "Change it only if the game crashes or draws wrong. Applies when you next start the game.");
        if (driverStart == null) driver.setEnabled(false);
        driverAdd = action("Add a GPU driver", "", "Pick a driver zip (AdrenoTools format) made for this phone's GPU. It is then added to the GPU driver list. "
            + "A wrong one can stop the game from starting; the app then offers Auto again.");
        driverAdd.setOnClickListener(v -> pickDriver());
        driverRemove = action("Remove an added driver", "", "");
        driverRemove.setOnClickListener(v -> removeDriver());
        if (driverStart == null) driverAdd.setEnabled(false);
        action("Winlator settings", "", "Winlator's own tools: keyboard, task manager. Changes there can stop the game from "
            + "starting, and a CPU list with fewer cores can make it crash in loading screens; Back returns here.")
            .setOnClickListener(v -> drawer());
        MenuRows.Action report = action("Save report", "", "Writes a text file to the game folder's reports folder: versions, GPU, "
            + "settings and recent logs, with Steam IDs, addresses and other folders masked. Nothing is sent.");
        report.setOnClickListener(v -> saveReport(report));
        if (AboutPage.available(activity)) action("About and licences", "", "Who made what this app is built on, and where the source code is.")
            .setOnClickListener(v -> AboutPage.show(activity));
        heading("Cuts below Low (experimental)");
        belowLow = toggle("Allow Off for every item", below, "Not available in this version.");
        belowLow.setEnabled(false);   // we decide cuts below Low from screenshots first; the room is kept
    }

    // ---- GPU drivers the player adds (0094) ----

    private static String[] driverNames(String[] values) {
        String[] n = new String[values.length];
        for (int i = 0; i < n.length; ++i) n[i] = i == 0 ? "Auto" : DriverBridge.name(values[i]);
        return n;
    }

    /** The added driver the GPU driver row shows now, or null. */
    private String shownDriver() {
        int p = driver.getSelectedItemPosition();
        return p < driverValues.length && GpuDrivers.isAdded(driverValues[p]) ? driverValues[p] : null;
    }

    /** The phone's file picker; the game stays paused behind the Menu meanwhile. */
    private void pickDriver() {
        try {
            androidx.activity.result.ActivityResultRegistry r = ((androidx.activity.ComponentActivity) activity).getActivityResultRegistry();
            final androidx.activity.result.ActivityResultLauncher<?>[] l = new androidx.activity.result.ActivityResultLauncher<?>[1];
            androidx.activity.result.ActivityResultLauncher<String[]> pick = r.register("sek_gpu_driver",
                new androidx.activity.result.contract.ActivityResultContracts.OpenDocument(), uri -> {
                    l[0].unregister();
                    SekMenu.immersive(activity);
                    if (uri != null) addDriver(uri);
                });
            l[0] = pick;
            try { pick.launch(new String[] {"*/*"}); }   // not only application/zip: some file apps give zips another type
            catch (RuntimeException e) { pick.unregister(); throw e; }
        } catch (Exception e) {
            android.util.Log.w(SekMenu.TAG, "no file picker: " + e);
            Toast.makeText(activity, "No file picker on this phone.", Toast.LENGTH_LONG).show();
        }
    }

    private void addDriver(android.net.Uri uri) {
        driverAdd.setEnabled(false);
        driverAdd.setValue("Adding...");
        new Thread(() -> {
            final GpuDrivers.Added a = GpuDrivers.add(activity, uri);
            final List<String> all = GpuDrivers.added(activity);
            activity.runOnUiThread(() -> {
                driverAdd.setValue("");
                driverAdd.setEnabled(true);
                listDrivers(all, a.id);
                Toast.makeText(activity, a.text, Toast.LENGTH_LONG).show();
            });
        }, "sek-driver").start();
    }

    private void removeDriver() {
        final String id = shownDriver();
        if (id == null) return;
        m.confirm("Remove this GPU driver?", id, "Remove", () -> {
            GpuDrivers.remove(activity, id);
            listDrivers(GpuDrivers.added(activity), null);
        });
    }

    /** The GPU driver row over the drivers there are now, showing {@code select}, else what it showed, else the stored one or Auto. */
    private void listDrivers(List<String> added, String select) {
        String was = select != null ? select : value(driver, driverValues, driverStart);
        driverValues = DriverBridge.values(gpu, added);
        int sel = indexOf(driverValues, was);
        if (sel < 0) sel = Math.max(0, indexOf(driverValues, driverStart));
        driver.items = driverNames(driverValues);
        driver.pos = sel;
        driver.show();
        refresh();
    }

    /** Advanced > Save report: written off the UI thread (logcat can take a second); the row then shows the file's name. */
    private void saveReport(MenuRows.Action row) {
        row.setValue("Saving...");
        String summary = "preset " + start.get(MenuSettings.PRESET) + "; " + gpu.name;
        try { summary = MenuPresets.describe(resolved(start)); }
        catch (Exception e) { android.util.Log.w(SekMenu.TAG, "report: settings not resolved: " + e); }
        final String menu = summary;
        new Thread(() -> {
            String shown;
            try { shown = "reports/" + SekReport.write(activity, menu).getName(); }
            catch (Exception e) { android.util.Log.w(SekMenu.TAG, "report not saved: " + e); shown = "Not saved"; }
            final String s = shown;
            activity.runOnUiThread(() -> {
                row.setValue(s);
                Toast.makeText(activity, s.equals("Not saved") ? "The report could not be saved." : "Saved in the game folder: " + s,
                    Toast.LENGTH_LONG).show();
            });
        }, "sek-report").start();
    }

    private void drawer() {
        dialog.dismiss();
        m.host.openDrawer();
    }

    private void buildPage() {
        AlertDialog d = new AlertDialog.Builder(activity, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Game build").setMessage(patches.details()).setPositiveButton("OK", null).create();
        m.padConfirm(d);
        SekMenu.showImmersive(d);
    }

    /** "Use recommended settings": every preset-driven row back to Auto (02 §4). */
    private void recommended() {
        for (MenuRows.Choice c : new MenuRows.Choice[] {preset, fps, fill, output, scene, hud, upscaler, quality}) c.setSelection(0);
        for (MenuRows.Choice c : items) c.setSelection(0);
        sharpness.setProgress(10);
        Toast.makeText(activity, "Selected: Apply to keep.", Toast.LENGTH_SHORT).show();
    }

    // ---- the choices as they stand, Auto labels, what shows ----

    private MenuSettings chosen() {
        MenuSettings s = start.copy();
        s.put(MenuSettings.PRESET, value(preset, PRESET_VALUES, start.get(MenuSettings.PRESET)));
        s.put(MenuSettings.FPS, value(fps, FPS_VALUES, start.get(MenuSettings.FPS)));
        s.put(MenuSettings.AOT, value(aot, AOT_VALUES, start.get(MenuSettings.AOT)));
        s.put(MenuSettings.FPS_COUNTER, fpsCounter.isChecked() ? "1" : "auto");
        s.put(MenuSettings.BUILD_NOTE, buildNote.isChecked() ? "auto" : "0");
        s.put(MenuSettings.FILL, value(fill, AUTO_ON_OFF, start.get(MenuSettings.FILL)));
        s.put(MenuSettings.OUTPUT, value(output, outputValues, start.get(MenuSettings.OUTPUT)));
        s.put(MenuSettings.SCENE, value(scene, sceneValues, start.get(MenuSettings.SCENE)));
        s.put(MenuSettings.HUD_NATIVE, value(hud, AUTO_ON_OFF, start.get(MenuSettings.HUD_NATIVE)));
        s.put(MenuSettings.UPSCALER, value(upscaler, upscalerValues, start.get(MenuSettings.UPSCALER)));
        if (sharpness.getProgress() != sharpStart) s.put(MenuSettings.SHARPNESS, sharpness.getProgress() == 10 ? "auto"
            : String.valueOf(sharpness.getProgress() * 5));
        s.put(MenuSettings.QUALITY, value(quality, QUALITY_VALUES, start.get(MenuSettings.QUALITY)));
        for (int i = 0; i < items.length; ++i) {
            String k = MenuSettings.GFX + MenuPresets.ITEMS[i];
            s.put(k, value(items[i], itemValues[i], start.get(k)));
        }
        s.put(MenuSettings.LOW_MIST, value(lowMist, AUTO_ON_OFF, start.get(MenuSettings.LOW_MIST)));
        s.put(MenuSettings.DISPLAY, value(display, DISPLAY_VALUES, start.get(MenuSettings.DISPLAY)));
        s.put(MenuSettings.CORES, value(cores, coreValues, start.get(MenuSettings.CORES)));
        s.put(MenuSettings.DXVK, value(dxvk, DXVK_VALUES, start.get(MenuSettings.DXVK)));
        s.put(MenuSettings.UI_SOFTWARE, value(uiSoft, AUTO_ON_OFF, start.get(MenuSettings.UI_SOFTWARE)));
        s.put(MenuSettings.PROMPTS, value(prompts, PROMPT_VALUES, start.get(MenuSettings.PROMPTS)));
        s.put(MenuSettings.BELOW_LOW, belowLow.isChecked() ? "1" : "auto");
        return s;
    }

    private boolean refreshing;

    private void refresh() {
        if (refreshing || dialog == null) return;
        refreshing = true;
        try {
            if (secondHide != null && secondHud != null) secondHide.setEnabled(secondHud.isChecked());
            if (secondArts != null && secondHud != null) secondArts.setEnabled(secondHud.isChecked());
            MenuSettings s = chosen();
            // GSR 2 needs the game's antialiasing: Antialiasing Off and Upscaler GSR 2 exclude each other, the later wins
            String aaNow = s.get(MenuSettings.GFX + "Antialiasing"), upNow = s.get(MenuSettings.UPSCALER);
            if (lastAa != null && upNow.equals("gsr2") && aaNow.equals("OFF")) {
                if (!aaNow.equals(lastAa)) upscaler.setSelection(0);   // AA turned off: the upscaler back to Auto (SGSR)
                else items[AA].setSelection(0);                         // GSR 2 chosen: AA back to Auto (On: GSR 2)
                s = chosen();
            }
            lastAa = s.get(MenuSettings.GFX + "Antialiasing");
            lastUp = s.get(MenuSettings.UPSCALER);
            MenuPresets.Resolved r = resolved(s);
            MenuPresets.Values v = MenuPresets.values(r.preset, gpu);
            double aspect = r.outH > 0 ? (double) r.outW / r.outH : 16.0 / 9.0;

            preset.relabel(0, "Auto (" + MenuPresets.levelName(MenuPresets.autoLevel(gpu, MenuPresets.ramMiB())) + ")");
            fps.relabel(0, "Auto (" + v.fps + " FPS)");
            fill.relabel(0, "Auto (" + (MenuPresets.fillAuto(v, panel.x, panel.y) && !patches.missing("fill") ? "On" : "Off") + ")");
            aot.relabel(0, "Auto (" + (aotAvailable ? "On" : "Off") + ")");
            int autoOut = MenuPresets.autoOutputH(v, MenuPresets.pictureH(panel.x, panel.y, r.fill));
            output.relabel(0, "Auto (" + MenuPresets.even(autoOut * aspect) + "×" + autoOut + ")");
            for (int i = 1; i < output.items.length && i < outputValues.length; ++i) {
                int h = MenuPresets.parseH(outputValues[i]);
                output.relabel(i, MenuPresets.even(h * aspect) + "×" + h);
            }
            int autoScene = v.sceneH;
            scene.relabel(0, "Auto (" + (autoScene > 0 && autoScene < autoOut ? MenuPresets.even(autoScene * aspect) + "×" + autoScene : "Native") + ")");
            for (int i = 0; i < sceneValues.length && i < scene.items.length; ++i) {
                int h = MenuPresets.parseH(sceneValues[i]);
                if (h > 0) scene.relabel(i, MenuPresets.even(h * aspect) + "×" + h);
            }
            hud.relabel(0, "Auto (" + (v.hudNative && uiAssist ? "On" : "Off") + ")");
            MenuSettings su = s.copy();
            su.put(MenuSettings.UPSCALER, "auto");
            upscaler.relabel(0, "Auto (" + MenuPresets.upscalerName(
                resolved(su).upscaler) + ")");
            quality.relabel(0, "Auto (" + MenuPresets.levelLabel(v.quality) + ")");
            boolean qAuto = s.isAuto(MenuSettings.QUALITY);
            boolean gsr2Runs = MenuPresets.gsr2Runs(r);
            for (int i = 0; i < items.length; ++i)
                items[i].relabel(0, gsr2Runs && MenuPresets.ITEMS[i].equals("Antialiasing") ? "Auto (On: GSR 2)"
                    : "Auto (" + MenuPresets.levelLabel(MenuPresets.itemAuto(v, qAuto, r.quality, MenuPresets.ITEMS[i])) + ")");
            items[AA].help = gsr2Runs ? "GSR 2 is the antialiasing here: it uses the game's antialiasing data and skips the game's own pass. Off switches the upscaler to SGSR."
                : r.scene() && r.hudNative && gsr2Available && "OFF".equals(r.items.get("Antialiasing")) ? "Off: the upscaler is SGSR (GSR 2 needs antialiasing On)." : "";
            display.relabel(0, "Auto (" + (SekMenuLaunch.directAuto(activity) ? "Direct" : MenuPresets.displayXAuto(gpu) ? "DisplayX" : "Classic") + ")");
            int coreAuto = MenuPresets.coresAuto(gpu, r.fps, CoreLayout.kind(), CoreLayout.tested(activity));
            cores.relabel(0, "Auto (" + (coreAuto == CoreRules.OFF ? "Off" : CoreLayout.kind() == 1 ? "On" : coreAuto == CoreRules.BOTH ? "Two cores" : "One core") + ")");
            dxvk.relabel(0, "Auto (" + (DxvkChoice.oldAuto(gpu, DxvkChoice.renderer(activity)) ? "Old" : "New") + ")");
            uiSoft.relabel(0, "Auto (" + (MenuPresets.uiSoftwareAuto(gpu) ? "On" : "Off") + ")");
            lowMist.relabel(0, "Auto (" + (MenuPresets.lowMistAuto(r.preset, s.get(MenuSettings.QUALITY)) ? "On" : "Off") + ")");
            prompts.relabel(0, "Auto (" + ("keyboard".equals(SekMenuLaunch.promptsAuto(activity)) ? "Keyboard" : "Controller") + ")");
            driver.relabel(0, "Auto (" + DriverBridge.name(DriverBridge.auto(gpu)) + ")");
            String gone = shownDriver();
            boolean inUse = gone != null && gone.equals(driverStart);
            driverRemove.setEnabled(gone != null && !inUse);
            driverRemove.help = inUse ? "This driver is in use: choose another and Apply first." : gone != null ? "Deletes " + gone + " from the app."
                : "Deletes a driver you added: choose it in GPU driver first.";
            ctlShow.relabel(0, "Auto (" + (ControlsBridge.autoShows() ? "On" : "Off") + ")");

            // "Off" for every item: the lists follow Advanced's toggle
            boolean below = belowLow.isChecked();
            for (int i = 0; i < items.length; ++i) {
                String[] want = itemValuesFor(MenuPresets.ITEMS[i], below);
                if (want.length == itemValues[i].length) continue;
                String was = value(items[i], itemValues[i], start.get(MenuSettings.GFX + MenuPresets.ITEMS[i]));
                itemValues[i] = want;
                int sel = indexOf(want, was);
                String[] n = names(want);
                if (sel < 0) { n = java.util.Arrays.copyOf(n, n.length + 1); n[want.length] = "Custom"; sel = want.length; }
                n[0] = "Auto (" + MenuPresets.levelLabel(MenuPresets.itemAuto(v, qAuto, r.quality, MenuPresets.ITEMS[i])) + ")";
                items[i].items = n;
                items[i].pos = sel;
                items[i].show();
            }

            sceneBox.shown = r.scene() || r.wholeFrame;   // without the assist the HUD row shows, greyed
            hudBox.shown = r.hudNative;
            sharpBox.shown = r.upscaler.equals("sgsr");
            relayout();

            List<String> changed = MenuSettings.changed(start, s);
            boolean restart = false;
            for (String k : changed) restart |= !MenuSettings.live(k);
            boolean running = false;
            try { running = m.host.gameRunning(); } catch (Throwable ignored) {}
            apply.setText(restart && running ? "Apply and restart" : "Apply");
        } finally {
            refreshing = false;
        }
    }

    private void doApply() {
        MenuSettings s = chosen();
        List<String> changed = MenuSettings.changed(start, s);
        String mb = value(menuButton, new String[] {"slides", "hidden"}, menuButtonStart);
        boolean prefsChanged = !mb.equals(menuButtonStart);
        if (prefsChanged) m.prefs.edit().putString(SekMenu.MENU_BUTTON, mb).apply();
        if (controls != null) {
            String cs = value(ctlShow, SHOW_VALUES, controls.show);
            int csz = 60 + ctlSize.getProgress() * 5, cop = 25 + ctlOpacity.getProgress() * 5, cca = 25 + ctlCamera.getProgress() * 25;
            int cvi = Integer.parseInt(value(ctlVibration, VIBRATION_VALUES, String.valueOf(controls.vibration)));
            // a slider left where it opened keeps the stored value (it may sit between the steps)
            if (ctlSize.getProgress() == (controls.size - 60 + 2) / 5) csz = controls.size;
            if (ctlOpacity.getProgress() == (controls.opacity - 25 + 2) / 5) cop = controls.opacity;
            if (ctlCamera.getProgress() == (controls.camera - 25 + 12) / 25) cca = controls.camera;
            if (ctlVibration.getSelectedItemPosition() == indexOf(VIBRATION_VALUES, String.valueOf(Math.round(controls.vibration / 25f) * 25))) cvi = controls.vibration;
            if (controls.differs(cs, csz, cop, cca, cvi) && controls.save(activity, cs, csz, cop, cca, cvi)) {
                prefsChanged = true;
                android.util.Log.i(SekMenu.TAG, "Controls: show " + cs + ", size " + csz + ", opacity " + cop + ", camera " + cca + ", vibration " + cvi);
            }
        }
        if (controls != null && !styleStart.isEmpty()) {
            String st = value(ctlStyle, STYLE_VALUES, styleStart);
            if (!st.equals(styleStart) && ControlsBridge.setStyle(activity, st)) {
                prefsChanged = true;   // live: the controller redraws in the new layout
                android.util.Log.i(SekMenu.TAG, "Controls: layout " + st);
            }
        }
        if (secondHud != null && secondHud.isChecked() != secondStart && SecondBridge.setOn(activity, secondHud.isChecked())) {
            prefsChanged = true;   // live: the module shows or dismisses the HUD at once
            android.util.Log.i(SekMenu.TAG, "Second screen HUD " + (secondHud.isChecked() ? "on" : "off"));
        }
        if (secondHide != null && secondHide.isChecked() != hideStart && SecondBridge.setHide(activity, secondHide.isChecked())) {
            prefsChanged = true;   // live: the module tells the game to hide or show its HUD parts
            android.util.Log.i(SekMenu.TAG, "Second screen: hide HUD on main screen " + (secondHide.isChecked() ? "on" : "off"));
        }
        if (secondArts != null && secondArts.isChecked() != artsStart && SecondBridge.setArts(activity, secondArts.isChecked())) {
            prefsChanged = true;   // live: the module adds or drops the two icons
            android.util.Log.i(SekMenu.TAG, "Second screen: combat art and ninjutsu " + (secondArts.isChecked() ? "on" : "off"));
        }
        boolean driverSaved = false;
        if (driverStart != null) {
            String dv = value(driver, driverValues, driverStart);
            if (!dv.equals(driverStart) && DriverBridge.save(activity, dv)) {
                driverSaved = true;
                android.util.Log.i(SekMenu.TAG, "GPU driver: " + dv + " (was " + driverStart + "), applies at the next start");
            }
        }
        boolean restart = false;
        for (String k : changed) restart |= !MenuSettings.live(k);
        if (!changed.isEmpty()) s.save(activity);
        if (changed.contains(MenuSettings.BUILD_NOTE)) BuildNote.refresh();
        if (changed.contains(MenuSettings.FPS_COUNTER)) m.host.setFpsCounter(s.on(MenuSettings.FPS_COUNTER));
        android.util.Log.i(SekMenu.TAG, "Apply: " + (changed.isEmpty() ? "nothing changed" : "changed " + changed)
            + (prefsChanged ? ", Menu button " + mb : ""));
        boolean running = false;
        try { running = m.host.gameRunning(); } catch (Throwable ignored) {}
        dialog.dismiss();
        if (restart && running) { m.host.restartGame(); return; }
        if (restart || driverSaved) Toast.makeText(activity, "Saved: applies at the next start.", Toast.LENGTH_SHORT).show();
        else if (!changed.isEmpty() || prefsChanged) Toast.makeText(activity, "Changed in the game.", Toast.LENGTH_SHORT).show();
    }

    // ---- the window ----

    boolean isShowing() { return dialog != null && dialog.isShowing(); }

    void show() {
        hintLine = MenuRows.text(activity, "", 12, 0xFFBBBBBB);
        hintLine.setSingleLine(false);
        hintLine.setMaxLines(3);   // most need 1 or 2; the longest needs 3 beside "Apply and restart" on a screen 760 dp wide or less
        pause = null;
        buildRows();

        LinearLayout root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(12), dp(6), dp(12), dp(8));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xF2202124);
        bg.setCornerRadius(dp(12));
        root.setBackground(bg);

        LinearLayout top = new LinearLayout(activity);
        top.setOrientation(LinearLayout.HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout tabs = new LinearLayout(activity);
        tabs.setOrientation(LinearLayout.HORIZONTAL);
        tabs.setGravity(Gravity.CENTER_VERTICAL);
        tabs.addView(MenuRows.text(activity, "L1", 11, 0xFF777777));
        for (int i = 0; i < pages.size(); ++i) {
            final int index = i;
            TextView t = MenuRows.text(activity, pages.get(i).name, 15, 0xFF9A9A9A);
            t.setPadding(dp(10), dp(10), dp(10), dp(10));
            t.setOnClickListener(v -> tab(index));
            t.setFocusable(false); // a tap only; L1 / R1 with a pad
            pages.get(i).tab = t;
            tabs.addView(t);
        }
        tabs.addView(MenuRows.text(activity, "R1", 11, 0xFF777777));
        android.widget.HorizontalScrollView tabScroll = new android.widget.HorizontalScrollView(activity);
        tabScroll.setHorizontalScrollBarEnabled(false);
        tabScroll.addView(tabs);
        top.addView(tabScroll, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        pause = barButton(m.userPaused() ? "Resume" : "Pause", PAUSE_AMBER);
        quit = barButton("Quit", Color.rgb(255, 140, 120));
        top.addView(pause);
        top.addView(quit);
        root.addView(top);
        View rule = new View(activity);
        rule.setBackgroundColor(0x33FFFFFF);
        root.addView(rule, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(1))));

        LinearLayout columns = new LinearLayout(activity);
        columns.setOrientation(LinearLayout.HORIZONTAL);
        columns.setPadding(0, dp(4), 0, dp(4));
        left = new LinearLayout(activity);
        left.setOrientation(LinearLayout.VERTICAL);
        right = new LinearLayout(activity);
        right.setOrientation(LinearLayout.VERTICAL);
        columns.addView(left, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        columns.addView(new View(activity), new LinearLayout.LayoutParams(dp(16), 1));
        columns.addView(right, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        scroll = new ScrollView(activity);
        scroll.addView(columns);
        root.addView(scroll, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        View rule2 = new View(activity);
        rule2.setBackgroundColor(0x33FFFFFF);
        root.addView(rule2, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(1))));
        LinearLayout bottom = new LinearLayout(activity);
        bottom.setOrientation(LinearLayout.HORIZONTAL);
        bottom.setGravity(Gravity.CENTER_VERTICAL);
        bottom.setPadding(dp(4), dp(4), 0, 0);
        LinearLayout texts = new LinearLayout(activity);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.addView(hintLine);
        keysLine = MenuRows.text(activity, KEYS, 11, 0xFF777777);
        LinearLayout legend = new LinearLayout(activity);
        legend.setOrientation(LinearLayout.HORIZONTAL);
        legend.setGravity(Gravity.CENTER_VERTICAL);
        legend.addView(keysLine, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        // the signature, small and dim, on every tab; a tap or X opens the project's page, the Menu stays as it is behind it. On the keys'
        // line, so that the help above keeps its width (beside Cancel it cut the longer texts; DS2's Menu has it here too)
        signature = barButton(SIGNATURE + " \u00b7 GitHub", 0xFF8FA8C0);
        signature.setTextSize(11);
        signature.setPadding(dp(10), dp(7), dp(10), dp(7));
        signature.setSingleLine(true);
        signature.setContentDescription(SIGNATURE + " on GitHub");
        signature.setOnFocusChangeListener((v, has) -> { if (has) hintLine.setText("Opens " + PROJECT_PAGE.substring("https://".length())); });
        signature.setOnClickListener(v -> m.openPage(PROJECT_PAGE));
        legend.addView(signature);
        texts.addView(legend, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        bottom.addView(texts, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        cancel = barButton("Cancel", 0xFFDDDDDD);
        apply = barButton("Apply", MenuRows.AMBER);
        bottom.addView(cancel);
        bottom.addView(apply);
        root.addView(bottom);

        dialog = new Dialog(activity, android.R.style.Theme_DeviceDefault_Dialog_NoActionBar);
        dialog.setContentView(root);
        final Window window = dialog.getWindow();
        if (window != null) {
            window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            android.util.DisplayMetrics dm = activity.getResources().getDisplayMetrics();
            window.setLayout(Math.round(dm.widthPixels * 0.96f), Math.round(dm.heightPixels * 0.94f));
            window.getDecorView().setSystemUiVisibility(activity.getWindow().getDecorView().getSystemUiVisibility());
        }
        m.softwareIfNeeded(window);
        dialog.setOnDismissListener(d -> m.closed());

        pause.setOnClickListener(v -> { m.togglePause(); pause.setText(m.userPaused() ? "Resume" : "Pause"); });
        quit.setOnClickListener(v -> m.confirm("Quit Sekiro?", "Any unsaved progress will be lost.", "Quit", () -> {
            dialog.dismiss();
            m.host.quitApp();
        }));
        cancel.setOnClickListener(v -> dialog.cancel());
        apply.setOnClickListener(v -> doApply());

        dialog.setOnKeyListener((d, code, e) -> {
            // read at every key: the Controls tab's Face buttons check may change it while the Menu is open
            final boolean swap = m.faceSwap(e);
            final int confirmKey = swap ? KeyEvent.KEYCODE_BUTTON_B : KeyEvent.KEYCODE_BUTTON_A;
            final int backKey = swap ? KeyEvent.KEYCODE_BUTTON_A : KeyEvent.KEYCODE_BUTTON_B;
            int dx = code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : code == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : 0;
            int dy = code == KeyEvent.KEYCODE_DPAD_UP ? -1 : code == KeyEvent.KEYCODE_DPAD_DOWN ? 1 : 0;
            boolean ours = dx != 0 || dy != 0 || code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_BUTTON_R1
                || code == KeyEvent.KEYCODE_BUTTON_START || code == KeyEvent.KEYCODE_BUTTON_SELECT || code == confirmKey
                || code == backKey || code == KeyEvent.KEYCODE_BUTTON_MODE
                || (code == KeyEvent.KEYCODE_BACK && e.isFromSource(android.view.InputDevice.SOURCE_GAMEPAD));
            if (!ours) return false;   // Back from the screen's gesture: the dialog's own cancel
            if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
            if (dx != 0 || dy != 0) {
                if (editing != null && dx != 0) { editing.step(dx); return true; } // held: repeats
                if (editing != null) edit(null);
                move(dx, dy);
                return true;
            }
            boolean first = e.getRepeatCount() == 0;
            if (!first) return true;
            switch (code) {
                case KeyEvent.KEYCODE_BUTTON_L1: edit(null); tab(current - 1); break;
                case KeyEvent.KEYCODE_BUTTON_R1: edit(null); tab(current + 1); break;
                case KeyEvent.KEYCODE_BUTTON_START: edit(null); apply.performClick(); break;
                case KeyEvent.KEYCODE_BUTTON_SELECT: break;
                default:
                    if (code == confirmKey) {
                        if (editing != null) { edit(null); break; }
                        View f = dialog.getCurrentFocus();
                        if (f == null || !usable(f)) { move(0, 0); break; }
                        if (f instanceof MenuRows.Choice) edit((MenuRows.Choice) f);
                        else f.performClick();
                    } else if (editing != null) {
                        edit(null);           // Circle or Mode: leave the chosen row
                    } else {
                        dialog.cancel();      // Circle with nothing chosen, Mode, the pad's Back
                    }
                    break;
            }
            return true;
        });

        int reopen = m.reopenTab;
        m.reopenTab = -1;
        tab(reopen > 0 && reopen < pages.size() ? reopen : 0);
        SekMenu.showImmersive(dialog);
        refresh();
        View first = firstRow();
        if (first != null) first.requestFocus();
        if (window != null) {
            final ViewTreeObserver.OnWindowFocusChangeListener[] once = {null};
            once[0] = has -> {
                if (!has) return;
                window.getDecorView().getViewTreeObserver().removeOnWindowFocusChangeListener(once[0]);
                View f = dialog.getCurrentFocus();
                View row = f != null && usable(f) ? f : firstRow();
                if (row != null) row.requestFocusFromTouch();
            };
            window.getDecorView().getViewTreeObserver().addOnWindowFocusChangeListener(once[0]);
        }
    }

    private void tab(int index) {
        if (pages.isEmpty()) return;
        index = ((index % pages.size()) + pages.size()) % pages.size();
        boolean changed = index != current;
        current = index;
        for (int i = 0; i < pages.size(); ++i) {
            TextView t = pages.get(i).tab;
            if (t == null) continue;
            boolean on = i == index;
            t.setTextColor(on ? Color.WHITE : 0xFF9A9A9A);
            t.setTypeface(on ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
            t.setBackground(on ? underline() : null);
        }
        if (changed && left != null) {
            edit(null);
            laidOut.clear();
            relayout();
            scroll.scrollTo(0, 0);
            hintLine.setText("");
            View first = firstRow();
            if (first != null) first.requestFocusFromTouch();
        }
    }

    private android.graphics.drawable.Drawable underline() {
        GradientDrawable line = new GradientDrawable();
        line.setColor(MenuRows.AMBER);
        android.graphics.drawable.LayerDrawable d = new android.graphics.drawable.LayerDrawable(new android.graphics.drawable.Drawable[] {line});
        d.setLayerGravity(0, Gravity.BOTTOM | Gravity.FILL_HORIZONTAL);
        d.setLayerHeight(0, dp(3));
        return d;
    }

    private View firstRow() {
        for (View v : laidOut) if (v.isFocusable() && v.isEnabled()) return v;
        return null;
    }

    /** Lays the current page's shown rows out in two columns, top to bottom then left to right; a heading never ends a column.
     *  Each row's column comes from the page's full list, so a row keeps its column while the rows around it hide. */
    private void relayout() {
        if (current < 0 || left == null) return;
        Page p = pages.get(current);
        int all = p.views.size();
        int split = (all + 1) / 2;
        if (split > 0 && split < all && !p.views.get(split - 1).isFocusable()) --split;
        List<View> shown = new ArrayList<>();
        List<Boolean> inLeft = new ArrayList<>();
        for (int i = 0; i < all; ++i) {
            Box b = p.boxes.get(i);
            if (b == null || b.visible()) { shown.add(p.views.get(i)); inLeft.add(i < split); }
        }
        if (shown.equals(laidOut)) return;
        View focus = dialog.getCurrentFocus();
        left.removeAllViews();
        right.removeAllViews();
        for (int i = 0; i < shown.size(); ++i)
            (inLeft.get(i) ? left : right).addView(shown.get(i), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        laidOut.clear();
        laidOut.addAll(shown);
        if (focus != null && focus.getParent() != null && focus.isShown()) focus.requestFocus();
        else if (focus != null) { View f = firstRow(); if (f != null) f.requestFocus(); }
    }

    // ---- the pad's navigation (as in another port) ----

    /** A game folder on an SD card (/storage/XXXX-XXXX), not the phone's own storage (patch 0076). */
    private static boolean onCard(File dir) {
        return com.sekirorecomp.app.SekStorage.cardRoot(dir.getAbsolutePath(),
            android.os.Environment.getExternalStorageDirectory().getAbsolutePath()) != null;
    }

    /** The launcher's files/sek/saves_place.txt: summary and detail, or null before a start has written it. */
    private String[] savesPlace() {
        try {
            java.util.List<String> l = java.nio.file.Files.readAllLines(
                new File(activity.getFilesDir(), com.sekirorecomp.app.SekStorage.PLACE_FILE).toPath());
            if (l.isEmpty() || l.get(0).trim().isEmpty()) return null;
            return new String[] {l.get(0).trim(), l.size() > 1 ? l.get(1).trim() : ""};
        } catch (Exception e) { return null; }
    }

    private static boolean usable(View v) { return v != null && v.isFocusable() && v.isEnabled() && v.isShown(); }

    private static List<View> usableRows(LinearLayout column) {
        List<View> out = new ArrayList<>();
        for (int i = 0; i < column.getChildCount(); ++i) if (usable(column.getChildAt(i))) out.add(column.getChildAt(i));
        return out;
    }

    private void edit(MenuRows.Choice row) {
        if (editing != null) editing.setEditing(false);
        editing = row;
        if (row != null) row.setEditing(true);
        if (keysLine != null) keysLine.setText(row != null ? KEYS_EDITING : KEYS);
    }

    private static View nearest(List<View> column, View from) {
        View best = null;
        int[] a = new int[2];
        from.getLocationOnScreen(a);
        int y = a[1] + from.getHeight() / 2, bestDistance = Integer.MAX_VALUE;
        for (View v : column) {
            v.getLocationOnScreen(a);
            int d = Math.abs(a[1] + v.getHeight() / 2 - y);
            if (d < bestDistance) { bestDistance = d; best = v; }
        }
        return best;
    }

    /** One d-pad step: up and down along a column (Pause or Quit above it, Cancel or Apply below), left and right between
     *  the columns and along the bars; greyed and hidden rows are skipped. */
    private void move(int dx, int dy) {
        View f = dialog.getCurrentFocus();
        List<View> l = usableRows(left), r = usableRows(right);
        int li = l.indexOf(f), ri = r.indexOf(f);
        View to = null;
        if (li >= 0 || ri >= 0) {
            boolean inLeft = li >= 0;
            List<View> col = inLeft ? l : r;
            int i = inLeft ? li : ri;
            if (dy != 0) {
                int j = i + dy;
                to = j < 0 ? (inLeft ? pause : quit) : j >= col.size() ? (inLeft ? cancel : apply) : col.get(j);
            } else if (dx != 0 && (dx > 0) == inLeft) {
                List<View> other = inLeft ? r : l;
                if (!other.isEmpty()) to = nearest(other, f);
            }
        } else if (f == pause || f == quit) {
            if (dx > 0 && f == pause) to = quit;
            else if (dx < 0 && f == quit) to = pause;
            else if (dy > 0) to = f == quit && !r.isEmpty() ? r.get(0) : !l.isEmpty() ? l.get(0) : cancel;
        } else if (f == signature || f == cancel || f == apply) {
            if (dx > 0) to = f == signature ? cancel : f == cancel ? apply : null;
            else if (dx < 0) to = f == apply ? cancel : f == cancel ? signature : null;
            else if (dy < 0) {
                List<View> col = f == apply && !r.isEmpty() ? r : l;
                to = col.isEmpty() ? pause : col.get(col.size() - 1);
            }
        } else {
            to = !l.isEmpty() ? l.get(0) : pause;
        }
        if (to != null) to.requestFocus();   // the ScrollView brings a focused row into view
    }
}
