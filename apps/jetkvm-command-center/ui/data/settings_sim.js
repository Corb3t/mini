const simStore = new Map()

const DEFAULT_EDID_PRESETS = [
  { name: '1920 × 1080 @ 60 Hz (Default)', edid: '00ffffffffffff000d840100010000001080p60' },
  { name: '1920 × 1080 @ 30 Hz (Low Bandwidth)', edid: '00ffffffffffff000d840200010000001080p30' },
  { name: '1280 × 720 @ 60 Hz (Fast Boot / BIOS)', edid: '00ffffffffffff000d84030001000000720p60' },
  { name: '2560 × 1440 @ 30 Hz (QHD)', edid: '00ffffffffffff000d840400010000001440p30' }
]

const DEFAULT_LAYOUTS = [
  { id: 'en-US', name: 'English (US)' },
  { id: 'en-GB', name: 'English (UK)' },
  { id: 'de-DE', name: 'German (QWERTZ)' },
  { id: 'fr-FR', name: 'French (AZERTY)' },
  { id: 'es-ES', name: 'Spanish' },
  { id: 'it-IT', name: 'Italian' },
  { id: 'ja-JP', name: 'Japanese (JIS)' },
  { id: 'sv-SE', name: 'Swedish' }
]

const DEFAULT_TIMEZONES = [
  'UTC',
  'America/New_York',
  'America/Chicago',
  'America/Denver',
  'America/Los_Angeles',
  'Europe/London',
  'Europe/Berlin',
  'Asia/Tokyo'
]

const VIEW_PREFS_KEY = 'jetkvm-cc-view-prefs'

export function readClientViewPrefs(deviceId) {
  const defaults = {
    videoScaling: 'fit',
    videoBrightness: 100,
    videoContrast: 100,
    videoSaturation: 100,
    hideCursor: false,
    invertScroll: false,
    scrollThrottling: 25,
    showPressedKeys: true,
    typeByCharacter: true
  }
  try {
    const raw = JSON.parse(localStorage.getItem(VIEW_PREFS_KEY) || '{}')
    return { ...defaults, ...(raw[deviceId] || {}) }
  } catch {
    return defaults
  }
}

export function writeClientViewPrefs(deviceId, patch) {
  const next = { ...readClientViewPrefs(deviceId), ...patch }
  try {
    const raw = JSON.parse(localStorage.getItem(VIEW_PREFS_KEY) || '{}')
    raw[deviceId] = next
    localStorage.setItem(VIEW_PREFS_KEY, JSON.stringify(raw))
  } catch {}
  return next
}

function seedDevice(d) {
  const isMini = d.model === 'JetKVM Mini'
  const sku = d.sku || (isMini ? (d.screen === 'mac' || d.id.includes('mini') ? 'jetkvm-mini-wireless' : 'jetkvm-mini-ethernet') : 'jetkvm-v1')
  const isWireless = sku === 'jetkvm-mini-wireless'
  const targetSys = d.screen === 'mac' ? 'macos' : d.screen === 'windows' ? 'windows' : 'linux'
  const macHex = ('A4:CF:12:99:B0:' + String(d.id.charCodeAt(0) % 90 + 10))
  const espMac = ('30:ED:A0:41:12:' + String(d.id.charCodeAt(0) % 90 + 10))
  const caps = isMini
    ? [
        'custom_edid',
        'display_quarter_turns',
        'removable_storage',
        ...(isWireless ? ['wifi'] : []),
        'domain',
        'mdns',
        'ipv6',
        'tls',
        'tailscale',
        'os_services',
        'display_buttons',
        'usb_debugging',
        'extra_hostnames',
        'storage_download',
        'display_schedule',
        'display_deck',
        'tailscale_only'
      ]
    : [
        'shell',
        'extensions',
        'usb_serial',
        'custom_edid',
        'upload_channel',
        'video_during_update',
        'http_proxy',
        'domain',
        'mdns',
        'ipv6',
        'ipv6_static',
        'tls',
        'local_loopback',
        'log_level',
        'tailscale',
        'os_services',
        'extra_hostnames',
        'storage_download',
        'tailscale_only'
      ]

  const files = (d.media || []).map((m, i) => ({
    filename: m.filename,
    size: (i === 0 ? 1850 : 740) * 1024 * 1024,
    createdAt: '2026-12-10T14:20:00Z'
  }))
  const mountedItem = (d.media || []).find(m => m.mounted)

  return {
    localAuth: { reachable: true, isSetup: true, authMode: 'password' },
    getDeviceCapabilities: caps,
    getDeviceID: 'jk-' + d.id + '-0194b2',
    getLocalVersion: {
      appVersion: d.firmware || (isMini ? '0.5.25' : '0.5.3'),
      systemVersion: isMini ? '0.5.25-esp32p4' : '0.5.3-rv1106',
      sku
    },
    getAutoUpdateState: true,
    getDevChannelState: false,
    getUpdateApiUrl: 'https://api.jetkvm.com',
    getUpdateStatus: {
      local: {
        appVersion: d.firmware || '0.5.25',
        systemVersion: isMini ? '0.5.25-esp32p4' : '0.5.3-rv1106',
        sku
      },
      remote: {
        appVersion: isMini ? '0.5.25' : '0.5.3',
        systemVersion: isMini ? '0.5.25-esp32p4' : '0.5.3-rv1106'
      },
      systemUpdateAvailable: false,
      appUpdateAvailable: false
    },
    getVideoState: {
      ready: d.fault !== 'No HDMI' && d.fault !== 'Offline',
      width: d.quality === '720p' ? 1280 : 1920,
      height: d.quality === '720p' ? 720 : 1080,
      fps: d.fps || (isMini ? 30 : 60),
      source: 'physical',
      guestTerminal: d.screen === 'mac',
      guestClipboard: d.screen === 'mac' ? { os: 'macos', read: true, write: true } : undefined,
      guestFile: d.screen === 'mac' ? { receive: true } : undefined,
      guestUpdate: d.screen === 'mac' ? { version: '0.5.25', available: false, installable: true, automatic: true } : undefined,
      osServices: d.screen === 'mac'
        ? { connected: true, video: false, sender: { version: '0.5.25', displays: ['1', '2'] } }
        : { connected: false, video: false }
    },
    getStreamQualityFactor: d.quality === '720p' ? 0.7 : 1.0,
    getSupportedVideoCodecs: ['h264', 'vp8'],
    getVideoCodecPreference: 'h264',
    getEDIDPresets: DEFAULT_EDID_PRESETS,
    getEDID: DEFAULT_EDID_PRESETS[0].edid,
    getForce1080p60Capture: true,
    getHostDisplayIdleMode: { enabled: false },
    getVideoSleepMode: { supported: true, enabled: true, duration: 300 },
    getAudioConfig: { enabled: d.screen === 'mac' || d.screen === 'windows' },
    getCameraState: { enabled: false, active: false, streaming: false, width: 1280, height: 720, fps: 30 },
    getMicrophoneState: { enabled: false, active: false, hostListening: false, playing: false },
    getOsServicesSettings: {
      video_enabled: false,
      capture_display: '',
      display_mode: 'mirror',
      resolution: '1920x1080',
      clipboard_enabled: true,
      terminal_enabled: true,
      files_enabled: true,
      accessibility_enabled: true
    },
    getUsbEmulationState: true,
    getUsbDevices: {
      keyboard: true,
      absolute_mouse: true,
      relative_mouse: true,
      mass_storage: true,
      serial_console: !isMini,
      audio: d.screen === 'mac' || d.screen === 'windows',
      microphone: false,
      camera: false
    },
    getUsbConfig: {
      configuration: 'default',
      vendor_id: '0x1d6b',
      product_id: '0x0104',
      serial_number: 'JK-' + d.id.toUpperCase(),
      manufacturer: 'JetKVM',
      product: d.model + ' Composite HID'
    },
    getJigglerState: !!d.jigglerEnabled,
    getJigglerConfig: {
      inactivity_limit_seconds: 60,
      jitter_percentage: 25,
      schedule_cron_tab: '0 9-18 * * 1-5',
      timezone: 'America/New_York'
    },
    getTimezones: DEFAULT_TIMEZONES,
    getKeyboardLayout: d.layout === 'UK' ? 'en-GB' : d.layout === 'DE' ? 'de-DE' : 'en-US',
    getKeyboardLayouts: DEFAULT_LAYOUTS,
    getKeyboardTargetSystem: targetSys,
    getKeyboardLedState: { num_lock: targetSys !== 'macos', caps_lock: false, scroll_lock: false },
    getKeyboardMacros: [
      {
        id: 'mac-1',
        name: targetSys === 'macos' ? 'Spotlight Search' : 'Ctrl + Alt + Del',
        sortOrder: 0,
        steps: [
          targetSys === 'macos'
            ? { modifiers: ['MetaLeft'], keys: ['Space'], delay: 80 }
            : { modifiers: ['ControlLeft', 'AltLeft'], keys: ['Delete'], delay: 100 }
        ]
      },
      {
        id: 'mac-2',
        name: 'BIOS Boot Menu (F12)',
        sortOrder: 1,
        steps: [{ modifiers: [], keys: ['F12'], delay: 120 }]
      }
    ],
    getVirtualMediaState: mountedItem
      ? {
          source: 'Storage',
          mode: mountedItem.filename.endsWith('.iso') ? 'CDROM' : 'Disk',
          filename: mountedItem.filename,
          url: null,
          size: 742391808
        }
      : { source: null, mode: null, filename: null, url: null, size: null },
    getStorageState: {
      initialized: true,
      cardPresent: true,
      cardGeneration: 1,
      filesystemMounted: true
    },
    getStorageSpace: {
      bytesUsed: 2684354560,
      bytesFree: 29527900160
    },
    listStorageFiles: { files },
    getStorageDownloadState: {
      status: 'idle',
      filename: '',
      size: 0,
      received: 0,
      error: ''
    },
    getDisplayRotation: { rotation: String(d.displayRotation || (isMini ? '270' : '0')) },
    getBacklightSettings: {
      max_brightness: d.backlightBrightness ?? 35,
      dim_after: 120,
      off_after: 600
    },
    getDisplayDeck: {
      revision: 1,
      customized: false,
      activeSlot: 0,
      activeView: d.screen === 'mac' ? 'pulse' : 'unraid_array_bay',
      activeTheme: 'classic',
      defaultTheme: 'classic',
      views: d.screen === 'mac'
        ? ['pulse', 'twin_dials', 'channels', 'traffic', 'agent_watch', 'mosaic', 'meticulous_machine', 'home_net_overview', 'overview']
        : ['unraid_array_bay', 'unraid_container_wall', 'home_net_overview', 'meticulous_machine', 'overview'],
      enabledFamilies: d.screen === 'mac' ? ['mac', 'network', 'meticulous'] : ['unraid', 'network', 'meticulous'],
      themes: {},
      viewOpts: {},
      options: {
        autoSwitch: true,
        portBar: 'always',
        portBarStyle: 'port_labels',
        autoCycleSec: 0,
        traceScale: '60s',
        traceRange: '60s',
        contrast: 'standard',
        eventMask: 255
      }
    },
    getDisplayScheduleTimezones: DEFAULT_TIMEZONES,
    getDisplaySchedule: {
      timezone: 'America/New_York',
      dim: { enabled: true, start: '21:00', end: '07:00' },
      off: { enabled: false, start: '23:30', end: '06:30' }
    },
    getWakeOnLanDevices: [
      { name: d.name, macAddress: macHex, broadcastIP: '192.168.1.255' }
    ],
    getActiveExtension: isMini ? '' : 'atx-power',
    getATXState: { power: true, hdd: false },
    getDCPowerState: { isOn: true, powerState: 1, restoreState: 1 },
    getSerialSettings: { baudRate: 115200, dataBits: 8, stopBits: 1, parity: 'none' },
    getNetworkState: {
      interface_name: isWireless ? 'wlan0' : 'eth0',
      hostname: d.id + '-kvm',
      mac_address: macHex,
      ipv4: d.lanIP,
      ipv4_addresses: [d.lanIP],
      ipv6_link_local: 'fe80::a6cf:12ff:fe99:b010',
      ipv6_addresses: [
        { address: 'fd7a:115c:a1e0::' + (d.id.charCodeAt(0) % 80 + 10), prefix: '64', scope: 'global', valid_lifetime: 'forever', preferred_lifetime: 'forever', flags: 0 }
      ],
      dhcp_lease: {
        ip: d.lanIP,
        netmask: '255.255.255.0',
        routers: ['192.168.1.1'],
        dns_servers: ['192.168.1.1', '1.1.1.1'],
        server_id: '192.168.1.1',
        domain: 'lan'
      }
    },
    getNetworkSettings: {
      dhcp_client: 'udhcpc',
      hostname: d.id + '-kvm',
      domain: 'lan',
      http_proxy: '',
      ipv4_mode: 'dhcp',
      ipv4_static: { address: d.lanIP, netmask: '255.255.255.0', gateway: '192.168.1.1', dns: ['1.1.1.1', '9.9.9.9'] },
      ipv6_mode: 'slaac',
      lldp_mode: 'basic',
      lldp_tx_tlvs: ['chassis', 'port', 'system'],
      mdns_mode: 'auto',
      time_sync_mode: 'ntp_and_http',
      time_sync_ntp_servers: ['time.cloudflare.com', 'pool.ntp.org'],
      time_sync_http_urls: ['http://jetkvm.com/time']
    },
    getPublicIPAddresses: [{ ip: '198.51.100.42', last_updated: '2026-12-16T18:45:00Z' }],
    getMacAddressSettings: {
      available: isMini,
      source: 'default',
      default_mac: macHex,
      espressif_mac: espMac
    },
    getWifiSettings: {
      available: isWireless,
      connected: isWireless,
      applying: false,
      switching: false,
      band: '5ghz',
      ssid: isWireless ? 'Studio-5G' : '',
      static_ssid: '',
      connect_error: '',
      channel: 149,
      rssi: -49,
      max_networks: 8,
      networks: isWireless
        ? [
            { ssid: 'Studio-5G', connected: true, secure: true },
            { ssid: 'Lab-IoT-24', connected: false, secure: true }
          ]
        : []
    },
    scanWifiNetworks: {
      scanning: false,
      networks: [
        { ssid: 'Studio-5G', rssi: -49, secure: true, saved: true },
        { ssid: 'Lab-IoT-24', rssi: -61, secure: true, saved: true },
        { ssid: 'Bench-Setup', rssi: -68, secure: true, saved: false },
        { ssid: 'Guest-Open', rssi: -77, secure: false, saved: false }
      ]
    },
    getWifiAccessPoint: {
      available: isWireless,
      enabled: false,
      active: false,
      stations: 0,
      ends_in_seconds: 0,
      ssid: 'JetKVM-' + d.id.toUpperCase(),
      password: '',
      address: '192.168.4.1',
      error: ''
    },
    getTailscaleStatus: {
      installed: true,
      running: true,
      configurable: true,
      enabled: true,
      authKeySet: true,
      loggedIn: true,
      backendState: 'Running',
      controlURL: '',
      authURL: '',
      self: {
        hostName: d.id + '-kvm',
        dnsName: d.host,
        tailscaleIPs: [d.ip],
        online: d.fault !== 'Offline',
        os: isMini ? 'esp32p4' : 'linux'
      }
    },
    getTailscaleConfig: { enabled: true, authKeySet: true, controlURL: '' },
    getTailscaleControlURL: '',
    getLocalAccess: { enabled: d.id !== 'alex', remoteSession: true },
    getTailscaleOnlyAccess: { enabled: d.id === 'alex', throughTailscale: true },
    getMqttStatus: { connected: d.id === 'alex', error: '' },
    getMqttSettings: {
      enabled: d.id === 'alex',
      broker: d.id === 'alex' ? 'mqtt://homeassistant.lan' : '',
      port: 1883,
      username: d.id === 'alex' ? 'jetkvm' : '',
      password: '',
      passwordConfigured: d.id === 'alex',
      base_topic: 'jetkvm/' + d.id,
      use_tls: false,
      tls_insecure: false,
      enable_ha_discovery: true,
      enable_actions: true,
      enable_keyboard_macros: false,
      debounce_ms: 500
    },
    getTLSState: {
      mode: 'disabled',
      certificate: '',
      privateKey: '',
      privateKeyConfigured: false
    },
    getExtraHostnames: [d.id + '-kvm.lan'],
    getLocalAuthSessionTimeout: 120,
    getCloudState: {
      connected: false,
      url: 'https://api.jetkvm.com',
      appUrl: 'https://app.jetkvm.com'
    },
    getUsbDebuggingState: { enabled: false, active: false },
    getVideoLogStatus: 'encoder=h264 profile=baseline rc=cbr drops=0',
    getDevModeState: { enabled: false },
    getSSHKeyState: '',
    getLocalLoopbackOnly: false,
    getDefaultLogLevel: 'INFO'
  }
}

function ensureSim(d) {
  if (!simStore.has(d.id)) {
    simStore.set(d.id, seedDevice(d))
  }
  return simStore.get(d.id)
}

const SIM_CATEGORY_KEYS = {
  general: ['getDeviceCapabilities', 'getDeviceID', 'getLocalVersion', 'getAutoUpdateState', 'getDevChannelState', 'getUpdateApiUrl', 'getUpdateStatus'],
  video: ['getVideoState', 'getStreamQualityFactor', 'getSupportedVideoCodecs', 'getVideoCodecPreference', 'getEDID', 'getEDIDPresets', 'getForce1080p60Capture', 'getHostDisplayIdleMode', 'getVideoSleepMode', 'getAudioConfig', 'getCameraState', 'getMicrophoneState', 'getOsServicesSettings'],
  mouse: ['getUsbDevices', 'getJigglerState', 'getJigglerConfig', 'getTimezones'],
  keyboard: ['getKeyboardLayout', 'getKeyboardLayouts', 'getKeyboardTargetSystem', 'getKeyboardLedState', 'getKeyboardMacros'],
  media: ['getVirtualMediaState', 'getStorageState', 'getStorageSpace', 'listStorageFiles', 'getStorageDownloadState'],
  'os-services': ['getVideoState', 'getOsServicesSettings', 'getStorageState'],
  hardware: ['getDisplayRotation', 'getBacklightSettings', 'getDisplayDeck', 'getDisplaySchedule', 'getDisplayScheduleTimezones', 'getUsbEmulationState', 'getUsbDevices', 'getUsbConfig', 'getWakeOnLanDevices', 'getActiveExtension', 'getATXState', 'getDCPowerState', 'getSerialSettings'],
  network: ['getNetworkState', 'getNetworkSettings', 'getMacAddressSettings', 'getWifiSettings', 'getWifiAccessPoint', 'getPublicIPAddresses'],
  tailscale: ['getTailscaleStatus', 'getTailscaleConfig', 'getTailscaleControlURL', 'getLocalAccess', 'getTailscaleOnlyAccess'],
  mqtt: ['getMqttStatus', 'getMqttSettings'],
  access: ['localAuth', 'getTLSState', 'getExtraHostnames', 'getLocalAuthSessionTimeout', 'getCloudState'],
  advanced: ['getDevChannelState', 'getUpdateApiUrl', 'getUsbEmulationState', 'getUsbDebuggingState', 'getVideoLogStatus', 'getDevModeState', 'getSSHKeyState', 'getLocalLoopbackOnly', 'getDefaultLogLevel']
}

export function getSimulatedCategory(d, category) {
  const st = ensureSim(d)
  const keys = SIM_CATEGORY_KEYS[category] || SIM_CATEGORY_KEYS.general
  const values = {}
  for (const k of keys) {
    if (st[k] !== undefined) values[k] = structuredClone(st[k])
  }
  return { id: d.id, category, values, errors: {} }
}

export function applySimulatedLocalAuth(d, op, fields = {}) {
  const st = ensureSim(d)
  if (op === 'setup') {
    st.localAuth = { reachable: true, isSetup: true, authMode: fields.mode === 'noPassword' ? 'noPassword' : 'password' }
    return { ok: true, state: structuredClone(st.localAuth), message: 'Simulated initial device setup saved' }
  }
  if (op === 'create' || op === 'update') {
    st.localAuth = { reachable: true, isSetup: true, authMode: 'password' }
    return { ok: true, state: structuredClone(st.localAuth), message: 'Simulated local device password updated' }
  }
  if (op === 'delete') {
    st.localAuth = { reachable: true, isSetup: true, authMode: 'noPassword' }
    return { ok: true, state: structuredClone(st.localAuth), message: 'Simulated local device password disabled' }
  }
  return { ok: true, state: structuredClone(st.localAuth), message: '' }
}

export function applySimulatedRpc(d, method, params = {}, patchDevice) {
  const st = ensureSim(d)
  switch (method) {
    case 'getUpdateStatus':
    case 'checkUpdateComponents':
      return { ok: true, result: structuredClone(st.getUpdateStatus) }
    case 'setAutoUpdateState':
      st.getAutoUpdateState = !!params.enabled
      break
    case 'tryUpdate':
    case 'tryUpdateComponents':
      st.getUpdateStatus.appUpdateAvailable = false
      st.getUpdateStatus.systemUpdateAvailable = false
      break
    case 'setStreamQualityFactor': {
      const f = Number(params.factor || 1)
      st.getStreamQualityFactor = f
      patchDevice?.(d.id, { quality: f < 0.85 ? '720p' : '1080p' })
      break
    }
    case 'setVideoCodecPreference':
      st.getVideoCodecPreference = String(params.codec || 'h264')
      break
    case 'setEDID':
      st.getEDID = String(params.edid || st.getEDID)
      break
    case 'setForce1080p60Capture':
      st.getForce1080p60Capture = !!params.enabled
      break
    case 'setHostDisplayIdleMode':
      st.getHostDisplayIdleMode = { enabled: !!params.enabled }
      break
    case 'setVideoSleepMode':
      st.getVideoSleepMode = { ...st.getVideoSleepMode, duration: Number(params.duration ?? 0), enabled: Number(params.duration ?? 0) > 0 }
      break
    case 'setAudioConfig':
      st.getAudioConfig = { enabled: !!params?.params?.enabled }
      st.getUsbDevices = { ...st.getUsbDevices, audio: !!params?.params?.enabled }
      break
    case 'setUsbEmulationState':
      st.getUsbEmulationState = !!params.enabled
      break
    case 'setUsbDevices':
      st.getUsbDevices = { ...st.getUsbDevices, ...(params.devices || {}) }
      break
    case 'setUsbConfig':
      st.getUsbConfig = { ...st.getUsbConfig, ...(params.usbConfig || {}) }
      break
    case 'setJigglerState':
      st.getJigglerState = !!params.enabled
      patchDevice?.(d.id, { jigglerEnabled: !!params.enabled })
      break
    case 'setJigglerConfig':
      st.getJigglerConfig = { ...st.getJigglerConfig, ...(params.jigglerConfig || {}) }
      break
    case 'setKeyboardLayout': {
      const lay = String(params.layout || 'en-US')
      st.getKeyboardLayout = lay
      patchDevice?.(d.id, { layout: lay === 'en-GB' ? 'UK' : lay === 'de-DE' ? 'DE' : 'US' })
      break
    }
    case 'setKeyboardTargetSystem':
      st.getKeyboardTargetSystem = String(params.system || 'macos')
      break
    case 'setKeyboardMacros':
      st.getKeyboardMacros = structuredClone(params?.params?.macros || [])
      break
    case 'runKeyboardMacro':
      break
    case 'checkMountUrl':
      return { ok: true, result: { usable: true, size: 854589440, reason: '' } }
    case 'mountWithHTTP':
      st.getVirtualMediaState = {
        source: 'HTTP',
        mode: params.mode || 'CDROM',
        filename: String(params.url || '').split('/').pop() || 'remote-image.iso',
        url: String(params.url || ''),
        size: 854589440
      }
      break
    case 'mountWithStorage': {
      const fname = String(params.filename || '')
      st.getVirtualMediaState = {
        source: 'Storage',
        mode: params.mode || (fname.endsWith('.iso') ? 'CDROM' : 'Disk'),
        filename: fname,
        url: null,
        size: 742391808
      }
      patchDevice?.(d.id, {
        media: (d.media || []).map(m => ({ ...m, mounted: m.filename === fname }))
      })
      break
    }
    case 'mountBuiltinInstaller':
      st.getVirtualMediaState = {
        source: 'Builtin',
        mode: 'CDROM',
        filename: 'jetkvm-os-services-installer.iso',
        url: null,
        size: 33554432
      }
      break
    case 'unmountImage':
      st.getVirtualMediaState = { source: null, mode: null, filename: null, url: null, size: null }
      patchDevice?.(d.id, {
        media: (d.media || []).map(m => ({ ...m, mounted: false }))
      })
      break
    case 'deleteStorageFile': {
      const fname = String(params.filename || '')
      st.listStorageFiles.files = st.listStorageFiles.files.filter(f => f.filename !== fname)
      patchDevice?.(d.id, {
        media: (d.media || []).filter(m => m.filename !== fname)
      })
      break
    }
    case 'startStorageDownload':
    case 'downloadToStorage': {
      const rawUrl = String(params.url || '')
      const fname = String(params.filename || rawUrl.split('/').pop() || 'downloaded-image.iso')
      if (!st.listStorageFiles.files.some(f => f.filename === fname)) {
        st.listStorageFiles.files.unshift({ filename: fname, size: 671088640, createdAt: new Date().toISOString() })
        patchDevice?.(d.id, {
          media: [{ id: fname, filename: fname, size: '640 MB', source: 'TF Card', mounted: false }, ...(d.media || [])]
        })
      }
      st.getStorageDownloadState = { status: 'done', filename: fname, size: 671088640, received: 671088640, error: '' }
      break
    }
    case 'cancelStorageDownload':
      st.getStorageDownloadState = { status: 'cancelled', filename: '', size: 0, received: 0, error: '' }
      break
    case 'formatStorage':
      st.listStorageFiles.files = []
      st.getStorageSpace = { bytesUsed: 4194304, bytesFree: 32208060416 }
      st.getVirtualMediaState = { source: null, mode: null, filename: null, url: null, size: null }
      patchDevice?.(d.id, { media: [] })
      break
    case 'setOsServicesSettings':
      st.getOsServicesSettings = { ...st.getOsServicesSettings, ...(params.settings || {}) }
      st.getVideoState = {
        ...st.getVideoState,
        source: st.getOsServicesSettings.video_enabled ? 'guest' : 'physical',
        osServices: {
          ...(st.getVideoState.osServices || {}),
          connected: true,
          video: !!st.getOsServicesSettings.video_enabled
        }
      }
      break
    case 'setDisplayRotation': {
      const rot = String(params?.params?.rotation || '270')
      st.getDisplayRotation = { rotation: rot }
      patchDevice?.(d.id, { displayRotation: rot })
      break
    }
    case 'setBacklightSettings': {
      const nextBl = { ...st.getBacklightSettings, ...(params?.params || {}) }
      st.getBacklightSettings = nextBl
      patchDevice?.(d.id, {
        backlightBrightness: nextBl.max_brightness,
        backlightDimAfter: nextBl.dim_after,
        backlightOffAfter: nextBl.off_after
      })
      break
    }
    case 'setDisplaySchedule':
      st.getDisplaySchedule = structuredClone(params?.params || st.getDisplaySchedule)
      break
    case 'setDisplayDeck': {
      const cur = st.getDisplayDeck || {}
      const p = params?.params || params || {}
      if (!p.force && Number.isInteger(p.expectedRevision) && Number.isInteger(cur.revision) && p.expectedRevision !== cur.revision) {
        return { error: { code: -32009, message: 'Deck revision changed on device' } }
      }
      if (p.reset) {
        const defViews = ['overview', 'pulse', 'array_bay', 'home_net_overview', 'meticulous_machine']
        st.getDisplayDeck = {
          ...cur,
          revision: (cur.revision || 0) + 1,
          customized: false,
          views: defViews,
          activeView: defViews[0],
          activeSlot: 0,
          activeTheme: 'classic',
          defaultTheme: 'classic',
          themes: {},
          viewOpts: {},
          enabledFamilies: ['mac', 'unraid', 'network', 'meticulous'],
          options: {
            autoSwitch: true,
            portBar: 'always',
            portBarStyle: 'port_labels',
            autoCycleSec: 0,
            traceScale: '60s',
            traceRange: '60s',
            contrast: 'standard',
            eventMask: 255
          }
        }
        break
      }
      const nextViews = Array.isArray(p.views) && p.views.length > 0 ? p.views : (cur.views || ['overview'])
      const candActive = p.activeView || cur.activeView || nextViews[0]
      const nextActive = nextViews.includes(candActive) ? candActive : nextViews[0]
      const nextThemes = p.themes ? { ...(cur.themes || {}), ...p.themes } : (cur.themes || {})
      const nextDef = p.defaultTheme || cur.defaultTheme || 'classic'
      const nextOpts = p.options ? { ...(cur.options || {}), ...p.options } : (cur.options || {})
      const nextViewOpts = p.viewOpts ? { ...(cur.viewOpts || {}), ...p.viewOpts } : (cur.viewOpts || {})
      const effTheme = nextThemes[nextActive] && nextThemes[nextActive] !== 'default'
        ? nextThemes[nextActive]
        : (nextActive.startsWith('meticulous_') && nextDef === 'classic' ? 'meticulous' : nextDef)
      st.getDisplayDeck = {
        ...cur,
        revision: (cur.revision || 0) + 1,
        customized: true,
        views: nextViews,
        activeView: nextActive,
        activeSlot: Math.max(0, nextViews.indexOf(nextActive)),
        defaultTheme: nextDef,
        themes: nextThemes,
        viewOpts: nextViewOpts,
        activeTheme: effTheme,
        options: nextOpts
      }
      break
    }
    case 'setWakeOnLanDevices':
      st.getWakeOnLanDevices = structuredClone(params?.params?.devices || [])
      patchDevice?.(d.id, { wolDevices: structuredClone(st.getWakeOnLanDevices) })
      break
    case 'setActiveExtension':
      st.getActiveExtension = String(params.extensionId || '')
      break
    case 'setATXPowerAction':
      if (params.action === 'power-long') st.getATXState = { ...st.getATXState, power: false }
      else st.getATXState = { ...st.getATXState, power: true }
      break
    case 'setDCPowerState':
      st.getDCPowerState = { ...st.getDCPowerState, isOn: !!params.enabled, powerState: params.enabled ? 1 : 0 }
      break
    case 'setDCRestoreState':
      st.getDCPowerState = { ...st.getDCPowerState, restoreState: Number(params.state ?? 1) }
      break
    case 'setSerialSettings':
      st.getSerialSettings = { ...st.getSerialSettings, ...(params.settings || {}) }
      break
    case 'setNetworkSettings':
      st.getNetworkSettings = { ...st.getNetworkSettings, ...(params.settings || {}) }
      if (params.settings?.hostname) st.getNetworkState.hostname = params.settings.hostname
      break
    case 'renewDHCPLease':
      break
    case 'getPublicIPAddresses':
      return { ok: true, result: structuredClone(st.getPublicIPAddresses) }
    case 'setMacAddressSettings':
      st.getMacAddressSettings = { ...st.getMacAddressSettings, source: params.source || 'default' }
      break
    case 'setWifiBand':
      st.getWifiSettings = { ...st.getWifiSettings, band: params.band || 'auto' }
      break
    case 'scanWifiNetworks':
      return { ok: true, result: structuredClone(st.scanWifiNetworks) }
    case 'saveWifiNetwork': {
      const ssid = String(params.ssid || '').trim()
      if (ssid) {
        const list = (st.getWifiSettings.networks || []).filter(n => n.ssid !== ssid)
        if (params.connect) {
          for (const n of list) n.connected = false
          st.getWifiSettings.ssid = ssid
          st.getWifiSettings.connected = true
        }
        list.unshift({ ssid, connected: !!params.connect, secure: !!params.password })
        st.getWifiSettings.networks = list
      }
      break
    }
    case 'connectWifiNetwork': {
      const ssid = String(params.ssid || '')
      st.getWifiSettings.ssid = ssid
      st.getWifiSettings.connected = true
      st.getWifiSettings.networks = (st.getWifiSettings.networks || []).map(n => ({ ...n, connected: n.ssid === ssid }))
      break
    }
    case 'removeWifiNetwork': {
      const ssid = String(params.ssid || '')
      st.getWifiSettings.networks = (st.getWifiSettings.networks || []).filter(n => n.ssid !== ssid)
      break
    }
    case 'setWifiAccessPoint':
      st.getWifiAccessPoint = { ...st.getWifiAccessPoint, enabled: !!params.enabled, active: !!params.enabled }
      break
    case 'setTailscaleConfig':
      st.getTailscaleConfig = { ...st.getTailscaleConfig, enabled: !!params.enabled, authKeySet: st.getTailscaleConfig.authKeySet || !!params.authKey }
      st.getTailscaleStatus = { ...st.getTailscaleStatus, enabled: !!params.enabled, running: !!params.enabled, loggedIn: !!params.enabled }
      break
    case 'setTailscaleControlURL':
      st.getTailscaleControlURL = String(params.controlURL || '')
      st.getTailscaleStatus = { ...st.getTailscaleStatus, controlURL: String(params.controlURL || '') }
      break
    case 'setLocalAccess':
      st.getLocalAccess = { enabled: !!params.enabled, remoteSession: true }
      st.getTailscaleOnlyAccess = { enabled: !params.enabled, throughTailscale: true }
      patchDevice?.(d.id, { tailscaleOnlyEnabled: !params.enabled })
      break
    case 'setTailscaleOnlyAccess':
      st.getLocalAccess = { enabled: !params.enabled, remoteSession: true }
      st.getTailscaleOnlyAccess = { enabled: !!params.enabled, throughTailscale: true }
      patchDevice?.(d.id, { tailscaleOnlyEnabled: !!params.enabled })
      break
    case 'logoutTailscale':
      st.getTailscaleStatus = { ...st.getTailscaleStatus, loggedIn: false, backendState: 'NeedsLogin', authURL: 'https://login.tailscale.com/a/demo-' + d.id }
      break
    case 'setMqttSettings':
      st.getMqttSettings = {
        ...st.getMqttSettings,
        ...(params.settings || {}),
        passwordConfigured: st.getMqttSettings.passwordConfigured || !!(params.settings || {}).password,
        password: ''
      }
      st.getMqttStatus = { connected: !!st.getMqttSettings.enabled && !!st.getMqttSettings.broker, error: '' }
      break
    case 'testMqttConnection':
      return { ok: true, result: { success: !!(params.settings?.broker || st.getMqttSettings.broker), error: '' } }
    case 'setTLSState':
      st.getTLSState = {
        mode: params?.state?.mode || 'disabled',
        certificate: params?.state?.certificate || '',
        privateKey: '',
        privateKeyConfigured: !!(params?.state?.privateKey || st.getTLSState.privateKeyConfigured)
      }
      break
    case 'setExtraHostnames':
      st.getExtraHostnames = [...(params.hostnames || [])]
      break
    case 'setLocalAuthSessionTimeout':
      st.getLocalAuthSessionTimeout = Number(params.timeoutMinutes ?? 0)
      break
    case 'setCloudUrl':
      st.getCloudState = { ...st.getCloudState, url: params.apiUrl || st.getCloudState.url, appUrl: params.appUrl || st.getCloudState.appUrl }
      break
    case 'deregisterDevice':
      st.getCloudState = { ...st.getCloudState, connected: false }
      break
    case 'setDevChannelState':
      st.getDevChannelState = !!params.enabled
      break
    case 'setUpdateApiUrl':
      st.getUpdateApiUrl = String(params.url || 'https://api.jetkvm.com')
      break
    case 'setDevModeState':
      st.getDevModeState = { enabled: !!params.enabled }
      break
    case 'setSSHKeyState':
      st.getSSHKeyState = String(params.sshKey || '')
      break
    case 'setLocalLoopbackOnly':
      st.getLocalLoopbackOnly = !!params.enabled
      break
    case 'setDefaultLogLevel':
      st.getDefaultLogLevel = String(params.level || 'INFO')
      break
    default:
      break
  }
  return { ok: true, result: {} }
}
