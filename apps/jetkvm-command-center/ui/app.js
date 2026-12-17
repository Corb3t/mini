import { render } from 'preact'
import { html } from 'htm/preact'
import { useLayoutEffect, useRef } from 'preact/hooks'
import { signal, computed, batch } from '@preact/signals'
import { route, nav } from './route.js'
import { icon } from './icons.js'
import ideal from './data/ideal.js'
import empty from './data/empty.js'
import edge from './data/edge.js'
import { device, online, available, connected, controlled, platform, isAuthFault, deriveFleetBadge } from './data/model.js'
import { Playback, flash, sample, wake, toggle } from './feeds.js'
import { lcdReady } from './displays.js'
import { endAll, afterRoute, refreshMotion, stampMotion, numberMotion, lcdPageMotion } from './motion.js'
import { hardware } from './hardware.js'
import { Console, Agents, Sheet } from './panels.js'
import { DeviceSettings } from './device_settings.js'
import { getSimulatedCategory, applySimulatedRpc, applySimulatedLocalAuth } from './data/settings_sim.js'
import {
  writeClipboard,
  syncMenuBarState,
  hasNativeHost,
  modKeyLabel,
  setWebLiveActive,
  requestLiveRefresh,
  cycleLiveLcd,
  saveLiveDeviceSettings,
  clearLiveDeviceToken,
  addManualLiveDevice,
  sendLiveShortcut,
  sendLiveTypeHid,
  sendLiveWake,
  sendLiveToggleMedia,
  setLiveOsDisplay,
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
const tokenStoreName = signal(hasNativeHost() ? 'Keychain' : 'Server Vault')
const liveAuditLog = signal([])
const guestTermOutput = signal('')
const regionZoomImage = signal('')
const pulledClipText = signal('')
const launchAtLoginState = signal(false)
const demoAuditLog = signal([...(sets[route.value.data]?.audit || [])])
const discoveredList = signal([...(sets[route.value.data]?.discovered || [])])
const actorFilter = signal('all')
const globalPaused = signal(false)
const deviceSettingsState = signal(null)
const deviceSettingsBusy = signal(false)
const settingsReturnNode = signal('devices')
let pendingRpcResolve = null

const isLiveRoute = computed(() => route.value.data === 'live')
const activeSource = computed(() => (isLiveRoute.value ? liveSource.value : demoSource.value))
const activeAudit = computed(() => (isLiveRoute.value ? liveAuditLog.value : demoAuditLog.value))

const rows = computed(() => activeSource.value.map(d => ({
  ...d,
  qualityLabel: d.resolutionLabel || (d.quality === '720p' ? '1280 × 720' : '1920 × 1080')
})))
const selected = computed(() => rows.value.find(x => x.id === route.value.id) || rows.value[0])
const panel = signal('')
const notice = signal('')
const query = signal('')
const loading = signal(false)
let toastTimer
let refreshTimer

setInterval(() => {
  if (!isLiveRoute.peek() || document.hidden) return
  const nowMs = Date.now()
  let changed = false
  const next = liveSource.peek().map(d => {
    if (d.capturedAtMs == null) return d
    const nextAge = Math.max(0, Math.round((nowMs - d.capturedAtMs) / 1000))
    if (nextAge !== d.age) {
      changed = true
      return { ...d, age: nextAge }
    }
    return d
  })
  if (changed) liveSource.value = next
}, 1000)

window.__receiveLiveFleet = payload => {
  if (!payload || !Array.isArray(payload.devices)) return
  batch(() => {
    if (payload.tailnet) liveTailnet.value = payload.tailnet
    if (payload.tokenStoreName) tokenStoreName.value = payload.tokenStoreName
    liveSource.value = payload.devices
    loading.value = false
  })
}

window.__receiveLiveNotice = text => {
  loading.value = false
  if (text) notify(String(text))
}

window.__receiveGuestTerminal = payload => {
  if (!payload) return
  guestTermOutput.value = String(payload.output || '')
}

window.__receiveRegionZoom = payload => {
  if (!payload) return
  if (payload.ok && payload.dataURL) {
    regionZoomImage.value = payload.dataURL
  }
}

window.__receivePulledClipboard = text => {
  pulledClipText.value = String(text || '')
}

window.__receiveLaunchAtLogin = flag => {
  launchAtLoginState.value = !!flag
}

window.__receiveDeviceSettings = payload => {
  if (!payload) return
  deviceSettingsState.value = { ...payload, stamp: Date.now() }
  deviceSettingsBusy.value = false
}

window.__receiveRpcResult = payload => {
  if (pendingRpcResolve) {
    const fn = pendingRpcResolve
    pendingRpcResolve = null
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
  const entry = { id: 'ev-' + Date.now() + '-' + Math.random().toString(16).slice(2, 6), actorKind, actor, hostName, detail, when: 'Just now' }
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
  batch(() => {
    if (parts.data && parts.data !== route.value.data) {
      clearTimeout(refreshTimer)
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
    notify('')
    nav(parts)
  })
}

function refresh(one) {
  if (loading.value || !rows.value.length) return
  const target = one ? selected.value?.id : null
  if (isLiveRoute.value) {
    const ids = rows.value.filter(d => (!target || d.id === target) && online(d)).map(d => d.id)
    loading.value = true
    refreshMotion(ids)
    notify('Polling live JetKVM state…')
    requestLiveRefresh(target || '')
    setTimeout(() => { loading.value = false }, 2200)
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
  const text = q.trim().toLowerCase()
  return rows.value.filter(x => [x.name, x.host, x.ip, x.lanIP, x.wifiSSID, x.macAddress, x.deviceID, x.ssh, platform(x), hardware(x), x.model].filter(Boolean).join(' ').toLowerCase().includes(text))
}

function step(offset, focus = false) {
  const list = route.value.node === 'devices' ? matches(query.value) : rows.value
  if (!list.length) return
  const pos = list.findIndex(x => x.id === selected.value.id)
  const d = list[(pos + offset + list.length) % list.length]
  nav({ id: d.id })
  const el = document.querySelector('[data-unit="' + d.id + '"]')
  if (focus) el?.focus({ preventScroll: true })
  el?.scrollIntoView({ block: 'nearest' })
}

function go(action, value) {
  const d = selected.value
  const id = typeof value === 'string' && rows.value.some(x => x.id === value) ? value : d?.id
  switch (action) {
    case 'dismiss':
      panel.value = ''
      notify('')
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
    case 'simInput':
      if (d) {
        addAudit('person', 'Operator', d.name, 'Interactive KVM: ' + value)
        notify(d.name + ' · ' + value)
      }
      break
    case 'select':
      nav({ id })
      break
    case 'query': {
      query.value = value
      const match = matches(value)
      if (match.length && !match.some(x => x.id === d.id)) nav({ id: match[0].id })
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
      const total = x.isLive ? 4 : 3
      const nextPage = ((x.lcdPage || 0) + 1) % total
      patch(id, { lcdPage: nextPage })
      if (x.isLive) cycleLiveLcd(id)
      requestAnimationFrame(() => lcdPageMotion(id))
      const pageNames = x.isLive
        ? ['Home screen', 'Status screen', 'About screen', 'Settings menu']
        : ['Network & ports', 'Video stream', 'Hardware & tailnet']
      notify(x.model + ' display · ' + pageNames[nextPage])
      break
    }
    case 'setLcdPage': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x) return
      patch(x.id, { lcdPage: value.page })
      requestAnimationFrame(() => lcdPageMotion(x.id))
      break
    }
    case 'wakeHost': {
      const x = rows.value.find(item => item.id === id)
      if (!x || x.waking) return
      if (x.isLive) {
        patch(id, { waking: true })
        notify('Sending live USB wakeHost pulse to ' + x.name + '…')
        addAudit('person', 'Operator', x.name, 'Sent live USB wakeHost RPC')
        sendLiveWake(id)
        setTimeout(() => patch(id, { waking: false }), 1600)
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
    case 'toggleMedia': {
      const x = rows.value.find(item => item.id === value.id)
      if (!x) return
      if (x.isLive) {
        const willMount = !value.mounted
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
      if (!d) return
      if (d.isLive) {
        addAudit('person', 'Operator', d.name, 'Typed ' + value.length + ' chars via live USB HID')
        notify('Sending ' + value.length + ' characters to ' + d.name + '…')
        sendLiveTypeHid(d.id, value)
        return
      }
      addAudit('person', 'Operator', d.name, 'Typed ' + value.length + ' chars via USB HID')
      notify('Typed ' + value.length + ' characters to ' + d.name + ' via USB HID')
      break
    }
    case 'actorFilter':
      actorFilter.value = value
      break
    case 'killSwitch': {
      if (isLiveRoute.value) return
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
      if (!target) return
      notify('Switching ' + target.name + ' to OS Services Display ' + value.displayId + '…')
      addAudit('person', 'Operator', target.name, 'Set OS Services capture_display=' + value.displayId)
      setLiveOsDisplay(value.id, value.displayId, value.enabled !== false)
      break
    }
    case 'saveLive': {
      panel.value = ''
      saveLiveDeviceSettings(value)
      addAudit('person', 'Operator', value.name || d?.name || 'KVM', value.token ? 'Saved API token to ' + tokenStoreName.value + ' & updated settings' : 'Updated live device settings')
      notify('Connecting to ' + (value.name || d?.name) + '…')
      break
    }
    case 'clearLiveToken': {
      clearLiveDeviceToken(value)
      addAudit('person', 'Operator', d?.name || value, 'Removed API token from ' + tokenStoreName.value)
      break
    }
    case 'createLive': {
      panel.value = ''
      addManualLiveDevice(value)
      addAudit('person', 'Operator', value.name, 'Added Tailscale KVM (' + value.host + ')')
      notify('Connecting to ' + value.name + '…')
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
      if (d?.isLive) {
        const label = typeof value === 'object' ? value.label : String(value)
        const wire = typeof value === 'object' ? value.keys : String(value)
        addAudit('person', 'Operator', d.name, 'Sent live USB HID shortcut: ' + label + ' (' + wire + ')')
        notify('Sending ' + label + ' to ' + d.name + '…')
        sendLiveShortcut(d.id, label, wire)
        break
      }
      const label = typeof value === 'object' ? value.label : value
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
    case 'prev':
      step(-1)
      break
    default: {
      const canKeys = d?.isLive
        ? online(d) && d.tokenConfigured && !isAuthFault(d) && (d.tokenRole !== 'View' || d.guestClipboardReady)
        : (available(d) || d?.fault === 'No HDMI') && !controlled(d)
      if ((action === 'keys' && !canKeys) || (action === 'ssh' && !d?.ssh && !d?.guestTerminalReady)) return
      if (id && id !== d?.id) nav({ id })
      regionZoomImage.value = ''
      pulledClipText.value = ''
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
window.triggerGlobalPause = () => go('killSwitch')

document.addEventListener('keydown', e => {
  if ((e.metaKey || e.ctrlKey) && e.shiftKey && e.key === '.') {
    e.preventDefault()
    go('killSwitch')
    return
  }
  if (panel.value || e.defaultPrevented || e.isComposing) return
  if (e.target.closest?.('[role="application"]')) return
  const { node } = route.value
  const d = selected.value
  const typing = e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA'
  if (e.key === 'Escape') {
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
    endAll()
    return
  }
  if (e.metaKey || e.ctrlKey) {
    if (e.key === ',') {
      e.preventDefault()
      go('prefs')
    }
    if (e.key === 'f' && d) {
      e.preventDefault()
      change({ node: 'devices', v: 'b' })
      requestAnimationFrame(() => document.querySelector('#search')?.focus())
    }
    return
  }
  if (e.altKey) return
  if (e.key.startsWith('Arrow') && !['agents', 'settings'].includes(node) && (!typing || ['ArrowUp', 'ArrowDown'].includes(e.key))) {
    e.preventDefault()
    const grid = document.querySelector('.grid.pairs')
    const stride = grid ? getComputedStyle(grid).gridTemplateColumns.split(' ').length : 1
    step({ ArrowLeft: -1, ArrowRight: 1, ArrowUp: -stride, ArrowDown: stride }[e.key], !typing)
    return
  }
  if (node === 'devices' && d && matches(query.value).length && (typing || e.target.matches('[data-unit],body,#root')) && e.key === 'Enter') {
    e.preventDefault()
    if (d.isLive && (!d.tokenConfigured || isAuthFault(d))) go('settings')
    else go(online(d) && (d.isLive || available(d)) ? 'console' : 'info')
    return
  }
  if (typing || e.target.tagName === 'SELECT') return
  if (e.key === ' ' && d && e.target.matches('[data-unit],body,#root')) {
    e.preventDefault()
    go('preview')
    return
  }
  if (d && node !== 'agents' && e.key === 'l') {
    toggle()
    return
  }
  if (e.key === 'm') {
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

async function invokeDeviceRpc(d, method, params, label, refreshCategory) {
  if (!d) return null
  if (d.isLive) {
    if (label) addAudit('person', 'Operator', d.name, label)
    if (hasNativeHost()) {
      return new Promise(resolve => {
        pendingRpcResolve = resolve
        callLiveDeviceRpc(d.id, method, params, label, refreshCategory)
        setTimeout(() => {
          if (pendingRpcResolve === resolve) {
            pendingRpcResolve = null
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

function Empty({ isLiveMode }) {
  return html`<div class="empty">
    <span data-point="snapshot">${icon('monitor', 46)}<span class="sr">Add a KVM for a snapshot</span></span>
    <h2 data-point="target">${isLiveMode ? 'Discovering Tailscale KVMs…' : 'No KVMs yet'}</h2>
    <p data-point="access">${isLiveMode ? 'Checking your Tailscale network for active JetKVM devices, or add one manually.' : 'Add a sample device to preview its screen and try its controls.'}</p>
    <button class="primary" onClick=${() => go('add')}>${icon('plus')} ${isLiveMode ? 'Add Tailscale KVM' : 'Add demo KVM'}</button>
  </div>`
}

function App() {
  const { v, node, theme, data, detached, layout, tab } = route.value
  const isDetached = detached === '1'
  const nativeHost = hasNativeHost()
  const liveMode = data === 'live'
  const d = selected.value
  const list = rows.value
  const active = liveMode ? 0 : list.filter(connected).length
  const home = node === 'devices' && !isDetached
  const down = list.filter(x => !online(x)).length
  const faultCount = liveMode ? list.filter(x => x.fault && x.fault !== 'Needs token').length : list.filter(x => x.fault).length
  const badge = deriveFleetBadge({
    total: list.length,
    online: list.length - down,
    faults: faultCount,
    activeMCP: active
  })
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
    document.documentElement.dataset.shell = nativeHost ? 'native' : 'web'
    document.documentElement.dataset.layout = isDetached ? 'detached' : (nativeHost ? 'compact' : (layout || 'wide'))
    if (!nativeHost) {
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
        activeMCP: active,
        scenario: data
      })
    }
  }, [theme, layout, nativeHost, list.length, down, faultCount, active, data, isDetached, badge.isAlert, badge.text, d?.name])

  useLayoutEffect(() => {
    if (!nativeHost) {
      setWebLiveActive(liveMode)
    }
  }, [liveMode, nativeHost])

  useLayoutEffect(() => {
    document.querySelector('.scroll')?.scrollTo(0, 0)
    if (document.documentElement.dataset.shell === 'web') window.scrollTo(0, 0)
    document.querySelector('[aria-pressed=true][data-unit]')?.scrollIntoView({ block: 'nearest' })
    if (mountedOnce.current && document.activeElement === document.body && node !== 'devices' && !isDetached) {
      document.querySelector('.back')?.focus({ preventScroll: true })
    }
    mountedOnce.current = true
  }, [v, node, data, isDetached])

  useLayoutEffect(() => wake(!!d && node !== 'agents'), [!!d, node])
  useLayoutEffect(() => afterRoute(d?.id, node), [d?.id, v, node, data, layout])

  const netSub = isDetached && d
    ? d.ip + ' · ' + (online(d) ? (d.relay ? 'Relay' : 'Direct') + (d.latency != null ? ' · ' + d.latency + ' ms' : '') : 'Offline')
    : list.length
    ? list.length - down + ' online' + (down ? ' · ' + down + ' offline' : '')
    : liveMode
    ? 'Scanning…'
    : 'No devices'

  return html`<div class=${'desktop' + (isDetached ? ' detached-root' : '') + (!nativeHost ? ' web-root' : '')}>
    <main aria-label="JetKVM Command Center" class=${'popover material ' + (v === 'b' && home ? 'compact' : '') + (isDetached ? ' detached-popover' : '') + (!nativeHost && !isDetached && !isCompactLayout ? ' wide-popover' : '')}>
      <div class="titlebar">
        ${!home && !isDetached && html`<button class="icon back"
          title=${node === 'settings' && settingsReturnNode.value === 'console' ? 'Back to KVM console' : 'Back to devices'}
          aria-label=${node === 'settings' && settingsReturnNode.value === 'console' ? 'Back to KVM console' : 'Back to devices'}
          onClick=${() => {
            const dest = node === 'settings' ? (settingsReturnNode.value || 'devices') : 'devices'
            go(dest)
            queueMicrotask(focusSelected)
          }}>${icon('left')}</button>`}
        <div class="title">
          <div class="title-line">
            <h1>${title}</h1>
            ${!nativeHost && !isDetached && (badge.isAlert || badge.isMCP) && html`
              <button class=${'status-pill' + (badge.isAlert ? ' alert' : '')} title=${badge.label}
                onClick=${() => go(badge.isAlert ? 'jumpAlert' : 'agents')}>
                ${icon(badge.isAlert ? 'warn' : 'mcp', 13)} ${badge.text}
              </button>
            `}
          </div>
          <button data-point="online" class="network" onClick=${() => go('network')}>
            ${icon('tails', 16)}Tailscale<span>·</span>${netSub}${!nativeHost && !liveMode ? html`<span>·</span><span>Demo</span>` : ''} ${icon('right', 11)}
          </button>
        </div>
        <div class="spacer"></div>
        ${home && html`<div class="segment" role="group" aria-label="Device view">
          ${['a', 'b'].map((id, i) => html`<button key=${id} aria-label=${i ? 'Quick Switch' : 'Snapshot Grid'} title=${i ? 'Quick Switch' : 'Snapshot Grid'} aria-pressed=${v === id} onClick=${() => change({ v: id })}>${icon(i ? 'list' : 'grid', 16)}</button>`)}
        </div>`}
        ${!nativeHost && !isDetached && html`<button class="icon layout-btn" data-action="toggle-layout"
          aria-label=${isCompactLayout ? 'Switch to expanded multiviewer' : 'Switch to compact menubar twin'}
          title=${isCompactLayout ? 'Switch to expanded multiviewer (W)' : 'Switch to compact 620 px menubar twin (W)'}
          aria-pressed=${isCompactLayout} onClick=${() => go('toggleLayout')}>${icon(isCompactLayout ? 'wide' : 'compact', 16)}</button>`}
        ${isDetached && d && html`<${Playback} />`}
        ${!['agents', 'settings'].includes(node) && html`<button class=${'icon refresh ' + (loading.value ? 'busy' : '')} aria-label="Refresh snapshots" title="Refresh snapshots" disabled=${loading.value || (!d && !liveMode)} onClick=${() => go(isDetached ? 'refreshOne' : 'refresh')}>${icon('refresh', 17)}</button>`}
        ${node === 'settings' && d && html`<button class=${'icon refresh ' + (deviceSettingsBusy.value ? 'busy' : '')} aria-label="Reload device settings" title="Reload device settings" onClick=${() => {
          const activeTab = tab || 'general'
          if (d.isLive) { deviceSettingsBusy.value = true; loadLiveDeviceCategory(d.id, activeTab) }
          else { deviceSettingsState.value = { ...getSimulatedCategory(d, activeTab), stamp: Date.now() }; notify('Reloaded settings') }
        }}>${icon('refresh', 17)}</button>`}
      </div>
      <div class="body" data-count=${list.length}>
        ${!list.length
          ? html`<${Empty} isLiveMode=${liveMode} />`
          : home
          ? (v === 'a' ? a : b).render(node, { d, rows: list, query: query.value }, go)
          : node === 'console' || isDetached
          ? html`<${Console} d=${d} detached=${isDetached} go=${go} />`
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
      ${!isDetached && html`<footer>
        ${node === 'agents'
          ? html`<button class="foot-link" data-point=${list.length ? null : 'mcp'} onClick=${() => go('devices')}>${icon('grid', 16)} Devices</button>`
          : html`<button class="foot-link" data-point="mcp" onClick=${() => go('agents')} title="MCP & API access (M)">
              ${icon('mcp', 18)}${liveMode ? 'API & MCP' : 'MCP activity'}
              ${!liveMode && active > 0 && html`<span class="active">${active} active</span>`}
              ${liveMode && list.length > 0 && html`<span class="active">${list.filter(x => x.tokenConfigured && !isAuthFault(x)).length}/${list.length} auth</span>`}
              ${icon('right', 12)}
            </button>`}
        <div class="spacer"></div>
        ${d && node !== 'agents' ? html`<${Playback} />` : html`<span class="demo">${liveMode ? 'Live' : 'Demo'}</span>`}
        <button class="icon" aria-label="Add a KVM" title="Add a KVM" onClick=${() => go('add')}>${icon('plus', 17)}</button>
        <button class="icon" aria-label="Command Center settings" title=${'Command Center settings (' + modKeyLabel() + ',)'} onClick=${() => go('prefs')}>${icon('settings', 17)}</button>
      </footer>`}
      <div role="status" class="notice">${panel.value ? '' : notice.value}</div>
    </main>
    ${panel.value && html`<${Sheet} key=${panel.value} d=${d} rows=${list} tailnetName=${liveTailnet.value} tokenStoreName=${tokenStoreName.value} isLiveMode=${liveMode} guestTermOutput=${guestTermOutput.value} regionZoomImage=${regionZoomImage.value} pulledClip=${pulledClipText.value} launchAtLogin=${launchAtLoginState.value} discovered=${discoveredList.value} panel=${panel.value} go=${go} notice=${notice.value} />`}
  </div>`
}

render(html`<${App} />`, document.getElementById('root'))
