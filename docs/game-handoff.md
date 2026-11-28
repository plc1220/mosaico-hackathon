# Little Explorer on Lumo OS

The first item on the Lumo OS home screen opens Wonderland. The device and native simulator both compile `components/app_hello/little_explorer.c` and the seventeen indexed-color illustrations in `little_explorer/plates.h`. Each illustration carries the touch regions from the supplied app.

The shell pauses its music, then calls `windowsill_launch_wonderland()` on the UI loop. The game borrows the GSP handle, binds its canvas and receives touch events. The Interaction module and simulator keyboard route through `little_explorer_key()`. The game uses the OS display, touch, brightness and USB services.

On Wonderland, **Lumo OS Home** returns to the launcher. The game releases its canvas and calls `windowsill_return_from_wonderland()`. The shell restores its input handler, wallpaper, focus and previous music state. Holding both Interaction pads goes back to Wonderland from a lesson and home from Wonderland.

To check the handoff, open Little Explorer, select Learn, answer a question, return to Wonderland and choose Lumo OS Home. Open Settings, return home and launch Little Explorer again. The [companion](../companion/README.md) handles photo input, the album, passport, lesson XP and voice.
