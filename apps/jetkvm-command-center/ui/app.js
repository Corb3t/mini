import { render } from 'preact'
import { html } from 'htm/preact'
import { useLayoutEffect, useRef } from 'preact/hooks'
import { signal, computed, batch } from '@preact/signals'
import { route, nav } from './route.js'
import { icon } from './icons.js'
import ideal from './data/ideal.js'
import empty from './data/empty.js'
import edge from './data/edge.js'
import { device, online, available, connected, controlled, personViewers, isAuthFault, canControlLive, matchesQuery, deriveFleetBadge, nowSec, hostSurfaceVisible } from './data/model.js'
import { Playback, flash, sample, wake, toggle, live } from './feeds.js'
import { lcdReady } from './displays.js'
import { endAll, afterRoute, refreshMotion, stampMotion, numberMotion, lcdPageMotion } from './motion.js'
import { hardware } from './hardware.js'
import { Console, Agents, Sheet } from './panels.js'
import { DeviceSettings } from './device_settings.js'
import { getSimulatedCategory, applySimulatedRpc, applySimulatedLocalAuth } from './data/settings_sim.js'
import {
  configureInputController,
  capturedDeviceId,
  isActivelyCapturing,
  isLocalReleaseChord,
  releaseCapture,
  cancelDeviceQueue,
  enqueueInput,
  clearInputError
} from './input_controller.js'
import {
  writeClipboard,
  syncMenuBarState,
  syncPopoverHeight,
  openNativeSettings,
  hasNativeHost,
  hasWebBackend,
  hasSimulatedTransport,
  modKeyLabel,
  setWebLiveActive,
  requestLiveRefresh,
  cycleLiveLcd,
  setLiveLcdPage,
  saveLiveDeviceSettings,
  clearLiveDeviceToken,
  addManualLiveDevice,
  removeManualLiveDevice,
  sendLiveShortcut,
  sendLiveReleaseKeys,
  sendLiveTypeHid,
  sendLiveWake,
  sendLiveToggleMedia,
  setLiveOsDisplay,
  setLiveDisplayRotation,
  setLiveBacklight,
  pushLiveDisplayCard,
  setLiveJiggler,
  setLiveForce1080p60,
  sendLiveWOL,
  sendLiveRemoteClick,
  runLiveGuestTerminal,
  pushLiveGuestClipboard,
  pullLiveGuestClipboard,
  loadLiveDeviceCategory,
  callLiveDeviceRpc,
  manageLiveLocalAuth
} from './bridge.js'
import * as a from './variants/a.js'
import * as b from './variants/b.js'

const sets = { ideal, empty, edge }
const cloneDevices = key => (sets[key]?.devices || []).map(d => ({ ...d, media: (d.media || []).map(m => ({ ...m })), ladder: (d.ladder || []).map(t => ({ ...t })) }))

const demoSource = signal(cloneDevices(sets[route.value.data] ? route.value.data : 'ideal'))
const liveSource = signal([])
const liveTailnet = signal('dog-basilisk.ts.net')
const tokenStoreName = signal('Local Vault')
const liveTailscaleError = signal('')
const liveAuditLog = signal([])
const liveFirmwareAudit = signal([])
const liveDeskHubCards = signal({})
const liveDeskHubConnected = signal(false)
const guestTermState = signal({ ran: false, ok: true, output: '' })
const regionZoomState = signal(null)
const regionZoomImage = computed(() => regionZoomState.value?.dataURL || '')
const lastKnownHostMeta = signal(null)
const launchAtLoginState = signal(false)
const demoVisibleState = signal(!hasNativeHost() || route.value.data !== 'live')
const privacyBlur = signal(false)
const pendingOps = signal({})
const opErrors = signal({})
const pendingTimers = new Map()
const queuedWidgetPushes = new Map()
const demoAuditLog = signal([...(sets[route.value.data]?.audit || [])])
const discoveredList = signal([...(sets[route.value.data]?.discovered || [])])
const actorFilter = signal('all')
const globalPaused = signal(false)
const deviceSettingsState = signal(null)
const deviceSettingsBusy = signal(false)
const settingsReturnNode = signal('devices')
const pendingRpcResolvers = new Map()
let rpcReqSeq = 0

const isLiveRoute = computed(() => route.value.data === 'live')
const activeSource = computed(() => (isLiveRoute.value ? liveSource.value : demoSource.value))
const activeAudit = computed(() => {
  if (!isLiveRoute.value) return demoAuditLog.value
  const fw = liveFirmwareAudit.value
  const local = liveAuditLog.value.filter(loc =>
    !fw.some(f => f.hostName === loc.hostName && Math.abs((f.timestampMs || 0) - (loc.timestampMs || 0)) < 15000)
  )
  return [...fw, ...local]
    .sort((x, y) => (y.timestampMs || 0) - (x.timestampMs || 0))
    .slice(0, 24)
})

const rows = computed(() => activeSource.value.map(d => ({
  ...d,
  qualityLabel: d.resolutionLabel || (d.quality === '720p' ? '1280 × 720' : '1920 × 1080')
})))
const selected = computed(() => rows.value.find(x => x.id === route.value.id) || rows.value[0])
const operatingTarget = computed(() => {
  const id = route.value.id
  if (id) return rows.value.find(x => x.id === id) || null
  return route.value.detached === '1' ? null : (rows.value[0] || null)
})
const panel = signal('')
const notice = signal('')
const open = signal(true)
const query = signal('')
const loading = signal(false)
let toastTimer
let refreshTimer
let liveRefreshSafetyTimer
let pendingManualRefreshIds = []

function clearOpErrorFor(id) {
  if (!id || !opErrors.peek()[id]) return
  const copy = { ...opErrors.peek() }
  delete copy[id]
  opErrors.value = copy
}

function setOpErrorFor(id, msg) {
  if (!id || !msg) return
  opErrors.value = { ...opErrors.peek(), [id]: String(msg) }
}

function markOpPending(id, op, timeoutMs = 13500) {
  clearOpErrorFor(id)
  const key = id + ':' + op
  clearTimeout(pendingTimers.get(key))
  pendingOps.value = { ...pendingOps.peek(), [key]: true }
  const timer = setTimeout(() => {
    clearOpPending(id, op)
    if (op === 'wake') patch(id, { waking: false })
    setOpErrorFor(id, 'Request timed out. Check KVM reachability and try again.')
  }, timeoutMs)
  pendingTimers.set(key, timer)
}

function clearOpPending(id, op) {
  const key = id + ':' + op
  clearTimeout(pendingTimers.get(key))
  pendingTimers.delete(key)
  if (!pendingOps.peek()[key]) return
  const copy = { ...pendingOps.peek() }
  delete copy[key]
  pendingOps.value = copy
}

configureInputController({
  getDevice: id => rows.peek().find(x => x.id === id) || null,
  getGuardOpts: () => ({ livePlaying: live.peek(), privacyBlur: privacyBlur.peek() })
})

window.addEventListener('blur', () => releaseCapture('blur'))
document.addEventListener('visibilitychange', () => {
  if (document.hidden) releaseCapture('hidden')
})
window.addEventListener('hostSurfaceVisibilityChanged', () => {
  if (!hostSurfaceVisible.peek()) releaseCapture('hidden')
})

window.__receiveLiveFleet = payload => {
  if (!payload || !Array.isArray(payload.devices)) return
  clearTimeout(liveRefreshSafetyTimer)
  const manualIds = pendingManualRefreshIds
  pendingManualRefreshIds = []
  let flashedIds = []
  batch(() => {
    nowSec.value = Math.floor(Date.now() / 1000)
    if (payload.tailnet) liveTailnet.value = payload.tailnet
    if (payload.tokenStoreName) tokenStoreName.value = payload.tokenStoreName
    liveTailscaleError.value = payload.tailscaleError ? String(payload.tailscaleError) : ''
    if (Array.isArray(payload.audit)) liveFirmwareAudit.value = payload.audit
    if (payload.deskHubCards && typeof payload.deskHubCards === 'object') {
      liveDeskHubCards.value = payload.deskHubCards
    }
    if (typeof payload.deskHubConnected === 'boolean') {
      liveDeskHubConnected.value = payload.deskHubConnected
    }
    const prevById = new Map(liveSource.peek().map(x => [x.id, x]))
    const currentSelId = selected.peek()?.id
    const prevSelStamp = prevById.get(currentSelId)?.capturedAtMs
    liveSource.value = payload.devices.map(d => {
      const prev = prevById.get(d.id)
      const restoredImg = d.keepCachedImage && !d.liveImage && prev?.liveImage ? prev.liveImage : d.liveImage
      const next = { ...d, liveImage: restoredImg }
      return prev?.waking && !next.liveImage ? { ...next, waking: true } : next
    })
    const nextSelStamp = liveSource.peek().find(x => x.id === currentSelId)?.capturedAtMs
    if (prevSelStamp !== nextSelStamp) {
      regionZoomState.value = null
    }
    const capId = capturedDeviceId.peek()
    if (capId && !liveSource.peek().some(x => x.id === capId)) {
      releaseCapture('device-disappeared')
    }
    if (manualIds.length) {
      flashedIds = liveSource.peek().filter(d => manualIds.includes(d.id) && d.liveImage).map(d => d.id)
      if (flashedIds.length) flash(flashedIds)
    }
    loading.value = false
  })
  if (flashedIds.length) {
    requestAnimationFrame(() => stampMotion(flashedIds))
  }
}

window.__receiveLiveNotice = text => {
  clearTimeout(liveRefreshSafetyTimer)
  pendingManualRefreshIds = []
  loading.value = false
  if (text) notify(String(text))
}

window.__receiveLiveOpDone = payload => {
  if (!payload || !payload.id || !payload.op) return
  batch(() => {
    clearOpPending(payload.id, payload.op)
    if (payload.op === 'wake') patch(payload.id, { waking: false })
    if (payload.ok) {
      clearOpErrorFor(payload.id)
      if (['saveSettings', 'addManual', 'removeManual'].includes(payload.op)) {
        panel.value = ''
      }
      if (payload.message) notify(String(payload.message))
    } else if (payload.message) {
      setOpErrorFor(payload.id, payload.message)
      notify(String(payload.message))
    }
  })
  if (payload.op === 'displayCard' && queuedWidgetPushes.has(payload.id)) {
    const nextPush = queuedWidgetPushes.get(payload.id)
    queuedWidgetPushes.delete(payload.id)
    queueMicrotask(() => go('pushWidget', nextPush))
  }
}

window.__receiveGuestTerminal = payload => {
  if (!payload) return
  guestTermState.value = {
    ran: true,
    ok: payload.ok !== false,
    output: String(payload.output || '')
  }
}

window.__receiveRegionZoom = payload => {
  if (!payload) return
  if (payload.ok && payload.dataURL) {
    regionZoomState.value = {
      id: payload.id || operatingTarget.peek()?.id || selected.peek()?.id || '',
      dataURL: payload.dataURL,
      x: Number(payload.x || 0),
      y: Number(payload.y || 0),
      width: Number(payload.width || 0),
      height: Number(payload.height || 0),
      sourceWidth: Number(payload.sourceWidth || 0),
      sourceHeight: Number(payload.sourceHeight || 0)
    }
  } else {
    regionZoomState.value = null
    if (payload.error) notify('Region zoom unavailable: ' + String(payload.error))
  }
}

window.__receiveLaunchAtLogin = flag => {
  launchAtLoginState.value = !!flag
}

window.__receiveHostCapabilities = caps => {
  if (caps && typeof caps.demoVisible === 'boolean') {
    demoVisibleState.value = caps.demoVisible
  }
}

window.__receiveDeviceSettings = payload => {
  if (!payload) return
  const curId = selected.peek()?.id
  if (payload.id && curId && payload.id !== curId) return
  deviceSettingsState.value = { ...payload, stamp: Date.now() }
  deviceSettingsBusy.value = false
}

window.__receiveRpcResult = payload => {
  const reqId = payload?.reqId
  if (reqId && pendingRpcResolvers.has(reqId)) {
    const fn = pendingRpcResolvers.get(reqId)
    pendingRpcResolvers.delete(reqId)
    fn(payload)
    return
  }
  if (!reqId && pendingRpcResolvers.size === 1) {
    const [onlyKey, fn] = pendingRpcResolvers.entries().next().value
    pendingRpcResolvers.delete(onlyKey)
    fn(payload)
  }
}

window.__receiveLocalAuth = payload => {
  if (!payload || !payload.state) return
  const prev = deviceSettingsState.peek()
  if (prev && prev.id === payload.id) {
    deviceSettingsState.value = {
      ...prev,
      values: { ...(prev.values || {}), localAuth: payload.state },
      stamp: Date.now()
    }
  }
}

window.addEventListener('freezeFrames', () => {
  if (isLiveRoute.peek()) return
  demoSource.value = demoSource.value.map(d => (lcdReady(d) && d.age != null ? { ...d, age: 0 } : d))
})

function addAudit(actorKind, actor, hostName, detail) {
  const entry = {
    id: 'ev-' + Date.now() + '-' + Math.random().toString(16).slice(2, 6),
    timestampMs: Date.now(),
    actorKind,
    actor,
    hostName,
    detail,
    when: 'Just now'
  }
  if (isLiveRoute.peek()) {
    liveAuditLog.value = [entry, ...liveAuditLog.value].slice(0, 20)
  } else {
    demoAuditLog.value = [entry, ...demoAuditLog.value].slice(0, 18)
  }
}

function notify(text) {
  clearTimeout(toastTimer)
  notice.value = text
  if (text) toastTimer = setTimeout(() => { notice.value = '' }, 2900)
}

function patch(id, fields) {
  if (isLiveRoute.peek()) {
    liveSource.value = liveSource.value.map(x => (x.id === id ? { ...x, ...fields } : x))
  } else {
    demoSource.value = demoSource.value.map(x => (x.id === id ? { ...x, ...fields } : x))
  }
}

function change(parts) {
  releaseCapture('route-change')
  batch(() => {
    if (parts.data && parts.data !== route.value.data) {
      clearTimeout(refreshTimer)
      clearTimeout(liveRefreshSafetyTimer)
      loading.value = false
      globalPaused.value = false
      if (parts.data !== 'live' && sets[parts.data]) {
        demoSource.value = cloneDevices(parts.data)
        demoAuditLog.value = [...(sets[parts.data].audit || [])]
        discoveredList.value = [...(sets[parts.data].discovered || [])]
      }
    }
    query.value = ''
    panel.value = ''
    regionZoomState.value = null
    notify('')
    open.value = true
    nav(parts)
  })
}

function refresh(one) {
  if (loading.value) return
  if (!isLiveRoute.value && !rows.value.length) return
  const target = one ? (operatingTarget.value?.id || selected.value?.id) : null
  regionZoomState.value = null
  if (isLiveRoute.value) {
    const ids = rows.value.filter(d => (!target || d.id === target) && online(d)).map(d => d.id)
    pendingManualRefreshIds = ids
    loading.value = true
    refreshMotion(ids)
    notify('Reloading fresh dashboard snapshots…')
    requestLiveRefresh(target || '')
    clearTimeout(liveRefreshSafetyTimer)
    liveRefreshSafetyTimer = setTimeout(() => {
      pendingManualRefreshIds = []
      loading.value = false
    }, 15000)
    return
  }

  const matching = d => !target || d.id === target
  const eligible = lcdReady
  const count = rows.value.filter(d => matching(d) && eligible(d)).length
  const skipped = rows.value.filter(d => matching(d) && !eligible(d)).length
  const ids = rows.value.filter(d => matching(d) && eligible(d)).map(d => d.id)
  loading.value = true
  refreshMotion(ids)
  notify('Refreshing snapshots…')
  refreshTimer = setTimeout(() => {
    batch(() => {
      demoSource.value = demoSource.value.map(d => (matching(d) && eligible(d) && d.age != null ? { ...d, age: 0 } : d))
      loading.value = false
      flash(ids)
      if (count) sample(target)
      notify(count ? count + ' refreshed' + (skipped ? ' · ' + skipped + ' unavailable' : '') : 'Snapshot unavailable. Check the device status.')
    })
    requestAnimationFrame(() => stampMotion(ids))
  }, 760)
}

async function copy(value) {
  const ok = await writeClipboard(value)
  if (ok) notify('Copied to clipboard')
  else window.prompt('Copy value', value)
}

function matches(q) {
  return rows.value.filter(x => matchesQuery(x, q, hardware))
}

function step(offset, focus = false) {
  if (route.value.detached === '1') return
  const list = route.value.node === 'devices' ? matches(query.value) : rows.value
  if (!list.length) return
  const pos = list.findIndex(x => x.id === selected.value?.id)
  const d = list[(pos + offset + list.length) % list.length]
  releaseCapture('target-changed')
  regionZoomState.value = null
  guestTermState.value = { ran: false, ok: true, output: '' }
  nav({ id: d.id })
  const el = document.querySelector('[data-unit="' + d.id + '"]')
  if (focus) el?.focus({ preventScroll: true })
  el?.scrollIntoView({ block: 'nearest' })
}

function go(action, value) {
  const inConsole = route.value.node === 'console' || route.value.detached === '1'
  const d = inConsole ? operatingTarget.value : selected.value
  const id = typeof value === 'string' && rows.value.some(x => x.id === value) ? value : d?.id
  switch (action) {
    case 'menu':
      if (hasNativeHost()) return
      if (open.value) {
        releaseCapture('menu-closed')
        endAll()
        panel.value = ''
        open.value = false
        document.querySelector('#menu')?.focus()
      } else {
        open.value = true
        queueMicrotask(focusSelected)
      }
      break
    case 'dismiss':
      panel.value = ''
      regionZoomState.value = null
      clearOpErrorFor('__manual__')
      notify('')
      break
    case 'clearRegionZoom':
      regionZoomState.value = null
      break
    case 'clearOpError':
      clearOpErrorFor(value)
      clearInputError(value)
      break
    case 'notify':
      if (value) notify(String(value))
      break
    case 'resumePoll':
      if (!live.peek()) toggle()
      break
    case 'togglePoll':
      toggle()
      if (!live.peek()) releaseCapture('poll-paused')
      break
    case 'toggleBlur':
      privacyBlur.value = !privacyBlur.value
      if (privacyBlur.value) releaseCapture('privacy-blur')
      notify(privacyBlur.value ? 'Privacy blur on' : 'Privacy blur off')
      break
    case 'toggleLayout': {
      const nextLayout = route.value.layout === 'compact' ? 'wide' : 'compact'
      nav({ layout: nextLayout })
      notify(nextLayout === 'compact' ? 'Compact 620 px menubar twin' : 'Expanded multiviewer layout')
      break
    }
    case 'jumpAlert': {
      const faulted = rows.value.find(x => (isLiveRoute.value ? x.fault && x.fault !== 'Needs token' : x.fault))
      if (faulted) {
        change({ node: 'devices', id: faulted.id })
        queueMicrotask(focusSelected)
      } else {
        go('agents')
      }
      break
    }
    case 'scenario':
      change({ data: value, node: 'devices', id: '' })
      break
    case 'devices':
    case 'console':
    case 'agents':
      change({ node: action, id: id || '' })
      break
    case 'fullSettings':
      if (route.value.node === 'console' || route.value.node === 'devices') {
        settingsReturnNode.value = route.value.node
      }
      change({ node: 'settings', id: id || '', tab: route.value.tab || 'general' })
      break
    case 'openSettingsTab':
      if (route.value.node === 'console' || route.value.node === 'devices') {
        settingsReturnNode.value = route.value.node
      }
      change({ node: 'settings', id: value?.id || d?.id || '', tab: value?.tab || 'general' })
      break
    case 'settings':
      releaseCapture('dialog')
      if (!hasNativeHost()) {
        if (route.value.node === 'console' || route.value.node === 'devices') {
          settingsReturnNode.value = route.value.node
        }
        change({ node: 'settings', id: id || '', tab: route.value.tab || 'general' })
        break
      }
      if (id && id !== d?.id) nav({ id })
      notify('')
      panel.value = 'settings'
      break
    case 'select':
      releaseCapture('target-changed')
      regionZoomState.value = null
      guestTermState.value = { ran: false, ok: true, output: '' }
      nav({ id })
      break
    case 'query': {
      query.value = value
      const match = matches(value)
      if (match.length && !match.some(x => x.id === d?.id)) nav({ id: match[0].id })
      break
    }
    case 'refresh':
      refresh(route.value.node === 'console')
      break
    case 'refreshOne':
      refresh(true)
      break
    case 'copy':
      copy(value)
      break
    case 'endpoint': {
      const target = rows.value.find(x => x.id === id)
      if (!target) return
      copy((target.isLive ? (target.baseURL || ('http://' + target.host)) : ('https://' + target.host)) + '/api/mcp')
      break
    }
    case 'cycleLcd': {
      const x = rows.value.find(item => item.id === id)
      if (!x) return
      const total = x.isLive && x.model === 'JetKVM Mini' ? 4 : 3
      const nextPage = ((x.lcdPage || 0) + 1) % total
      patch(id, { lcdPage: nextPage })
      if (x.isLive) cycleLiveLcd(id)
      requestAnimationFrame(() => lcdPageMotion(id))
      const pageNames = x.isLive && x.model === 'JetKVM Mini'
        ? ['Home screen', 'Status screen', 'About screen', 'Settings menu']
        : ['Network & ports', 'Video stream', 'Hardware & tailnet']
      notify(x.model + ' display · ' + pageNames[nextPage])
      break
    }
    case 'setLcdPage': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x) return
      patch(x.id, { lcdPage: value.page })
      if (x.isLive) setLiveLcdPage(x.id, value.page)
      requestAnimationFrame(() => lcdPageMotion(x.id))
      break
    }
    case 'wakeHost': {
      const x = rows.value.find(item => item.id === id)
      if (!x || x.waking || pendingOps.peek()[id + ':wake']) return
      if (x.isLive) {
        patch(id, { waking: true })
        markOpPending(id, 'wake', 14000)
        notify('Sending live USB wakeHost pulse to ' + x.name + '…')
        addAudit('person', 'Operator', x.name, 'Sent live USB wakeHost RPC')
        sendLiveWake(id)
        return
      }
      patch(id, { waking: true })
      notify('Sending USB HID wake pulse to ' + x.name + '…')
      addAudit('person', 'Operator', x.name, 'Sent USB HID wakeHost pulse')
      setTimeout(() => {
        patch(id, { waking: false, fault: null, age: 0 })
        flash([id])
        notify(x.name + ' · HDMI signal restored')
      }, 950)
      break
    }
    case 'enable1080p60': {
      const x = rows.value.find(item => item.id === id)
      if (!x || pendingOps.peek()[id + ':force1080p60']) return
      markOpPending(id, 'force1080p60')
      notify('Enabling 1080p60 capture on ' + x.name + '…')
      addAudit('person', 'Operator', x.name, 'Enabled 1080p60 HDMI capture')
      setLiveForce1080p60(id, true)
      break
    }
    case 'toggleJiggler': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':jiggler']) return
      patch(x.id, { jigglerEnabled: value.enabled })
      markOpPending(x.id, 'jiggler')
      addAudit('person', 'Operator', x.name, (value.enabled ? 'Enabled' : 'Disabled') + ' USB mouse jiggler')
      setLiveJiggler(x.id, value.enabled)
      break
    }
    case 'setBacklight': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':backlight']) return
      patch(x.id, { backlightBrightness: value.brightness })
      markOpPending(x.id, 'backlight')
      addAudit('person', 'Operator', x.name, 'Set physical display brightness to ' + value.brightness)
      setLiveBacklight(x.id, value.brightness)
      break
    }
    case 'setRotation': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':rotation']) return
      patch(x.id, { displayRotation: value.rotation })
      if (!x.isLive) {
        notify('Previewing ' + value.rotation + '° physical rotation on ' + x.name)
        break
      }
      markOpPending(x.id, 'rotation')
      addAudit('person', 'Operator', x.name, 'Set physical display rotation to ' + value.rotation + '°')
      setLiveDisplayRotation(x.id, value.rotation)
      break
    }
    case 'pushWidget': {
      const x = rows.value.find(item => item.id === value?.id)
      if (!x) return
      const mode = value.mode || 'composite'
      const faceId = value.faceId || (mode === 'deskhub' ? 'auto' : mode === 'ondevice' ? 'link' : 'composite')
      const recipe = value.recipe && typeof value.recipe === 'object' ? value.recipe : null
      const cleanCard = {
        title: String(value.card?.title || x.name || 'Desk Hub').trim().slice(0, 24) || 'Desk Hub',
        tag: x.isLive ? 'LIVE' : 'SIM',
        value: String(value.card?.value ?? '--').trim().slice(0, 18) || '--',
        tone: Math.max(1, Math.min(5, Number(value.card?.tone || 2))),
        bars: Array.isArray(value.card?.bars) ? value.card.bars.slice(-16).map(n => Math.max(0, Math.min(100, Number(n) || 0))) : [],
        rows: Array.isArray(value.card?.rows)
          ? value.card.rows
              .slice(0, 3)
              .map(r => [String(r?.[0] ?? '').trim().slice(0, 12), String(r?.[1] ?? '').trim().slice(0, 16)])
              .filter(r => r[0] || r[1])
          : [],
        ttlSec: Math.max(5, Number(value.card?.ttlSec || 120)),
        ageSec: Math.max(0, Math.floor(Number(value.card?.ageSec ?? value.card?.age_sec ?? 0) || 0)),
        mode,
        faceId,
        ...(value.card?.layout
          ? {
              layout: String(value.card.layout),
              ...(value.card?.telemetry ? { telemetry: value.card.telemetry } : {})
            }
          : {})
      }
      if (x.isLive) {
        patch(x.id, { deskCard: cleanCard, widgetMode: mode, widgetFaceId: faceId, widgetRecipe: recipe, lcdPage: 0 })
        if (pendingOps.peek()[x.id + ':displayCard']) {
          queuedWidgetPushes.set(x.id, value)
          break
        }
        markOpPending(x.id, 'displayCard', 12000)
        notify('Pushing "' + cleanCard.title + '" to ' + x.name + ' physical display…')
        addAudit('person', 'Operator', x.name, 'Pushed "' + cleanCard.title + '" widget to Mini display')
        pushLiveDisplayCard(x.id, mode, faceId, cleanCard, recipe)
        break
      }
      patch(x.id, { deskCard: cleanCard, widgetMode: mode, widgetFaceId: faceId, widgetRecipe: recipe, lcdPage: 0 })
      addAudit('person', 'Operator', x.name, 'Pushed "' + cleanCard.title + '" widget to Mini display')
      notify('Pushed "' + cleanCard.title + '" to ' + x.name + ' physical display')
      break
    }
    case 'releaseKeys': {
      const x = rows.value.find(item => item.id === id)
      if (!x) return
      cancelDeviceQueue(x.id)
      if (hasSimulatedTransport()) {
        enqueueInput(x.id, { kind: 'releaseKeys' }, { allowUncaptured: true })
        addAudit('person', 'Operator', x.name, 'Released held USB HID keys')
        notify('Released held keys on ' + x.name)
        break
      }
      if (!x.isLive) {
        addAudit('person', 'Operator', x.name, 'Released held USB HID keys')
        notify('Released held keys on ' + x.name)
        break
      }
      if (pendingOps.peek()[id + ':releaseKeys']) return
      markOpPending(id, 'releaseKeys')
      notify('Releasing held USB HID keys on ' + x.name + '…')
      addAudit('person', 'Operator', x.name, 'Released held USB HID keys')
      sendLiveReleaseKeys(id)
      break
    }
    case 'remoteClick': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':click']) return
      markOpPending(x.id, 'click', 10000)
      sendLiveRemoteClick(x.id, value.x, value.y, value.right, value.double)
      break
    }
    case 'runUsbShell': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':guestTerminal']) return
      markOpPending(x.id, 'guestTerminal', 14000)
      runLiveGuestTerminal(x.id, value.cmd)
      break
    }
    case 'pullHostClip': {
      const x = rows.value.find(item => item.id === id)
      if (!x || pendingOps.peek()[x.id + ':pullClip']) return
      markOpPending(x.id, 'pullClip', 10000)
      pullLiveGuestClipboard(x.id)
      break
    }
    case 'pushHostClip': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':pushClip']) return
      markOpPending(x.id, 'pushClip', 10000)
      pushLiveGuestClipboard(x.id, value.text)
      break
    }
    case 'sendWol': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x || pendingOps.peek()[x.id + ':wol']) return
      markOpPending(x.id, 'wol')
      notify('Sending Wake-on-LAN packet via ' + x.name + '…')
      addAudit('person', 'Operator', x.name, 'Sent Wake-on-LAN packet to ' + value.mac)
      sendLiveWOL(x.id, value.mac, value.broadcast || '')
      break
    }
    case 'toggleMedia': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x) return
      if (x.isLive) {
        if (pendingOps.peek()[x.id + ':media']) return
        const willMount = !value.mounted
        const nextMedia = (x.media || []).map(m => ({ ...m, mounted: m.filename === value.filename ? willMount : false }))
        patch(x.id, { media: nextMedia })
        markOpPending(x.id, 'media')
        addAudit('person', 'Operator', x.name, (willMount ? 'Mounting ' : 'Ejecting ') + value.filename)
        notify((willMount ? 'Mounting ' : 'Ejecting ') + value.filename + '…')
        sendLiveToggleMedia(x.id, value.filename, willMount)
        return
      }
      const target = (x.media || []).find(m => m.id === value.mediaId)
      if (!target) return
      const willMount = !target.mounted
      const nextMedia = (x.media || []).map(m => ({ ...m, mounted: m.id === value.mediaId ? willMount : false }))
      patch(x.id, { media: nextMedia })
      addAudit('person', 'Operator', x.name, (willMount ? 'Mounted ' : 'Ejected ') + target.filename)
      notify((willMount ? 'Mounted ' : 'Ejected ') + target.filename + ' on ' + x.name)
      break
    }
    case 'typeHid': {
      if (!d || d.id !== value.id) return
      const { text } = value
      const count = [...text].length
      if (hasSimulatedTransport()) {
        enqueueInput(d.id, { kind: 'text', text }, { allowUncaptured: true })
        addAudit('person', 'Operator', d.name, 'Typed ' + count + ' chars via USB HID')
        break
      }
      if (d.isLive) {
        if (pendingOps.peek()[d.id + ':typeHid']) return
        const estTimeout = Math.max(22000, Math.min(118000, count * 65 + 8000))
        markOpPending(d.id, 'typeHid', estTimeout)
        addAudit('person', 'Operator', d.name, 'Requested USB HID typing (' + count + ' characters)')
        notify('Typing ' + count + ' characters on ' + d.name + '…')
        sendLiveTypeHid(d.id, text)
        return
      }
      addAudit('person', 'Operator', d.name, 'Typed ' + count + ' chars via USB HID')
      notify('Simulated typing ' + count + ' characters to ' + d.name + ' via USB HID')
      break
    }
    case 'actorFilter':
      actorFilter.value = value
      break
    case 'killSwitch': {
      if (isLiveRoute.value) {
        notify('API tokens cannot pause other tokens — open Web UI > Settings > Agents and API')
        return
      }
      const next = !globalPaused.value
      globalPaused.value = next
      demoSource.value = demoSource.value.map(x => (x.agent && !x.expired ? { ...x, paused: next } : x))
      addAudit('person', 'Operator', 'All devices', next ? 'Activated global MCP pause' : 'Released global MCP pause')
      notify(next ? 'All MCP sessions paused' : 'MCP sessions resumed')
      requestAnimationFrame(() => numberMotion(document.querySelector('.agent-count')))
      break
    }
    case 'resolveApproval': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x) return
      patch(x.id, { pendingApproval: null, taken: !value.approve, fault: x.fault === 'Busy' ? null : x.fault })
      addAudit('person', 'Operator', x.name, (value.approve ? 'Approved ' : 'Denied ') + 'elevated HID request from ' + x.agent)
      notify(x.name + ' · ' + (value.approve ? 'Approved once' : 'Denied; input paused'))
      break
    }
    case 'pause':
    case 'take': {
      const x = rows.value.find(item => item.id === id)
      patch(id, action === 'pause' ? { paused: !x.paused } : { taken: !x.taken })
      addAudit('person', 'Operator', x.name, action === 'pause' ? (x.paused ? 'Resumed MCP' : 'Paused MCP') : (x.taken ? 'Returned input to agent' : 'Took manual HID control'))
      notify(x.name + ' · ' + (action === 'pause' ? (x.paused ? 'MCP resumed' : 'MCP paused') : (x.taken ? 'Agent input restored' : 'Agent input paused')))
      requestAnimationFrame(() => numberMotion(document.querySelector('.agent-count')))
      break
    }
    case 'setOsDisplay': {
      const target = rows.value.find(x => x.id === value.id)
      if (!target || pendingOps.peek()[target.id + ':osDisplay']) return
      markOpPending(target.id, 'osDisplay')
      const dispLabel = value.displayId ? 'Display ' + value.displayId : 'Automatic'
      notify(value.enabled === false ? 'Switching ' + target.name + ' to physical HDMI…' : 'Switching ' + target.name + ' to OS Services ' + dispLabel + '…')
      addAudit('person', 'Operator', target.name, value.enabled === false ? 'Disabled OS Services video' : 'Set OS Services capture_display=' + (value.displayId || 'auto'))
      setLiveOsDisplay(value.id, value.displayId, value.enabled !== false)
      break
    }
    case 'saveLive': {
      if (pendingOps.peek()[value.id + ':saveSettings']) return
      markOpPending(value.id, 'saveSettings', 35000)
      saveLiveDeviceSettings(value)
      addAudit('person', 'Operator', value.name || d?.name || 'KVM', value.token ? 'Saved API token & updated settings' : 'Updated live device settings')
      notify('Saving settings for ' + (value.name || d?.name) + '…')
      break
    }
    case 'clearLiveToken': {
      markOpPending(value, 'clearToken')
      clearLiveDeviceToken(value)
      addAudit('person', 'Operator', d?.name || value, 'Removed API token from Local Vault')
      break
    }
    case 'createLive': {
      if (pendingOps.peek()['__manual__:addManual']) return
      markOpPending('__manual__', 'addManual', 35000)
      addManualLiveDevice(value)
      addAudit('person', 'Operator', value.name, 'Added KVM endpoint (' + value.host + ')')
      notify('Validating and connecting to ' + value.name + '…')
      break
    }
    case 'removeLiveManual': {
      if (pendingOps.peek()[value + ':removeManual']) return
      markOpPending(value, 'removeManual', 10000)
      removeManualLiveDevice(value)
      addAudit('person', 'Operator', d?.name || value, 'Removed manual KVM endpoint')
      break
    }
    case 'save':
      patch(d.id, value)
      panel.value = ''
      addAudit('person', 'Operator', d.name, 'Updated device settings (' + value.quality + ', ' + value.layout + ')')
      notify('Demo settings saved for ' + d.name)
      break
    case 'claimDiscovered': {
      const n = rows.value.length + 1
      const x = device('disc-' + n, value.name, value.screen, value.ipSuffix || (100 + n), 0, { model: value.model })
      discoveredList.value = discoveredList.value.filter(item => item.id !== value.id)
      demoSource.value = [x, ...demoSource.value]
      addAudit('person', 'Operator', x.name, 'Paired via Bonjour (' + value.bonjour + ')')
      change({ node: 'devices', id: x.id })
      requestAnimationFrame(focusSelected)
      notify('Paired ' + value.name)
      break
    }
    case 'create': {
      const n = rows.value.length + 1
      const x = device('demo-' + n, value.name, value.screen, 100 + n, 0, { model: value.model })
      demoSource.value = [x, ...demoSource.value]
      addAudit('person', 'Operator', x.name, 'Added simulated Tailscale KVM')
      change({ node: 'devices', id: x.id })
      requestAnimationFrame(focusSelected)
      notify('Added ' + value.name)
      break
    }
    case 'reset':
      clearTimeout(refreshTimer)
      clearTimeout(liveRefreshSafetyTimer)
      loading.value = false
      globalPaused.value = false
      if (sets[route.value.data]) {
        demoSource.value = cloneDevices(route.value.data)
        demoAuditLog.value = [...(sets[route.value.data].audit || [])]
        discoveredList.value = [...(sets[route.value.data].discovered || [])]
      }
      change({ node: 'devices', id: '' })
      break
    case 'send': {
      if (!d || d.id !== value.id) return
      const { label, keys: wire } = value
      if (hasSimulatedTransport()) {
        enqueueInput(d.id, { kind: 'key', label, keys: wire }, { allowUncaptured: true })
        addAudit('person', 'Operator', d.name, 'Sent USB HID shortcut: ' + label)
        break
      }
      if (d.isLive) {
        if (pendingOps.peek()[d.id + ':shortcut']) return
        markOpPending(d.id, 'shortcut')
        addAudit('person', 'Operator', d.name, 'Requested USB HID shortcut: ' + label)
        notify('Sending ' + label + ' to ' + d.name + '…')
        sendLiveShortcut(d.id, label, wire)
        break
      }
      if (label === 'Lock screen') patch(d.id, { locked: true, age: 0 })
      addAudit('person', 'Operator', d.name, 'Sent shortcut: ' + label)
      notify('Simulated ' + label + ' on ' + d.name)
      break
    }
    case 'unlock':
      patch(d.id, { locked: false, age: 0 })
      notify('Desktop restored')
      break
    case 'next':
      step(1)
      break
    case 'prefs':
      if (hasNativeHost()) {
        openNativeSettings()
        return
      }
      releaseCapture('dialog')
      regionZoomState.value = null
      notify('')
      panel.value = 'prefs'
      break
    case 'prev':
      step(-1)
      break
    default: {
      const canKeys = d?.isLive
        ? online(d) && d.tokenConfigured && !isAuthFault(d) && (canControlLive(d) || d.guestClipboardReady)
        : (available(d) || d?.fault === 'No HDMI') && !controlled(d)
      if ((action === 'keys' && !canKeys) || (action === 'ssh' && !d?.ssh && !d?.guestTerminalReady)) return
      releaseCapture('dialog')
      if (id && id !== d?.id) {
        guestTermState.value = { ran: false, ok: true, output: '' }
        nav({ id })
      }
      regionZoomState.value = null
      notify('')
      panel.value = action
    }
  }
}

function focusSelected() {
  const el = document.querySelector('[data-unit][aria-pressed="true"]') || document.querySelector('.popover button')
  el?.focus({ preventScroll: true })
  el?.scrollIntoView({ block: 'nearest' })
}

window.setScenario = data => change({ data, node: route.value.detached === '1' ? 'console' : 'devices' })
window.jumpTo = node => change({ node })
window.selectDevice = id => nav({ id })
window.openPreferences = () => go('prefs')
window.setAppearance = theme => nav({ theme })
window.setDeviceView = v => nav({ v: v === 'b' ? 'b' : 'a' })
window.setPrivacyBlur = enabled => { privacyBlur.value = !!enabled }
window.resetDemoFleet = () => go('reset')
window.triggerGlobalPause = () => go('killSwitch')

document.addEventListener('keydown', e => {
  if (isLocalReleaseChord(e)) {
    if (capturedDeviceId.peek()) {
      e.preventDefault()
      e.stopPropagation()
      releaseCapture('chord')
      document.querySelector('.op-control-btn')?.focus({ preventScroll: true })
    }
    return
  }
  if ((e.metaKey || e.ctrlKey) && e.shiftKey && e.key === '.') {
    e.preventDefault()
    go('killSwitch')
    return
  }
  if (panel.value || e.defaultPrevented || e.isComposing) return
  if (isActivelyCapturing(operatingTarget.peek()?.id)) return
  if (e.target.closest?.('[role="application"]')) return
  const { node } = route.value
  const d = (node === 'console' || route.value.detached === '1') ? operatingTarget.value : selected.value
  const typing = e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA'
  if (e.key === 'Escape' && (open.value || hasNativeHost() || hasWebBackend())) {
    if (query.value) {
      go('query', '')
      return
    }
    if (typing) {
      focusSelected()
      return
    }
    if (node === 'settings' && !route.value.detached) {
      change({ node: settingsReturnNode.value || 'devices' })
      queueMicrotask(focusSelected)
      return
    }
    if (node !== 'devices' && !route.value.detached) {
      change({ node: 'devices' })
      queueMicrotask(focusSelected)
      return
    }
    go('menu')
    return
  }
  if (!open.value) return
  if (e.metaKey || e.ctrlKey) {
    if (e.key === ',') {
      e.preventDefault()
      go('prefs')
    }
    if (e.key === 'f' && d && !route.value.detached) {
      e.preventDefault()
      change({ node: 'devices', v: 'b' })
      requestAnimationFrame(() => document.querySelector('#search')?.focus())
    }
    return
  }
  if (e.altKey) return
  if (e.key.startsWith('Arrow') && !route.value.detached && !['agents', 'settings', 'console'].includes(node) && (!typing || ['ArrowUp', 'ArrowDown'].includes(e.key))) {
    e.preventDefault()
    const grid = document.querySelector('.grid.pairs')
    const stride = grid ? getComputedStyle(grid).gridTemplateColumns.split(' ').length : 1
    step({ ArrowLeft: -1, ArrowRight: 1, ArrowUp: -stride, ArrowDown: stride }[e.key], !typing)
    return
  }
  if (node === 'devices' && matches(query.value).length && (typing || e.target.matches('[data-unit],body,#root')) && e.key === 'Enter') {
    const focusedId = e.target?.getAttribute?.('data-unit')
    const targetDev = (focusedId && rows.value.find(x => x.id === focusedId)) || d
    if (!targetDev) return
    e.preventDefault()
    if (focusedId && focusedId !== d?.id) nav({ id: focusedId })
    if (targetDev.isLive && (!targetDev.tokenConfigured || isAuthFault(targetDev))) go('settings', targetDev.id)
    else go(online(targetDev) && (targetDev.isLive ? !targetDev.isCheckingInitial : available(targetDev)) ? 'console' : 'info', targetDev.id)
    return
  }
  if (typing || e.target.tagName === 'SELECT') return
  if (e.key === ' ' && node === 'devices' && e.target.matches('[data-unit],body,#root')) {
    const focusedId = e.target?.getAttribute?.('data-unit')
    const targetDev = (focusedId && rows.value.find(x => x.id === focusedId)) || d
    if (!targetDev) return
    e.preventDefault()
    if (focusedId && focusedId !== d?.id) nav({ id: focusedId })
    go('console', targetDev.id)
    return
  }
  if (e.key === 'b') {
    go('toggleBlur')
    return
  }
  if (d && node !== 'agents' && e.key === 'l') {
    go('togglePoll')
    return
  }
  if (e.key === 'm' && !route.value.detached) {
    go(node === 'agents' ? 'devices' : 'agents')
    return
  }
  if (!hasNativeHost() && !route.value.detached && e.key === 'w') {
    go('toggleLayout')
    return
  }
  if (d && !['agents', 'settings'].includes(node) && matches(query.value).length) {
    const command = { s: 'ssh', k: 'keys', r: 'refresh', d: 'settings', v: 'lcd' }[e.key]
    if (command) go(command)
  }
})

function MenuBar({ alert }) {
  return html`<header class="mac">
    <div class="finder" aria-hidden="true"><span class="apple"></span><strong>Finder</strong><span>File</span><span>Edit</span><span>View</span><span>Go</span><span>Window</span><span>Help</span></div>
    <div class="spacer"></div>
    <div class="tray" aria-hidden="true">${icon('tails', 19)}</div>
    <button id="menu" title="JetKVM Command Center" aria-label="JetKVM Command Center" aria-expanded=${open.value}
      onContextMenu=${e => { e.preventDefault(); open.value = true; go('prefs') }} onClick=${() => go('menu')}>
      ${icon('kvm', 21)}${alert && html`<small>!</small>`}
    </button>
    <div class="extras" aria-hidden="true">${icon('battery', 23)}${icon('wifi', 18)}${icon('search', 17)}${icon('control', 18)}
      <span class="date">Wed Dec 16</span><span>9:41 AM</span>
    </div>
  </header>`
}

async function invokeDeviceRpc(d, method, params, label, refreshCategory) {
  if (!d) return null
  if (d.isLive) {
    if (label) addAudit('person', 'Operator', d.name, label)
    if (hasNativeHost()) {
      return new Promise(resolve => {
        const reqId = 'rpc-' + (++rpcReqSeq)
        pendingRpcResolvers.set(reqId, resolve)
        callLiveDeviceRpc(d.id, method, params, label, refreshCategory, reqId)
        setTimeout(() => {
          if (pendingRpcResolvers.get(reqId) === resolve) {
            pendingRpcResolvers.delete(reqId)
            resolve(null)
          }
        }, 12000)
      })
    }
    const resp = await callLiveDeviceRpc(d.id, method, params, label, refreshCategory)
    return resp?.rpcResult || null
  }
  const sim = applySimulatedRpc(d, method, params || {}, patch)
  if (label) {
    addAudit('person', 'Operator', d.name, label)
    notify(d.name + ' · ' + label)
  }
  if (refreshCategory) {
    deviceSettingsState.value = { ...getSimulatedCategory(d, refreshCategory), stamp: Date.now() }
  }
  return { id: d.id, method, ok: sim.ok, result: sim.result }
}

function invokeDeviceLocalAuth(d, op, fields) {
  if (!d) return
  if (d.isLive) {
    addAudit('person', 'Operator', d.name, 'Updated local device authentication (' + op + ')')
    manageLiveLocalAuth(d.id, op, fields)
    return
  }
  const sim = applySimulatedLocalAuth(d, op, fields)
  const prev = deviceSettingsState.peek()
  if (prev && prev.id === d.id) {
    deviceSettingsState.value = {
      ...prev,
      values: { ...(prev.values || {}), localAuth: sim.state },
      stamp: Date.now()
    }
  }
  if (sim.message) {
    addAudit('person', 'Operator', d.name, sim.message)
    notify(d.name + ' · ' + sim.message)
  }
}

function saveDeviceProfile(d, profile) {
  if (!d) return
  if (d.isLive) {
    saveLiveDeviceSettings(profile)
    addAudit('person', 'Operator', profile.name || d.name, profile.token ? 'Saved API token & updated profile' : 'Updated device profile')
    notify('Saving profile for ' + (profile.name || d.name) + '…')
    setTimeout(() => loadLiveDeviceCategory(d.id, route.value.tab || 'general'), 600)
    return
  }
  patch(d.id, {
    name: profile.name || d.name,
    screen: profile.screen || d.screen,
    model: profile.model || d.model,
    ssh: profile.ssh
  })
  addAudit('person', 'Operator', profile.name || d.name, 'Updated simulated device profile')
  notify('Saved profile for ' + (profile.name || d.name))
}

function Empty({ isLiveMode, tailscaleError }) {
  return html`<div class="empty">
    <span data-point="snapshot">${icon(tailscaleError ? 'warn' : 'monitor', 46)}<span class="sr">Add a KVM for a snapshot</span></span>
    <h2 data-point="target">${isLiveMode ? (tailscaleError ? 'Start Tailscale to find your KVMs' : 'Ready to discover your JetKVMs') : 'No KVMs in this view'}</h2>
    <p data-point="access">${isLiveMode
      ? (tailscaleError
          ? tailscaleError + ' Open Tailscale on this Mac and scan again, or try the interactive demo.'
          : 'JetKVM Minis on your Tailscale network appear here automatically. Scan again, add one by address, or explore the interactive demo.')
      : 'Add a sample KVM or switch to the full interactive demo fleet.'}</p>
    <div class="row empty-actions" style="justify-content:center;gap:8px;flex-wrap:wrap">
      ${isLiveMode
        ? html`
            <button class="primary" onClick=${() => go('refresh')}>${icon('refresh', 15)} Scan Tailscale</button>
            <button class="control" onClick=${() => go('add')}>${icon('plus', 15)} Add by address</button>
            <button class="control demo-fallback-btn" onClick=${() => go('scenario', 'ideal')}>Try demo</button>
          `
        : html`
            <button class="primary" onClick=${() => go('scenario', 'ideal')}>Try interactive demo</button>
            <button class="control" onClick=${() => go('add')}>${icon('plus', 15)} Add demo KVM</button>
          `}
    </div>
  </div>`
}

function App() {
  const { v, node, theme, data, detached, layout, tab } = route.value
  const isDetached = detached === '1'
  const nativeHost = hasNativeHost()
  const webHost = hasWebBackend()
  const liveMode = data === 'live'
  const isOperating = (node === 'console' || isDetached) && (rows.value.length > 0 || isDetached || !!route.value.id)
  const opDev = operatingTarget.value
  const d = isOperating ? opDev : selected.value
  const list = rows.value

  useLayoutEffect(() => {
    if (opDev) {
      lastKnownHostMeta.value = { id: opDev.id, name: opDev.name, host: opDev.host, model: opDev.model }
    } else if (isOperating && capturedDeviceId.peek()) {
      releaseCapture('device-disappeared')
    }
  }, [opDev?.id, opDev?.name, isOperating])
  const active = liveMode
    ? list.reduce((n, x) => n + (x.liveAgents?.length || 0), 0)
    : list.filter(connected).length
  const activeViewers = list.reduce((n, x) => n + personViewers(x), 0)
  const home = node === 'devices' && !isDetached
  const down = list.filter(x => !online(x)).length
  const realFaults = list.filter(x => x.fault && x.fault !== 'Needs token').length
  const tsErr = liveTailscaleError.value
  const faultCount = liveMode ? realFaults + (tsErr && !list.length ? 1 : 0) : list.filter(x => x.fault).length
  const badge = deriveFleetBadge({
    total: list.length,
    online: list.length - down,
    faults: faultCount,
    activeViewers,
    activeMCP: active
  })
  const badgeAlert = badge.isAlert
  const title = isDetached
    ? (d ? d.name + ' · KVM Console' : 'KVM Console')
    : home
    ? 'JetKVM Command Center'
    : node === 'settings'
    ? (d ? d.name + ' · Settings' : 'Device settings')
    : node === 'agents'
    ? (liveMode ? 'API & MCP access' : 'MCP activity')
    : 'KVM console'
  const isCompactLayout = layout === 'compact'
  const isOpen = webHost || nativeHost ? true : open.value
  const blurOn = privacyBlur.value
  const ops = pendingOps.value
  const errs = opErrors.value
  const mountedOnce = useRef(false)

  useLayoutEffect(() => {
    if (node !== 'settings' || !d) return
    const activeTab = tab || 'general'
    if (d.isLive) {
      deviceSettingsBusy.value = true
      loadLiveDeviceCategory(d.id, activeTab)
    } else {
      deviceSettingsBusy.value = false
      deviceSettingsState.value = { ...getSimulatedCategory(d, activeTab), stamp: Date.now() }
    }
  }, [node, d?.id, d?.isLive, d?.tokenConfigured, d?.tokenRole, tab, data])

  useLayoutEffect(() => {
    document.documentElement.dataset.theme = theme
    document.documentElement.dataset.shell = webHost ? 'web' : 'native'
    document.documentElement.dataset.layout = isDetached ? 'detached' : (webHost ? (layout || 'wide') : 'compact')
    if (webHost) {
      document.title = isDetached && d
        ? d.name + ' · JetKVM Console'
        : badge.isAlert
        ? '(' + badge.text + ') JetKVM Command Center'
        : list.length
        ? 'JetKVM Command Center · ' + (list.length - down) + ' online'
        : 'JetKVM Command Center'
    }
    if (!isDetached) {
      syncMenuBarState({
        total: list.length,
        online: list.length - down,
        faults: faultCount,
        activeViewers,
        activeMCP: active,
        scenario: data,
        deviceView: v,
        privacyBlur: blurOn
      })
    }
  }, [theme, layout, webHost, list.length, down, faultCount, activeViewers, active, data, v, blurOn, isDetached, badge.isAlert, badge.text, d?.name])

  useLayoutEffect(() => {
    if (webHost) {
      setWebLiveActive(liveMode)
    }
  }, [liveMode, webHost])

  useLayoutEffect(() => {
    if (!isOpen) return
    document.querySelector('.scroll')?.scrollTo(0, 0)
    if (document.documentElement.dataset.shell === 'web') window.scrollTo(0, 0)
    document.querySelector('[aria-pressed=true][data-unit]')?.scrollIntoView({ block: 'nearest' })
    if (mountedOnce.current && document.activeElement === document.body && node !== 'devices' && !isDetached) {
      document.querySelector('.back')?.focus({ preventScroll: true })
    }
    mountedOnce.current = true
  }, [v, node, data, isOpen, isDetached])

  useLayoutEffect(() => wake(!!isOpen && !!d && node !== 'agents'), [isOpen, !!d, node])
  useLayoutEffect(() => afterRoute(d?.id, node), [d?.id, v, node, data, isOpen, layout])

  useLayoutEffect(() => {
    if (!nativeHost || isDetached) return
    const compactGrid = home && v === 'a' && !panel.value && list.length >= 1 && list.length <= 2
    if (!compactGrid) {
      syncPopoverHeight(478)
      return
    }
    const compute = () => {
      const titleEl = document.querySelector('.popover > .titlebar')
      const bodyEl = document.querySelector('.popover > .body')
      const footEl = document.querySelector('.popover > footer')
      if (!titleEl || !bodyEl || !footEl) return
      const bodyIntrinsic = [...bodyEl.children].reduce((sum, el) => sum + el.offsetHeight, 0)
      const desired = Math.min(478, Math.max(250, Math.ceil(titleEl.offsetHeight + bodyIntrinsic + footEl.offsetHeight)))
      syncPopoverHeight(desired)
    }
    compute()
    const bodyEl = document.querySelector('.popover > .body')
    if (!bodyEl || typeof ResizeObserver === 'undefined') return
    const ro = new ResizeObserver(compute)
    for (const child of bodyEl.children) ro.observe(child)
    return () => ro.disconnect()
  }, [nativeHost, isDetached, home, v, node, list.length, panel.value, d?.id])

  const netSub = isDetached && d
    ? d.ip + ' · ' + (online(d) ? (d.relay ? 'Relay' : 'Direct') + (d.latency != null ? ' · ' + d.latency + ' ms' : '') : 'Offline')
    : list.length
    ? list.length - down + ' online' + (down ? ' · ' + down + ' offline' : '')
    : liveMode
    ? (tsErr ? 'Daemon error' : 'Scanning…')
    : 'No devices'

  return html`<div class=${'desktop' + (isDetached ? ' detached-root' : '') + (webHost ? ' web-root' : '')} onPointerDown=${e => { if (isOpen && e.target === e.currentTarget && !nativeHost && !webHost) go('menu') }}>
    ${!isDetached && !webHost && html`<${MenuBar} alert=${badgeAlert} />`}
    ${isOpen && html`<main aria-label="JetKVM Command Center" class=${'popover material ' + (v === 'b' && home ? 'compact ' : '') + (isDetached ? 'detached-popover ' : '') + (isOperating ? 'operating-popover ' : '') + (webHost && !isDetached && !isCompactLayout ? 'wide-popover ' : '') + (blurOn ? 'privacy-blur' : '')}>
      ${!isOperating && html`<div class="titlebar">
        ${!home && !isDetached && html`<button class="icon back"
          title=${node === 'settings' && settingsReturnNode.value === 'console' ? 'Back to KVM console' : 'Back to devices'}
          aria-label=${node === 'settings' && settingsReturnNode.value === 'console' ? 'Back to KVM console' : 'Back to devices'}
          onClick=${() => {
            const dest = node === 'settings' ? (settingsReturnNode.value || 'devices') : 'devices'
            go(dest)
            queueMicrotask(focusSelected)
          }}>${icon('left')}</button>`}
        <div class="title">
          <div class="title-line row">
            <h1>${title}</h1>
            ${webHost && !isDetached && (badge.isAlert || badge.isViewing || badge.isMCP) && html`
              <button class=${'status-pill' + (badge.isAlert ? ' alert' : '')} title=${badge.label}
                onClick=${() => go(badge.isAlert ? 'jumpAlert' : 'agents')}>
                ${icon(badge.isAlert ? 'warn' : badge.isMCP && !activeViewers ? 'mcp' : 'eye', 13)} ${badge.text}
              </button>
            `}
          </div>
          <button data-point="online" class="network" onClick=${() => go('network')}>
            ${icon('tails', 16)}<span>Tailscale</span><span>·</span><span class="net-sub">${netSub}</span>${!nativeHost && !liveMode ? html`<span>·</span><span class="net-demo">Demo</span>` : ''} ${icon('right', 11)}
          </button>
        </div>
        <div class="spacer"></div>
        ${home && html`<div class="segment" role="group" aria-label="Device view">
          ${['a', 'b'].map((id, i) => html`<button key=${id} aria-label=${i ? 'Quick Switch' : 'Snapshot Grid'} title=${i ? 'Quick Switch' : 'Snapshot Grid'} aria-pressed=${v === id} onClick=${() => change({ v: id })}>${icon(i ? 'list' : 'grid', 16)}</button>`)}
        </div>`}
        ${webHost && !isDetached && html`<button class="icon layout-btn" data-action="toggle-layout"
          aria-label=${isCompactLayout ? 'Switch to expanded multiviewer' : 'Switch to compact menubar twin'}
          title=${isCompactLayout ? 'Switch to expanded multiviewer (W)' : 'Switch to compact 620 px menubar twin (W)'}
          aria-pressed=${isCompactLayout} onClick=${() => go('toggleLayout')}>${icon(isCompactLayout ? 'wide' : 'compact', 16)}</button>`}
        ${isDetached && d && html`<${Playback} />`}
        ${!['agents', 'settings'].includes(node) && list.length > 0 && html`
          <button class=${'icon refresh ' + (blurOn ? 'active-pill' : '')} aria-pressed=${blurOn} aria-label="Toggle screen privacy blur" title="Privacy blur host screens (B)" onClick=${() => go('toggleBlur')}>
            ${icon(blurOn ? 'eyeOff' : 'eye', 16)}
          </button>
        `}
        ${!['agents', 'settings'].includes(node) && html`<button class=${'icon refresh ' + (loading.value ? 'busy' : '')} aria-label="Refresh snapshots" title="Refresh snapshots (R)" disabled=${loading.value || (!d && !liveMode)} onClick=${() => go(isDetached ? 'refreshOne' : 'refresh')}>${icon('refresh', 17)}</button>`}
        ${node === 'settings' && d && html`<button class=${'icon refresh ' + (deviceSettingsBusy.value ? 'busy' : '')} aria-label="Reload device settings" title="Reload device settings" onClick=${() => {
          const activeTab = tab || 'general'
          if (d.isLive) { deviceSettingsBusy.value = true; loadLiveDeviceCategory(d.id, activeTab) }
          else { deviceSettingsState.value = { ...getSimulatedCategory(d, activeTab), stamp: Date.now() }; notify('Reloaded settings') }
        }}>${icon('refresh', 17)}</button>`}
      </div>`}
      <div class=${'body' + (isOperating ? ' operating-body' : '')} data-count=${list.length}>
        ${!list.length && !isOperating
          ? html`<${Empty} isLiveMode=${liveMode} tailscaleError=${tsErr} />`
          : home
          ? (v === 'a' ? a : b).render(node, { d, rows: list, query: query.value, pendingOps: ops, opErrors: errs }, go)
          : isOperating
          ? html`<${Console}
              d=${opDev}
              missingHost=${lastKnownHostMeta.value}
              detached=${isDetached}
              privacyBlur=${blurOn}
              loading=${loading.value}
              notice=${notice.value}
              regionZoom=${regionZoomState.value}
              pendingOps=${ops}
              opErrors=${errs}
              go=${go}
            />`
          : node === 'settings' && d
          ? html`<${DeviceSettings}
              d=${d}
              rows=${list}
              tab=${tab || 'general'}
              settingsData=${deviceSettingsState.value?.id === d.id ? deviceSettingsState.value : (!d.isLive ? getSimulatedCategory(d, tab || 'general') : null)}
              settingsBusy=${deviceSettingsBusy.value}
              tokenStoreName=${tokenStoreName.value}
              onSelectTab=${nextTab => nav({ tab: nextTab })}
              onSelectDevice=${nextId => nav({ id: nextId })}
              onCallRpc=${(method, params, label, refreshCat) => invokeDeviceRpc(d, method, params, label, refreshCat)}
              onLocalAuth=${(op, fields) => invokeDeviceLocalAuth(d, op, fields)}
              onSaveProfile=${profile => saveDeviceProfile(d, profile)}
              onClearToken=${id => go('clearLiveToken', id)}
              go=${go}
            />`
          : html`<${Agents} rows=${list} audit=${activeAudit.value} actorFilter=${actorFilter.value} globalPaused=${globalPaused.value} isLiveMode=${liveMode} go=${go} />`}
      </div>
      ${!isDetached && !isOperating && html`<footer>
        ${node === 'agents'
          ? html`<button class="foot-link" data-point=${list.length ? null : 'mcp'} onClick=${() => go('devices')}>${icon('grid', 16)} Devices</button>`
          : html`<button class="foot-link" data-point="mcp" onClick=${() => go('agents')} title="MCP & API access (M)">
              ${icon('mcp', 18)}${liveMode ? 'API & MCP' : 'MCP activity'}
              ${active > 0 && activeViewers > 0 && html`<span class="active">${activeViewers} viewing · ${active} MCP</span>`}
              ${active > 0 && activeViewers === 0 && html`<span class="active">${active} active</span>`}
              ${active === 0 && activeViewers > 0 && html`<span class="active">${activeViewers} viewing</span>`}
              ${liveMode && active === 0 && activeViewers === 0 && list.length > 0 && (() => {
                const authedCount = list.filter(x => x.tokenConfigured && !isAuthFault(x) && x.tokenRole != null).length
                const lbl = authedCount === 0 ? 'Setup needed' : authedCount === list.length ? authedCount + ' ready' : authedCount + '/' + list.length + ' ready'
                return html`<span class="active">${lbl}</span>`
              })()}
              ${icon('right', 12)}
            </button>`}
        <div class="spacer"></div>
        ${d && node !== 'agents' ? html`<${Playback} />` : html`<span class="demo">${liveMode ? 'Live' : 'Demo'}</span>`}
        <button class="icon" aria-label="Add a KVM" title="Add a KVM" onClick=${() => go('add')}>${icon('plus', 17)}</button>
        <button class="icon" aria-label="Command Center settings" title=${'Command Center settings (' + modKeyLabel() + ',)'} onClick=${() => go('prefs')}>${icon('settings', 17)}</button>
      </footer>`}
      ${!isOperating && html`<div role="status" class="notice">${panel.value ? '' : notice.value}</div>`}
    </main>`}
    ${!isOpen && !nativeHost && !webHost && html`<button class="reopen material" onClick=${() => go('menu')}>${icon('kvm')} Open JetKVM ${icon('up', 14)}</button>`}
    ${panel.value && html`<${Sheet}
      key=${panel.value}
      d=${d}
      rows=${list}
      tailnetName=${liveTailnet.value}
      tailscaleError=${tsErr}
      isLiveMode=${liveMode}
      deskHubCards=${liveDeskHubCards.value}
      deskHubConnected=${liveDeskHubConnected.value}
      guestTermState=${guestTermState.value}
      regionZoomImage=${regionZoomImage.value}
      launchAtLogin=${launchAtLoginState.value}
      demoVisible=${demoVisibleState.value}
      privacyBlur=${blurOn}
      pendingOps=${ops}
      opErrors=${errs}
      discovered=${discoveredList.value}
      panel=${panel.value}
      go=${go}
      notice=${notice.value}
    />`}
  </div>`
}

render(html`<${App} />`, document.getElementById('root'))
