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
- **Party** · If several people use one account, bring them together with an invite code and see who used how much.
- **Several accounts** · Add more than one Codex account and switch between them.
- **Statistics** · Click the graph icon in the full window to see up to 90 days by hour, by day, by limit cycle or as a calendar. Click or drag across dates or cycles to focus on them, or click a name to see one person. **Sessions** splits what this PC used by folder and session.
- **Check your pace** · The dashed line marks how much of the week has passed. If the bar is past it, you are using it up quickly.
- **Reset news** (experimental) · Turn it on in settings to see when a reset is coming earlier than usual: green if announced, light green if only a forecast. Click ⓘ to open the original post. Unofficial data from [codex-resets.com](https://codex-resets.com).

## Install

1. Download `Ebbmark.exe` from the [latest release](https://github.com/groun519/ebbmark/releases/latest).
2. Double-click it. It installs itself and opens its window. You can delete the downloaded file.
3. Choose your Codex account. **If you use a single PC on your own, you are done.**

### Several PCs of your own

In Settings, click the **Google logo** at the top right and press **Sign in** at the bottom. Sign in to the same Google account on each PC and their usage is combined automatically.

### Party with friends

Both PCs must be signed in to the same Codex account.

1. **Inviting**: on the Google logo screen, press **Make invite code**, click the code to copy it, and send it. It works for 30 minutes and can be extended.
2. **Joining**: press **Add account**, paste the code into **Got a code?** and press **Join**. If Google is not connected yet, its sign-in opens first.

A crown marks the leader. The leader can remove friends or hand the crown to someone else. If the leader leaves, the party is closed.

Click the color square in front of your name to change your color. The whole party sees the same color.

Codex must be installed on the PC. The app is not code-signed, so Windows may show "Windows protected your PC". Press **More info → Run anyway**.

Plans with a separate 5-hour limit, such as Plus, also show a 5-hour bar under the weekly one. The split by person is an estimate.

## Where does my data go?

- Your Codex login is sent **only to chatgpt.com**, to ask for your usage.
- Only if you connect Google, your usage is encrypted and saved in **your own Google Drive**. Only your party can open it. Ebbmark cannot see your other files.
- While you connect with an invite code, encrypted messages pass through the public relay [ntfy.sh](https://ntfy.sh).
- Only if you turn on reset news, Ebbmark gets reset news from **codex-resets.com**. It sends no usage or account data there.
- There is no developer server, and nothing is sent to the developer.

See the [privacy policy](PRIVACY.md#english) for details.

## FAQ

<details><summary>What is the striped part?</summary>

An estimate, worked out from this PC's Codex logs until chatgpt.com reports the real value, usually within a few hours.
</details>

<details><summary>What is "Other"?</summary>

Usage that cannot be matched to a PC, such as ChatGPT chats or PCs without Ebbmark. **Not sorted yet** is recent usage chatgpt.com has not broken down so far. **Skydive** use per person is an estimate based on how long each PC used it, so it is marked "about" and does not count toward shares. Party members see only the time spent over the last 7 days. What was said or done is never read. **No record** in statistics is usage with nothing saved about who or what used it.
</details>

<details><summary>How do I update?</summary>

A green dot appears next to the percentage when a new version is out. Press **Update** in the full window. Nothing is downloaded or installed unless you press it.
</details>

<details><summary>My account does not show up</summary>

In Settings, click the **Google logo** at the top right, press **Add account** and sign in. Your usual Codex sign-in stays as it is. If you set Codex to keep its login in Windows Credential Manager instead of a file, Ebbmark cannot find it by itself.
</details>

<details><summary>How do I uninstall it?</summary>

Find Ebbmark in Windows **Settings → Apps** and uninstall it. If you connected Google, this PC's usage saved in your Drive is deleted too.
</details>

---

<sub>Unofficial app, not affiliated with OpenAI. The numbers may stop working if Codex or chatgpt.com changes. Please report problems in [Issues](https://github.com/groun519/ebbmark/issues). · [MIT License](LICENSE) · [Third-party notices](NOTICE.md)</sub>
