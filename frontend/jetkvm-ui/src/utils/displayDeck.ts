export type DeckPortBarMode = "always" | "auto" | "hidden";
export type DeckContrastMode = "standard" | "high" | "night";
export type DeckTraceScaleMode = "60s" | "peak";
export type DeckAutoCycleSec = 0 | 10 | 30 | 60;
export type DeckFamilyId = "builtin" | "mac" | "bambu" | "unraid";

export interface DisplayDeckOptions {
  autoSwitch: boolean;
  portBar: DeckPortBarMode;
  autoCycleSec: DeckAutoCycleSec;
  traceScale: DeckTraceScaleMode;
  contrast: DeckContrastMode;
}

export interface DisplayDeck {
  revision: number;
  customized: boolean;
  activeSlot: number;
  activeView: string;
  transientView?: string;
  views: string[];
  enabledFamilies: string[];
  options: DisplayDeckOptions;
}

export interface DisplayDeckUpdate {
  expectedRevision?: number;
  force?: boolean;
  reset?: boolean;
  views?: string[];
  activeView?: string;
  options?: Partial<DisplayDeckOptions>;
}

export interface DeckViewCatalogEntry {
  slug: string;
  label: string;
  family: DeckFamilyId;
}

export const DECK_FAMILY_LABELS: Record<DeckFamilyId, string> = {
  builtin: "JetKVM",
  mac: "Mac",
  bambu: "Bambu X2D",
  unraid: "Unraid Homelab",
};

export const DECK_VIEW_CATALOG: readonly DeckViewCatalogEntry[] = [
  { slug: "overview", label: "Overview", family: "builtin" },
  { slug: "ai_ops", label: "AI Ops", family: "builtin" },
  { slug: "network", label: "Network", family: "builtin" },
  { slug: "desk_card", label: "Desk Card", family: "builtin" },
  { slug: "pulse", label: "Mac Pulse", family: "mac" },
  { slug: "twin_dials", label: "Twin Dials", family: "mac" },
  { slug: "channels", label: "Mac Channels", family: "mac" },
  { slug: "traffic", label: "Mac Traffic", family: "mac" },
  { slug: "agent_watch", label: "Agent Watch", family: "mac" },
  { slug: "mosaic", label: "Mac Mosaic", family: "mac" },
  { slug: "bambu_build_plate", label: "Build Plate", family: "bambu" },
  { slug: "bambu_time_dial", label: "Time Dial", family: "bambu" },
  { slug: "bambu_thermals", label: "Thermals", family: "bambu" },
  { slug: "bambu_spool_rack", label: "Spool Rack", family: "bambu" },
  { slug: "bambu_layer_stack", label: "Layer Stack", family: "bambu" },
  { slug: "bambu_job_ticket", label: "Job Ticket", family: "bambu" },
  { slug: "unraid_array_bay", label: "Array Bay", family: "unraid" },
  { slug: "unraid_container_wall", label: "Containers", family: "unraid" },
  { slug: "unraid_airwaves", label: "Airwaves", family: "unraid" },
  { slug: "unraid_load_rings", label: "Load Rings", family: "unraid" },
  { slug: "unraid_topology", label: "Topology", family: "unraid" },
  { slug: "unraid_strip_chart", label: "Strip Chart", family: "unraid" },
];

const CATALOG_BY_SLUG = new Map<string, DeckViewCatalogEntry>(
  DECK_VIEW_CATALOG.map(entry => [entry.slug, entry]),
);

const ALIAS_TO_SLUG: Record<string, string> = {
  desk_hub: "desk_card",
  mac_pulse: "pulse",
  mac_twin_dials: "twin_dials",
  mac_channels: "channels",
  mac_traffic: "traffic",
  mac_agent_watch: "agent_watch",
  mac_mosaic: "mosaic",
};

export function canonicalDeckSlug(slug: unknown): string {
  if (typeof slug !== "string" || slug.includes("\0")) {
    return "";
  }
  return ALIAS_TO_SLUG[slug] ?? slug;
}

export function deckViewLabel(slug: string): string {
  const canonical = canonicalDeckSlug(slug);
  return CATALOG_BY_SLUG.get(canonical)?.label ?? canonical;
}

export function deckViewFamily(slug: string): DeckFamilyId {
  const canonical = canonicalDeckSlug(slug);
  return CATALOG_BY_SLUG.get(canonical)?.family ?? "builtin";
}

function computeEnabledFamilies(views: readonly string[]): string[] {
  const seen = new Set<string>();
  for (const slug of views) {
    const fam = deckViewFamily(slug);
    if (fam !== "builtin") {
      seen.add(fam);
    }
  }
  return ["mac", "bambu", "unraid"].filter(fam => seen.has(fam));
}

export function normalizeDisplayDeck(raw: DisplayDeck): DisplayDeck {
  const input = raw && typeof raw === "object" ? raw : ({} as Partial<DisplayDeck>);
  const rawViews = Array.isArray(input.views) ? input.views : [];
  const views: string[] = [];
  for (const item of rawViews) {
    const slug = canonicalDeckSlug(item);
    if (CATALOG_BY_SLUG.has(slug) && !views.includes(slug)) {
      views.push(slug);
    }
  }
  if (views.length === 0) {
    views.push("overview");
  }
  const candidateActive = canonicalDeckSlug(
    typeof input.activeView === "string" ? input.activeView : views[0],
  );
  const activeIdx = views.indexOf(candidateActive);
  const fallbackSlot =
    Number.isInteger(input.activeSlot) &&
    (input.activeSlot as number) >= 0 &&
    (input.activeSlot as number) < views.length
      ? (input.activeSlot as number)
      : 0;
  const activeSlot = activeIdx >= 0 ? activeIdx : fallbackSlot;
  const activeView = views[activeSlot];
  const explicitTransient =
    typeof input.transientView === "string" ? canonicalDeckSlug(input.transientView) : "";
  const transientView =
    activeIdx < 0 && CATALOG_BY_SLUG.has(candidateActive)
      ? candidateActive
      : explicitTransient &&
          !views.includes(explicitTransient) &&
          CATALOG_BY_SLUG.has(explicitTransient)
        ? explicitTransient
        : undefined;
  const opts = input.options && typeof input.options === "object" ? input.options : undefined;
  const autoSwitch = opts?.autoSwitch !== false;
  const ac = opts?.autoCycleSec;
  const autoCycleSec: DeckAutoCycleSec = ac === 10 || ac === 30 || ac === 60 ? ac : 0;
  const pb = opts?.portBar;
  const portBar: DeckPortBarMode = pb === "auto" || pb === "hidden" ? pb : "always";
  const ts = opts?.traceScale;
  const traceScale: DeckTraceScaleMode = ts === "peak" ? "peak" : "60s";
  const ct = opts?.contrast;
  const contrast: DeckContrastMode = ct === "high" || ct === "night" ? ct : "standard";

  return {
    revision:
      Number.isInteger(input.revision) && (input.revision as number) >= 0
        ? (input.revision as number)
        : 0,
    customized: Boolean(input.customized),
    activeSlot,
    activeView,
    ...(transientView ? { transientView } : {}),
    views,
    enabledFamilies: computeEnabledFamilies(views),
    options: { autoSwitch, portBar, autoCycleSec, traceScale, contrast },
  };
}

export function deckSelectActive(deck: DisplayDeck, slug: string): DisplayDeck {
  const canonical = canonicalDeckSlug(slug);
  if (!CATALOG_BY_SLUG.has(canonical)) return deck;
  const views = deck.views.includes(canonical) ? [...deck.views] : [...deck.views, canonical];
  const activeSlot = views.indexOf(canonical);
  const next: DisplayDeck = {
    ...deck,
    customized: deck.customized || views.length !== deck.views.length,
    activeSlot,
    activeView: canonical,
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
  delete next.transientView;
  return next;
}

export function deckMoveView(deck: DisplayDeck, index: number, delta: -1 | 1): DisplayDeck {
  const count = deck.views.length;
  if (count < 2 || index < 0 || index >= count) return deck;
  const target = index + delta;
  if (target < 0 || target >= count) return deck;
  const views = [...deck.views];
  const [moved] = views.splice(index, 1);
  views.splice(target, 0, moved);
  const activeSlot = Math.max(0, views.indexOf(deck.activeView));
  return {
    ...deck,
    customized: true,
    activeSlot,
    activeView: views[activeSlot],
    views,
  };
}

export function deckHideView(deck: DisplayDeck, slug: string): DisplayDeck {
  if (deck.views.length <= 1) return deck;
  const canonical = canonicalDeckSlug(slug);
  const idx = deck.views.indexOf(canonical);
  if (idx < 0) return deck;
  const views = deck.views.filter(item => item !== canonical);
  let activeSlot = views.indexOf(deck.activeView);
  if (activeSlot < 0) {
    activeSlot = idx < views.length ? idx : 0;
  }
  return {
    ...deck,
    customized: true,
    activeSlot,
    activeView: views[activeSlot],
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
}

export function deckShowView(deck: DisplayDeck, slug: string): DisplayDeck {
  const canonical = canonicalDeckSlug(slug);
  if (!CATALOG_BY_SLUG.has(canonical) || deck.views.includes(canonical)) return deck;
  const views = [...deck.views, canonical];
  return {
    ...deck,
    customized: true,
    views,
    enabledFamilies: computeEnabledFamilies(views),
  };
}

export function deckSetOptions(deck: DisplayDeck, patch: Partial<DisplayDeckOptions>): DisplayDeck {
  const options: DisplayDeckOptions = { ...deck.options, ...patch };
  const next: DisplayDeck = {
    ...deck,
    customized: true,
    options,
  };
  if (patch.autoSwitch === false) {
    delete next.transientView;
  }
  return next;
}

export function hiddenViewsByFamily(
  deck: DisplayDeck,
): { family: DeckFamilyId; label: string; entries: DeckViewCatalogEntry[] }[] {
  const enabled = new Set(deck.views.map(canonicalDeckSlug));
  const activeFam = deckViewFamily(deck.activeView);
  const orderedFamilies: DeckFamilyId[] = [
    ...(activeFam !== "builtin" ? [activeFam] : []),
    ...(["unraid", "mac", "bambu", "builtin"] as DeckFamilyId[]).filter(
      fam => fam !== activeFam || activeFam === "builtin",
    ),
  ];
  const groups: { family: DeckFamilyId; label: string; entries: DeckViewCatalogEntry[] }[] = [];
  for (const family of orderedFamilies) {
    const entries = DECK_VIEW_CATALOG.filter(
      entry => entry.family === family && !enabled.has(entry.slug),
    );
    if (entries.length > 0) {
      groups.push({ family, label: DECK_FAMILY_LABELS[family], entries });
    }
  }
  return groups;
}

export type DeckRpcResult =
  | { ok: true; deck: DisplayDeck }
  | { ok: false; conflict: boolean; error: string };

export interface DeckWriterIo {
  send: (payload: DisplayDeckUpdate) => Promise<DeckRpcResult>;
  reload: () => Promise<DisplayDeck | null>;
  show: (deck: DisplayDeck) => void;
  succeeded: (message?: string) => void;
  failed: (error: string) => void;
}

export interface DeckWriter {
  read: (deck: DisplayDeck) => void;
  writeDeck: (next: DisplayDeck) => void;
  resetDefaults: () => void;
  resetChannel: () => void;
}

export function createDeckWriter(io: DeckWriterIo): DeckWriter {
  let stored: DisplayDeck | undefined;
  let pendingDeck: DisplayDeck | undefined;
  let pendingReset = false;
  let writing = false;
  let channel = 0;

  const flush = () => {
    if (!pendingReset && pendingDeck === undefined) return;
    const sentOn = channel;
    const isReset = pendingReset;
    const targetDeck = pendingDeck;
    pendingReset = false;
    pendingDeck = undefined;
    writing = true;

    const payload: DisplayDeckUpdate = isReset
      ? { reset: true, expectedRevision: stored?.revision }
      : targetDeck!.customized
        ? {
            expectedRevision: stored?.revision,
            views: targetDeck!.views,
            activeView: targetDeck!.activeView,
            options: targetDeck!.options,
          }
        : {
            expectedRevision: stored?.revision,
            activeView: targetDeck!.activeView,
          };

    void io.send(payload).then(async res => {
      if (sentOn !== channel) return;
      if (res.ok) {
        const normalized = normalizeDisplayDeck(res.deck);
        stored = normalized;
        writing = false;
        if (pendingReset || pendingDeck !== undefined) {
          flush();
          return;
        }
        io.show(normalized);
        io.succeeded(isReset ? "Restored default dashboard deck" : undefined);
        return;
      }

      if (res.conflict) {
        pendingDeck = undefined;
        pendingReset = false;
        const fresh = await io.reload();
        if (sentOn !== channel) return;
        pendingDeck = undefined;
        pendingReset = false;
        writing = false;
        if (fresh) {
          const normalized = normalizeDisplayDeck(fresh);
          stored = normalized;
          io.show(normalized);
        } else if (stored !== undefined) {
          io.show(stored);
        }
        io.failed("Deck was edited on the Mini screen; reloaded latest layout");
        return;
      }

      writing = false;
      io.failed(res.error);
      if (pendingReset || pendingDeck !== undefined) {
        flush();
        return;
      }
      if (stored !== undefined) {
        io.show(stored);
      }
    });
  };

  return {
    read: raw => {
      const normalized = normalizeDisplayDeck(raw);
      stored = normalized;
      if (!writing && !pendingReset && pendingDeck === undefined) {
        io.show(normalized);
      }
    },
    writeDeck: next => {
      const normalized = normalizeDisplayDeck(next);
      pendingReset = false;
      pendingDeck = normalized;
      io.show(normalized);
      if (!writing) flush();
    },
    resetDefaults: () => {
      pendingDeck = undefined;
      pendingReset = true;
      if (!writing) flush();
    },
    resetChannel: () => {
      channel++;
      writing = false;
      pendingDeck = undefined;
      pendingReset = false;
    },
  };
}
