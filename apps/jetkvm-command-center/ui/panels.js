import { html } from 'htm/preact'
import { useLayoutEffect, useRef } from 'preact/hooks'
import { useSignal } from '@preact/signals'
import { icon } from './icons.js'
import { EyeBadge } from './eyes.js'
import { Indicator, Snapshot, HostFrame, Actions } from './views.js'
import { Display } from './displays.js'
import { MAC_FACE_META, isMacFaceLayout } from './mac_faces.js'
import { BAMBU_FACE_META, UNRAID_FACE_META, isBambuFaceLayout, isUnraidFaceLayout } from './homelab_faces.js'
import {
  age,
  ageSeconds,
  online,
  available,
  connected,
  controlled,
  personViewers,
  agentEyeKind,
  activeViewerEyes,
  viewerSummaryText,
  platform,
  warning,
  status,
  isAuthFault,
  canControlLive,
  isUsbDetached,
  suggestedOsDisplay,
  shouldDisableLegacyOsVideo,
  isStaleLiveFrame,
  directInputBlockReason,
  hasHeldHidKeys,
  extractTokenInput,
  formatUptime,
  formatAuditAge
} from './data/model.js'
import { Playback, caption, live } from './feeds.js'
import { previewMotion, zoomMotion } from './motion.js'
import { Hardware, Portrait, Platform } from './hardware.js'
import { route, nav } from './route.js'
import { readClientViewPrefs } from './data/settings_sim.js'
import {
  WIDGET_TONES,
  WIDGET_PRESET_GROUPS,
  resolveDataPoint,
  buildDataPointOptionGroups,
  buildSparklineOptions,
  recipeForPreset,
  evaluateWidgetRecipe
} from './data/widgets.js'
import {
  hasNativeHost,
  hasLiveTransport,
  openDetachedKVMWindow,
  readClipboard,
  openLiveWebUI,
  openLiveWebRTCWindow,
  launchLiveSSH,
  requestLiveRefresh,
  requestLiveRegionZoom,
  setNativeLaunchAtLogin,
  setNativeDemoScenariosVisible
} from './bridge.js'
import {
  queueDepth,
  inputError,
  isActivelyCapturing,
  isLocalReleaseChord,
  armCapture,
  syncStageFocus,
  releaseCapture,
  clearInputError,
  mapBrowserKeyToWire,
  enqueueInput,
  computeRenderedImageBox,
  beginPointerDown,
  updatePointerMove,
  finishPointerUp,
  cancelPendingPointerGesture,
  triggerRightClick,
  triggerWheelScroll
} from './input_controller.js'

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

export function Console({
  d,
  missingHost = null,
  detached = false,
  privacyBlur = false,
  loading = false,
  notice = '',
  regionZoom = null,
  pendingOps = {},
  opErrors = {},
  go
}) {
  const zoom = useSignal(false)
  const moreOpen = useSignal(false)
  const stageRef = useRef(null)
  const zoomViewportRef = useRef(null)
  const moreBtnRef = useRef(null)
  const moreMenuRef = useRef(null)

  useLayoutEffect(() => {
    zoom.value = false
    moreOpen.value = false
  }, [d?.id])

  useLayoutEffect(() => {
    if (!moreOpen.value) return
    const onPointerDown = e => {
      if (moreMenuRef.current?.contains(e.target) || moreBtnRef.current?.contains(e.target)) return
      moreOpen.value = false
    }
    const onKeyDown = e => {
      if (e.key === 'Escape') {
        e.preventDefault()
        e.stopPropagation()
        moreOpen.value = false
        moreBtnRef.current?.focus({ preventScroll: true })
      }
    }
    document.addEventListener('pointerdown', onPointerDown, true)
    document.addEventListener('keydown', onKeyDown, true)
    return () => {
      document.removeEventListener('pointerdown', onPointerDown, true)
      document.removeEventListener('keydown', onKeyDown, true)
    }
  }, [moreOpen.value])

  const guardOpts = { livePlaying: live.value, privacyBlur }
  const blockReason = d ? directInputBlockReason(d, guardOpts) : null
  const isCapturing = d ? isActivelyCapturing(d.id) : false

  useLayoutEffect(() => {
    if (isCapturing && blockReason) {
      releaseCapture(blockReason.code)
    }
  }, [isCapturing, blockReason?.code])

  if (!d) {
    const lostName = missingHost?.name || 'Selected host'
    return html`<section class=${'page console op-console unavailable-console' + (detached ? ' detached-console' : '')}>
      <header class="op-header">
        ${!detached && html`<button type="button" class="icon back" title="Back to devices" aria-label="Back to devices" onClick=${() => go('devices')}>${icon('left')}</button>`}
        <div class="op-host-btn unavailable-title">
          <span class="light down" aria-hidden="true"></span>
          <span class="op-host-name">${lostName}</span>
        </div>
        <span class="spacer"></span>
      </header>
      <div class="op-stage-shell unavailable-stage" data-point="snapshot">
        <div class="unavailable-card">
          ${icon('warn', 28)}
          <h2>${lostName} is no longer available</h2>
          <p>Input capture was stopped and unsent keystrokes were cancelled so nothing can reach another computer.</p>
          ${!detached && html`<button type="button" class="primary" onClick=${() => go('devices')}>Back to devices</button>`}
        </div>
      </div>
    </section>`
  }

  const prefs = readClientViewPrefs(d.id)
  const usbDetached = isUsbDetached(d)
  const osDisp = suggestedOsDisplay(d)
  const disableLegacyOs = shouldDisableLegacyOsVideo(d)
  const busyOp = prefix => !!pendingOps[d.id + ':' + prefix]
  const liveCtrl = canControlLive(d)
  const canSendHid = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && liveCtrl && !usbDetached && !d.webUIControlActive
    : (available(d) || d.fault === 'No HDMI') && !controlled(d)
  const resDisplay = d.isLive ? (d.resolutionLabel || '') : (d.age != null ? d.qualityLabel : '')
  const warnText = warning(d)
  const opErr = opErrors[d.id]
  const activeInputErr = inputError.value?.deviceId === d.id ? inputError.value.message : ''
  const mountedCount = (d.media || []).filter(m => m.mounted).length
  const hasFilter = prefs.videoBrightness !== 100 || prefs.videoContrast !== 100 || prefs.videoSaturation !== 100
  const stageStyle = hasFilter
    ? '--host-filter:brightness(' + prefs.videoBrightness + '%) contrast(' + prefs.videoContrast + '%) saturate(' + prefs.videoSaturation + '%)'
    : ''
  const viewerEyes = activeViewerEyes(d)
  const viewerSummary = viewerSummaryText(d)
  const hasRegionTile = !!(
    zoom.value &&
    d.isLive &&
    regionZoom &&
    regionZoom.id === d.id &&
    regionZoom.dataURL &&
    regionZoom.sourceWidth > 0 &&
    regionZoom.sourceHeight > 0
  )

  const toggleStageZoom = () => {
    const next = !zoom.value
    zoom.value = next
    if (!next) {
      go('clearRegionZoom')
      if (zoomViewportRef.current) {
        zoomViewportRef.current.scrollLeft = 0
        zoomViewportRef.current.scrollTop = 0
      }
      return
    }
    requestAnimationFrame(() => {
      const vp = zoomViewportRef.current
      if (vp) {
        vp.scrollLeft = Math.max(0, Math.round((vp.scrollWidth - vp.clientWidth) / 2))
        vp.scrollTop = Math.max(0, Math.round((vp.scrollHeight - vp.clientHeight) / 2))
      }
      if (d.isLive && d.liveImage) {
        const img = stageRef.current?.querySelector('.host-frame img.host-shot')
        if (img && img.naturalWidth > 0 && img.naturalHeight > 0) {
          const natW = img.naturalWidth
          const natH = img.naturalHeight
          const cropW = Math.min(natW, Math.max(32, Math.min(480, Math.round(natW * 0.45))))
          const cropH = Math.min(natH, Math.max(32, Math.min(270, Math.round(natH * 0.45))))
          const rx = Math.max(0, Math.round((natW - cropW) / 2))
          const ry = Math.max(0, Math.round((natH - cropH) / 2))
          requestLiveRegionZoom(d.id, rx, ry, cropW, cropH, natW, natH)
        }
      }
    })
  }

  const startQuickControl = () => {
    if (blockReason) return
    armCapture(d, stageRef.current, guardOpts)
  }

  const stopQuickControl = () => {
    releaseCapture('manual')
    requestAnimationFrame(() => {
      document.querySelector('.op-control-btn')?.focus({ preventScroll: true })
    })
  }

  const getHostImg = () => stageRef.current?.querySelector('.host-frame img.host-shot') || null

  const onStagePointerDown = e => {
    if (blockReason) return
    if (!isCapturing) {
      armCapture(d, stageRef.current, guardOpts)
      return
    }
    beginPointerDown(d.id, getHostImg(), e)
  }

  const onStagePointerMove = e => {
    if (!isCapturing || blockReason) return
    updatePointerMove(d.id, e)
  }

  const onStagePointerUp = e => {
    if (!isCapturing || blockReason) return
    finishPointerUp(d.id, getHostImg(), e)
  }

  const onStageContextMenu = e => {
    if (!isCapturing || blockReason) return
    triggerRightClick(d.id, getHostImg(), e)
  }

  const onStageWheel = e => {
    if (!isCapturing || blockReason) return
    triggerWheelScroll(d.id, getHostImg(), e, prefs)
  }

  const onStageKeyDown = e => {
    if (isLocalReleaseChord(e)) {
      e.preventDefault()
      e.stopPropagation()
      stopQuickControl()
      return
    }
    if (!isCapturing || blockReason) return
    const mapped = mapBrowserKeyToWire(e)
    if (!mapped) return
    e.preventDefault()
    e.stopPropagation()
    enqueueInput(d.id, mapped)
  }

  const renderRecoveryButton = () => {
    if (!blockReason || !blockReason.actionLabel || !blockReason.action) return null
    const primaryAction = ['wakeHost', 'enable1080p60', 'useOsDisplay', 'useHdmi'].includes(blockReason.action)
    const runRecovery = () => {
      switch (blockReason.action) {
        case 'toggleBlur': return go('toggleBlur')
        case 'resumePoll': return go('resumePoll')
        case 'refreshOne': return go('refreshOne')
        case 'wakeHost': return go('wakeHost', d.id)
        case 'enable1080p60': return go('enable1080p60', d.id)
        case 'useOsDisplay': return go('setOsDisplay', { id: d.id, displayId: blockReason.displayId, enabled: true })
        case 'useHdmi': return go('setOsDisplay', { id: d.id, displayId: '', enabled: false })
        case 'take': return go('take', d.id)
        case 'settings': return go('settings', d.id)
        case 'keys': return go('keys', d.id)
        case 'unlock': return go('unlock', d.id)
        default: return go(blockReason.action, d.id)
      }
    }
    return html`<button type="button" class=${(primaryAction ? 'primary' : 'control') + ' compact-btn op-recover-btn'}
      disabled=${(blockReason.action === 'refreshOne' && loading) || (blockReason.action === 'wakeHost' && (d.waking || busyOp('wake') || d.webUIControlActive))}
      onClick=${runRecovery}>${blockReason.actionLabel}</button>`
  }

  const statusText = activeInputErr || opErr
    ? (activeInputErr || opErr)
    : blockReason
    ? blockReason.message
    : isCapturing
    ? ('Controlling · ⌃⌥Esc to release' + (queueDepth.value > 0 ? ' · Sending (' + queueDepth.value + ')' : ''))
    : notice
    ? notice
    : warnText
    ? warnText
    : d.isLive
    ? ('Snapshot · 4.5s poll · ' + age(d) + (resDisplay ? ' · ' + resDisplay : ''))
    : ('Simulated feed · ' + (live.value ? 'Live demo' : 'Paused') + (resDisplay ? ' · ' + resDisplay : ''))

  const statusIsWarn = !!(activeInputErr || opErr || blockReason || warnText)

  const closeMenuAnd = fn => {
    moreOpen.value = false
    fn()
  }

  return html`<section class=${'page console op-console' + (detached ? ' detached-console' : '')}>
    <header class="op-header">
      ${!detached && html`<button type="button" class="icon back" title="Back to devices" aria-label="Back to devices" onClick=${() => { releaseCapture('back'); go('devices') }}>${icon('left')}</button>`}
      <button type="button" class="op-host-btn" data-point="target" title=${d.name + ' · ' + platform(d)} onClick=${() => go('info')}>
        <${Hardware} d=${d} />
        <${Indicator} d=${d} />
        <span class="op-host-name">${d.name}</span>
        ${icon('info', 14)}
      </button>
      ${viewerEyes.length > 0 && html`
        <div class="op-viewers" role="group" title=${viewerSummary} aria-label=${viewerSummary}>
          <span class="row-eyes" aria-hidden="true">${viewerEyes.slice(0, 2).map(item => html`<${EyeBadge} key=${item.key} kind=${item.kind} size=${18} />`)}</span>
          ${controlled(d) && html`<button type="button" class="control compact-btn op-take-btn" onClick=${() => go('take', d.id)}>Take control</button>`}
        </div>
      `}
      <span class="spacer"></span>
      ${isCapturing
        ? html`<button type="button" class="op-control-btn op-release-btn" aria-pressed="true"
            title="Release keyboard and pointer capture (⌃⌥Esc or Ctrl+])"
            onClick=${stopQuickControl}>Controlling · Release</button>`
        : !blockReason && d.isLive && hasLiveTransport() && html`<button type="button" class="op-control-btn control compact-btn" aria-pressed="false"
            title="Capture mouse and keyboard directly in this view"
            onClick=${startQuickControl}>${icon('pointer', 13)} Quick control</button>`}
      ${!detached && hasLiveTransport() && html`
        <button type="button" class="icon op-icon-btn" title="Pop out resizable KVM window" aria-label="Pop out resizable KVM window" onClick=${() => openDetachedKVMWindow(d, route.value)}>${icon('launch', 15)}</button>
      `}
      <button type="button" class=${'icon op-icon-btn ' + (loading ? 'busy' : '')} title="Refresh snapshot (R)" aria-label="Refresh snapshot" disabled=${loading} onClick=${() => go('refreshOne')}>${icon('refresh', 15)}</button>
    </header>

    <div class="op-stage-wrap">
      <div
        ref=${stageRef}
        role="application"
        tabIndex="0"
        data-point="snapshot"
        data-capturing=${isCapturing ? 'true' : 'false'}
        data-device-id=${d.id}
        style=${stageStyle}
        class=${'op-stage-shell' + (isCapturing ? ' is-capturing' : '') + (prefs.hideCursor && isCapturing ? ' hide-local-cursor' : '') + (prefs.videoScaling === 'actual' ? ' actual-scale' : '')}
        onFocus=${() => syncStageFocus(d.id, true)}
        onBlur=${() => syncStageFocus(d.id, false)}
        onPointerDown=${onStagePointerDown}
        onPointerMove=${onStagePointerMove}
        onPointerUp=${onStagePointerUp}
        onPointerCancel=${cancelPendingPointerGesture}
        onContextMenu=${onStageContextMenu}
        onWheel=${onStageWheel}
        onKeyDown=${onStageKeyDown}>
        <span class="sr">${d.name} remote desktop${isCapturing ? ' (capturing input)' : ''}</span>
        <div ref=${zoomViewportRef} class=${'op-zoom-viewport' + (zoom.value ? ' is-zoomed' : '')}>
          <div class=${'op-zoom-canvas' + (zoom.value ? ' is-zoomed' : '')}>
            <${HostFrame} d=${d} tag=${false} protectedScreen=${true} />
            ${hasRegionTile && html`
              <img
                class="region-crop-tile"
                src=${regionZoom.dataURL}
                alt=""
                draggable="false"
                style=${'left:' + ((regionZoom.x / regionZoom.sourceWidth) * 100) + '%;top:' + ((regionZoom.y / regionZoom.sourceHeight) * 100) + '%;width:' + ((regionZoom.width / regionZoom.sourceWidth) * 100) + '%;height:' + ((regionZoom.height / regionZoom.sourceHeight) * 100) + '%'} />
            `}
          </div>
        </div>
      </div>
    </div>

    <div class="op-status-bar" role="status" aria-live="polite" data-point="access">
      <span class=${'op-status-text' + (statusIsWarn ? ' is-warn' : isCapturing ? ' is-capturing' : '')} title=${statusText}>
        ${statusIsWarn && icon('warn', 13)}
        <span>${statusText}</span>
      </span>
      <span class="spacer"></span>
      ${(activeInputErr || opErr)
        ? html`<button type="button" class="subtle compact-btn op-recover-btn" onClick=${() => { clearInputError(d.id); go('clearOpError', d.id) }}>Dismiss</button>`
        : renderRecoveryButton()}
      <button type="button" class=${'subtle compact-btn op-zoom-btn ' + (zoom.value ? 'active-pill' : '')} aria-pressed=${zoom.value}
        title="Toggle 2× zoom on host screen only"
        onClick=${toggleStageZoom}>${icon('zoom', 13)} 2×</button>
    </div>

    <div class="op-actions">
      ${d.isLive && hasLiveTransport()
        ? html`<button type="button" class="primary op-primary-btn" title="Open continuous low-latency WebRTC video session" onClick=${() => openLiveWebRTCWindow(d)}>${icon('monitor', 14)} Live session</button>`
        : html`<button type="button" class="primary op-primary-btn op-control-btn" disabled=${!!blockReason && !isCapturing}
            onClick=${isCapturing ? stopQuickControl : startQuickControl}>${icon('pointer', 14)} ${isCapturing ? 'Release' : 'Quick control'}</button>`}
      <button type="button" class="control console-shortcuts-btn" disabled=${!(canSendHid || d.guestClipboardReady || (d.isLive && usbDetached && liveCtrl))} onClick=${() => go('keys')}>
        ${icon('keys', 14)} ${d.isLive && usbDetached ? 'LAN WOL' : 'Shortcuts'}
      </button>
      <button type="button" class=${'control op-release-keys-btn ' + (hasHeldHidKeys(d) ? 'warn-pill' : '')}
        disabled=${busyOp('releaseKeys') || (d.isLive && (!liveCtrl || usbDetached || d.webUIControlActive))}
        title="Release all held USB HID keys and modifiers"
        onClick=${() => go('releaseKeys', d.id)}>
        ${icon('hand', 14)} ${busyOp('releaseKeys') ? 'Releasing…' : 'Release keys'}
      </button>
      <button type="button" class=${'control op-lcd-btn ' + (d.deskCard ? 'active-pill' : '')}
        title=${d.model === 'JetKVM Mini' ? 'Inspect and configure Mini physical LCD (V)' : 'Inspect physical JetKVM display (V)'}
        onClick=${() => go('lcd', d.id)}>
        ${icon('face', 14)} ${d.model === 'JetKVM Mini' ? 'Mini LCD' : 'KVM LCD'}
      </button>
      <div class="op-more-wrap">
        <button ref=${moreBtnRef} type="button" class="control op-more-btn" aria-haspopup="menu" aria-expanded=${moreOpen.value}
          onClick=${() => { moreOpen.value = !moreOpen.value }}>
          More ${icon('down', 13)}
        </button>
        ${moreOpen.value && html`
          <div ref=${moreMenuRef} class="op-more-menu material" role="menu" aria-label="Device tools">
            ${!detached && hasLiveTransport() && html`
              <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => openDetachedKVMWindow(d, route.value))}>${icon('launch', 14)} Pop out window</button>
            `}
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('paired', d.id))}>${icon('both', 14)} Paired host + LCD view</button>
            <button type="button" role="menuitem" disabled=${!d.ssh && !d.guestTerminalReady} onClick=${() => closeMenuAnd(() => go('ssh', d.id))}>${icon('terminal', 14)} SSH & USB shell</button>
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('openSettingsTab', { id: d.id, tab: 'media' }))}>${icon('disc', 14)} ${mountedCount ? 'Virtual media (Mounted)' : 'Virtual media'}</button>
            ${d.isLive && online(d) && d.tokenConfigured && !isAuthFault(d) && liveCtrl && !usbDetached && html`
              <button type="button" role="menuitem" disabled=${busyOp('jiggler')} onClick=${() => closeMenuAnd(() => go('toggleJiggler', { id: d.id, enabled: !d.jigglerEnabled }))}>
                ${icon('pointer', 14)} ${d.jigglerEnabled ? 'Disable mouse jiggler' : 'Enable mouse jiggler'}
              </button>
            `}
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('toggleBlur'))}>${icon(privacyBlur ? 'eye' : 'eyeOff', 14)} ${privacyBlur ? 'Turn off privacy blur' : 'Turn on privacy blur'}</button>
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('togglePoll'))}>${icon(live.value ? 'pause' : 'play', 14)} ${live.value ? 'Pause snapshot polling' : 'Resume snapshot polling'}</button>
            ${!detached && html`
              <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('agents'))}>${icon('mcp', 14)} API & MCP activity</button>
            `}
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('info', d.id))}>${icon('info', 14)} Device details</button>
            <button type="button" role="menuitem" onClick=${() => closeMenuAnd(() => go('settings', d.id))}>${icon('sliders', 14)} Device settings</button>
          </div>
        `}
      </div>
    </div>
  </section>`
}

export function Agents({ rows, audit, actorFilter, globalPaused, isLiveMode, go }) {
  const filteredAudit = actorFilter === 'all' ? audit : audit.filter(e => e.actorKind === actorFilter)

  if (isLiveMode) {
    const authedCount = rows.filter(x => x.tokenConfigured && !isAuthFault(x) && online(x) && x.tokenRole != null).length
    const activeAgentsTotal = rows.reduce((sum, x) => sum + (x.liveAgents?.length || 0), 0)
    const activeViewersTotal = rows.reduce((sum, x) => sum + personViewers(x), 0)
    const headSummary = activeViewersTotal > 0 && activeAgentsTotal > 0
      ? activeViewersTotal + ' viewing · ' + activeAgentsTotal + ' active MCP agent' + (activeAgentsTotal === 1 ? '' : 's')
      : activeAgentsTotal > 0
      ? activeAgentsTotal + ' active MCP agent' + (activeAgentsTotal === 1 ? '' : 's')
      : activeViewersTotal > 0
      ? (activeViewersTotal === 1 ? '1 person viewing' : activeViewersTotal + ' people viewing')
      : authedCount + ' of ' + rows.length + ' Minis authenticated'
    return html`<section class="page scroll agents-page">
      <div class="row agent-head">
        <h2 class="agent-count" data-point="mcp">${headSummary}</h2>
        <span class="spacer"></span>
      </div>
      <div data-point="access">
        ${rows.length === 0 && html`<p>No Tailscale JetKVM devices discovered yet.</p>`}
        ${rows.map(d => {
          const mcpURL = (d.baseURL || ('http://' + d.host)) + '/api/mcp'
          const activeActors = d.liveAgents || []
          const pViewers = personViewers(d)
          const chainBadge = d.auditChainIntact === false
            ? 'Audit chain warning'
            : (d.auditCardAvailable && d.auditChainIntact === true && (d.auditVerifiedLines || 0) > 0)
            ? 'SHA-256 audit intact (' + d.auditVerifiedLines + ')'
            : ''
          return html`<section class="agent compact-agent" key=${d.id}>
            <div class="row">
              <button class="device-info" onClick=${() => go('console', d.id)}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('right', 12)}</button>
              <span class="spacer"></span>
              <span class="caption"><strong>${d.tokenConfigured ? (d.tokenRole || (isAuthFault(d) ? 'Rejected' : 'Checking…')) : 'No token'}</strong> · ${!online(d) ? 'Offline' : isAuthFault(d) ? d.fault : d.isCheckingInitial ? 'Checking…' : d.webUIControlActive ? 'Web UI in control' : 'API ready'}</span>
            </div>
            ${pViewers > 0 && html`
              <div class="row caption">
                <${EyeBadge} kind="person" size=${17} />
                <span>Viewer: <strong>${pViewers > 1 ? pViewers + ' active streams' : '1 person viewing'}${d.viewerSource ? ' (' + d.viewerSource + ')' : ''}${d.viewerPeer ? ' · ' + d.viewerPeer : ''}</strong></span>
              </div>
            `}
            ${activeActors.length > 0 && html`
              <div class="row caption">
                <span class="row-eyes" aria-hidden="true">${activeActors.slice(0, 3).map((a, idx) => html`<${EyeBadge} key=${idx} kind=${agentEyeKind(a.agent, a.model)} size=${17} />`)}</span>
                <span>Active MCP: <strong>${activeActors.map(a => a.agent + (a.model ? ' (' + a.model + ')' : '') + (a.action ? ' · ' + a.action : '')).join(', ')}</strong></span>
              </div>
            `}
            ${!activeActors.length && (d.lastAgentName || chainBadge) && html`
              <div class="row caption">
                <span>${d.lastAgentName ? 'Last MCP: ' + d.lastAgentName + (d.lastModelName ? ' (' + d.lastModelName + ')' : '') : ''}${d.lastAgentName && chainBadge ? ' · ' : ''}${chainBadge}</span>
              </div>
            `}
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
          : filteredAudit.slice(0, 6).map(ev => html`<div class="row audit-row" key=${ev.id}>
              <span class="audit-badge">${ev.actorKind === 'person' ? 'Op' : 'AI'}</span>
              <span class="audit-text"><strong>${ev.actor}${ev.model ? ' (' + ev.model + ')' : ''}</strong> · ${ev.hostName} · ${ev.detail}</span>
              <span class="spacer"></span>
              <span class="caption">${formatAuditAge(ev)}</span>
            </div>`)}
      </section>`}
    </section>`
  }

  const agents = rows.filter(x => x.agent || personViewers(x) > 0)
  const demoViewersTotal = rows.reduce((sum, x) => sum + personViewers(x), 0)
  const demoMcpTotal = rows.filter(connected).length

  return html`<section class="page scroll agents-page">
    <div class="row agent-head">
      <h2 class="agent-count" data-point="mcp">${demoViewersTotal > 0 ? demoViewersTotal + ' viewing · ' + demoMcpTotal + ' active MCP sessions' : demoMcpTotal + ' active MCP sessions'}</h2>
      <span class="spacer"></span>
      ${rows.some(x => x.agent) && html`<button class=${'control compact-btn ' + (globalPaused ? 'active-warn' : '')} title="Global MCP HID Kill-Switch (⌘⇧.)" onClick=${() => go('killSwitch')}>
        ${icon('hand', 13)} ${globalPaused ? 'Resume all' : 'Pause all'}
      </button>`}
    </div>
    <div data-point="access">
      ${agents.length === 0 && html`<p>No active viewers or agents configured. Open a device’s settings to review MCP access.</p>`}
      ${agents.map(d => html`<section class="agent compact-agent" key=${d.id}>
        <div class="row">
          <button class="device-info" onClick=${() => go('console', d.id)}><${Hardware} d=${d} /><${Indicator} d=${d} /> ${d.name} ${icon('right', 12)}</button>
          <span class="spacer"></span>
          <span class=${'row-eyes' + (!connected(d) && personViewers(d) === 0 ? ' muted-eyes' : '')} aria-hidden="true">
            ${personViewers(d) > 0 && html`<${EyeBadge} kind="person" size=${17} />`}
            ${d.agent && html`<${EyeBadge} kind=${agentEyeKind(d.agent, '')} size=${17} />`}
          </span>
          <span class="caption">${personViewers(d) > 0 ? html`<strong>${personViewers(d)} viewing</strong> · ` : ''}${d.agent ? html`<strong>${d.agent}</strong> · ${d.role} · ${d.expired ? 'Expired' : !online(d) ? 'Offline' : d.paused ? 'Paused' : d.taken ? 'Input paused' : 'Connected'}` : 'WebRTC stream active'}</span>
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
          : d.agent ? html`<div class="row agent-subrow">
              <span class="caption">${d.expired ? 'Expired token — review in settings.' : d.paused ? 'Requests paused.' : d.fault === 'Busy' ? 'Last call returned 503 Busy.' : 'Last · ' + (d.agent === 'Codex' ? 'screenshot' : 'zoom') + ' · ' + age(d)}</span>
              <span class="spacer"></span>
              <button class="link" onClick=${() => go('endpoint', d.id)}>${icon('copy', 13)} MCP URL</button>
              ${d.expired || !online(d)
                ? html`<button class="control compact-btn" onClick=${() => go('settings', d.id)}>Settings…</button>`
                : html`<button class="control compact-btn" onClick=${() => go('pause', d.id)}>${d.paused ? 'Resume' : 'Pause'}</button>`}
              ${connected(d) && d.role === 'Control' && html`<button class="control compact-btn" onClick=${() => go('take', d.id)}>${d.taken ? 'Return input' : 'Take control'}</button>`}
            </div>`
          : html`<div class="row agent-subrow">
              <span class="caption">Operator viewing live KVM feed · no active MCP agent</span>
              <span class="spacer"></span>
              <button class="link" onClick=${() => go('endpoint', d.id)}>${icon('copy', 13)} MCP URL</button>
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
            <span class="audit-text"><strong>${ev.actor}</strong> · ${ev.hostName} · ${ev.detail}</span>
            <span class="spacer"></span>
            <span class="caption">${formatAuditAge(ev)}</span>
          </div>`)}
    </section>`}
  </section>`
}

function Detail({ label, value, go }) {
  return html`<div class="row detail compact-detail"><span>${label}</span><strong>${value}</strong>
    <button class="icon mini-icon" title=${'Copy ' + label} aria-label=${'Copy ' + label} onClick=${() => go('copy', value)}>${icon('copy', 14)}</button></div>`
}

function padRowBindings(rows) {
  const src = Array.isArray(rows) ? rows : []
  return [0, 1, 2].map(idx => ({
    point: String(src[idx]?.point || 'none'),
    label: String(src[idx]?.label || '').slice(0, 12)
  }))
}

function MiniWidgetInspector({ d, deskHubCards = {}, deskHubConnected = false, busyOp, liveCtrl, totalLcdPages, go }) {
  const isMacHost = d.screen === 'mac' || /mac/i.test(d.name || '') || /mac/i.test(d.os || '')
  const isUnraidHost = d.screen === 'unraid' || /alexandria|unraid/i.test(d.name || '') || /unraid/i.test(d.os || '')
  const nativePresetForLayout = layout => {
    if (!layout) return null
    if (isMacFaceLayout(layout)) return 'macface:' + layout
    if (isUnraidFaceLayout(layout)) return 'unraidface:' + layout
    if (isBambuFaceLayout(layout)) return 'bambuface:' + layout
    return null
  }
  const inferInitialRecipe = () => {
    const activeNative = nativePresetForLayout(d.deskCard?.layout)
    if (activeNative) {
      const base = recipeForPreset(d, activeNative, deskHubCards)
      return { ...base, rows: padRowBindings(base.rows) }
    }
    if (d.widgetRecipe && d.widgetRecipe.primaryPoint) {
      return {
        preset: String(d.widgetRecipe.preset || 'composite:custom'),
        title: String(d.widgetRecipe.title || '').slice(0, 24),
        tone: Number(d.widgetRecipe.tone || 0),
        primaryPoint: String(d.widgetRecipe.primaryPoint),
        sparkSource: String(d.widgetRecipe.sparkSource || 'auto'),
        rows: padRowBindings(d.widgetRecipe.rows)
      }
    }
    const initialPreset = d.widgetMode && d.widgetFaceId && d.widgetMode !== 'custom'
      ? d.widgetMode + ':' + d.widgetFaceId
      : d.deskCard?.mode && d.deskCard.mode !== 'custom'
      ? d.deskCard.mode + ':' + (d.deskCard.faceId || 'auto')
      : isUnraidHost && (!d.isLive || deskHubConnected)
      ? 'unraidface:unraid_array_bay'
      : isMacHost && (!d.isLive || deskHubConnected)
      ? 'macface:pulse'
      : d.isLive && !deskHubConnected
      ? 'ondevice:link'
      : 'deskhub:auto'
    const base = recipeForPreset(d, initialPreset, deskHubCards)
    return {
      ...base,
      rows: padRowBindings(base.rows)
    }
  }

  const init = inferInitialRecipe()
  const lcdTab = useSignal('widget')
  const userTouched = useSignal(false)
  const customizeOpen = useSignal(init.preset === 'composite:custom')
  const presetKey = useSignal(init.preset)
  const titleDraft = useSignal(init.title)
  const toneDraft = useSignal(init.tone)
  const primaryPoint = useSignal(init.primaryPoint)
  const sparkSource = useSignal(init.sparkSource)
  const rowBindings = useSignal(init.rows)

  useLayoutEffect(() => {
    if (deskHubConnected && !userTouched.value && !d.widgetRecipe) {
      const next = inferInitialRecipe()
      presetKey.value = next.preset
      titleDraft.value = next.title
      toneDraft.value = next.tone
      primaryPoint.value = next.primaryPoint
      sparkSource.value = next.sparkSource
      rowBindings.value = padRowBindings(next.rows)
    }
  }, [deskHubConnected])

  useLayoutEffect(() => {
    const want = nativePresetForLayout(d.deskCard?.layout)
    if (!userTouched.value && want) {
      if (presetKey.value !== want) {
        const next = recipeForPreset(d, want, deskHubCards)
        presetKey.value = next.preset
        titleDraft.value = next.title || ''
        toneDraft.value = next.tone || 0
        primaryPoint.value = next.primaryPoint
        sparkSource.value = next.sparkSource
        rowBindings.value = padRowBindings(next.rows)
      }
    }
  }, [d.deskCard?.layout])

  const currentRecipe = {
    preset: presetKey.value,
    title: titleDraft.value,
    tone: toneDraft.value,
    primaryPoint: primaryPoint.value,
    sparkSource: sparkSource.value,
    rows: rowBindings.value
  }

  const draftCard = evaluateWidgetRecipe(currentRecipe, d, deskHubCards)
  const primaryResolved = resolveDataPoint(primaryPoint.value, d, deskHubCards)
  const autoHeader = primaryResolved?.sourceTitle || d.name || 'Desk Hub'
  const [curMode, curFace] = presetKey.value.split(':')

  const needsAuth = d.isLive && (!d.tokenConfigured || isAuthFault(d) || !liveCtrl)
  const canPush = !busyOp('displayCard') && (!d.isLive || (online(d) && !needsAuth))

  const applyTemplate = nextKey => {
    userTouched.value = true
    if (nextKey === 'composite:custom') {
      presetKey.value = 'composite:custom'
      customizeOpen.value = true
      return
    }
    const next = recipeForPreset(d, nextKey, deskHubCards)
    const nextRows = padRowBindings(next.rows)
    presetKey.value = next.preset
    titleDraft.value = next.title || ''
    toneDraft.value = next.tone || 0
    primaryPoint.value = next.primaryPoint
    sparkSource.value = next.sparkSource
    rowBindings.value = nextRows
    if ((d.lcdPage || 0) !== 0) {
      go('setLcdPage', { id: d.id, page: 0 })
    }
    if ((nextKey.startsWith('macface:') || nextKey.startsWith('unraidface:') || nextKey.startsWith('bambuface:')) && d.isLive && online(d) && !needsAuth) {
      const nextRecipe = {
        preset: next.preset,
        title: next.title || '',
        tone: next.tone || 0,
        primaryPoint: next.primaryPoint,
        sparkSource: next.sparkSource,
        rows: nextRows
      }
      const nextCard = evaluateWidgetRecipe(nextRecipe, d, deskHubCards)
      go('pushWidget', { id: d.id, mode: nextCard.mode, faceId: nextCard.faceId, card: nextCard, recipe: nextRecipe })
    }
  }

  const onPickPrimaryPoint = nextPt => {
    userTouched.value = true
    presetKey.value = 'composite:custom'
    primaryPoint.value = nextPt
  }

  const onPickSparkSource = nextSpark => {
    userTouched.value = true
    presetKey.value = 'composite:custom'
    sparkSource.value = nextSpark
  }

  const onPickRowPoint = (idx, nextPt) => {
    userTouched.value = true
    presetKey.value = 'composite:custom'
    const copy = rowBindings.value.map(item => ({ ...item }))
    copy[idx].point = nextPt
    copy[idx].label = ''
    rowBindings.value = copy
  }

  const onEditRowLabel = (idx, nextLbl) => {
    userTouched.value = true
    presetKey.value = 'composite:custom'
    const copy = rowBindings.value.map(item => ({ ...item }))
    copy[idx].label = nextLbl
    rowBindings.value = copy
  }

  const primaryGroups = buildDataPointOptionGroups(d, deskHubCards, false)
  const rowGroups = buildDataPointOptionGroups(d, deskHubCards, true)
  const sparkOptions = buildSparklineOptions(d, deskHubCards)

  const curPage = (d.lcdPage || 0) % totalLcdPages
  const showWidgetPreview = lcdTab.value === 'widget' && curPage === 0

  const isNativeMode = curMode === 'macface' || curMode === 'unraidface' || curMode === 'bambuface'
  const activeChipFamily = curMode === 'macface'
    ? { mode: 'macface', label: 'Mac mini 240x240 telemetry layouts', items: MAC_FACE_META }
    : curMode === 'unraidface'
    ? { mode: 'unraidface', label: 'Unraid Homelab 240x240 layouts', items: UNRAID_FACE_META }
    : curMode === 'bambuface'
    ? { mode: 'bambuface', label: 'Bambu Lab X2D 240x240 layouts', items: BAMBU_FACE_META }
    : isUnraidHost
    ? { mode: 'unraidface', label: 'Unraid Homelab 240x240 layouts', items: UNRAID_FACE_META }
    : isMacHost
    ? { mode: 'macface', label: 'Mac mini 240x240 telemetry layouts', items: MAC_FACE_META }
    : null

  const syncSummary = curMode === 'macface'
    ? (d.isLive ? (deskHubConnected ? 'Mac mini · 2s live telemetry' : 'Desk Hub offline · Missing state') : 'Simulated 240×240 telemetry')
    : curMode === 'unraidface'
    ? (d.isLive ? (deskHubConnected ? 'Unraid Homelab · live telemetry' : 'Desk Hub offline · Missing state') : 'Simulated Unraid 240×240')
    : curMode === 'bambuface'
    ? (d.isLive ? (deskHubConnected ? 'Bambu Lab X2D · live telemetry' : 'Desk Hub offline · Missing state') : 'Simulated Bambu 240×240')
    : curMode === 'deskhub'
    ? (d.isLive ? (deskHubConnected ? 'Desk Hub · 15s live sync' : 'Desk Hub offline') : 'Simulated Desk Hub feed')
    : curMode === 'ondevice'
    ? 'Mini hardware · 15s live sync'
    : (d.isLive ? 'Live data mix · 15s sync' : 'Simulated data mix')

  return html`<div class="lcd-inspector widget-inspector">
    <div class="lcd-preview-col">
      <button type="button" class="lcd-stage" title="Click to step through on-device display screens" onClick=${() => go('cycleLcd', d.id)}>
        <${Display} d=${d} t=${0} previewCard=${showWidgetPreview ? draftCard : null} />
      </button>
      <div class="mini-filter lcd-filter" role="group" aria-label="On-device screen page">
        ${(d.isLive
          ? [[0, 'Widget'], [1, 'Status'], [2, 'About'], [3, 'Menu']]
          : [[0, 'Widget'], [1, 'Video'], [2, 'System']]
        ).map(([idx, lbl]) => html`
          <button type="button" key=${idx} aria-pressed=${curPage === idx} onClick=${() => go('setLcdPage', { id: d.id, page: idx })}>${lbl}</button>
        `)}
      </div>
      <button type="button" class="primary widget-push-btn" disabled=${!canPush}
        onClick=${() => go('pushWidget', { id: d.id, mode: draftCard.mode, faceId: draftCard.faceId, card: draftCard, recipe: currentRecipe })}>
        ${busyOp('displayCard') ? 'Pushing…' : 'Push to Mini'}
      </button>
      ${needsAuth
        ? html`<button type="button" class="subtle compact-btn widget-auth-link" onClick=${() => go('settings', d.id)}>
            ${!d.tokenConfigured || isAuthFault(d) ? 'Connect API token…' : 'Requires Control token…'}
          </button>`
        : html`<span class="caption widget-sync-note">${syncSummary}</span>`}
    </div>

    <div class="lcd-controls widget-controls">
      <div class="row widget-tab-row">
        <div class="mini-filter widget-mode-tabs" role="group" aria-label="Physical display inspector mode">
          <button type="button" aria-pressed=${lcdTab.value === 'widget'} onClick=${() => {
            lcdTab.value = 'widget'
            if ((d.lcdPage || 0) !== 0) go('setLcdPage', { id: d.id, page: 0 })
          }}>Widget Studio</button>
          <button type="button" aria-pressed=${lcdTab.value === 'hw'} onClick=${() => { lcdTab.value = 'hw' }}>Display & HW</button>
        </div>
      </div>

      ${lcdTab.value === 'widget' ? html`
        <div class="widget-two-col">
          <label class="widget-field">
            <span class="widget-lbl">Screen preset</span>
            <select class="widget-select" aria-label="Widget template" value=${presetKey.value} onChange=${e => applyTemplate(e.currentTarget.value)}>
              ${WIDGET_PRESET_GROUPS.map(group => {
                if (group.requiresHub && d.isLive && !deskHubConnected) return null
                return html`
                  <optgroup key=${group.label} label=${group.label}>
                    ${group.items
                      .filter(item => !(item[2] && d.isLive && !deskHubConnected))
                      .map(([k, lbl]) => html`<option key=${k} value=${k} selected=${presetKey.value === k}>${lbl}</option>`)}
                  </optgroup>
                `
              })}
            </select>
          </label>
          <label class="widget-field">
            <span class="widget-lbl">Header</span>
            <input type="text" aria-label="Widget header" maxlength="24"
              disabled=${isNativeMode}
              placeholder=${autoHeader} value=${titleDraft.value}
              onInput=${e => { userTouched.value = true; titleDraft.value = e.currentTarget.value }} />
          </label>
        </div>

        ${activeChipFamily && html`
          <div class="macface-chip-grid" role="group" aria-label=${activeChipFamily.label}>
            ${activeChipFamily.items.map(f => {
              const active = curMode === activeChipFamily.mode && curFace === f.id
              return html`<button type="button" key=${f.id} class=${'macface-chip' + (active ? ' active' : '')}
                aria-pressed=${active}
                onClick=${() => applyTemplate(activeChipFamily.mode + ':' + f.id)}>
                <span class="macface-num">${f.num}</span> ${f.name}
              </button>`
            })}
          </div>
        `}

        ${isNativeMode ? html`
          <div class="widget-simple-card">
            <p class="caption widget-simple-lead">${((activeChipFamily?.items || MAC_FACE_META).find(f => f.id === curFace) || (activeChipFamily?.items || MAC_FACE_META)[0]).guide} Bottom physical button cycles all 6 faces on the Mini.</p>
            <div class="widget-summary-list">
              ${(draftCard.rows || []).map(([k, v]) => html`
                <div class="row widget-summary-row" key=${k}>
                  <span class="caption">${k}</span>
                  <strong>${v}</strong>
                </div>
              `)}
            </div>
          </div>
        ` : !customizeOpen.value ? html`
          <div class="widget-simple-card">
            <p class="caption widget-simple-lead">Live preview updates automatically. Click Push to Mini to show this dashboard on the physical screen.</p>
            <div class="widget-summary-list">
              <div class="row widget-summary-row">
                <span class="caption">Primary metric</span>
                <strong>${primaryResolved?.label || 'Auto'} · ${draftCard.value}</strong>
              </div>
              <div class="row widget-summary-row">
                <span class="caption">Rows shown</span>
                <span>${(draftCard.rows || []).map(r => r[0]).join(' · ') || 'None'}</span>
              </div>
            </div>
            <div class="row">
              <button type="button" class="control compact-btn" onClick=${() => { customizeOpen.value = true }}>Customize data points & colors…</button>
            </div>
          </div>
        ` : html`
          <div class="row widget-custom-head">
            <span class="widget-lbl">Custom live data mix</span>
            <span class="spacer"></span>
            ${presetKey.value !== 'composite:custom' && html`
              <button type="button" class="subtle compact-btn" onClick=${() => { customizeOpen.value = false }}>Simple view</button>
            `}
          </div>
          <div class="widget-two-col">
            <label class="widget-field">
              <span class="widget-lbl">Primary data point</span>
              <select class="widget-select" aria-label="Primary metric data point" value=${primaryPoint.value}
                onChange=${e => onPickPrimaryPoint(e.currentTarget.value)}>
                ${primaryGroups.map(grp => html`
                  <optgroup key=${grp.label} label=${grp.label}>
                    ${grp.options.map(([pid, lbl]) => html`<option key=${pid} value=${pid} selected=${primaryPoint.value === pid}>${lbl}</option>`)}
                  </optgroup>
                `)}
              </select>
            </label>
            <label class="widget-field">
              <span class="widget-lbl">Sparkline history</span>
              <select class="widget-select" aria-label="Sparkline history data point" value=${sparkSource.value}
                onChange=${e => onPickSparkSource(e.currentTarget.value)}>
                ${sparkOptions.map(([sid, lbl]) => html`<option key=${sid} value=${sid} selected=${sparkSource.value === sid}>${lbl}</option>`)}
              </select>
            </label>
          </div>

          <div class="widget-style-row">
            <div class="tone-bar" role="group" aria-label="Widget accent color">
              ${WIDGET_TONES.map(t => html`
                <button type="button" key=${t.tone} class=${'tone-chip' + (toneDraft.value === t.tone ? ' active' : '')}
                  aria-pressed=${toneDraft.value === t.tone}
                  onClick=${() => { userTouched.value = true; toneDraft.value = t.tone }}>
                  <span class="tone-dot" style=${'background:' + t.hex} aria-hidden="true"></span>${t.label}
                </button>
              `)}
            </div>
          </div>

          <div class="widget-rows-grid">
            <span class="widget-lbl">Telemetry rows (label + live data point)</span>
            ${[0, 1, 2].map(idx => {
              const binding = rowBindings.value[idx]
              const resolvedRow = resolveDataPoint(binding.point, d, deskHubCards)
              const defaultRowLbl = resolvedRow ? resolvedRow.label : 'Hidden'
              return html`<div class="widget-kv-row" key=${idx}>
                <input type="text" aria-label=${'Row ' + (idx + 1) + ' label'} maxlength="12"
                  disabled=${binding.point === 'none'}
                  placeholder=${defaultRowLbl} value=${binding.label}
                  onInput=${e => onEditRowLabel(idx, e.currentTarget.value)} />
                <select class="widget-row-select" aria-label=${'Row ' + (idx + 1) + ' data point'} value=${binding.point}
                  onChange=${e => onPickRowPoint(idx, e.currentTarget.value)}>
                  ${rowGroups.map(grp => html`
                    <optgroup key=${grp.label} label=${grp.label}>
                      ${grp.options.map(([pid, lbl]) => html`<option key=${pid} value=${pid} selected=${binding.point === pid}>${lbl}</option>`)}
                    </optgroup>
                  `)}
                </select>
              </div>`
            })}
          </div>
        `}
      ` : html`
        <div class="lcd-live-meta">
          <strong><span class=${'light ' + (!online(d) ? 'down' : '')}></span> ${d.isLive ? 'Live ST7789 hardware' : '240 × 240 ST7789 IPS'}</strong>
          <span class="caption">${d.isLive
            ? (d.sku === 'jetkvm-mini-wireless'
                ? (d.lanIP || d.ip) + ' · ' + (d.wifiConnected ? (d.wifiSSID || 'Wi-Fi') + (d.wifiRSSI != null ? ' (' + d.wifiRSSI + ' dBm)' : '') : 'Wi-Fi disconnected')
                : (d.lanIP || d.ip) + (d.networkInterface ? ' · ' + d.networkInterface : '') + (d.latency != null ? ' · ' + d.latency + ' ms' : ''))
            : 'Simulated Mini telemetry · rotates physical SW2 / SW3 button pillar'}</span>
        </div>

        ${d.isLive && d.tokenRole === 'Admin' && html`
          <div>
            <div class="compact-h3">Physical backlight (${d.backlightBrightness != null ? d.backlightBrightness + '/255' : '—'})</div>
            <div class="mini-filter lcd-hw-grid" role="group" aria-label="Physical display backlight">
              ${[[0, 'Off'], [15, 'Low'], [35, 'Default'], [160, 'Bright']].map(([val, lbl]) => html`
                <button type="button" key=${val} disabled=${busyOp('backlight')} aria-pressed=${d.backlightBrightness === val}
                  onClick=${() => go('setBacklight', { id: d.id, brightness: val })}>${lbl}</button>
              `)}
            </div>
          </div>
        `}

        ${(!d.isLive || d.tokenRole === 'Admin') && html`
          <div>
            <div class="compact-h3">Mounting orientation (${(d.displayRotation || '270') + '°'})</div>
            <div class="mini-filter lcd-hw-grid" role="group" aria-label="Physical display rotation">
              ${[['0', '0°', 'Cables left, buttons top'], ['90', '90°', 'Cables bottom, buttons left'], ['180', '180°', 'Cables right, buttons bottom'], ['270', '270°', 'Cables top, buttons right (Default)']].map(([deg, lbl, hint]) => html`
                <button type="button" key=${deg} title=${hint} disabled=${busyOp('rotation')} aria-pressed=${String(d.displayRotation || '270') === deg}
                  onClick=${() => go('setRotation', { id: d.id, rotation: deg })}>${lbl}</button>
              `)}
            </div>
          </div>
        `}

        ${d.isLive && d.tokenRole !== 'Admin' && html`
          <p class="quiet compact-p">Connect an Admin API token in Settings to adjust physical backlight brightness and rotation remotely.</p>
        `}
      `}
    </div>
  </div>`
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
  tailscaleError = '',
  isLiveMode = false,
  deskHubCards = {},
  deskHubConnected = false,
  guestTermState = { ran: false, ok: true, output: '' },
  regionZoomImage = '',
  launchAtLogin = false,
  demoVisible = false,
  privacyBlur = false,
  pendingOps = {},
  opErrors = {},
  discovered = []
}) {
  const dialog = useRef(null)
  const scaleFrom = useRef(null)
  const closing = useRef(false)
  const demoTypeTimers = useRef([])
  const clickCoalTimer = useRef(null)
  const zoom = useSignal(false)
  const clickMode = useSignal(false)
  const wolMac = useSignal(d?.wolDevices?.[0]?.macAddress || '')
  const shell = useSignal(false)
  const usbShellMode = useSignal(false)
  const usbCmd = useSignal('uptime')
  const editName = useSignal(d?.name || '')
  const editScreen = useSignal(d?.screen || 'mac')
  const host = useSignal(d?.ssh || '')
  const tokenInput = useSignal('')
  const showOptionalProfile = useSignal(false)
  const showReplaceToken = useSignal(false)
  const initialOsPick = d?.osServicesVideoEnabledSetting
    ? (d?.osServicesCaptureDisplay ? 'disp:' + d.osServicesCaptureDisplay : 'auto')
    : 'hdmi'
  const osCapturePick = useSignal(initialOsPick)
  const initialForce1080 = !!d?.force1080p60Enabled
  const force1080Draft = useSignal(initialForce1080)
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

  const busyOp = prefix => !!(d && pendingOps[d.id + ':' + prefix])
  const liveCtrl = canControlLive(d)
  const totalLcdPages = d?.isLive && d?.model === 'JetKVM Mini' ? 4 : 3

  useLayoutEffect(() => {
    const el = dialog.current
    const before = document.activeElement
    el.showModal()
    if (panel === 'preview' && d) previewMotion(el, d.id)
    return () => {
      clearTimeout(clickCoalTimer.current)
      for (const t of demoTypeTimers.current) clearTimeout(t)
      demoTypeTimers.current = []
      el.close()
      if (before && before.isConnected && !before.disabled && before !== document.body && before !== document.documentElement) {
        before.focus({ preventScroll: true })
      } else {
        const fallback =
          document.querySelector('.op-control-btn:not(:disabled)') ||
          document.querySelector('.op-more-btn:not(:disabled)') ||
          document.querySelector('.back:not(:disabled)') ||
          document.querySelector('[data-unit][aria-pressed="true"]') ||
          document.querySelector('.popover button:not(:disabled)')
        fallback?.focus({ preventScroll: true })
      }
    }
  }, [])

  const model = useSignal(panel === 'add' ? 'JetKVM Mini' : d?.model || 'JetKVM Mini')
  const models = [['JetKVM Mini', 'JetKVM Mini'], ['JetKVM', 'JetKVM']]
  const screens = [['mac', 'macOS'], ['unraid', 'Unraid OS'], ['linux', 'Linux'], ['server', 'Proxmox VE'], ['windows', 'Windows']]
  const sshCmd = d?.isLive ? ('ssh ' + (d?.ssh || '')) : ('ssh demo@' + d?.ssh)
  const sshPattern = '([a-zA-Z0-9][a-zA-Z0-9._\\-]*@)?([a-zA-Z0-9][a-zA-Z0-9.\\-]*|\\[[0-9a-fA-F:]+\\])(?::[0-9]{1,5})?'
  const liveNeedsConnect = !!(d?.isLive && (!d.tokenConfigured || isAuthFault(d)))
  const titles = {
    prefs: 'Command Center settings',
    network: 'Tailscale',
    settings: liveNeedsConnect ? ('Connect ' + (d?.name || 'JetKVM')) : 'JetKVM settings',
    keys: 'Keyboard shortcuts',
    ssh: 'SSH in Terminal',
    info: 'Device details',
    lcd: d?.model === 'JetKVM Mini' ? 'Mini screen widget' : 'JetKVM physical display',
    add: isLiveMode ? 'Add a Tailscale KVM' : 'Add a demo KVM',
    paired: 'Paired host & display',
    preview: 'Host & KVM'
  }

  const done = () => {
    clearTimeout(clickCoalTimer.current)
    for (const t of demoTypeTimers.current) clearTimeout(t)
    demoTypeTimers.current = []
    if (panel !== 'preview' || !d) return go('dismiss')
    if (closing.current) return
    closing.current = true
    const el = dialog.current
    previewMotion(el, d.id, () => {
      if (el?.isConnected) go('dismiss')
    })
  }

  const requestCropAt = (box, clientX, clientY, isFocal) => {
    if (!d?.isLive || !d.liveImage) return
    const img = box.querySelector('.host-frame img.host-shot')
    if (!img || img.naturalWidth <= 0 || img.naturalHeight <= 0) return
    const rendered = computeRenderedImageBox(img)
    if (!rendered) return
    const nx = isFocal ? Math.max(0, Math.min(1, (clientX - rendered.left) / rendered.width)) : 0.5
    const ny = isFocal ? Math.max(0, Math.min(1, (clientY - rendered.top) / rendered.height)) : 0.5
    const natW = img.naturalWidth
    const natH = img.naturalHeight
    const cropW = Math.min(natW, Math.max(32, Math.min(480, Math.round(natW * 0.45))))
    const cropH = Math.min(natH, Math.max(32, Math.min(270, Math.round(natH * 0.45))))
    const rx = Math.max(0, Math.min(natW - cropW, Math.round(nx * natW - cropW / 2)))
    const ry = Math.max(0, Math.min(natH - cropH, Math.round(ny * natH - cropH / 2)))
    requestLiveRegionZoom(d.id, rx, ry, cropW, cropH, natW, natH)
  }

  const toggleZoom = e => {
    const box = dialog.current.querySelector('.zoom-box')
    const rect = box.querySelector('.screen').getBoundingClientRect()
    const isFocal = e.detail === 2
    const x = isFocal ? (e.clientX - rect.x) / rect.width : 0.5
    const y = isFocal ? (e.clientY - rect.y) / rect.height : 0.5
    scaleFrom.current = { rect, x, y }
    const nextZoom = !zoom.value
    zoom.value = nextZoom
    if (nextZoom) {
      requestCropAt(box, e.clientX, e.clientY, isFocal)
    } else {
      go('clearRegionZoom')
    }
  }

  const mapClickCoords = e => {
    if (!clickMode.value || !d?.isLive || !d.liveImage) return null
    const img = dialog.current?.querySelector('.host-frame img.host-shot')
    if (!img || img.naturalWidth <= 0 || img.naturalHeight <= 0) return null
    const rendered = computeRenderedImageBox(img)
    if (!rendered) return null
    if (
      e.clientX < rendered.left ||
      e.clientX > rendered.left + rendered.width ||
      e.clientY < rendered.top ||
      e.clientY > rendered.top + rendered.height
    ) {
      return null
    }
    e.preventDefault()
    e.stopPropagation()
    if (busyOp('click')) return null
    const s = ageSeconds(d)
    if (d.fault || (s != null && s > 30)) {
      go('notify', 'Frame is stale — click Refresh before sending remote clicks')
      return null
    }
    if (d.webUIControlActive) {
      go('notify', 'Operator active in Web UI (-32005) — wait 5s before clicking')
      return null
    }
    const px = Math.max(0, Math.min(img.naturalWidth - 1, Math.round(((e.clientX - rendered.left) / rendered.width) * img.naturalWidth)))
    const py = Math.max(0, Math.min(img.naturalHeight - 1, Math.round(((e.clientY - rendered.top) / rendered.height) * img.naturalHeight)))
    return { px, py }
  }

  const handlePreviewSingleClick = e => {
    if (e.detail > 1) return
    const pt = mapClickCoords(e)
    if (!pt) return
    const right = e.button === 2
    if (right) {
      clearTimeout(clickCoalTimer.current)
      go('remoteClick', { id: d.id, x: pt.px, y: pt.py, right: true, double: false })
      return
    }
    clearTimeout(clickCoalTimer.current)
    clickCoalTimer.current = setTimeout(() => {
      go('remoteClick', { id: d.id, x: pt.px, y: pt.py, right: false, double: false })
    }, 210)
  }

  const handlePreviewDoubleClick = e => {
    clearTimeout(clickCoalTimer.current)
    const pt = mapClickCoords(e)
    if (!pt) return
    go('remoteClick', { id: d.id, x: pt.px, y: pt.py, right: false, double: true })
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
    const text = hidText.value
    if (!text.trim() || typingProgress.value > 0 || busyOp('typeHid')) return
    if (d?.isLive) {
      go('typeHid', text)
      return
    }
    typingProgress.value = 35
    const t1 = setTimeout(() => { typingProgress.value = 80 }, 160)
    const t2 = setTimeout(() => {
      typingProgress.value = 0
      go('typeHid', text)
    }, 300)
    demoTypeTimers.current = [t1, t2]
  }

  const items = commands[d?.screen] || []
  const title = titles[panel]
  const maxLatency = Math.max(40, ...rows.map(r => r.latency || 0))
  const mcpEndpoint = d?.isLive ? ((d.baseURL || ('http://' + d.host)) + '/api/mcp') : ('https://' + d?.host + '/api/mcp')
  const uptimeLabel = d?.isLive ? formatUptime(d?.uptimeSeconds) : null
  const sheetErr = panel === 'add' ? opErrors.__manual__ : (d ? opErrors[d.id] : '')

  return html`<dialog ref=${dialog} class=${'material ' + panel + (privacyBlur ? ' privacy-blur' : '')} aria-label=${title} onCancel=${e => { e.preventDefault(); done() }} onClick=${e => { if (e.target === dialog.current) done() }}>
    <div class="sheet-core">
      <div class="bar compact-bar">
        ${d && ['settings', 'preview', 'paired', 'keys', 'ssh', 'lcd'].includes(panel) && html`<${Hardware} d=${d} />`}
        <div>
          <h2>${title}</h2>
          ${d && ['info', 'settings', 'preview', 'paired', 'keys', 'ssh', 'lcd'].includes(panel) && html`<div class="caption">${d.name} · ${platform(d)}${d.isLive ? ' · ' + d.host : ''}</div>`}
        </div>
        <span class="spacer"></span>
        ${panel === 'lcd' && rows.length > 1 && html`
          <button class="icon" title="Previous KVM" aria-label="Previous KVM" onClick=${() => go('prev')}>${icon('left')}</button>
          <button class="icon" title="Next KVM" aria-label="Next KVM" onClick=${() => go('next')}>${icon('right')}</button>
        `}
        ${panel === 'lcd' && d && html`<button class="icon" title="Refresh display state" aria-label="Refresh display state" onClick=${() => go('refreshOne')}>${icon('refresh', 16)}</button>`}
        ${panel === 'preview' && d && html`
          ${d.isLive && d.liveImage && liveCtrl && !isUsbDetached(d) && html`
            <button class=${'control compact-btn ' + (clickMode.value ? 'active-pill' : '')} aria-pressed=${clickMode.value} disabled=${busyOp('click')}
              title="Click or double-click on the host preview to send USB mouse clicks" onClick=${() => { clickMode.value = !clickMode.value }}>
              ${busyOp('click') ? 'Clicking…' : clickMode.value ? 'Click On' : 'Click'}
            </button>
          `}
          <${Playback} />
          <button class="icon" aria-pressed=${zoom.value} aria-label="Zoom snapshot" title="2× Zoom (fetches native HD region crop when live)" onClick=${toggleZoom}>${icon('zoom')}</button>`}
        <button class="icon" aria-label="Close" onClick=${done}>${icon('close')}</button>
      </div>

      ${sheetErr && html`<div class="row warning compact-p">${icon('warn', 14)}<span>${sheetErr}</span><span class="spacer"></span><button type="button" class="subtle compact-btn" onClick=${() => go('clearOpError', panel === 'add' ? '__manual__' : d?.id)}>Dismiss</button></div>`}

      ${panel === 'lcd' && d && (d.model === 'JetKVM Mini' ? html`
        <${MiniWidgetInspector}
          key=${d.id}
          d=${d}
          deskHubCards=${deskHubCards}
          deskHubConnected=${deskHubConnected}
          busyOp=${busyOp}
          liveCtrl=${liveCtrl}
          totalLcdPages=${totalLcdPages}
          go=${go}
        />
      ` : html`
        <div class="lcd-inspector">
          <button type="button" class="lcd-stage" title="Click to step through on-device display screens" onClick=${() => go('cycleLcd', d.id)}>
            <${Display} d=${d} t=${0} />
          </button>
          <div class="lcd-controls">
            <div class="lcd-live-meta">
              <strong><span class=${'light ' + (!online(d) ? 'down' : '')}></span> ${d.isLive ? 'Live OLED mirror' : d.model + ' preview'}</strong>
              <span class="caption">${d.isLive
                ? (d.lanIP || d.ip) + (d.networkInterface ? ' · ' + d.networkInterface : '') + (d.latency != null ? ' · ' + d.latency + ' ms' : '')
                : 'OLED status · Simulated telemetry'}</span>
            </div>

            <div>
              <div class="compact-h3" style="margin-top:2px">On-device OLED page</div>
              <div class="mini-filter lcd-filter" role="group" aria-label="On-device screen page">
                ${[[0, 'Network'], [1, 'Video'], [2, 'System']].map(([idx, lbl]) => html`
                  <button type="button" key=${idx} aria-pressed=${((d.lcdPage || 0) % totalLcdPages) === idx} onClick=${() => go('setLcdPage', { id: d.id, page: idx })}>${lbl}</button>
                `)}
              </div>
            </div>
          </div>
        </div>`)}

      ${panel === 'paired' && d && html`
        <div class="paired-preview-box">
          <${Snapshot} d=${d} tag=${false} showAgentRing=${false} onCycleLcd=${id => go('cycleLcd', id)} />
        </div>
        <div class="row sheet-footer">
          <span class="caption">${d.model} · LCD p${((d.lcdPage || 0) % totalLcdPages) + 1}/${totalLcdPages}</span>
          <span class="spacer"></span>
          <button type="button" class="control compact-btn" onClick=${() => go('cycleLcd', d.id)}>Next LCD page</button>
          <button type="button" class="primary compact-btn" onClick=${() => go('lcd', d.id)}>${d.model === 'JetKVM Mini' ? 'Widget Studio' : 'Display details'}</button>
        </div>`}

      ${panel === 'preview' && d && html`
        <div class="zoom-stage">
          <div class=${'zoom-box combined' + (clickMode.value ? ' remote-clickable' : '')}
            onClick=${handlePreviewSingleClick}
            onContextMenu=${clickMode.value ? handlePreviewSingleClick : null}
            onDblClick=${clickMode.value ? handlePreviewDoubleClick : toggleZoom}>
            <div class=${zoom.value ? 'zoomed' : ''}>
              <${Snapshot} d=${d} tag=${false} showAgentRing=${true} onCycleLcd=${id => go('cycleLcd', id)} />
            </div>
          </div>
          ${zoom.value && d.isLive && regionZoomImage && html`
            <img class="region-crop-overlay" src=${regionZoomImage} alt="Native high-detail region crop" />
          `}
        </div>
        <div class="row">
          <span class="caption">${zoom.value
            ? '2× · Scroll to pan' + (d.isLive && d.liveImage ? ' · ' + (isStaleLiveFrame(d) ? 'Last frame ' : '') + age(d) : '')
            : d.model + ' · ' + (d.fault || (d.isLive ? (d.resolutionLabel || 'Connected') : d.qualityLabel)) +
              (d.isLive && d.liveImage ? ' · ' + (isStaleLiveFrame(d) ? 'Last frame ' : '') + age(d) : '') +
              ' · LCD p' + (((d.lcdPage || 0) % totalLcdPages) + 1) + '/' + totalLcdPages}</span>
          <span class="spacer"></span>
          ${d.isLive && hasLiveTransport() && html`<button class="control compact-btn" onClick=${() => openLiveWebRTCWindow(d)}>${icon('monitor', 13)} Live WebRTC</button>`}
          <button class="control compact-btn" onClick=${() => go('fullSettings', d.id)}>${icon('sliders', 13)} All settings</button>
          ${hasLiveTransport() && !route.value.detached && html`<button class="control compact-btn" onClick=${() => openDetachedKVMWindow(d, route.value)}>${icon('launch', 14)} Window</button>`}
          <button class="control compact-btn" onClick=${() => go('refreshOne')}>${icon('refresh', 14)} Refresh</button>
        </div>
        <${Actions} d=${d} go=${go} pendingOps=${pendingOps} />`}

      ${panel === 'info' && d && html`
        <div class="row compact-portrait-row">
          <${Portrait} d=${d} />
          <div class="portrait-meta">
            <strong>${status(d)}</strong>
            <span class="caption">${d.model}${d.firmware ? ' · fw ' + d.firmware : ''}${uptimeLabel ? ' · up ' + uptimeLabel : ''}</span>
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
          ${d.isLive && liveCtrl && (d.wolDevices || []).length > 0 && html`
            <button class="control compact-btn" disabled=${busyOp('wol')} title=${'Send Layer-2 Wake-on-LAN packet to ' + d.wolDevices[0].name}
              onClick=${() => go('sendWol', { id: d.id, mac: d.wolDevices[0].macAddress, broadcast: d.wolDevices[0].broadcastIP || '' })}>
              ${icon('bolt', 13)} WOL ${d.wolDevices[0].name}
            </button>
          `}
          <span class="spacer"></span>
          ${d.fault === '1080p60 refused' && d.tokenRole === 'Admin'
            ? html`<button class="primary compact-btn" disabled=${busyOp('force1080p60')} onClick=${() => go('enable1080p60', d.id)}>Allow 1080p60</button>`
            : suggestedOsDisplay(d)
            ? html`<button class="primary compact-btn" disabled=${busyOp('osDisplay')} onClick=${() => go('setOsDisplay', { id: d.id, displayId: suggestedOsDisplay(d), enabled: true })}>Use Display ${suggestedOsDisplay(d)}</button>`
            : d.fault === 'No HDMI' && !isUsbDetached(d) && liveCtrl && html`<button class="primary compact-btn" disabled=${d.waking || busyOp('wake') || d.webUIControlActive} onClick=${() => go('wakeHost', d.id)}>${icon('bolt', 14)} ${d.waking || busyOp('wake') ? 'Waking…' : 'Wake USB'}</button>`}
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
            <pre class=${guestTermState.ran && !guestTermState.ok ? 'term-err' : ''}>${!guestTermState.ran
              ? '% Ready — run a shell command over USB OS Services.'
              : !guestTermState.ok
              ? 'Error: ' + (guestTermState.output || 'USB shell request failed')
              : guestTermState.output.trim()
              ? guestTermState.output
              : '(Command exited 0 with empty stdout)'}</pre>
          </div>
          <form class="row" style="margin-top:8px" onSubmit=${e => { e.preventDefault(); go('runUsbShell', { id: d.id, cmd: usbCmd.value }) }}>
            <input type="text" aria-label="USB shell command" style="flex:1;padding:6px 8px;border-radius:7px;border:1px solid var(--border);background:var(--plain)"
              value=${usbCmd.value} placeholder="uptime" onInput=${e => { usbCmd.value = e.currentTarget.value }} />
            <button type="submit" class="primary compact-btn" disabled=${d.webUIControlActive || busyOp('guestTerminal')}>${busyOp('guestTerminal') ? 'Running…' : 'Run over USB'}</button>
          </form>` : html`
          <div class="terminal">
            <div>${icon('terminal', 15)} macOS Terminal · Live Tailscale SSH</div>
            <pre>${'% ' + sshCmd}</pre>
          </div>
          <p class="quiet compact-p">Opens your default macOS SSH terminal application directly over Tailscale.</p>
          <div class="row">
            <button class="control" onClick=${() => go('copy', sshCmd)}>${icon('copy', 15)} Copy command</button>
            <span class="spacer"></span>
            <button class="primary" disabled=${!d.ssh} onClick=${() => { launchLiveSSH(d.ssh); done() }}>${icon('terminal', 15)} Open in Terminal</button>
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
          ${items.map(([action, keys, wire]) => html`<button class="row key-chip" key=${keys} disabled=${isUsbDetached(d) || d.webUIControlActive || busyOp('shortcut') || (d.isLive && !liveCtrl)} onClick=${() => go('send', d.isLive ? { label: action, keys: wire } : action)}>
            <span>${action}</span>
            <span class="spacer"></span>
            <span class="kbd-group">${keys.split(' ').map(k => html`<kbd key=${k}>${k}</kbd>`)}</span>
          </button>`)}
        </div>
        ${!d.isLive && d.locked && html`<button class="control compact-btn" style="margin-top:6px" onClick=${() => go('unlock')}>Restore demo desktop</button>`}

        <div class="row" style="margin-top:8px;margin-bottom:3px">
          <h3 class="compact-h3" style="margin:0">${d.isLive && d.guestClipboardReady ? 'USB HID & OS Services clipboard' : 'Type clipboard via USB HID'}</h3>
          <span class="spacer"></span>
          ${d.isLive && d.capsLockOn && html`<span class="caps-warn">${icon('warn', 12)} Host Caps Lock ON</span>`}
        </div>
        <div class="hid-box">
          <div class="row">
            <input type=${maskHid.value ? 'password' : 'text'} aria-label="Text to type via USB HID" maxlength="2000" value=${hidText.value}
              placeholder="FileVault, BIOS, or shell command…" onInput=${e => { hidText.value = e.currentTarget.value }} />
            <label class="mask-toggle"><input type="checkbox" checked=${maskHid.value} onChange=${e => { maskHid.value = e.currentTarget.checked }} /> Mask</label>
          </div>
          ${(typingProgress.value > 0 || busyOp('typeHid')) && html`<div class="hid-bar"><span style=${'transform:scaleX(' + ((busyOp('typeHid') ? 100 : typingProgress.value) / 100) + ')'}></span></div>`}
          <div class="row">
            <button class="control compact-btn" type="button" onClick=${async () => {
              const clip = await readClipboard()
              if (clip) hidText.value = clip
              else go('notify', 'macOS clipboard is empty')
            }}>Read clipboard</button>
            ${d.isLive && d.guestClipboardReady && liveCtrl && html`
              <button class="control compact-btn" type="button" disabled=${busyOp('pullClip')} onClick=${() => go('pullHostClip', d.id)}>${busyOp('pullClip') ? 'Pulling…' : 'Pull host clip'}</button>
              <button class="control compact-btn" type="button" disabled=${!hidText.value || busyOp('pushClip')} onClick=${() => go('pushHostClip', { id: d.id, text: hidText.value })}>${busyOp('pushClip') ? 'Setting…' : 'Set host clip'}</button>
            `}
            <span class="spacer"></span>
            ${d.isLive && !isUsbDetached(d) && liveCtrl && html`
              <button class=${'control compact-btn ' + (hasHeldHidKeys(d) ? 'warn-pill' : '')} type="button" disabled=${busyOp('releaseKeys') || d.webUIControlActive}
                title="Zero all USB HID modifiers and keycodes" onClick=${() => go('releaseKeys', d.id)}>
                ${busyOp('releaseKeys') ? 'Releasing…' : 'Release keys'}
              </button>
              <button class=${'control compact-btn ' + (d.jigglerEnabled ? 'active-pill' : '')} type="button" disabled=${busyOp('jiggler')}
                onClick=${() => go('toggleJiggler', { id: d.id, enabled: !d.jigglerEnabled })}>
                ${d.jigglerEnabled ? 'Jiggler On' : 'Jiggler'}
              </button>
            `}
            <button class="primary compact-btn" type="button" disabled=${isUsbDetached(d) || d.webUIControlActive || busyOp('typeHid') || !hidText.value.trim() || (d.isLive && !liveCtrl)} onClick=${typeClipboard}>
              ${busyOp('typeHid') ? 'Typing…' : 'Type keystrokes'}
            </button>
          </div>
          ${d.isLive && isUsbDetached(d) && liveCtrl && html`
            <div class="row" style="border-top:1px solid var(--border);padding-top:6px">
              <input type="text" aria-label="Wake-on-LAN target MAC" placeholder="Target MAC (AA:BB:CC:DD:EE:FF) for LAN WOL"
                value=${wolMac.value} onInput=${e => { wolMac.value = e.currentTarget.value }} />
              <button class="primary compact-btn" type="button" disabled=${!wolMac.value.trim() || busyOp('wol')}
                onClick=${() => go('sendWol', { id: d.id, mac: wolMac.value.trim(), broadcast: '' })}>${icon('bolt', 13)} ${busyOp('wol') ? 'Sending…' : 'Send LAN WOL'}</button>
            </div>
          `}
        </div>
        <div class="caption help compact-help">Arrows select · Space preview · Return open · S SSH · K keys · D settings · B blur · L play/pause · M MCP</div>`}

      ${panel === 'prefs' && html`
        ${hasLiveTransport() && !isLiveMode && html`
          <div class="row demo-return-bar">
            <span>Viewing simulated demo fleet</span>
            <span class="spacer"></span>
            <button type="button" class="primary compact-btn" onClick=${() => { go('scenario', 'live'); done() }}>Switch to Live Tailscale</button>
          </div>
        `}
        <${Picker} label="Appearance" value=${route.value.theme} items=${[['system', 'System'], ['light', 'Light'], ['dark', 'Dark']]} onPick=${v => nav({ theme: v })} />
        <${Picker} label="Device view" value=${route.value.v} items=${[['a', 'Snapshot Grid'], ['b', 'Quick Switch']]} onPick=${v => nav({ v })} />
        <label class="row form-row compact-form-row">Privacy blur host screens (B)
          <span class="spacer"></span>
          <input type="checkbox" style="width:auto;margin:0" checked=${privacyBlur} onChange=${() => go('toggleBlur')} />
        </label>
        ${hasNativeHost() && html`
          <label class="row form-row compact-form-row">Launch at login
            <span class="spacer"></span>
            <input type="checkbox" style="width:auto;margin:0" checked=${launchAtLogin} onChange=${e => setNativeLaunchAtLogin(e.currentTarget.checked)} />
          </label>
          <label class="row form-row compact-form-row">Offline demo scenarios
            <span class="spacer"></span>
            <input type="checkbox" style="width:auto;margin:0" checked=${demoVisible || !isLiveMode} onChange=${e => setNativeDemoScenariosVisible(e.currentTarget.checked)} />
          </label>
        `}
        ${(!hasNativeHost() || demoVisible || !isLiveMode) && html`
          <${Picker} label="Active source" value=${route.value.data} items=${[
            ...(hasLiveTransport() ? [['live', 'Live Tailscale Network']] : []),
            ['ideal', 'Demo · Online'],
            ['edge', 'Demo · Degraded'],
            ['empty', 'Demo · Empty']
          ]} onPick=${data => go('scenario', data)} />
        `}
        <button class="row key-row compact-key-row" onClick=${() => go('network')}>${icon('tails')} Tailscale devices <span class="spacer"></span>${icon('right', 14)}</button>
        <button class="row key-row compact-key-row" onClick=${() => go('add')}>${icon('plus')} ${isLiveMode ? 'Add a Tailscale KVM…' : 'Add a demo KVM…'}</button>
        <p class="quiet compact-p">${isLiveMode ? 'Live mode active. API tokens stay in 1Password or Local Vault (0600); screenshot polling pauses when closed or covered.' : 'Demo mode active (simulated fleet).'}</p>
        ${!isLiveMode && html`<div class="row"><button class="control compact-btn" onClick=${() => go('reset')}>Reset demo</button></div>`}`}

      ${panel === 'network' && html`
        ${isLiveMode && tailscaleError && html`<p class="warning compact-p">${icon('warn', 14)} ${tailscaleError}</p>`}
        <p class="compact-p">${isLiveMode
          ? (rows.length ? 'Live tailnet (' + tailnetName + ') · Select a KVM for its transport ladder.' : (tailscaleError ? 'Start Tailscale.app and click Rescan, or add an endpoint manually.' : 'No JetKVM peers found on your Tailscale network yet.'))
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
          const osChanged = d.osServicesConnected && d.tokenRole === 'Admin' && osCapturePick.value !== initialOsPick
          const f1080Changed = d.tokenRole === 'Admin' && d.force1080p60Enabled != null && force1080Draft.value !== initialForce1080
          go('saveLive', {
            id: d.id,
            name: editName.value.trim(),
            screen: editScreen.value,
            ssh: host.value.trim(),
            model: model.value,
            token: extractTokenInput(tokenInput.value),
            osDisplayChanged: osChanged,
            osDisplayId: osCapturePick.value.startsWith('disp:') ? osCapturePick.value.slice(5) : '',
            osDisplayEnabled: osCapturePick.value !== 'hdmi',
            force1080Changed: f1080Changed,
            force1080Enabled: force1080Draft.value
          })
        }}>
          ${liveNeedsConnect ? html`
            <div class="connect-steps">
              <div class="row connect-step">
                <span class="step-num" aria-hidden="true">1</span>
                <span class="connect-step-text">Open <strong>Agents and API</strong> on ${d.name}</span>
                <span class="spacer"></span>
                ${hasLiveTransport() && html`
                  <button type="button" class="control compact-btn" onClick=${() => openLiveWebUI(d, 'settings/agents')}>Open Agents & API ↗</button>
                `}
              </div>
              <div class="row connect-step">
                <span class="step-num" aria-hidden="true">2</span>
                <span class="connect-step-text">Turn on API access, create an <strong>Admin</strong> token, and copy it.</span>
              </div>
              <div class="connect-step connect-step-col">
                <div class="row">
                  <span class="step-num" aria-hidden="true">3</span>
                  <label class="connect-token-label" for="connect-api-token">Paste API token</label>
                </div>
                <div class="row connect-paste-row">
                  <input id="connect-api-token" type="password" aria-label="API token" autocomplete="off" spellcheck="false"
                    placeholder="Paste jk_… key or CLI snippet from Mini…"
                    value=${tokenInput.value} onInput=${e => { tokenInput.value = extractTokenInput(e.currentTarget.value) }} />
                  <button type="button" class="control compact-btn" onClick=${async () => {
                    const clip = await readClipboard()
                    if (clip) tokenInput.value = extractTokenInput(clip)
                    else go('notify', 'Clipboard is empty')
                  }}>Paste</button>
                </div>
              </div>
            </div>

            <div class="row token-actions">
              <button type="button" class="subtle compact-btn connect-more-toggle" aria-expanded=${showOptionalProfile.value}
                onClick=${() => { showOptionalProfile.value = !showOptionalProfile.value }}>
                ${showOptionalProfile.value ? 'Hide optional settings' : 'Optional: name, OS, SSH & 1Password…'}
              </button>
              <span class="spacer"></span>
              <button type="button" class="subtle compact-btn" onClick=${() => go('fullSettings', d.id)}>All settings →</button>
            </div>

            ${showOptionalProfile.value && html`
              <div class="connect-optional-box">
                <p class="caption compact-p">1Password CLI tip: paste an <code>op://vault/item/field</code> reference instead of a raw key.</p>
                <label class="row form-row compact-form-row">Display name
                  <input type="text" aria-label="Display name" maxlength="40" placeholder="Blank restores default" value=${editName.value} onInput=${e => { editName.value = e.currentTarget.value }} />
                </label>
                <${Picker} label="Host OS" value=${editScreen.value} items=${screens} onPick=${v => { editScreen.value = v }} />
                <label class="row form-row compact-form-row">SSH target
                  <input type="text" aria-label="SSH target" pattern=${sshPattern} title="Use hostname or user@hostname (letters, numbers, dots, hyphens)" maxlength="80" placeholder="user@host.ts.net (blank restores default)" value=${host.value} onInput=${e => { host.value = e.currentTarget.value }} />
                </label>
              </div>
            `}
          ` : html`
            <div class="row token-actions">
              <span><strong>Connected · ${d.tokenRole || 'Admin'}</strong> <span class="caption">(${d.tokenSource || 'Local Vault'})</span></span>
              <span class="spacer"></span>
              <button type="button" class="control compact-btn" onClick=${() => { showReplaceToken.value = !showReplaceToken.value }}>
                ${showReplaceToken.value ? 'Cancel replace' : 'Replace token'}
              </button>
              <button type="button" class="control compact-btn" onClick=${() => go('fullSettings', d.id)}>All settings →</button>
            </div>
            ${showReplaceToken.value && html`
              <label class="row form-row compact-form-row">API token
                <input type="password" aria-label="API token" autocomplete="off" spellcheck="false"
                  placeholder="Paste new jk_… token or op://vault/item/field"
                  value=${tokenInput.value} onInput=${e => { tokenInput.value = extractTokenInput(e.currentTarget.value) }} />
              </label>
              <div class="row token-actions">
                <button type="button" class="control compact-btn" onClick=${async () => {
                  const clip = await readClipboard()
                  if (clip) tokenInput.value = extractTokenInput(clip)
                  else go('notify', 'Clipboard is empty')
                }}>Paste</button>
                <span class="spacer"></span>
                <button type="button" class="subtle compact-btn" disabled=${busyOp('clearToken')} onClick=${() => go('clearLiveToken', d.id)}>Remove token</button>
              </div>
            `}
            <label class="row form-row compact-form-row">Display name
              <input type="text" aria-label="Display name" maxlength="40" placeholder="Blank restores default" value=${editName.value} onInput=${e => { editName.value = e.currentTarget.value }} />
            </label>
            <${Picker} label="Host OS" value=${editScreen.value} items=${screens} onPick=${v => { editScreen.value = v }} />
            ${d.osServicesConnected && d.tokenRole === 'Admin' && ((d.osServicesAvailableDisplays || []).length > 0 || d.osServicesVideoEnabledSetting || d.osServicesCaptureDisplay) && html`
              <${Picker} label="Video source" value=${osCapturePick.value}
                items=${[
                  ['hdmi', 'Physical HDMI'],
                  ['auto', 'OS Services · Auto'],
                  ...(d.osServicesAvailableDisplays || []).map(id => ['disp:' + id, 'OS Services · Display ' + id]),
                  ...(d.osServicesCaptureDisplay && !(d.osServicesAvailableDisplays || []).includes(d.osServicesCaptureDisplay)
                    ? [['disp:' + d.osServicesCaptureDisplay, 'OS Services · Display ' + d.osServicesCaptureDisplay + ' (unavailable)']]
                    : [])
                ]}
                onPick=${v => { osCapturePick.value = v }} />
            `}
            ${d.tokenRole === 'Admin' && d.force1080p60Enabled != null && html`
              <label class="row form-row compact-form-row">Allow 1080p60 HDMI (30 fps encode)
                <span class="spacer"></span>
                <input type="checkbox" style="width:auto;margin:0" checked=${force1080Draft.value} onChange=${e => { force1080Draft.value = e.currentTarget.checked }} />
              </label>
            `}
            <label class="row form-row compact-form-row">SSH target
              <input type="text" aria-label="SSH target" pattern=${sshPattern} title="Use hostname or user@hostname (letters, numbers, dots, hyphens)" maxlength="80" placeholder="user@host.ts.net (blank restores default)" value=${host.value} onInput=${e => { host.value = e.currentTarget.value }} />
            </label>
          `}

          ${(d.media || []).length > 0 && html`<div class="media-shelf">
            <h3 class="compact-h3">Virtual media (${d.tokenRole || 'View'})</h3>
            <div class="media-scroll">
              ${d.media.map(m => html`<div class="row media-row" key=${m.id}>
                ${icon('disc', 14)}
                <span>${m.filename} <span class="caption">(${m.size})</span></span>
                <span class="spacer"></span>
                <button type="button" class="control compact-btn" disabled=${!liveCtrl || busyOp('media')} onClick=${() => go('toggleMedia', { id: d.id, mediaId: m.id, filename: m.filename, mounted: m.mounted })}>${busyOp('media') ? 'Working…' : m.mounted ? 'Eject' : 'Mount'}</button>
              </div>`)}
            </div>
          </div>`}

          <div class="row sheet-footer">
            <button class="control compact-btn" type="button" onClick=${done}>Cancel</button>
            ${d.isManual && html`<button class="subtle compact-btn" type="button" disabled=${busyOp('removeManual')} onClick=${() => go('removeLiveManual', d.id)}>${busyOp('removeManual') ? 'Removing…' : 'Remove manual KVM'}</button>`}
            <span class="spacer"></span>
            <button class="primary compact-btn" type="submit" disabled=${busyOp('saveSettings') || (liveNeedsConnect && !tokenInput.value.trim() && !showOptionalProfile.value)}>${busyOp('saveSettings') ? 'Verifying…' : (liveNeedsConnect || tokenInput.value.trim()) ? 'Verify & Connect' : 'Save changes'}</button>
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
          <p class="compact-p">JetKVM Minis on your tailnet are discovered automatically. Add a Tailscale or HTTPS endpoint manually if needed.</p>
          <label class="row form-row compact-form-row">KVM host / IP<input placeholder="my-kvm.dog-basilisk.ts.net" value=${manualHost.value} required maxlength="90" onInput=${e => { manualHost.value = e.currentTarget.value }} /></label>
          <label class="row form-row compact-form-row">Display name<input placeholder="Studio Mac" value=${label.value} required maxlength="48" onInput=${e => { label.value = e.currentTarget.value }} /></label>
          <${Picker} label="KVM model" value=${model.value} items=${models} onPick=${v => { model.value = v }} />
          <${Picker} label="Host OS" value=${os.value} items=${screens} onPick=${v => { os.value = v }} />
          <label class="row form-row compact-form-row">SSH target<input pattern=${sshPattern} title="Use hostname or user@hostname" placeholder="user@host.ts.net" value=${manualSsh.value} maxlength="80" onInput=${e => { manualSsh.value = e.currentTarget.value }} /></label>
          <label class="row form-row compact-form-row">API token<input type="password" placeholder="Optional jk_… or op://vault/item/field" value=${manualToken.value} onInput=${e => { manualToken.value = e.currentTarget.value }} /></label>
          <div class="row sheet-footer">
            <button type="button" class="control compact-btn" onClick=${() => { requestLiveRefresh(''); done() }}>Rescan Tailscale</button>
            <span class="spacer"></span>
            <button class="primary compact-btn" type="submit" disabled=${!manualHost.value.trim() || !label.value.trim() || !!pendingOps['__manual__:addManual']}>${pendingOps['__manual__:addManual'] ? 'Adding…' : 'Add KVM'}</button>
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
          <label class="row form-row compact-form-row">Device name<input value=${label.value} required maxlength="48" onInput=${e => { label.value = e.currentTarget.value }} /></label>
          <${Picker} label="KVM model" value=${model.value} items=${models} onPick=${v => { model.value = v }} />
          <${Picker} label="Screen" value=${os.value} items=${[['mac', 'Mac mini · macOS'], ['unraid', 'NAS · Unraid OS'], ['linux', 'Ubuntu'], ['server', 'Proxmox'], ['windows', 'Windows']]} onPick=${v => { os.value = v }} />
          <div class="row sheet-footer"><span class="spacer"></span><button class="primary compact-btn" type="submit" disabled=${!label.value.trim()}>Add KVM</button></div>
        </form>`)}

      <div role="status" class="notice">${notice}</div>
    </div>
  </dialog>`
}
