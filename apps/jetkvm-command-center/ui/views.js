import { html } from 'htm/preact'
import { icon } from './icons.js'
import { Feed, live, captureIds } from './feeds.js'
import { lcdReady } from './displays.js'
import { age, online, available, warning, status, platform, connected, controlled, isAuthFault, isUsbDetached, suggestedOsDisplay } from './data/model.js'
import { hasNativeHost } from './bridge.js'

export function Indicator({ d }) {
  return html`<span class=${'light ' + (!online(d) ? 'down' : !available(d) ? 'caution' : '')} title=${status(d)} aria-hidden="true"></span><span class="sr">${status(d)} </span>`
}

function HostFrame({ d, tag, showAgentRing, priority = true }) {
  const prio = priority ? 'high' : 'low'
  const loadMode = priority || hasNativeHost() ? 'eager' : 'lazy'
  if (d.isLive) {
    const needsToken = !d.tokenConfigured || d.fault === 'Needs token'
    const authErr = d.fault === 'Token invalid' || d.fault === 'API off'
    return html`<span class=${'host-frame' + (d.fault && d.liveImage ? ' faded' : '')}>
      ${d.waking
        ? html`<span class="no-image">${icon('bolt', 25)}Negotiating HDMI EDID…</span>`
        : d.liveImage
        ? html`<img width="1280" height="720" fetchpriority=${prio} loading=${loadMode} src=${d.liveImage} alt=${platform(d) + ' live screen of ' + d.name} draggable="false" />`
        : !online(d)
        ? html`<span class="no-image">${icon('cloud', 24)}Offline</span>`
        : needsToken
        ? html`<span class="no-image">${icon('keys', 23)}API token needed</span>`
        : authErr
        ? html`<span class="no-image">${icon('warn', 23)}${d.fault}</span>`
        : html`<span class="no-image">${icon('monitor', 25)}No HDMI signal</span>`}
      ${d.fault && d.liveImage && html`<span class="reason">${icon(online(d) ? 'clock' : 'cloud', 17)} ${d.fault}</span>`}
      ${tag && d.liveImage && html`<span class="stamp">${age(d)}</span>`}
    </span>`
  }

  const agentActive = showAgentRing && connected(d)
  const lastTool = d.agent === 'Codex' ? 'screenshot' : 'zoom'
  const demoScreen = d.screen === 'windows' ? './assets/pc.svg' : './assets/' + d.screen + '.svg'
  return html`<span class=${'host-frame' + (d.fault ? ' faded' : '') + (agentActive ? ' mcp-ring' : '')}>
    ${d.waking
      ? html`<span class="no-image">${icon('bolt', 25)}Negotiating HDMI EDID…</span>`
      : d.age == null
      ? html`<span class="no-image">${icon('monitor', 27)}No HDMI signal</span>`
      : html`<img width="1280" height="720" fetchpriority=${prio} loading=${loadMode} src=${demoScreen} alt=${platform(d) + ' screen of ' + d.name} draggable="false" />`}
    <${Feed} d=${d} lcd=${false} />
    ${agentActive && html`<span class=${'mcp-banner' + (controlled(d) ? ' control-mode' : '')}>
      ${icon('mcp', 12)} ${d.agent} · ${d.taken ? 'Input paused' : lastTool}
    </span>`}
    ${d.locked && html`<span class="locked">${icon('monitor', 26)}Locked</span>`}
    ${d.fault && d.age != null && html`<span class="reason">${icon(online(d) ? 'clock' : 'cloud', 17)} ${d.fault}</span>`}
    ${tag && d.age != null && (!live.value || d.fault || captureIds.value.includes(d.id)) && html`<span class="stamp">${age(d)}</span>`}
  </span>`
}

export function Snapshot({ d, tag = true, showAgentRing = false, priority = true, onCycleLcd, lcdHint }) {
  return html`<span data-shot=${d.id} class="screen pair">
    <${HostFrame} d=${d} tag=${tag} showAgentRing=${showAgentRing} priority=${priority} />
    <span class=${'lcd-frame' + (!lcdReady(d) ? ' faded' : '') + (onCycleLcd ? ' interactive-lcd' : '')}
      onClick=${onCycleLcd ? e => { e.stopPropagation(); onCycleLcd(d.id) } : null}
      title=${onCycleLcd ? (lcdHint || 'Click to cycle physical JetKVM display page') : null}>
      <${Feed} d=${d} lcd=${true} />
    </span>
  </span>`
}

export function Actions({ d, go }) {
  const liveNeedsAuth = d.isLive && (!d.tokenConfigured || isAuthFault(d))
  const usbDetached = isUsbDetached(d)
  const osDisp = suggestedOsDisplay(d)
  const canSendHid = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && d.tokenRole !== 'View' && !usbDetached
    : (available(d) || d.fault === 'No HDMI') && !controlled(d)

  const canOpenKeysSheet = d.isLive
    ? online(d) && d.tokenConfigured && !isAuthFault(d) && (d.tokenRole !== 'View' || d.guestClipboardReady)
    : canSendHid

  const shortcutTitle = d.isLive && usbDetached
    ? 'USB detached — open for Layer-2 LAN Wake-on-LAN relay'
    : d.isLive && d.tokenRole === 'View'
    ? 'Control or Admin API token required for USB HID shortcuts'
    : 'Keyboard shortcuts, USB HID paste & Jiggler (K)'

  return html`<div class="actions">
    ${liveNeedsAuth
      ? html`<button class="primary" onClick=${() => go('settings')} title="Configure API token (D)">${icon('keys')}Connect token</button>`
      : osDisp
      ? html`<button class="primary" onClick=${() => go('setOsDisplay', { id: d.id, displayId: osDisp, enabled: true })} title="Switch OS Services capture to active host display">${icon('monitor')}Use Display ${osDisp}</button>`
      : d.fault === 'No HDMI' && !usbDetached
      ? html`<button class="primary" disabled=${d.waking || (d.isLive && d.tokenRole === 'View')} onClick=${() => go('wakeHost', d.id)} title="Send USB HID wake pulse">${icon('bolt')}${d.waking ? 'Waking…' : 'Wake USB'}</button>`
      : html`<button class="primary" disabled=${d.isLive ? !online(d) : !available(d)} onClick=${() => go('console')} title="Open KVM (Return)">${icon('monitor')}Open KVM</button>`}
    <button disabled=${!d.ssh && !d.guestTerminalReady} onClick=${() => go('ssh')} title="SSH in Terminal or USB OS Services shell (S)">${icon('terminal')}SSH</button>
    <button disabled=${!canOpenKeysSheet} onClick=${() => go('keys')} title=${shortcutTitle}>${icon('keys', 19)}${d.isLive && usbDetached ? 'LAN WOL' : 'Shortcuts'}</button>
    <button onClick=${() => go('settings')} title="JetKVM settings, API token & Virtual Media (D)">${icon('sliders')}Settings</button>
  </div>`
}

export function Tools({ d, go }) {
  const mountedCount = (d.media || []).filter(m => m.mounted).length
  const resText = d.isLive ? d.resolutionLabel : (available(d) ? d.qualityLabel : '')
  return html`<section class="tools">
    <div class="target">
      <button class="device-info" onClick=${() => go('info')}>${d.name} ${icon('info', 15)}</button>
      <button class="subtle lcd-pill" onClick=${() => go('lcd', d.id)} title="Inspect live JetKVM physical display snapshot (V)">KVM LCD</button>
      <span class="spacer"></span>
      ${controlled(d)
        ? html`<button class="link" onClick=${() => go('agents')}>Take control</button>`
        : html`<span>${platform(d)} · ${d.model}${resText ? ' · ' + resText : ''}${d.isLive && d.osServicesConnected ? ' · OS Svc' : ''}${d.isLive && d.tokenRole ? ' · ' + d.tokenRole : ''}${mountedCount ? ' · ISO' : ''}</span>`}
    </div>
    ${d.fault && html`<p class="warning">${icon('warn')} ${warning(d)}</p>`}
    ${!d.ssh && !d.fault && html`<p class="quiet">Set an SSH host in Settings to open Terminal.</p>`}
    <${Actions} d=${d} go=${go} />
  </section>`
}
