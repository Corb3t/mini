import { html } from 'htm/preact'
import { useRef, useLayoutEffect } from 'preact/hooks'
import { useSignal } from '@preact/signals'
import { readClipboard } from './bridge.js'
import { icon } from './icons.js'
import { canControlLive, controlled, hasHeldHidKeys, isAuthFault, isUsbDetached, online } from './data/model.js'

const keyGroups = {
  'Navigation': ['Esc', 'Enter', 'Tab', 'Space', 'Backspace', 'Delete', 'Insert', 'Home', 'End', 'PageUp', 'PageDown', 'Up', 'Down', 'Left', 'Right'],
  'System': ['PrintScreen', 'CapsLock', 'Menu'],
  'Function keys': Array.from({ length: 24 }, (_, i) => 'F' + (i + 1)),
  'Letters and numbers': [...'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789']
}

function Shortcuts({ d, items, disabled, go }) {
  const custom = useSignal(!items.length)
  const combo = useSignal([])
  const key = useSignal('')
  const toggle = useRef(null)
  const picker = useRef(null)
  const modifiers = ['Ctrl', 'Alt', 'Shift', d.screen === 'mac' ? 'Cmd' : d.screen === 'windows' ? 'Win' : 'Super']
  const keys = [...modifiers.filter(m => combo.value.includes(m)), key.value]
  const send = (label, keys) => go('send', { id: d.id, label, keys })
  const switchMode = () => {
    custom.value = !custom.value
    requestAnimationFrame(() => (custom.peek() ? picker : toggle).current?.focus())
  }

  if (!custom.value) return html`<div class="keys-grid">
    ${items.map(([action, display, wire]) => html`<button type="button" class="row key-chip" key=${wire}
      disabled=${disabled} onClick=${() => send(action, wire)}>
      <span>${action}</span>
      <span class="kbd-group">${display.split(' ').map(k => html`<kbd key=${k}>${k}</kbd>`)}</span>
    </button>`)}
    <button ref=${toggle} type="button" class="control key-chip custom-keys" onClick=${switchMode}>
      Custom shortcut ${icon('right', 13)}
    </button>
  </div>`

  return html`<div class="custom-shortcut">
    <div class="row">
      ${items.length > 0 && html`<button type="button" class="link compact-btn" onClick=${switchMode}>${icon('left', 13)} Presets</button>`}
      <strong>Custom shortcut</strong>
    </div>
    <div class="row key-options">
      ${modifiers.map(m => html`<button key=${m} type="button" class="control compact-btn" aria-pressed=${combo.value.includes(m)}
        onClick=${() => { combo.value = combo.value.includes(m) ? combo.value.filter(x => x !== m) : [...combo.value, m] }}>${m}</button>`)}
      <select ref=${picker} aria-label="Shortcut key" value=${key.value} onChange=${e => { key.value = e.currentTarget.value }}>
        <option value="">Choose key</option>
        ${Object.entries(keyGroups).map(([group, options]) => html`<optgroup label=${group} key=${group}>
          ${options.map(k => html`<option value=${k} key=${k}>${k}</option>`)}
        </optgroup>`)}
      </select>
    </div>
    <div class="row">
      <span class="kbd-group" aria-live="polite">${keys.filter(Boolean).map(k => html`<kbd key=${k}>${k}</kbd>`)}</span>
      <span class="spacer"></span>
      <button type="button" class="control compact-btn" disabled=${disabled || !key.value}
        onClick=${() => send('Custom shortcut', keys.join('+').toLowerCase())}>Send shortcut</button>
    </div>
  </div>`
}

const exceedsLimit = text => text.length > 4000 || [...text].length > 2000

function inspectText(text) {
  if (exceedsLimit(text)) return 'Over 2,000 characters. Shorten the text before sending.'
  if (/[\x00-\x08\x0b-\x0c\x0e-\x1f\x7f-\x9f]/.test(text)) return 'Remove unsupported control characters before sending.'
  return ''
}

export function KeyboardTools({ d, items, busyOp, go }) {
  const draft = useSignal('')
  const masked = useSignal(false)
  const confirmed = useSignal(false)
  const reading = useSignal(false)
  const readError = useSignal('')
  const wolMac = useSignal(d.wolDevices?.[0]?.macAddress || '')
  const field = useRef(null)
  const readId = useRef(0)
  useLayoutEffect(() => () => { readId.current++ }, [])

  const canOperate = !d.isLive || (online(d) && d.tokenConfigured && !isAuthFault(d) && canControlLive(d))
  const detached = isUsbDetached(d)
  const locked = d.webUIControlActive || controlled(d)
  const blocked = !canOperate || detached || locked
  const busy = busyOp('shortcut') || busyOp('typeHid')
  const text = draft.value
  const error = inspectText(text)
  const returns = (text.match(/\n/g) || []).length
  const tabs = (text.match(/\t/g) || []).length
  const special = [returns && returns + ' × Enter', tabs && tabs + ' × Tab'].filter(Boolean).join(' and ')
  const canType = !blocked && !busy && !reading.value && !error && !readError.value && !!text && (!special || confirmed.value)
  const setText = value => {
    readId.current++
    reading.value = false
    readError.value = ''
    confirmed.value = false
    draft.value = value.replace(/\r\n?/g, '\n')
  }
  const readLocal = async () => {
    const id = ++readId.current
    reading.value = true
    const clip = await readClipboard({ forTyping: true })
    if (id !== readId.current) return
    reading.value = false
    if (clip === null || exceedsLimit(clip)) {
      readError.value = 'Clipboard exceeds 2,000 characters. Copy a smaller selection.'
    } else if (!clip) {
      readError.value = 'No clipboard text available. Copy text or paste directly into the field.'
    } else {
      setText(clip)
      field.current?.focus()
    }
  }
  const typeText = () => {
    if (!canType) return
    go('typeHid', { id: d.id, text })
    confirmed.value = false
    if (masked.value) setText('')
  }
  const onPaste = e => {
    if (masked.value && returns) {
      e.preventDefault()
      return
    }
    if (!e.clipboardData) return
    const clip = e.clipboardData.getData('text/plain')
    if (!clip) return
    e.preventDefault()
    const { selectionStart, selectionEnd } = e.currentTarget
    setText(text.slice(0, selectionStart) + clip + text.slice(selectionEnd))
    const caret = selectionStart + clip.replace(/\r\n?/g, '\n').length
    requestAnimationFrame(() => field.current?.setSelectionRange(caret, caret))
  }
  const fieldProps = {
    ref: field, 'aria-label': 'Text to type via USB HID', autoComplete: 'off', spellcheck: false,
    autoCapitalize: 'off', autoCorrect: 'off', placeholder: 'Text or command for ' + d.name,
    onInput: e => setText(e.currentTarget.value), onPaste
  }

  return html`<div class="keyboard-tools">
    ${blocked && html`<div class="warning" role="status">${icon('warn', 14)} ${!canOperate
      ? 'Reconnect with Control or Admin access to send keys.'
      : detached ? 'USB is detached. Reconnect it to send keys.'
      : 'Another session controls input. Wait for release or take control first.'}</div>`}
    <${Shortcuts} d=${d} items=${items} disabled=${blocked || busy} go=${go} />
    ${!d.isLive && d.locked && html`<button class="control compact-btn" onClick=${() => go('unlock')}>Restore demo desktop</button>`}
    <div class="row hid-heading">
      <h3>Type clipboard via USB HID</h3>
      <span class="spacer"></span>
      ${d.capsLockOn && html`<span class="caps-warn">${icon('warn', 12)} Host Caps Lock on</span>`}
      <label class="mask-toggle"><input type="checkbox" checked=${masked.value} onChange=${e => { masked.value = e.currentTarget.checked }} /> Mask</label>
    </div>
    ${masked.value
      ? html`<input ...${fieldProps} type="password" value=${returns ? '' : text} readOnly=${!!returns}
          placeholder=${returns ? 'Multiline text hidden. Unmask to edit.' : 'Masked text for ' + d.name} />`
      : html`<textarea ...${fieldProps} rows="2" value=${text}></textarea>`}
    ${(error || readError.value) && html`<p role="alert" class="warning">${error || readError.value}</p>`}
    ${!error && special && html`<div class="row hid-confirm">
      <label><input type="checkbox" checked=${confirmed.value} onChange=${e => { confirmed.value = e.currentTarget.checked }} />
        Allow ${special}. ${returns ? 'Enter can run commands.' : 'Tab can change fields.'}</label>
      ${text.endsWith('\n') && html`<button type="button" class="control compact-btn"
        onClick=${() => setText(text.slice(0, -1))}>Remove final Enter</button>`}
    </div>`}
    <div class="row hid-actions">
      <button type="button" class="control compact-btn" disabled=${reading.value} onClick=${readLocal}>${reading.value ? 'Reading…' : 'Read clipboard'}</button>
      <button type="button" class="subtle compact-btn" disabled=${!text && !readError.value} onClick=${() => { setText(''); field.current?.focus() }}>Clear</button>
      <span class="spacer"></span>
      <button type="button" class="primary compact-btn" disabled=${!canType} onClick=${typeText}>
        ${busyOp('typeHid') ? 'Typing…' : d.isLive ? 'Type keystrokes' : 'Simulate typing'}
      </button>
    </div>
    ${d.isLive && canOperate && d.guestClipboardReady && html`<div class="row key-utilities">
      <strong>Host clipboard</strong><span class="spacer"></span>
      <button class="control compact-btn" type="button" disabled=${busyOp('pullClip')} onClick=${() => go('pullHostClip', d.id)}>${busyOp('pullClip') ? 'Pulling…' : 'Copy from host'}</button>
      <button class="control compact-btn" type="button" disabled=${!text || !!error || !!readError.value || reading.value || locked || busyOp('pushClip')}
        onClick=${() => go('pushHostClip', { id: d.id, text })}>${busyOp('pushClip') ? 'Copying…' : 'Copy to host'}</button>
    </div>`}
    ${d.isLive && canOperate && !detached && html`<div class="row key-utilities">
      <button class=${'control compact-btn ' + (hasHeldHidKeys(d) ? 'warn-pill' : '')} type="button" disabled=${busyOp('releaseKeys') || d.webUIControlActive}
        onClick=${() => go('releaseKeys', d.id)}>${icon('hand', 13)} ${busyOp('releaseKeys') ? 'Releasing…' : 'Release keys'}</button>
      <span class="spacer"></span>
      <button class="control compact-btn" type="button" aria-pressed=${!!d.jigglerEnabled} disabled=${busyOp('jiggler') || locked}
        onClick=${() => go('toggleJiggler', { id: d.id, enabled: !d.jigglerEnabled })}>${d.jigglerEnabled ? 'Jiggler on' : 'Jiggler'}</button>
    </div>`}
    ${detached && canOperate && html`<div class="row key-utilities">
      <input type="text" aria-label="Wake-on-LAN target MAC" placeholder="Target MAC (AA:BB:CC:DD:EE:FF)" value=${wolMac.value} onInput=${e => { wolMac.value = e.currentTarget.value }} />
      <button class="primary compact-btn" type="button" disabled=${!wolMac.value.trim() || busyOp('wol')}
        onClick=${() => go('sendWol', { id: d.id, mac: wolMac.value.trim(), broadcast: '' })}>${icon('bolt', 13)} ${busyOp('wol') ? 'Sending…' : 'Send LAN WOL'}</button>
    </div>`}
  </div>`
}
