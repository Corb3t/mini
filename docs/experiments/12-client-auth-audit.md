# Step 2: Monitor and Agent Client Authentication Audit

## Hypothesis

One or more monitor, menu bar, or agent clients in `/Users/corbet/Developer` (or active background LaunchAgents and processes on the MacBook Pro or Mac mini) authenticates to a JetKVM Mini via `POST /auth/login-local` or by posting a local password. Because `jetkvm_access` rotates its local authority epoch on every local password login, any periodic or concurrent local login terminates active browser WebRTC viewer sessions.

## Method

1. Read the configured API token list from `mac-mini-kvm` (`http://192.168.1.111`, device ID `80f1b2dbb4ec`) and record each token's `name`, `role`, `client`, `lastUsedAt`, and `expiresAt`. Never print, log, or commit token secrets or passwords.
2. Inspect `/Users/corbet/Developer` on the MacBook Pro and `/Users/corbet/Developer` plus `/Volumes/SupaFast/Developer` on `Mac-mini.local` strictly read-only, along with `~/Library/LaunchAgents`, `crontab`, active processes, and SwiftBar plugins (`/Users/corbet/Developer/vantage/plugins`).
3. Search specifically for any code calling `/auth/login-local`, `/auth/password-local`, `/auth/local-password`, `/device/setup`, or posting a password to a JetKVM Mini, with focused checks on Vantage, Watchboard, Agent Status (Agent Hub, Agent Pulse, FirstLayer Bar), `jetkvm-monitor`, `jetkvm-desk-vision`, `jetkvm-menubar-codex`, and `apps/jetkvm-command-center`.
4. For every match, report its file path, what it does, how often it runs, and the smallest change that moves it to an API token (or explains why upstream firmware restricts that endpoint). Make zero edits in `/Users/corbet/Developer`.

## Locked decision rule

- Every client code path that calls `POST /auth/login-local` or posts a local password to a Mini is flagged as a local-auth match, with its exact trigger cadence (background periodic vs on-demand user action) and smallest token-migration change.
- Every client that communicates with a Mini exclusively via `Authorization: Bearer <API_TOKEN>` is recorded as a compliant token client with its endpoints and polling cadence.
- Zero files in `/Users/corbet/Developer` may be modified.

## Configured API Tokens on `mac-mini-kvm`

Read on `2026-12-21T05:29Z` while `mac-mini-kvm` (`80f1b2dbb4ec`, `0.5.26-sigfix`) had `viewer.connected = false` (confirmed first via `getActivityState` over `/api/rpc`). Because `getApiAccess` is restricted to `JETKVM_API_ROLE_WEB_UI` in `components/jetkvm_api/api_core.c` (`HTTP 403 -32002` when called with an Admin token), the metadata table below was read over a single temporary WebRTC `rpc` DataChannel while no test or human viewer was active. API access is `enabled: true`, `personControl: false`, with `8` configured tokens (names and metadata only, no secrets or token IDs):

| Token Name | Role | Client | Last Used (UTC) | Expires (UTC) |
| :--- | :--- | :--- | :--- | :--- |
| `claude-code` | `control` | `api` | `2026-12-16T17:34:11Z` | None |
| `codex` | `view` | `api` | `2026-12-16T17:34:12Z` | None |
| `anti-gravity` | `view` | `api` | `2026-12-21T05:10:11Z` | None |
| `monitor` | `view` | `api` | `2026-12-11T16:35:42Z` | None |
| `antigravity-admin` | `admin` | `antigravity` | `2026-12-21T05:28:04Z` | `2027-03-16T17:55:35Z` |
| `jetkvm-command` | `admin` | `api` | `2026-12-17T02:39:34Z` | `2027-03-16T21:54:20Z` |
| `jetkvm-desk-hub` | `control` | `daemon` | `2026-12-21T05:29:50Z` | None |
| `jetkvm-command-center` | `admin` | `daemon` | `2026-12-21T04:38:56Z` | None |

Note on `monitor`: `com.corbet.jetkvm-monitor` is loaded on `Mac-mini.local`, yet its `lastUsedAt` is `2026-12-11T16:35:42Z` (consistent with `run.sh` waiting on a missing Keychain service-account token or failing before reaching `/api/rpc`). `jetkvm-desk-hub` is actively hitting `mac-mini-kvm` every `15 s` (`lastUsedAt` matched the exact query minute).

## Local-Login Matches in `/Users/corbet/Developer`

**Zero** background, scheduled, or polling clients in `/Users/corbet/Developer` call `/auth/login-local` or post a password to a JetKVM Mini. The only code in `/Users/corbet/Developer` that calls `/auth/login-local` or posts a local password to a Mini is the **on-demand local-password management form** inside `JetKVM Command Center` (two implementations of the same settings action):

### Match 1: JetKVM Command Center (macOS SwiftUI App)

- **File path:** `/Users/corbet/Developer/jetkvm-mini/apps/jetkvm-command-center/Swift/JetKVMDeviceSession.swift` (lines `1153-1211`, specifically `POST /auth/login-local` at line `1177`, `POST /device/setup` at line `1165`, `POST /auth/password-local` at line `1192`, `PUT /auth/password-local` at line `1196`, and `DELETE /auth/local-password` at line `1199`).
- **What it does:** `manageLocalAuth(op:mode:password:oldPassword:newPassword:)` authenticates with the current local password via `POST /auth/login-local` to obtain an `authToken` cookie before submitting `PUT /auth/password-local` (change password) or `DELETE /auth/local-password` (disable password). Steady-state fleet polling (`performPollLocked`, lines `128+`) and `LiveTailscaleCoordinator.ensurePollLoopRunning()` (every `4.5 s` when the popover/window is visible, or every `27 s` for widget-driven refreshes) use `Authorization: Bearer` exclusively against `/api/rpc` and `/api/screenshot` and never call `/auth/login-local`.
- **How often it runs:** On demand only, when a user explicitly submits the **Settings > Access & Security** local-password change or disable form. It does not run on any timer or background poll. (Note: opening the interactive WebRTC viewer window via `openNativeWebRTCConsole` or `openBrowserWebUI` loads the Mini Web UI `/` directly, which uses the browser's own Web UI login flow.)
- **Smallest change to move it to a token:** Firmware intentionally restricts password mutations (`/auth/password-local`, `/auth/local-password`) to cookie-authenticated `jetkvm_access` sessions and refuses API tokens on `getLocalAccess`/`setLocalAccess` (`components/jetkvm_api/api_core.c:45-50`), because changing or disabling the local password inherently rotates the authority epoch. Therefore, the smallest safe change in `JetKVMDeviceSession.swift` is not to replace `manageLocalAuth` with a token, but to remove `POST /auth/login-local` from `JetKVMDeviceSession.swift` and direct password changes to the Mini's own Web UI (`openBrowserWebUI(deviceId:path:"settings/access")`) with a warning that changing the password ends active viewers, leaving Command Center 100% token-only.

### Match 2: JetKVM Command Center (Python WebUI Daemon)

- **File path:** `/Users/corbet/Developer/jetkvm-mini/apps/jetkvm-command-center/serve.py` (lines `1834-1910`, specifically `POST /auth/login-local` at line `1868`, `POST /auth/password-local` at line `1880`, `PUT /auth/password-local` at line `1888`, `DELETE /auth/local-password` at line `1896`, plus mock self-test fixtures at lines `4481-4523`).
- **What it does:** Same on-demand `manage_local_auth()` handler as Match 1, exposed for the multi-OS Tailscale WebUI daemon. Its background `_poll_loop()` (lines `2242-2250`, every `4.5 s` while a dashboard viewer is connected) uses API tokens only.
- **How often it runs:** On demand only, when triggered by a user submitting the Access & Security password form while `serve.py` is running (not currently running as a LaunchAgent on either Mac).
- **Smallest change to move it to a token:** Same smallest change as Match 1: remove the `POST /auth/login-local` password-change proxy from `manage_local_auth()` and link directly to the Mini's Web UI settings page, keeping `serve.py` strictly Bearer-token authenticated.

## Compliant Token-Only JetKVM Clients (Verified Read-Only)

| Client | Host & Process / LaunchAgent | File Path | Auth Method | Cadence & Endpoints |
| :--- | :--- | :--- | :--- | :--- |
| `jetkvm-desk-vision` (`desk_hub.py`) | Mac mini (`com.corbet.jetkvm-desk-hub`, PID `80232`, active) | `/Users/corbet/Developer/jetkvm-desk-vision/desk_hub.py` (`745-755`, `3776-3795`) | `Authorization: Bearer` (`jetkvm-desk-hub`, Control role) | Every `15 s`: `POST /api/rpc` (`getActivityState`) and `POST /api/display/card` to `100.123.147.117` and `100.81.121.43`. Zero `/auth/login-local` calls. |
| `jetkvm-monitor` (`monitor.py`) | Mac mini (`com.corbet.jetkvm-monitor`, loaded) | `/Users/corbet/Developer/jetkvm-monitor/monitor.py` (`226`, `253`, `306`, `315`, `326`) | `Authorization: Bearer` (`monitor`, View role) | Every `60 s`: `POST /api/rpc` (`getVideoState`). Every `15 min`: `GET /api/screenshot?region=0,0,160,90`. Every `60 min`: `getLocalVersion`. Zero `/auth/login-local` calls. |
| `JetKVM Command Center` (steady-state polling) | MacBook Pro (`~/Applications/JetKVM Command Center.app`, PID `75802`, active) | `/Users/corbet/Developer/jetkvm-mini/apps/jetkvm-command-center/Swift/LiveTailscaleCoordinator.swift` (`2053-2070`) | `Authorization: Bearer` (`jetkvm-command-center`, Admin role) | Every `4.5 s` when popover visible (`27 s` widget background refresh, `18 s` Tailscale-only when occluded): `/api/rpc` and `/api/screenshot`. Zero `/auth/login-local` calls during polling. |

## Other Audited Repos Confirmed Clean (Zero Mini Auth Calls)

- **Vantage & Watchboard** (`/Users/corbet/Developer/vantage`, `/Users/corbet/Developer/vantage/plugins/{compute.10s.sh,infra.1m.sh,scouts.2m.sh,workspace.1m.sh}`, `/Users/corbet/Developer/vantage/app/{AgentStatus.swift,Hardware.swift,MachineViews.swift}`, `/Users/corbet/Developer/vantage/overview/`, `/Users/corbet/Developer/vantage-deck`): Zero JetKVM HTTP or auth calls. The only IP matches (`192.168.1.111`, `192.168.1.199`) are unit-test fixtures in `vantage/tests/check-device-alerts.py` and `check-home.py`.
- **Agent Status / Agent Hub / Agent Pulse / FirstLayer Bar** (`/Users/corbet/Developer/agent-hub`, `/Users/corbet/Developer/cowork/agent-pulse`, `/Users/corbet/Developer/firstlayer`, `/Users/corbet/Developer/firstlayer-bar`, `/Volumes/SupaFast/Developer/Brief-Deck-Spoolbar`): Zero JetKVM HTTP or auth calls.
- **`jetkvm-menubar-codex`** (`/Users/corbet/Developer/jetkvm-menubar-codex`): Empty directory.
- **`prior-art`** (`/Users/corbet/Developer/prior-art/cards/infra/jetkvm-mini-mcp.md:23`): Documentation card noting that third-party `YokihitoOkiBiz/jetkvm-mcp` logs in via `/auth/login-local` (disposition: Skip).
- **Note on Experiment 11 root cause (outside `~/Developer`):** The `/auth/login-local` calls that terminated the viewer in Experiment 11 seeds `1..4` came exclusively from our own temporary campaign harness scripts in the conversation scratch directory (`viewer_daemon.mjs` and `run_step3_agent_eval.mjs`), not from any client in `/Users/corbet/Developer`.

## Verdict

- **Hypothesis outcome:** **Refuted for background clients.** No monitor, SwiftBar plugin, Vantage/Watchboard component, Agent Status app, or background daemon in `/Users/corbet/Developer` calls `/auth/login-local` on a timer.
- **Only local-login matches found:** On-demand local-password management in `apps/jetkvm-command-center/Swift/JetKVMDeviceSession.swift:1177` and `apps/jetkvm-command-center/serve.py:1868` (user-initiated password rotation/removal only).
- **Files modified in `/Users/corbet/Developer`:** `0`.
