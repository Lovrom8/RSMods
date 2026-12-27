RSMods Version History
----------------------

2.2:

Added support for plugins, which are mods made by the community.
The new "Plugins" page installs one from a .rsmod or .zip file.
You can also drop the file on the page or double-click a .rsmod.
Rocksmith loads only the plugins you switch on.

Plugins can have settings and hotkeys of their own, which appear
with those of the other mods.  The page shows whether the RSMods
team reviewed a plugin, installs updates and removes plugins you
no longer want.

If Rocksmith stops while a plugin is running, RSMods leaves that
plugin out the next time and lets you try it again from the
"Plugins" page.

Added the ability to hide mods you never use from the "Mods" page.
You can hide any mod that is off.  Search still finds it, and
switching it on brings it back.

Changed "Show Current Note" to display a note only when it is loud
and clear enough for Rocksmith to count it.

Changed "Show Song Timer" to display the time only during songs.

2.1:

Added independent MIDI Auto Tune settings for Player 2.  Each
player can use their own pedal, MIDI output and tuning offset in
multiplayer.

Added an input mode for each player in multiplayer, including
Direct Connect.  To add it, apply "Direct Connect mode" on the
"Game assets mods" page.

Added a "Custom Nonstop Play Limits" option that lets you choose
the times on the PLAY TIME slider, including no limit.

Added an "Ask to Tune in Disconnected Mode" option that offers the
tuner before a song in a new tuning.

Added a "Show Tuning Notes and Capo Fret" option that shows the
notes of a custom tuning and the fret for the capo in the song
menus.

Added support for displays taller than 16:9, such as 16:10.

Added your total playing time and time in Learn a Song to
"Statistics".

Improved multiplayer support.  "Song Accuracy" shows both players
and "Remove Headstock" and "Missed Note Dots" work for both.

Improved Extended Range to apply its colors as soon as the tuner
opens and to work in songs, lessons, multiplayer and Disconnected
mode.

Improved Learn & Play support.  "Metronome", "Score Attack Speed
Integrity", "Fix Clamped Input Gain" and "Group Custom Songs by
Author in SOURCE" now work there.

Changed the mute keys for Player 1 and Player 2 to have no default
and to work only during songs with "Volume Control" on.  A message
shows each change.  Keys you already have set are kept.

Changed Score Attack and Learn a Song to return you to the song
options you came from when you switch between them.

Changed "Fix Broken Tones" to be always on and removed its option.

Changed "Update Notice" to appear only at the main menu and for a
few seconds.

Reduced the size of the installer from 188 MB to 110 MB.

Fixed crashes and very long loading times with songs that have
huge charts or more than 100 phrases.

Fixed a crash that could occur when changing the difficulty in
Riff Repeater in multiplayer.

Fixed problems where "Ultrafast Load" could leave the main menu
stuck or the buttons on a controller not working.

Fixed a problem where custom guitar inlays could be missing because
Rocksmith loaded your profile before they were installed.

Fixed a problem where some mods weren't applied on certain Windows
systems.

Fixed a problem where "Missed Note Dots" didn't draw any dots.

Fixed "Song Accuracy" and "Missed Note Dots" leaving out chords in
Score Attack.

Fixed a problem where white, grey and black custom string colors
could show a random color.

Fixed the position of menus on ultrawide displays when the game is
scaled, and a multiplayer view that could disappear.

Fixed problems switching out of exclusive fullscreen with Alt+Tab,
and the size of the game window on scaled displays.

Fixed a problem where the mouse could control Rocksmith while it
was over the RSMods menu.

Fixed "Game assets mods" and finding your saves when the
configurator runs under Wine on Linux.

Fixed search results in the configurator not scrolling to the
right place.

2.0:

Added an "Ultrafast Load" option that shortens the time it takes
to start Rocksmith and scan for songs, especially if you have a
large song library.  This option is enabled by default.

Added a "Uplay Login" setting that skips the Uplay sign-in screen
by default.  Set it to "Ask" to have Rocksmith display the sign-in
screen again.

Added a "Fast Profile Load/Save" option that loads and saves large
profiles in smaller pieces to help prevent freezes and crashes.
This requires "Backup Profile" to be enabled and a backup to have
been made.

Added a "Metronome" that clicks in time with the song, accenting
the first beat of each measure.  You can adjust the volume of the
two clicks separately, supply your own WAV files and move the
clicks earlier or later.  The metronome stays silent during the
song's own count-in.  Press M to turn the clicks on or off.

Added a "Missed Note Dots" option that places a white dot below
the skyline wherever you miss a note.

Added a "Both Players Disconnected" option that allows
multiplayer when both profiles have Disconnected selected.

Added a "Show FPS Counter" option that displays the frame rate in
the corner of your choice.  You can also display the average frame
time, the longest frame in the last second, the time it took to
reach the main menu and the time since you started Rocksmith.

Added support for ultrawide displays, allowing the loft and venue
to fill screens wider than 16:9, including 21:9 and 32:9 displays.
This takes effect automatically.

Added a "Measured Input Calibration" option that sets the input
gain from your playing during calibration and measures the noise
level while you are silent.  Each player can adjust the noise
floor separately and see the results of the calibration.

Added an instrument panel allowing you to save separate
calibration settings for different instruments and pickup
positions.  You can adjust how quietly you can play before the
noise gate cuts off the sound and how long it stays open after you
stop playing.

Added a "Fix Clamped Input Gain" option that restores the default
input gain when Rocksmith starts if calibration left it at the
maximum.  This leaves a manual gain override alone.

Added a "Group Custom Songs by Author in SOURCE" option that
groups custom songs by the author listed in each song package when
sorting by SOURCE.

Added a "Release Dates for Songs" option that supplies missing
dates for the DATE RELEASED sort.  Official DLC uses its US
release date and other songs use the date the file was last
modified.  Set "Days a Song Shows as New" to 0 to display dates
instead of NEW RELEASE.

Added a "Score Attack Speed Integrity" option that prevents a
Score Attack high score from being saved or posted to the
leaderboard if you changed the song speed.  It also prevents
changes to Learn a Song mastery from being saved for that play.
Badges and some statistics can still change.  This option is
enabled by default.  It is not yet available for Learn & Play.

Added an "In-Game Settings Window" allowing you to change mod
settings without leaving Rocksmith.  Press F9 by default to open
it.  Most changes take effect right away, a few when Rocksmith
is next started, and all are saved for the next time you play.

Added an "Update Notice" option that tells you at the main menu if
a newer version of RSMods or RS_ASIO is available and where to
download it.  It checks about once a month.

Added a "More than five arrangements" option to "Game assets
mods".  In Learn a Song and Score Attack you can scroll through
the other arrangements four at a time.

Changed the configurator to put the mod settings and their hotkeys
together on the Mods page.  You can switch between "Cards" and
"Grouped", collapse categories, sort the mods by name or show
enabled mods first.

Improved the configurator to use less CPU while it runs in the
background and the Mods page to open and scroll faster.

Added a search box (Ctrl+F) that finds mods, settings and pages
throughout the configurator.

Added a Home page showing the installed game build and a list of
the mods Rocksmith applied.  If the game hasn't reported which
mods it applied, the list shows which ones you enabled.

Added a "Statistics" view to Home showing playing time, practice
streaks, Guitarcade and Score Attack statistics and a chart of
your activity on lead, rhythm and bass.

Added a "Disable all Mods" switch allowing you to start Rocksmith
without mods and turn them back on later without losing your
settings.

Changed the configurator to save changes automatically.  "Undo"
and "Redo" apply changes as you go and "Save" sets a new starting
point for undoing changes.

Added a "Reset all settings" button to "RSMods settings" that
restores the default mod settings, hotkeys, colors and
configurator options.

Added a button that restores only the default highway colors.

Added a "Hotkeys" page with a picture of the keyboard showing
which keys are free, in use, shared or reserved.  Pointing at a
key shows what uses it.

Added the ability to change previously fixed shortcuts, clear a
hotkey or restore its default assignment.  The configurator warns
you when two commands use the same key and explains when a command
is unavailable.

Fixed a bug where a cleared hotkey could be assigned its default
key again the next time the settings were loaded.

Fixed problems assigning the backtick and backslash keys to
commands.

Added a choice of theme and accent color and an optional "Animated
background" that displays falling fret numbers, note names and
tablature symbols.

Added a "Reduce motion" option to limit animations in the
configurator.

Added a "Back to top" button to scrolling pages.

Added a "Use this window's position" button allowing you to choose
where Rocksmith opens by moving the configurator to the desired
monitor and position.

Added separate Audio and MIDI pages for setting up sound devices,
tuning pedals and software tuning.

Added an "Output device" setting to Rocksmith.ini allowing you to
select a Windows playback device or follow the system default.

Added a "VSync" switch to the Rocksmith settings page.  It works
on Windows and Mac game files, even ones other mods have changed,
keeps a backup, and warns you when DXVK overrides it.

Added an automatic mode for the RS_ASIO "Ref-count hack" setting
for inputs and outputs.

Improved the RS_ASIO settings to show which saved drivers are
missing and which inputs have no driver selected.

Fixed a problem where clearing the custom ASIO buffer size could
leave an invalid value.  An empty field now uses the RS_ASIO
default.

Added the ability to have the alternate ASIO output channel follow
the base channel.

Added a "Library & Profile" page where you can choose the profile
to load at startup, see which profile you last picked and change
how many backups the configurator keeps.

Added the ability to rename song lists in the Profile editor.

Changed the configurator to allow players who haven't created a
Rocksmith profile yet to set up their mods without first choosing
a save folder.

Improved profile editing to back up the selected save folder
before allowing changes and to save edits to the profile you
opened even if the active profile changes.

Fixed a problem where a failed backup restore could leave a
mixture of old and new profile files.

Fixed a problem where loading profile tones could show tones
belonging to a different Steam account.

Changed "Set & Forget" to "Game assets mods".  Changes to the game
files can be combined and "Restore original files" puts back the
files saved before the first change.

Changed "Game assets mods" to write changes to a copy of
cache.psarc that replaces the original only when it is complete.

Fixed a bug where a custom song with an unnamed arrangement could
stop the scan for incorrect bass tunings.

Fixed a problem where a sound pack could unpack files outside the
selected folder.

Added support for FLAC files in sound packs and a progress bar
while unpacking and repacking.  Converting audio now requires
Wwise 2019, 2021, 2022 or 2023.  Wwise 2013 to 2017 are no
longer supported.

Changed Twitch Integration to use Twitch EventSub.  You can sign
in through a browser, test a reward and change its effect while
the listener is running.

Improved Twitch Integration to keep you signed in when the login
expires and reconnect when the game is restarted.

Changed Twitch Integration to remove leftover copies of your
access token stored as plain text.

Added an "Update available" notice to the configurator with
download links for updates to RSMods, RS_ASIO and RS Extended
Range.

Added "Report an issue" and "Collect logs" to the configurator.
The configurator checks the logs for personal information and
includes a summary of what it removed.

Fixed a problem where the configurator could overwrite your
settings with defaults if it couldn't read an INI file.  Changes
that couldn't be saved are marked as unsaved.

Fixed a problem where changing one setting could overwrite
unrelated Rocksmith.ini, RS_ASIO.ini or color settings.

Fixed problems reading and saving decimal values on systems that
use a comma for the decimal point.

Fixed a crash that could occur the first time the configurator was
opened.

Changed "Load Profile Automatically" to be enabled by default.  If
you leave "Profile to Load" blank, Rocksmith loads the profile you
picked last.  If no choice was saved, it uses the most recently
played profile.

Fixed problems selecting a profile and completing the initial
setup when starting Rocksmith for the first time.

Changed "Backup Profile" to also back up changed profiles every
ten minutes while you play.  RSMods keeps the last hour of these
backups, six hourly backups, four taken at six hour intervals and
30 daily backups.  Local profiles are backed up as well as Steam
profiles.

Fixed a problem where "Fast Load" could leave Rocksmith stuck at
the loading screen on slower computers.

Improved "Force Enumeration" to detect changes to the contents of
the DLC folder, including the removal of entire folders.

Fixed a problem where a song could be missed if it was still being
copied when Rocksmith scanned for songs.  The scan is repeated
when the file becomes available.

Fixed a problem where an open song list didn't show the results of
a new scan until you left the list and opened it again.

Added support for extra song lists in Non-Stop Play.

Fixed a problem displaying custom song list names containing a
percent sign.

Changed the lowest note Rocksmith can detect from C1 to F#0.

Changed "Fix Broken Tones" and "Prevent Pause Mid Song" to be
enabled by default, including in existing installations.

Fixed a problem where switching to another program with Alt+Tab
could pause the song even with "Allow Audio in Background"
enabled.

Fixed a problem where Rocksmith ignored the MonoToStereoChannel
setting in Rocksmith.ini, preventing the use of the second input
on some audio interfaces.

Removed the audio exclusivity warnings displayed at startup for
devices Rocksmith couldn't open exclusively.  The warnings are
still displayed when RS_ASIO handles the output.

Changed Rocksmith to enable exclusive mode and ultra low latency
mode when RS_ASIO handles the output.

Changed "Alternative Output Sample Rate" to leave the sample rate
up to RS_ASIO when it is installed.

Fixed a problem where non-exclusive fullscreen mode left the game
in a window with a border.  The game now fills the monitor and
restores the window when you switch back to windowed mode.

Fixed a problem where RSMods could interfere with other overlays
such as Steam's.

Fixed a problem where text typed into an in-game setting could be
lost when you clicked another field.

Fixed a problem where clicking an in-game settings window also
clicked whatever was behind it.

Changed the default key for "Show Song Timer" to I.

Changed "Screenshot Scores" to take one Steam screenshot after the
results screen has been displayed for eight seconds.  Leaving the
screen before then cancels the screenshot.

Changed "Riff Repeater Speed Above 100%" to allow speeds up to
400%.

Fixed a problem where the effect used to change song speed could
alter the sound even when playing at 100% speed.

Fixed a problem where Riff Repeater could jump back to the start
of a loop more than once at the end of a pass.

Fixed a problem where the venue could disappear in Riff Repeater
on ultrawide displays.

Added a "Use Exact Colors" option to Extended Range that shades
custom string and note colors the same way Rocksmith shades its
own colors.

Improved compatibility with the Rocksmith Extended Range mod.

Improved Extended Range to retry when a song's tuning isn't
available yet and to color the notes in lessons.

Fixed a problem where custom note colors could appear white.

Fixed a problem where the "Rainbow Notes" key could start the
colors cycling but wouldn't stop them.

Fixed a problem where "Remove Headstock" didn't follow the
selected mode.

Fixed a problem where Crowd Control effects couldn't change note
colors while Extended Range was in use.

Fixed a problem where reloading the settings could change the
color of the Solid Notes effect.

Fixed a crash that could occur when using random colors for the
Solid Notes effect.

Improved Crowd Control to wait for a client to connect before
starting and to allow the client to reconnect.

Fixed a problem using "Guitar Speak" with a bass.

Improved "Guitar Speak" to ignore notes outside the range of its
note mappings.

Changed "Auto Tune For Song" to wait for Rocksmith to identify the
tuning without interrupting the game.

Fixed a problem where tuning a MIDI pedal manually more than once
could add the new pitch change to the previous one.

Fixed a problem where "Auto Tune For Song" used six strings to
work out the tuning of a four string bass arrangement.

Fixed a problem where skipping the tuner for an E Standard song
could leave the pedal set to the previous song's tuning.

Fixed a problem where the pedal could be reset between the tuner
and the start of a song.  Backing out of the tuner now cancels any
pending tuning change.

Changed "Auto Tune For Song" to skip the tuner when the pedal
alone can make the change between standard tunings.  Rocksmith
still asks you to tune after restarting the game and for changes
involving a capo or a drop tuning.

Added a "Tune MIDI Pedal" hotkey that tunes the pedal on demand
in the tuner.

Added a form for entering the Software Pedal settings.

Removed the separate Oculus switch.  The fix for crashes caused by
faulty Plug and Play devices now covers Oculus devices
automatically.

Fixed a crash that could occur with controllers reporting more
axes than Rocksmith supports.

Fixed a problem where Rocksmith treated a gaming keyboard or
mouse as a controller because it also reported itself as one.

Fixed a crash that could occur when Rocksmith tried to handle
input before a menu was ready.

Improved compatibility with Learn & Play, including fixes for
audio devices, custom song titles and note detection.

Improved compatibility with Wine and Proton.  If RSMods doesn't
recognize Wine, Proton or CrossOver, you can set "Host Override"
to "wine".

Changed RSMods to leave mods disabled if it doesn't recognize the
installed version of Rocksmith.

Fixed a problem where Rocksmith could close before mods had
finished shutting down.

Changed the installer to let you browse for Rocksmith, create a
desktop shortcut and open the configurator after installation.

Improved the installer's ability to locate Rocksmith in additional
Steam libraries.

Changed the installer to ask before replacing an xinput1_3.dll
file belonging to another program.

Changed the installer to put back the previous versions of both
the mod and the configurator if an upgrade fails.

Fixed a problem where the installer could report that Rocksmith
was running when the game was closed.

Fixed a problem where the desktop shortcut wouldn't work if the
installation path contained accented characters, a number sign or
a percent sign.

Added a Build/New-Mod.ps1 script that creates the source files for
a mod with a single on/off setting and adds them to the Visual
Studio project.

Added support for building mods kept in their own repositories
under DLL/ExternalMods.  Source files in subfolders are included
automatically except for those in Tests folders.

Added the ability for mods to provide their own settings, hotkeys,
on-screen displays and setup programs.

Added an AGENTS.md file with instructions for coding assistants
working on RSMods.

1.2.8.4:

Last release of the 1.x line.
