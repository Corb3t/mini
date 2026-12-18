import { lazy, Suspense, useEffect, useRef, useState } from "react";
import { LuActivity, LuArrowDown, LuArrowUp, LuHardDrive, LuShieldCheck } from "react-icons/lu";

import { useConnectionStatsStore } from "@/connection/store";
import { cx } from "@/cva.config";
import type { AuditEventRecord } from "@/utils/auditChain";
import type {
  ActivityActorRollup,
  ActivityMinuteBucket,
  ActivityTotals,
} from "@components/AuditConsoleModal";
import { ModelAgentIcon, ViewerSourceIcon } from "@components/ModelAgentIcon";
import { useAgentStore, useRTCStore } from "@hooks/stores";
import { JsonRpcResponse, useJsonRpc } from "@hooks/useJsonRpc";

const AuditConsoleModal = lazy(() => import("@components/AuditConsoleModal"));

interface ActivityViewer {
  connected: boolean;
  source: string;
  peer: string;
  connectedMs: number;
}

interface ActivityNetwork {
  txBps: number;
  rxBps: number;
  udpTxBps?: number;
  udpRxBps?: number;
  apiTxBps?: number;
  apiRxBps?: number;
  udpTxBytes?: number;
  udpRxBytes?: number;
  apiTxBytes?: number;
  apiRxBytes?: number;
}

interface ActivityStorageAudit {
  cardAvailable: boolean;
  enabled: boolean;
  fileBytes?: number;
  flushedLines?: number;
  pendingBytes?: number;
  segments?: number;
  headSeq?: number;
  headHash?: string;
  droppedLines?: number;
  path?: string;
}

type ActivityAgentEvent = AuditEventRecord;

interface ActivityStateResult {
  viewer: ActivityViewer;
  network: ActivityNetwork;
  storageAudit: ActivityStorageAudit;
  totals?: ActivityTotals;
  actors?: ActivityActorRollup[];
  series60s?: [number, number, number, number][];
  series60m?: ActivityMinuteBucket[];
  lastAgent?: string;
  lastModel?: string;
  agents: ActivityAgentEvent[];
}

function formatRate(bps: number): string {
  if (!Number.isFinite(bps) || bps <= 0) return "0 bps";
  if (bps >= 1_000_000) return `${(bps / 1_000_000).toFixed(1)} Mbps`;
  if (bps >= 1_000) return `${Math.round(bps / 1_000)} kbps`;
  return `${Math.round(bps)} bps`;
}

function formatBytes(bytes: number | undefined): string {
  if (!bytes || !Number.isFinite(bytes) || bytes <= 0) return "0 B";
  if (bytes >= 1_073_741_824) return `${(bytes / 1_073_741_824).toFixed(2)} GB`;
  if (bytes >= 1_048_576) return `${(bytes / 1_048_576).toFixed(1)} MB`;
  if (bytes >= 1_024) return `${(bytes / 1_024).toFixed(1)} KB`;
  return `${Math.round(bytes)} B`;
}

function formatDuration(ms: number): string {
  if (!ms || ms < 1000) return "just now";
  const sec = Math.floor(ms / 1000);
  if (sec < 60) return `${sec}s`;
  const min = Math.floor(sec / 60);
  if (min < 60) return `${min}m`;
  return `${Math.floor(min / 60)}h ${min % 60}m`;
}

function formatSourceLabel(source: string): string {
  if (source === "tailscale") return "Tailscale";
  if (source === "cloud") return "Cloud";
  if (source === "hotspot") return "Hotspot";
  if (source === "lan") return "LAN";
  return "Connected";
}

function formatEventTime(ev: ActivityAgentEvent): string {
  if (ev.inFlight) return "live";
  if (ev.ageMs && ev.ageMs > 0) return `${formatDuration(ev.ageMs)} ago`;
  if (ev.unixSec > 1_700_000_000) {
    return new Date(ev.unixSec * 1000).toLocaleTimeString([], {
      hour: "2-digit",
      minute: "2-digit",
    });
  }
  return ev.persisted ? "saved" : "recent";
}

export default function ActivityStatusBar() {
  const { send } = useJsonRpc();
  const connected = useRTCStore(state => state.peerConnectionState === "connected");
  const { activity: liveAgent, active: liveAgentActive, controlling } = useAgentStore();
  const fallbackKbps = useConnectionStatsStore(state => state.points.at(-1)?.kbps ?? null);

  const [state, setState] = useState<ActivityStateResult | null>(null);
  const [supported, setSupported] = useState(true);
  const [openPanel, setOpenPanel] = useState<"net" | "agents" | null>(null);
  const [consoleOpen, setConsoleOpen] = useState(false);
  const rootRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (!connected || !supported) return;
    let cancelled = false;
    const lite = openPanel === null;
    const poll = () => {
      if (typeof document !== "undefined" && document.visibilityState === "hidden") {
        return;
      }
      send("getActivityState", lite ? { lite: true } : {}, (resp: JsonRpcResponse) => {
        if (cancelled) return;
        if ("error" in resp) {
          if (resp.error.code === -32601) setSupported(false);
          return;
        }
        if (resp.result && typeof resp.result === "object") {
          const incoming = resp.result as ActivityStateResult;
          setState(prev =>
            lite && prev
              ? {
                  ...prev,
                  ...incoming,
                  network: { ...prev.network, ...incoming.network },
                  storageAudit: { ...prev.storageAudit, ...incoming.storageAudit },
                  totals: incoming.totals ?? prev.totals,
                  actors: incoming.actors ?? prev.actors,
                  series60s: incoming.series60s ?? prev.series60s,
                  series60m: incoming.series60m ?? prev.series60m,
                }
              : incoming,
          );
        }
      });
    };
    poll();
    const timer = setInterval(poll, 2000);
    return () => {
      cancelled = true;
      clearInterval(timer);
    };
  }, [connected, supported, send, openPanel]);

  useEffect(() => {
    if (!connected || !supported || !consoleOpen) return;
    let cancelled = false;
    send("getActivityState", {}, (resp: JsonRpcResponse) => {
      if (cancelled || "error" in resp) return;
      if (resp.result && typeof resp.result === "object") {
        setState(resp.result as ActivityStateResult);
      }
    });
    return () => {
      cancelled = true;
    };
  }, [connected, supported, send, consoleOpen]);

  useEffect(() => {
    if (!openPanel) return;
    const onPointerDown = (event: MouseEvent) => {
      if (rootRef.current && !rootRef.current.contains(event.target as Node)) {
        setOpenPanel(null);
      }
    };
    document.addEventListener("mousedown", onPointerDown);
    return () => document.removeEventListener("mousedown", onPointerDown);
  }, [openPanel]);

  const txBps = state?.network.txBps ?? (fallbackKbps !== null ? fallbackKbps * 1000 : 0);
  const rxBps = state?.network.rxBps ?? 0;

  const activeAgents = (state?.agents ?? []).filter(ev => ev.active);
  const distinctActiveAgents = (() => {
    const seen = new Map<string, ActivityAgentEvent>();
    for (const ev of activeAgents) {
      const name = (ev.agent || ev.token || "").toLowerCase();
      const model = (ev.model || "").toLowerCase();
      const key = `${name}|${model}`;
      const existing = seen.get(key);
      if (!existing) {
        seen.set(key, ev);
      } else if ((ev.input && !existing.input) || (ev.inFlight && !existing.inFlight)) {
        seen.set(key, {
          ...existing,
          input: existing.input || ev.input,
          inFlight: existing.inFlight || ev.inFlight,
        });
      }
    }
    return [...seen.values()].sort((a, b) => {
      const pa = (a.input && a.role !== "view" ? 2 : 0) + (a.inFlight ? 1 : 0);
      const pb = (b.input && b.role !== "view" ? 2 : 0) + (b.inFlight ? 1 : 0);
      return pb - pa;
    });
  })();

  const latestEvent = state?.agents[0] ?? null;
  const lastActorName = latestEvent?.agent || latestEvent?.token || state?.lastAgent || "";
  const lastActorModel = latestEvent?.model || state?.lastModel || "";
  const primaryActive = distinctActiveAgents[0] ?? null;
  const activeActorName = liveAgentActive
    ? liveAgent?.agent || liveAgent?.token || ""
    : primaryActive?.agent || primaryActive?.token || "";
  const activeActorModel = liveAgentActive ? liveAgent?.model || "" : primaryActive?.model || "";
  const hasActiveAgent = activeActorName.length > 0;
  const isControl = liveAgentActive
    ? controlling
    : distinctActiveAgents.some(ev => ev.input && ev.role !== "view");

  const viewerSource = state?.viewer.connected ? formatSourceLabel(state.viewer.source) : null;
  const extraActiveAgents = Math.max(0, distinctActiveAgents.length - 1);
  const primaryLabel = activeActorModel || activeActorName;
  const viewerSummary = hasActiveAgent
    ? viewerSource
      ? extraActiveAgents > 0
        ? `You + ${primaryLabel} +${extraActiveAgents}`
        : `You + ${primaryLabel}`
      : extraActiveAgents > 0
        ? `${primaryLabel} +${extraActiveAgents}`
        : `${activeActorName}${activeActorModel ? ` (${activeActorModel})` : ""}`
    : viewerSource
      ? `You (${viewerSource})`
      : lastActorName
        ? `Last: ${lastActorName}`
        : "Idle";

  return (
    <div ref={rootRef} className="relative flex items-center gap-x-1.5 pl-1">
      <button
        type="button"
        onClick={() => setOpenPanel(p => (p === "net" ? null : "net"))}
        className={cx(
          "flex shrink-0 cursor-pointer items-center gap-x-1 rounded-xs px-1.5 py-0.5 text-xs tabular-nums transition-colors",
          "hover:bg-slate-800/10 dark:hover:bg-slate-300/10",
          openPanel === "net" && "bg-slate-800/10 dark:bg-slate-300/15",
        )}
        title="JetKVM network activity and MicroSD audit status"
      >
        <LuActivity className="h-3.5 w-3.5 text-emerald-600 dark:text-emerald-400" />
        <span className="inline-flex items-center gap-x-0.5">
          <LuArrowUp className="h-3 w-3 text-emerald-600 dark:text-emerald-400" />
          {formatRate(txBps)}
        </span>
        <span className="text-slate-400 dark:text-slate-500">/</span>
        <span className="inline-flex items-center gap-x-0.5">
          <LuArrowDown className="h-3 w-3 text-sky-600 dark:text-sky-400" />
          {formatRate(rxBps)}
        </span>
      </button>

      <button
        type="button"
        onClick={() => setOpenPanel(p => (p === "agents" ? null : "agents"))}
        className={cx(
          "flex shrink-0 cursor-pointer items-center gap-x-1.5 rounded-xs px-1.5 py-0.5 text-xs transition-colors",
          "hover:bg-slate-800/10 dark:hover:bg-slate-300/10",
          openPanel === "agents" && "bg-slate-800/10 dark:bg-slate-300/15",
        )}
        title="Active viewers and MCP agent history"
      >
        <span className="inline-flex shrink-0 items-center gap-x-0.5">
          {viewerSource && (
            <ViewerSourceIcon source={state?.viewer.source} className="h-3.5 w-3.5 shrink-0" />
          )}
          {hasActiveAgent ? (
            distinctActiveAgents.length > 0 ? (
              distinctActiveAgents
                .slice(0, viewerSource ? 2 : 3)
                .map(ev => (
                  <ModelAgentIcon
                    key={`${ev.agent}-${ev.model}-${ev.token}`}
                    model={ev.model}
                    agent={ev.agent || ev.token}
                    className="h-3.5 w-3.5 shrink-0"
                  />
                ))
            ) : (
              <ModelAgentIcon
                model={activeActorModel}
                agent={activeActorName}
                className="h-3.5 w-3.5 shrink-0"
              />
            )
          ) : !viewerSource && lastActorName ? (
            <ModelAgentIcon
              model={lastActorModel}
              agent={lastActorName}
              className="h-3.5 w-3.5 shrink-0 opacity-80"
            />
          ) : !viewerSource ? (
            <ViewerSourceIcon source={state?.viewer.source} className="h-3.5 w-3.5 shrink-0" />
          ) : null}
        </span>
        <span className="max-w-[200px] truncate font-medium">{viewerSummary}</span>
        {hasActiveAgent && (
          <span
            className={cx(
              "rounded-xs px-1 py-0 text-[10px] font-semibold uppercase",
              isControl
                ? "bg-violet-100 text-violet-800 dark:bg-violet-900/60 dark:text-violet-200"
                : "bg-sky-100 text-sky-800 dark:bg-sky-900/60 dark:text-sky-200",
            )}
          >
            {isControl ? "Control" : "View"}
          </span>
        )}
      </button>

      {openPanel === "net" && (
        <div className="absolute bottom-full left-0 z-40 mb-1.5 w-72 rounded-md border border-slate-800/20 bg-white p-3 text-xs text-slate-800 shadow-lg dark:border-slate-300/20 dark:bg-slate-900 dark:text-slate-200">
          <div className="mb-2 flex items-center justify-between font-semibold">
            <span>JetKVM Network Activity</span>
            <span className="font-normal text-slate-500 dark:text-slate-400">Live 1 Hz</span>
          </div>
          <div className="space-y-1.5 tabular-nums">
            <div className="flex justify-between">
              <span className="text-slate-500 dark:text-slate-400">Total TX / RX</span>
              <span className="inline-flex items-center gap-x-1">
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowUp className="h-3 w-3 text-emerald-600 dark:text-emerald-400" />
                  {formatRate(txBps)}
                </span>
                <span className="text-slate-400 dark:text-slate-500">/</span>
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowDown className="h-3 w-3 text-sky-600 dark:text-sky-400" />
                  {formatRate(rxBps)}
                </span>
              </span>
            </div>
            <div className="flex justify-between">
              <span className="text-slate-500 dark:text-slate-400">WebRTC UDP</span>
              <span className="inline-flex items-center gap-x-1">
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowUp className="h-3 w-3 text-emerald-600 dark:text-emerald-400" />
                  {formatBytes(state?.network.udpTxBytes)}
                </span>
                <span className="text-slate-400 dark:text-slate-500">/</span>
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowDown className="h-3 w-3 text-sky-600 dark:text-sky-400" />
                  {formatBytes(state?.network.udpRxBytes)}
                </span>
              </span>
            </div>
            <div className="flex justify-between">
              <span className="text-slate-500 dark:text-slate-400">MCP / HTTP API</span>
              <span className="inline-flex items-center gap-x-1">
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowUp className="h-3 w-3 text-emerald-600 dark:text-emerald-400" />
                  {formatBytes(state?.network.apiTxBytes)}
                </span>
                <span className="text-slate-400 dark:text-slate-500">/</span>
                <span className="inline-flex items-center gap-x-0.5">
                  <LuArrowDown className="h-3 w-3 text-sky-600 dark:text-sky-400" />
                  {formatBytes(state?.network.apiRxBytes)}
                </span>
              </span>
            </div>
          </div>
          <div className="mt-2.5 flex items-center justify-between border-t border-slate-800/15 pt-2 dark:border-slate-300/15">
            <span className="flex items-center gap-x-1 text-slate-500 dark:text-slate-400">
              <LuHardDrive className="h-3.5 w-3.5" />
              MicroSD Audit
            </span>
            <span className="font-medium">
              {state?.storageAudit.cardAvailable
                ? `${formatBytes(state.storageAudit.fileBytes)} logged`
                : "RAM only"}
            </span>
          </div>
          {state?.storageAudit.cardAvailable && state.storageAudit.path && (
            <div className="mt-1 truncate text-[11px] text-slate-500 dark:text-slate-400">
              {state.storageAudit.path}
            </div>
          )}
          <button
            type="button"
            onClick={() => {
              setOpenPanel(null);
              setConsoleOpen(true);
            }}
            className="mt-2.5 flex w-full cursor-pointer items-center justify-center gap-x-1.5 rounded-sm bg-slate-900 px-2 py-1.5 font-medium text-white hover:bg-slate-800 dark:bg-slate-100 dark:text-slate-900 dark:hover:bg-slate-200"
          >
            <LuShieldCheck className="h-3.5 w-3.5" />
            Open Audit & Traffic Console
          </button>
        </div>
      )}

      {openPanel === "agents" && (
        <div className="absolute bottom-full left-0 z-40 mb-1.5 w-88 rounded-md border border-slate-800/20 bg-white p-3 text-xs text-slate-800 shadow-lg dark:border-slate-300/20 dark:bg-slate-900 dark:text-slate-200">
          <div className="mb-2 flex items-center justify-between">
            <span className="font-semibold">Viewers & MCP Agents</span>
            {state?.storageAudit.cardAvailable && (
              <span className="rounded-xs bg-emerald-100 px-1.5 py-0.5 text-[10px] font-medium text-emerald-800 dark:bg-emerald-900/50 dark:text-emerald-200">
                MicroSD Audit On
              </span>
            )}
          </div>

          <div className="mb-2.5 rounded-sm bg-slate-100 px-2 py-1.5 dark:bg-slate-800/70">
            <div className="text-[11px] font-medium text-slate-500 dark:text-slate-400">
              Human Viewer
            </div>
            {state?.viewer.connected ? (
              <div className="mt-0.5 flex items-center justify-between gap-x-2">
                <span className="flex min-w-0 items-center gap-x-1.5 font-medium">
                  <ViewerSourceIcon source={state.viewer.source} className="h-4 w-4 shrink-0" />
                  <span className="truncate">
                    {formatSourceLabel(state.viewer.source)}
                    {state.viewer.peer && state.viewer.peer !== "cloud"
                      ? ` (${state.viewer.peer})`
                      : ""}
                  </span>
                </span>
                <span className="shrink-0 text-slate-500 dark:text-slate-400">
                  {formatDuration(state.viewer.connectedMs)}
                </span>
              </div>
            ) : (
              <div className="mt-0.5 text-slate-500 dark:text-slate-400">
                No active browser session
              </div>
            )}
          </div>

          {distinctActiveAgents.length > 1 && (
            <div className="mb-2.5">
              <div className="mb-1 text-[11px] font-medium text-slate-500 dark:text-slate-400">
                Active Now ({distinctActiveAgents.length})
              </div>
              <div className="flex flex-wrap gap-1">
                {distinctActiveAgents.map(ev => {
                  const evControl = ev.input && ev.role !== "view";
                  return (
                    <span
                      key={`active-${ev.agent}-${ev.model}-${ev.token}`}
                      className="inline-flex items-center gap-x-1 rounded-sm border border-slate-800/15 bg-slate-100 px-1.5 py-0.5 text-[11px] font-medium dark:border-slate-300/15 dark:bg-slate-800"
                    >
                      <ModelAgentIcon
                        model={ev.model}
                        agent={ev.agent || ev.token}
                        className="h-3.5 w-3.5 shrink-0"
                      />
                      <span className="max-w-[120px] truncate">
                        {ev.model || ev.agent || ev.token}
                      </span>
                      <span
                        className={cx(
                          "rounded-xs px-1 text-[9px] font-semibold uppercase",
                          evControl
                            ? "bg-violet-100 text-violet-800 dark:bg-violet-900/60 dark:text-violet-200"
                            : "bg-sky-100 text-sky-800 dark:bg-sky-900/60 dark:text-sky-200",
                        )}
                      >
                        {evControl ? "Ctrl" : "View"}
                      </span>
                    </span>
                  );
                })}
              </div>
            </div>
          )}

          <div className="text-[11px] font-medium text-slate-500 dark:text-slate-400">
            Recent MCP & API Activity
          </div>
          {state && state.agents.length > 0 ? (
            <div className="mt-1 max-h-56 space-y-1.5 overflow-y-auto pr-0.5">
              {state.agents.map((ev, idx) => (
                <div
                  key={`${ev.seq}-${idx}-${ev.agent}-${ev.action}`}
                  className="rounded-sm border border-slate-800/10 px-2 py-1.5 dark:border-slate-300/10"
                >
                  <div className="flex items-center justify-between gap-x-2">
                    <div className="flex min-w-0 items-center gap-x-1.5">
                      <span
                        className={cx(
                          "h-1.5 w-1.5 shrink-0 rounded-full",
                          ev.active ? (ev.input ? "bg-violet-500" : "bg-sky-500") : "bg-slate-400",
                        )}
                      />
                      <ModelAgentIcon
                        model=""
                        agent={ev.agent || ev.mcpClient || ev.token}
                        className="h-3.5 w-3.5 shrink-0"
                      />
                      <span className="truncate font-semibold">
                        {ev.agent || ev.token || "API"}
                      </span>
                      {ev.model && (
                        <span className="inline-flex items-center gap-x-1 truncate rounded-xs bg-slate-200 px-1 text-[10px] text-slate-700 dark:bg-slate-700 dark:text-slate-200">
                          <ModelAgentIcon model={ev.model} className="h-2.5 w-2.5 shrink-0" />
                          <span className="truncate">{ev.model}</span>
                        </span>
                      )}
                    </div>
                    <span className="shrink-0 text-[10px] text-slate-500 dark:text-slate-400">
                      {formatEventTime(ev)}
                    </span>
                  </div>
                  <div className="mt-0.5 flex items-center justify-between gap-x-2 text-[11px] text-slate-600 dark:text-slate-400">
                    <span className="truncate">{ev.action}</span>
                    <span className="flex shrink-0 items-center gap-x-1 uppercase">
                      {ev.role && <span>{ev.role}</span>}
                      {ev.persisted && (
                        <span className="rounded-xs bg-slate-200/80 px-1 text-[9px] dark:bg-slate-700/80">
                          SD
                        </span>
                      )}
                    </span>
                  </div>
                </div>
              ))}
            </div>
          ) : (
            <div className="mt-1 text-slate-500 dark:text-slate-400">
              No MCP or API activity yet
            </div>
          )}
          <button
            type="button"
            onClick={() => {
              setOpenPanel(null);
              setConsoleOpen(true);
            }}
            className="mt-2.5 flex w-full cursor-pointer items-center justify-center gap-x-1.5 rounded-sm bg-slate-900 px-2 py-1.5 font-medium text-white hover:bg-slate-800 dark:bg-slate-100 dark:text-slate-900 dark:hover:bg-slate-200"
          >
            <LuShieldCheck className="h-3.5 w-3.5" />
            Open Audit & Traffic Console
          </button>
        </div>
      )}

      {consoleOpen ? (
        <Suspense fallback={null}>
          <AuditConsoleModal
            open={consoleOpen}
            onClose={() => setConsoleOpen(false)}
            network={state?.network ?? null}
            totals={state?.totals ?? null}
            actors={state?.actors ?? []}
            series60s={state?.series60s ?? []}
            series60m={state?.series60m ?? []}
          />
        </Suspense>
      ) : null}
    </div>
  );
}
