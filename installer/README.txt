Ebbmark v__VERSION__ - weekly Codex quota left, at a glance, in the tray

Install
  1. Extract this folder anywhere.
  2. Double-click Install.bat.
  3. In the window that opens, choose the Codex account to show.
     Only that account is counted.

Several PCs
  Install it on each PC, then press the Google button at the top right
  of the full window and use the same Google account as Codex.
  The button turns colored once connected; press it again to switch
  accounts or disconnect.
  PCs with the same name share one bar; different names are shown apart.
  With a single PC you do not need Google.

What it does
  - Runs quietly in the background (a few MB of memory).
  - Reads this PC's Codex session logs for the account you chose.
  - Asks chatgpt.com, with your local Codex login, how much of the weekly
    limit your own Codex threads used.
  - Your Codex login is never sent anywhere except chatgpt.com.
  - Only if you connect Google, it saves the usage percentages and names in a
    hidden app folder of your own Google Drive. It cannot see your other files.

Change your name, device label or allocation
  Press the gear in the tray window, edit, save. The file itself is %LOCALAPPDATA%\Ebbmark\settings.txt.
  The window updates within a minute. Each setting is explained inside the file.
  allocation=25 means the share for this name is 25% of the weekly limit (empty = none).

Tray
  The number on the icon by the clock is the total percentage left.
  If it hides behind ^, press ^ and drag it next to the clock.
  Click it to open the window.
  The pin keeps a small window on screen. Drag it and it
  glides to the nearest edge; click it for the full one. The settings (gear)
  choose what it shows (each person hidden, as a dot or as a bar), its
  shape (horizontal, vertical or auto), whether it can be placed freely,
  and the language (Korean or English).
  Auto turns vertical at the middle of the left or right edge.
  Hover a window and press the button beside it to fold it to the screen edge.
  Press the handle to unfold it.
  If you closed it, run "Ebbmark" from the Start menu.

Update
  When a new version is out, an update button appears in the tray window.
  Press it to install. Hover the i next to it to see what changed.
  Nothing is downloaded or installed unless you press it.

Uninstall
  Find Ebbmark in Windows Settings > Apps and uninstall it.

Notes
  - If you set Codex to keep its login in Windows Credential Manager instead of
    the file .codex\auth.json, Ebbmark cannot find the account.
  - Parts marked as estimated are filled from local logs until chatgpt.com
    reports the server value, usually a few hours later.
  - ChatGPT chats and PCs without this tool cannot be assigned to a PC;
    they appear as separate gray parts.
