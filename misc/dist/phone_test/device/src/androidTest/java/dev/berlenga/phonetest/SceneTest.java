// This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).

package dev.berlenga.phonetest;

import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Debug;
import android.os.PowerManager;
import android.os.SystemClock;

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
import java.util.Locale;
import java.util.regex.Pattern;

/**
 * Starts the exported scene, waits for the line that ends it, and leaves its log, stills and report where a device lab
 * can read them: OUT, on the shared storage. Beside them heat.csv, every 5 s: the phone's own thermal status, how near it
 * is to throttling (1 is there), the battery's temperature and the app's memory.
 *
 * Arguments: name (the scene's, as in tools/phone_test.sh) and seconds (the limit). The scene must not quit: that would
 * end this process too.
 */
public class SceneTest {
	private static final String OUT = "phone_test";

	private volatile String endLine;

	@Test
	public void scene() throws Exception {
		Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
		String name = InstrumentationRegistry.getArguments().getString("name", "mobile_smoke");
		Pattern end = Pattern.compile("MOBILE_SMOKE done|PHONE_SCENE " + name + " (PASS|FAIL|UNSUPPORTED)");
		long limit = Long.parseLong(InstrumentationRegistry.getArguments().getString("seconds", "900")) * 1000;

		// (Android/media: the one folder of an app that the shell can read on every version since Android 11.)
		File out = new File(context.getExternalMediaDirs()[0], OUT);
		assertTrue("no folder " + out, out.isDirectory() || out.mkdirs());

		Process logcat = new ProcessBuilder("logcat", "-v", "time", "--pid=" + android.os.Process.myPid()).redirectErrorStream(true).start();
		Thread log = new Thread(() -> copyLog(logcat, new File(out, "log.txt"), end));
		log.start();

		Intent intent = new Intent(Intent.ACTION_MAIN);
		intent.setClassName(context.getPackageName(), "com.godot.game.GodotApp");
		intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
		context.startActivity(intent);

		long start = SystemClock.elapsedRealtime();
		try (PrintWriter heat = new PrintWriter(new File(out, "heat.csv"))) {
			heat.println("seconds,thermal_status,headroom,battery_celsius,memory_kb");
			while (endLine == null && SystemClock.elapsedRealtime() - start < limit) {
				heat.println(sample(context, SystemClock.elapsedRealtime() - start));
				heat.flush();
				for (int i = 0; i < 10 && endLine == null; i++) {
					Thread.sleep(500);
				}
			}
		}
		Thread.sleep(2000); // The log's last lines.
		File[] files = context.getFilesDir().listFiles((dir, file) -> file.startsWith(name + "_"));
		for (File file : files == null ? new File[0] : files) {
			copy(new FileInputStream(file), new File(out, file.getName()));
		}
		logcat.destroy();
		log.join(5000);

		assertTrue("the scene did not finish in " + limit / 1000 + " s", endLine != null);
		assertTrue(endLine, !endLine.contains("PHONE_SCENE " + name + " FAIL"));
	}

	private void copyLog(Process p_logcat, File p_file, Pattern p_end) {
		try (BufferedReader in = new BufferedReader(new InputStreamReader(p_logcat.getInputStream()));
				PrintWriter out = new PrintWriter(p_file)) {
			String line;
			while ((line = in.readLine()) != null) {
				out.println(line);
				out.flush();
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
		return String.format(Locale.ROOT, "%d,%d,%.3f,%.1f,%d", p_msec / 1000, power.getCurrentThermalStatus(), headroom, celsius, Debug.getPss());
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
