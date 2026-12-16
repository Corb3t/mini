const K = [
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
];

function rotr(x: number, n: number): number {
  return (x >>> n) | (x << (32 - n));
}

export function sha256Hex(input: string): string {
  const bytes = new TextEncoder().encode(input);
  const len = bytes.length;
  const totalLen = Math.ceil((len + 9) / 64) * 64;
  const buf = new Uint8Array(totalLen);
  buf.set(bytes);
  buf[len] = 0x80;
  const view = new DataView(buf.buffer);
  const bitHi = Math.floor((len * 8) / 0x100000000);
  const bitLo = (len * 8) >>> 0;
  view.setUint32(totalLen - 8, bitHi, false);
  view.setUint32(totalLen - 4, bitLo, false);

  let h0 = 0x6a09e667;
  let h1 = 0xbb67ae85;
  let h2 = 0x3c6ef372;
  let h3 = 0xa54ff53a;
  let h4 = 0x510e527f;
  let h5 = 0x9b05688c;
  let h6 = 0x1f83d9ab;
  let h7 = 0x5be0cd19;

  const w = new Uint32Array(64);
  for (let off = 0; off < totalLen; off += 64) {
    for (let i = 0; i < 16; i++) {
      w[i] = view.getUint32(off + i * 4, false);
    }
    for (let i = 16; i < 64; i++) {
      const s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >>> 3);
      const s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >>> 10);
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) >>> 0;
    }
    let a = h0;
    let b = h1;
    let c = h2;
    let d = h3;
    let e = h4;
    let f = h5;
    let g = h6;
    let h = h7;
    for (let i = 0; i < 64; i++) {
      const S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const ch = (e & f) ^ (~e & g);
      const t1 = (h + S1 + ch + K[i] + w[i]) >>> 0;
      const S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const maj = (a & b) ^ (a & c) ^ (b & c);
      const t2 = (S0 + maj) >>> 0;
      h = g;
      g = f;
      f = e;
      e = (d + t1) >>> 0;
      d = c;
      c = b;
      b = a;
      a = (t1 + t2) >>> 0;
    }
    h0 = (h0 + a) >>> 0;
    h1 = (h1 + b) >>> 0;
    h2 = (h2 + c) >>> 0;
    h3 = (h3 + d) >>> 0;
    h4 = (h4 + e) >>> 0;
    h5 = (h5 + f) >>> 0;
    h6 = (h6 + g) >>> 0;
    h7 = (h7 + h) >>> 0;
  }

  return [h0, h1, h2, h3, h4, h5, h6, h7].map(n => n.toString(16).padStart(8, "0")).join("");
}

export interface AuditEventRecord {
  seq: number;
  ageMs?: number;
  unixSec: number;
  active?: boolean;
  inFlight?: boolean;
  persisted?: boolean;
  kind?: string;
  actorType?: string;
  outcome?: string;
  status?: number;
  durMs?: number;
  reqBytes?: number;
  respBytes?: number;
  dropped?: number;
  token: string;
  agent: string;
  model: string;
  client: string;
  mcpClient: string;
  role: string;
  source: string;
  peer: string;
  tool?: string;
  target?: string;
  input: boolean;
  action: string;
  prevHash?: string;
  hash?: string;
}

export function verifyEventsChainClient(eventsNewestFirst: AuditEventRecord[]): {
  checked: number;
  intact: boolean;
  brokenSeq: number;
} {
  const ordered = [...eventsNewestFirst]
    .filter(ev => ev.hash && ev.hash.length === 64 && ev.prevHash && ev.prevHash.length === 64)
    .sort((a, b) => a.seq - b.seq);
  let prev: string | null = null;
  let checked = 0;
  for (const ev of ordered) {
    if (prev !== null && ev.prevHash !== prev) {
      return { checked, intact: false, brokenSeq: ev.seq };
    }
    prev = ev.hash ?? null;
    checked++;
  }
  return { checked, intact: true, brokenSeq: 0 };
}

function csvCell(val: string | number | boolean | undefined): string {
  const s = val === undefined ? "" : String(val);
  if (s.includes(",") || s.includes('"') || s.includes("\n")) {
    return `"${s.replaceAll('"', '""')}"`;
  }
  return s;
}

export function eventsToCsv(events: AuditEventRecord[]): string {
  const header = [
    "seq",
    "unixSec",
    "isoTime",
    "kind",
    "actorType",
    "agent",
    "model",
    "token",
    "role",
    "source",
    "peer",
    "input",
    "tool",
    "target",
    "action",
    "outcome",
    "status",
    "durMs",
    "reqBytes",
    "respBytes",
    "dropped",
    "prevHash",
    "hash",
  ].join(",");
  const rows = events.map(ev =>
    [
      ev.seq,
      ev.unixSec,
      ev.unixSec > 1_700_000_000 ? new Date(ev.unixSec * 1000).toISOString() : "",
      ev.kind ?? "",
      ev.actorType ?? "",
      ev.agent,
      ev.model,
      ev.token,
      ev.role,
      ev.source,
      ev.peer,
      ev.input,
      ev.tool ?? "",
      ev.target ?? "",
      ev.action,
      ev.outcome ?? "ok",
      ev.status ?? 200,
      ev.durMs ?? 0,
      ev.reqBytes ?? 0,
      ev.respBytes ?? 0,
      ev.dropped ?? 0,
      ev.prevHash ?? "",
      ev.hash ?? "",
    ]
      .map(csvCell)
      .join(","),
  );
  return [header, ...rows].join("\n") + "\n";
}

export function triggerTextDownload(filename: string, mime: string, content: string): void {
  const blob = new Blob([content], { type: mime });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}
