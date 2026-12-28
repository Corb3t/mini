import { html } from 'htm/preact'
import { icon } from './icons.js'
import { ViewerOverlay } from './eyes.js'
import { Feed, live, captureIds } from './feeds.js'
import { lcdReady } from './displays.js'
import {
  age,
  online,
  available,
  warning,
  status,
  platform,
  connected,
  controlled,
  personViewers,
  activeViewerEyes,
  isAuthFault,
  canControlLive,
  isUsbDetached,
  suggestedOsDisplay,
  shouldDisableLegacyOsVideo,
  isStaleLiveFrame,
  hasHeldHidKeys
} from './data/model.js'
import { hasNativeHost, openLiveWebUI } from './bridge.js'

export function Indicator({ d }) {
  return html`<span class=${'light ' + (!online(d) ? 'down' : (!available(d) || d.webUIControlActive) ? 'caution' : '')} title=${status(d)}><span class="sr">${status(d)}</span></span>`
}

export function HostFrame({ d, tag = true, showAgentRing = false, protectedScreen = false }) {
  const eyes = activeViewerEyes(d)
  const hasMcp = connected(d)
  const hasPerson = personViewers(d) > 0
  const hasControl = eyes.some(x => x.isControl)
  const ringCls = protectedScreen
    ? ''
    : (hasControl ? ' control-ring' : hasMcp ? ' mcp-ring' : hasPerson ? ' viewer-ring' : '')
  const stopDrag = e => e.preventDefault()

  if (d.isLive) {
    const needsToken = !d.tokenConfigured || d.fault === 'Needs token'
    const authErr = d.fault === 'Token invalid' || d.fault === 'API off' || d.fault === 'Insecure HTTP'
    const stale = isStaleLiveFrame(d)
    const osDisp = suggestedOsDisplay(d)
    return html`<span class=${'host-frame live-shot' + (stale ? ' faded' : '') + ringCls}>
      ${d.waking
        ? html`<span class="no-image">${icon('bolt', 25)}Negotiating HDMI EDID…</span>`
        : d.liveImage
        ? html`<img class="host-shot" src=${d.liveImage} width=${d.screenshotWidth || 1280} height=${d.screenshotHeight || 720} alt=${platform(d) + ' live screen of ' + d.name} draggable="false" onDragStart=${stopDrag} />`
        : d.isCheckingInitial
        ? html`<span class="no-image">${icon('clock', 23)}Connecting…</span>`
        : !online(d)
        ? html`<span class="no-image">${icon('cloud', 24)}Offline</span>`
        : needsToken
        ? html`<span class="no-image">${icon('keys', 22)}Setup needed</span>`
        : authErr
        ? html`<span class="no-image">${icon('warn', 23)}${d.fault}</span>`
        : d.fault === '1080p60 refused'
        ? html`<span class="no-image">${icon('monitor', 24)}1080p60 refused</span>`
        : !d.fault || d.fault === 'Busy'
        ? html`<span class="no-image">${icon('clock', 23)}Capturing preview…</span>`
        : osDisp
        ? html`<span class="no-image">${icon('monitor', 24)}${d.osServicesCaptureDisplay ? 'Display ' + d.osServicesCaptureDisplay + ' → ' + osDisp : 'Display ' + osDisp + ' ready'}</span>`
        : html`<span class="no-image">${icon('monitor', 25)}No HDMI signal</span>`}
      ${!protectedScreen && html`<${ViewerOverlay} d=${d} detailed=${showAgentRing} />`}
      ${!protectedScreen && d.fault && d.liveImage && html`<span class="reason">${icon(online(d) ? 'clock' : 'cloud', 17)} ${d.fault} · Last frame</span>`}
      ${!protectedScreen && tag && d.liveImage && html`<span class="stamp">${stale ? 'Last · ' + age(d) : age(d)}</span>`}
    </span>`
  }

  const demoScreen = d.screen === 'windows' ? './assets/pc.svg' : './assets/' + d.screen + '.svg'
  return html`<span class=${'host-frame' + (d.fault ? ' faded' : '') + ringCls}>
    ${d.waking
      ? html`<span class="no-image">${icon('bolt', 25)}Negotiating HDMI EDID…</span>`
      : d.age == null
      ? html`<span class="no-image">${icon('monitor', 27)}No HDMI signal</span>`
      : html`<img class="host-shot" src=${demoScreen} width="1280" height="720" alt=${platform(d) + ' screen of ' + d.name} draggable="false" onDragStart=${stopDrag} />`}
    <${Feed} d=${d} lcd=${false} />
    ${!protectedScreen && html`<${ViewerOverlay} d=${d} detailed=${showAgentRing} />`}
    ${d.locked && html`<span class="locked">${icon('monitor', 26)}Locked</span>`}
    ${!protectedScreen && d.fault && d.age != null && html`<span class="reason">${icon(online(d) ? 'clock' : 'cloud', 17)} ${d.fault}</span>`}
    ${!protectedScreen && tag && d.age != null && (!live.value || d.fault || captureIds.value.includes(d.id)) && html`<span class="stamp">${age(d)}</span>`}
  </span>`
}

export function Snapshot({ d, tag = true, showAgentRing = false, onCycleLcd, lcdHint }) {
  return html`<span data-shot=${d.id} class="screen pair">
    <${HostFrame} d=${d} tag=${tag} showAgentRing=${showAgentRing} />
    <span class=${'lcd-frame' + (!lcdReady(d) ? ' faded' : '') + (onCycleLcd ? ' interactive-lcd' : '')}
      onClick=${onCycleLcd ? e => { e.stopPropagation(); onCycleLcd(d.id) } : null}
      title=${onCycleLcd ? (lcdHint || 'Click to cycle physical JetKVM display page') : null}>
      <${Feed} d=${d} lcd=${true} />
    </span>
  </span>`
}

export function Actions({ d, go, pendingOps = {} }) {
  const liveNeedsAuth = d.isLive && (!d.tokenConfigured || isAuthFault(d))
  const usbDetached = isUsbDetached(d)
  const osDisp = suggestedOsDisplay(d)
  const disableLegacyOs = shouldDisableLegacyOsVideo(d)
  const busyOp = prefix => !!pendingOps[d.id + ':' + prefix]
  const liveCtrl = canControlLive(d)

  const canSendHid = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && liveCtrl && !usbDetached && !d.webUIControlActive
    : (available(d) || d.fault === 'No HDMI') && !controlled(d)

  const canOpenKeysSheet = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && (liveCtrl || d.guestClipboardReady)
    : canSendHid

  const shortcutTitle = d.isLive && d.webUIControlActive
    ? 'Operator active in Web UI (-32005) — wait 5s before sending HID input'
    : d.isLive && usbDetached
    ? 'USB detached — open for Layer-2 LAN Wake-on-LAN relay'
    : d.isLive && !liveCtrl
    ? 'Control or Admin API token required for USB HID shortcuts'
    : 'Keyboard shortcuts, USB HID paste, Release Keys & Jiggler (K)'

  return html`<div class="actions">
    ${liveNeedsAuth
      ? html`<button class="primary" onClick=${() => go('settings')} title="Connect API token (D)">${icon('keys')}Connect token</button>`
      : d.fault === '1080p60 refused'
      ? (d.tokenRole === 'Admin'
          ? html`<button class="primary" disabled=${busyOp('force1080p60')} onClick=${() => go('enable1080p60', d.id)} title="Allow 1920×1080@60 capture (encoded at 30 fps)">${icon('monitor')}${busyOp('force1080p60') ? 'Enabling…' : 'Allow 1080p60'}</button>`
          : html`<button class="primary" onClick=${() => (hasNativeHost() ? openLiveWebUI(d.id, '') : go('settings'))} title="Open Web UI or connect Admin token">${icon('launch')}Open Web UI</button>`)
      : disableLegacyOs && d.tokenRole === 'Admin'
      ? html`<button class="primary" disabled=${busyOp('osDisplay')} onClick=${() => go('setOsDisplay', { id: d.id, displayId: '', enabled: false })} title="Turn off OS Services Video so /api/screenshot works on < 0.4.7">${icon('monitor')}${busyOp('osDisplay') ? 'Switching…' : 'Use HDMI'}</button>`
      : osDisp
      ? html`<button class="primary" disabled=${busyOp('osDisplay')} onClick=${() => go('setOsDisplay', { id: d.id, displayId: d.osServicesCaptureDisplay ? '' : osDisp, enabled: true })} title="Switch OS Services capture to active host display">${icon('monitor')}${busyOp('osDisplay') ? 'Switching…' : 'Use Display ' + osDisp}</button>`
      : d.fault === 'No HDMI' && !usbDetached
      ? html`<button class="primary" disabled=${d.waking || busyOp('wake') || d.webUIControlActive || (d.isLive && !liveCtrl)} onClick=${() => go('wakeHost', d.id)} title="Send USB HID wake pulse">${icon('bolt')}${d.waking || busyOp('wake') ? 'Waking…' : 'Wake USB'}</button>`
      : html`<button class="primary" disabled=${d.isLive ? (!online(d) || d.isCheckingInitial) : !available(d)} onClick=${() => go('console')} title="Open KVM (Return)">${icon('monitor')}Open KVM</button>`}
    <button disabled=${!d.ssh && !d.guestTerminalReady} onClick=${() => go('ssh')} title="SSH in Terminal or USB OS Services shell (S)">${icon('terminal')}SSH</button>
    <button disabled=${!canOpenKeysSheet} onClick=${() => go('keys')} title=${shortcutTitle}>${icon('keys', 19)}${d.isLive && usbDetached ? 'LAN WOL' : 'Shortcuts'}</button>
    <button onClick=${() => go('settings')} title="JetKVM settings, API token & Virtual Media (D)">${icon('sliders')}Settings</button>
  </div>`
}

export function Tools({ d, go, pendingOps = {}, opErrors = {} }) {
  const mountedCount = (d.media || []).filter(m => m.mounted).length
  const resText = d.isLive ? d.resolutionLabel : (available(d) ? d.qualityLabel : '')
  const warnText = warning(d)
  const opErr = opErrors[d.id]
  const liveNeedsAuth = d.isLive && (!d.tokenConfigured || isAuthFault(d))
  return html`<section class="tools">
    <div class="target">
      <button class="device-info" onClick=${() => go('info')}>${d.name} ${icon('info', 15)}</button>
      ${!liveNeedsAuth && html`<button class=${'subtle lcd-pill ' + (d.deskCard ? 'active-pill' : '')} onClick=${() => go('lcd', d.id)} title=${d.model === 'JetKVM Mini' ? 'Configure, preview & push Mini physical screen widget (V)' : 'Inspect live JetKVM physical display snapshot (V)'}>${d.model === 'JetKVM Mini' ? 'Screen widget' : 'KVM LCD'}</button>`}
      ${hasHeldHidKeys(d) && canControlLive(d) && html`
        <button class="subtle lcd-pill warn-pill" disabled=${!!pendingOps[d.id + ':releaseKeys']} onClick=${() => go('releaseKeys', d.id)} title="Held USB HID keys detected — click to release all keys">Release keys</button>
      `}
      ${d.isLive && d.hostSessionLocked && html`<span class="subtle lcd-pill" title="Host OS screen is locked (keyboard input remains enabled to unlock)">Host locked</span>`}
      ${d.isLive && d.hostSensitiveContext && html`<span class="subtle lcd-pill warn-pill" title="Host OS reports secure input active (password field or prompt)">Secure input</span>`}
      <span class="spacer"></span>
      ${!d.isLive && controlled(d)
        ? html`<button class="link" onClick=${() => go('agents')}>Take control</button>`
        : html`<span>${platform(d)} · ${d.model}${resText ? ' · ' + resText : ''}${d.isLive && d.hostCpuPct != null ? ' · CPU ' + Math.round(d.hostCpuPct) + '%' + (d.hostMemPct != null ? ' · RAM ' + d.hostMemPct + '%' : '') : ''}${d.isLive && d.osServicesConnected ? ' · OS Svc' : ''}${d.isLive && d.tokenRole ? ' · ' + d.tokenRole : ''}${mountedCount ? ' · ISO' : ''}</span>`}
    </div>
    ${opErr
      ? html`<div class="row warning" style="margin-bottom:8px">${icon('warn')}<span>${opErr}</span><span class="spacer"></span><button class="subtle compact-btn" onClick=${() => go('clearOpError', d.id)}>Dismiss</button></div>`
      : warnText && html`<p class="warning">${icon('warn')} ${warnText}</p>`}
    ${!d.ssh && !warnText && !opErr && html`<p class="quiet">Set an SSH host in Settings to open Terminal.</p>`}
    <${Actions} d=${d} go=${go} pendingOps=${pendingOps} />
  </section>`
}
