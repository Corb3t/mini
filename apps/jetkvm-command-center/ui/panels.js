import { html } from 'htm/preact'
import { useLayoutEffect, useRef } from 'preact/hooks'
import { useSignal } from '@preact/signals'
import { icon } from './icons.js'
import { Indicator, Snapshot, Actions } from './views.js'
import { Display } from './displays.js'
import { age, online, available, connected, controlled, platform, warning, status, isAuthFault, isUsbDetached, suggestedOsDisplay } from './data/model.js'
import { Playback, caption } from './feeds.js'
import { previewMotion, zoomMotion } from './motion.js'
import { Hardware, Portrait, Platform } from './hardware.js'
import { route, nav } from './route.js'
import { readClientViewPrefs } from './data/settings_sim.js'
import {
  hasNativeHost,
  hasLiveTransport,
  isAppleClient,
  openDetachedKVMWindow,
  readClipboard,
  openLiveWebUI,
  openLiveWebRTCWindow,
  launchLiveSSH,
  requestLiveRefresh,
  setLiveOsDisplay,
  runLiveGuestTerminal,
  pushLiveGuestClipboard,
  pullLiveGuestClipboard,
  setLiveDisplayRotation,
  setLiveBacklight,
  setLiveJiggler,
  sendLiveWOL,
  requestLiveRegionZoom,
  sendLiveRemoteClick,
  sendLiveRemoteDrag,
  sendLiveRemoteScroll,
  setNativeLaunchAtLogin
} from './bridge.js'

function mapBrowserKeyToWire(e) {
  const mods = []
  if (e.ctrlKey) mods.push('ctrl')
  if (e.altKey) mods.push('alt')
  if (e.shiftKey && (e.key.length > 1 || e.ctrlKey || e.altKey || e.metaKey)) mods.push('shift')
  if (e.metaKey) mods.push('cmd')
  const special = {
    Enter: 'enter',
    Escape: 'esc',
    Tab: 'tab',
    Backspace: 'backspace',
    Delete: 'del',
    ' ': 'space',
    ArrowUp: 'up',
    ArrowDown: 'down',
    ArrowLeft: 'left',
    ArrowRight: 'right',
    Home: 'home',
    End: 'end',
    PageUp: 'pageup',
    PageDown: 'pagedown'
  }
  if (['Control', 'Shift', 'Alt', 'Meta'].includes(e.key)) return null
  if (special[e.key]) return [...mods, special[e.key]].join('+')
  if (/^F([1-9]|1[0-2])$/.test(e.key)) return [...mods, e.key.toLowerCase()].join('+')
  if (e.key.length === 1) {
    if (mods.length) return [...mods, e.key.toLowerCase()].join('+')
    return { text: e.key }
  }
  return null
}

const commands = {
  mac: [
    ['Lock screen', '⌃ ⌘ Q', 'ctrl+cmd+q'],
    ['Force Quit Applications', '⌥ ⌘ Esc', 'alt+cmd+esc'],
    ['Spotlight', '⌘ Space', 'cmd+space'],
    ['Switch apps', '⌘ Tab', 'cmd+tab'],
    ['Mission Control', '⌃ ↑', 'ctrl+up']
  ],
  unraid: [
    ['Switch to console 2', 'Ctrl Alt F2', 'ctrl+alt+f2'],
    ['Switch to console 1', 'Ctrl Alt F1', 'ctrl+alt+f1'],
    ['Reload dashboard', 'Ctrl R', 'ctrl+r'],
    ['Find on page', 'Ctrl F', 'ctrl+f'],
    ['Escape', 'Esc', 'esc']
  ],
  windows: [
    ['Security options', 'Ctrl Alt Del', 'ctrl+alt+del'],
    ['Lock screen', 'Win L', 'win+l'],
    ['Task Manager', 'Ctrl Shift Esc', 'ctrl+shift+esc'],
    ['Run', 'Win R', 'win+r'],
    ['Switch apps', 'Alt Tab', 'alt+tab']
  ],
  linux: [
    ['Lock screen', 'Super L', 'super+l'],
    ['Open terminal', 'Ctrl Alt T', 'ctrl+alt+t'],
    ['Switch apps', 'Alt Tab', 'alt+tab'],
    ['Show desktop', 'Super D', 'super+d'],
    ['Escape', 'Esc', 'esc']
  ],
  server: [
    ['Switch console', 'Ctrl Alt F2', 'ctrl+alt+f2'],
    ['Return to desktop', 'Ctrl Alt F1', 'ctrl+alt+f1'],
    ['Boot menu', 'F12', 'f12'],
    ['Setup', 'F2', 'f2'],
    ['Escape', 'Esc', 'esc']
  ]
}

export function Console({ d, detached = false, go }) {
  const interactive = useSignal(false)
  const lastInput = useSignal('')
  const stageRef = useRef(null)
  const dragStart = useRef(null)
  const lastWheelAt = useRef(0)
  const prefs = readClientViewPrefs(d.id)
  const totalPages = d.isLive ? 4 : 3
  const pageNum = ((d.lcdPage || 0) % totalPages) + 1
  const quickMacros = (commands[d.screen] || []).slice(0, 4)
  const usbDetached = isUsbDetached(d)
  const osDisp = suggestedOsDisplay(d)
  const canSendHid = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && d.tokenRole !== 'View' && !usbDetached
    : (available(d) || d.fault === 'No HDMI') && !controlled(d)
  const resDisplay = d.isLive ? (d.resolutionLabel || '') : (d.age != null ? d.qualityLabel : '')
  const skuTag = d.sku === 'jetkvm-mini-wireless' ? 'Wi-Fi' : d.sku === 'jetkvm-mini-ethernet' ? 'Ethernet' : ''
  const mountedCount = (d.media || []).filter(m => m.mounted).length
  const hasFilter = prefs.videoBrightness !== 100 || prefs.videoContrast !== 100 || prefs.videoSaturation !== 100
  const stageStyle = hasFilter
    ? '--host-filter:brightness(' + prefs.videoBrightness + '%) contrast(' + prefs.videoContrast + '%) saturate(' + prefs.videoSaturation + '%)'
    : ''

  const resolveHostCoords = e => {
    const img = stageRef.current?.querySelector('.host-frame img')
    if (!img) return null
    const r = img.getBoundingClientRect()
    if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) return null
    const w = img.naturalWidth || 1280
    const h = img.naturalHeight || 720
    return {
      x: Math.round(((e.clientX - r.left) / r.width) * w),
      y: Math.round(((e.clientY - r.top) / r.height) * h)
    }
  }

  const onStagePointerDown = e => {
    if (!interactive.value || !canSendHid) return
    const pt = resolveHostCoords(e)
    if (!pt) return
    dragStart.current = { ...pt, button: e.button }
    stageRef.current?.focus({ preventScroll: true })
  }

  const onStagePointerUp = e => {
    if (!interactive.value || !canSendHid || !dragStart.current) return
    const start = dragStart.current
    dragStart.current = null
    const end = resolveHostCoords(e)
    if (!end) return
    const dist = Math.hypot(end.x - start.x, end.y - start.y)
    if (dist >= 14 && start.button === 0) {
      lastInput.value = 'Drag (' + start.x + ',' + start.y + ') → (' + end.x + ',' + end.y + ')'
      if (d.isLive) sendLiveRemoteDrag(d.id, start.x, start.y, end.x, end.y)
      else go('simInput', lastInput.value)
    }
  }

  const onStageClick = e => {
    if (!interactive.value) return go('preview')
    if (!canSendHid) return
    const pt = resolveHostCoords(e)
    if (!pt) return
    e.preventDefault()
    e.stopPropagation()
    const isRight = e.type === 'contextmenu' || e.button === 2
    const isDouble = e.detail === 2
    lastInput.value = (isRight ? 'Right-click' : isDouble ? 'Double-click' : 'Click') + ' (' + pt.x + ', ' + pt.y + ')'
    if (d.isLive) sendLiveRemoteClick(d.id, pt.x, pt.y, isRight, isDouble)
    else go('simInput', lastInput.value)
  }

  const onStageWheel = e => {
    if (!interactive.value || !canSendHid) return
    const pt = resolveHostCoords(e)
    if (!pt) return
    e.preventDefault()
    const now = performance.now()
    if (prefs.scrollThrottling > 0 && now - lastWheelAt.current < prefs.scrollThrottling) return
    lastWheelAt.current = now
    const mult = prefs.invertScroll ? -1 : 1
    const dy = Math.round(Math.sign(e.deltaY) * mult * -3)
    const dx = Math.round(Math.sign(e.deltaX) * mult * 3)
    if (!dx && !dy) return
    lastInput.value = 'Scroll (' + dy + ')'
    if (d.isLive) sendLiveRemoteScroll(d.id, pt.x, pt.y, dx, dy)
  }

  const onStageKeyDown = e => {
    if (!interactive.value || !canSendHid) return
    const mapped = mapBrowserKeyToWire(e)
    if (!mapped) return
    e.preventDefault()
    e.stopPropagation()
    if (typeof mapped === 'object' && mapped.text) {
      lastInput.value = 'Type "' + mapped.text + '"'
      go('typeHid', mapped.text)
    } else {
      lastInput.value = 'Key ' + mapped
      go('send', d.isLive ? { label: mapped, keys: mapped } : mapped)
    }
  }

  return html`<section class=${'page console scroll' + (detached ? ' detached-console' : '')}>
    ${!detached && html`<div class="row console-toolbar">
      <button class="device-info" data-point="target" onClick=${() => go('info')}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('info', 15)}</button>
      <span class="spacer"></span>
      <div class="console-head-tools">
        ${canSendHid && html`
          <button type="button" class=${'control compact-btn ' + (interactive.value ? 'active-pill' : '')}
            aria-pressed=${interactive.value}
            title="Capture mouse clicks, drags, wheel scroll, and keyboard input directly in Command Center"
            onClick=${() => {
              interactive.value = !interactive.value
              if (interactive.value) requestAnimationFrame(() => stageRef.current?.focus({ preventScroll: true }))
            }}>
            ${icon('pointer', 13)} ${interactive.value ? 'Interactive On' : 'Interact'}
          </button>
        `}
        ${d.isLive && hasNativeHost() && html`
          <button class="control compact-btn" title="Open native WebRTC stream window" onClick=${() => openLiveWebRTCWindow(d)}>${icon('monitor', 13)} Stream</button>
        `}
        <button class="subtle" title="Open detached paired preview window" onClick=${() => openDetachedKVMWindow(d, route.value)}>${icon('launch', 14)} Window</button>
        <button class="icon" title="Previous device" aria-label="Previous device" onClick=${() => go('prev')}>${icon('left')}</button>
        <button class="icon" title="Next device" aria-label="Next device" onClick=${() => go('next')}>${icon('right')}</button>
      </div>
    </div>`}
    <div ref=${stageRef}
      role=${interactive.value ? 'application' : 'button'}
      tabIndex="0"
      aria-label=${interactive.value ? undefined : null}
      style=${stageStyle}
      class=${'large-pick' + (interactive.value ? ' interactive-stage' : '') + (prefs.hideCursor && interactive.value ? ' hide-local-cursor' : '') + (prefs.videoScaling === 'actual' ? ' actual-scale' : '')}
      data-point="snapshot"
      title=${interactive.value ? 'Interactive KVM active: click, drag, scroll, or type directly on host' : 'Enlarge snapshot'}
      onPointerDown=${onStagePointerDown}
      onPointerUp=${onStagePointerUp}
      onClick=${onStageClick}
      onContextMenu=${interactive.value ? onStageClick : null}
      onWheel=${interactive.value ? onStageWheel : null}
      onKeyDown=${interactive.value ? onStageKeyDown : (e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); go('preview') } })}>
      <span class="sr">${interactive.value ? 'Interactive KVM screen for ' + d.name + ' · ' : 'Enlarge ' + d.name + ' snapshot · '}</span>
      <${Snapshot} d=${d} tag=${false} showAgentRing=${true} onCycleLcd=${id => go('cycleLcd', id)} />
      <span class="stamp">${interactive.value ? 'Interactive' : icon('expand', 15)}</span>
    </div>
    <div class="row caption console-meta">
      ${detached && html`<button class="device-info compact-device-info" data-point="target" onClick=${() => go('info')}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('info', 14)}</button><span>·</span>`}
      <${Platform} d=${d} />
      <span>· ${caption(d)}${skuTag ? ' · ' + skuTag : ''}</span>
      <div class="console-pills">
        <button class="subtle lcd-pill" onClick=${() => go('cycleLcd', d.id)} title="Cycle physical JetKVM display page">LCD p${pageNum}/${totalPages}</button>
        <button class="subtle lcd-pill" onClick=${() => go('lcd', d.id)} title="Inspect live physical JetKVM display (V)">Display</button>
        <button class="subtle lcd-pill" onClick=${() => go('openSettingsTab', { id: d.id, tab: 'media' })} title="Manage Virtual Media & TF card">${mountedCount ? 'Media (Mounted)' : 'Media'}</button>
        ${d.isLive && canSendHid && html`
          <button class=${'subtle lcd-pill ' + (d.jigglerEnabled ? 'active-pill' : '')} title="Toggle USB Mouse Jiggler to prevent host sleep"
            onClick=${() => setLiveJiggler(d.id, !d.jigglerEnabled)}>${d.jigglerEnabled ? 'Jiggler On' : 'Jiggler'}</button>
        `}
      </div>
      ${prefs.showPressedKeys && lastInput.value && html`<span class="caption">· ${lastInput.value}</span>`}
      <span class="spacer"></span>
      ${resDisplay && html`<span class="console-res">${resDisplay}</span>`}
    </div>
    ${d.fault && html`<p class="warning">${icon('warn')}${warning(d)}</p>`}
    <div class="row" data-point="access">
      ${icon('mcp', 19)}
      ${d.isLive
        ? html`<span>${d.tokenConfigured
            ? (d.tokenSource || 'Vault') + ' · ' + (d.tokenRole || 'Auth') + (d.osServicesConnected ? ' · OS Services ' + (d.osServicesVersion || '') : '')
            : 'No API token saved'}</span>
            <span class="spacer"></span>
            ${osDisp && html`<button class="primary compact-btn" onClick=${() => go('setOsDisplay', { id: d.id, displayId: osDisp, enabled: true })}>Use Display ${osDisp}</button>`}
            ${d.isLive && detached && html`<button class="control compact-btn" onClick=${() => openLiveWebRTCWindow(d)}>Live WebRTC</button>`}
            <button class="subtle" onClick=${() => go('agents')}>MCP ${icon('right', 12)}</button>`
        : html`<span>${connected(d) ? d.agent + ' · ' + (d.taken ? 'Input paused (-32005)' : d.role + ' access') : 'No active MCP session'}</span>
            <span class="spacer"></span>
            ${controlled(d)
              ? html`<button class="control compact-btn" onClick=${() => go('take', d.id)}>Take control</button>`
              : !detached && html`<button class="subtle" onClick=${() => go('agents')}>Activity ${icon('right', 12)}</button>`}`}
    </div>
    ${detached && canSendHid && html`<div class="row quick-macro-bar">
      <span class="caption">USB HID:</span>
      ${quickMacros.map(([act, , wire]) => html`<button key=${act} class="control compact-btn" onClick=${() => go('send', { label: act, keys: wire })}>${act}</button>`)}
    </div>`}
    <div class="actions console-actions">
      <button class="primary" onClick=${() => go('preview')}>${icon('expand')}${detached ? 'Zoom 2×' : 'Expand'}</button>
      <button disabled=${!d.ssh && !d.guestTerminalReady} onClick=${() => go('ssh')}>${icon('terminal')}SSH</button>
      <button disabled=${!(canSendHid || d.guestClipboardReady || (d.isLive && usbDetached && d.tokenRole !== 'View'))} onClick=${() => go('keys')}>${icon('keys')}${d.isLive && usbDetached ? 'LAN WOL' : 'Shortcuts'}</button>
      <button onClick=${() => go('settings')}>${icon('sliders')}Settings</button>
    </div>
  </section>`
}

export function Agents({ rows, audit, actorFilter, globalPaused, isLiveMode, go }) {
  const filteredAudit = actorFilter === 'all' ? audit : audit.filter(e => e.actorKind === actorFilter)
  const pauseHint = isAppleClient() ? 'Global MCP HID Kill-Switch (⌘⇧.)' : 'Global MCP HID Kill-Switch (Ctrl+Shift+.)'

  if (isLiveMode) {
    const authedCount = rows.filter(x => x.tokenConfigured && !isAuthFault(x) && online(x)).length
    return html`<section class="page scroll agents-page">
      <div class="row agent-head">
        <h2 class="agent-count" data-point="mcp">${authedCount} of ${rows.length} Minis authenticated</h2>
        <span class="spacer"></span>
      </div>
      <div data-point="access">
        ${rows.length === 0 && html`<p>No Tailscale JetKVM devices discovered yet.</p>`}
        ${rows.map(d => {
          const mcpURL = (d.baseURL || ('http://' + d.host)) + '/api/mcp'
          return html`<section class="agent compact-agent" key=${d.id}>
            <div class="row">
              <button class="device-info" onClick=${() => go('console', d.id)}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('right', 12)}</button>
              <span class="spacer"></span>
              <span class="caption"><strong>${d.tokenConfigured ? (d.tokenRole || 'Checking') : 'No token'}</strong> · ${!online(d) ? 'Offline' : isAuthFault(d) ? d.fault : 'API ready'}</span>
            </div>
            <div class="row agent-subrow">
              <span class="caption">${mcpURL}</span>
              <span class="spacer"></span>
              <button class="link" onClick=${() => go('copy', mcpURL)}>${icon('copy', 13)} MCP URL</button>
              <button class="control compact-btn" onClick=${() => go('openSettingsTab', { id: d.id, tab: 'access' })}>Access…</button>
              <button class="control compact-btn" onClick=${() => go('settings', d.id)}>Token…</button>
            </div>
          </section>`
        })}
      </div>

      ${audit.length > 0 && html`<section class="audit-section">
        <div class="row audit-header">
          <h3>Session activity log</h3>
        </div>
        ${audit.slice(0, 5).map(ev => html`<div class="row audit-row" key=${ev.id}>
          <span class="audit-badge">${ev.actorKind === 'person' ? 'Op' : 'Sys'}</span>
          <span class="audit-text"><strong>${ev.actor}</strong> · ${ev.hostName} — ${ev.detail}</span>
          <span class="spacer"></span>
          <span class="caption">${ev.when}</span>
        </div>`)}
      </section>`}
    </section>`
  }

  const agents = rows.filter(x => x.agent)

  return html`<section class="page scroll agents-page">
    <div class="row agent-head">
      <h2 class="agent-count" data-point="mcp">${agents.filter(connected).length} active MCP sessions</h2>
      <span class="spacer"></span>
      ${agents.length > 0 && html`<button class=${'control compact-btn ' + (globalPaused ? 'active-warn' : '')} title=${pauseHint} onClick=${() => go('killSwitch')}>
        ${icon('hand', 13)} ${globalPaused ? 'Resume all' : 'Pause all'}
      </button>`}
    </div>
    <div data-point="access">
      ${agents.length === 0 && html`<p>No agents configured. Open a device’s settings to review MCP access.</p>`}
      ${agents.map(d => html`<section class="agent compact-agent" key=${d.id}>
        <div class="row">
          <button class="device-info" onClick=${() => go('console', d.id)}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('right', 12)}</button>
          <span class="spacer"></span>
          <span class="caption"><strong>${d.agent}</strong> · ${d.role} · ${d.expired ? 'Expired' : !online(d) ? 'Offline' : d.paused ? 'Paused' : d.taken ? 'Input paused' : 'Connected'}</span>
        </div>
        ${d.pendingApproval && !d.paused
          ? html`<div class="approval-box compact-approval">
              <div class="row">
                <span>${icon('warn', 14)} ${d.pendingApproval}</span>
                <span class="spacer"></span>
                <button class="control compact-btn" onClick=${() => go('resolveApproval', { id: d.id, approve: false })}>Deny</button>
                <button class="primary compact-btn" onClick=${() => go('resolveApproval', { id: d.id, approve: true })}>Approve once</button>
              </div>
            </div>`
          : html`<div class="row agent-subrow">
              <span class="caption">${d.expired ? 'Expired token — review in settings.' : d.paused ? 'Requests paused.' : d.fault === 'Busy' ? 'Last call returned 503 Busy.' : 'Last · ' + (d.agent === 'Codex' ? 'screenshot' : 'zoom') + ' · ' + age(d)}</span>
              <span class="spacer"></span>
              <button class="link" onClick=${() => go('endpoint', d.id)}>${icon('copy', 13)} MCP URL</button>
              ${d.expired || !online(d)
                ? html`<button class="control compact-btn" onClick=${() => go('settings', d.id)}>Settings…</button>`
                : html`<button class="control compact-btn" onClick=${() => go('pause', d.id)}>${d.paused ? 'Resume' : 'Pause'}</button>`}
              ${connected(d) && d.role === 'Control' && html`<button class="control compact-btn" onClick=${() => go('take', d.id)}>${d.taken ? 'Return input' : 'Take control'}</button>`}
            </div>`}
      </section>`)}
    </div>

    ${audit.length > 0 && html`<section class="audit-section">
      <div class="row audit-header">
        <h3>Activity log</h3>
        <span class="spacer"></span>
        <div class="mini-filter" role="group" aria-label="Filter activity by actor">
          ${[['all', 'All'], ['person', 'Operator'], ['agent', 'AI Agents']].map(([k, lbl]) =>
            html`<button key=${k} aria-pressed=${actorFilter === k} onClick=${() => go('actorFilter', k)}>${lbl}</button>`
          )}
        </div>
      </div>
      ${filteredAudit.length === 0
        ? html`<p class="quiet">No recorded events for this actor filter.</p>`
        : filteredAudit.slice(0, 4).map(ev => html`<div class="row audit-row" key=${ev.id}>
            <span class="audit-badge">${ev.actorKind === 'person' ? 'Op' : 'AI'}</span>
            <span class="audit-text"><strong>${ev.actor}</strong> · ${ev.hostName} — ${ev.detail}</span>
            <span class="spacer"></span>
            <span class="caption">${ev.when}</span>
          </div>`)}
    </section>`}
  </section>`
}

function Detail({ label, value, go }) {
  return html`<div class="row detail compact-detail"><span>${label}</span><strong>${value}</strong>
    <button class="icon mini-icon" title=${'Copy ' + label} aria-label=${'Copy ' + label} onClick=${() => go('copy', value)}>${icon('copy', 14)}</button></div>`
}

function Picker({ label, value, items, onPick }) {
  return html`<label class="row form-row compact-form-row">${label}<span class="spacer"></span><select aria-label=${label} value=${value} onChange=${e => onPick(e.currentTarget.value)}>
    ${items.map(([id, text]) => html`<option key=${id} selected=${value === id} value=${id}>${text}</option>`)}
  </select></label>`
}

export function Sheet({
  panel,
  d,
  go,
  notice,
  rows,
  tailnetName = 'dog-basilisk.ts.net',
  tokenStoreName = 'Keychain',
  isLiveMode = false,
  guestTermOutput = '',
  regionZoomImage = '',
  pulledClip = '',
  launchAtLogin = false,
  discovered = []
}) {
  const dialog = useRef(null)
  const scaleFrom = useRef(null)
  const closing = useRef(false)
  const nativeHost = hasNativeHost()
  const preferUsbShell = Boolean(
    d?.isLive &&
    d?.guestTerminalReady &&
    (!d?.ssh || (!nativeHost && typeof matchMedia === 'function' && matchMedia('(max-width: 767px)').matches))
  )
  const zoom = useSignal(false)
  const clickMode = useSignal(false)
  const wolMac = useSignal(d?.wolDevices?.[0]?.macAddress || '')
  const shell = useSignal(false)
  const usbShellMode = useSignal(preferUsbShell)
  const usbCmd = useSignal('uptime')
  const editName = useSignal(d?.name || '')
  const editScreen = useSignal(d?.screen || 'mac')
  const host = useSignal(d?.ssh || '')
  const tokenInput = useSignal('')
  const osCapturePick = useSignal(
    d?.osServicesVideoEnabledSetting && d?.osServicesCaptureDisplay ? 'disp:' + d.osServicesCaptureDisplay : 'hdmi'
  )
  const layout = useSignal(d?.layout || 'US')
  const quality = useSignal(d?.quality || 'Auto')
  const label = useSignal(isLiveMode ? '' : 'Lab Mac')
  const manualHost = useSignal('')
  const manualSsh = useSignal('')
  const manualToken = useSignal('')
  const os = useSignal('mac')
  const hidText = useSignal(isLiveMode ? '' : 'sudo zpool status -v')
  const maskHid = useSignal(false)
  const typingProgress = useSignal(0)

  useLayoutEffect(() => {
    if (pulledClip) hidText.value = pulledClip
  }, [pulledClip])

  useLayoutEffect(() => {
    const el = dialog.current
    const before = document.activeElement
    el.showModal()
    if (panel === 'preview' && d) previewMotion(el, d.id)
    return () => {
      el.close()
      if (before?.isConnected) before.focus({ preventScroll: true })
    }
  }, [])

  const model = useSignal(panel === 'add' ? 'JetKVM Mini' : d?.model || 'JetKVM Mini')
  const models = [['JetKVM Mini', 'JetKVM Mini'], ['JetKVM', 'JetKVM']]
  const screens = [['mac', 'macOS'], ['unraid', 'Unraid OS'], ['linux', 'Linux'], ['server', 'Proxmox VE'], ['windows', 'Windows']]
  const sshCmd = d?.isLive ? ('ssh ' + (d?.ssh || '')) : ('ssh demo@' + d?.ssh)
  const titles = {
    prefs: 'Command Center settings',
    network: 'Tailscale',
    settings: 'JetKVM settings',
    keys: 'Keyboard shortcuts',
    ssh: nativeHost ? 'SSH in Terminal' : 'SSH & Remote Shell',
    info: 'Device details',
    lcd: 'JetKVM physical display',
    add: isLiveMode ? 'Add a Tailscale KVM' : 'Add a demo KVM',
    preview: 'Host & KVM'
  }

  const done = () => {
    if (panel !== 'preview' || !d) return go('dismiss')
    if (closing.current) return
    closing.current = true
    const el = dialog.current
    previewMotion(el, d.id, () => {
      if (el?.isConnected) go('dismiss')
    })
  }

  const toggleZoom = e => {
    const box = dialog.current.querySelector('.zoom-box')
    const rect = box.querySelector('.screen').getBoundingClientRect()
    const x = e.detail === 2 ? (e.clientX - rect.x) / rect.width : 0.5
    const y = e.detail === 2 ? (e.clientY - rect.y) / rect.height : 0.5
    scaleFrom.current = { rect, x, y }
    const nextZoom = !zoom.value
    zoom.value = nextZoom
    if (nextZoom && d?.isLive && d.liveImage) {
      const img = box.querySelector('.host-frame img')
      if (img && img.naturalWidth > 0 && img.naturalHeight > 0) {
        const imgRect = img.getBoundingClientRect()
        const nx = e.detail === 2 ? Math.max(0, Math.min(1, (e.clientX - imgRect.x) / imgRect.width)) : 0.5
        const ny = e.detail === 2 ? Math.max(0, Math.min(1, (e.clientY - imgRect.y) / imgRect.height)) : 0.5
        const cropW = Math.min(img.naturalWidth, 480)
        const cropH = Math.min(img.naturalHeight, 270)
        const rx = Math.max(0, Math.min(img.naturalWidth - cropW, nx * img.naturalWidth - cropW / 2))
        const ry = Math.max(0, Math.min(img.naturalHeight - cropH, ny * img.naturalHeight - cropH / 2))
        requestLiveRegionZoom(d.id, rx, ry, cropW, cropH)
      }
    }
  }

  const handlePreviewClick = e => {
    if (!clickMode.value || !d?.isLive || !d.liveImage) return
    const img = dialog.current?.querySelector('.host-frame img')
    if (!img || img.naturalWidth <= 0 || img.naturalHeight <= 0) return
    const r = img.getBoundingClientRect()
    if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) return
    e.preventDefault()
    e.stopPropagation()
    const px = ((e.clientX - r.left) / r.width) * img.naturalWidth
    const py = ((e.clientY - r.top) / r.height) * img.naturalHeight
    sendLiveRemoteClick(d.id, px, py, e.button === 2, false)
  }

  useLayoutEffect(() => {
    const start = scaleFrom.current
    if (!start) return
    scaleFrom.current = null
    const box = dialog.current.querySelector('.zoom-box')
    box.scrollLeft = zoom.value ? box.scrollWidth * start.x - box.clientWidth / 2 : 0
    box.scrollTop = zoom.value ? box.scrollHeight * start.y - box.clientHeight / 2 : 0
    zoomMotion(box.querySelector('.screen'), start.rect)
  }, [zoom.value])

  const typeClipboard = () => {
    if (!hidText.value.trim() || typingProgress.value > 0) return
    typingProgress.value = 35
    setTimeout(() => { typingProgress.value = 80 }, 180)
    setTimeout(() => {
      typingProgress.value = 0
      go('typeHid', hidText.value)
    }, 340)
  }

  const items = commands[d?.screen] || []
  const title = titles[panel]
  const maxLatency = Math.max(40, ...rows.map(r => r.latency || 0))
  const mcpEndpoint = d?.isLive ? ((d.baseURL || ('http://' + d.host)) + '/api/mcp') : ('https://' + d?.host + '/api/mcp')

  return html`<dialog ref=${dialog} class=${'material ' + panel} aria-label=${title} onCancel=${e => { e.preventDefault(); done() }} onClick=${e => { if (e.target === dialog.current) done() }}>
    <div class="sheet-core">
      <div class="bar compact-bar">
        ${d && ['settings', 'preview', 'keys', 'ssh', 'lcd'].includes(panel) && html`<${Hardware} d=${d} />`}
        <div>
          <h2>${title}</h2>
          ${d && ['info', 'settings', 'preview', 'keys', 'ssh', 'lcd'].includes(panel) && html`<div class="caption">${d.name} · ${platform(d)}${d.isLive ? ' · ' + d.host : ''}</div>`}
        </div>
        <span class="spacer"></span>
        ${panel === 'lcd' && rows.length > 1 && html`
          <button class="icon" title="Previous KVM" aria-label="Previous KVM" onClick=${() => go('prev')}>${icon('left')}</button>
          <button class="icon" title="Next KVM" aria-label="Next KVM" onClick=${() => go('next')}>${icon('right')}</button>
        `}
        ${panel === 'lcd' && d && html`<button class="icon" title="Refresh display state" aria-label="Refresh display state" onClick=${() => go('refreshOne')}>${icon('refresh', 16)}</button>`}
        ${panel === 'preview' && d && html`
          ${d.isLive && d.liveImage && d.tokenRole !== 'View' && !isUsbDetached(d) && html`
            <button class=${'control compact-btn ' + (clickMode.value ? 'active-pill' : '')} aria-pressed=${clickMode.value}
              title="Click directly on the host preview to send USB mouse clicks" onClick=${() => { clickMode.value = !clickMode.value }}>
              ${clickMode.value ? 'Click On' : 'Click'}
            </button>
          `}
          <${Playback} />
          <button class="icon" aria-pressed=${zoom.value} aria-label="Zoom snapshot" title="Zoom snapshot" onClick=${toggleZoom}>${icon('zoom')}</button>`}
        <button class="icon" title="Close" aria-label="Close" onClick=${done}>${icon('close')}</button>
      </div>

      ${panel === 'lcd' && d && html`
        <div class="lcd-inspector">
          <button type="button" class="lcd-stage" title="Click to step through on-device display screens" onClick=${() => go('cycleLcd', d.id)}>
            <${Display} d=${d} t=${0} />
          </button>
          <div class="lcd-controls">
            <div class="lcd-live-meta">
              <strong><span class=${'light ' + (!online(d) ? 'down' : '')}></span> ${d.isLive ? 'Live ST7789 mirror' : d.model + ' preview'}</strong>
              <span class="caption">${d.isLive
                ? (d.sku === 'jetkvm-mini-wireless'
                    ? (d.lanIP || d.ip) + ' · ' + (d.wifiConnected ? (d.wifiSSID || 'Wi-Fi') + (d.wifiRSSI != null ? ' (' + d.wifiRSSI + ' dBm)' : '') : 'Wi-Fi disconnected')
                    : (d.lanIP || d.ip) + (d.networkInterface ? ' · ' + d.networkInterface : '') + (d.rttMs ? ' · ' + d.rttMs + ' ms' : ''))
                : '240 × 240 IPS · Simulated telemetry'}</span>
            </div>

            <div>
              <div class="compact-h3" style="margin-top:2px">On-device screen (SW2 / SW3)</div>
              <div class="mini-filter lcd-filter" role="group" aria-label="On-device screen page">
                ${(d.isLive
                  ? [[0, 'Home'], [1, 'Status'], [2, 'About'], [3, 'Menu']]
                  : [[0, 'Network'], [1, 'Video'], [2, 'System']]
                ).map(([idx, lbl]) => html`
                  <button type="button" key=${idx} aria-pressed=${((d.lcdPage || 0) % (d.isLive ? 4 : 3)) === idx} onClick=${() => go('setLcdPage', { id: d.id, page: idx })}>${lbl}</button>
                `)}
              </div>
            </div>

            ${d.isLive && d.tokenRole === 'Admin' && html`
              <div>
                <div class="compact-h3">Physical backlight (${d.backlightBrightness ?? 35}/255)</div>
                <div class="mini-filter lcd-filter" role="group" aria-label="Physical display backlight">
                  ${[[0, 'Off'], [15, 'Low'], [35, 'Default'], [160, 'Bright']].map(([val, lbl]) => html`
                    <button type="button" key=${val} aria-pressed=${(d.backlightBrightness ?? 35) === val} onClick=${() => { setLiveBacklight(d.id, val) }}>${lbl}</button>
                  `)}
                </div>
              </div>

              <div>
                <div class="compact-h3">Mounting orientation (${d.displayRotation || '270'}°)</div>
                <div class="mini-filter lcd-filter" role="group" aria-label="Physical display rotation">
                  ${[['0', '0°'], ['90', '90°'], ['180', '180°'], ['270', '270°']].map(([deg, lbl]) => html`
                    <button type="button" key=${deg} aria-pressed=${String(d.displayRotation || '270') === deg} onClick=${() => { setLiveDisplayRotation(d.id, deg) }}>${lbl}</button>
                  `)}
                </div>
              </div>
            `}

            ${d.isLive && d.tokenRole !== 'Admin' && html`
              <p class="quiet compact-p">Connect an Admin API token in Settings to adjust physical backlight brightness and rotation remotely.</p>
            `}
          </div>
        </div>`}

      ${panel === 'preview' && d && html`
        <div class=${'zoom-box combined' + (clickMode.value ? ' remote-clickable' : '')} onClick=${handlePreviewClick} onContextMenu=${clickMode.value ? handlePreviewClick : null} onDblClick=${clickMode.value ? null : toggleZoom}>
          <div class=${zoom.value ? 'zoomed' : ''}>
            <${Snapshot} d=${d} tag=${false} showAgentRing=${true} onCycleLcd=${id => go('cycleLcd', id)} />
          </div>
          ${zoom.value && d.isLive && regionZoomImage && html`
            <img class="region-crop-overlay" width="480" height="270" src=${regionZoomImage} alt="Native high-detail region crop" />
          `}
        </div>
        <div class="row">
          <span class="caption">${zoom.value ? '2× · Scroll to pan' : d.model + ' · ' + (d.fault || (d.isLive ? (d.resolutionLabel || 'Connected') : d.qualityLabel)) + ' · LCD p' + (((d.lcdPage || 0) % (d.isLive ? 4 : 3)) + 1) + '/' + (d.isLive ? 4 : 3)}</span>
          <span class="spacer"></span>
          <button class="control compact-btn" onClick=${() => go('fullSettings', d.id)}>${icon('sliders', 13)} All settings</button>
          ${!route.value.detached && html`<button class="control compact-btn" onClick=${() => openDetachedKVMWindow(d, route.value)}>${icon('launch', 14)} Window</button>`}
          <button class="control compact-btn" onClick=${() => go('refreshOne')}>${icon('refresh', 14)} Refresh</button>
        </div>
        <${Actions} d=${d} go=${go} />`}

      ${panel === 'info' && d && html`
        <div class="row compact-portrait-row">
          <${Portrait} d=${d} />
          <div class="portrait-meta">
            <strong>${status(d)}</strong>
            <span class="caption">${d.model}${d.firmware ? ' · fw ' + d.firmware : ''}</span>
          </div>
        </div>
        <div class="detail-grid">
          <${Detail} label="Tailnet" value=${d.host} go=${go} />
          <${Detail} label=${d.isLive && d.lanIP && d.lanIP !== d.ip ? 'LAN / TS' : 'IP'} value=${d.isLive && d.lanIP && d.lanIP !== d.ip ? d.lanIP + ' · ' + d.ip : d.ip} go=${go} />
          ${d.macAddress && html`<${Detail} label="MAC" value=${d.macAddress} go=${go} />`}
          ${!d.macAddress && d.ssh && html`<${Detail} label="SSH" value=${d.ssh} go=${go} />`}
          <${Detail} label="MCP" value=${mcpEndpoint} go=${go} />
        </div>
        <h3 class="compact-h3">Transport failover ladder</h3>
        <div class="ladder-compact">
          ${(d.ladder || []).slice(0, 3).map(t => html`<div class="row ladder-row" key=${t.id}>
            <span class=${'ladder-state ' + t.state.toLowerCase()}>${t.state}</span>
            <span>${t.tier} · <span class="caption">${t.detail}</span></span>
          </div>`)}
        </div>
        <div class="row sheet-footer">
          <button class="control compact-btn" onClick=${() => go('fullSettings', d.id)}>All device settings…</button>
          ${d.isLive && d.tokenRole !== 'View' && (d.wolDevices || []).length > 0 && html`
            <button class="control compact-btn" title=${'Send Layer-2 Wake-on-LAN packet to ' + d.wolDevices[0].name}
              onClick=${() => sendLiveWOL(d.id, d.wolDevices[0].macAddress, d.wolDevices[0].broadcastIP || '')}>
              ${icon('bolt', 13)} WOL ${d.wolDevices[0].name}
            </button>
          `}
          <span class="spacer"></span>
          ${suggestedOsDisplay(d)
            ? html`<button class="primary compact-btn" onClick=${() => go('setOsDisplay', { id: d.id, displayId: suggestedOsDisplay(d), enabled: true })}>Use Display ${suggestedOsDisplay(d)}</button>`
            : d.fault === 'No HDMI' && !isUsbDetached(d) && html`<button class="primary compact-btn" onClick=${() => go('wakeHost', d.id)}>${icon('bolt', 14)} Wake USB</button>`}
        </div>`}

      ${panel === 'ssh' && d && (d.isLive ? html`
        <div class="row compact-p">
          <span>Attached computer · <strong>${d.ssh || d.name}</strong></span>
          <span class="spacer"></span>
          ${d.guestTerminalReady && html`<div class="mini-filter" role="group" aria-label="Shell transport">
            <button type="button" aria-pressed=${!usbShellMode.value} onClick=${() => { usbShellMode.value = false }}>Tailscale SSH</button>
            <button type="button" aria-pressed=${usbShellMode.value} onClick=${() => { usbShellMode.value = true }}>USB OS Shell</button>
          </div>`}
        </div>
        ${usbShellMode.value && d.guestTerminalReady ? html`
          <div class="terminal">
            <div>${icon('terminal', 15)} JetKVM OS Services · USB Shell</div>
            <pre>${guestTermOutput || '% Ready — run a shell command over USB OS Services.'}</pre>
          </div>
          <form class="row" style="margin-top:8px" onSubmit=${e => { e.preventDefault(); runLiveGuestTerminal(d.id, usbCmd.value) }}>
            <input type="text" aria-label="USB shell command" style="flex:1;padding:6px 8px;border-radius:7px;border:1px solid var(--border);background:var(--plain)"
              value=${usbCmd.value} placeholder="uptime" onInput=${e => { usbCmd.value = e.currentTarget.value }} />
            <button type="submit" class="primary compact-btn">Run over USB</button>
          </form>` : html`
          <div class="terminal">
            <div>${icon('terminal', 15)} ${nativeHost ? 'macOS Terminal · Live Tailscale SSH' : 'SSH Client · Live Tailscale SSH'}</div>
            <pre>${'% ' + sshCmd}</pre>
          </div>
          <p class="quiet compact-p">${nativeHost ? 'Opens your default macOS SSH terminal application directly over Tailscale.' : 'Launches your system ssh:// handler over Tailscale, or copy the command below.'}</p>
          <div class="row">
            <button class="control" onClick=${() => go('copy', sshCmd)}>${icon('copy', 15)} Copy command</button>
            <span class="spacer"></span>
            <button class="primary" disabled=${!d.ssh} onClick=${() => { launchLiveSSH(d.ssh); done() }}>${icon('terminal', 15)} ${nativeHost ? 'Open in Terminal' : 'Open ssh://'}</button>
          </div>`}` : html`
        <p class="compact-p">Attached computer · ${d.ssh}</p>
        <div class="terminal">
          <div>${icon('terminal', 15)} Terminal · Demo</div>
          <pre>${'% ' + sshCmd + '\n' + (shell.value ? 'Simulated connection established.\n' + d.id + ' % ▍' : '')}</pre>
        </div>
        <p class="quiet compact-p">Simulated only — never contacts a real host.</p>
        <div class="row">
          <button class="control" onClick=${() => go('copy', sshCmd)}>${icon('copy', 15)} Copy command</button>
          <span class="spacer"></span>
          <button class="primary" onClick=${() => { shell.value = !shell.value }}>${shell.value ? 'Disconnect' : 'Simulate SSH'}</button>
        </div>`)}

      ${panel === 'keys' && d && html`
        <div class="keys-grid">
          ${items.map(([action, keys, wire]) => html`<button class="row key-chip" key=${keys} disabled=${isUsbDetached(d)} onClick=${() => go('send', d.isLive ? { label: action, keys: wire } : action)}>
            <span>${action}</span>
            <span class="spacer"></span>
            <span class="kbd-group">${keys.split(' ').map(k => html`<kbd key=${k}>${k}</kbd>`)}</span>
          </button>`)}
        </div>
        ${!d.isLive && d.locked && html`<button class="control compact-btn" style="margin-top:6px" onClick=${() => go('unlock')}>Restore demo desktop</button>`}

        <h3 class="compact-h3">${d.isLive && d.guestClipboardReady ? 'USB HID & OS Services clipboard' : 'Type clipboard via USB HID'}</h3>
        <div class="hid-box">
          <div class="row">
            <input type=${maskHid.value ? 'password' : 'text'} aria-label="Text to type via USB HID" value=${hidText.value}
              placeholder="FileVault, BIOS, or shell command…" onInput=${e => { hidText.value = e.currentTarget.value }} />
            <label class="mask-toggle"><input type="checkbox" checked=${maskHid.value} onChange=${e => { maskHid.value = e.currentTarget.checked }} /> Mask</label>
          </div>
          ${typingProgress.value > 0 && html`<div class="hid-bar"><span style=${'width:' + typingProgress.value + '%'}></span></div>`}
          <div class="row">
            <button class="control compact-btn" type="button" onClick=${async () => { hidText.value = await readClipboard() }}>Read clipboard</button>
            ${d.isLive && d.guestClipboardReady && html`
              <button class="control compact-btn" type="button" onClick=${() => pullLiveGuestClipboard(d.id)}>Pull host clip</button>
              <button class="control compact-btn" type="button" disabled=${!hidText.value} onClick=${() => pushLiveGuestClipboard(d.id, hidText.value)}>Set host clip</button>
            `}
            <span class="spacer"></span>
            ${d.isLive && !isUsbDetached(d) && d.tokenRole !== 'View' && html`
              <button class=${'control compact-btn ' + (d.jigglerEnabled ? 'active-pill' : '')} type="button" onClick=${() => setLiveJiggler(d.id, !d.jigglerEnabled)}>
                ${d.jigglerEnabled ? 'Jiggler On' : 'Jiggler'}
              </button>
            `}
            <button class="primary compact-btn" type="button" disabled=${isUsbDetached(d)} onClick=${typeClipboard}>Type keystrokes</button>
          </div>
          ${d.isLive && isUsbDetached(d) && d.tokenRole !== 'View' && html`
            <div class="row" style="border-top:1px solid var(--border);padding-top:6px">
              <input type="text" aria-label="Wake-on-LAN target MAC" placeholder="Target MAC (AA:BB:CC:DD:EE:FF) for LAN WOL"
                value=${wolMac.value} onInput=${e => { wolMac.value = e.currentTarget.value }} />
              <button class="primary compact-btn" type="button" disabled=${!wolMac.value.trim()}
                onClick=${() => sendLiveWOL(d.id, wolMac.value.trim(), '')}>${icon('bolt', 13)} Send LAN WOL</button>
            </div>
          `}
        </div>
        <div class="caption help compact-help">Arrows select · Space preview · Return open · S SSH · K keys · D settings · L play/pause · M MCP</div>`}

      ${panel === 'prefs' && html`
        <${Picker} label="Appearance" value=${route.value.theme} items=${[['system', 'System'], ['light', 'Light'], ['dark', 'Dark']]} onPick=${v => nav({ theme: v })} />
        <${Picker} label="Device view" value=${route.value.v} items=${[['a', 'Snapshot Grid'], ['b', 'Quick Switch']]} onPick=${v => nav({ v })} />
        ${!nativeHost && html`
          <${Picker} label="Desktop shell" value=${route.value.layout || 'wide'} items=${[['wide', 'Expanded Multiviewer'], ['compact', 'Compact (620 px Menubar Twin)']]} onPick=${v => nav({ layout: v })} />
        `}
        <${Picker} label="Fleet source" value=${route.value.data} items=${[
          ...(hasLiveTransport() ? [['live', 'Live Tailscale Network']] : []),
          ['ideal', 'Demo · Online (4 devices)'],
          ['edge', 'Demo · Issues & Scale (8 devices)'],
          ['empty', 'Demo · First-run Empty']
        ]} onPick=${data => go('scenario', data)} />
        ${nativeHost && html`
          <label class="row form-row compact-form-row">Launch at login
            <span class="spacer"></span>
            <input type="checkbox" style="width:auto;margin:0" checked=${launchAtLogin} onChange=${e => setNativeLaunchAtLogin(e.currentTarget.checked)} />
          </label>
        `}
        <button class="row key-row compact-key-row" onClick=${() => go('network')}>${icon('tails')} Tailscale devices <span class="spacer"></span>${icon('right', 14)}</button>
        <button class="row key-row compact-key-row" onClick=${() => go('add')}>${icon('plus')} ${isLiveMode ? 'Add a Tailscale KVM…' : 'Add a demo KVM…'}</button>
        <p class="quiet compact-p">${isLiveMode ? 'Live mode active. API tokens are stored in ' + tokenStoreName + '; screenshot polling pauses when closed.' : 'Demo mode active (simulated fleet). Switch Fleet source to Live Tailscale to monitor real KVMs.'}</p>
        ${!isLiveMode && html`<div class="row"><button class="control compact-btn" onClick=${() => go('reset')}>Reset demo</button></div>`}`}

      ${panel === 'network' && html`
        <p class="compact-p">${isLiveMode
          ? (rows.length ? 'Live tailnet (' + tailnetName + ') · Select a KVM for its transport ladder.' : 'Scanning Tailscale daemon for JetKVM devices…')
          : (rows.length ? 'Simulated tailnet (dog-basilisk.ts.net) · Select a KVM for its failover ladder.' : 'Add a demo KVM to see its Tailscale route.')}</p>
        ${rows.map(x => {
          const warn = x.relay || (x.latency && x.latency >= 80)
          const pct = x.latency ? Math.min(100, Math.max(8, Math.round((x.latency / maxLatency) * 100))) : 0
          const rttLabel = online(x)
            ? (x.relay ? 'Relay' : 'Direct') + (x.latency != null ? ' · ' + x.latency + ' ms' : '')
            : 'Offline'
          return html`<button class="row key-row compact-key-row net-row" key=${x.id} onClick=${() => go('info', x.id)}>
            <${Hardware} d=${x} /><${Indicator} d=${x} />
            <span class="net-host">${x.name}<small>${x.ip}</small></span>
            <span class="spacer"></span>
            <span class="net-meter">
              ${online(x) && x.latency != null && html`<span class="rtt-track"><span class=${'rtt-fill ' + (warn ? 'warn' : '')} style=${'width:' + pct + '%'}></span></span>`}
              <span class=${warn ? 'warn-text' : ''}>${rttLabel}</span>
            </span>
            ${icon('right', 13)}
          </button>`
        })}
        <div class="row sheet-footer">
          ${isLiveMode && html`<button class="control compact-btn" onClick=${() => requestLiveRefresh('')}>${icon('refresh', 13)} Rescan Tailscale</button>`}
          <span class="spacer"></span>
          <button class="control compact-btn" onClick=${() => go('add')}>${isLiveMode ? 'Add KVM…' : 'Add a demo KVM…'}</button>
        </div>`}

      ${panel === 'settings' && d && (d.isLive ? html`
        <form onSubmit=${e => {
          e.preventDefault()
          go('saveLive', {
            id: d.id,
            name: editName.value.trim(),
            screen: editScreen.value,
            ssh: host.value.trim(),
            model: model.value,
            token: tokenInput.value.trim()
          })
        }}>
          <label class="row form-row compact-form-row">API token
            <input type="password" aria-label="API token" autocomplete="off" spellcheck="false"
              placeholder=${d.tokenConfigured ? 'Saved in ' + (d.tokenSource || tokenStoreName) + (d.tokenRole ? ' (' + d.tokenRole + ')' : '') + ' · paste to replace' : 'Paste jk_… token or op://vault/item/token'}
              value=${tokenInput.value} onInput=${e => { tokenInput.value = e.currentTarget.value }} />
          </label>
          <div class="row token-actions">
            <span class="caption">${d.tokenConfigured ? 'Full on-device configuration available in Command Center' : 'Paste jk_… Admin token or bootstrap first token'}</span>
            <span class="spacer"></span>
            ${d.tokenConfigured
              ? html`<button type="button" class="subtle compact-btn" onClick=${() => go('clearLiveToken', d.id)}>Remove token</button>`
              : html`<button type="button" class="control compact-btn" onClick=${() => openLiveWebUI(d, '')}>Bootstrap token ↗</button>`}
            <button type="button" class="control compact-btn" onClick=${() => go('fullSettings', d.id)}>All settings →</button>
          </div>
          <label class="row form-row compact-form-row">Display name
            <input type="text" aria-label="Display name" maxlength="40" value=${editName.value} onInput=${e => { editName.value = e.currentTarget.value }} />
          </label>
          <${Picker} label="Host OS" value=${editScreen.value} items=${screens} onPick=${v => { editScreen.value = v }} />
          ${d.osServicesConnected && d.tokenRole === 'Admin' && (d.osServicesAvailableDisplays || []).length > 0 && html`
            <${Picker} label="Video source" value=${osCapturePick.value}
              items=${[['hdmi', 'Physical HDMI'], ...d.osServicesAvailableDisplays.map(id => ['disp:' + id, 'OS Services · Display ' + id])]}
              onPick=${v => {
                osCapturePick.value = v
                if (v === 'hdmi') setLiveOsDisplay(d.id, '', false)
                else setLiveOsDisplay(d.id, v.slice(5), true)
              }} />
          `}
          <label class="row form-row compact-form-row">SSH target
            <input type="text" aria-label="SSH target" maxlength="80" placeholder="user@host.ts.net" value=${host.value} onInput=${e => { host.value = e.currentTarget.value }} />
          </label>

          ${(d.media || []).length > 0 && html`<div class="media-shelf">
            <h3 class="compact-h3">TF card images (${d.tokenRole || 'View'})</h3>
            <div class="media-scroll">
              ${d.media.map(m => html`<div class="row media-row" key=${m.id}>
                ${icon('disc', 14)}
                <span>${m.filename} <span class="caption">(${m.size})</span></span>
                <span class="spacer"></span>
                <button type="button" class="control compact-btn" disabled=${d.tokenRole === 'View'} onClick=${() => go('toggleMedia', { id: d.id, mediaId: m.id, filename: m.filename, mounted: m.mounted })}>${m.mounted ? 'Eject' : 'Mount'}</button>
              </div>`)}
            </div>
          </div>`}

          <div class="row sheet-footer">
            <button class="control compact-btn" type="button" onClick=${done}>Cancel</button>
            <span class="spacer"></span>
            <button class="primary compact-btn" type="submit">${tokenInput.value.trim() ? 'Save to ' + tokenStoreName + ' & Connect' : 'Save changes'}</button>
          </div>
        </form>` : html`
        <form onSubmit=${e => { e.preventDefault(); go('save', { ssh: host.value.trim(), quality: quality.value, layout: layout.value, model: model.value }) }}>
          ${d.fault && html`<p class="warning compact-p">${warning(d)}</p>`}
          <${Picker} label="Demo model" value=${model.value} items=${models} onPick=${v => { model.value = v }} />
          <${Picker} label="Video quality" value=${quality.value} items=${[['Auto', 'Auto'], ['720p', '720p'], ['1080p', '1080p']]} onPick=${v => { quality.value = v }} />
          <${Picker} label="Keyboard layout" value=${layout.value} items=${[['US', 'U.S.'], ['UK', 'British'], ['DE', 'German']]} onPick=${v => { layout.value = v }} />
          <label class="row form-row compact-form-row">SSH host<input type="text" aria-label="SSH host" pattern="[a-zA-Z0-9][a-zA-Z0-9.\\-]*" title="Use a hostname with letters, numbers, dots or hyphens" maxlength="70" placeholder="Computer hostname" value=${host.value} onInput=${e => { host.value = e.currentTarget.value }} /></label>

          ${(d.media || []).length > 0 && html`<div class="media-shelf">
            <h3 class="compact-h3">Virtual media (${d.model === 'JetKVM Mini' ? 'TF Card' : 'microSD'} · ${d.expired ? 'MCP expired' : d.agent ? d.role + ' MCP' : 'No agent'})</h3>
            ${d.media.map(m => html`<div class="row media-row" key=${m.id}>
              ${icon('disc', 14)}
              <span>${m.filename} <span class="caption">(${m.size})</span></span>
              <span class="spacer"></span>
              <button type="button" class="control compact-btn" onClick=${() => go('toggleMedia', { id: d.id, mediaId: m.id })}>${m.mounted ? 'Eject' : 'Mount'}</button>
            </div>`)}
          </div>`}

          <div class="row sheet-footer">
            <button class="control compact-btn" type="button" onClick=${done}>Cancel</button>
            <button class="control compact-btn" type="button" onClick=${() => go('fullSettings', d.id)}>All settings →</button>
            <span class="spacer"></span>
            <button class="primary compact-btn" type="submit">Save changes</button>
          </div>
        </form>`)}

      ${panel === 'add' && (isLiveMode ? html`
        <form onSubmit=${e => {
          e.preventDefault()
          go('createLive', {
            name: label.value.trim(),
            host: manualHost.value.trim(),
            screen: os.value,
            model: model.value,
            ssh: manualSsh.value.trim(),
            token: manualToken.value.trim()
          })
        }}>
          <p class="compact-p">JetKVM Minis on your tailnet are discovered automatically. Add another endpoint manually if needed.</p>
          <label class="row form-row compact-form-row">KVM host / IP<input aria-label="KVM host / IP" placeholder="my-kvm.dog-basilisk.ts.net" value=${manualHost.value} required maxlength="90" onInput=${e => { manualHost.value = e.currentTarget.value }} /></label>
          <label class="row form-row compact-form-row">Display name<input aria-label="Display name" placeholder="Studio Mac" value=${label.value} required maxlength="48" onInput=${e => { label.value = e.currentTarget.value }} /></label>
          <${Picker} label="KVM model" value=${model.value} items=${models} onPick=${v => { model.value = v }} />
          <${Picker} label="Host OS" value=${os.value} items=${screens} onPick=${v => { os.value = v }} />
          <label class="row form-row compact-form-row">SSH target<input aria-label="SSH target" placeholder="user@host.ts.net" value=${manualSsh.value} maxlength="80" onInput=${e => { manualSsh.value = e.currentTarget.value }} /></label>
          <label class="row form-row compact-form-row">API token<input aria-label="API token" type="password" placeholder="Optional jk_… or op://ref" value=${manualToken.value} onInput=${e => { manualToken.value = e.currentTarget.value }} /></label>
          <div class="row sheet-footer">
            <button type="button" class="control compact-btn" onClick=${() => { requestLiveRefresh(''); done() }}>Rescan Tailscale</button>
            <span class="spacer"></span>
            <button class="primary compact-btn" type="submit" disabled=${!manualHost.value.trim() || !label.value.trim()}>Add KVM</button>
          </div>
        </form>` : html`
        ${discovered.length > 0 && html`<div class="discovered-box">
          <h3 class="compact-h3">Discovered via Bonjour (_jetkvm._tcp)</h3>
          ${discovered.map(item => html`<div class="row key-row compact-key-row" key=${item.id}>
            <span><strong>${item.name}</strong><small>${item.model} · ${item.bonjour}</small></span>
            <span class="spacer"></span>
            <button type="button" class="control compact-btn" onClick=${() => go('claimDiscovered', item)}>Pair</button>
          </div>`)}
        </div>`}
        <form onSubmit=${e => { e.preventDefault(); go('create', { name: label.value.trim(), screen: os.value, model: model.value }) }}>
          <h3 class="compact-h3">Manual / Tailnet entry</h3>
          <label class="row form-row compact-form-row">Device name<input aria-label="Device name" value=${label.value} required maxlength="48" onInput=${e => { label.value = e.currentTarget.value }} /></label>
          <${Picker} label="KVM model" value=${model.value} items=${models} onPick=${v => { model.value = v }} />
          <${Picker} label="Screen" value=${os.value} items=${[['mac', 'Mac mini · macOS'], ['unraid', 'NAS · Unraid OS'], ['linux', 'Ubuntu'], ['server', 'Proxmox'], ['windows', 'Windows']]} onPick=${v => { os.value = v }} />
          <div class="row sheet-footer"><span class="spacer"></span><button class="primary compact-btn" type="submit" disabled=${!label.value.trim()}>Add KVM</button></div>
        </form>`)}

      <div role="status" class="notice">${notice}</div>
    </div>
  </dialog>`
}
