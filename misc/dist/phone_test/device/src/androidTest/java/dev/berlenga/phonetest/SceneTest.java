// This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).

package dev.berlenga.phonetest;

import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.display.DisplayManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Debug;
import android.os.ParcelFileDescriptor;
import android.os.PowerManager;
import android.os.SystemClock;
import android.system.Os;
import android.view.Display;

import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Test;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Objects;
import java.util.regex.Pattern;

/**
 * Starts the exported scene, waits for the line that ends it, and leaves its log, stills and report where a device lab
 * can read them: OUT, on the shared storage. Beside them heat.csv, every 5 s: the phone's own thermal status, how near it
 * is to throttling (1 is there), the battery's temperature, the app's memory, and the rate the app sees the screen run at
 * beside the fastest it has. And vulkan.json, what its driver can do.
 *
 * Arguments: name (the scene's, as in tools/phone_test.sh; several joined by "+" for an app that plays them in turn) and
 * seconds (the limit). The scene must not quit: that would end this process too. Stills are copied as they appear, so an
 * app that crashes in one scene still leaves those of the scenes before it.
 */
public class SceneTest {
	private static final String OUT = "phone_test";

	private volatile String endLine;
	private final List<String> failed = Collections.synchronizedList(new ArrayList<>());
	private final Map<String, Long> copied = new HashMap<>();

	@Test
	public void scene() throws Exception {
		Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
		String name = InstrumentationRegistry.getArguments().getString("name", "mobile_smoke");
		String[] names = name.split("\\+");
		String last = names[names.length - 1];
		Pattern end = Pattern.compile(last.equals("mobile_smoke") ? "MOBILE_SMOKE done" : "PHONE_SCENE " + last + " (PASS|FAIL|UNSUPPORTED)");
		long limit = Long.parseLong(InstrumentationRegistry.getArguments().getString("seconds", "900")) * 1000;

		// (Android/media: the one folder of an app that the shell can read on every version since Android 11.)
		File out = new File(context.getExternalMediaDirs()[0], OUT);
		assertTrue("no folder " + out, out.isDirectory() || out.mkdirs());

		// (What the driver can do: every limit, feature and extension.)
		try (InputStream caps = new ParcelFileDescriptor.AutoCloseInputStream(InstrumentationRegistry.getInstrumentation().getUiAutomation().executeShellCommand("cmd gpu vkjson"))) {
			copy(caps, new File(out, "vulkan.json"));
		}

		Process logcat = new ProcessBuilder("logcat", "-v", "time", "--pid=" + android.os.Process.myPid()).redirectErrorStream(true).start();
		Thread log = new Thread(() -> copyLog(logcat, new File(out, "log.txt"), end));
		log.start();

		// (The engine runs in this process. It then prints the parts of every physics step over 2 ms.)
		Os.setenv("BERLENGA_SLOW_TICK_MS", "2", true);

		Intent intent = new Intent(Intent.ACTION_MAIN);
		intent.setClassName(context.getPackageName(), "com.godot.game.GodotApp");
		intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
		context.startActivity(intent);

		long start = SystemClock.elapsedRealtime();
		try (PrintWriter heat = new PrintWriter(new File(out, "heat.csv"))) {
			heat.println("seconds,thermal_status,headroom,battery_celsius,memory_kb,refresh_hz,fastest_hz");
			while (endLine == null && SystemClock.elapsedRealtime() - start < limit) {
				heat.println(sample(context, SystemClock.elapsedRealtime() - start));
				heat.flush();
				copyNew(context, names, out, 2000);
				for (int i = 0; i < 10 && endLine == null; i++) {
					Thread.sleep(500);
				}
			}
		}
		Thread.sleep(2000); // The log's last lines.
		copyNew(context, names, out, 0);
		logcat.destroy();
		log.join(5000);

		assertTrue("the scene did not finish in " + limit / 1000 + " s", endLine != null);
		assertTrue(String.join("\n", failed), failed.isEmpty());
	}

	/** Copies what the scenes saved since the last call and has not changed for p_quiet ms. (The engine's own folders lie there too: physx_cooked.) */
	private void copyNew(Context p_context, String[] p_names, File p_out, long p_quiet) throws IOException {
		File[] files = p_context.getFilesDir().listFiles(file -> file.isFile() && Arrays.stream(p_names).anyMatch(name -> file.getName().startsWith(name + "_")));
		for (File file : files == null ? new File[0] : files) {
			long changed = file.lastModified();
			if (System.currentTimeMillis() - changed >= p_quiet && !Objects.equals(copied.get(file.getName()), changed)) {
				copy(new FileInputStream(file), new File(p_out, file.getName()));
				copied.put(file.getName(), changed);
			}
		}
	}

	private void copyLog(Process p_logcat, File p_file, Pattern p_end) {
		try (BufferedReader in = new BufferedReader(new InputStreamReader(p_logcat.getInputStream()));
				PrintWriter out = new PrintWriter(p_file)) {
			String line;
			while ((line = in.readLine()) != null) {
				out.println(line);
				out.flush();
				if (line.contains("/godot") && line.contains("PHONE_SCENE ") && line.contains(" FAIL")) {
					failed.add(line);
				}
				if (endLine == null && line.contains("/godot") && p_end.matcher(line).find()) {
					endLine = line;
				}
			}
		} catch (IOException e) {
			// The end of the process, which closes its output.
		}
	}

	private String sample(Context p_context, long p_msec) {
		PowerManager power = p_context.getSystemService(PowerManager.class);
		Intent battery = p_context.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
		float headroom = Build.VERSION.SDK_INT >= 30 ? power.getThermalHeadroom(0) : Float.NaN;
		float celsius = battery == null ? Float.NaN : battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) / 10.0f;
		Display display = p_context.getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);
		float fastest = 0;
		for (Display.Mode mode : display.getSupportedModes()) {
			fastest = Math.max(fastest, mode.getRefreshRate());
		}
		return String.format(Locale.ROOT, "%d,%d,%.3f,%.1f,%d,%.1f,%.1f", p_msec / 1000, power.getCurrentThermalStatus(), headroom, celsius, Debug.getPss(),
				display.getRefreshRate(), fastest);
	}

	private void copy(InputStream p_from, File p_to) throws IOException {
		try (InputStream in = p_from; OutputStream out = new FileOutputStream(p_to)) {
			byte[] buffer = new byte[1 << 16];
			int read;
			while ((read = in.read(buffer)) > 0) {
				out.write(buffer, 0, read);
			}
		}
	}
}
