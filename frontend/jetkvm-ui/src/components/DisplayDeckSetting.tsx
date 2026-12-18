import { useEffect, useRef, useState } from "react";
import { LuArrowDown, LuArrowUp, LuEyeOff, LuPlus } from "react-icons/lu";

import { cx } from "@/cva.config";
import { useRTCStore } from "@hooks/stores";
import { JsonRpcResponse, useJsonRpc } from "@hooks/useJsonRpc";
import { NestedSettingsGroup } from "@components/NestedSettingsGroup";
import { SelectMenuBasic } from "@components/SelectMenuBasic";
import { SettingsItem } from "@components/SettingsItem";
import { SettingsSectionHeader } from "@components/SettingsSectionHeader";
import notifications from "@/notifications";
import {
  createDeckWriter,
  DECK_FAMILY_LABELS,
  DeckAutoCycleSec,
  DeckContrastMode,
  DeckPortBarMode,
  DeckTraceScaleMode,
  deckHideView,
  deckMoveView,
  deckSelectActive,
  deckSetOptions,
  deckShowView,
  deckViewFamily,
  deckViewLabel,
  DisplayDeck,
  hiddenViewsByFamily,
} from "@/utils/displayDeck";

const ACTION_BTN_CLASS = cx(
  "inline-flex min-h-[44px] md:min-h-[36px] shrink-0 items-center justify-center rounded-sm border px-3 text-[13px] font-medium",
  "border-slate-800/30 bg-white text-black shadow-xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-white dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-2 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const ICON_BTN_CLASS = cx(
  "inline-flex min-h-[44px] min-w-[44px] md:min-h-[32px] md:min-w-[32px] items-center justify-center rounded-sm border",
  "border-slate-800/25 bg-white text-slate-800 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100 dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const CHIP_BTN_CLASS = cx(
  "inline-flex min-h-[44px] min-w-[44px] md:min-h-[32px] md:min-w-0 items-center justify-center gap-x-1.5 rounded-sm border px-2.5 text-xs font-medium",
  "border-slate-800/25 bg-white text-slate-800 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100 dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

export function DisplayDeckSetting({ supported }: { readonly supported: boolean }) {
  const { send } = useJsonRpc();
  const { rpcDataChannel } = useRTCStore();
  const disconnected = rpcDataChannel?.readyState !== "open";
  const [deck, setDeck] = useState<DisplayDeck | null>(null);
  const [expanded, setExpanded] = useState(false);

  const sendNow = useRef(send);
  useEffect(() => {
    sendNow.current = send;
  }, [send]);

  const [writer] = useState(() =>
    createDeckWriter({
      send: payload =>
        new Promise(resolve => {
          void sendNow
            .current("setDisplayDeck", payload, (resp: JsonRpcResponse) => {
              if ("error" in resp) {
                resolve({
                  ok: false,
                  conflict: resp.error.code === -32009,
                  error:
                    typeof resp.error.data === "string"
                      ? resp.error.data
                      : resp.error.message || "Failed to update dashboard deck",
                });
                return;
              }
              resolve({ ok: true, deck: resp.result as DisplayDeck });
            })
            .then(sent => {
              if (!sent) {
                resolve({ ok: false, conflict: false, error: "Device disconnected" });
              }
            });
        }),
      reload: () =>
        new Promise(resolve => {
          void sendNow
            .current("getDisplayDeck", {}, (resp: JsonRpcResponse) => {
              if ("error" in resp) {
                resolve(null);
                return;
              }
              resolve(resp.result as DisplayDeck);
            })
            .then(sent => {
              if (!sent) resolve(null);
            });
        }),
      show: setDeck,
      succeeded: msg => {
        if (msg) notifications.success(msg);
      },
      failed: err => notifications.error(err),
    }),
  );

  useEffect(() => {
    if (!supported) return;
    writer.resetChannel();
    send("getDisplayDeck", {}, (resp: JsonRpcResponse) => {
      if ("error" in resp) {
        console.error("Failed to read display deck:", resp.error);
        return;
      }
      writer.read(resp.result as DisplayDeck);
    });
  }, [send, supported, writer]);

  if (!supported || deck === null) return null;

  const hiddenGroups = hiddenViewsByFamily(deck);
  const canHide = deck.views.length > 1;

  return (
    <div className="space-y-4">
      <div className="h-px w-full bg-slate-800/10 dark:bg-slate-300/20" />
      <SettingsSectionHeader
        title="Physical Dashboard Deck"
        description="Choose which dashboards cycle on the Mini's 240×240 display and set their order."
      />
      <SettingsItem
        className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
        title="Active Dashboard"
        description={
          deck.transientView
            ? `Activity auto-switch is currently showing ${deckViewLabel(deck.transientView)}. Tap the Mini's bottom button or choose a view to override.`
            : "Tap the bottom button on JetKVM Mini to cycle enabled views, or hold it to edit on-device."
        }
      >
        <SelectMenuBasic
          size="SM"
          label=""
          fullWidth
          className="sm:min-w-[12rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
          disabled={disconnected}
          value={deck.transientView ?? deck.activeView}
          options={[
            ...(deck.transientView && !deck.views.includes(deck.transientView)
              ? [
                  {
                    value: deck.transientView,
                    label: `Auto: ${deckViewLabel(deck.transientView)}`,
                  },
                ]
              : []),
            ...deck.views.map((slug, index) => ({
              value: slug,
              label: `${index + 1}. ${deckViewLabel(slug)}`,
            })),
          ]}
          onChange={e => {
            if (e.target.value === deck.transientView) return;
            writer.writeDeck(deckSelectActive(deck, e.target.value));
          }}
        />
      </SettingsItem>
      <div className="flex items-center justify-between gap-x-8 rounded">
        <div className="space-y-0.5">
          <div className="text-base font-semibold text-black dark:text-white">
            Deck Views & Display Options
          </div>
          <div className="text-sm text-slate-700 dark:text-slate-300">
            {`${deck.views.length} of 22 views enabled · ${deck.customized ? "Custom order" : "Host default"}`}
          </div>
        </div>
        <button
          type="button"
          className={ACTION_BTN_CLASS}
          aria-expanded={expanded}
          aria-controls="display-deck-editor"
          onClick={() => setExpanded(prev => !prev)}
        >
          {expanded ? "Done" : "Customize"}
        </button>
      </div>

      {expanded && (
        <NestedSettingsGroup className="space-y-4">
          <div id="display-deck-editor" className="space-y-4">
            <div className="space-y-2">
              <div className="flex items-center justify-between gap-x-4">
                <div className="text-sm font-semibold text-black dark:text-white">
                  Enabled Cycle ({deck.views.length})
                </div>
                {deck.customized && (
                  <button
                    type="button"
                    disabled={disconnected}
                    className={CHIP_BTN_CLASS}
                    onClick={() => writer.resetDefaults()}
                  >
                    Reset defaults
                  </button>
                )}
              </div>
              <ul className="divide-y divide-slate-800/10 border-y border-slate-800/10 dark:divide-slate-300/15 dark:border-slate-300/15">
                {deck.views.map((slug, index) => {
                  const label = deckViewLabel(slug);
                  const famLabel = DECK_FAMILY_LABELS[deckViewFamily(slug)];
                  const isActive = !deck.transientView && slug === deck.activeView;
                  return (
                    <li
                      key={slug}
                      className="flex flex-wrap items-center justify-between gap-2 py-2"
                    >
                      <div className="flex min-w-0 items-center gap-x-2.5">
                        <span className="w-5 text-right text-xs font-medium text-slate-500 tabular-nums dark:text-slate-400">
                          {index + 1}
                        </span>
                        <span className="text-sm font-medium text-black dark:text-white">
                          {label}
                        </span>
                        <span className="text-xs text-slate-500 dark:text-slate-400">
                          {famLabel}
                        </span>
                      </div>
                      <div className="flex items-center gap-x-1.5">
                        {isActive ? (
                          <span className="px-2 text-xs font-semibold text-blue-700 dark:text-blue-400">
                            Showing
                          </span>
                        ) : (
                          <button
                            type="button"
                            disabled={disconnected}
                            className={CHIP_BTN_CLASS}
                            onClick={() => writer.writeDeck(deckSelectActive(deck, slug))}
                          >
                            <span>Show</span>
                            <span className="sr-only">{` ${label}`}</span>
                          </button>
                        )}
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || index === 0}
                          aria-label={`Move ${label} up`}
                          title={`Move ${label} up`}
                          onClick={() => writer.writeDeck(deckMoveView(deck, index, -1))}
                        >
                          <LuArrowUp className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || index === deck.views.length - 1}
                          aria-label={`Move ${label} down`}
                          title={`Move ${label} down`}
                          onClick={() => writer.writeDeck(deckMoveView(deck, index, 1))}
                        >
                          <LuArrowDown className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || !canHide}
                          aria-label={`Hide ${label}`}
                          title={`Hide ${label}`}
                          onClick={() => writer.writeDeck(deckHideView(deck, slug))}
                        >
                          <LuEyeOff className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                      </div>
                    </li>
                  );
                })}
              </ul>
            </div>

            {hiddenGroups.length > 0 && (
              <div className="space-y-2.5">
                <div className="text-sm font-semibold text-black dark:text-white">
                  Hidden Dashboards
                </div>
                {hiddenGroups.map(group => (
                  <div key={group.family} className="space-y-1.5">
                    <div className="text-xs font-medium text-slate-600 dark:text-slate-400">
                      {group.label}
                    </div>
                    <div className="flex flex-wrap gap-1.5">
                      {group.entries.map(entry => (
                        <button
                          key={entry.slug}
                          type="button"
                          disabled={disconnected}
                          className={CHIP_BTN_CLASS}
                          onClick={() => writer.writeDeck(deckShowView(deck, entry.slug))}
                        >
                          <LuPlus className="h-3.5 w-3.5" aria-hidden="true" />
                          <span className="sr-only">Add </span>
                          <span>{entry.label}</span>
                          <span className="sr-only"> to deck</span>
                        </button>
                      ))}
                    </div>
                  </div>
                ))}
              </div>
            )}

            <div className="space-y-3 pt-1">
              <div className="text-sm font-semibold text-black dark:text-white">
                Display Options
              </div>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Activity Auto-Switch"
                description="Switch automatically for active 3D prints, MCP agents, bursts, and alerts"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="sm:min-w-[11rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.autoSwitch ? "on" : "off"}
                  options={[
                    { value: "on", label: "Automatic" },
                    { value: "off", label: "Off (manual only)" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { autoSwitch: e.target.value === "on" }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Port Status Bar"
                description="Top HDMI, USB, and session status bar across telemetry faces"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="sm:min-w-[11rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.portBar}
                  options={[
                    { value: "always", label: "Always visible" },
                    { value: "auto", label: "Auto on alert" },
                    { value: "hidden", label: "Minimal header" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { portBar: e.target.value as DeckPortBarMode }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Auto-Cycle"
                description="Advance enabled views while idle (pauses during active KVM)"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="sm:min-w-[11rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={String(deck.options.autoCycleSec)}
                  options={[
                    { value: "0", label: "Off" },
                    { value: "10", label: "Every 10 seconds" },
                    { value: "30", label: "Every 30 seconds" },
                    { value: "60", label: "Every 60 seconds" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, {
                        autoCycleSec: Number.parseInt(e.target.value, 10) as DeckAutoCycleSec,
                      }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Trace Scale"
                description="Vertical range for 60-second sparklines and throughput charts"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="sm:min-w-[11rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.traceScale}
                  options={[
                    { value: "60s", label: "Fixed full scale" },
                    { value: "peak", label: "Auto-range to peak" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, {
                        traceScale: e.target.value as DeckTraceScaleMode,
                      }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Contrast"
                description="Readability preset for bright desks or dark server racks"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="sm:min-w-[11rem] shrink-0 [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.contrast}
                  options={[
                    { value: "standard", label: "Standard" },
                    { value: "high", label: "High contrast" },
                    { value: "night", label: "Night dim" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { contrast: e.target.value as DeckContrastMode }),
                    );
                  }}
                />
              </SettingsItem>
            </div>
          </div>
        </NestedSettingsGroup>
      )}
    </div>
  );
}
