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
  let prevSeq = 0;
  let checked = 0;
  for (const ev of ordered) {
    if (prev !== null && ev.seq === prevSeq + 1 && ev.prevHash !== prev) {
      return { checked, intact: false, brokenSeq: ev.seq };
    }
    prev = ev.hash ?? null;
    prevSeq = ev.seq;
    checked++;
  }
  return { checked, intact: true, brokenSeq: 0 };
}

function csvCell(val: string | number | boolean | undefined): string {
  const raw = val === undefined ? "" : String(val);
  const s = /^[=+\-@\t\r]/.test(raw) ? `'${raw}` : raw;
  if (s.includes(",") || s.includes('"') || s.includes("\n") || s.includes("\r")) {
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
