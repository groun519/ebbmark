# 개인정보 처리방침

[English](#english) · 시행일: 2027-01-02 · 1.12.0 버전 기준

Ebbmark는 내 PC에서만 돌아가는 앱. 개발자가 운영하는 서버가 없고, 개발자는 어떤 정보도 받거나 볼 수 없음. 광고와 이용 통계 수집 없음.

## 이 PC에서 읽는 것

- **Codex 로그인 파일**: 계정 선택 화면에 이메일을 표시하고 chatgpt.com에 사용량을 물어볼 때 사용.
- **Ebbmark에서 추가한 Codex 로그인**: 로그인 파일을 Ebbmark 폴더에 따로 저장. 계정을 빼거나 앱을 제거하면 삭제.
- **Codex 세션 기록**: 사용량 계산에 필요한 값(시각, 토큰 수, 스레드 번호 등)만 뽑아서 저장. 대화 내용은 저장하거나 보내지 않음.
- **Codex 세션 이름과 작업 폴더 이름**: 통계의 세션별 화면에 표시하려고 최근 90일 것을 이 PC에만 저장. 구글 드라이브나 파티원에게 보내지 않음.
- **스카이다이브 사용 시각**: 스카이다이브가 이 PC에 남긴 기록에서 최근 7일의 시각만 읽음. 대화, 화면, 명령 내용은 읽지 않음.

## 밖으로 보내는 것

| 어디로 | 무엇을 | 언제 |
|---|---|---|
| chatgpt.com | Codex 로그인, 이 PC에서 쓴 Codex 스레드 번호와 만든 시각 | 사용량을 확인할 때 |
| 내 구글 드라이브 | 별명, 기기 이름, 이 PC를 구분하는 값(Windows 기기 번호의 일부), 사용량과 배정량, 최근 90일의 하루 사용량, 최근 2주의 시간별 사용량, 최근 7일 동안 스카이다이브를 쓴 시간(10분 단위), 계정 사용량이 오른 시각, 주기별 합계와 시작 시각, 주간 한도의 시작과 끝, 5시간 한도와 그동안의 사용량, 앱 버전, 갱신 시각, 파티원 별명과 색 | 구글에 연결했을 때만 |
| ntfy.sh | 암호화한 연결 신호(별명과 파일 번호 등) | 초대 코드를 만들거나 받은 코드로 들어갈 때만 |
| github.com | 앱 버전 | 새 버전을 확인하거나 업데이트할 때 |
| codex-resets.com | 앱 버전 | 설정에서 초기화 소식 반영을 켰을 때만, 1시간마다 |

접속하는 서비스에는 IP 주소도 전달됨.

## 구글 연결과 파티

- 요청하는 권한은 `drive.file` 하나. 이 앱이 만든 파일만 읽고 쓸 수 있고, 다른 드라이브 파일은 볼 수 없음.
- 사용량은 내 드라이브의 `Ebbmark …` 파일에 암호화해서 저장. 암호를 푸는 열쇠는 내 드라이브의 비공개 파일에 보관.
- 파티에 연결되면 사용량 파일과 명단 파일을 링크로 읽을 수 있게 바꿈. 링크를 알아도 내용은 암호화되어 있고, 파티원의 앱만 풀 수 있음.
- **파티원끼리 볼 수 있는 것: 별명, 기기 이름, 사용량과 배정량, 최근 90일의 하루 사용량, 최근 2주의 시간별 사용량, 최근 7일 동안 스카이다이브를 쓴 시간과 그 사용량 추정치, 주기별 합계와 시작 시각, 이번 5시간의 사용량, 고른 색.** 구글 이메일은 파티원에게 보내지 않음.
- 파티원을 내보내거나 누군가 나가면 열쇠를 바꿈. 이미 본 내용까지 되돌릴 수는 없음.
- 초대 코드는 30분 동안 유효하고 연장할 수 있음. 그동안 코드를 아는 사람은 파티에 들어올 수 있으니 믿는 사람에게만 전달.
- 연결 신호는 공개 중계 서비스인 [ntfy.sh](https://ntfy.sh)를 거침. 코드를 아는 사람만 풀 수 있게 암호화하고, 중계 서비스에는 최대 12시간 남음. 연결된 뒤에는 사용하지 않음.
- 연결한 구글 계정을 화면에 표시하려고 이메일 주소를 받음. 이 PC에만 저장.
- 구글 로그인 정보는 Windows 암호화 기능으로 잠가서 이 PC에만 저장.
- 구글에서 받은 정보는 내 PC들과 파티원의 사용량을 합쳐 보여주는 데만 사용. 파티 밖의 누구에게도 넘기지 않고, 팔지 않고, 광고나 AI 학습에 쓰지 않음.
- Google API에서 받은 정보의 사용과 이전은 [Google API 서비스 사용자 데이터 정책](https://developers.google.com/terms/api-services-user-data-policy)과 그 안의 제한적 사용 요건을 따름.

## 보관과 삭제

- **이 PC**: `%LOCALAPPDATA%\Ebbmark`에 저장. Windows 설정에서 앱을 제거하고 기록도 삭제하겠다고 답하면 모두 삭제.
- **구글 드라이브**: 연결을 끊거나 앱을 제거하면 이 PC의 사용량 파일을 삭제. 명단과 열쇠 파일은 다른 PC가 쓸 수 있어서 남음. 전부 없애려면 드라이브에서 이름이 `Ebbmark`로 시작하는 파일을 삭제.
- **1.8.1 이하에서 만든 파일**: `Ebbmark usage …` 스프레드시트는 더 이상 쓰지 않지만 저절로 지우지 않음. 드라이브에서 직접 삭제 가능.
- **구글 권한**: [구글 계정의 연결된 앱](https://myaccount.google.com/connections)에서 언제든 취소 가능.

## 문의

[GitHub 이슈](https://github.com/groun519/ebbmark/issues)에 등록. 공개되는 곳이라 개인정보는 제외. 내용이 바뀌면 이 문서와 시행일을 갱신.

---

<a id="english"></a>

# Privacy Policy

Effective date: 2027-01-02 · Applies to version 1.12.0

Ebbmark runs only on your own PC. The developer operates no server and cannot receive or see any of your data. There are no ads and no analytics.

## What it reads on this PC

- **Your Codex login file**, to show your email when you choose an account and to ask chatgpt.com for your usage.
- **Codex sign-ins made in Ebbmark**. When you add an account, its login file is kept separately in the Ebbmark folder. It is deleted when you remove the account or uninstall the app.
- **Your Codex session logs**. It extracts and stores only what is needed to work out when and how much you used, such as times, token counts and thread IDs. It does not store or send the content of your conversations.
- **Codex session names and working folder names**, to show usage by session in Statistics. The last 90 days are kept on this PC only, and are never sent to Google Drive or party members.
- **When Skydive was used**. From the records Skydive leaves on this PC, it reads only the times of the last 7 days. It does not read conversations, screens or commands.

## What it sends

| Where | What | When |
|---|---|---|
| chatgpt.com | Your Codex login, and the IDs and creation times of the Codex threads used on this PC | When checking usage |
| Your Google Drive | Nickname, device name, a value that identifies this PC (part of the Windows machine ID), usage and share, daily usage for the last 90 days, hourly usage for the last 2 weeks, time spent in Skydive over the last 7 days (in 10-minute steps), times at which the account's usage went up, totals and start time of each limit cycle, start and end of the weekly limit, the 5-hour limit and usage within it, app version, update time, nicknames and colours of party members | Only if you connect Google |
| ntfy.sh | Encrypted connection messages (nickname, file IDs and similar) | Only when you make an invite code or join with one |
| github.com | App version | When checking for or installing an update |
| codex-resets.com | App version | Only if you turn on reset news, about once an hour |

Every service you connect to also sees your IP address.

## Google and parties

- Ebbmark asks for one permission, `drive.file`. It can read and write only files it created, and cannot see your other Drive files.
- Your usage is encrypted and saved in `Ebbmark …` files in your own Drive. The keys are kept in a private file in your Drive.
- When you are in a party, the usage files and the member list become readable by link. Their content stays encrypted, and only the apps of party members can open it.
- **Party members can see each other's nickname, device names, usage and share, daily usage for the last 90 days, hourly usage for the last 2 weeks, time spent in Skydive over the last 7 days and the usage estimated from it, totals and start time of each limit cycle, usage in the current 5-hour window and chosen colours.** Your Google email is not sent to them.
- When someone leaves or is removed, the key is changed. What they have already seen cannot be taken back.
- An invite code works for 30 minutes and can be extended. Anyone who knows it can join during that time, so send it only to people you trust.
- Connection messages pass through [ntfy.sh](https://ntfy.sh), a public relay. They are encrypted so that only someone with the code can read them, and stay on the relay for up to 12 hours. The relay is not used once you are connected.
- Ebbmark receives the email address of your Google account to show which account is connected. It is stored only on this PC.
- Your Google sign-in is encrypted with Windows data protection and stored only on this PC.
- Data received from Google is used only to combine the usage of your own PCs and your party. It is not passed to anyone outside the party, and is never sold or used for advertising or AI training.
- Ebbmark's use and transfer of information received from Google APIs adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## Retention and deletion

- **This PC**: data is kept in `%LOCALAPPDATA%\Ebbmark`. Uninstall the app in Windows Settings and answer yes to deleting the records to remove all of it.
- **Google Drive**: this PC's usage file is deleted when you disconnect Google or uninstall the app. The member list and key files stay, because your other PCs may still use them. To remove everything, delete the files whose names start with `Ebbmark` in Drive.
- **Files made by 1.8.1 or earlier**: the `Ebbmark usage …` spreadsheets are no longer used, but are not deleted automatically. You can delete them in Drive.
- **Google permission**: you can revoke it at any time under [your Google Account's connections](https://myaccount.google.com/connections).

## Contact

Open a [GitHub issue](https://github.com/groun519/ebbmark/issues). Issues are public, so please leave out personal information. If this policy changes, this document and its effective date will be updated.
