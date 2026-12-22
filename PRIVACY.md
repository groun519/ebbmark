# 개인정보 처리방침

[English](#english) · 시행일: 2026-12-23

Ebbmark는 내 PC에서만 돌아가는 앱이에요. 개발자가 운영하는 서버가 없고, 개발자는 어떤 정보도 받거나 볼 수 없어요. 광고나 이용 통계 수집도 없어요.

## 이 PC에서 읽는 것

- **Codex 로그인 파일**: 계정을 고르는 화면에 이메일을 보여주고, chatgpt.com에 사용량을 물어볼 때 써요.
- **Codex 세션 기록**: 언제 얼마나 썼는지 계산하는 데 필요한 값(시각, 토큰 수, 스레드 번호 등)만 뽑아서 저장해요. 대화 내용은 저장하거나 보내지 않아요.

## 밖으로 보내는 것

| 어디로 | 무엇을 | 언제 |
|---|---|---|
| chatgpt.com | Codex 로그인, 이 PC에서 쓴 Codex 스레드 번호와 만든 시각 | 사용량을 확인할 때 |
| 내 구글 드라이브 | 이름, 기기 이름, 이 PC를 구분하는 값(Windows 기기 번호의 일부), 사용량과 배정량, 주간 한도의 시작과 끝, 앱 버전, 갱신 시각 | 구글에 연결했을 때만 |
| github.com | 앱 버전 (IP 주소는 접속할 때 자연히 전달돼요) | 새 버전을 확인하거나 업데이트할 때 |

## 구글 연결

- 요청하는 권한은 `drive.appdata` 하나예요. 이 앱이 만든 숨김 폴더만 읽고 쓸 수 있고, 다른 드라이브 파일은 볼 수 없어요.
- 연결한 계정을 앱에 보여주려고 구글 계정의 이메일 주소를 받아서 이 PC에만 저장해요.
- 구글 로그인 정보는 Windows 암호화 기능으로 잠가서 이 PC에만 저장해요.
- 구글에서 받은 정보는 내 PC들의 사용량을 합쳐 보여주는 데만 써요. 누구에게도 팔거나 넘기지 않고, 광고나 AI 학습에 쓰지 않아요.
- Google API에서 받은 정보의 사용과 이전은 [Google API 서비스 사용자 데이터 정책](https://developers.google.com/terms/api-services-user-data-policy)과 그 안의 제한적 사용 요건을 따라요.

## 보관과 삭제

- **이 PC**: `%LOCALAPPDATA%\Ebbmark`에 저장돼요. Windows 설정에서 앱을 제거하고 파일도 지우겠다고 답하면 모두 지워져요.
- **구글 드라이브**: 앱에서 연결을 끊거나 앱을 삭제하면 이 PC의 파일을 지워요. 30일 넘게 갱신되지 않은 PC의 파일은 다른 PC에서 앱이 돌 때 지워져요.
- **구글 권한**: [구글 계정의 연결된 앱](https://myaccount.google.com/connections)에서 언제든 취소할 수 있어요. 드라이브 설정의 "앱 관리"에서 숨김 폴더의 데이터를 직접 지울 수도 있어요.

## 문의

[GitHub 이슈](https://github.com/groun519/ebbmark/issues)로 남겨 주세요. 공개되는 곳이니 개인정보는 적지 마세요. 내용이 바뀌면 이 문서를 고치고 시행일을 갱신해요.

---

<a id="english"></a>

# Privacy Policy

Effective date: 2026-12-23

Ebbmark runs only on your own PC. The developer operates no server and cannot receive or see any of your data. There are no ads and no analytics.

## What it reads on this PC

- **Your Codex login file**, to show your email when you choose an account and to ask chatgpt.com for your usage.
- **Your Codex session logs**. It extracts and stores only what is needed to work out when and how much you used, such as times, token counts and thread IDs. It does not store or send the content of your conversations.

## What it sends

| Where | What | When |
|---|---|---|
| chatgpt.com | Your Codex login, and the IDs and creation times of the Codex threads used on this PC | When checking usage |
| Your own Google Drive | Name, device name, a value that identifies this PC (part of the Windows machine ID), usage and share, start and end of the weekly limit, app version, update time | Only if you connect Google |
| github.com | App version (your IP address is visible to GitHub, as with any connection) | When checking for or installing an update |

## Google sync

- Ebbmark asks for one permission, `drive.appdata`. It can read and write only the hidden folder it creates, and cannot see your other Drive files.
- It receives the email address of your Google account to show in the app which account is connected. The address is stored only on this PC.
- Your Google sign-in is encrypted with Windows data protection and stored only on this PC.
- Data received from Google is used only to combine the usage of your own PCs. It is never sold, shared, or used for advertising or AI training.
- Ebbmark's use and transfer of information received from Google APIs adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## Retention and deletion

- **This PC**: data is kept in `%LOCALAPPDATA%\Ebbmark`. Uninstall the app in Windows Settings and answer yes to deleting the files to remove all of it.
- **Google Drive**: this PC's file is deleted when you disconnect Google in the app or uninstall the app. Files of PCs that have not been updated for 30 days are deleted when the app runs on another of your PCs.
- **Google permission**: you can revoke it at any time under [your Google Account's connections](https://myaccount.google.com/connections). You can also delete the hidden folder's data yourself under "Manage apps" in the Drive settings.

## Contact

Open a [GitHub issue](https://github.com/groun519/ebbmark/issues). Issues are public, so please leave out personal information. If this policy changes, this document and its effective date will be updated.
