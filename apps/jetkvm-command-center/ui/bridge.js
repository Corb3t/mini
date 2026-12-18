const pendingClipReads = new Map()
let clipSeq = 0
const pendingInputAcks = new Map()
let inputReqSeq = 0
let simulatedInputTransport = null

if (typeof window !== 'undefined') {
  window.__receiveClipboardRead = payload => {
    if (!payload || !payload.reqId) return
    const resolve = pendingClipReads.get(payload.reqId)
    if (resolve) {
      pendingClipReads.delete(payload.reqId)
      resolve(String(payload.text || ''))
    }
  }
  window.__receiveInputAck = payload => {
    if (!payload || !payload.reqId) return
    const entry = pendingInputAcks.get(payload.reqId)
    if (entry) {
      clearTimeout(entry.timer)
      pendingInputAcks.delete(payload.reqId)
      entry.resolve({
        ok: payload.ok !== false,
        message: String(payload.message || '')
      })
    }
  }
  window.__setSimulatedTransport = fn => {
    simulatedInputTransport = typeof fn === 'function' ? fn : null
  }
}

export function hasSimulatedTransport() {
  return typeof simulatedInputTransport === 'function'
}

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

const webOpMap = {
  liveSaveSettings: 'saveSettings',
  liveClearToken: 'clearToken',
  liveAddManual: 'addManual',
  liveRemoveManual: 'removeManual',
  liveShortcut: 'shortcut',
  liveReleaseKeys: 'releaseKeys',
  liveTypeHid: 'typeHid',
  liveWake: 'wake',
  liveToggleMedia: 'media',
  liveSetOsDisplay: 'osDisplay',
  liveGuestTerminal: 'guestTerminal',
  livePushGuestClipboard: 'pushClip',
  livePullGuestClipboard: 'pullClip',
  liveSetDisplayRotation: 'rotation',
  liveSetBacklight: 'backlight',
  livePushDisplayCard: 'displayCard',
  liveSetJiggler: 'jiggler',
  liveSetForce1080p60: 'force1080p60',
  liveSendWOL: 'wol',
  liveRemoteClick: 'click'
}

let idemSeq = 0
function nextIdempotencyKey(type) {
  idemSeq += 1
  return type + '-' + Date.now() + '-' + idemSeq + '-' + Math.random().toString(16).slice(2, 8)
}

async function postWebAction(type, payload = {}) {
  if (!hasWebBackend()) return null
  const op = webOpMap[type]
  const targetId = type === 'liveAddManual' ? '__manual__' : (payload.id || '')
  const ccToken = typeof document !== 'undefined'
    ? (document.querySelector('meta[name="cc-action-token"]')?.getAttribute('content') || '')
    : ''
  try {
    const headers = {
      'Content-Type': 'application/json',
      'X-Idempotency-Key': nextIdempotencyKey(type)
    }
    if (ccToken) headers['X-Command-Center-Token'] = ccToken
    const resp = await fetch('./api/action', {
      method: 'POST',
      headers,
      body: JSON.stringify({ type, ...payload })
    })
    if (!resp.ok) {
      const msg = 'Command Center server HTTP ' + resp.status
      if (op && targetId) window.__receiveLiveOpDone?.({ id: targetId, op, ok: false, message: msg })
      else window.__receiveLiveNotice?.(msg)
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
    if (op && targetId) {
      window.__receiveLiveOpDone?.({ id: targetId, op, ok: data.ok !== false, message: data.notice || '' })
    } else if (data.notice) {
      window.__receiveLiveNotice?.(data.notice)
    }
    return data
  } catch {
    const msg = 'Command Center WebUI server unreachable'
    if (op && targetId) window.__receiveLiveOpDone?.({ id: targetId, op, ok: false, message: msg })
    else window.__receiveLiveNotice?.(msg)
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
  if (hasNativeHost()) {
    const reqId = 'clip-' + (++clipSeq)
    return new Promise(resolve => {
      const timer = setTimeout(() => {
        pendingClipReads.delete(reqId)
        resolve('')
      }, 1500)
      pendingClipReads.set(reqId, text => {
        clearTimeout(timer)
        resolve(text)
      })
      postNative('requestClipboard', { reqId })
    })
  }
  try {
    return await navigator.clipboard.readText()
  } catch {
    return ''
  }
}

export function syncMenuBarState(summary) {
  postNative('syncState', summary)
}

export function syncPopoverHeight(height) {
  postNative('syncHeight', { height: Math.round(Number(height) || 478) })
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
    params.set('data', currentRoute.data || 'live')
    params.set('id', device.id)
    if (currentRoute.theme) params.set('theme', currentRoute.theme)
    if (url.protocol === 'file:') url.hash = params.toString()
    else url.search = params.toString()
    const win = window.open(url.toString(), 'jetkvm-console-' + device.id, 'popup,resizable=yes,width=960,height=640')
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

export function setLiveLcdPage(deviceId, page) {
  const payload = { id: deviceId, page: Number(page) || 0 }
  if (postNative('liveSetLcdPage', payload)) return true
  return !!postWebAction('liveSetLcdPage', payload)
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

export function removeManualLiveDevice(deviceId) {
  if (postNative('liveRemoveManual', { id: deviceId })) return true
  return !!postWebAction('liveRemoveManual', { id: deviceId })
}

export function sendLiveShortcut(deviceId, label, keys) {
  if (postNative('liveShortcut', { id: deviceId, label, keys })) return true
  return !!postWebAction('liveShortcut', { id: deviceId, label, keys })
}

export function sendLiveReleaseKeys(deviceId) {
  if (postNative('liveReleaseKeys', { id: deviceId })) return true
  return !!postWebAction('liveReleaseKeys', { id: deviceId })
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
    let target = base
    try {
      const parsed = new URL(base)
      if (!parsed.searchParams.has('embed')) parsed.searchParams.set('embed', '1')
      target = parsed.toString()
    } catch {}
    const win = window.open(target, 'jetkvm-webrtc-' + id, 'popup,resizable=yes,width=1180,height=740')
    if (!win) window.open(target, '_blank', 'noopener,noreferrer')
    else win.focus?.()
    return true
  }
  return false
}

export function launchLiveSSH(ssh) {
  const trimmed = String(ssh || '').trim()
  if (!trimmed || trimmed.startsWith('-')) return false
  if (postNative('liveOpenSSH', { ssh: trimmed })) return true
  if (typeof window !== 'undefined') {
    window.location.href = 'ssh://' + trimmed
    return true
  }
  return false
}

export function setLiveOsDisplay(deviceId, displayId, enabled = true) {
  const payload = { id: deviceId, displayId: displayId || '', enabled: !!enabled }
  if (postNative('liveSetOsDisplay', payload)) return true
  return !!postWebAction('liveSetOsDisplay', payload)
}

export function runLiveGuestTerminal(deviceId, command) {
  const payload = { id: deviceId, command: String(command || '') }
  if (postNative('liveGuestTerminal', payload)) return true
  return !!postWebAction('liveGuestTerminal', payload)
}

export function pushLiveGuestClipboard(deviceId, text) {
  const payload = { id: deviceId, text: String(text || '') }
  if (postNative('livePushGuestClipboard', payload)) return true
  return !!postWebAction('livePushGuestClipboard', payload)
}

export function pullLiveGuestClipboard(deviceId) {
  if (postNative('livePullGuestClipboard', { id: deviceId })) return true
  return !!postWebAction('livePullGuestClipboard', { id: deviceId })
}

export function setLiveDisplayRotation(deviceId, rotation) {
  const payload = { id: deviceId, rotation: String(rotation) }
  if (postNative('liveSetDisplayRotation', payload)) return true
  return !!postWebAction('liveSetDisplayRotation', payload)
}

export function setLiveBacklight(deviceId, brightness) {
  const payload = { id: deviceId, brightness: Number(brightness) }
  if (postNative('liveSetBacklight', payload)) return true
  return !!postWebAction('liveSetBacklight', payload)
}

export function setLiveJiggler(deviceId, enabled) {
  const payload = { id: deviceId, enabled: !!enabled }
  if (postNative('liveSetJiggler', payload)) return true
  return !!postWebAction('liveSetJiggler', payload)
}

export function setLiveForce1080p60(deviceId, enabled) {
  const payload = { id: deviceId, enabled: !!enabled }
  if (postNative('liveSetForce1080p60', payload)) return true
  return !!postWebAction('liveSetForce1080p60', payload)
}

export function sendLiveWOL(deviceId, macAddress, broadcastIP = '') {
  const payload = { id: deviceId, macAddress: String(macAddress || ''), broadcastIP: String(broadcastIP || '') }
  if (postNative('liveSendWOL', payload)) return true
  return !!postWebAction('liveSendWOL', payload)
}

export function requestLiveRegionZoom(deviceId, x, y, width, height, maxWidth, maxHeight) {
  const payload = {
    id: deviceId,
    x: Math.round(x),
    y: Math.round(y),
    width: Math.round(width),
    height: Math.round(height),
    maxWidth: maxWidth ? Math.round(maxWidth) : null,
    maxHeight: maxHeight ? Math.round(maxHeight) : null
  }
  if (postNative('liveRegionZoom', payload)) return true
  return !!postWebAction('liveRegionZoom', payload)
}

export function sendLiveRemoteClick(deviceId, x, y, right = false, doubleClick = false) {
  const payload = { id: deviceId, x: Math.round(x), y: Math.round(y), right: !!right, double: !!doubleClick }
  if (postNative('liveRemoteClick', payload)) return true
  return !!postWebAction('liveRemoteClick', payload)
}

export function sendLiveRemoteDrag(deviceId, x1, y1, x2, y2) {
  const payload = {
    id: deviceId,
    from_x: Math.round(x1),
    from_y: Math.round(y1),
    to_x: Math.round(x2),
    to_y: Math.round(y2),
    x1: Math.round(x1),
    y1: Math.round(y1),
    x2: Math.round(x2),
    y2: Math.round(y2),
    quiet: true
  }
  if (postNative('liveRemoteDrag', payload)) return true
  return !!postWebAction('liveRemoteDrag', payload)
}

export function sendLiveRemoteScroll(deviceId, x, y, directionOrDx, amountOrDy) {
  const isDir = typeof directionOrDx === 'string'
  const payload = isDir
    ? {
        id: deviceId,
        x: Math.round(x),
        y: Math.round(y),
        direction: directionOrDx,
        amount: Math.max(1, Math.min(30, Math.round(Number(amountOrDy) || 3))),
        quiet: true
      }
    : {
        id: deviceId,
        x: Math.round(x),
        y: Math.round(y),
        dx: Math.round(Number(directionOrDx) || 0),
        dy: Math.round(Number(amountOrDy) || 0),
        quiet: true
      }
  if (postNative('liveRemoteScroll', payload)) return true
  return !!postWebAction('liveRemoteScroll', payload)
}

export async function dispatchDeviceInput(deviceId, op, payload = {}, { isLive = false, timeoutMs = 15000 } = {}) {
  const wireMap = {
    typeHid: 'liveTypeHid',
    shortcut: 'liveShortcut',
    click: 'liveRemoteClick',
    drag: 'liveRemoteDrag',
    scroll: 'liveRemoteScroll',
    releaseKeys: 'liveReleaseKeys'
  }
  const msgType = wireMap[op]
  if (!msgType) return { ok: false, message: 'Unsupported input operation' }
  const wirePayload = { id: deviceId, quiet: true, ...payload }

  if (typeof simulatedInputTransport === 'function') {
    try {
      const res = await simulatedInputTransport({ type: msgType, op, ...wirePayload })
      if (res && typeof res === 'object') {
        return { ok: res.ok !== false, message: String(res.message || '') }
      }
      return { ok: res !== false, message: '' }
    } catch (err) {
      return { ok: false, message: String(err?.message || err || 'Simulated input failed') }
    }
  }

  if (!isLive) {
    return { ok: true, message: '' }
  }

  if (hasNativeHost()) {
    const reqId = 'in-' + (++inputReqSeq)
    return new Promise(resolve => {
      const timer = setTimeout(() => {
        pendingInputAcks.delete(reqId)
        resolve({ ok: false, message: 'Input timed out waiting for JetKVM' })
      }, timeoutMs)
      pendingInputAcks.set(reqId, { resolve, timer })
      postNative(msgType, { ...wirePayload, reqId })
    })
  }

  if (hasWebBackend()) {
    const resp = await postWebAction(msgType, wirePayload)
    if (!resp) return { ok: false, message: 'Command Center WebUI server unreachable' }
    return { ok: resp.ok !== false, message: String(resp.notice || '') }
  }

  return { ok: true, message: '' }
}

export function loadLiveDeviceCategory(deviceId, category) {
  const payload = { id: deviceId, category: String(category || 'general') }
  if (postNative('liveLoadCategory', payload)) return Promise.resolve(null)
  return postWebAction('liveLoadCategory', payload)
}

export function callLiveDeviceRpc(deviceId, method, params = null, label = '', refreshCategory = '', reqId = '') {
  const payload = {
    id: deviceId,
    method: String(method || ''),
    params: params && typeof params === 'object' ? params : null,
    label: String(label || ''),
    refreshCategory: String(refreshCategory || ''),
    reqId: String(reqId || '')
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

export function setNativeDemoScenariosVisible(enabled) {
  return postNative('setDemoScenariosVisible', { enabled: !!enabled })
}

export function pushLiveDisplayCard(deviceId, mode, faceId, card, recipe = null) {
  const payload = {
    id: String(deviceId || ''),
    mode: String(mode || 'composite'),
    faceId: String(faceId || ''),
    card: card && typeof card === 'object' ? card : {},
    recipe: recipe && typeof recipe === 'object' ? recipe : null
  }
  if (postNative('livePushDisplayCard', payload)) return true
  return !!postWebAction('livePushDisplayCard', payload)
}
