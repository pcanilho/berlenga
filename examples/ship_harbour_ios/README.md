# Berlenga Mobile Demo: Harbour

The Xcode project that turns [`ship_harbour`](../ship_harbour) into the iPhone app on TestFlight. It needs an iPhone 15
Pro or newer. The app's id is `dev.berlenga.shipharbour`.

The repository holds only text. `ci_scripts/ci_post_clone.sh` makes the rest: it downloads the macOS editor and the
iPhone template of a published Berlenga release, checks them against `ci_scripts/engine.txt`, and exports the demo with
them. It never touches `ship_harbour.xcodeproj`, which Xcode Cloud needs to find unchanged.

## On your own Mac

    examples/ship_harbour_ios/ci_scripts/ci_post_clone.sh

Then open `ship_harbour.xcodeproj`, choose your team under Signing & Capabilities, and press Run. With a free Apple
account also change the bundle identifier and remove the Increased Memory Limit capability. Don't commit your team.

## A new version for TestFlight

1. Take the engine from a published release: put its tag, the names of the two files and their SHA-256 (shown beside each
   file on the release's page) into `ci_scripts/engine.txt`.
2. Raise `MARKETING_VERSION` in the project and `config/version` in `ship_harbour/project.godot` if the demo changed. Xcode
   Cloud counts the build numbers.
3. Merge that, then push a tag that starts with `ship-harbour-`, such as `ship-harbour-1`. Xcode Cloud builds it and hands
   it to TestFlight.

Push only the tag. Don't make a GitHub release of it: the site's download page could take it for the newest engine.

The script's export has no window, so the phone makes its own shaders at the first launch. To pack them with the demo, use
an editor of the same engine version on a computer with a screen, or a virtual one with a software Vulkan driver. Linux
will do. The first line writes `shaders.bin` into the demo, which Git leaves out:

    berlenga --path examples/ship_harbour --record-shaders-for ios -- --benchmark
    berlenga --path examples/ship_harbour --rendering-method mobile --export-pack iOS ship_harbour.pck
    PCK=ship_harbour.pck examples/ship_harbour_ios/ci_scripts/ci_post_clone.sh

Two project settings are there so that these shaders are the phone's. `physx_3d/water/settled_uniforms` is on for phones
only by default, and a computer would record another sea. `environment/sky/async_compute` changes the sky's shaders, and
an iPhone can't use it.

The results say how many shaders the pack didn't hold, and which.

A TestFlight build stops working 90 days after its upload, so push a new tag before that even if nothing changed.

The workflow uses Xcode 26.6, the version the release's iPhone library is built with.

The export feature `picture_checks` in `ship_harbour/export_presets.cfg` is for test builds. It adds a button that
switches the upscaler and, after the lap, about five minutes of checks: the upscalers in the harbour
(`app/upscaler_check.gd`), what each part of the picture costs (`app/cost_check.gd`), and the upscalers in `app/upscaling`,
a copy of `docs/bench/mobile_upscaling`. Clear it and remove all three before the app goes to the public.

## What testers read

**Beta app description**

> A ship sails one lap of a small harbour, past floating cargo, smoke, a gate, a tower to shoot at, cloth, sand, hair and
> fire. All of it is simulated on the phone by PhysX, Blast and Flow in Berlenga, an open source game engine. Drag to
> steer and tap to fire the cannon.
>
> The benchmark sails the same lap by itself and shows the frame rates. Share results opens the share sheet with a short
> text file.

**What to test**

> Charge the phone, turn Low Power Mode off and let it cool down. Tap Benchmark and leave the phone alone for about two
> minutes. Then tap Share results and post the text in the project's GitHub Discussions if you like. Please say if the app
> closes by itself, and at which stop.

**Notes for Apple's review**

> No account is needed. The app opens in the harbour. Benchmark at the top left runs by itself and ends with the results.

**Privacy**

> The app collects nothing and sends nothing. The benchmark writes a text file on the phone with the model, the system's
> version, the screen, the settings, the frame times and how warm the phone got. It leaves the phone only if you share it.
> TestFlight itself sends crash reports and feedback to the developer, as Apple's TestFlight terms describe.
