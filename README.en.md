<div align="center">

<img src="assets/icon.png" width="96" alt="">

# Ebbmark

A tiny Windows app that keeps your remaining weekly Codex usage in the corner of your screen

**[Download](https://github.com/groun519/ebbmark/releases/latest)** · [한국어](README.md) · [Privacy policy](PRIVACY.md#english)

<img src="assets/hero-en.png" alt="Ebbmark's full window, horizontal small window and vertical small window">

</div>

## What it does

- **See it at a glance** · The number on the tray icon is the percentage left. Click it for the full window.
- **Pin it** · Keep a small window at the edge of the screen, horizontal or vertical, showing only what you choose.
- **Fold it away** · Leave just a handle at the screen edge. Click the handle to bring the window back.
- **Split by PC** · See how much your home PC, laptop and office PC each used.
- **Check your pace** · The dashed line marks how much of the week has passed. If the bar is past it, you are using it up quickly.

## Install

1. Download `Ebbmark-v….zip` from the [latest release](https://github.com/groun519/ebbmark/releases/latest) and extract it.
2. Double-click `Install.bat`.
3. Choose your Codex account in the window that opens. **With a single PC, you are done.**
4. With several PCs, install it on each one, then press the **Google button** at the top right of the full window and use the same Google account as Codex to combine their usage.

You need to be signed in to Codex on that PC. The app is not code-signed, so Windows may show "Windows protected your PC". Press **More info → Run anyway**.

Ebbmark shows the weekly limit only. Plans that also have a separate 5-hour limit are not supported, and their numbers may be wrong.

## Where does my data go?

- Your Codex login is sent **only to chatgpt.com**, to ask for your usage.
- Only if you connect Google, your usage and names are saved in an **app-only folder of your own Google Drive**. Ebbmark cannot see your other files.
- There is no developer server, and nothing is sent to the developer.

See the [privacy policy](PRIVACY.md#english) for details.

## FAQ

<details><summary>What is the striped part?</summary>

An estimate, worked out from this PC's Codex logs until chatgpt.com reports the real value, usually within a few hours.
</details>

<details><summary>What is "Other"?</summary>

Usage that cannot be matched to a PC, such as ChatGPT chats or PCs without Ebbmark.
</details>

<details><summary>How do I update?</summary>

A green dot appears next to the percentage when a new version is out. Press **Update** in the full window. Nothing is downloaded or installed unless you press it.
</details>

<details><summary>My account does not show up</summary>

Check that you are signed in to Codex on that PC. If you set Codex to keep its login in Windows Credential Manager instead of a file, Ebbmark cannot find it.
</details>

<details><summary>How do I uninstall it?</summary>

Find Ebbmark in Windows **Settings → Apps** and uninstall it. If you connected Google, this PC's usage saved in your Drive is deleted too.
</details>

---

<sub>Unofficial app, not affiliated with OpenAI. The numbers may stop working if Codex or chatgpt.com changes. Please report problems in [Issues](https://github.com/groun519/ebbmark/issues). · [MIT License](LICENSE)</sub>
