import { signal } from '@preact/signals'

export const nowSec = signal(Math.floor(Date.now() / 1000))
export const hostSurfaceVisible = signal(true)
let nowTimer

function syncNowClock() {
  clearInterval(nowTimer)
  nowTimer = null
  if (typeof document !== 'undefined' && !document.hidden && hostSurfaceVisible.peek()) {
    nowSec.value = Math.floor(Date.now() / 1000)
    nowTimer = setInterval(() => {
      if (!document.hidden && hostSurfaceVisible.peek()) {
        nowSec.value = Math.floor(Date.now() / 1000)
      }
    }, 1000)
  }
}

if (typeof window !== 'undefined') {
  window.__setHostSurfaceVisible = visible => {
    hostSurfaceVisible.value = !!visible
    syncNowClock()
    window.dispatchEvent(new Event('hostSurfaceVisibilityChanged'))
  }
  document.addEventListener('visibilitychange', syncNowClock)
  syncNowClock()
}

const defaultMedia = {
  mac: [
    { id: 'mac-rec', filename: 'macos-recovery-27.img', size: '1.8 GB', source: 'TF Card', mounted: false },
    { id: 'mac-ubu', filename: 'ubuntu-24.04.2-arm64.iso', size: '2.6 GB', source: 'TF Card', mounted: false }
  ],
  unraid: [
    { id: 'unr-res', filename: 'unraid-7.0.1-usb-rescue.img', size: '820 MB', source: 'TF Card', mounted: false },
    { id: 'unr-mem', filename: 'memtest86-pro-11.iso', size: '148 MB', source: 'TF Card', mounted: false }
  ],
  windows: [
    { id: 'win-pe', filename: 'win11-24h2-pe-recovery.iso', size: '4.9 GB', source: 'microSD', mounted: false },
    { id: 'win-vio', filename: 'virtio-win-0.1.266.iso', size: '708 MB', source: 'microSD', mounted: true }
  ],
  server: [
    { id: 'pve-iso', filename: 'proxmox-ve_8.3-1.iso', size: '1.5 GB', source: 'microSD', mounted: false },
    { id: 'deb-net', filename: 'debian-12.9-netinst.iso', size: '630 MB', source: 'microSD', mounted: false }
  ],
  linux: [
    { id: 'lnx-ubu', filename: 'ubuntu-24.04.2-live.iso', size: '2.7 GB', source: 'microSD', mounted: false }
  ]
}

export function device(id, name, screen, ip, age, fields = {}) {
  const model = fields.model || (['mac', 'unraid'].includes(screen) ? 'JetKVM Mini' : 'JetKVM')
  const latency = fields.latency !== undefined ? fields.latency : 9
  const relay = !!fields.relay
  const fault = fields.fault || null
  const tailscaleIP = '100.101.20.' + ip
  const lanIP = '192.168.1.' + ip
  const ladder = fields.ladder || (
    fault === 'Offline'
      ? [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Failed', detail: 'Peer handshake timed out' },
          { id: 't2', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Failed', detail: 'No local mDNS reply' }
        ]
      : relay
      ? [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Failed', detail: 'UDP NAT hole-punch blocked' },
          { id: 't2', tier: 'Tailscale DERP (nyc)', endpoint: 'derp-nyc.tailscale.com', state: 'Selected', detail: (latency || 44) + ' ms relayed stream' },
          { id: 't3', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Skipped', detail: 'Remote subnet' }
        ]
      : [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Selected', detail: (latency || 7) + ' ms WireGuard direct' },
          { id: 't2', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Standby', detail: '1 ms local mDNS ready' },
          { id: 't3', tier: 'Tailscale DERP (ord)', endpoint: 'derp-ord.tailscale.com', state: 'Skipped', detail: 'Direct path active' }
        ]
  )

  return {
    id,
    name,
    screen,
    age,
    model,
    ip: tailscaleIP,
    lanIP,
    host: id + '-kvm.demo.invalid',
    ssh: fields.ssh !== undefined ? fields.ssh : id + '.demo.invalid',
    latency,
    layout: 'US',
    quality: 'Auto',
    viewers: 0,
    agent: null,
    role: null,
    fault,
    lcdPage: 0,
    tempC: model === 'JetKVM Mini' ? 41 : 39,
    firmware: model === 'JetKVM Mini' ? '0.4.8-p4' : '0.5.3-rv',
    bitrateMbps: model === 'JetKVM Mini' ? 3.4 : 4.8,
    fps: model === 'JetKVM Mini' ? 30 : 60,
    media: (defaultMedia[screen] || []).map(m => ({ ...m })),
    ladder,
    pendingApproval: null,
    ...fields
  }
}

// OS Services 0.4.7+ supports /api/screenshot; earlier releases return 503 while OS Services video is enabled (docs/api.md:75).
export function isOsServicesScreenshotCapable(version) {
  if (!version) return false
  const m = String(version).trim().match(/^v?(\d+)\.(\d+)\.(\d+)/)
  if (!m) return false
  const maj = Number(m[1])
  const min = Number(m[2])
  const pat = Number(m[3])
  if (maj !== 0) return maj > 0
  if (min !== 4) return min > 4
  return pat >= 7
}

export const isAuthFault = d => !!d && ['Needs token', 'Token invalid', 'API off', 'Insecure HTTP'].includes(d.fault)
export const canControlLive = d => !!(d?.isLive && (d.tokenRole === 'Control' || d.tokenRole === 'Admin'))
export const isUsbDetached = d => !!d?.isLive && (d.usbState || '').toLowerCase() === 'not attached'
export const hasHeldHidKeys = d => !!(d?.isLive && ((d.heldKeyCount || 0) > 0 || (d.heldModifiersMask || 0) !== 0))

export function shouldDisableLegacyOsVideo(d) {
  return !!(
    d?.isLive &&
    d.fault === 'No HDMI' &&
    d.osServicesConnected &&
    d.osServicesVideoActive &&
    d.osServicesVersion &&
    !isOsServicesScreenshotCapable(d.osServicesVersion)
  )
}

export function suggestedOsDisplay(d) {
  if (!d?.isLive || d.fault !== 'No HDMI' || !d.osServicesConnected || d.tokenRole !== 'Admin') return null
  if (!isOsServicesScreenshotCapable(d.osServicesVersion)) return null
  const list = d.osServicesAvailableDisplays || []
  if (!list.length) return null
  if (!d.osServicesVideoEnabledSetting || !list.includes(d.osServicesCaptureDisplay || '')) {
    return list[0]
  }
  return null
}

export function readonlyOsDisplayMismatch(d) {
  if (!d?.isLive || d.fault !== 'No HDMI' || !d.osServicesConnected || d.tokenRole === 'Admin') return null
  if (!isOsServicesScreenshotCapable(d.osServicesVersion)) return null
  const list = d.osServicesAvailableDisplays || []
  return list.length > 0 ? list[0] : null
}

export const online = d => !!d && d.fault !== 'Offline'
export function connected(d) {
  if (!online(d)) return false
  if (d.isLive) {
    if (d.activityFresh === false) return false
    return Array.isArray(d.liveAgents) && d.liveAgents.length > 0
  }
  return !!(d.agent && !d.expired && !d.paused)
}
// getVideoState.streaming reflects encoder wake state (triggered by /api/screenshot), whereas viewerConnected reflects an active WebRTC peer.
export function personViewers(d) {
  if (!online(d)) return 0
  if (d.isLive) {
    if (d.activityFresh === false) return d.localWebRTCOpen ? 1 : 0
    return d.viewerConnected || d.webUIControlActive || d.localWebRTCOpen ? 1 : 0
  }
  return Math.max(0, Number(d?.viewers) || 0)
}
export function agentEyeKind(name, model = '') {
  const hay = ((name || '') + ' ' + (model || '')).toLowerCase()
  if (/claude|anthropic|sonnet|opus|haiku/.test(hay)) return 'claude'
  if (/codex|openai|\bgpt\b|\bo[134]-/.test(hay)) return 'codex'
  if (/antigravity|gemini|google|\bagy\b|carbon|flash/.test(hay)) return 'gemini'
  return 'mcp'
}
export function shortAgentName(name, model = '') {
  const raw = String(name || '').trim()
  const kind = agentEyeKind(raw, model)
  if (kind === 'claude') return 'Claude'
  if (kind === 'codex') return 'Codex'
  if (kind === 'gemini') return /antigravity|\bagy\b/i.test(raw) ? 'Antigravity' : 'Gemini'
  if (!raw) return 'MCP'
  return raw.length > 12 ? raw.slice(0, 11) + '…' : raw
}
export function activeViewerEyes(d) {
  if (!online(d)) return []
  const items = []
  const pCount = personViewers(d)
  if (pCount > 0) {
    const src = String(d.viewerSource || '').toLowerCase()
    const shortLabel = pCount > 1
      ? pCount + ' viewing'
      : d.webUIControlActive
      ? 'Operator'
      : src === 'cloud'
      ? 'Cloud'
      : '1 viewing'
    const detailLabel =
      (pCount > 1 ? pCount + ' viewers' : '1 person viewing') +
      (src ? ' (' + src + ')' : '') +
      (d.webUIControlActive ? ' · Web UI in control' : '')
    items.push({
      key: 'person',
      kind: 'person',
      count: pCount,
      isControl: !!d.webUIControlActive,
      shortLabel,
      detailLabel
    })
  }
  if (connected(d)) {
    if (d.isLive) {
      d.liveAgents.forEach((a, idx) => {
        const kind = agentEyeKind(a.agent, a.model)
        const isCtrl = !!(a.isInput || a.role === 'Control' || a.role === 'Admin')
        items.push({
          key: 'agent-' + idx + '-' + a.agent,
          kind,
          count: 1,
          isControl: !!a.isInput,
          hasControlRole: isCtrl,
          shortLabel: shortAgentName(a.agent, a.model),
          detailLabel: a.agent + (a.model ? ' (' + a.model + ')' : '') + (a.action ? ' · ' + a.action : '')
        })
      })
    } else {
      const lastTool = d.agent === 'Codex' ? 'screenshot' : 'zoom'
      const kind = agentEyeKind(d.agent, '')
      const isCtrl = controlled(d)
      items.push({
        key: 'agent-demo-' + d.agent,
        kind,
        count: 1,
        isControl: isCtrl,
        hasControlRole: isCtrl,
        shortLabel: shortAgentName(d.agent, ''),
        detailLabel: d.agent + ' · ' + (d.taken ? 'Input paused' : lastTool)
      })
    }
  }
  return items
}
export function viewerSummaryText(d) {
  const items = activeViewerEyes(d)
  if (!items.length) return ''
  return items.map(x => x.detailLabel).join(', ')
}
export const available = d => !!d && !d.fault && !d.isCheckingInitial
export const controlled = d => connected(d) && (d.isLive ? d.liveAgents.some(a => a.isInput || a.role === 'Control' || a.role === 'Admin') : d.role === 'Control' && !d.taken)
export const status = d => d?.fault || (d?.isCheckingInitial ? 'Checking…' : d?.webUIControlActive ? 'Web UI active' : 'Online')
export const platform = d => ({ mac: 'macOS', unraid: 'Unraid OS', windows: 'Windows', linux: 'Linux', server: 'Proxmox VE' })[d?.screen] || 'Linux'

export function deriveFleetBadge({ total = 0, online: onlineCount = 0, faults = 0, activeViewers = 0, activeMCP = 0 }) {
  if (total === 0) {
    return { text: '', isAlert: false, isMCP: false, isViewing: false, label: 'JetKVM Command Center: No devices configured' }
  }
  if (faults > 0) {
    const text = faults === 1 ? '1 issue' : faults + ' issues'
    return { text, isAlert: true, isMCP: false, isViewing: false, label: 'JetKVM Command Center alert: ' + text }
  }
  if (activeViewers > 0 && activeMCP > 0) {
    const pWord = activeViewers === 1 ? '1 person viewing' : activeViewers + ' people viewing'
    return {
      text: activeViewers + ' · ' + activeMCP + ' MCP',
      isAlert: false,
      isMCP: true,
      isViewing: true,
      label: 'JetKVM Command Center: ' + onlineCount + ' online, ' + pWord + ', ' + activeMCP + ' active MCP sessions'
    }
  }
  if (activeViewers > 0) {
    const pWord = activeViewers === 1 ? '1 person viewing' : activeViewers + ' people viewing'
    return {
      text: activeViewers + ' viewing',
      isAlert: false,
      isMCP: false,
      isViewing: true,
      label: 'JetKVM Command Center: ' + onlineCount + ' online, ' + pWord
    }
  }
  if (activeMCP > 0) {
    return {
      text: activeMCP + ' MCP',
      isAlert: false,
      isMCP: true,
      isViewing: true,
      label: 'JetKVM Command Center: ' + onlineCount + ' online, ' + activeMCP + ' active MCP sessions'
    }
  }
  return {
    text: String(onlineCount),
    isAlert: false,
    isMCP: false,
    isViewing: false,
    label: 'JetKVM Command Center: ' + onlineCount + ' online'
  }
}

export function ageSeconds(d) {
  if (!d) return null
  if (d.isLive && d.capturedAtMs != null) {
    return Math.max(0, nowSec.value - Math.round(d.capturedAtMs / 1000))
  }
  return d.age ?? null
}

export function isStaleLiveFrame(d) {
  if (!d?.isLive || !d.liveImage) return false
  const s = ageSeconds(d)
  return !!d.fault || (s != null && s > 15)
}

export function isStaleFrame(d) {
  if (!d) return false
  if (d.isLive) return isStaleLiveFrame(d)
  if (d.age == null) return false
  return !!d.fault || d.age > 15
}

export function compactModeText(d) {
  const res = d?.resolutionLabel ? String(d.resolutionLabel).replace(/\s+/g, '') : ''
  const fps = d?.fps ? Number(d.fps) : 0
  if (res && fps > 0) return res + ' @ ' + fps + ' Hz'
  if (res) return res
  return '1080p60'
}

export function tileFaultLabel(d) {
  if (!d?.fault) return ''
  if (d.fault === '1080p60 refused') return '1080p60 capture off'
  if (d.fault === 'Mode unsupported') {
    const res = d.resolutionLabel ? String(d.resolutionLabel).replace(/\s+/g, '') : ''
    const fps = d.fps ? Number(d.fps) : 0
    return (res ? res + (fps > 0 ? '@' + fps : '') : 'Mode') + ' unsupported'
  }
  return d.fault
}

export function directInputBlockReason(d, { livePlaying = true, privacyBlur = false } = {}) {
  if (!d) {
    return { code: 'missing-device', message: 'Host disconnected from fleet', actionLabel: 'Back to devices', action: 'devices' }
  }
  if (!online(d)) {
    return { code: 'offline', message: 'KVM is offline', actionLabel: 'Refresh', action: 'refreshOne' }
  }
  if (d.isLive && (!d.tokenConfigured || isAuthFault(d))) {
    return { code: 'auth', message: 'Connect a Control or Admin API token', actionLabel: 'Connect token', action: 'settings' }
  }
  if (d.isLive && !canControlLive(d)) {
    return { code: 'auth', message: 'View-only token cannot send input', actionLabel: 'Update token', action: 'settings' }
  }
  if (isUsbDetached(d)) {
    return { code: 'usb-detached', message: 'USB HID is detached from host', actionLabel: 'Shortcuts / WOL', action: 'keys' }
  }
  if (d.webUIControlActive) {
    return { code: 'webui-lock', message: 'Web UI session has control (-32005)', actionLabel: 'Refresh', action: 'refreshOne' }
  }
  if (controlled(d)) {
    return { code: 'agent-lock', message: 'Active agent currently holds input', actionLabel: 'Take control', action: 'take' }
  }
  if (d.locked) {
    return { code: 'locked', message: 'Remote desktop is locked', actionLabel: 'Unlock demo', action: 'unlock' }
  }
  if (privacyBlur) {
    return { code: 'privacy-blur', message: 'Direct input paused while privacy blur is on', actionLabel: 'Turn off blur', action: 'toggleBlur' }
  }
  if (!livePlaying) {
    return { code: 'paused', message: 'Snapshot polling is paused', actionLabel: 'Resume polling', action: 'resumePoll' }
  }
  if (d.waking) {
    return { code: 'waking', message: 'Waking host over USB…', actionLabel: '', action: '' }
  }
  if (d.fault === '1080p60 refused') {
    return {
      code: 'no-signal',
      message: compactModeText(d) + ' capture is off',
      actionLabel: d.tokenRole === 'Admin' ? 'Allow 1080p60' : 'Settings',
      action: d.tokenRole === 'Admin' ? 'enable1080p60' : 'settings'
    }
  }
  if (d.fault === 'Mode unsupported') {
    return {
      code: 'no-signal',
      message: compactModeText(d) + ' exceeds 1920×1080 limit',
      actionLabel: 'Settings',
      action: 'settings'
    }
  }
  const osDisp = suggestedOsDisplay(d)
  if (osDisp) {
    return { code: 'no-signal', message: 'OS Services Display ' + osDisp + ' ready', actionLabel: 'Use Display ' + osDisp, action: 'useOsDisplay', displayId: osDisp }
  }
  if (shouldDisableLegacyOsVideo(d) && d.tokenRole === 'Admin') {
    return { code: 'no-signal', message: 'Legacy OS Services video blocks capture', actionLabel: 'Use HDMI', action: 'useHdmi' }
  }
  const hasFrame = d.isLive ? !!d.liveImage : d.age != null
  if (!hasFrame || (d.fault && d.fault !== 'Busy')) {
    return {
      code: 'no-signal',
      message: d.fault === 'No HDMI' ? 'No HDMI video signal' : (d.fault || 'Awaiting fresh frame'),
      actionLabel: d.fault === 'No HDMI' ? 'Wake USB' : 'Refresh',
      action: d.fault === 'No HDMI' ? 'wakeHost' : 'refreshOne'
    }
  }
  if (isStaleFrame(d)) {
    return { code: 'stale', message: 'Frame is stale (' + age(d) + ')', actionLabel: 'Refresh frame', action: 'refreshOne' }
  }
  return null
}

export function formatRelativeSeconds(s) {
  if (s == null) return 'No capture'
  return s < 2 ? 'Just now' : s < 60 ? s + 's ago' : s < 3600 ? Math.floor(s / 60) + 'm ago' : Math.floor(s / 3600) + 'h ago'
}

export function age(d) {
  return formatRelativeSeconds(ageSeconds(d))
}

export function formatAuditAge(ev) {
  if (!ev) return ''
  if (typeof ev.timestampMs === 'number' && ev.timestampMs > 0) {
    const s = Math.max(0, nowSec.value - Math.round(ev.timestampMs / 1000))
    return formatRelativeSeconds(s)
  }
  return ev.when || ''
}

export function formatUptime(sec) {
  if (sec == null || sec < 0) return null
  if (sec < 60) return sec + 's'
  if (sec < 3600) return Math.floor(sec / 60) + 'm'
  if (sec < 86400) return Math.floor(sec / 3600) + 'h ' + Math.floor((sec % 3600) / 60) + 'm'
  return Math.floor(sec / 86400) + 'd ' + Math.floor((sec % 86400) / 3600) + 'h'
}

export function matchesQuery(x, query, hardwareFn) {
  const text = (query || '').trim().toLowerCase()
  if (!text) return true
  return [
    x.name,
    x.host,
    x.ip,
    x.lanIP,
    x.wifiSSID,
    x.macAddress,
    x.deviceID,
    x.ssh,
    platform(x),
    hardwareFn ? hardwareFn(x) : '',
    x.model
  ]
    .filter(Boolean)
    .join(' ')
    .toLowerCase()
    .includes(text)
}

export function extractTokenInput(raw) {
  const trimmed = String(raw || '').trim()
  if (!trimmed) return ''
  if (trimmed.startsWith('op://')) return trimmed
  const m = trimmed.match(/\bjk_[A-Za-z0-9_-]{8,}\b/)
  return m ? m[0] : trimmed
}

export function warning(d) {
  if (!d) return ''
  if (d.webUIControlActive && !d.fault) {
    return 'Operator active in Web UI (-32005) · remote HID input locked for 5s while video continues.'
  }
  if (!d.fault) return ''
  if (d.fault === 'Insecure HTTP') {
    return d.authError || 'Refused cleartext HTTP outside Tailscale. Use a Tailscale address or https://.'
  }
  if (d.fault === 'Token invalid') {
    return d.authError || 'Saved token was rejected (401). Click Connect token to paste a fresh key from Settings → Agents and API.'
  }
  if (d.fault === 'API off') {
    return d.authError || 'Agents and API access is off on this Mini (403), or this token is View-only. Enable it in Settings → Agents and API.'
  }
  if (d.fault === '1080p60 refused') {
    return d.tokenRole === 'Admin'
      ? 'Host outputs ' + compactModeText(d) + ' while 60 Hz capture is turned off. Click Allow 1080p60 to capture at 30 fps.'
      : 'Host outputs ' + compactModeText(d) + '. Connect an Admin token or open Web UI to enable 1080p60 capture.'
  }
  if (d.fault === 'Mode unsupported') {
    return 'Host outputs ' + compactModeText(d) + ', above the Mini 1920×1080 capture limit. Lower the host display resolution to 1920×1080.'
  }
  if (d.isLive && d.fault === 'No HDMI') {
    if (shouldDisableLegacyOsVideo(d)) {
      return 'OS Services ' + d.osServicesVersion + ' (< 0.4.7) returns 503 on screenshots while OS Video is enabled. Disable OS Video or update OS Services.'
    }
    const nextDisp = suggestedOsDisplay(d)
    if (nextDisp) {
      if (!d.osServicesVideoEnabledSetting) {
        return 'No physical HDMI · OS Services connected (Display ' + nextDisp + ' ready).'
      }
      return d.osServicesCaptureDisplay
        ? 'OS Services capture is set to Display ' + d.osServicesCaptureDisplay + ', but host reports Display ' + nextDisp + '.'
        : 'No physical HDMI · OS Services Auto is enabled (Display ' + nextDisp + ' ready on host).'
    }
    const roDisp = readonlyOsDisplayMismatch(d)
    if (roDisp) {
      return 'No physical HDMI · OS Services reports Display ' + roDisp + ' (connect an Admin token or open Web UI to switch).'
    }
    if (isUsbDetached(d)) {
      return 'No HDMI signal & USB detached. Check cables, use LAN WOL, or connect via SSH.'
    }
    if (d.osServicesConnected) {
      return 'No HDMI signal · OS Services ' + (d.osServicesVersion || '') + ' active over USB.'
    }
  }
  return ({
    'Needs token': 'Connect once to view live screen, control input, and customize the Mini display.',
    Offline: 'KVM unreachable. Check Tailscale connectivity and click Refresh.',
    Busy: 'KVM API queue busy (503). Backing off automatically; last frame retained.',
    'No HDMI': 'No HDMI signal. Wake the host over USB or check the video cable.'
  })[d.fault] || d.fault
}
