import { html } from 'htm/preact'
import { icon } from '../icons.js'
import { Indicator, Snapshot, Tools } from '../views.js'
import { Hardware, hardware } from '../hardware.js'
import { connected, isAuthFault, platform, viewerSummaryText } from '../data/model.js'

export function render(node, { rows, d, pendingOps, opErrors }, go) {
  return html`<div class="scroll grid pairs" data-point="snapshot" aria-label="KVM snapshots">
    ${rows.map(x => {
      const vSum = viewerSummaryText(x)
      const baseMeta = hardware(x) + ' · ' + platform(x) + ' · ' + x.model
      return html`<div class="tile" key=${x.id}>
      <button class="pick" data-unit=${x.id} title=${x.name + ' · ' + baseMeta + (vSum ? ' · ' + vSum : '')} aria-description=${baseMeta + ' · ' + (x.fault || 'Online') + (vSum ? ' · ' + vSum : '')} aria-pressed=${x.id === d.id}
        onClick=${e => {
          const lcdEl = (x.isLive || x.model === 'JetKVM Mini') ? e.currentTarget.querySelector('.lcd-frame') : null
          const box = lcdEl && e.detail > 0 ? lcdEl.getBoundingClientRect() : null
          if (box && e.clientX >= box.left && e.clientX <= box.right && e.clientY >= box.top && e.clientY <= box.bottom) {
            go('lcd', x.id)
            return
          }
          if (x.id === d.id && x.isLive && (!x.tokenConfigured || isAuthFault(x))) {
            go('settings', x.id)
            return
          }
          go('select', x.id)
        }} onDblClick=${() => go(x.isLive && (!x.tokenConfigured || isAuthFault(x)) ? 'settings' : 'console', x.id)}>
        <${Snapshot} d=${x} onCycleLcd=${(x.isLive || x.model === 'JetKVM Mini') ? id => go('lcd', id) : null} lcdHint=${x.model === 'JetKVM Mini' ? 'Configure, preview & push Mini physical screen widget (V)' : 'Inspect JetKVM physical display (V)'} />
        ${x.id === d.id && html`<span class="bezel" aria-hidden="true"></span>`}
        <span class="identity">
          <span class="identity-text">
            <span class="name"><span class="sr">Select </span><${Indicator} d=${x} /><span class="name-label">${x.name}</span>${connected(x) && icon('mcp', 14)}</span>
            <span class="machine"><${Hardware} d=${x} /><span class="platform">${platform(x)}</span></span>
          </span>
        </span>
      </button>
      <button class="enlarge" title=${'Open ' + x.name + ' KVM console'} aria-label=${'Open ' + x.name + ' KVM console'} onClick=${() => go('console', x.id)}>${icon('expand', 15)}</button>
    </div>`
    })}
  </div>
  <div data-point="target"><${Tools} d=${d} go=${go} pendingOps=${pendingOps} opErrors=${opErrors} /></div>`
}
