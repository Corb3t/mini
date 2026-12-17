export function hasNativeHost() {
  return typeof window !== 'undefined' && !!window.webkit?.messageHandlers?.jetkvmHost
}

export function hasWebBackend() {
  return typeof window !== 'undefined' && !hasNativeHost() && /^https?:$/i.test(window.location?.protocol || '')
}

export function hasLiveTransport() {
  return hasNativeHost() || hasWebBackend()
}

export function isAppleClient() {
  if (hasNativeHost()) return true
  if (typeof navigator === 'undefined') return false
  const p = (navigator.userAgentData?.platform || navigator.platform || navigator.userAgent || '').toLowerCase()
  return /mac|iphone|ipad|ipod/.test(p)
}

export function modKeyLabel() {
  return isAppleClient() ? '⌘' : 'Ctrl '
}

export function postNative(type, payload = {}) {
  if (hasNativeHost()) {
    window.webkit.messageHandlers.jetkvmHost.postMessage({ type, ...payload })
    return true
  }
  return false
}

let idemSeq = 0
function nextIdempotencyKey(type) {
  idemSeq += 1
  return type + '-' + Date.now() + '-' + idemSeq + '-' + Math.random().toString(16).slice(2, 8)
}

async function postWebAction(type, payload = {}) {
  if (!hasWebBackend()) return null
  try {
    const resp = await fetch('./api/action', {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        'X-Idempotency-Key': nextIdempotencyKey(type)
      },
      body: JSON.stringify({ type, ...payload })
    })
    if (!resp.ok) {
      window.__receiveLiveNotice?.('Command Center server HTTP ' + resp.status)
      return null
    }
    const data = await resp.json()
    if (data.fleet) window.__receiveLiveFleet?.(data.fleet)
    if (data.guestTerminal) window.__receiveGuestTerminal?.(data.guestTerminal)
    if (data.regionZoom) window.__receiveRegionZoom?.(data.regionZoom)
    if (data.deviceSettings) window.__receiveDeviceSettings?.(data.deviceSettings)
    if (data.rpcResult) window.__receiveRpcResult?.(data.rpcResult)
    if (data.localAuth) window.__receiveLocalAuth?.(data.localAuth)
    if (typeof data.clipboardText === 'string') {
      try {
        await navigator.clipboard.writeText(data.clipboardText)
      } catch {}
      window.__receivePulledClipboard?.(data.clipboardText)
    }
    if (data.notice) window.__receiveLiveNotice?.(data.notice)
    return data
  } catch {
    window.__receiveLiveNotice?.('Command Center WebUI server unreachable')
    return null
  }
}

let eventStream = null
let streamActive = false

function openWebStream() {
  if (!hasWebBackend() || !streamActive || document.hidden || eventStream) return
  try {
    const es = new EventSource('./api/events')
    eventStream = es
    es.addEventListener('fleet', ev => {
      try {
        const parsed = JSON.parse(ev.data)
        window.__receiveLiveFleet?.(parsed)
      } catch {}
    })
    es.onerror = () => {
      if (eventStream === es) {
        es.close()
        eventStream = null
        if (streamActive && !document.hidden) {
          setTimeout(openWebStream, 2500)
        }
      }
    }
  } catch {}
}

function closeWebStream() {
  if (eventStream) {
    eventStream.close()
    eventStream = null
  }
}

export function setWebLiveActive(active) {
  if (!hasWebBackend()) return
  streamActive = !!active
  if (streamActive && !document.hidden) {
    openWebStream()
    fetch('./api/fleet', { cache: 'no-store' })
      .then(r => (r.ok ? r.json() : null))
      .then(d => { if (d) window.__receiveLiveFleet?.(d) })
      .catch(() => {})
  } else {
    closeWebStream()
  }
}

if (typeof document !== 'undefined') {
  document.addEventListener('visibilitychange', () => {
    if (!hasWebBackend()) return
    if (document.hidden) closeWebStream()
    else if (streamActive) openWebStream()
  })
}

export async function writeClipboard(value) {
  const str = String(value || '')
  if (postNative('copy', { value: str })) return true
  try {
    await navigator.clipboard.writeText(str)
    return true
  } catch {
    return false
  }
}

export async function readClipboard() {
  if (typeof window.__jetkvmClipboardText === 'string' && window.__jetkvmClipboardText.length) {
    postNative('requestClipboard')
    return window.__jetkvmClipboardText
  }
  postNative('requestClipboard')
  try {
    return await navigator.clipboard.readText()
  } catch {
    return ''
  }
}

export function syncMenuBarState(summary) {
  postNative('syncState', summary)
}

export function openDetachedKVMWindow(device, currentRoute = {}) {
  if (postNative('openDetachedConsole', {
    id: device.id,
    name: device.name,
    host: device.host,
    model: device.model
  })) {
    return true
  }
  if (typeof window !== 'undefined') {
    const url = new URL(window.location.href)
    const params = new URLSearchParams()
    params.set('detached', '1')
    params.set('node', 'console')
    params.set('data', currentRoute.data || 'ideal')
    params.set('id', device.id)
    if (currentRoute.theme) params.set('theme', currentRoute.theme)
    if (url.protocol === 'file:') url.hash = params.toString()
    else url.search = params.toString()
    const win = window.open(url.toString(), 'jetkvm-console-' + device.id, 'popup,width=720,height=520')
    if (win) win.focus?.()
    return !!win
  }
  return false
}

export function requestLiveRefresh(deviceId = '') {
  if (postNative('liveRefresh', { id: deviceId })) return true
  return !!postWebAction('liveRefresh', { id: deviceId })
}

export function setLivePollPaused(paused) {
  if (postNative('liveSetPollPaused', { paused: !!paused })) return true
  return !!postWebAction('liveSetPollPaused', { paused: !!paused })
}

export function cycleLiveLcd(deviceId) {
  if (postNative('liveCycleLcd', { id: deviceId })) return true
  return !!postWebAction('liveCycleLcd', { id: deviceId })
}

export function saveLiveDeviceSettings(payload) {
  if (postNative('liveSaveSettings', payload)) return true
  return !!postWebAction('liveSaveSettings', payload)
}

export function clearLiveDeviceToken(deviceId) {
  if (postNative('liveClearToken', { id: deviceId })) return true
  return !!postWebAction('liveClearToken', { id: deviceId })
}

export function addManualLiveDevice(payload) {
  if (postNative('liveAddManual', payload)) return true
  return !!postWebAction('liveAddManual', payload)
}

export function sendLiveShortcut(deviceId, label, keys) {
  if (postNative('liveShortcut', { id: deviceId, label, keys })) return true
  return !!postWebAction('liveShortcut', { id: deviceId, label, keys })
}

export function sendLiveTypeHid(deviceId, text) {
  if (postNative('liveTypeHid', { id: deviceId, text })) return true
  return !!postWebAction('liveTypeHid', { id: deviceId, text })
}

export function sendLiveWake(deviceId) {
  if (postNative('liveWake', { id: deviceId })) return true
  return !!postWebAction('liveWake', { id: deviceId })
}

export function sendLiveToggleMedia(deviceId, filename, mount) {
  if (postNative('liveToggleMedia', { id: deviceId, filename, mount: !!mount })) return true
  return !!postWebAction('liveToggleMedia', { id: deviceId, filename, mount: !!mount })
}

export function openLiveWebUI(device, path = '') {
  const id = typeof device === 'object' ? device?.id : device
  if (postNative('liveOpenWebUI', { id, path })) return true
  const base = typeof device === 'object' ? (device?.baseURL || ('http://' + device?.host)) : ''
  if (base && typeof window !== 'undefined') {
    const clean = path.startsWith('/') ? path.slice(1) : path
    const target = clean ? base + '/' + clean : base
    window.open(target, '_blank', 'noopener,noreferrer')
    return true
  }
  return false
}

export function openLiveWebRTCWindow(device) {
  const id = typeof device === 'object' ? device?.id : device
  if (postNative('liveOpenWebRTCWindow', { id })) return true
  const base = typeof device === 'object' ? (device?.baseURL || ('http://' + device?.host)) : ''
  if (base && typeof window !== 'undefined') {
    const win = window.open(base, 'jetkvm-webrtc-' + id, 'popup,width=1180,height=740')
    if (!win) window.open(base, '_blank', 'noopener,noreferrer')
    else win.focus?.()
    return true
  }
  return false
}

export function launchLiveSSH(ssh) {
  const trimmed = String(ssh || '').trim()
  if (!trimmed) return false
  if (postNative('liveOpenSSH', { ssh: trimmed })) return true
  if (typeof window !== 'undefined' && /^[a-zA-Z0-9._@:-]+$/.test(trimmed)) {
    window.location.href = 'ssh://' + trimmed
    return true
  }
  return false
}

export function setLiveOsDisplay(deviceId, displayId, enabled = true) {
  if (postNative('liveSetOsDisplay', { id: deviceId, displayId: displayId || '', enabled: !!enabled })) return true
  return !!postWebAction('liveSetOsDisplay', { id: deviceId, displayId: displayId || '', enabled: !!enabled })
}

export function runLiveGuestTerminal(deviceId, command) {
  if (postNative('liveGuestTerminal', { id: deviceId, command: String(command || '') })) return true
  return !!postWebAction('liveGuestTerminal', { id: deviceId, command: String(command || '') })
}

export function pushLiveGuestClipboard(deviceId, text) {
  if (postNative('livePushGuestClipboard', { id: deviceId, text: String(text || '') })) return true
  return !!postWebAction('livePushGuestClipboard', { id: deviceId, text: String(text || '') })
}

export function pullLiveGuestClipboard(deviceId) {
  if (postNative('livePullGuestClipboard', { id: deviceId })) return true
  return !!postWebAction('livePullGuestClipboard', { id: deviceId })
}

export function setLiveDisplayRotation(deviceId, rotation) {
  if (postNative('liveSetDisplayRotation', { id: deviceId, rotation: String(rotation) })) return true
  return !!postWebAction('liveSetDisplayRotation', { id: deviceId, rotation: String(rotation) })
}

export function setLiveBacklight(deviceId, brightness) {
  if (postNative('liveSetBacklight', { id: deviceId, brightness: Number(brightness) })) return true
  return !!postWebAction('liveSetBacklight', { id: deviceId, brightness: Number(brightness) })
}

export function setLiveJiggler(deviceId, enabled) {
  if (postNative('liveSetJiggler', { id: deviceId, enabled: !!enabled })) return true
  return !!postWebAction('liveSetJiggler', { id: deviceId, enabled: !!enabled })
}

export function sendLiveWOL(deviceId, macAddress, broadcastIP = '') {
  if (postNative('liveSendWOL', { id: deviceId, macAddress: String(macAddress || ''), broadcastIP: String(broadcastIP || '') })) return true
  return !!postWebAction('liveSendWOL', { id: deviceId, macAddress: String(macAddress || ''), broadcastIP: String(broadcastIP || '') })
}

export function requestLiveRegionZoom(deviceId, x, y, width, height) {
  const payload = { id: deviceId, x: Math.round(x), y: Math.round(y), width: Math.round(width), height: Math.round(height) }
  if (postNative('liveRegionZoom', payload)) return true
  return !!postWebAction('liveRegionZoom', payload)
}

export function sendLiveRemoteClick(deviceId, x, y, right = false, doubleClick = false) {
  const payload = { id: deviceId, x: Math.round(x), y: Math.round(y), right: !!right, double: !!doubleClick }
  if (postNative('liveRemoteClick', payload)) return true
  return !!postWebAction('liveRemoteClick', payload)
}

export function sendLiveRemoteDrag(deviceId, x1, y1, x2, y2) {
  const payload = { id: deviceId, x1: Math.round(x1), y1: Math.round(y1), x2: Math.round(x2), y2: Math.round(y2) }
  if (postNative('liveRemoteDrag', payload)) return true
  return !!postWebAction('liveRemoteDrag', payload)
}

export function sendLiveRemoteScroll(deviceId, x, y, dx, dy) {
  const payload = { id: deviceId, x: Math.round(x), y: Math.round(y), dx: Math.round(dx), dy: Math.round(dy) }
  if (postNative('liveRemoteScroll', payload)) return true
  return !!postWebAction('liveRemoteScroll', payload)
}

export function loadLiveDeviceCategory(deviceId, category) {
  const payload = { id: deviceId, category: String(category || 'general') }
  if (postNative('liveLoadCategory', payload)) return Promise.resolve(null)
  return postWebAction('liveLoadCategory', payload)
}

export function callLiveDeviceRpc(deviceId, method, params = null, label = '', refreshCategory = '') {
  const payload = {
    id: deviceId,
    method: String(method || ''),
    params: params && typeof params === 'object' ? params : null,
    label: String(label || ''),
    refreshCategory: String(refreshCategory || '')
  }
  if (postNative('liveCallRpc', payload)) return Promise.resolve(null)
  return postWebAction('liveCallRpc', payload)
}

export function manageLiveLocalAuth(deviceId, op, fields = {}) {
  const payload = {
    id: deviceId,
    op: String(op || 'status'),
    mode: String(fields.mode || 'password'),
    password: String(fields.password || ''),
    oldPassword: String(fields.oldPassword || ''),
    newPassword: String(fields.newPassword || '')
  }
  if (postNative('liveLocalAuth', payload)) return Promise.resolve(null)
  return postWebAction('liveLocalAuth', payload)
}

export function setNativeLaunchAtLogin(enabled) {
  return postNative('setLaunchAtLogin', { enabled: !!enabled })
}
